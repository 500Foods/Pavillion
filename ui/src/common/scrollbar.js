/* Custom scrollbars. The element that owns scrollTop stays the scroller.
   Bars are built only while an axis overflows. A thumb drag ends when the
   primary button is up. A shield covers the window so a release over a
   frame still reaches the page. D-UI.md Scrollbars. */

import { appliedIcons, iconNode, resolveIcon } from "./icons/registry.js";

export const SCROLLBAR_BASE_PX = 14;
const THUMB_MIN_RATIO = 1.5;
const REPEAT_DELAY_MS = 400;
const REPEAT_EVERY_MS = 80;
const SCROLL_SELECTOR = [
  ".nav-body",
  "#mail-tree",
  ".pane",
  ".mail-reader-text",
  ".mail-reader-header",
  ".mail-reader-source",
  ".mail-reader-body",
  ".settings-body",
  ".theme-list",
  "#bots-transcript",
  ".help-code",
  ".help-license",
  ".activity-scroll",
  ".accounts-form-pane",
  ".settings-form-pane",
  ".log-menu-panel",
  ".pav-icon-bar",
  ".pav-icon-preview-col",
  ".pav-icon-work",
  ".pav-icon-grid",
  ".pav-icon-pop",
  ".tabulator-tableholder",
  ".cm-scroller",
].join(",");

const ARROWS = {
  up: { key: "ui.scroll.up", label: "Scroll up", axis: "y", sign: -1 },
  down: { key: "ui.scroll.down", label: "Scroll down", axis: "y", sign: 1 },
  left: { key: "ui.scroll.left", label: "Scroll left", axis: "x", sign: -1 },
  right: { key: "ui.scroll.right", label: "Scroll right", axis: "x", sign: 1 },
};

const attached = new Set();
const byElement = new WeakMap();
let shellScale = 1;
let barScale = 1;

export function zoomFactor(value) {
  if (value == null || value === "" || value === "normal") {
    return 1;
  }
  const n = Number.parseFloat(value);
  return Number.isFinite(n) && n > 0 ? n : 1;
}

/* Visual thickness is 14 × Shell × Scrollbars. The specified length is that
   thickness, rounded to a whole pixel, divided by ancestor CSS zoom. A zoomed
   bar then paints the same pixels as a bar that is not zoomed. */
export function visualThickness(shell = shellScale, zoom = barScale) {
  const s = Number.isFinite(shell) && shell > 0 ? shell : 1;
  const z = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  return SCROLLBAR_BASE_PX * s * z;
}

/* Specified zoom on this element. Inline style.zoom wins. A computed zoom that
   only repeats the parent is the used value copied down, and it does not count
   again. A stylesheet zoom (the Icon Wizard) still counts once. */
function elementZoom(node) {
  if (!node || node.nodeType !== 1) {
    return 1;
  }
  const inline = node.style && node.style.zoom ? node.style.zoom : "";
  if (inline !== "") {
    return zoomFactor(inline);
  }
  let computed = 1;
  try {
    computed = zoomFactor(getComputedStyle(node).zoom);
  } catch {
    computed = 1;
  }
  const parent = node.parentElement;
  if (!parent) {
    return computed;
  }
  const parentInline = parent.style && parent.style.zoom ? parent.style.zoom : "";
  let parentZoom = 1;
  if (parentInline !== "") {
    parentZoom = zoomFactor(parentInline);
  } else {
    try {
      parentZoom = zoomFactor(getComputedStyle(parent).zoom);
    } catch {
      parentZoom = 1;
    }
  }
  if (computed !== 1 && parentZoom > 0 && Math.abs(computed - parentZoom) < 0.001) {
    return 1;
  }
  return computed;
}

export function ancestorZoom(element) {
  let z = 1;
  let node = element;
  while (node && node.nodeType === 1) {
    z *= elementZoom(node);
    node = node.parentElement;
  }
  return z > 0 ? z : 1;
}

/* CSS pixels for a style length inside a zoomed scroller. A zero visual rect
   (jsdom) keeps client. When client is already CSS px, the visual rect is about
   client × zoom and client is kept. When client is already the visual size, it
   is divided by zoom so the style length is not zoomed a second time. */
export function cssPx(client, visual, zoom) {
  const c = Number.isFinite(client) && client > 0 ? client : 0;
  const v = Number.isFinite(visual) && visual > 0 ? visual : 0;
  const z = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  if (!(v > 0) || !(c > 0)) {
    return c;
  }
  const ratio = v / c;
  if (Math.abs(ratio - z) <= Math.abs(ratio - 1)) {
    return c;
  }
  return c / z;
}

export function specifiedThickness(visual, zoom) {
  const z = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  const px = Number.isFinite(visual) ? visual : SCROLLBAR_BASE_PX;
  const whole = Math.max(1, Math.round(px));
  return whole / z;
}

export function thumbSize(track, client, scroll, thickness) {
  if (!(track > 0)) {
    return 0;
  }
  const minThumb = Math.min(track, Math.max(1, thickness) * THUMB_MIN_RATIO);
  const ratio = scroll > 0 ? Math.min(1, Math.max(0, client / scroll)) : 1;
  return Math.min(track, Math.max(minThumb, track * ratio));
}

export function thumbOffset(scrollPos, maxScroll, travel) {
  if (!(maxScroll > 0) || !(travel > 0)) {
    return 0;
  }
  const pos = Math.min(maxScroll, Math.max(0, scrollPos));
  return (pos / maxScroll) * travel;
}

/* Top of the track is the start of the document. Bottom is the end. */
export function scrollFromFraction(offset, trackLength, maxScroll) {
  if (!(trackLength > 0) || !(maxScroll > 0)) {
    return 0;
  }
  const fraction = Math.min(1, Math.max(0, offset / trackLength));
  return fraction * maxScroll;
}

export function scrollFromDrag(startScroll, delta, travel, maxScroll) {
  const max = maxScroll > 0 ? maxScroll : 0;
  const start = Math.min(max, Math.max(0, startScroll));
  if (!(travel > 0) || !(max > 0)) {
    return start;
  }
  return Math.min(max, Math.max(0, start + (delta / travel) * max));
}

export function lineStep(axis, rowHeight, clientSize, rem) {
  if (axis === "x") {
    const width = clientSize > 0 ? clientSize : 0;
    return Math.max(16, width * 0.1);
  }
  if (rowHeight > 0) {
    return rowHeight;
  }
  const base = rem > 0 ? rem : 16;
  return 3 * base;
}

export function scrollbarZoomTarget(target) {
  return target instanceof Element && !!target.closest(".pav-scroll-y, .pav-scroll-x");
}

export function setScrollbarScale(shell, zoom) {
  shellScale = Number.isFinite(shell) && shell > 0 ? shell : 1;
  barScale = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  relayoutScrollbars();
}

/* match limits the walk. Button bars zoom uses it so a notch does not measure
   the icon grid, the mailbox tree, and the tables. */
export function relayoutScrollbars(match) {
  for (const entry of attached) {
    if (typeof match === "function" && !match(entry.element)) {
      continue;
    }
    entry.layout();
  }
}

function viewOf(element) {
  return (element.ownerDocument && element.ownerDocument.defaultView) || globalThis;
}

const overflowMemo = new WeakMap();
const skipMemo = new WeakMap();

function overflowStamp(element) {
  return `${element.className}\n${element.getAttribute("style") || ""}`;
}

function canScroll(element) {
  const stamp = overflowStamp(element);
  const memo = overflowMemo.get(element);
  if (memo && memo.stamp === stamp) {
    return { y: memo.y, x: memo.x };
  }
  const style = getComputedStyle(element);
  const axes = {
    y: style.overflowY === "auto" || style.overflowY === "scroll",
    x: style.overflowX === "auto" || style.overflowX === "scroll",
  };
  /* A toolbar authors overflow-x only. That computes overflow-y to auto, and
     the horizontal gutter then looks like a vertical overflow. */
  if (element.classList.contains("pav-icon-bar")) {
    axes.y = false;
  }
  overflowMemo.set(element, { stamp, y: axes.y, x: axes.x });
  return axes;
}

function skip(element) {
  if (byElement.has(element)) {
    return true;
  }
  const stamp = overflowStamp(element);
  const memo = skipMemo.get(element);
  if (memo && memo.stamp === stamp) {
    return memo.skip;
  }
  const skipped = element.closest(".pav-icon-preset-scroll, [data-pav-scroll='off'], .pav-scroll")
    || (!canScroll(element).y && !canScroll(element).x);
  if (skipped) {
    skipMemo.set(element, { stamp, skip: true });
  }
  return Boolean(skipped);
}

function overlayHost(element) {
  if (element.classList.contains("tabulator-tableholder")) {
    return element.closest(".tabulator");
  }
  return null;
}

function arrowButton(doc, dir) {
  const spec = ARROWS[dir];
  const button = doc.createElement("button");
  button.type = "button";
  button.className = "pav-scroll-arrow";
  button.tabIndex = -1;
  button.dataset.dir = dir;
  button.setAttribute("aria-label", spec.label);
  paintArrowIcon(button, spec.key);
  return button;
}

/* The stamp is the key, the source, and the HTML. Two overrides share the
   source name, so the HTML has to be in it. The button keeps the stamp: the
   icon kit can replace the node and drop data-icon-key. */
function iconStamp(key) {
  const resolved = resolveIcon(key, { icons: appliedIcons() });
  return `${key}\n${resolved.source}\n${resolved.html}`;
}

function scrollIcon(doc, key) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (!icon) {
    return null;
  }
  icon.draggable = false;
  icon.setAttribute("draggable", "false");
  return icon;
}

function paintArrowIcon(button, key) {
  const stamp = iconStamp(key);
  const current = button.querySelector(".icon, svg, i, img");
  if (current && button.dataset.iconStamp === stamp) {
    return;
  }
  const icon = scrollIcon(button.ownerDocument, key);
  if (!icon) {
    return;
  }
  if (current) {
    current.replaceWith(icon);
  } else {
    button.append(icon);
  }
  button.dataset.iconStamp = stamp;
}

/* A later apply paints from the button. An icon that is already the saved
   one stays, so applying icons does not rebuild every arrow. */
export function refreshScrollbarIcons(root) {
  const scope = root && typeof root.querySelectorAll === "function" ? root : null;
  if (!scope) {
    return;
  }
  for (const button of scope.querySelectorAll(".pav-scroll-arrow")) {
    const spec = ARROWS[button.dataset.dir];
    if (!spec) {
      continue;
    }
    paintArrowIcon(button, spec.key);
  }
}

function createBar(doc, axis) {
  const bar = doc.createElement("div");
  bar.className = axis === "y" ? "pav-scroll pav-scroll-y" : "pav-scroll pav-scroll-x";
  bar.setAttribute("role", "scrollbar");
  bar.setAttribute("aria-orientation", axis === "y" ? "vertical" : "horizontal");
  bar.setAttribute("aria-valuemin", "0");
  bar.setAttribute("aria-valuemax", "100");
  bar.setAttribute("aria-valuenow", "0");
  bar.tabIndex = 0;
  bar.hidden = true;
  const start = arrowButton(doc, axis === "y" ? "up" : "left");
  const track = doc.createElement("div");
  track.className = "pav-scroll-track";
  const thumb = doc.createElement("div");
  thumb.className = "pav-scroll-thumb";
  track.append(thumb);
  const end = arrowButton(doc, axis === "y" ? "down" : "right");
  bar.append(start, track, end);
  return { bar, track, thumb };
}

function readBase(element) {
  const style = getComputedStyle(element);
  return {
    right: Number.parseFloat(style.borderRightWidth) || 0,
    bottom: Number.parseFloat(style.borderBottomWidth) || 0,
    rightStyle: style.borderRightStyle,
    bottomStyle: style.borderBottomStyle,
    rightColor: style.borderRightColor,
    bottomColor: style.borderBottomColor,
    boxSizing: element.style.boxSizing,
    paddingRight: element.style.paddingRight,
    paddingBottom: element.style.paddingBottom,
    padRight: Number.parseFloat(style.paddingRight) || 0,
    padBottom: Number.parseFloat(style.paddingBottom) || 0,
    position: element.style.position,
  };
}

function paintBorder(element, edge, baseWidth, baseStyle, baseColor, extra) {
  const widthProp = edge === "right" ? "borderRightWidth" : "borderBottomWidth";
  const styleProp = edge === "right" ? "borderRightStyle" : "borderBottomStyle";
  const colorProp = edge === "right" ? "borderRightColor" : "borderBottomColor";
  if (extra > 0) {
    element.style[styleProp] = baseStyle === "none" ? "solid" : baseStyle;
    element.style[colorProp] = baseStyle === "none" ? "transparent" : baseColor;
    element.style[widthProp] = `${baseWidth + extra}px`;
    return;
  }
  element.style[widthProp] = "";
  element.style[styleProp] = "";
  element.style[colorProp] = "";
}

function paintPad(element, edge, base, extra) {
  const prop = edge === "right" ? "paddingRight" : "paddingBottom";
  const saved = edge === "right" ? base.paddingRight : base.paddingBottom;
  const from = edge === "right" ? base.padRight : base.padBottom;
  if (extra > 0) {
    element.style[prop] = `${from + extra}px`;
    return;
  }
  element.style[prop] = saved;
}

function rowHeight(element) {
  const rows = element.querySelectorAll("[role='treeitem'], .tabulator-row:not(.tabulator-calcs), tbody > tr");
  for (const row of rows) {
    if (row.closest(".pav-scroll")) {
      continue;
    }
    const height = row.getBoundingClientRect().height;
    if (height > 0) {
      return height;
    }
  }
  return 0;
}

function remOf(element) {
  const size = Number.parseFloat(getComputedStyle(element).fontSize);
  return size > 0 ? size : 16;
}

export function attachScrollbar(element) {
  if (!element || element.nodeType !== 1 || skip(element)) {
    return byElement.get(element) || null;
  }
  const doc = element.ownerDocument;
  const view = viewOf(element);
  const host = overlayHost(element);
  const overlay = !!host;
  const base = readBase(element);
  if (host) {
    const hostStyle = getComputedStyle(host);
    if (hostStyle.position === "static") {
      host.style.position = "relative";
    }
  } else {
    const own = getComputedStyle(element).position;
    if (own === "static" || own === "") {
      element.style.position = "relative";
    }
  }

  let y = null;
  let x = null;
  let repeatTimer = 0;
  let repeatEvery = 0;
  let drag = null;
  let shield = null;
  let frame = 0;
  const entry = {
    element,
    layout,
    destroy,
  };

  function stopRepeat() {
    if (repeatTimer) {
      view.clearTimeout(repeatTimer);
      repeatTimer = 0;
    }
    if (repeatEvery) {
      view.clearInterval(repeatEvery);
      repeatEvery = 0;
    }
  }

  function removeShield() {
    const node = shield;
    shield = null;
    if (!node) {
      return;
    }
    const pointerId = node.dataset.pointerId;
    if (pointerId && typeof node.hasPointerCapture === "function") {
      try {
        if (node.hasPointerCapture(Number(pointerId))) {
          node.releasePointerCapture(Number(pointerId));
        }
      } catch {
        /* The pointer is already gone. */
      }
    }
    node.remove();
  }

  function stopDrag() {
    const current = drag;
    drag = null;
    if (current) {
      current.bar.classList.remove("is-dragging");
      view.removeEventListener("pointermove", current.move);
      view.removeEventListener("pointerup", current.up);
      view.removeEventListener("pointercancel", current.up);
      view.removeEventListener("blur", current.up);
    }
    removeShield();
  }

  function maxOf(axis) {
    if (axis === "y") {
      return Math.max(0, element.scrollHeight - element.clientHeight);
    }
    return Math.max(0, element.scrollWidth - element.clientWidth);
  }

  function step(dir) {
    const spec = ARROWS[dir];
    const amount = lineStep(
      spec.axis,
      spec.axis === "y" ? rowHeight(element) : 0,
      spec.axis === "y" ? element.clientHeight : element.clientWidth,
      remOf(element),
    );
    if (spec.axis === "y") {
      element.scrollTop += spec.sign * amount;
    } else {
      element.scrollLeft += spec.sign * amount;
    }
    placeThumbs();
  }

  function onArrowDown(event) {
    if (event.button !== 0) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    const dir = event.currentTarget.dataset.dir;
    step(dir);
    stopRepeat();
    repeatTimer = view.setTimeout(() => {
      repeatTimer = 0;
      repeatEvery = view.setInterval(() => step(dir), REPEAT_EVERY_MS);
    }, REPEAT_DELAY_MS);
    const stop = () => {
      stopRepeat();
      view.removeEventListener("pointerup", stop);
      view.removeEventListener("pointercancel", stop);
    };
    view.addEventListener("pointerup", stop);
    view.addEventListener("pointercancel", stop);
  }

  function onKey(event) {
    const bar = event.currentTarget;
    const vertical = bar.classList.contains("pav-scroll-y");
    const map = {
      ArrowUp: vertical ? "up" : "",
      ArrowDown: vertical ? "down" : "",
      ArrowLeft: vertical ? "" : "left",
      ArrowRight: vertical ? "" : "right",
    };
    if (map[event.key]) {
      event.preventDefault();
      step(map[event.key]);
      return;
    }
    if (event.key === "Home") {
      event.preventDefault();
      if (vertical) {
        element.scrollTop = 0;
      } else {
        element.scrollLeft = 0;
      }
      placeThumbs();
      return;
    }
    if (event.key === "End") {
      event.preventDefault();
      if (vertical) {
        element.scrollTop = maxOf("y");
      } else {
        element.scrollLeft = maxOf("x");
      }
      placeThumbs();
    }
  }

  function onTrackDown(event, axis, parts) {
    if (event.button !== 0) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    const rect = parts.track.getBoundingClientRect();
    const zoom = ancestorZoom(element) || 1;
    const length = axis === "y" ? rect.height : rect.width;
    const offset = axis === "y" ? event.clientY - rect.top : event.clientX - rect.left;
    if (event.target === parts.thumb || parts.thumb.contains(event.target)) {
      const start = axis === "y" ? event.clientY : event.clientX;
      const startScroll = axis === "y" ? element.scrollTop : element.scrollLeft;
      const travel = axis === "y" ? entry.travelY : entry.travelX;
      const move = (ev) => {
        /* A release over the message frame never reaches this window.
           The next move then still looks like a drag. The button is up. */
        if (typeof ev.buttons === "number" && (ev.buttons & 1) === 0) {
          stopDrag();
          return;
        }
        const delta = ((axis === "y" ? ev.clientY : ev.clientX) - start) / zoom;
        const next = scrollFromDrag(startScroll, delta, travel, maxOf(axis));
        if (axis === "y") {
          element.scrollTop = next;
        } else {
          element.scrollLeft = next;
        }
        placeThumbs();
      };
      const up = () => stopDrag();
      parts.bar.classList.add("is-dragging");
      const node = doc.createElement("div");
      node.className = "pav-scroll-shield";
      node.style.position = "fixed";
      node.style.inset = "0";
      node.style.zIndex = "2147483646";
      node.style.background = "transparent";
      node.style.cursor = axis === "y" ? "ns-resize" : "ew-resize";
      node.style.userSelect = "none";
      node.style.setProperty("-webkit-user-select", "none");
      node.style.touchAction = "none";
      if (event.pointerId != null) {
        node.dataset.pointerId = String(event.pointerId);
      }
      const parent = doc.body || doc.documentElement;
      if (parent) {
        parent.append(node);
      }
      shield = node;
      drag = { bar: parts.bar, move, up };
      view.addEventListener("pointermove", move);
      view.addEventListener("pointerup", up);
      view.addEventListener("pointercancel", up);
      view.addEventListener("blur", up);
      if (typeof node.setPointerCapture === "function" && event.pointerId != null) {
        try {
          node.setPointerCapture(event.pointerId);
        } catch {
          /* Capture can fail. The shield and the button check still end it. */
        }
      }
      return;
    }
    const next = scrollFromFraction(offset, length, maxOf(axis));
    if (axis === "y") {
      element.scrollTop = next;
    } else {
      element.scrollLeft = next;
    }
    placeThumbs();
  }

  function wire(parts, axis) {
    parts.bar.addEventListener("keydown", onKey);
    parts.bar.addEventListener("pointerleave", stopRepeat);
    for (const button of parts.bar.querySelectorAll(".pav-scroll-arrow")) {
      button.addEventListener("pointerdown", onArrowDown);
      button.addEventListener("pointerleave", stopRepeat);
    }
    parts.track.addEventListener("pointerdown", (event) => onTrackDown(event, axis, parts));
  }

  function ensureBars() {
    if (y) {
      return;
    }
    y = createBar(doc, "y");
    x = createBar(doc, "x");
    wire(y, "y");
    wire(x, "x");
    if (overlay) {
      y.bar.classList.add("pav-scroll-overlay");
      x.bar.classList.add("pav-scroll-overlay");
      host.append(y.bar, x.bar);
      return;
    }
    element.insertBefore(y.bar, element.firstChild);
    element.append(x.bar);
  }

  function portOf() {
    const zoom = ancestorZoom(element) || 1;
    const rect = element.getBoundingClientRect();
    const portY = cssPx(element.clientHeight, rect.height, zoom);
    const portX = cssPx(element.clientWidth, rect.width, zoom);
    const scaleY = element.clientHeight > 0 ? portY / element.clientHeight : 1;
    const scaleX = element.clientWidth > 0 ? portX / element.clientWidth : 1;
    return {
      portX,
      portY,
      scrollX: element.scrollLeft * scaleX,
      scrollY: element.scrollTop * scaleY,
    };
  }

  function placeAlong(parts, axis, thickness, needOther) {
    parts.bar.style.setProperty("--pav-scroll-thick", `${thickness}px`);
    if (overlay) {
      const top = element.offsetTop;
      const left = element.offsetLeft;
      parts.bar.style.margin = "0";
      if (axis === "y") {
        parts.bar.style.top = `${top}px`;
        parts.bar.style.left = `${left + element.offsetWidth - thickness}px`;
        parts.bar.style.width = `${thickness}px`;
        parts.bar.style.height = `${Math.max(0, element.offsetHeight - (needOther ? thickness : 0))}px`;
        return;
      }
      parts.bar.style.top = `${top + element.offsetHeight - thickness}px`;
      parts.bar.style.left = `${left}px`;
      parts.bar.style.height = `${thickness}px`;
      parts.bar.style.width = `${Math.max(0, element.offsetWidth - (needOther ? thickness : 0))}px`;
      return;
    }
    const port = portOf();
    parts.bar.style.position = "absolute";
    parts.bar.style.margin = "0";
    parts.bar.style.float = "none";
    parts.bar.style.right = "auto";
    parts.bar.style.bottom = "auto";
    if (axis === "y") {
      parts.bar.style.top = `${port.scrollY}px`;
      parts.bar.style.left = `${port.scrollX + port.portX - thickness}px`;
      parts.bar.style.width = `${thickness}px`;
      parts.bar.style.height = `${Math.max(0, port.portY - (needOther ? thickness : 0))}px`;
      return;
    }
    parts.bar.style.top = `${port.scrollY + port.portY - thickness}px`;
    parts.bar.style.left = `${port.scrollX}px`;
    parts.bar.style.height = `${thickness}px`;
    parts.bar.style.width = `${Math.max(0, port.portX - (needOther ? thickness : 0))}px`;
  }

  function placeThumbs() {
    if (!y) {
      return;
    }
    placeOne(y, "y");
    placeOne(x, "x");
  }

  function placeOne(parts, axis) {
    if (parts.bar.hidden) {
      return;
    }
    const track = axis === "y" ? parts.track.clientHeight : parts.track.clientWidth;
    const client = axis === "y" ? element.clientHeight : element.clientWidth;
    const scroll = axis === "y" ? element.scrollHeight : element.scrollWidth;
    const pos = axis === "y" ? element.scrollTop : element.scrollLeft;
    const max = Math.max(0, scroll - client);
    const thickness = Number.parseFloat(parts.bar.style.getPropertyValue("--pav-scroll-thick")) || specifiedThickness(visualThickness(), ancestorZoom(element));
    if (!overlay) {
      placeAlong(parts, axis, thickness, axis === "y" ? entry.needX : entry.needY);
    }
    const size = thumbSize(track, client, scroll, thickness);
    const travel = Math.max(0, track - size);
    if (axis === "y") {
      entry.travelY = travel;
    } else {
      entry.travelX = travel;
    }
    const offset = thumbOffset(pos, max, travel);
    if (axis === "y") {
      parts.thumb.style.top = `${offset}px`;
      parts.thumb.style.height = `${size}px`;
      parts.thumb.style.left = "0";
      parts.thumb.style.right = "0";
      parts.thumb.style.width = "100%";
    } else {
      parts.thumb.style.left = `${offset}px`;
      parts.thumb.style.width = `${size}px`;
      parts.thumb.style.top = "0";
      parts.thumb.style.bottom = "0";
      parts.thumb.style.height = "100%";
    }
    const pct = max > 0 ? Math.round((Math.min(max, Math.max(0, pos)) / max) * 100) : 0;
    parts.bar.setAttribute("aria-valuenow", String(pct));
  }

  function layout() {
    if (entry.syncing || !element.isConnected) {
      return;
    }
    entry.syncing = true;
    try {
      const can = canScroll(element);
      const thickness = specifiedThickness(visualThickness(), ancestorZoom(element));
      const contentH = element.scrollHeight - entry.extraBottom;
      const contentW = element.scrollWidth - entry.extraRight;
      const limitY = overlay ? element.clientHeight + entry.extraBottom : element.clientHeight;
      const limitX = overlay ? element.clientWidth + entry.extraRight : element.clientWidth;
      const needY = can.y && contentH > limitY + 1;
      const needX = can.x && contentW > limitX + 1;
      const sig = `${needY}:${needX}:${thickness}`;
      if (sig !== entry.sig) {
        element.style.boxSizing = needY || needX ? "border-box" : base.boxSizing;
        if (overlay) {
          paintBorder(element, "right", base.right, base.rightStyle, base.rightColor, needY ? thickness : 0);
          paintBorder(element, "bottom", base.bottom, base.bottomStyle, base.bottomColor, needX ? thickness : 0);
        } else {
          paintPad(element, "right", base, needY ? thickness : 0);
          paintPad(element, "bottom", base, needX ? thickness : 0);
        }
        entry.extraRight = needY ? thickness : 0;
        entry.extraBottom = needX ? thickness : 0;
        entry.needX = needX;
        entry.needY = needY;
        entry.sig = sig;
        element.dispatchEvent(new CustomEvent("pav-scroll-gutter", { bubbles: true }));
      }
      if (!needY && !needX) {
        if (y) {
          y.bar.hidden = true;
          x.bar.hidden = true;
        }
        return;
      }
      ensureBars();
      y.bar.hidden = !needY;
      x.bar.hidden = !needX;
      if (needY) {
        placeAlong(y, "y", thickness, needX);
      }
      if (needX) {
        placeAlong(x, "x", thickness, needY);
      }
      placeThumbs();
    } finally {
      entry.syncing = false;
    }
  }

  function onScroll() {
    placeThumbs();
  }

  function schedule() {
    if (frame) {
      return;
    }
    frame = view.requestAnimationFrame(() => {
      frame = 0;
      if (!element.isConnected) {
        destroy();
        return;
      }
      layout();
    });
  }

  entry.extraRight = 0;
  entry.extraBottom = 0;
  entry.needX = false;
  entry.needY = false;
  entry.travelY = 0;
  entry.travelX = 0;
  entry.sig = "";
  entry.syncing = false;

  element.addEventListener("scroll", onScroll, { passive: true });
  let resize = null;
  if (typeof view.ResizeObserver === "function") {
    resize = new view.ResizeObserver(() => schedule());
    resize.observe(element);
  }
  let mutations = null;
  if (typeof view.MutationObserver === "function") {
    mutations = new view.MutationObserver(() => schedule());
    mutations.observe(element, { childList: true, subtree: true, characterData: true });
  }

  function destroy() {
    stopRepeat();
    stopDrag();
    if (frame) {
      view.cancelAnimationFrame(frame);
      frame = 0;
    }
    element.removeEventListener("scroll", onScroll);
    if (resize) {
      resize.disconnect();
    }
    if (mutations) {
      mutations.disconnect();
    }
    if (y) {
      y.bar.remove();
      x.bar.remove();
    }
    paintBorder(element, "right", base.right, base.rightStyle, base.rightColor, 0);
    paintBorder(element, "bottom", base.bottom, base.bottomStyle, base.bottomColor, 0);
    paintPad(element, "right", base, 0);
    paintPad(element, "bottom", base, 0);
    element.style.boxSizing = base.boxSizing;
    element.style.position = base.position;
    attached.delete(entry);
    byElement.delete(element);
  }

  byElement.set(element, entry);
  attached.add(entry);
  layout();
  return entry;
}

export function installScrollbars(root) {
  if (!root || typeof root.querySelectorAll !== "function") {
    return { disconnect() {} };
  }
  const scanRoot = () => {
    for (const entry of [...attached]) {
      if (!entry.element.isConnected) {
        entry.destroy();
      }
    }
    for (const element of root.querySelectorAll(SCROLL_SELECTOR)) {
      attachScrollbar(element);
    }
  };
  const scanNode = (node) => {
    if (!node || node.nodeType !== 1) {
      return;
    }
    if (typeof node.matches === "function" && node.matches(SCROLL_SELECTOR)) {
      attachScrollbar(node);
    }
    if (typeof node.querySelectorAll === "function") {
      for (const element of node.querySelectorAll(SCROLL_SELECTOR)) {
        attachScrollbar(element);
      }
    }
  };
  scanRoot();
  const observer = new MutationObserver((records) => {
    for (const entry of [...attached]) {
      if (!entry.element.isConnected) {
        entry.destroy();
      }
    }
    for (const record of records) {
      for (const node of record.addedNodes) {
        scanNode(node);
      }
    }
  });
  observer.observe(root, { childList: true, subtree: true });
  return {
    disconnect() {
      observer.disconnect();
      for (const entry of [...attached]) {
        if (root.contains(entry.element)) {
          entry.destroy();
        }
      }
    },
  };
}
