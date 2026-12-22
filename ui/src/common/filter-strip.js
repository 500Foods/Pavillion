/* Shared filter strip. It reads marks. It does not write them. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { MARK_LABELS, MARKS } from "./marks.js";

const TOP = [
  { id: "all", label: "All", icon: "filter.all" },
  { id: "expand", label: "Expand all", icon: "filter.expand" },
  { id: "collapse", label: "Collapse all", icon: "filter.collapse" },
];

function paint(button, key, doc) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    button.append(icon);
  }
}

export function createFilterStrip(panel, options = {}) {
  const doc = (panel && panel.ownerDocument) || globalThis.document;
  const tips = options.tooltips || null;
  const pressed = new Set();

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
    button.setAttribute("aria-label", spec.label);
    button.dataset.pavTip = spec.label;
    paint(button, spec.icon, doc);
    if (tips && typeof tips.bind === "function") {
      tips.bind(button, spec.label);
    }
    strip.append(button);
    return button;
  }

  for (const spec of TOP) {
    chip(spec, "");
  }
  const line = doc.createElement("div");
  line.className = "pav-filter-line";
  line.setAttribute("aria-hidden", "true");
  strip.append(line);
  for (const name of MARKS) {
    chip({ id: name, label: MARK_LABELS[name], icon: `filter.${name}` }, name);
  }
  panel.append(strip);

  function paintPressed() {
    for (const button of strip.querySelectorAll(".pav-filter-chip")) {
      const id = button.dataset.filter;
      if (id === "all") {
        button.setAttribute("aria-pressed", pressed.size === 0 ? "true" : "false");
      } else if (MARKS.includes(id)) {
        button.setAttribute("aria-pressed", pressed.has(id) ? "true" : "false");
      } else {
        button.setAttribute("aria-pressed", "false");
      }
    }
  }

  function emit() {
    if (typeof options.onChange === "function") {
      options.onChange([...pressed]);
    }
  }

  function onClick(event) {
    const button = event.target instanceof Element ? event.target.closest(".pav-filter-chip") : null;
    if (!button || !strip.contains(button)) {
      return;
    }
    const id = button.dataset.filter;
    if (id === "all") {
      pressed.clear();
      paintPressed();
      emit();
      if (typeof options.onAll === "function") {
        options.onAll();
      }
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
    if (!MARKS.includes(id)) {
      return;
    }
    if (pressed.has(id)) {
      pressed.delete(id);
    } else {
      pressed.add(id);
    }
    paintPressed();
    emit();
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
    stop() {
      strip.removeEventListener("click", onClick);
    },
  };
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
