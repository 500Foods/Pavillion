/* Shared filter strip. It reads marks. It does not write them. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { appliedLabels, iconLabel } from "./icons/labels.js";
import { MARK_LABELS, MARKS } from "./marks.js";
import { restartButtonAnimation } from "./module-bar.js";
import { clampSavedSearches, paintSavedChipIcon } from "./saved-searches.js";

const TOP = [
  { id: "all", label: "All", icon: "filter.all" },
  { id: "collapse", label: "Collapse all", icon: "filter.collapse" },
  { id: "expand", label: "Expand all", icon: "filter.expand" },
];

function paint(button, key, doc, wrapFlip) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (!icon) {
    return;
  }
  icon.setAttribute("aria-hidden", "true");
  icon.draggable = false;
  if (!wrapFlip) {
    button.append(icon);
    return;
  }
  /* The flip lives on this wrapper. Font Awesome may swap the inner
     <i> for <svg>, and paintKeyedIcons may replace that node. */
  const wrap = doc.createElement("span");
  wrap.className = "pav-filter-flip";
  wrap.setAttribute("aria-hidden", "true");
  wrap.append(icon);
  button.append(wrap);
}

export function createFilterStrip(panel, options = {}) {
  const doc = (panel && panel.ownerDocument) || globalThis.document;
  const tips = options.tooltips || null;
  const tipSide = options.tipSide === "right" ? "right" : "left";
  const pressed = new Set();
  const modes = Array.isArray(options.modes) ? options.modes.filter((item) => item && typeof item.id === "string") : [];
  let mode = typeof options.mode === "string" && modes.some((item) => item.id === options.mode)
    ? options.mode
    : (modes[0] && modes[0].id) || "";
  let savedRows = clampSavedSearches(typeof options.savedSearches === "function"
    ? options.savedSearches()
    : options.savedSearches);

  panel.replaceChildren();
  panel.classList.add("pav-filter-panel");
  panel.setAttribute("aria-hidden", panel.getAttribute("aria-hidden") || "true");

  const strip = doc.createElement("div");
  strip.className = "pav-filter-strip";

  function chip(spec, mark) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "pav-filter-chip";
    button.dataset.filter = spec.id;
    if (mark) {
      button.dataset.mark = mark;
    }
    button.setAttribute("aria-pressed", spec.id === "all" ? "true" : "false");
    const label = iconLabel(spec.icon, appliedLabels()) || spec.label;
    button.setAttribute("aria-label", label);
    button.dataset.pavTip = label;
    button.dataset.pavTipSide = tipSide;
    button.dataset.pavIconLabel = label;
    paint(button, spec.icon, doc, spec.id === "all");
    if (spec.id === "all") {
      button.addEventListener("animationend", onFlipEnd);
    }
    if (tips && typeof tips.bind === "function") {
      tips.bind(button, label);
    }
    strip.append(button);
    return button;
  }

  for (const spec of TOP) {
    chip(spec, "");
  }
  for (const spec of modes) {
    chip({ id: spec.id, label: spec.label, icon: spec.icon }, "");
  }
  const line = doc.createElement("div");
  line.className = "pav-filter-line";
  line.setAttribute("aria-hidden", "true");
  strip.append(line);
  for (const name of MARKS) {
    chip({ id: name, label: MARK_LABELS[name], icon: `filter.${name}` }, name);
  }
  const savedLine = doc.createElement("div");
  savedLine.className = "pav-filter-line";
  savedLine.setAttribute("aria-hidden", "true");
  strip.append(savedLine);
  panel.append(strip);

  function savedList() {
    if (typeof options.savedSearches === "function") {
      return clampSavedSearches(options.savedSearches());
    }
    return savedRows;
  }

  function paintSaved() {
    for (const old of [...strip.querySelectorAll("[data-saved]")]) {
      old.remove();
    }
    for (const item of savedList()) {
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "pav-filter-chip pav-filter-saved";
      button.dataset.filter = `saved:${item.id}`;
      button.dataset.saved = item.id;
      button.setAttribute("aria-pressed", "false");
      button.setAttribute("aria-label", item.query);
      button.dataset.pavTip = item.query;
      button.dataset.pavTipSide = tipSide;
      paintSavedChipIcon(button, item.icon, doc);
      if (tips && typeof tips.bind === "function") {
        tips.bind(button, item.query);
      }
      strip.append(button);
    }
  }
  paintSaved();

  function paintPressed() {
    for (const button of strip.querySelectorAll(".pav-filter-chip")) {
      const id = button.dataset.filter;
      if (id === "all") {
        button.setAttribute("aria-pressed", pressed.size === 0 ? "true" : "false");
      } else if (MARKS.includes(id)) {
        button.setAttribute("aria-pressed", pressed.has(id) ? "true" : "false");
      } else if (modes.some((item) => item.id === id)) {
        button.setAttribute("aria-pressed", id === mode ? "true" : "false");
      } else {
        button.setAttribute("aria-pressed", "false");
      }
    }
  }

  function emit(action) {
    if (typeof options.onChange === "function") {
      options.onChange([...pressed], action);
    }
  }

  function onFlipEnd(event) {
    const button = event.currentTarget;
    if (event.animationName === "pav-filter-flip" && event.target === button.firstElementChild) {
      button.classList.remove("is-flipping");
    }
  }

  function onClick(event) {
    const button = event.target instanceof Element ? event.target.closest(".pav-filter-chip") : null;
    if (!button || !strip.contains(button)) {
      return;
    }
    const id = button.dataset.filter;
    if (button.dataset.saved) {
      const item = savedList().find((row) => row.id === button.dataset.saved);
      if (item && typeof options.onSaved === "function") {
        options.onSaved(item);
      }
      return;
    }
    if (id === "all") {
      pressed.clear();
      paintPressed();
      emit(id);
      if (typeof options.onAll === "function") {
        options.onAll();
      }
      /* Let the view finish rebuilding its rows before the flip clock starts. */
      restartButtonAnimation(button, "is-flipping", doc);
      return;
    }
    if (id === "expand") {
      if (typeof options.onExpand === "function") {
        options.onExpand();
      }
      return;
    }
    if (id === "collapse") {
      if (typeof options.onCollapse === "function") {
        options.onCollapse();
      }
      return;
    }
    if (modes.some((item) => item.id === id)) {
      if (mode !== id) {
        mode = id;
        paintPressed();
        if (typeof options.onMode === "function") {
          options.onMode(mode);
        }
      }
      return;
    }
    if (!MARKS.includes(id)) {
      return;
    }
    if (pressed.has(id)) {
      pressed.delete(id);
    } else {
      pressed.add(id);
    }
    paintPressed();
    emit(id);
  }

  strip.addEventListener("click", onClick);
  paintPressed();

  return {
    pressed() {
      return [...pressed];
    },
    clear() {
      pressed.clear();
      paintPressed();
      emit();
    },
    setSaved(next) {
      savedRows = clampSavedSearches(next);
      paintSaved();
    },
    setMode(next) {
      if (typeof next === "string" && modes.some((item) => item.id === next)) {
        mode = next;
        paintPressed();
      }
    },
    mode() {
      return mode;
    },
    stop() {
      strip.removeEventListener("click", onClick);
      const all = strip.querySelector('[data-filter="all"]');
      if (all) {
        all.removeEventListener("animationend", onFlipEnd);
      }
    },
  };
}

export function refreshFilterLabels(root, labels, bind) {
  if (!root || typeof root.querySelectorAll !== "function") {
    return;
  }
  for (const button of root.querySelectorAll(".pav-filter-chip")) {
    const id = button.dataset.filter;
    if (!id || button.dataset.saved) {
      continue;
    }
    const next = iconLabel(`filter.${id}`, labels);
    if (next === "") {
      continue;
    }
    button.setAttribute("aria-label", next);
    button.dataset.pavTip = next;
    button.dataset.pavIconLabel = next;
    if (typeof bind === "function") {
      bind(button, next);
    }
  }
}

export function wrapFilterCaret(button, icon) {
  if (!button) {
    return null;
  }
  const doc = button.ownerDocument;
  let caret = button.querySelector(".pav-filter-caret");
  if (!caret) {
    caret = doc.createElement("span");
    caret.className = "pav-filter-caret";
    caret.setAttribute("aria-hidden", "true");
    button.append(caret);
  }
  if (icon) {
    caret.replaceChildren(icon);
  }
  return caret;
}

export function bindFilterToggle(chevron, panel) {
  function setOpen(open) {
    chevron.setAttribute("aria-pressed", open ? "true" : "false");
    panel.setAttribute("aria-hidden", open ? "false" : "true");
  }
  function onToggle() {
    setOpen(chevron.getAttribute("aria-pressed") !== "true");
  }
  function onKey(event) {
    if (event.key === " " || event.key === "Enter") {
      event.preventDefault();
      onToggle();
    }
  }
  chevron.addEventListener("click", onToggle);
  chevron.addEventListener("keydown", onKey);
  return {
    setOpen,
    stop() {
      chevron.removeEventListener("click", onToggle);
      chevron.removeEventListener("keydown", onKey);
    },
  };
}
