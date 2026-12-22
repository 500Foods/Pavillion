/* Radial menu: marks at 9–2, actions at 3–8. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { MARK_LABELS, MARKS, marksOf } from "./marks.js";

const ACTIONS = [
  { id: "move", label: "Move", icon: "row.move" },
  { id: "copy", label: "Copy", icon: "row.copy" },
  { id: "reply", label: "Reply", icon: "row.reply" },
  { id: "forward", label: "Forward", icon: "row.forward" },
  { id: "delete", label: "Delete", icon: "row.delete" },
  { id: "reload", label: "Reload", icon: "row.reload" },
];

const MARK_HOURS = [9, 10, 11, 12, 1, 2];
const ACTION_HOURS = [3, 4, 5, 6, 7, 8];
const FADE_MS = 120;

let openMenu = null;
let fadeTimer = 0;
let leaveDoc = null;
let downDoc = null;

function paint(button, key, doc) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    button.append(icon);
  }
}

function reducedMotion(doc) {
  const view = doc.defaultView || globalThis;
  return Boolean(view.matchMedia && view.matchMedia("(prefers-reduced-motion: reduce)").matches);
}

function detachDoc() {
  if (!leaveDoc) {
    return;
  }
  const doc = leaveDoc.ownerDocument || globalThis.document;
  doc.removeEventListener("pointermove", leaveDoc, true);
  doc.removeEventListener("pointerdown", downDoc, true);
  leaveDoc = null;
  downDoc = null;
}

function dropMenu() {
  if (fadeTimer) {
    clearTimeout(fadeTimer);
    fadeTimer = 0;
  }
  detachDoc();
  if (openMenu) {
    openMenu.remove();
    openMenu = null;
  }
}

function closeOpen(immediate) {
  if (!openMenu) {
    return;
  }
  const menu = openMenu;
  const doc = menu.ownerDocument || globalThis.document;
  detachDoc();
  if (immediate || reducedMotion(doc)) {
    dropMenu();
    return;
  }
  menu.classList.remove("is-open");
  menu.classList.add("is-fading");
  fadeTimer = setTimeout(() => {
    if (openMenu === menu) {
      dropMenu();
    }
  }, FADE_MS);
}

export function closeRadialMenu() {
  closeOpen(true);
}

function pointOf(anchor, options) {
  if (typeof options.x === "number" && typeof options.y === "number") {
    return { x: options.x, y: options.y };
  }
  const rect = anchor && typeof anchor.getBoundingClientRect === "function"
    ? anchor.getBoundingClientRect()
    : { left: 0, top: 0, width: 0, height: 0 };
  return { x: rect.left + rect.width / 2, y: rect.top + rect.height / 2 };
}

function outerRadius(menu) {
  const raw = getComputedStyle(menu).getPropertyValue("--pav-radial-outer").trim();
  const n = Number.parseFloat(raw);
  if (Number.isFinite(n) && n > 0) {
    const unit = raw.endsWith("rem") ? Number.parseFloat(getComputedStyle(menu).fontSize) || 16 : 1;
    return n * (raw.endsWith("rem") ? unit : 1);
  }
  return 72;
}

export function openRadialMenu(anchor, row, options = {}) {
  const doc = (anchor && anchor.ownerDocument) || globalThis.document;
  dropMenu();
  const menu = doc.createElement("div");
  menu.className = "pav-radial";
  menu.setAttribute("role", "menu");
  menu.setAttribute("aria-label", "Row menu");
  const have = new Set(marksOf(row));

  const disc = doc.createElement("div");
  disc.className = "pav-radial-disc";
  disc.setAttribute("aria-hidden", "true");
  menu.append(disc);

  MARKS.forEach((name, index) => {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "pav-radial-item pav-radial-mark";
    button.dataset.mark = name;
    button.dataset.hour = String(MARK_HOURS[index]);
    button.setAttribute("role", "menuitemcheckbox");
    button.setAttribute("aria-checked", have.has(name) ? "true" : "false");
    button.setAttribute("aria-label", MARK_LABELS[name]);
    button.style.setProperty("--pav-radial-h", String(MARK_HOURS[index]));
    paint(button, `filter.${name}`, doc);
    button.addEventListener("click", (event) => {
      event.preventDefault();
      event.stopPropagation();
      const on = button.getAttribute("aria-checked") !== "true";
      button.setAttribute("aria-checked", on ? "true" : "false");
      if (typeof options.onMark === "function") {
        options.onMark(name, on);
      }
    });
    menu.append(button);
  });

  ACTIONS.forEach((spec, index) => {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "pav-radial-item pav-radial-action";
    button.dataset.action = spec.id;
    button.dataset.hour = String(ACTION_HOURS[index]);
    button.setAttribute("role", "menuitem");
    button.setAttribute("aria-label", spec.label);
    button.disabled = true;
    button.style.setProperty("--pav-radial-h", String(ACTION_HOURS[index]));
    paint(button, spec.icon, doc);
    menu.append(button);
  });

  const at = pointOf(anchor, options);
  menu.style.left = `${Math.round(at.x)}px`;
  menu.style.top = `${Math.round(at.y)}px`;
  const host = (anchor && typeof anchor.closest === "function" && anchor.closest(".pav-root")) || doc.body;
  host.append(menu);
  openMenu = menu;

  const show = () => {
    if (openMenu === menu) {
      menu.classList.add("is-open");
    }
  };
  if (reducedMotion(doc)) {
    show();
  } else {
    requestAnimationFrame(show);
  }

  leaveDoc = (event) => {
    if (!openMenu || openMenu !== menu) {
      return;
    }
    const dx = event.clientX - at.x;
    const dy = event.clientY - at.y;
    if ((dx * dx) + (dy * dy) > outerRadius(menu) ** 2) {
      closeOpen(false);
    }
  };
  downDoc = (event) => {
    if (!openMenu || openMenu !== menu) {
      return;
    }
    if (event.target instanceof Node && menu.contains(event.target)) {
      if (event.target === disc || event.target === menu) {
        closeOpen(false);
      }
      return;
    }
    closeOpen(false);
  };
  disc.addEventListener("click", (event) => {
    event.preventDefault();
    event.stopPropagation();
    closeOpen(false);
  });
  doc.addEventListener("pointermove", leaveDoc, true);
  doc.addEventListener("pointerdown", downDoc, true);
  return menu;
}

export function paintRowMarks(rowEl, marks, doc) {
  if (!rowEl) {
    return;
  }
  let host = rowEl.querySelector(".pav-row-marks");
  if (!host) {
    host = (doc || rowEl.ownerDocument).createElement("span");
    host.className = "pav-row-marks";
    rowEl.append(host);
  }
  host.replaceChildren();
  for (const name of marksOf({ marks })) {
    const icon = iconNode(`filter.${name}`, { icons: appliedIcons(), documentRef: doc || rowEl.ownerDocument });
    if (icon) {
      icon.classList.add("pav-row-mark");
      icon.setAttribute("aria-hidden", "true");
      host.append(icon);
    }
  }
}

export function bindRowMenu(root, options = {}) {
  const doc = root.ownerDocument || globalThis.document;
  const rowSel = options.rowSelector || "[role='treeitem'], .tabulator-row";

  function rowFrom(target) {
    return target instanceof Element ? target.closest(rowSel) : null;
  }

  function openFor(row, event) {
    if (!row || typeof options.rowData !== "function") {
      return;
    }
    const data = options.rowData(row);
    if (!data) {
      return;
    }
    const point = event && typeof event.clientX === "number"
      ? { x: event.clientX, y: event.clientY }
      : {};
    openRadialMenu(row, data, {
      ...point,
      onMark(name, on) {
        if (typeof options.onMark === "function") {
          options.onMark(data, name, on);
        }
      },
    });
  }

  function onShiftClick(event) {
    if (!event.shiftKey || event.button !== 0) {
      return;
    }
    const row = rowFrom(event.target);
    if (!row || !root.contains(row)) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    openFor(row, event);
  }

  function onContext(event) {
    const row = rowFrom(event.target);
    if (!row || !root.contains(row)) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    openFor(row, event);
  }

  function onKey(event) {
    const menuKey = event.key === "ContextMenu" || event.key === "Menu" || (event.key === "F10" && event.shiftKey);
    if (!menuKey) {
      return;
    }
    const selected = typeof options.selectedRow === "function" ? options.selectedRow() : null;
    if (!selected) {
      return;
    }
    event.preventDefault();
    openFor(selected, null);
  }

  root.addEventListener("click", onShiftClick, true);
  root.addEventListener("contextmenu", onContext);
  root.addEventListener("keydown", onKey);

  return {
    openSelected() {
      const selected = typeof options.selectedRow === "function" ? options.selectedRow() : null;
      openFor(selected, null);
    },
    stop() {
      root.removeEventListener("click", onShiftClick, true);
      root.removeEventListener("contextmenu", onContext);
      root.removeEventListener("keydown", onKey);
      closeRadialMenu();
    },
  };
}
