/* Radial menu: six marks on the left, six placeholder actions on the right. */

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

let openMenu = null;

function paint(button, key, doc) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    button.append(icon);
  }
}

function closeOpen() {
  if (openMenu) {
    openMenu.remove();
    openMenu = null;
  }
}

export function closeRadialMenu() {
  closeOpen();
}

export function openRadialMenu(anchor, row, options = {}) {
  const doc = (anchor && anchor.ownerDocument) || globalThis.document;
  closeOpen();
  const menu = doc.createElement("div");
  menu.className = "pav-radial";
  menu.setAttribute("role", "menu");
  menu.setAttribute("aria-label", "Row menu");
  const have = new Set(marksOf(row));

  MARKS.forEach((name, index) => {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "pav-radial-item pav-radial-mark";
    button.dataset.mark = name;
    button.setAttribute("role", "menuitemcheckbox");
    button.setAttribute("aria-checked", have.has(name) ? "true" : "false");
    button.setAttribute("aria-label", MARK_LABELS[name]);
    button.style.setProperty("--pav-radial-i", String(index));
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
    button.setAttribute("role", "menuitem");
    button.setAttribute("aria-label", spec.label);
    button.disabled = true;
    button.style.setProperty("--pav-radial-i", String(index));
    paint(button, spec.icon, doc);
    menu.append(button);
  });

  const rect = anchor.getBoundingClientRect();
  menu.style.left = `${Math.round(rect.left + rect.width / 2)}px`;
  menu.style.top = `${Math.round(rect.top + rect.height / 2)}px`;
  const host = (anchor && typeof anchor.closest === "function" && anchor.closest(".pav-root")) || doc.body;
  host.append(menu);
  openMenu = menu;

  function onDoc(event) {
    if (openMenu && event.target instanceof Node && !openMenu.contains(event.target)) {
      closeOpen();
      doc.removeEventListener("pointerdown", onDoc, true);
    }
  }
  doc.addEventListener("pointerdown", onDoc, true);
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
  let hoverBtn = null;

  function rowFrom(target) {
    return target instanceof Element ? target.closest(rowSel) : null;
  }

  function ensureButton(row) {
    if (!hoverBtn) {
      hoverBtn = doc.createElement("button");
      hoverBtn.type = "button";
      hoverBtn.className = "pav-row-menu";
      hoverBtn.setAttribute("aria-label", "Row menu");
      paint(hoverBtn, "row.menu", doc);
    }
    if (hoverBtn.parentNode !== row) {
      row.append(hoverBtn);
    }
  }

  function openFor(row) {
    if (!row || typeof options.rowData !== "function") {
      return;
    }
    const data = options.rowData(row);
    if (!data) {
      return;
    }
    ensureButton(row);
    openRadialMenu(hoverBtn, data, {
      onMark(name, on) {
        if (typeof options.onMark === "function") {
          options.onMark(data, name, on);
        }
      },
    });
  }

  function onOver(event) {
    const row = rowFrom(event.target);
    if (row && root.contains(row)) {
      ensureButton(row);
    }
  }

  function onClick(event) {
    const button = event.target instanceof Element ? event.target.closest(".pav-row-menu") : null;
    if (!button || !root.contains(button)) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    openFor(button.closest(rowSel));
  }

  function onContext(event) {
    if (options.contextOpensRadial === false) {
      return;
    }
    const row = rowFrom(event.target);
    if (!row || !root.contains(row)) {
      return;
    }
    event.preventDefault();
    openFor(row);
  }

  function onKey(event) {
    if (event.key !== "ContextMenu" && event.key !== "Menu") {
      return;
    }
    const selected = typeof options.selectedRow === "function" ? options.selectedRow() : null;
    if (!selected) {
      return;
    }
    event.preventDefault();
    openFor(selected);
  }

  root.addEventListener("pointerover", onOver);
  root.addEventListener("click", onClick);
  root.addEventListener("contextmenu", onContext);
  root.addEventListener("keydown", onKey);

  return {
    openSelected() {
      const selected = typeof options.selectedRow === "function" ? options.selectedRow() : null;
      openFor(selected);
    },
    stop() {
      root.removeEventListener("pointerover", onOver);
      root.removeEventListener("click", onClick);
      root.removeEventListener("contextmenu", onContext);
      root.removeEventListener("keydown", onKey);
      closeOpen();
      if (hoverBtn) {
        hoverBtn.remove();
      }
    },
  };
}
