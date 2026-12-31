/* Shared filter strip. It reads marks. It does not write them. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { appliedLabels, iconLabel } from "./icons/labels.js";
import { MARK_LABELS, MARKS } from "./marks.js";
import { reducedMotion } from "./module-bar.js";
import { clampSavedSearches, paintSavedChipIcon } from "./saved-searches.js";

const TOP = [
  { id: "all", label: "All", icon: "filter.all" },
  { id: "collapse", label: "Collapse all", icon: "filter.collapse" },
  { id: "expand", label: "Expand all", icon: "filter.expand" },
];

/* ease-in-out is cubic-bezier(0.42, 0, 0.58, 1), the same curve as the
   Refresh spin. The step is on the glyph. One frame advances at most
   FLIP_FRAME_CAP_MS, so a long redraw on the same click cannot finish
   the turn before a frame shows it. */
const FLIP_FRAME_CAP_MS = 32;

function easeInOut(t) {
  if (t <= 0) {
    return 0;
  }
  if (t >= 1) {
    return 1;
  }
  const cx = 1.26;
  const bx = -0.78;
  const ax = 0.52;
  const cy = 0;
  const by = 3;
  const ay = -2;
  const sampleX = (u) => ((ax * u + bx) * u + cx) * u;
  const sampleY = (u) => ((ay * u + by) * u + cy) * u;
  const sampleDX = (u) => (3 * ax * u + 2 * bx) * u + cx;
  let u = t;
  for (let i = 0; i < 6; i += 1) {
    const x = sampleX(u) - t;
    const slope = sampleDX(u);
    if (Math.abs(x) < 1e-4 || slope === 0) {
      break;
    }
    u -= x / slope;
  }
  return sampleY(Math.min(1, Math.max(0, u)));
}

function flipScale(offset) {
  return offset < 0.5 ? 1 - 4 * offset : 4 * offset - 3;
}

function flipMs(view, button) {
  let text = "";
  if (view && typeof view.getComputedStyle === "function") {
    text = view.getComputedStyle(button).getPropertyValue("--pav-refresh-spin-duration") || "";
  }
  text = String(text).trim();
  if (text.endsWith("ms")) {
    const n = Number.parseFloat(text);
    return Number.isFinite(n) && n >= 0 ? n : 500;
  }
  if (text.endsWith("s")) {
    const n = Number.parseFloat(text);
    return Number.isFinite(n) && n >= 0 ? n * 1000 : 500;
  }
  return 500;
}

function nowMs(view) {
  if (view && view.performance && typeof view.performance.now === "function") {
    return view.performance.now();
  }
  return Date.now();
}

let nextFlipId = 1;
const flips = new WeakMap();

function clearScale(node) {
  if (node && node.style) {
    node.style.scale = "";
  }
}

/* The painted mark, not a wrapper around it. Font Awesome may leave the
   svg as a direct child of the chip instead of inside the wrapper. */
function paintedChild(host) {
  if (!host || !host.children) {
    return null;
  }
  for (const child of host.children) {
    if (child.localName === "svg" || child.localName === "img" || (child.classList && child.classList.contains("icon"))) {
      return child;
    }
  }
  return null;
}

function flipTarget(button) {
  const wrap = button.querySelector(".pav-filter-flip");
  const inside = paintedChild(wrap);
  if (inside) {
    return { wrap, glyph: inside };
  }
  return { wrap, glyph: paintedChild(button) };
}

function cancelFlip(button) {
  const run = flips.get(button);
  if (!run) {
    return;
  }
  flips.delete(button);
  const view = button.ownerDocument && button.ownerDocument.defaultView;
  if (view && run.frame && typeof view.cancelAnimationFrame === "function") {
    view.cancelAnimationFrame(run.frame);
  }
  const live = flipTarget(button);
  clearScale(run.glyph);
  clearScale(live.glyph);
  clearScale(run.wrap);
  clearScale(live.wrap);
  button.classList.remove("is-flipping");
}

function startFlip(button) {
  const doc = button.ownerDocument;
  cancelFlip(button);
  if (reducedMotion(doc)) {
    return;
  }
  const found = flipTarget(button);
  if (!found.wrap && !found.glyph) {
    return;
  }
  const view = (doc && doc.defaultView) || globalThis;
  const duration = flipMs(view, button);
  const id = nextFlipId;
  nextFlipId += 1;
  const t0 = nowMs(view);
  const run = { id, glyph: found.glyph, wrap: found.wrap, frame: 0, last: t0, elapsed: 0 };
  flips.set(button, run);
  button.classList.add("is-flipping");
  function step(now, uncapped) {
    const current = flips.get(button);
    if (!current || current.id !== id) {
      return;
    }
    const raw = Math.max(0, now - current.last);
    const dt = uncapped ? raw : Math.min(FLIP_FRAME_CAP_MS, raw);
    current.last = now;
    current.elapsed += dt;
    const live = flipTarget(button);
    if (live.glyph !== current.glyph) {
      clearScale(current.glyph);
      current.glyph = live.glyph;
    }
    if (live.wrap) {
      current.wrap = live.wrap;
    }
    const t = duration <= 0 ? 1 : Math.min(1, current.elapsed / duration);
    if (current.glyph) {
      current.glyph.style.scale = `${flipScale(easeInOut(t))} 1`;
    }
    if (t < 1 && typeof view.requestAnimationFrame === "function") {
      current.frame = view.requestAnimationFrame(step);
      return;
    }
    clearScale(current.glyph);
    clearScale(current.wrap);
    if (flips.get(button) === current) {
      flips.delete(button);
    }
    button.classList.remove("is-flipping");
  }
  if (typeof view.requestAnimationFrame === "function") {
    run.frame = view.requestAnimationFrame(step);
    return;
  }
  step(t0 + duration, true);
}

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
  /* The wrapper only holds the glyph. The step is on the glyph, so a
     replacement keeps the current scale. Font Awesome may swap the inner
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
  let mode = typeof options.mode === "string" && (options.mode === "" || modes.some((item) => item.id === options.mode))
    ? options.mode
    : (options.toggleModes === true ? "" : ((modes[0] && modes[0].id) || ""));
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
    if (tips && typeof tips.bind === "function") {
      tips.bind(button, label);
    }
    strip.append(button);
    return button;
  }

  function paintModes() {
    for (const spec of modes) {
      chip({ id: spec.id, label: spec.label, icon: spec.icon }, "");
    }
  }

  for (const spec of TOP) {
    chip(spec, "");
  }
  if (!options.modesAfterMarks) {
    paintModes();
  }
  const line = doc.createElement("div");
  line.className = "pav-filter-line";
  line.setAttribute("aria-hidden", "true");
  strip.append(line);
  for (const name of MARKS) {
    chip({ id: name, label: MARK_LABELS[name], icon: `filter.${name}` }, name);
  }
  if (options.modesAfterMarks) {
    const modeLine = doc.createElement("div");
    modeLine.className = "pav-filter-line";
    modeLine.setAttribute("aria-hidden", "true");
    strip.append(modeLine);
    paintModes();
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
      /* The clear callbacks have returned. Step the glyph after that.
         A redraw still running after this click cannot skip the turn. */
      startFlip(button);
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
      if (options.toggleModes === true) {
        mode = mode === id ? "" : id;
        paintPressed();
        if (typeof options.onMode === "function") {
          options.onMode(mode);
        }
        return;
      }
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
      if (next === "" || next == null) {
        mode = "";
        paintPressed();
        return;
      }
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
        cancelFlip(all);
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
