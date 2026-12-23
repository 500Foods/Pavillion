/**
 * @vitest-environment jsdom
 */
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { afterEach, expect, test, vi } from "vitest";
import { snapZoom } from "../prefs.js";
import { setAppliedIcons } from "./icons/registry.js";
import {
  SCROLLBAR_BASE_PX,
  ancestorZoom,
  attachScrollbar,
  installScrollbars,
  lineStep,
  refreshScrollbarIcons,
  scrollFromDrag,
  scrollFromFraction,
  setScrollbarScale,
  relayoutScrollbars,
  cssPx,
  specifiedThickness,
  thumbOffset,
  thumbSize,
  visualThickness,
  zoomFactor,
} from "./scrollbar.js";

function metrics(element, values) {
  for (const [key, value] of Object.entries(values)) {
    Object.defineProperty(element, key, { configurable: true, get: () => value });
  }
}

function scroller(className = "pane") {
  const element = document.createElement("div");
  element.className = className;
  element.style.overflow = "auto";
  document.body.append(element);
  return element;
}

afterEach(() => {
  setScrollbarScale(1, 1);
  document.body.replaceChildren();
});

test("thickness follows Shell and Scrollbars and cancels ancestor zoom", () => {
  expect(SCROLLBAR_BASE_PX).toBe(14);
  expect(visualThickness(1, 1)).toBe(14);
  expect(visualThickness(0.5, 0.2)).toBeCloseTo(1.4);
  expect(zoomFactor("")).toBe(1);
  expect(zoomFactor("normal")).toBe(1);
  expect(zoomFactor("2")).toBe(2);
  expect(specifiedThickness(14, 2)).toBe(7);
  expect(specifiedThickness(1.4, 1)).toBe(1);
  /* Mail detail zoom is not an integer. The rounded visual pixel divided by
     that zoom is the length both bars share on screen. */
  expect(specifiedThickness(44.8, 1)).toBe(45);
  expect(specifiedThickness(44.8, 1.52) * 1.52).toBe(45);
  expect(cssPx(100, 0, 2)).toBe(100);
  expect(cssPx(100, 200, 2)).toBe(100);
  expect(cssPx(200, 200, 2)).toBe(100);
  expect(snapZoom(0.2, "scrollbars")).toBe(0.2);
  expect(snapZoom(2, "scrollbars")).toBe(2);
  expect(snapZoom(0.1, "scrollbars")).toBe(0.2);
  expect(snapZoom(3, "scrollbars")).toBe(2);
  expect(snapZoom(undefined, "scrollbars")).toBe(1);
  expect(snapZoom(1, "navBody")).toBe(1);
});

test("the thumb is proportional, the track click maps the document, and a drag uses travel", () => {
  expect(thumbSize(100, 50, 200, 14)).toBe(25);
  expect(thumbSize(100, 10, 1000, 14)).toBe(21);
  expect(thumbSize(20, 1, 1000, 14)).toBe(20);
  expect(thumbOffset(0, 400, 80)).toBe(0);
  expect(thumbOffset(400, 400, 80)).toBe(80);
  expect(thumbOffset(200, 400, 80)).toBe(40);
  expect(scrollFromFraction(0, 100, 400)).toBe(0);
  expect(scrollFromFraction(100, 100, 400)).toBe(400);
  expect(scrollFromFraction(25, 100, 400)).toBe(100);
  expect(scrollFromDrag(40, 10, 80, 400)).toBe(90);
  expect(scrollFromDrag(0, -20, 80, 400)).toBe(0);
  expect(lineStep("y", 22, 100, 16)).toBe(22);
  expect(lineStep("y", 0, 100, 16)).toBe(48);
  expect(lineStep("x", 0, 200, 16)).toBe(20);
  expect(lineStep("x", 0, 40, 16)).toBe(16);
});

test("a scrollbar arrow uses the saved icon, and a later apply replaces a swapped node", () => {
  setAppliedIcons({
    "ui.scroll.up": '<i class="fa-solid fa-triangle"></i>',
    "ui.scroll.down": '<i class="fa-solid fa-triangle fa-flip-vertical"></i>',
  });
  try {
    const element = scroller();
    metrics(element, { clientHeight: 100, clientWidth: 80, scrollHeight: 500, scrollWidth: 200, offsetHeight: 100, offsetWidth: 80 });
    attachScrollbar(element);
    const up = element.querySelector(".pav-scroll-arrow[data-dir='up'] .icon");
    const down = element.querySelector(".pav-scroll-arrow[data-dir='down'] .icon");
    expect(up.classList.contains("fa-triangle")).toBe(true);
    expect(up.classList.contains("fa-chevron-up")).toBe(false);
    expect(down.classList.contains("fa-flip-vertical")).toBe(true);
    const upButton = up.parentElement;
    expect(upButton.dataset.iconStamp).toContain("ui.scroll.up");
    expect(upButton.dataset.iconStamp).toContain("fa-triangle");
    refreshScrollbarIcons(document);
    expect(element.querySelector(".pav-scroll-arrow[data-dir='up'] .icon")).toBe(up);
    up.removeAttribute("data-icon-key");
    up.setAttribute("class", "svg-inline--fa");
    refreshScrollbarIcons(document);
    expect(upButton.querySelector(".svg-inline--fa")).toBe(up);
    up.remove();
    refreshScrollbarIcons(document);
    const restored = element.querySelector(".pav-scroll-arrow[data-dir='up'] .icon");
    expect(restored.classList.contains("fa-triangle")).toBe(true);
    expect(restored).not.toBe(up);
    setAppliedIcons({
      "ui.scroll.up": '<i class="fa-solid fa-caret-up"></i>',
    });
    refreshScrollbarIcons(document);
    const next = element.querySelector(".pav-scroll-arrow[data-dir='up'] .icon");
    const nextDown = element.querySelector(".pav-scroll-arrow[data-dir='down'] .icon");
    expect(next.classList.contains("fa-caret-up")).toBe(true);
    expect(nextDown.classList.contains("fa-chevron-down")).toBe(true);
  } finally {
    setAppliedIcons({});
  }
});

test("a fitting scroller has no bar, and an overflowing one reserves a gutter", () => {
  const fit = scroller();
  metrics(fit, { clientHeight: 100, clientWidth: 100, scrollHeight: 100, scrollWidth: 100, offsetHeight: 100, offsetWidth: 100 });
  const quiet = attachScrollbar(fit);
  expect(quiet).not.toBeNull();
  expect(fit.querySelector(".pav-scroll")).toBeNull();
  expect(fit.style.borderRightWidth).toBe("");

  const element = scroller();
  metrics(element, { clientHeight: 100, clientWidth: 80, scrollHeight: 500, scrollWidth: 80, offsetHeight: 100, offsetWidth: 80 });
  const entry = attachScrollbar(element);
  const bar = element.querySelector(".pav-scroll-y");
  expect(bar).not.toBeNull();
  expect(bar.hidden).toBe(false);
  expect(bar.getAttribute("role")).toBe("scrollbar");
  expect(bar.getAttribute("aria-orientation")).toBe("vertical");
  expect(bar.querySelector("[data-icon-key='ui.scroll.up']")).not.toBeNull();
  expect(bar.querySelector("[data-icon-key='ui.scroll.down']")).not.toBeNull();
  expect(element.querySelector(".pav-scroll-x").hidden).toBe(true);
  expect(element.style.boxSizing).toBe("border-box");
  expect(element.style.paddingRight).toBe("14px");
  expect(element.style.borderRightWidth).toBe("");
  expect(element.style.position).toBe("relative");
  expect(bar.style.position).toBe("absolute");
  expect(bar.style.top).toBe("0px");
  expect(bar.style.height).toBe("100px");
  expect(attachScrollbar(element)).toBe(entry);

  const track = bar.querySelector(".pav-scroll-track");
  track.getBoundingClientRect = () => ({ top: 0, left: 0, height: 100, width: 14, right: 14, bottom: 100 });
  track.dispatchEvent(new PointerEvent("pointerdown", { clientY: 100, clientX: 0, bubbles: true, button: 0 }));
  expect(element.scrollTop).toBe(400);

  setScrollbarScale(1, 2);
  expect(element.style.paddingRight).toBe("28px");
  expect(bar.style.width).toBe("28px");
  element.scrollTop = 40;
  element.dispatchEvent(new Event("scroll"));
  expect(bar.style.top).toBe("40px");

  entry.destroy();
  expect(element.querySelector(".pav-scroll")).toBeNull();
  expect(element.style.paddingRight).toBe("");
  expect(element.style.borderRightWidth).toBe("");
  expect(element.style.boxSizing).toBe("");
  expect(element.style.position).toBe("");
});

test("hidden overflow, a preset strip, and an opt-out are not attached", () => {
  const hidden = scroller();
  hidden.style.overflow = "hidden";
  expect(attachScrollbar(hidden)).toBeNull();

  const strip = document.createElement("div");
  strip.className = "pav-icon-preset-scroll";
  const inner = document.createElement("div");
  inner.className = "pane";
  inner.style.overflow = "auto";
  strip.append(inner);
  document.body.append(strip);
  expect(attachScrollbar(inner)).toBeNull();

  const off = scroller();
  off.dataset.pavScroll = "off";
  expect(attachScrollbar(off)).toBeNull();
});

test("a table holder overlays the bar on the table and keeps the gutter on the holder", () => {
  const table = document.createElement("div");
  table.className = "tabulator";
  const holder = document.createElement("div");
  holder.className = "tabulator-tableholder";
  holder.style.overflow = "auto";
  table.append(holder);
  document.body.append(table);
  metrics(holder, { clientHeight: 40, clientWidth: 40, scrollHeight: 200, scrollWidth: 40, offsetHeight: 40, offsetWidth: 50, offsetTop: 8, offsetLeft: 2 });
  attachScrollbar(holder);
  const bar = table.querySelector(".pav-scroll-y");
  expect(bar).not.toBeNull();
  expect(bar.classList.contains("pav-scroll-overlay")).toBe(true);
  expect(holder.querySelector(".pav-scroll")).toBeNull();
  expect(holder.style.borderRightWidth).toBe("14px");
  expect(bar.style.left).toBe("38px");
  const events = [];
  holder.addEventListener("pav-scroll-gutter", () => events.push("gutter"));
  setScrollbarScale(1, 1);
  expect(events).toEqual([]);
  setScrollbarScale(2, 1);
  expect(holder.style.borderRightWidth).toBe("28px");
  expect(events).toEqual(["gutter"]);
});

test("a code editor keeps the bar inside the scroller", () => {
  const editor = document.createElement("div");
  editor.className = "cm-editor";
  const holder = document.createElement("div");
  holder.className = "cm-scroller";
  holder.style.overflow = "auto";
  editor.append(holder);
  document.body.append(editor);
  metrics(holder, { clientHeight: 40, clientWidth: 40, scrollHeight: 200, scrollWidth: 40, offsetHeight: 40, offsetWidth: 40 });
  attachScrollbar(holder);
  const bar = holder.querySelector(".pav-scroll-y");
  expect(bar).not.toBeNull();
  expect(bar.classList.contains("pav-scroll-overlay")).toBe(false);
  expect(editor.querySelector(":scope > .pav-scroll")).toBeNull();
  expect(bar.style.position).toBe("absolute");
  expect(holder.style.paddingRight).toBe("14px");
});

test("an icon toolbar uses the same bar", () => {
  const barHost = document.createElement("div");
  barHost.className = "pav-icon-bar";
  barHost.style.overflow = "auto";
  document.body.append(barHost);
  metrics(barHost, { clientHeight: 30, clientWidth: 40, scrollHeight: 30, scrollWidth: 200, offsetHeight: 30, offsetWidth: 40 });
  attachScrollbar(barHost);
  const bar = barHost.querySelector(".pav-scroll-x");
  expect(bar).not.toBeNull();
  expect(bar.hidden).toBe(false);
  expect(barHost.style.paddingBottom).toBe("14px");
  expect(barHost.querySelector(".pav-scroll-y").hidden).toBe(true);
});

test("an icon toolbar does not grow a vertical bar from the horizontal gutter", () => {
  const barHost = document.createElement("div");
  barHost.className = "pav-icon-bar";
  barHost.style.overflow = "auto";
  document.body.append(barHost);
  metrics(barHost, { clientHeight: 30, clientWidth: 40, scrollHeight: 48, scrollWidth: 200, offsetHeight: 30, offsetWidth: 40 });
  attachScrollbar(barHost);
  expect(barHost.querySelector(".pav-scroll-x").hidden).toBe(false);
  expect(barHost.querySelector(".pav-scroll-y").hidden).toBe(true);
  expect(barHost.style.paddingRight).toBe("");
  expect(barHost.style.paddingBottom).toBe("14px");
});

test("a thumb drag ends when the button is up", () => {
  const element = scroller();
  metrics(element, {
    clientHeight: 100,
    clientWidth: 80,
    scrollHeight: 100,
    scrollWidth: 400,
    offsetHeight: 100,
    offsetWidth: 80,
  });
  const entry = attachScrollbar(element);
  const bar = element.querySelector(".pav-scroll-x");
  const track = bar.querySelector(".pav-scroll-track");
  const thumb = bar.querySelector(".pav-scroll-thumb");
  Object.defineProperty(track, "clientWidth", { configurable: true, get: () => 100 });
  Object.defineProperty(track, "clientHeight", { configurable: true, get: () => 14 });
  element.dispatchEvent(new Event("scroll"));
  const down = { button: 0, buttons: 1, clientX: 10, clientY: 7, bubbles: true, pointerId: 1 };
  thumb.dispatchEvent(new PointerEvent("pointerdown", down));
  expect(document.querySelector(".pav-scroll-shield")).not.toBeNull();
  window.dispatchEvent(new PointerEvent("pointermove", { buttons: 0, clientX: 80, clientY: 7, bubbles: true }));
  expect(element.scrollLeft).toBe(0);
  expect(document.querySelector(".pav-scroll-shield")).toBeNull();
  thumb.dispatchEvent(new PointerEvent("pointerdown", down));
  window.dispatchEvent(new PointerEvent("pointermove", { buttons: 1, clientX: 50, clientY: 7, bubbles: true }));
  expect(element.scrollLeft).toBeGreaterThan(0);
  const moved = element.scrollLeft;
  window.dispatchEvent(new Event("blur"));
  window.dispatchEvent(new PointerEvent("pointermove", { buttons: 1, clientX: 90, clientY: 7, bubbles: true }));
  expect(element.scrollLeft).toBe(moved);
  expect(document.querySelector(".pav-scroll-shield")).toBeNull();
  entry.destroy();
});

test("the message host does not grow a parent bar", () => {
  const host = scroller("mail-reader-frame-host");
  host.style.overflow = "hidden";
  metrics(host, {
    clientHeight: 200,
    clientWidth: 200,
    scrollHeight: 800,
    scrollWidth: 200,
    offsetHeight: 200,
    offsetWidth: 200,
  });
  const root = document.createElement("div");
  root.append(host);
  document.body.append(root);
  installScrollbars(root);
  expect(host.querySelector(".pav-scroll-y")).toBeNull();
  expect(host.querySelector(".pav-scroll-x")).toBeNull();
});

test("a button-bar zoom lays out only the scrollbars on those bars", () => {
  const pane = scroller("pane");
  metrics(pane, { clientHeight: 40, clientWidth: 40, scrollHeight: 200, scrollWidth: 40, offsetHeight: 40, offsetWidth: 40 });
  attachScrollbar(pane);
  const bar = scroller("pav-icon-bar button-bar");
  bar.style.zoom = "2";
  metrics(bar, { clientHeight: 30, clientWidth: 40, scrollHeight: 30, scrollWidth: 200, offsetHeight: 30, offsetWidth: 40 });
  attachScrollbar(bar);
  expect(bar.style.paddingBottom).toBe("7px");
  bar.style.zoom = "1";
  pane.style.paddingRight = "1px";
  relayoutScrollbars((element) => !!element.closest(".button-bar"));
  expect(bar.style.paddingBottom).toBe("14px");
  expect(pane.style.paddingRight).toBe("1px");
});

test("toolbar button rules leave scrollbar arrows at the bar thickness", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../../public/styles/widgets.css"), "utf8");
  expect(css).toMatch(/\.pav-icon-bar \{[^}]*overflow-x:\s*auto;/);
  expect(css).toMatch(/\.pav-icon-bar \{[^}]*overflow-y:\s*hidden;/);
  expect(css).toContain(".pav-root .pav-icon-bar button:not(.pav-scroll-arrow):where(:not(.pav-search-glass):not(.pav-search-clear):not(.pav-search-history-toggle):not(.pav-search-options-toggle):not(.help-jump)) {");
  expect(css).toContain(".pav-root .pav-icon-bar button:not(.pav-scroll-arrow):not(.help-jump):not(.pav-dialog-ok):not(.pav-dialog-cancel):not(.pav-icon-close):not(.pav-icon-flag-clear):not(.pav-search-glass):not(.pav-search-clear):not(.pav-search-history-toggle):not(.pav-search-options-toggle):has(> :is(img, svg, i)) {");
  expect(css).toContain(".pav-root .pav-icon-bar button:not(.pav-scroll-arrow):not(.help-jump):not(.pav-dialog-ok):not(.pav-dialog-cancel):not(.pav-icon-close):not(.pav-icon-flag-clear):not(.pav-search-glass):not(.pav-search-clear):not(.pav-search-history-toggle):not(.pav-search-options-toggle) :is(img, svg, i, .icon) {");
});

test("an arrow steps one row and holding repeats", () => {
  vi.useFakeTimers();
  const element = scroller("nav-body");
  metrics(element, { clientHeight: 100, clientWidth: 80, scrollHeight: 800, scrollWidth: 80, offsetHeight: 100, offsetWidth: 80 });
  const row = document.createElement("button");
  row.setAttribute("role", "treeitem");
  row.getBoundingClientRect = () => ({ height: 22, width: 80, top: 0, left: 0, right: 80, bottom: 22 });
  element.append(row);
  attachScrollbar(element);
  const down = element.querySelector("[aria-label='Scroll down']");
  down.dispatchEvent(new PointerEvent("pointerdown", { button: 0, bubbles: true }));
  expect(element.scrollTop).toBe(22);
  vi.advanceTimersByTime(400);
  expect(element.scrollTop).toBe(22);
  vi.advanceTimersByTime(80);
  expect(element.scrollTop).toBe(44);
  down.dispatchEvent(new PointerEvent("pointerup", { button: 0, bubbles: true }));
  vi.advanceTimersByTime(400);
  expect(element.scrollTop).toBe(44);
  vi.useRealTimers();
});

test("install watches new scrollers and disconnect removes only those bars", () => {
  const root = document.createElement("div");
  document.body.append(root);
  const handle = installScrollbars(root);
  const pane = document.createElement("div");
  pane.className = "pane";
  pane.style.overflow = "auto";
  metrics(pane, { clientHeight: 10, clientWidth: 10, scrollHeight: 40, scrollWidth: 10, offsetHeight: 10, offsetWidth: 10 });
  root.append(pane);
  const nested = document.createElement("div");
  nested.className = "pane";
  nested.style.overflow = "auto";
  root.append(nested);
  return Promise.resolve().then(() => {
    expect(pane.querySelector(".pav-scroll-y")).not.toBeNull();
    expect(nested.querySelector(".pav-scroll")).toBeNull();
    const parent = document.createElement("div");
    parent.style.zoom = "2";
    document.body.append(parent);
    const zoomed = scroller();
    parent.append(zoomed);
    metrics(zoomed, { clientHeight: 20, clientWidth: 20, scrollHeight: 80, scrollWidth: 20, offsetHeight: 20, offsetWidth: 20 });
    attachScrollbar(zoomed);
    expect(ancestorZoom(zoomed)).toBe(2);
    expect(zoomed.style.paddingRight).toBe("7px");
    handle.disconnect();
    expect(pane.querySelector(".pav-scroll")).toBeNull();
    expect(pane.style.borderRightWidth).toBe("");
  });
});
