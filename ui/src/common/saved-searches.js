/* Saved searches for a tree or a table. The strip paints them. Search
   options save them and can open the Icon Wizard for the chip. */

import { paintIcon } from "./iconsan.js";
import { appliedIcons, iconNode, resolveIcon } from "./icons/registry.js";

const ICON_MAX = 8192;

function textOf(value) {
  return typeof value === "string" ? value.trim() : "";
}

export function clampSavedSearches(raw) {
  const out = [];
  if (!Array.isArray(raw)) {
    return out;
  }
  for (const item of raw) {
    if (!item || typeof item !== "object") {
      continue;
    }
    const name = textOf(item.name);
    const query = textOf(item.query);
    if (name === "" || query === "") {
      continue;
    }
    const id = textOf(item.id) || `s${out.length + 1}`;
    if (out.some((row) => row.id === id)) {
      continue;
    }
    const row = { id, name, query };
    const icon = typeof item.icon === "string" ? item.icon.trim() : "";
    if (icon !== "" && icon.length <= ICON_MAX) {
      row.icon = icon;
    }
    out.push(row);
  }
  return out;
}

export function savedGlassHtml() {
  return resolveIcon("ui.search.glass", { icons: appliedIcons() }).html
    || '<i class="fa-solid fa-magnifying-glass"></i>';
}

export function paintSavedChipIcon(button, html, doc) {
  if (!button) {
    return;
  }
  paintSavedGlyph(button, html, doc);
}

function paintSavedGlyph(host, html, doc) {
  const documentRef = doc || host.ownerDocument || globalThis.document;
  host.replaceChildren();
  const snippet = typeof html === "string" && html.trim() !== "" ? html.trim() : savedGlassHtml();
  const painted = paintIcon(snippet, documentRef);
  const node = painted.ok && painted.fragment.firstElementChild
    ? painted.fragment.firstElementChild
    : iconNode("ui.search.glass", { icons: appliedIcons(), documentRef });
  if (!node) {
    return;
  }
  node.classList.add("icon", "fa-fw");
  node.setAttribute("aria-hidden", "true");
  node.draggable = false;
  host.append(node);
}

export function paintSavedSearchRows(menu, close, spec = {}) {
  if (!menu) {
    return;
  }
  const doc = menu.ownerDocument || globalThis.document;
  const rows = typeof spec.saved === "function" ? spec.saved() : spec.saved;
  const list = clampSavedSearches(rows);
  if (list.length === 0) {
    return;
  }
  const label = doc.createElement("div");
  label.className = "pav-search-option-label";
  label.textContent = "Saved searches";
  menu.append(label);
  for (const item of list) {
    const row = doc.createElement("div");
    row.className = "pav-search-saved-row";
    const glyph = doc.createElement("span");
    glyph.className = "pav-search-saved-icon";
    paintSavedGlyph(glyph, item.icon, doc);
    const pick = doc.createElement("button");
    pick.type = "button";
    pick.className = "pav-search-option pav-search-saved-pick";
    pick.setAttribute("role", "menuitem");
    pick.textContent = item.name;
    pick.addEventListener("click", () => {
      close();
      if (typeof spec.onRun === "function") {
        spec.onRun(item);
      }
    });
    const iconBtn = doc.createElement("button");
    iconBtn.type = "button";
    iconBtn.className = "pav-search-saved-edit";
    iconBtn.setAttribute("aria-label", "Saved search icon");
    iconBtn.dataset.pavTip = "Saved search icon";
    const editIcon = iconNode("ui.search.icon", { icons: appliedIcons(), documentRef: doc });
    if (editIcon) {
      editIcon.setAttribute("aria-hidden", "true");
      editIcon.draggable = false;
      iconBtn.append(editIcon);
    }
    iconBtn.addEventListener("click", (event) => {
      event.stopPropagation();
      close();
      if (typeof spec.onIcon === "function") {
        void spec.onIcon(item);
      }
    });
    const remove = doc.createElement("button");
    remove.type = "button";
    remove.className = "pav-search-saved-remove";
    remove.setAttribute("aria-label", "Remove saved search");
    remove.dataset.pavTip = "Remove saved search";
    const removeIcon = iconNode("ui.cancel", { icons: appliedIcons(), documentRef: doc });
    if (removeIcon) {
      removeIcon.setAttribute("aria-hidden", "true");
      removeIcon.draggable = false;
      remove.append(removeIcon);
    }
    remove.addEventListener("click", (event) => {
      event.stopPropagation();
      if (typeof spec.onDrop === "function") {
        void spec.onDrop(item);
      }
    });
    row.append(glyph, pick, iconBtn, remove);
    menu.append(row);
  }
}

export function paintSavedSearchOptions(menu, close, spec = {}) {
  if (!menu) {
    return;
  }
  const doc = menu.ownerDocument || globalThis.document;
  const save = doc.createElement("button");
  save.type = "button";
  save.className = "pav-search-option";
  save.setAttribute("role", "menuitem");
  save.textContent = "Save this search";
  save.addEventListener("click", () => {
    close();
    if (typeof spec.onSave === "function") {
      void spec.onSave();
    }
  });
  menu.append(save);
  paintSavedSearchRows(menu, close, spec);
}

export function savedByQuery(list, query) {
  const text = textOf(query);
  return (list || []).find((row) => row.query === text) || null;
}

export async function promptSavedName(prompt, query) {
  const text = textOf(query);
  if (text === "") {
    return "";
  }
  if (typeof prompt !== "function") {
    return text;
  }
  const name = await prompt({ title: "Save search", text: "Name", value: text });
  return textOf(name);
}

export function putSavedSearch(list, query, name, icon) {
  const text = textOf(query);
  const label = textOf(name) || text;
  if (text === "" || label === "") {
    return clampSavedSearches(list);
  }
  const current = clampSavedSearches(list);
  const existing = savedByQuery(current, text);
  if (existing) {
    return current.map((row) => {
      if (row.id !== existing.id) {
        return row;
      }
      const next = { ...row, name: label };
      if (typeof icon === "string" && icon.trim() !== "") {
        next.icon = icon.trim();
      }
      return next;
    });
  }
  const row = { id: `s${Date.now()}`, name: label, query: text };
  if (typeof icon === "string" && icon.trim() !== "") {
    row.icon = icon.trim();
  }
  return clampSavedSearches([...current, row]);
}

export function dropSavedSearch(list, query) {
  const text = textOf(query);
  return clampSavedSearches(list).filter((row) => row.query !== text);
}

export function setSavedIcon(list, query, icon) {
  const text = textOf(query);
  return clampSavedSearches(list).map((row) => {
    if (row.query !== text) {
      return row;
    }
    const next = { id: row.id, name: row.name, query: row.query };
    if (typeof icon === "string" && icon.trim() !== "") {
      next.icon = icon.trim();
    }
    return next;
  });
}

export async function editSavedSearchIcon(options = {}) {
  const query = textOf(options.query);
  let saved = clampSavedSearches(options.saved);
  let row = savedByQuery(saved, query);
  if (!row) {
    const name = await promptSavedName(options.prompt, query);
    if (name === "") {
      return saved;
    }
    saved = putSavedSearch(saved, query, name);
    row = savedByQuery(saved, query);
  }
  if (!row || typeof options.openIconWizard !== "function" || !(options.parent instanceof Element)) {
    return saved;
  }
  const result = await options.openIconWizard(options.parent, {
    title: row.name || "Saved search",
    section: "Saved searches",
    current: row.icon || savedGlassHtml(),
    defaultHtml: savedGlassHtml(),
    maxBytes: ICON_MAX,
    libraries: typeof options.libraries === "function" ? options.libraries() : (options.libraries || []),
    recent: typeof options.recent === "function" ? options.recent() : (options.recent || []),
    swatches: typeof options.swatches === "function" ? options.swatches() : (options.swatches || []),
    confirm: options.confirm,
    search: options.search,
    storeSvg: options.storeSvg,
    storePng: options.storePng,
    pickFile: options.pickFile,
  });
  if (!result || typeof result.html !== "string") {
    return saved;
  }
  const glass = savedGlassHtml();
  return setSavedIcon(saved, query, result.html === glass ? "" : result.html);
}
