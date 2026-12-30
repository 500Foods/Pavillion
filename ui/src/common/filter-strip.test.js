/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createFilterStrip, refreshFilterLabels } from "./filter-strip.js";
import { setAppliedLabels } from "./icons/labels.js";
import { hasMarks, marksMapOf, marksOf, toggleMark } from "./marks.js";
import { bindRowMenu, closeRadialMenu, openRadialMenu } from "./radial-menu.js";

test("mode chips sit after Expand all and stay pressed through All", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const seen = [];
  const strip = createFilterStrip(panel, {
    modes: [
      { id: "unthreaded", label: "Unthreaded", icon: "mail.filter.unthreaded" },
      { id: "threaded", label: "Threaded", icon: "mail.filter.threaded" },
    ],
    mode: "unthreaded",
    onMode(next) {
      seen.push(next);
    },
  });
  const ids = [...panel.querySelectorAll(".pav-filter-chip")].map((button) => button.dataset.filter);
  expect(ids.slice(0, 5)).toEqual(["all", "collapse", "expand", "unthreaded", "threaded"]);
  panel.querySelector('[data-filter="threaded"]').click();
  expect(seen).toEqual(["threaded"]);
  expect(strip.mode()).toBe("threaded");
  panel.querySelector('[data-filter="all"]').click();
  expect(strip.mode()).toBe("threaded");
  strip.stop();
  panel.remove();
});

test("the strip lists All, Collapse all, then Expand all", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const strip = createFilterStrip(panel);
  const ids = [...panel.querySelectorAll(".pav-filter-chip")].map((button) => button.dataset.filter);
  expect(ids.slice(0, 3)).toEqual(["all", "collapse", "expand"]);
  expect(panel.querySelector('[data-filter="all"]').dataset.pavTipSide).toBe("left");
  expect(panel.querySelectorAll(".pav-filter-line")).toHaveLength(2);
  strip.stop();
  panel.remove();
});

test("a saved search chip uses the query as its tip and runs on click", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const seen = [];
  const strip = createFilterStrip(panel, {
    savedSearches: [{ id: "s1", name: "Unread", query: "is:unread" }],
    onSaved(item) {
      seen.push(item.query);
    },
  });
  const chip = panel.querySelector("[data-saved='s1']");
  expect(chip).not.toBeNull();
  expect(chip.dataset.pavTip).toBe("is:unread");
  chip.click();
  expect(seen).toEqual(["is:unread"]);
  strip.stop();
  panel.remove();
});

test("the mailbox strip places chip tips on the right", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const strip = createFilterStrip(panel, { tipSide: "right" });
  expect(panel.querySelector('[data-filter="all"]').dataset.pavTipSide).toBe("right");
  strip.stop();
  panel.remove();
});

test("the strip combines pressed marks and All clears them", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const seen = [];
  const cleared = [];
  const strip = createFilterStrip(panel, {
    onChange(pressed) {
      seen.push(pressed);
    },
    onAll() {
      cleared.push(true);
    },
  });
  expect(panel.querySelector('[data-filter="all"]').getAttribute("aria-pressed")).toBe("true");
  panel.querySelector('[data-mark="heart"]').click();
  panel.querySelector('[data-mark="star"]').click();
  expect(strip.pressed()).toEqual(["heart", "star"]);
  expect(seen.at(-1)).toEqual(["heart", "star"]);
  panel.querySelector('[data-filter="all"]').click();
  expect(strip.pressed()).toEqual([]);
  expect(cleared).toEqual([true]);
  strip.stop();
  panel.remove();
});

test("All flips the glyph, a stalled frame cannot finish it, and a replacement keeps the scale", () => {
  window.matchMedia = vi.fn(() => ({ matches: false }));
  let now = 0;
  const queued = [];
  const previousFrame = window.requestAnimationFrame;
  const previousCancel = window.cancelAnimationFrame;
  const previousPerformance = window.performance;
  window.requestAnimationFrame = (fn) => {
    queued.push(fn);
    return queued.length;
  };
  window.cancelAnimationFrame = (id) => {
    queued[id - 1] = null;
  };
  window.performance = { now: () => now };
  function frames(ms) {
    now += ms;
    const batch = queued.splice(0, queued.length);
    for (const fn of batch) {
      if (fn) {
        fn(now);
      }
    }
  }
  const panel = document.createElement("div");
  document.body.append(panel);
  try {
    const strip = createFilterStrip(panel);
    const all = panel.querySelector('[data-filter="all"]');
    const wrap = () => all.querySelector(".pav-filter-flip");
    const glyphOf = () => wrap().querySelector(":scope > .icon, :scope > svg, :scope > img")
      || all.querySelector(":scope > .icon, :scope > svg, :scope > img");
    all.click();
    expect(all.classList.contains("is-flipping")).toBe(true);
    expect(glyphOf().style.scale).toBe("");
    frames(800);
    expect(all.classList.contains("is-flipping")).toBe(true);
    const early = glyphOf().style.scale;
    expect(early).not.toBe("");
    expect(wrap().style.scale).toBe("");
    all.click();
    frames(800);
    expect(all.classList.contains("is-flipping")).toBe(true);
    expect(glyphOf().style.scale).toBe(early);
    const icon = glyphOf();
    const replacement = icon.cloneNode(true);
    icon.replaceWith(replacement);
    frames(16);
    expect(all.classList.contains("is-flipping")).toBe(true);
    expect(wrap().contains(replacement)).toBe(true);
    expect(replacement.style.scale).not.toBe("");
    expect(replacement.style.scale).not.toBe(early);
    expect(icon.style.scale).toBe("");
    expect(wrap().style.scale).toBe("");
    const scales = [];
    let guard = 0;
    while (all.classList.contains("is-flipping") && guard < 40) {
      frames(16);
      scales.push((glyphOf() && glyphOf().style.scale) || "");
      guard += 1;
    }
    expect(scales.some((value) => value.startsWith("-"))).toBe(true);
    expect(all.classList.contains("is-flipping")).toBe(false);
    expect(replacement.style.scale).toBe("");
    expect(wrap().style.scale).toBe("");
    frames(16);
    expect(all.classList.contains("is-flipping")).toBe(false);
    strip.stop();
  } finally {
    panel.remove();
    window.requestAnimationFrame = previousFrame;
    window.cancelAnimationFrame = previousCancel;
    window.performance = previousPerformance;
    delete window.matchMedia;
  }
});

test("All still flips a glyph that landed beside the wrapper", () => {
  window.matchMedia = vi.fn(() => ({ matches: false }));
  let now = 0;
  const queued = [];
  const previousFrame = window.requestAnimationFrame;
  const previousCancel = window.cancelAnimationFrame;
  const previousPerformance = window.performance;
  window.requestAnimationFrame = (fn) => {
    queued.push(fn);
    return queued.length;
  };
  window.cancelAnimationFrame = (id) => {
    queued[id - 1] = null;
  };
  window.performance = { now: () => now };
  function frames(ms) {
    now += ms;
    const batch = queued.splice(0, queued.length);
    for (const fn of batch) {
      if (fn) {
        fn(now);
      }
    }
  }
  const panel = document.createElement("div");
  document.body.append(panel);
  try {
    const strip = createFilterStrip(panel);
    const all = panel.querySelector('[data-filter="all"]');
    const icon = all.querySelector(".pav-filter-flip .icon, .pav-filter-flip svg, .pav-filter-flip img");
    all.append(icon);
    all.click();
    frames(800);
    expect(all.classList.contains("is-flipping")).toBe(true);
    expect(icon.parentElement).toBe(all);
    expect(icon.style.scale).not.toBe("");
    expect(all.querySelector(".pav-filter-flip").style.scale).toBe("");
    expect(all.querySelector(".pav-filter-flip").contains(icon)).toBe(false);
    strip.stop();
  } finally {
    panel.remove();
    window.requestAnimationFrame = previousFrame;
    window.cancelAnimationFrame = previousCancel;
    window.performance = previousPerformance;
    delete window.matchMedia;
  }
});

test("All starts the flip after clearing marks and refreshing search results", () => {
  const panel = document.createElement("div");
  const order = [];
  const strip = createFilterStrip(panel, {
    onChange(pressed, action) {
      if (action === "all") {
        expect(pressed).toEqual([]);
        order.push("marks");
      }
    },
    onAll() {
      expect(panel.querySelector(".is-flipping")).toBeNull();
      order.push("search");
    },
  });
  panel.querySelector('[data-mark="heart"]').click();
  const all = panel.querySelector('[data-filter="all"]');
  all.click();
  expect(order).toEqual(["marks", "search"]);
  expect(all.classList.contains("is-flipping")).toBe(true);
  strip.stop();
});

test("All does not flip under prefers-reduced-motion, but still clears", () => {
  window.matchMedia = vi.fn((query) => ({ matches: query === "(prefers-reduced-motion: reduce)" }));
  const panel = document.createElement("div");
  document.body.append(panel);
  const cleared = [];
  const strip = createFilterStrip(panel, {
    onAll() {
      cleared.push(true);
    },
  });
  panel.querySelector('[data-mark="heart"]').click();
  panel.querySelector('[data-filter="all"]').click();
  expect(panel.querySelector('[data-filter="all"]').classList.contains("is-flipping")).toBe(false);
  expect(strip.pressed()).toEqual([]);
  expect(cleared).toEqual([true]);
  strip.stop();
  panel.remove();
  delete window.matchMedia;
});

test("a saved mark label is the strip tooltip and the radial hint", () => {
  setAppliedLabels({ "filter.star": "Project" });
  const panel = document.createElement("div");
  document.body.append(panel);
  const strip = createFilterStrip(panel);
  expect(panel.querySelector('[data-mark="star"]').getAttribute("aria-label")).toBe("Project");
  expect(panel.querySelector('[data-mark="star"]').getAttribute("data-pav-tip")).toBe("Project");
  setAppliedLabels({ "filter.star": "Later" });
  refreshFilterLabels(panel, { "filter.star": "Later" });
  expect(panel.querySelector('[data-mark="star"]').getAttribute("aria-label")).toBe("Later");
  strip.stop();
  panel.remove();
  setAppliedLabels({});
});

test("marks combine as AND and toggle", () => {
  expect(hasMarks({ marks: ["heart", "star"] }, ["heart", "star"])).toBe(true);
  expect(hasMarks({ marks: ["heart"] }, ["heart", "star"])).toBe(false);
  expect(toggleMark(["heart"], "star")).toEqual(["heart", "star"]);
  expect(marksOf({ marks: ["heart", "nope"] })).toEqual(["heart"]);
  expect(marksMapOf({ "nav.mail": ["heart", "nope"], bad: "x" })).toEqual({ "nav.mail": ["heart"] });
});

test("the radial menu toggles a mark and leaves the right half disabled", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const row = document.createElement("div");
  row.setAttribute("role", "treeitem");
  row.dataset.nodeId = "inbox";
  root.append(row);
  document.body.append(root);
  const marks = [];
  const chosen = [];
  const applied = ["heart"];
  const menu = bindRowMenu(root, {
    rowData() {
      return { id: "inbox", marks: applied };
    },
    selectedRow() {
      return row;
    },
    onSelect(picked) {
      chosen.push(picked);
    },
    onMark(data, name, on) {
      marks.push({ id: data.id, name, on });
      if (on && !applied.includes(name)) {
        applied.push(name);
      }
      if (!on) {
        const at = applied.indexOf(name);
        if (at >= 0) {
          applied.splice(at, 1);
        }
      }
    },
  });
  expect(row.querySelector(".pav-row-menu")).toBeNull();
  row.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, clientX: 40, clientY: 50 }));
  expect(chosen).toEqual([row]);
  const radial = document.querySelector(".pav-radial");
  expect(radial).not.toBeNull();
  expect(radial.style.left).toBe("40px");
  expect(radial.style.top).toBe("50px");
  expect(radial.querySelector('[data-mark="heart"]').dataset.hour).toBe("9");
  expect(radial.querySelector('[data-mark="briefcase"]').dataset.hour).toBe("2");
  expect(radial.querySelector('[data-action="move"]').dataset.hour).toBe("3");
  expect(radial.querySelector('[data-action="reload"]').dataset.hour).toBe("8");
  expect(radial.querySelector('[data-mark="heart"]').getAttribute("aria-checked")).toBe("true");
  expect(radial.querySelector('[data-action="move"]').disabled).toBe(true);
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("");
  radial.querySelector('[data-mark="star"]').dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("Star");
  radial.querySelector('[data-action="move"]').dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("Move");
  radial.querySelector('[data-action="move"]').dispatchEvent(new PointerEvent("pointerleave", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("");
  radial.querySelector('[data-mark="star"]').click();
  radial.querySelector('[data-mark="clock"]').click();
  expect(marks).toEqual([
    { id: "inbox", name: "star", on: true },
    { id: "inbox", name: "clock", on: true },
  ]);
  expect(radial.querySelector('[data-mark="star"]').getAttribute("aria-checked")).toBe("true");
  expect(radial.querySelector('[data-mark="clock"]').getAttribute("aria-checked")).toBe("true");
  radial.querySelector(".pav-radial-disc").click();
  row.dispatchEvent(new MouseEvent("dblclick", { bubbles: true, cancelable: true, clientX: 40, clientY: 50 }));
  expect(chosen).toEqual([row, row]);
  const again = document.querySelector(".pav-radial");
  expect(again).not.toBeNull();
  expect(again.querySelector('[data-mark="heart"]').getAttribute("aria-checked")).toBe("true");
  expect(again.querySelector('[data-mark="star"]').getAttribute("aria-checked")).toBe("true");
  expect(again.querySelector('[data-mark="clock"]').getAttribute("aria-checked")).toBe("true");
  expect(again.querySelector('[data-mark="tag"]').getAttribute("aria-checked")).toBe("false");
  menu.stop();
  root.remove();
});

test("the radial hint uses a saved mark label", () => {
  setAppliedLabels({ "filter.star": "Project" });
  const root = document.createElement("div");
  root.className = "pav-root";
  const row = document.createElement("div");
  row.setAttribute("role", "treeitem");
  root.append(row);
  document.body.append(root);
  const menu = bindRowMenu(root, {
    rowData() {
      return { id: "inbox", marks: [] };
    },
    selectedRow() {
      return row;
    },
  });
  row.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, clientX: 40, clientY: 50 }));
  const radial = document.querySelector(".pav-radial");
  radial.querySelector('[data-mark="star"]').dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("Project");
  menu.stop();
  root.remove();
  setAppliedLabels({});
});

test("openRadialMenu places the menu on the nearest pav-root", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const anchor = document.createElement("button");
  root.append(anchor);
  document.body.append(root);
  openRadialMenu(anchor, { marks: [] });
  expect(root.querySelector(".pav-radial")).not.toBeNull();
  closeRadialMenu();
  root.remove();
});

test("an unused radial slot stays empty, and a disabled action keeps its icon and hint", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const anchor = document.createElement("button");
  root.append(anchor);
  document.body.append(root);
  openRadialMenu(anchor, { marks: [] }, {
    actions: [
      { id: "copy", label: "Copy", icon: "row.copy", enabled: true, onClick() {} },
      { id: "reload", label: "Reload", icon: "row.reload", enabled: false, onClick() {} },
    ],
  });
  const radial = root.querySelector(".pav-radial");
  const copy = radial.querySelector('[data-action="copy"]');
  const reload = radial.querySelector('[data-action="reload"]');
  const empty = radial.querySelector('[data-action="slot-2"]');
  expect(copy.disabled).toBe(false);
  expect(copy.querySelector(".icon, svg, img")).not.toBeNull();
  expect(reload.disabled).toBe(true);
  expect(reload.querySelector(".icon, svg, img")).not.toBeNull();
  expect(empty.disabled).toBe(true);
  expect(empty.classList.contains("pav-radial-empty")).toBe(true);
  expect(empty.querySelector(".icon, svg, img")).toBeNull();
  expect(empty.getAttribute("aria-hidden")).toBe("true");
  expect(radial.querySelectorAll(".pav-radial-empty")).toHaveLength(4);
  copy.dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("Copy");
  reload.dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("Reload");
  reload.dispatchEvent(new PointerEvent("pointerleave", { bubbles: true }));
  empty.dispatchEvent(new PointerEvent("pointerenter", { bubbles: true }));
  expect(radial.querySelector(".pav-radial-hint").textContent).toBe("");
  closeRadialMenu();
  root.remove();
});
