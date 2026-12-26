/**
 * @vitest-environment jsdom
 */
import { afterEach, beforeEach, expect, test, vi } from "vitest";
import { stubTableLayout } from "./activity/jsdom-layout.js";
import { createApi } from "./api.js";
import { STATUS_FADE_MS, STATUS_HOLD_MS } from "./common/status.js";
import { mount, unmount } from "./index.js";
import { mockTransport } from "./transport/mock.js";

let restoreLayout = null;
beforeEach(() => {
  restoreLayout = stubTableLayout();
});
afterEach(() => {
  unmount();
  if (restoreLayout) restoreLayout();
  document.body.replaceChildren();
});

function wheel(target, { deltaY = -120, deltaMode = 0, ctrlKey = true } = {}) {
  const event = new WheelEvent("wheel", {
    deltaY,
    deltaMode,
    ctrlKey,
    bubbles: true,
    cancelable: true,
  });
  target.dispatchEvent(event);
  return event;
}

function scale(key) {
  const label = document.querySelector(`[data-zoom="${key}"]`);
  return {
    value: label.querySelector("input").value,
    text: label.querySelector(".zoom-value").textContent,
  };
}

function release(input, value) {
  input.value = value;
  input.dispatchEvent(new Event("input", { bubbles: true }));
  input.dispatchEvent(new Event("change", { bubbles: true }));
}

async function settle() {
  await new Promise((resolve) => {
    setTimeout(resolve, 0);
  });
}

test("ctrl wheel steps the pane under the pointer and the switch flips direction", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const scales = [];
  const api = createApi(mockTransport());
  try {
    await mount(el, api, {
      hostServices: {
        setRootFontSize(value) {
          scales.push(value);
        },
      },
    });

    const direction = document.querySelector("#zoom-wheel");
    expect(direction.getAttribute("role")).toBe("switch");
    expect(direction.getAttribute("aria-checked")).toBe("false");
    expect(direction.textContent).toBe("Away zooms in");
    expect(scale("shell").value).toBe("1");
    expect(scales.every((value) => value === 1)).toBe(true);
    const message = document.querySelector("#tabs-message");
    expect(message.hidden).toBe(true);
    expect(message.textContent).toBe("");
    expect(message.previousElementSibling.classList.contains("tabs-main")).toBe(true);
    expect(message.hasAttribute("data-tauri-drag-region")).toBe(false);
    expect(document.querySelector(".tabs-main .tabs-spacer").hasAttribute("data-tauri-drag-region")).toBe(true);

    const month = document.querySelector("#month");
    expect(wheel(month, { deltaY: -40 }).defaultPrevented).toBe(true);
    expect(scale("navBody").value).toBe("1");
    wheel(month, { deltaY: -30 });
    expect(scale("navBody").value).toBe("1");
    wheel(month, { deltaY: -30 });
    expect(scale("navBody")).toEqual({ value: "1.05", text: "105%" });
    expect(message.hidden).toBe(false);
    expect(message.classList.contains("is-shown")).toBe(true);
    expect(message.textContent).toBe("Nav body: 105%");

    const bars = document.querySelector(".nav-buttons");
    expect(wheel(bars).defaultPrevented).toBe(true);
    expect(scale("navButtons")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("shell").value).toBe("1");
    expect(bars.style.zoom).toBe("1.05");
    expect(document.querySelector(".tabs").style.zoom).toBe("1.05");

    wheel(document.querySelector(".tabs"));
    expect(scale("navButtons").value).toBe("1.1");
    expect(document.querySelector(".log-topbar").style.getPropertyValue("--pav-bar-zoom")).toBe("1.1");

    const plain = wheel(bars, { ctrlKey: false });
    expect(plain.defaultPrevented).toBe(false);
    expect(scale("navButtons").value).toBe("1.1");
    expect(message.textContent).toBe("Button bars: 110%");

    wheel(document.querySelector("#mini-cal"));
    expect(scale("navBody").value).toBe("1.1");

    const mailList = document.querySelector("#panel-mail .pane-list");
    const mailDetail = document.querySelector("#panel-mail .pane-detail");
    const mailBody = document.querySelector("#panel-mail .mail-reader-body");
    expect(mailBody.style.zoom).toBe("");
    expect(mailDetail.style.zoom).toBe("");
    expect(document.querySelector("#panel-mail .mail-reader-top").style.zoom).toBe("1");
    expect(document.querySelector("#panel-mail .mail-reader-tabs").classList.contains("button-bar")).toBe(true);
    wheel(mailList);
    expect(scale("mailList").value).toBe("1.05");
    wheel(document.querySelector("#panel-mail .mail-reader-top"));
    expect(scale("mailWrapper").value).toBe("1.05");
    expect(scale("mailDetail").value).toBe("1");
    expect(wheel(mailDetail, { deltaY: 3, deltaMode: 1 }).defaultPrevented).toBe(true);
    expect(scale("mailDetail").value).toBe("0.95");
    expect(mailBody.style.zoom).toBe("");
    expect(mailDetail.style.zoom).toBe("");
    wheel(mailDetail, { deltaY: 4, deltaMode: 2 });
    expect(scale("mailDetail").value).toBe("0.9");

    document.querySelector("#mail-nav-compose").click();
    await settle();
    await settle();
    const composeHeader = document.querySelector(".compose-header");
    const composeBody = document.querySelector(".compose-body");
    expect(composeHeader).not.toBeNull();
    expect(composeBody).not.toBeNull();
    wheel(composeHeader);
    expect(scale("composeHeader")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("composeBody").value).toBe("1");
    expect(composeHeader.style.zoom).toBe("1.05");
    wheel(composeBody);
    expect(scale("composeBody")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("composeHeader").value).toBe("1.05");
    expect(composeBody.style.zoom).toBe("");
    const composeFooter = document.querySelector(".compose-actions");
    expect(composeFooter.classList.contains("button-bar")).toBe(true);
    const paintedBar = [...document.querySelectorAll(".button-bar")].find((bar) => bar !== composeFooter && !bar.closest(".nav-body"));
    expect(paintedBar).toBeTruthy();
    expect(composeFooter.style.zoom).toBe(paintedBar.style.zoom);
    expect(composeFooter.style.getPropertyValue("--pav-bar-zoom")).toBe(paintedBar.style.getPropertyValue("--pav-bar-zoom"));
    wheel(composeFooter);
    expect(scale("navButtons").value).toBe("1.15");
    expect(scale("composeHeader").value).toBe("1.05");
    expect(scale("composeBody").value).toBe("1.05");
    wheel(composeFooter, { deltaY: 120 });
    expect(scale("navButtons").value).toBe("1.1");

    const contacts = document.querySelector("#panel-contacts .pane-list");
    expect(wheel(contacts).defaultPrevented).toBe(true);
    expect(scale("mailList").value).toBe("1.05");
    expect(wheel(document.querySelector("#zoom")).defaultPrevented).toBe(true);
    expect(scale("shell").value).toBe("1");
    expect(wheel(direction).defaultPrevented).toBe(true);
    expect(scale("navButtons").value).toBe("1.1");

    const logBar = document.querySelector(".log-topbar");
    const editor = document.querySelector("[data-activity-pane='log']");
    expect(editor).not.toBeNull();
    wheel(logBar);
    expect(scale("navButtons").value).toBe("1.15");
    expect(scale("log").value).toBe("1");
    wheel(editor);
    expect(scale("log")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("navButtons").value).toBe("1.15");

    const log = document.querySelector('[data-zoom="log"] input');
    release(log, "5");
    wheel(editor);
    expect(scale("log").value).toBe("5");
    release(log, "0.05");
    wheel(editor, { deltaY: 120 });
    expect(scale("log")).toEqual({ value: "0.05", text: "5%" });

    const helpIndex = document.querySelector("#help-index");
    const helpArticle = document.querySelector("#help-article");
    wheel(helpIndex);
    expect(scale("helpIndex")).toEqual({ value: "1.05", text: "105%" });
    expect(helpIndex.style.zoom).toBe("1.05");
    expect(scale("navButtons").value).toBe("1.15");
    expect(wheel(helpArticle, { deltaY: 3, deltaMode: 1 }).defaultPrevented).toBe(true);
    expect(scale("helpContent").value).toBe("0.95");
    expect(helpArticle.style.zoom).toBe("0.95");
    wheel(document.querySelector(".help-bar"));
    expect(scale("navButtons").value).toBe("1.2");
    expect(scale("helpIndex").value).toBe("1.05");
    expect(scale("helpContent").value).toBe("0.95");
    const filterPanel = document.querySelector("#help-filter-panel");
    wheel(filterPanel);
    expect(scale("navButtons")).toEqual({ value: "1.25", text: "125%" });
    expect(message.textContent).toBe("Button bars: 125%");
    expect(filterPanel.style.zoom).toBe("1.25");
    expect(document.querySelector('[data-zoom="filters"]')).toBeNull();

    direction.click();
    expect(direction.getAttribute("aria-checked")).toBe("true");
    expect(direction.textContent).toBe("Toward zooms in");
    wheel(mailList);
    expect(scale("mailList").value).toBe("1");
    expect(scale("shell").value).toBe("1");

    document.querySelector('input[value="dark"]').click();
    await settle();
    document.querySelector("#theme-undo").click();
    await settle();
    expect(document.querySelector('input[name="pav-theme"]:checked').value).toBe("system");
    expect(scale("mailList").value).toBe("1");
    expect(scale("navButtons").value).toBe("1.25");
    expect(scale("log").value).toBe("0.05");
    expect(scale("helpIndex").value).toBe("1.05");
    expect(scale("helpContent").value).toBe("0.95");
    expect(document.querySelector('[data-zoom="filters"]')).toBeNull();
    expect(scales.every((value) => value === 1)).toBe(true);

    await new Promise((resolve) => {
      setTimeout(resolve, 400);
    });
    const stored = await api.prefs.ui.get();
    expect(stored.zoom.wheel).toBe("toward");
    expect(stored.zoom.shell).toBe(1);
    expect(stored.zoom.navButtons).toBe(1.25);
    expect(stored.zoom.navBody).toBe(1.1);
    expect(stored.zoom.mailList).toBe(1);
    expect(stored.zoom.mailDetail).toBe(0.9);
    expect(stored.zoom.mailWrapper).toBe(1.05);
    expect(stored.zoom.log).toBe(0.05);
    expect(stored.zoom.helpIndex).toBe(1.05);
    expect(stored.zoom.helpContent).toBe(0.95);
    expect(stored.zoom.filters).toBe(1);
  } finally {
    unmount();
    el.remove();
  }
}, 20000);

test("a zoom message replaces the previous one and fades out after 2.5 seconds", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  try {
    await mount(el, api, {});
    vi.useFakeTimers();
    const message = document.querySelector("#tabs-message");
    const filters = document.querySelector("#help-filter-panel");
    wheel(filters);
    expect(message.hidden).toBe(false);
    expect(message.classList.contains("is-shown")).toBe(true);
    expect(message.textContent).toBe("Button bars: 105%");
    await vi.advanceTimersByTimeAsync(2000);
    expect(message.hidden).toBe(false);
    expect(message.classList.contains("is-shown")).toBe(true);
    wheel(filters);
    expect(message.textContent).toBe("Button bars: 110%");
    expect(message.classList.contains("is-shown")).toBe(true);
    await vi.advanceTimersByTimeAsync(STATUS_HOLD_MS - 1);
    expect(message.hidden).toBe(false);
    expect(message.classList.contains("is-shown")).toBe(true);
    expect(message.textContent).toBe("Button bars: 110%");
    await vi.advanceTimersByTimeAsync(1);
    expect(message.classList.contains("is-shown")).toBe(false);
    expect(message.hidden).toBe(false);
    expect(message.textContent).toBe("Button bars: 110%");
    wheel(filters);
    expect(message.textContent).toBe("Button bars: 115%");
    expect(message.classList.contains("is-shown")).toBe(true);
    expect(message.hidden).toBe(false);
    await vi.advanceTimersByTimeAsync(STATUS_HOLD_MS);
    expect(message.classList.contains("is-shown")).toBe(false);
    expect(message.hidden).toBe(false);
    await vi.advanceTimersByTimeAsync(STATUS_FADE_MS - 1);
    expect(message.hidden).toBe(false);
    expect(message.textContent).toBe("Button bars: 115%");
    await vi.advanceTimersByTimeAsync(1);
    expect(message.hidden).toBe(true);
    expect(message.textContent).toBe("");
  } finally {
    vi.useRealTimers();
    unmount();
    el.remove();
  }
});

test("reduced motion hides the status line as soon as the hold ends", async () => {
  const previous = window.matchMedia;
  window.matchMedia = (query) => ({
    matches: query === "(prefers-reduced-motion: reduce)",
    media: query,
    addEventListener() {},
    removeEventListener() {},
  });
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  try {
    await mount(el, api, {});
    vi.useFakeTimers();
    const message = document.querySelector("#tabs-message");
    wheel(document.querySelector("#help-filter-panel"));
    expect(message.classList.contains("is-shown")).toBe(true);
    await vi.advanceTimersByTimeAsync(STATUS_HOLD_MS);
    expect(message.classList.contains("is-shown")).toBe(false);
    expect(message.hidden).toBe(true);
    expect(message.textContent).toBe("");
  } finally {
    vi.useRealTimers();
    if (previous) {
      window.matchMedia = previous;
    } else {
      delete window.matchMedia;
    }
    unmount();
    el.remove();
  }
});

test("ctrl wheel on a scrollbar changes Scrollbars and leaves the page", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  try {
    await mount(el, api, { hostServices: {} });
    const body = document.querySelector("[data-settings='features'] .settings-body");
    const bar = document.createElement("div");
    bar.className = "pav-scroll pav-scroll-y";
    const thumb = document.createElement("div");
    thumb.className = "pav-scroll-thumb";
    bar.append(thumb);
    body.append(bar);
    wheel(thumb, { deltaY: -120 });
    expect(scale("scrollbars")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("settings").value).toBe("1");
    wheel(body, { deltaY: -120 });
    expect(scale("settings").value).toBe("1.05");
    expect(scale("scrollbars").value).toBe("1.05");
  } finally {
    unmount();
    el.remove();
  }
});

test("ctrl wheel on the mail tab strip changes Button bars", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  try {
    await mount(el, createApi(mockTransport()), { hostServices: { setRootFontSize() {} } });
    const tabs = document.querySelector("#panel-mail .mail-reader-tabs");
    expect(tabs.classList.contains("button-bar")).toBe(true);
    expect(tabs.style.zoom).toBe("1");
    wheel(tabs);
    expect(scale("navButtons")).toEqual({ value: "1.05", text: "105%" });
    expect(scale("mailDetail").value).toBe("1");
    expect(scale("mailWrapper").value).toBe("1");
    expect(tabs.style.zoom).toBe("1.05");
    expect(document.querySelector("#tabs-message").textContent).toBe("Button bars: 105%");
    wheel(document.querySelector("#panel-mail .mail-reader-zoom"));
    expect(scale("navButtons").value).toBe("1.1");
    expect(scale("mailDetail").value).toBe("1");
  } finally {
    unmount();
    el.remove();
  }
});
