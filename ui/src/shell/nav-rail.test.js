/**
 * @vitest-environment jsdom
 */
import { afterEach, expect, test } from "vitest";
import { createApi } from "../api.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";
import { railsNeedCompact, railFits } from "./nav-rail.js";

afterEach(() => {
  unmount();
  document.body.replaceChildren();
});

async function boot(ui) {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  if (ui) {
    await api.prefs.ui.set(ui);
  }
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  return { root: el.querySelector(".pav-root"), api };
}

test("a bar fits only while each visible icon still has one cell", () => {
  expect(railFits(320, 4, 36)).toBe(true);
  expect(railFits(143, 4, 36)).toBe(false);
  expect(railsNeedCompact(320, 4, 4, 36)).toBe(false);
  expect(railsNeedCompact(143, 4, 4, 36)).toBe(true);
  expect(railsNeedCompact(200, 7, 4, 36)).toBe(true);
});

test("the tab caret hides the nav and a narrow nav uses hamburgers", { timeout: 15000 }, async () => {
  const { root, api } = await boot();
  const nav = root.querySelector("#nav");
  const caret = root.querySelector("#nav-toggle");
  expect(caret).not.toBeNull();
  expect(root.querySelector(".tabs").firstElementChild).toBe(caret);
  expect(caret.getAttribute("aria-pressed")).toBe("true");
  expect(nav.classList.contains("is-hidden")).toBe(false);

  caret.click();
  expect(nav.classList.contains("is-hidden")).toBe(true);
  expect(caret.getAttribute("aria-pressed")).toBe("false");
  expect(caret.getAttribute("aria-label")).toBe("Show navigation");
  expect(root.querySelector("#nav-resize").hidden).toBe(true);
  await new Promise((resolve) => {
    setTimeout(resolve, 350);
  });
  expect((await api.prefs.ui.get()).nav.hidden).toBe(true);

  caret.click();
  expect(nav.classList.contains("is-hidden")).toBe(false);
  expect(caret.getAttribute("aria-pressed")).toBe("true");

  await api.prefs.ui.set({ nav: { width: 80, hidden: false } });
  unmount();
  const again = await boot({ nav: { width: 80, hidden: false } });
  const narrow = again.root.querySelector("#nav");
  expect(narrow.classList.contains("is-rail-compact")).toBe(true);
  const topToggle = narrow.querySelector(".nav > .nav-buttons .nav-rail-toggle");
  const bottomToggle = narrow.querySelectorAll(".nav > .nav-buttons .nav-rail-toggle")[1];
  expect(topToggle.hidden).toBe(false);
  expect(bottomToggle.hidden).toBe(false);
  expect(narrow.querySelector('.nav-rail-menu [data-rail="mail"]')).not.toBeNull();
  expect(narrow.querySelector('.nav-rail-menu [data-rail="settings"]')).not.toBeNull();
  expect(narrow.querySelector('.nav-rail-menu [data-rail="mail"]').dataset.pavTipSide).toBe("right");
  expect(narrow.querySelector(".nav-rail-toggle").hidden).toBe(false);

  topToggle.click();
  const topMenu = narrow.querySelector(".nav > .nav-buttons .nav-rail-menu");
  expect(topMenu.hidden).toBe(false);
  topMenu.querySelector('[data-rail="files"]').click();
  expect(topMenu.hidden).toBe(true);
  expect(again.root.querySelector('[data-section="files"]').getAttribute("aria-pressed")).toBe("true");
});

test("a hidden nav comes back hidden at the saved width", async () => {
  const { root } = await boot({ nav: { width: 410, hidden: true } });
  const nav = root.querySelector("#nav");
  expect(nav.classList.contains("is-hidden")).toBe(true);
  expect(root.querySelector("#nav-toggle").getAttribute("aria-pressed")).toBe("false");
  root.querySelector("#nav-toggle").click();
  expect(nav.classList.contains("is-hidden")).toBe(false);
  expect(nav.style.width).toBe("410px");
});
