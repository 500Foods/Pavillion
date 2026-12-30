/* Move destination. The mailbox tree engine, every account and its folders.
   Outside data is textContent. The window uses the app theme so the tree
   tokens stay readable inside a dialog. */

import { createTreeController } from "../tree/tree.js";

const ROLE_KEYS = {
  inbox: "mail.role.inbox",
  drafts: "mail.role.drafts",
  sent: "mail.role.sent",
  archive: "mail.role.archive",
  junk: "mail.role.junk",
  trash: "mail.role.trash",
};

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function roleKey(role) {
  return ROLE_KEYS[role] || "mail.role.folder";
}

function parentKey(node) {
  if (!node || node.parentId === null || node.parentId === undefined || node.parentId === "") {
    return null;
  }
  return node.parentId;
}

function accountFromMailboxId(id) {
  const raw = textOf(id);
  if (!raw.startsWith("mbx:")) {
    return "";
  }
  const rest = raw.slice(4);
  const slash = rest.indexOf("/");
  const colon = rest.lastIndexOf(":");
  if (slash <= 0 || colon <= slash) {
    return "";
  }
  return rest.slice(0, slash);
}

function accountIdOf(node, byId) {
  let current = node;
  const seen = new Set();
  while (current && typeof current.id === "string" && !seen.has(current.id)) {
    seen.add(current.id);
    if (current.kind === "account") {
      return current.id;
    }
    const parentId = parentKey(current);
    if (parentId === null) {
      break;
    }
    const parent = byId.get(parentId);
    if (!parent) {
      break;
    }
    current = parent;
  }
  return accountFromMailboxId(node && node.id);
}

function listedNodes(nodes) {
  const list = [];
  const byId = new Map();
  for (const node of Array.isArray(nodes) ? nodes : []) {
    if (!node || (node.kind !== "account" && node.kind !== "mailbox")) {
      continue;
    }
    if (typeof node.id !== "string" || node.id === "" || byId.has(node.id)) {
      continue;
    }
    byId.set(node.id, node);
    list.push(node);
  }
  return { list, byId };
}

function blockedIds(moving, list) {
  const blocked = new Set([moving.id]);
  const parentId = parentKey(moving);
  if (parentId) {
    blocked.add(parentId);
  }
  const children = new Map();
  for (const node of list) {
    const parent = parentKey(node);
    if (parent === null) {
      continue;
    }
    if (!children.has(parent)) {
      children.set(parent, []);
    }
    children.get(parent).push(node.id);
  }
  const pending = [moving.id];
  while (pending.length > 0) {
    const id = pending.pop();
    for (const childId of children.get(id) || []) {
      if (blocked.has(childId)) {
        continue;
      }
      blocked.add(childId);
      pending.push(childId);
    }
  }
  return blocked;
}

/* Rows the move can land on. Folder move stays inside its account: the
   account itself is the account root, and the folder, anything inside it,
   and the place it already sits are visible but not choosable. Message
   move can land on any folder. An account row is never a message destination. */
export function destinationNodes(nodes, options = {}) {
  const { list, byId } = listedNodes(nodes);
  const mode = options.mode === "message" || options.mode === "tree" ? options.mode : "folder";
  const movingId = textOf(options.movingId);
  const numbers = new Map();
  const icons = new Map();
  for (const account of Array.isArray(options.accounts) ? options.accounts : []) {
    if (!account || typeof account.id !== "string") {
      continue;
    }
    if (typeof account.number === "string" && account.number !== "") {
      numbers.set(account.id, account.number);
    }
    icons.set(account.id, typeof account.icon === "string" ? account.icon : "");
  }
  const moving = mode === "folder" && movingId !== "" ? byId.get(movingId) : null;
  const blocked = moving ? blockedIds(moving, list) : new Set();
  const homeId = moving ? accountIdOf(moving, byId) : "";
  const childCount = new Map();
  const prepared = list.map((node) => {
    const parentId = parentKey(node);
    const known = parentId !== null && byId.has(parentId);
    return { node, parentId: known ? parentId : null };
  });
  for (const item of prepared) {
    if (item.parentId) {
      childCount.set(item.parentId, (childCount.get(item.parentId) || 0) + 1);
    }
  }
  return prepared.map((item) => {
    const next = { ...item.node, parentId: item.parentId };
    delete next.disabled;
    next.hasChildren = (childCount.get(next.id) || 0) > 0;
    if (typeof next.order !== "number") {
      next.order = 0;
    }
    if (next.kind === "account") {
      const name = textOf(next.label) || next.id;
      const number = numbers.get(next.id);
      next.label = number ? `${number} ${name}` : name;
      next.iconKey = "";
      next.iconHtml = icons.get(next.id) || "";
      next.iconOnSwatch = true;
    } else {
      next.label = textOf(next.label) || next.id;
      next.iconKey = roleKey(next.role);
    }
    if (mode !== "tree") {
      const choosable = mode === "message"
        ? next.kind === "mailbox"
        : !blocked.has(next.id) && homeId !== "" && accountIdOf(next, byId) === homeId;
      if (!choosable) {
        next.disabled = true;
      }
    }
    return next;
  });
}

/* Open every account, plus the folders above the one being moved, so the
   first level and that path are on screen. Deeper folders stay closed. */
export function expandIds(nodes, movingId) {
  const { list, byId } = listedNodes(nodes);
  const ids = [];
  for (const node of list) {
    if (node.kind === "account") {
      ids.push(node.id);
    }
  }
  let current = textOf(movingId) !== "" ? byId.get(movingId) : null;
  const seen = new Set();
  while (current && !seen.has(current.id)) {
    seen.add(current.id);
    const parentId = parentKey(current);
    if (parentId === null || !byId.has(parentId)) {
      break;
    }
    if (!ids.includes(parentId)) {
      ids.push(parentId);
    }
    current = byId.get(parentId);
  }
  return ids;
}

function show(dialog) {
  if (typeof dialog.showModal === "function") {
    try {
      dialog.showModal();
      return;
    } catch {
      /* jsdom lands here. The open attribute still displays it. */
    }
  }
  dialog.setAttribute("open", "");
}

function shownRows(tree) {
  return [...tree.container.querySelectorAll('[role="treeitem"]')].filter((row) => !row.closest(".tree-group-collapsed"));
}

function onDisclosure(row, event) {
  const disclosure = row.querySelector(".tree-row-disclosure");
  if (!disclosure) {
    return false;
  }
  const box = disclosure.getBoundingClientRect();
  return box.width > 0 && box.height > 0
    && event.clientX >= box.left && event.clientX <= box.right
    && event.clientY >= box.top && event.clientY <= box.bottom;
}

export function openFolderPicker(options = {}) {
  const doc = options.document || globalThis.document;
  const root = options.root || doc.querySelector(".pav-root") || doc.body;
  const title = textOf(options.title) || "Move";
  const nodes = destinationNodes(options.nodes, options);
  return new Promise((resolve) => {
    const dialog = doc.createElement("dialog");
    dialog.className = "pav-dialog pav-folder-picker";
    const heading = doc.createElement("h2");
    heading.className = "pav-dialog-title";
    heading.id = "pav-folder-picker-title";
    heading.textContent = title;
    dialog.append(heading);
    dialog.setAttribute("aria-labelledby", heading.id);

    const host = doc.createElement("div");
    host.className = "pav-folder-picker-tree";
    dialog.append(host);

    const form = doc.createElement("form");
    form.className = "pav-dialog-actions";
    const cancel = doc.createElement("button");
    cancel.type = "button";
    cancel.className = "pav-dialog-cancel";
    cancel.textContent = "Cancel";
    const ok = doc.createElement("button");
    ok.type = "submit";
    ok.className = "pav-dialog-ok";
    ok.textContent = "Move";
    ok.disabled = true;
    form.append(cancel, ok);
    dialog.append(form);
    root.append(dialog);

    let tree = null;
    let settled = false;

    function selectedNode() {
      if (!tree) {
        return null;
      }
      const id = tree.viewState.selected;
      return typeof id === "string" && id !== "" ? tree.getNode(id) : null;
    }

    function choosable(node) {
      return Boolean(node && node.disabled !== true);
    }

    function syncMove() {
      ok.disabled = !choosable(selectedNode());
    }

    function syncTab() {
      if (!tree) {
        return;
      }
      const selected = tree.viewState.selected;
      for (const row of tree.container.querySelectorAll('[role="treeitem"]')) {
        row.tabIndex = row.dataset.nodeId === selected ? 0 : -1;
      }
    }

    function finish(id) {
      if (settled) {
        return;
      }
      settled = true;
      dialog.removeEventListener("cancel", onCancel);
      dialog.removeEventListener("keydown", onKey);
      if (tree) {
        tree.destroy();
        tree = null;
      }
      try {
        if (typeof dialog.close === "function") {
          dialog.close();
        }
      } catch {
        dialog.removeAttribute("open");
      }
      dialog.remove();
      resolve(id);
    }

    function onCancel(event) {
      event.preventDefault();
      finish(null);
    }

    function moveBy(delta) {
      const rows = shownRows(tree);
      if (rows.length === 0) {
        return;
      }
      const current = tree.viewState.selected;
      let index = rows.findIndex((row) => row.dataset.nodeId === current);
      if (index < 0) {
        index = delta > 0 ? -1 : 0;
      }
      const next = rows[index + delta];
      if (!next || !next.dataset.nodeId) {
        return;
      }
      tree.select(next.dataset.nodeId);
      next.focus();
    }

    function onKey(event) {
      if (event.key === "Escape") {
        event.preventDefault();
        event.stopPropagation();
        finish(null);
        return;
      }
      if (event.key === "ArrowDown" || event.key === "ArrowUp") {
        event.preventDefault();
        moveBy(event.key === "ArrowDown" ? 1 : -1);
        return;
      }
      if (event.key === "ArrowRight" || event.key === "ArrowLeft") {
        const id = tree && tree.viewState.selected;
        if (!id) {
          return;
        }
        event.preventDefault();
        const node = tree.getNode(id);
        if (event.key === "ArrowRight") {
          if (node && node.hasChildren && !tree.isExpanded(id)) {
            tree.expand(id);
          } else if (node && node.hasChildren) {
            const child = tree.model.children(id)[0];
            if (child) {
              tree.select(child.id);
              const row = tree.getRow(child.id);
              if (row) {
                row.focus();
              }
            }
          }
          return;
        }
        if (node && node.hasChildren && tree.isExpanded(id)) {
          tree.collapse(id);
          return;
        }
        const parentId = node && node.parentId;
        if (parentId) {
          tree.select(parentId);
          const row = tree.getRow(parentId);
          if (row) {
            row.focus();
          }
        }
        return;
      }
      if (event.key === "Tab") {
        const items = [...dialog.querySelectorAll("button")].filter((el) => !el.disabled && el.tabIndex >= 0);
        if (items.length === 0) {
          event.preventDefault();
          return;
        }
        const active = dialog.ownerDocument.activeElement;
        const index = items.indexOf(active);
        event.preventDefault();
        const next = event.shiftKey
          ? items[(index <= 0 ? items.length : index) - 1]
          : items[(index + 1) % items.length];
        next.focus();
        return;
      }
      if (event.key !== "Enter") {
        return;
      }
      const target = event.target;
      if (target instanceof Element && (target.classList.contains("pav-dialog-cancel") || target.classList.contains("pav-dialog-ok"))) {
        return;
      }
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    }

    function onClick(event) {
      const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
      if (!button || !tree || !tree.container.contains(button)) {
        return;
      }
      const nodeId = button.dataset.nodeId;
      if (!nodeId) {
        return;
      }
      if (event.detail > 1) {
        const node = tree.getNode(nodeId);
        if (choosable(node)) {
          event.preventDefault();
          finish(nodeId);
        }
        return;
      }
      if (onDisclosure(button, event)) {
        tree.toggleExpand(nodeId);
        return;
      }
      tree.select(nodeId);
      button.focus();
    }

    tree = createTreeController(host, {
      id: "folder-picker",
      label: title,
      nodes,
      state: { expanded: expandIds(nodes, options.movingId) },
      regions: ["leading", "label"],
      onRender() {
        syncTab();
      },
    });
    tree.onSelect(() => {
      syncTab();
      syncMove();
    });
    syncTab();
    syncMove();

    host.addEventListener("click", onClick);
    dialog.addEventListener("cancel", onCancel);
    dialog.addEventListener("keydown", onKey);
    cancel.addEventListener("click", () => finish(null));
    ok.addEventListener("click", (event) => {
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    });
    form.addEventListener("submit", (event) => {
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    });
    show(dialog);
    const current = tree.getRow(tree.viewState.selected);
    if (current) {
      current.focus();
    } else {
      cancel.focus();
    }
  });
}
