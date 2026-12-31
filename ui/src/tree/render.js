/* Tree renderer module. Renders nodes as a static tree with configurable
   row regions. Outside data (labels, counts) is set via textContent, never
   innerHTML. The renderer owns DOM only; it does not fetch nodes. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconClass as registryIcon, iconNode, registryEntry } from "../common/icons/registry.js";
import { accountSwatch } from "../settings/account-icon.js";

export const DEFAULT_REGIONS = ["leading", "label", "status", "count", "trailing"];

const REGION_CLASSES = {
  leading: "tree-row-leading",
  label: "tree-row-label",
  status: "tree-row-status",
  count: "tree-row-count",
  hover: "tree-row-hover",
  trailing: "tree-row-trailing",
};

const ICON_MAP = {
  account: registryIcon("tree.account"),
  mailbox: registryIcon("tree.mailbox"),
  folder: registryIcon("tree.folder"),
  calendar: registryIcon("tree.calendar"),
  addressbook: registryIcon("tree.addressbook"),
  group: registryIcon("tree.group"),
};

const STATE_ICONS = {
  error: registryIcon("tree.error"),
};

const SWATCH_MAP = {
  1: "tree-row-swatch tree-row-swatch-1",
  2: "tree-row-swatch tree-row-swatch-2",
};

const HEX_COLOR = /^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/;

function text(node, key) {
  const value = node[key];
  return value === null || value === undefined ? "" : String(value);
}

function createIcon(className, label) {
  const icon = document.createElement("i");
  icon.className = className || "icon";
  icon.classList.add("icon", "fa-fw");
  icon.setAttribute("aria-hidden", "true");
  if (label) {
    icon.setAttribute("data-pav-tip", label);
  }
  return icon;
}

function regionEl(kind, node, content) {
  const span = document.createElement("span");
  span.className = REGION_CLASSES[kind];
  span.setAttribute("data-region", kind);
  if (content) {
    span.append(content);
  }
  return span;
}

function keyedIcon(key) {
  if (typeof key !== "string" || key === "" || !registryEntry(key)) {
    return null;
  }
  return iconNode(key, { icons: appliedIcons(), documentRef: document });
}

function buildLeadingIcon(node) {
  if (node.iconOnSwatch === true) {
    const color = typeof node.swatch === "string" && HEX_COLOR.test(node.swatch) ? node.swatch : "";
    const mark = accountSwatch({
      icon: typeof node.iconHtml === "string" ? node.iconHtml : "",
      color,
    }, document);
    mark.classList.add("tree-account-mark");
    return mark;
  }
  if (typeof node.iconHtml === "string" && node.iconHtml !== "") {
    const painted = paintIcon(node.iconHtml, document);
    const paintedNode = painted.ok ? painted.fragment.firstElementChild : null;
    if (paintedNode) {
      paintedNode.classList.add("icon", "fa-fw");
      paintedNode.setAttribute("aria-hidden", "true");
      return paintedNode;
    }
  }
  const keyed = keyedIcon(node.iconKey);
  if (keyed) {
    return keyed;
  }
  const iconClass = node.icon || ICON_MAP[node.kind] || "fa-solid fa-circle";
  const icon = createIcon(iconClass);
  if (typeof node.iconKey === "string" && node.iconKey !== "") {
    icon.setAttribute("data-icon-key", node.iconKey);
  }
  return icon;
}

function leadingGlyph(row) {
  const region = row.querySelector("[data-region='leading']");
  if (!region) {
    return null;
  }
  for (const child of region.children) {
    if (child.classList.contains("tree-row-disclosure") || child.classList.contains("tree-row-swatch")) {
      continue;
    }
    return child;
  }
  return null;
}

/* One Disclosure glyph. CSS turns it 90 degrees while the row is open. */
function buildDisclosure(node) {
  if (!node.hasChildren) {
    return null;
  }
  const icon = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef: document });
  if (!icon) {
    return null;
  }
  icon.classList.add("tree-row-disclosure");
  icon.setAttribute("data-pav-tip", "Disclosure");
  return icon;
}

/* Every row reserves one column for the arrow, empty on a leaf, so the
   icons beside it share one vertical line. The column width is the indent. */
function buildDisclosureSlot(node) {
  const slot = document.createElement("span");
  slot.className = "tree-row-disclosure-slot";
  slot.setAttribute("aria-hidden", "true");
  const disclosure = buildDisclosure(node);
  if (disclosure) {
    slot.append(disclosure);
  }
  return slot;
}

function buildSwatch(node) {
  if (node.iconOnSwatch === true || !node.swatch) {
    return null;
  }
  const span = document.createElement("span");
  span.setAttribute("aria-hidden", "true");
  const className = SWATCH_MAP[node.swatch];
  if (className) {
    span.className = className;
    return span;
  }
  if (typeof node.swatch === "string" && HEX_COLOR.test(node.swatch)) {
    span.className = "tree-row-swatch tree-row-swatch-color";
    span.style.backgroundColor = node.swatch;
    return span;
  }
  return null;
}

function buildLabel(node) {
  const span = document.createElement("span");
  span.className = "tree-row-text";
  span.textContent = text(node, "label");
  return span;
}

function isErrorState(state) {
  return (
    state === "error" ||
    state === "offline" ||
    state === "locked" ||
    (typeof state === "string" && state.startsWith("error:"))
  );
}

function syncTurnOf(node) {
  const turn = node.syncTurn;
  if (!Number.isFinite(turn)) {
    return null;
  }
  return Math.max(0, Math.min(100, turn));
}

function turnCss(turn) {
  if (turn === null || turn <= 0) {
    return "0%";
  }
  const rounded = Math.round(Math.min(100, turn) * 10) / 10;
  return `${rounded}%`;
}

function syncTipOf(node) {
  if (typeof node.syncTip === "string" && node.syncTip !== "") {
    return node.syncTip;
  }
  const turn = syncTurnOf(node);
  if (turn === null) {
    return "Syncing";
  }
  return `${Math.round(turn)}%`;
}

function applySyncPie(pie, node) {
  pie.style.setProperty("--pav-sync-turn", turnCss(syncTurnOf(node)));
  pie.setAttribute("data-pav-tip", syncTipOf(node));
}

function buildSyncPie(node) {
  const pie = document.createElement("span");
  pie.className = "tree-sync-pie";
  pie.setAttribute("aria-hidden", "true");
  applySyncPie(pie, node);
  return pie;
}

function buildStatusIcon(node) {
  if (node.state === "syncing") {
    return buildSyncPie(node);
  }
  const state = node.state || "idle";
  if (isErrorState(state) || (typeof node.stateIcon === "string" && node.stateIcon !== "")) {
    const keyed = keyedIcon("mail.role.error");
    if (keyed) {
      keyed.setAttribute("data-pav-tip", state);
      return keyed;
    }
  }
  const iconClass = node.stateIcon || STATE_ICONS[state];
  if (!iconClass) {
    return null;
  }
  const icon = createIcon(iconClass, state);
  icon.classList.add("icon");
  return icon;
}

/* Group digits by three. The tree does not follow the OS locale. */
function formatCount(value) {
  const n = Math.trunc(Number(value));
  if (!Number.isFinite(n)) {
    return "";
  }
  const sign = n < 0 ? "-" : "";
  const body = String(Math.abs(n)).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
  return sign + body;
}

function buildTotalCount(node) {
  const span = document.createElement("span");
  span.className = "tree-row-count-total";
  paintTotalCount(span, node.total);
  return span;
}

function paintTotalCount(span, total) {
  const n = typeof total === "number" && Number.isFinite(total) ? Math.trunc(total) : 0;
  if (n === 0) {
    span.textContent = "";
    span.removeAttribute("aria-label");
    return;
  }
  const text = formatCount(n);
  span.textContent = text;
  span.setAttribute("aria-label", `${text} messages`);
}

/* Unread box. A positive count is filled. Zero keeps the same box with a border. */
function buildUnreadBadge(node) {
  const span = document.createElement("span");
  span.className = "tree-row-badge tree-row-badge-unread";
  paintUnreadBadge(span, node.unread);
  return span;
}

function paintUnreadBadge(span, unread) {
  const n = typeof unread === "number" && Number.isFinite(unread) ? Math.trunc(unread) : 0;
  if (n > 0) {
    const text = formatCount(n);
    span.textContent = text;
    span.classList.remove("tree-row-badge-unread-empty");
    span.setAttribute("aria-label", `${text} unread`);
    return;
  }
  span.textContent = "";
  span.classList.add("tree-row-badge-unread-empty");
  span.setAttribute("aria-label", "0 unread");
}

function buildCountContents(node) {
  const fragment = document.createDocumentFragment();
  /* Mail keeps the message-count column even when the total is zero.
     A node with unread and no total, such as a Contacts row, draws
     only the count badge. */
  if (typeof node.total === "number") {
    fragment.append(buildTotalCount(node));
    fragment.append(buildUnreadBadge(node));
  } else if (typeof node.unread === "number") {
    fragment.append(buildUnreadBadge(node));
  }
  return fragment;
}

function hasCount(node) {
  return typeof node.unread === "number" || typeof node.total === "number";
}

function buildSizeBadge(node) {
  const size = node.sizeBytes;
  if (size === null || size === undefined || size === "" || size === 0) {
    return null;
  }
  const span = document.createElement("span");
  span.className = "tree-row-badge tree-row-badge-size";
  span.textContent = formatSize(size);
  span.setAttribute("aria-label", formatSizeFull(size, node.sizeLabel === "recursive"));
  return span;
}

function formatSize(bytes) {
  const n = Number(bytes);
  if (!Number.isFinite(n) || n <= 0) {
    return "";
  }
  if (n >= 1073741824) {
    return `${(n / 1073741824).toFixed(1)} GB`;
  }
  if (n >= 1048576) {
    return `${(n / 1048576).toFixed(1)} MB`;
  }
  if (n >= 1024) {
    return `${(n / 1024).toFixed(1)} KB`;
  }
  return `${n} B`;
}

function formatSizeFull(bytes, recursive) {
  const label = recursive ? "recursive size" : "size";
  return `${formatSize(bytes)} ${label}`;
}

/* Hover metadata: recursive size only. The message count stays in the count region. */
function buildHoverRegion(node) {
  const size = buildSizeBadge(node);
  if (!size) {
    return null;
  }
  return regionEl("hover", node, size);
}

function buildRegion(kind, node) {
  if (kind === "leading") {
    const icon = buildLeadingIcon(node);
    const swatch = buildSwatch(node);
    const content = document.createDocumentFragment();
    if (swatch) {
      content.append(swatch);
    }
    content.append(icon);
    return regionEl("leading", node, content);
  }
  if (kind === "label") {
    return regionEl("label", node, buildLabel(node));
  }
  if (kind === "status") {
    const icon = buildStatusIcon(node);
    return icon ? regionEl("status", node, icon) : null;
  }
  if (kind === "count") {
    if (!hasCount(node)) {
      return null;
    }
    return regionEl("count", node, buildCountContents(node));
  }
  if (kind === "hover") {
    return buildHoverRegion(node);
  }
  if (kind === "trailing") {
    return regionEl("trailing", node, null);
  }
  return null;
}

const REGION_ORDER = ["leading", "label", "status", "count", "hover", "trailing"];

function placeRegion(row, kind, region) {
  const order = REGION_ORDER.indexOf(kind);
  const regions = row.querySelectorAll("[data-region]");
  for (const existing of regions) {
    const at = REGION_ORDER.indexOf(existing.getAttribute("data-region"));
    if (at > order) {
      existing.before(region);
      return;
    }
  }
  row.append(region);
}

function syncStatus(row, node) {
  const region = row.querySelector("[data-region='status']");
  if (node.state === "syncing") {
    const existing = region && region.querySelector(".tree-sync-pie");
    if (existing) {
      applySyncPie(existing, node);
    } else if (!region) {
      placeRegion(row, "status", regionEl("status", node, buildSyncPie(node)));
    } else {
      region.replaceChildren(buildSyncPie(node));
    }
    row.setAttribute("aria-busy", "true");
    return;
  }
  const icon = buildStatusIcon(node);
  if (!icon) {
    if (region) {
      region.remove();
    }
  } else if (!region) {
    placeRegion(row, "status", regionEl("status", node, icon));
  } else {
    region.replaceChildren(icon);
  }
  row.removeAttribute("aria-busy");
}

/* Patch a single rendered row to update badges/metadata without a full
   re-render. row is the DOM <button role="treeitem">. Returns true if the
   row was patched. */
export function patchRow(node, row) {
  if (!(row instanceof Element)) {
    return false;
  }
  const hoverRegion = row.querySelector("[data-region='hover']");

  if (typeof node.label === "string") {
    const textEl = row.querySelector(".tree-row-text");
    if (textEl) {
      textEl.textContent = node.label;
    }
  }

  if (
    node.iconOnSwatch === true ||
    (typeof node.iconHtml === "string" && node.iconHtml !== "") ||
    (typeof node.iconKey === "string" && node.iconKey !== "")
  ) {
    const current = leadingGlyph(row);
    const next = buildLeadingIcon(node);
    if (current && next) {
      current.replaceWith(next);
    }
  } else if (typeof node.icon === "string" && node.icon !== "") {
    const current = leadingGlyph(row);
    if (current && current.localName === "i") {
      current.className = node.icon;
      if (typeof node.iconKey === "string" && node.iconKey !== "") {
        current.setAttribute("data-icon-key", node.iconKey);
      }
    } else if (current) {
      current.replaceWith(buildLeadingIcon(node));
    }
  }

  /* Counts: a patch that omits a number leaves that column as it was. */
  const unread = node.unread;
  const total = node.total;
  if (typeof unread === "number" || typeof total === "number") {
    let countRegion = row.querySelector(":scope > [data-region='count']");
    if (!countRegion) {
      countRegion = regionEl("count", node, buildCountContents(node));
      placeRegion(row, "count", countRegion);
    } else {
      let totalEl = countRegion.querySelector(".tree-row-count-total");
      if (typeof total === "number") {
        if (!totalEl) {
          totalEl = buildTotalCount(node);
          countRegion.prepend(totalEl);
        } else {
          paintTotalCount(totalEl, total);
        }
      }
      let badge = countRegion.querySelector(".tree-row-badge-unread");
      if (!badge && (typeof unread === "number" || typeof total === "number")) {
        badge = buildUnreadBadge(node);
        countRegion.append(badge);
      } else if (badge && typeof unread === "number") {
        paintUnreadBadge(badge, unread);
      }
    }
  }

  /* Hover region: recursive size. The message count is not part of it. */
  const size = node.sizeBytes;
  const hasSize = size && size > 0;
  if (hoverRegion) {
    let sizeBadge = hoverRegion.querySelector(".tree-row-badge-size");
    if (hasSize) {
      if (!sizeBadge) {
        sizeBadge = buildSizeBadge(node);
        hoverRegion.append(sizeBadge);
      } else {
        sizeBadge.textContent = formatSize(size);
        sizeBadge.setAttribute("aria-label", formatSizeFull(size, node.sizeLabel === "recursive"));
      }
    } else if (typeof size === "number" && sizeBadge) {
      sizeBadge.remove();
    }
  } else if (hasSize) {
    const hover = buildHoverRegion(node);
    if (hover) {
      placeRegion(row, "hover", hover);
    }
  }

  /* State classes. A patch that omits unread leaves the unread mark. */
  if (typeof unread === "number") {
    const wasUnread = row.classList.contains("tree-row-unread");
    const isUnread = unread > 0;
    if (isUnread && !wasUnread) {
      row.classList.add("tree-row-unread");
    } else if (!isUnread && wasUnread) {
      row.classList.remove("tree-row-unread");
    }
  }

  const wasFavorite = row.classList.contains("tree-row-favorite");
  if (node.favorite) {
    if (!wasFavorite) {
      row.classList.add("tree-row-favorite");
    }
  } else if (wasFavorite) {
    row.classList.remove("tree-row-favorite");
  }

  if (node.state !== undefined) {
    syncStatus(row, node);
    const wasError = row.classList.contains("tree-row-error");
    const isError = isErrorState(node.state);
    if (isError && !wasError) {
      row.classList.add("tree-row-error");
    } else if (!isError && wasError) {
      row.classList.remove("tree-row-error");
    }
  }

  if (node.hasChildren && (node.expanded === true || node.expanded === false)) {
    row.classList.toggle("tree-row-expanded", node.expanded === true);
  }

  return true;
}

/* Render one row for a tree node. regions is the ordered list of region
   names. The row is a <button> with ARIA treeitem attributes. All outside
   data uses textContent; no HTML is parsed. */
export function renderRow(node, regions = DEFAULT_REGIONS) {
  const row = document.createElement("button");
  row.type = "button";
  row.setAttribute("role", "treeitem");
  row.id = node.id ? `tree-node-${node.id}` : "";
  if (node.id) {
    row.setAttribute("data-node-id", node.id);
  }
  if (node.kind) {
    row.setAttribute("data-node-kind", node.kind);
  }
  if (node.parentId) {
    row.setAttribute("data-parent-id", node.parentId);
  }
  row.setAttribute("aria-level", String(node.level || 1));
  const selected = node.selected === true;
  row.setAttribute("aria-selected", selected ? "true" : "false");
  if (node.hasChildren) {
    row.setAttribute("aria-expanded", node.expanded ? "true" : "false");
    if (node.expanded) {
      row.classList.add("tree-row-expanded");
    }
  }
  if (node.unread && node.unread > 0) {
    row.classList.add("tree-row-unread");
  }
  if (node.favorite) {
    row.classList.add("tree-row-favorite");
  }
  if (isErrorState(node.state)) {
    row.classList.add("tree-row-error");
  }
  if (node.state === "syncing") {
    row.setAttribute("aria-busy", "true");
  }
  if (node.disabled === true) {
    row.setAttribute("aria-disabled", "true");
  }

  row.append(buildDisclosureSlot(node));
  for (const kind of regions) {
    const region = buildRegion(kind, node);
    if (region) {
      row.append(region);
    }
  }

  return row;
}

/* Render a level of the tree. parent is the <ul> or container for this level.
   nodes are filtered by parentId. Returns a DocumentFragment. */
export function renderLevel(nodes, parentId, regions, depth = 0) {
  const fragment = document.createDocumentFragment();
  const children = nodes.filter((n) => (n.parentId || null) === (parentId || null));
  for (const node of children) {
    const li = document.createElement("li");
    li.setAttribute("data-node-id", node.id);
    if (node.kind) {
      li.setAttribute("data-node-kind", node.kind);
    }
    const computed = {
      ...node,
      level: depth + 1,
    };
    li.append(renderRow(computed, regions));
    if (computed.hasChildren) {
      const childContainer = document.createElement("ul");
      childContainer.setAttribute("role", "group");
      childContainer.setAttribute("aria-label", `${computed.label || node.id} children`);
      childContainer.classList.add("tree-group");
      if (!computed.expanded) {
        childContainer.classList.add("tree-group-collapsed");
      } else {
        childContainer.classList.add("tree-group-expanded");
      }
      childContainer.append(renderLevel(nodes, node.id, regions, depth + 1));
      li.append(childContainer);
    }
    fragment.append(li);
  }
  return fragment;
}

/* Create a tree element bound to a container, with placeholder nodes.
   options.regions controls the row region order. Returns { render, update,
   patchRow }. */
export function createTree(container, nodes, options = {}) {
  const regions = options.regions || DEFAULT_REGIONS;
  const root = document.createElement("ul");
  root.className = "tree";
  root.setAttribute("role", "tree");
  root.setAttribute("aria-label", options.label || "Navigation");
  let current = Array.isArray(nodes) ? nodes.slice() : [];
  container.append(root);

  function render() {
    root.replaceChildren();
    root.append(renderLevel(current, null, regions, 0));
  }

  render();

  return {
    container: root,
    render,
    update(newNodes) {
      current = Array.isArray(newNodes) ? newNodes.slice() : [];
      render();
    },
    destroy() {
      root.remove();
    },
  };
}


