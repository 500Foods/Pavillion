import { motionDuration } from "../common/motion.js";
import { hasMarks, marksOf } from "../common/marks.js";
import { paintRowMarks } from "../common/radial-menu.js";
import { keepSelected } from "../common/row-select.js";
import { createModel } from "./model.js";
import { createViewState } from "./state.js";
import { renderRow, DEFAULT_REGIONS, patchRow } from "./render.js";

const DEFAULT_REGIONS_LOCAL = DEFAULT_REGIONS;

function renderNode(node, regions, viewState, model) {
  const computed = { ...node };
  computed.level = model.depth(node.id);
  computed.expanded = viewState.isExpanded(node.id);
  const isSelected = viewState.selected === node.id;
  computed.selected = isSelected;
  if (viewState.isFavorite(node.id)) {
    computed.favorite = true;
  }
  const row = renderRow(computed, regions);
  if (isSelected) {
    row.setAttribute("aria-current", "true");
  }
  return row;
}

function subtreeMarked(node, model, pressed) {
  if (!pressed.length) {
    return true;
  }
  if (hasMarks(node, pressed)) {
    return true;
  }
  return model.children(node.id).some((child) => subtreeMarked(child, model, pressed));
}

function renderGroup(node, regions, viewState, model, pressed = []) {
  const fragment = document.createDocumentFragment();
  if (!subtreeMarked(node, model, pressed)) {
    return fragment;
  }
  const li = document.createElement("li");
  li.setAttribute("data-node-id", node.id);
  if (node.kind) {
    li.setAttribute("data-node-kind", node.kind);
  }
  const row = renderNode(node, regions, viewState, model);
  li.append(row);
  if (node.hasChildren) {
    const childContainer = document.createElement("ul");
    childContainer.setAttribute("role", "group");
    childContainer.setAttribute("aria-label", `${node.label || node.id} children`);
    childContainer.classList.add("tree-group");
    const isExpanded = viewState.isExpanded(node.id);
    childContainer.classList.add(isExpanded ? "tree-group-expanded" : "tree-group-collapsed");
    const children = model.children(node.id);
    for (const child of children) {
      childContainer.append(renderGroup(child, regions, viewState, model, pressed));
    }
    li.append(childContainer);
  }
  fragment.append(li);
  return fragment;
}

function rootVisible(node, viewState) {
  if (!viewState.isRootVisible(node.id)) {
    return false;
  }
  if (viewState.showFavorites && !viewState.isFavorite(node.id)) {
    return false;
  }
  if (viewState.showHeart && !viewState.isHeart(node.id)) {
    return false;
  }
  if (viewState.hideInfrequent && viewState.isInfrequent(node.id)) {
    return false;
  }
  return true;
}

const animListener = new WeakMap();

/* Grow to the content height, then drop the cap so a tall mailbox is not
   clipped. Shrink back to zero. max-height: none cannot interpolate, so the
   pixel height is inline only while the transition runs. */
function animateGroup(group, open) {
  const previous = animListener.get(group);
  if (previous) {
    group.removeEventListener("transitionend", previous);
    animListener.delete(group);
  }
  if (motionDuration(group.ownerDocument) <= 0) {
    group.style.maxHeight = "";
    group.classList.toggle("tree-group-expanded", open);
    group.classList.toggle("tree-group-collapsed", !open);
    return;
  }
  const from = group.offsetHeight;
  group.style.maxHeight = `${from}px`;
  group.classList.toggle("tree-group-expanded", open);
  group.classList.toggle("tree-group-collapsed", !open);
  const to = open ? group.scrollHeight : 0;
  if (from === to) {
    group.style.maxHeight = "";
    return;
  }
  void group.offsetHeight;
  group.style.maxHeight = `${to}px`;
  function onEnd(event) {
    if (event.target !== group || event.propertyName !== "max-height") {
      return;
    }
    group.removeEventListener("transitionend", onEnd);
    animListener.delete(group);
    group.style.maxHeight = "";
  }
  animListener.set(group, onEnd);
  group.addEventListener("transitionend", onEnd);
}

function placeTreeMarks(row) {
  const host = row.querySelector(".pav-row-marks");
  const count = row.querySelector(":scope > [data-region='count']");
  if (!host || !count) {
    return;
  }
  const total = count.querySelector(":scope > .tree-row-count-total");
  if (total) {
    if (host.nextElementSibling !== total) {
      total.before(host);
    }
    return;
  }
  if (host.parentElement !== count) {
    count.prepend(host);
  }
}

function paintTreeMarks(root, model) {
  for (const row of root.querySelectorAll('[role="treeitem"]')) {
    const node = model.get(row.dataset.nodeId || "");
    paintRowMarks(row, node ? marksOf(node) : [], row.ownerDocument);
    placeTreeMarks(row);
  }
}

function appendRule(root) {
  const rule = document.createElement("li");
  rule.className = "tree-rule";
  rule.setAttribute("role", "none");
  rule.setAttribute("aria-hidden", "true");
  rule.append(document.createElement("span"));
  root.append(rule);
}

function renderTree(root, viewState, model, regions, pressed = []) {
  root.replaceChildren();
  const roots = model.rootIds();
  for (const rootId of roots) {
    const node = model.get(rootId);
    if (!node) {
      continue;
    }
    if (!rootVisible(node, viewState)) {
      continue;
    }
    if (node.ruleBefore === true && root.childElementCount > 0) {
      appendRule(root);
    }
    root.append(renderGroup(node, regions, viewState, model, pressed));
    if (node.ruleAfter === true) {
      appendRule(root);
    }
  }
  paintTreeMarks(root, model);
}

export function createTreeController(container, options = {}) {
  const regions = options.regions || DEFAULT_REGIONS_LOCAL;
  const treeId = options.id || "default";
  const label = options.label || "Navigation";
  const model = createModel(options.nodes || []);
  const viewState = createViewState(options.state || {});
  viewState.setDescendantsProvider((id) => model.descendants(id));

  const root = document.createElement("ul");
  root.className = "tree";
  root.setAttribute("role", "tree");
  root.setAttribute("aria-label", label);
  container.append(root);

  let selectionCallbacks = [];
  let expandCallbacks = [];
  let lastVisible = [];
  let persisted = false;
  let persistFn = options.onPersist || null;
  let rowMenuProvider = null;
  let markPressed = [];

  function emit(callbacks, ...args) {
    for (const cb of callbacks) {
      cb(...args);
    }
  }

  function markSelected(id, on) {
    if (!id) {
      return;
    }
    const row = findRow(id);
    if (!row) {
      return;
    }
    row.setAttribute("aria-selected", on ? "true" : "false");
    if (on) {
      row.setAttribute("aria-current", "true");
    } else {
      row.removeAttribute("aria-current");
    }
  }

  function select(id) {
    const prev = viewState.select(id);
    if (prev !== undefined) {
      markSelected(prev, false);
      markSelected(id, true);
    }
    emit(selectionCallbacks, id, prev);
    if (persistFn) {
      persistFn(treeId, { expanded: [...viewState.expanded], selected: viewState.selected, focused: viewState.focused });
    }
    return prev;
  }

  function visibleIds() {
    const out = [];
    function walk(list) {
      if (!list) {
        return;
      }
      for (const item of list.children) {
        if (!(item instanceof Element) || item.tagName !== "LI") {
          continue;
        }
        const row = item.querySelector(':scope > [role="treeitem"]');
        const id = row && row.dataset ? row.dataset.nodeId : "";
        if (typeof id === "string" && id !== "") {
          out.push(id);
        }
        const group = item.querySelector(':scope > ul[role="group"]');
        if (group && group.classList.contains("tree-group-expanded")) {
          walk(group);
        }
      }
    }
    walk(root);
    return out;
  }

  function shownAncestor(id, visible) {
    if (visible.includes(id)) {
      return id;
    }
    for (const parent of model.ancestors(id)) {
      if (visible.includes(parent)) {
        return parent;
      }
    }
    return "";
  }

  function ensureSelection() {
    const visible = visibleIds();
    const current = typeof viewState.selected === "string" ? viewState.selected : "";
    /* An unloaded tree has no rows yet. Keep the stored selection until nodes arrive. */
    if (visible.length === 0 && model.rootIds().length === 0) {
      return;
    }
    let next = "";
    if (current !== "" && model.has(current) && !visible.includes(current)) {
      next = shownAncestor(current, visible);
    }
    if (next === "") {
      next = keepSelected(visible, current, lastVisible.length > 0 ? lastVisible : visible);
    }
    lastVisible = visible;
    if (next === current) {
      return;
    }
    if (next === "") {
      if (current !== "") {
        select(null);
      }
      return;
    }
    select(next);
  }

  function focus(id) {
    viewState.focus(id);
  }

  function toggleExpand(id) {
    const now = viewState.toggle(id);
    syncGroupContainer(id);
    syncRowExpanded(id);
    ensureSelection();
    emit(expandCallbacks, id, now);
    if (persistFn) {
      persistFn(treeId, { expanded: [...viewState.expanded] });
    }
    return now;
  }

  function expand(id) {
    const changed = viewState.expand(id);
    if (changed) {
      syncGroupContainer(id);
      syncRowExpanded(id);
      ensureSelection();
      emit(expandCallbacks, id, true);
      if (persistFn) {
        persistFn(treeId, { expanded: [...viewState.expanded] });
      }
    }
    return changed;
  }

  function collapse(id) {
    const changed = viewState.collapse(id);
    if (changed) {
      syncGroupContainer(id);
      syncRowExpanded(id);
      ensureSelection();
      emit(expandCallbacks, id, false);
      if (persistFn) {
        persistFn(treeId, { expanded: [...viewState.expanded] });
      }
    }
    return changed;
  }

  function patch(newNodes) {
    model.patch(newNodes);
    renderTreeFn();
    ensureSelection();
  }

  function remove(ids) {
    const removed = model.remove(ids);
    renderTreeFn();
    ensureSelection();
    return removed;
  }

  /* Replace the node set. patch() only merges, so a filter that drops rows
     uses this. hasChildren on the new nodes is what the renderer trusts. */
  function setNodes(newNodes) {
    model.clear();
    model.patch(Array.isArray(newNodes) ? newNodes : []);
    renderTreeFn();
    ensureSelection();
  }

  function expandAll() {
    for (const node of model.toArray()) {
      if (node && node.hasChildren) {
        viewState.expand(node.id);
      }
    }
    if (root.querySelector("[role='treeitem']")) {
      for (const node of model.toArray()) {
        if (node && node.hasChildren) {
          syncGroupContainer(node.id);
          syncRowExpanded(node.id);
        }
      }
    } else {
      renderTreeFn();
    }
    ensureSelection();
    if (persistFn) {
      persistFn(treeId, { expanded: [...viewState.expanded] });
    }
  }

  function setMarkFilter(pressed) {
    markPressed = Array.isArray(pressed) ? pressed.filter((name) => typeof name === "string") : [];
    renderTreeFn();
    ensureSelection();
  }

  function collapseAllReset() {
    viewState.collapseAllReset();
    for (const id of model.toArray().map((n) => n.id)) {
      if (findGroup(id)) {
        syncGroupContainer(id);
        syncRowExpanded(id);
      }
    }
    ensureSelection();
    emit(expandCallbacks, null, false);
    if (persistFn) {
      persistFn(treeId, { expanded: [], selected: viewState.selected, focused: viewState.focused });
    }
  }

  function collapseAllRemember() {
    const snapshot = viewState.collapseAllRemember();
    for (const id of model.toArray().map((n) => n.id)) {
      if (findGroup(id)) {
        syncGroupContainer(id);
        syncRowExpanded(id);
      }
    }
    if (persistFn) {
      persistFn(treeId, { expanded: [] });
    }
    ensureSelection();
    return snapshot;
  }

  function restoreAll(snapshot) {
    viewState.restoreAll(snapshot);
    for (const id of model.toArray().map((n) => n.id)) {
      if (findGroup(id)) {
        syncGroupContainer(id);
        syncRowExpanded(id);
      }
    }
    if (persistFn) {
      persistFn(treeId, { expanded: [...snapshot] });
    }
    ensureSelection();
  }

  function collapseBranch(id) {
    viewState.collapseBranch(id);
    syncGroupContainer(id);
    syncRowExpanded(id);
    ensureSelection();
    if (persistFn) {
      persistFn(treeId, { expanded: [...viewState.expanded] });
    }
  }

  function findRow(id) {
    const safeId = String(id).replace(/"/g, '\\"');
    const row = root.querySelector(`[data-node-id="${safeId}"][role="treeitem"]`);
    if (row) {
      return row;
    }
    return null;
  }

  function findGroup(id) {
    const row = findRow(id);
    if (!row) {
      return null;
    }
    const group = row.parentElement.querySelector('ul[role="group"]');
    if (group) {
      return group;
    }
    return null;
  }

  function syncGroupContainer(id) {
    const group = findGroup(id);
    if (!group) {
      return;
    }
    animateGroup(group, viewState.isExpanded(id));
  }

  function syncRowExpanded(id) {
    const row = findRow(id);
    if (!row) {
      return;
    }
    const open = viewState.isExpanded(id);
    row.classList.toggle("tree-row-expanded", open);
    if (row.hasAttribute("aria-expanded")) {
      row.setAttribute("aria-expanded", open ? "true" : "false");
    }
  }

  /* Re-render the full tree. Used after view-state-only changes that affect
     visibility (e.g. filter toggles). */
  function renderTreeFn() {
    renderTree(root, viewState, model, regions, markPressed);
    ensureSelection();
    if (typeof options.onRender === "function") {
      options.onRender();
    }
  }

  function patchNode(id, updates) {
    const node = model.patch([updates.id ? updates : { id, ...updates }]);
    const row = findRow(id);
    if (!row) {
      return false;
    }
    const computed = { ...model.get(id) };
    computed.level = model.depth(id);
    computed.expanded = viewState.isExpanded(id);
    computed.selected = viewState.selected === id;
    const patched = patchRow(computed, row);
    paintRowMarks(row, marksOf(model.get(id)), row.ownerDocument);
    placeTreeMarks(row);
    return patched;
  }

  function getRow(id) {
    return findRow(id);
  }

  function setRowMenu(getItems) {
    rowMenuProvider = typeof getItems === "function" ? getItems : null;
    return () => {
      rowMenuProvider = null;
    };
  }

  function getNode(id) {
    return model.get(id);
  }

  function getRootIds() {
    return model.rootIds();
  }

  function isExpanded(id) {
    return viewState.isExpanded(id);
  }

  function isSelected(id) {
    return viewState.selected === id;
  }

  function isRootVisible(id) {
    return viewState.isRootVisible(id);
  }

  renderTreeFn();

  return {
    container: root,
    model,
    viewState,
    select,
    focus,
    toggleExpand,
    expand,
    collapse,
    patch,
    patchNode,
    remove,
    setNodes,
    collapseAllReset,
    collapseAllRemember,
    expandAll,
    setMarkFilter,
    restoreAll,
    collapseBranch,
    getNode,
    getRootIds,
    getRow,
    render: renderTreeFn,
    isExpanded,
    isSelected,
    isRootVisible,
    onSelect(cb) {
      selectionCallbacks.push(cb);
      return () => {
        const idx = selectionCallbacks.indexOf(cb);
        if (idx >= 0) {
          selectionCallbacks.splice(idx, 1);
        }
      };
    },
    onExpand(cb) {
      expandCallbacks.push(cb);
      return () => {
        const idx = expandCallbacks.indexOf(cb);
        if (idx >= 0) {
          expandCallbacks.splice(idx, 1);
        }
      };
    },
    setRowMenu,
    destroy() {
      root.remove();
      selectionCallbacks = [];
      expandCallbacks = [];
      rowMenuProvider = null;
    },
    serialize() {
      return viewState.serialize();
    },
  };
}
