/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import licenseText from "../../../LICENSE.md?raw";
import { createApi } from "../api.js";
import { createHelpView, filterHelp } from "./view.js";
import { helpPages } from "./pages.js";
import { APP_VERSION } from "../version.js";
import { registryEntry } from "../common/icons/registry.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";

test("help search matches one page, and every row is a page", () => {
  expect(helpPages[0].id).toBe("app");
  expect(helpPages[0].title).toBe(`Pavillion ${APP_VERSION}`);
  expect(helpPages[1].id).toBe("license");
  expect(helpPages[2].id).toBe("introduction");
  expect(helpPages.find((page) => page.id === "introduction").title).toBe("User Guide");
  expect(helpPages.find((page) => page.id === "developer").title).toBe("Developer Guide");
  expect(helpPages.find((page) => page.id === "license").title).toBe("Software License");
  expect(helpPages.find((page) => page.id === "license").paragraphs).toEqual([]);
  expect(helpPages.find((page) => page.id === "license").code).toContain("MIT License");
  expect(helpPages.find((page) => page.id === "app").paragraphs).toEqual([]);
  expect(helpPages.some((page) => page.id === "introduction.licenses")).toBe(false);
  expect(helpPages.find((page) => page.id === "introduction.about").title).toBe("About Pavillion");
  expect(filterHelp(helpPages, "").map((page) => page.id)).toContain("developer");
  expect(filterHelp(helpPages, "").length).toBe(helpPages.length);
  expect(filterHelp(helpPages, "Mail").some((page) => page.id === "mail")).toBe(true);
  expect(filterHelp(helpPages, "toward").map((page) => page.id)).toEqual(["settings.zoom", "settings.icons", "settings.accounts"]);
  expect(filterHelp(helpPages, "no-such-token")).toEqual([]);
  expect(filterHelp(helpPages, "pavillion-index").map((page) => page.id)).toEqual(["developer.index"]);
  expect(filterHelp(helpPages, "EEE").map((page) => page.id)).toContain("settings.formats.tokens");
  const tokens = helpPages.find((page) => page.id === "settings.formats.tokens");
  expect(tokens.parentId).toBe("settings.formats");
  expect(tokens.tokens).toBe(true);
  expect(helpPages.find((page) => page.id === "app").iconKey).toBe("nav.mail");
  expect(helpPages.find((page) => page.id === "introduction").iconKey).toBe("ui.folder");
  expect(helpPages.find((page) => page.id === "settings.formats.tokens").iconKey).toBe("ui.page");
  expect(helpPages.find((page) => page.id === "settings.features").iconKey).toBe("settings.nav.features");
  for (const page of helpPages) {
    expect(page.iconKey, page.id).not.toMatch(/^help\.topic\./);
    const entry = registryEntry(page.iconKey);
    expect(entry, page.id).not.toBeNull();
    expect(entry.alias, page.id).toBeUndefined();
    expect(Array.isArray(page.paragraphs), page.id).toBe(true);
    if (page.parentId) {
      expect(helpPages.some((other) => other.id === page.parentId), page.id).toBe(true);
    }
  }
});

test("the help button opens the index and search opens a page", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  try {
    await mount(el, createApi(mockTransport()));
    document.querySelector('[data-section="help"]').click();
    const panel = document.querySelector("#panel-help");
    expect(panel.hidden).toBe(false);
    await vi.waitFor(() => {
      expect(document.querySelector("#help-article h2").textContent).toBe(`Pavillion ${APP_VERSION}`);
    });
    expect(document.querySelector("#help-article .pav-mark-lockup img").getAttribute("src")).toBe("/mark.png");
    expect(document.querySelector("#help-article .pav-mark-lockup h2")).not.toBeNull();
    expect(document.querySelector("#help-index").textContent).toContain("Developer Guide");
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");
    expect(document.querySelector("#open-test-tab").hidden).toBe(true);
    await vi.waitFor(() => {
      expect(document.querySelector("#help-article").textContent).toContain("API version: 3");
    });
    expect(document.querySelector("#help-article").textContent).toContain("Release date: 2026-12-21");
    expect(document.querySelector("#help-article").textContent).toMatch(/API version: 3$/);
    expect(document.querySelectorAll("#help-article > p")).toHaveLength(0);
    expect(document.querySelector("#help-index").textContent).toContain("Software License");
    expect(document.querySelector("#help-index").textContent).not.toContain("Licenses");

    const search = document.querySelector("#help-search");
    search.value = "toward";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    expect(document.querySelector("#help-index").textContent).toContain("Zoom");
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");
    expect(document.querySelector("#help-index").textContent).not.toContain("Mail");

    document.querySelector('#help-index button[data-help-section="zoom"]').click();
    expect(document.querySelector("#help-article h2").textContent).toBe("Zooms");
    expect(document.querySelector("#help-article").textContent).toContain("Away zooms in");
    expect(document.querySelector("#help-article").textContent).toContain("toward");
    expect(document.querySelector("#help-article").textContent).not.toContain("Dragging an icon");

    search.value = "no-such-token";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    expect(document.querySelector("#help-article").textContent).toBe("No matching pages.");

    search.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
    expect(search.value).toBe("");
    expect(document.querySelector("#help-article h2").textContent).toBe("Zooms");
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");
  } finally {
    unmount();
    el.remove();
  }
});

test("dragging the help bar resizes the index and saves the ratio", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  try {
    await mount(el, api);
    const handle = document.querySelector('[data-split="help"]');
    const index = document.querySelector("#help-index");
    const article = document.querySelector("#help-article");
    expect(handle.getAttribute("aria-label")).toBe("Resize help panes");
    expect(handle.previousElementSibling).toBe(index);
    expect(handle.nextElementSibling).toBe(article);
    expect(parseFloat(index.style.flexBasis)).toBeCloseTo(25);

    const parent = handle.parentElement;
    parent.getBoundingClientRect = () => ({
      left: 0,
      width: 1000,
      top: 0,
      height: 400,
      right: 1000,
      bottom: 400,
      x: 0,
      y: 0,
      toJSON() {
        return {};
      },
    });
    handle.setPointerCapture = () => {};
    const pointer = (type, clientX) => new PointerEvent(type, {
      bubbles: true,
      cancelable: true,
      clientX,
      button: 0,
      pointerId: 1,
    });
    handle.dispatchEvent(pointer("pointerdown", 400));
    handle.dispatchEvent(pointer("pointermove", 400));
    expect(parseFloat(index.style.flexBasis)).toBeCloseTo(40);
    handle.dispatchEvent(pointer("pointerup", 40));
    expect(parseFloat(index.style.flexBasis)).toBeCloseTo(15);
    handle.dispatchEvent(pointer("pointerdown", 900));
    handle.dispatchEvent(pointer("pointerup", 900));
    expect(parseFloat(index.style.flexBasis)).toBeCloseTo(60);

    await new Promise((resolve) => {
      setTimeout(resolve, 400);
    });
    const stored = await api.prefs.ui.get();
    expect(stored.help.split).toBeCloseTo(0.6);
    expect(stored.help.min).toBe(0.15);
    expect(stored.help.max).toBe(0.6);
  } finally {
    unmount();
    el.remove();
  }
});

test("D-10: the Help toolbar has the title, search, then Back to the opener", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  try {
    await mount(el, createApi(mockTransport()));
    document.querySelector('[data-section="help"]').click();
    await vi.waitFor(() => {
      expect(document.querySelector("#help-toolbar .pav-module-title")).not.toBeNull();
    });
    const bar = document.querySelector("#help-toolbar");
    const title = bar.querySelector(".pav-module-title");
    expect(title.textContent).toBe("Help");
    expect(title.querySelector("[data-icon-key='nav.help']")).not.toBeNull();
    const appIcon = document.querySelector("#help-index [data-node-id='app'] [data-icon-key='nav.mail']");
    expect(appIcon.tagName).toBe("IMG");
    expect(appIcon.getAttribute("src")).toBe("pav-system://mark");
    expect(document.querySelector("#help-search").placeholder).toBe("Search help");
    expect(document.querySelector("#help-back").classList.contains("pav-labeled-action")).toBe(true);
    for (const id of ["help-copy", "help-save", "help-print"]) {
      expect(document.querySelector(`#${id}`).classList.contains("pav-labeled-action")).toBe(true);
    }
    const ids = [...bar.querySelectorAll("#help-search, #help-back")].map((c) => c.id);
    expect(ids.indexOf("help-search")).toBeLessThan(ids.indexOf("help-back"));
    expect(bar.querySelector(".help-jump")).toBeNull();
    expect(document.querySelector("#help-search").closest(".pav-search").nextElementSibling.id).toBe("help-back");
    const mailJump = document.querySelector("#mail-workspace-toolbar .help-jump");
    expect(mailJump).not.toBeNull();
    expect(document.querySelector("#mail-workspace-toolbar #mail-toolbar-search").nextElementSibling).toBe(mailJump);
    const treeJump = document.querySelector(".mail-nav-head .help-jump");
    expect(treeJump).not.toBeNull();
    expect(treeJump.dataset.helpSection).toBe("tree");
    mailJump.click();
    expect(document.querySelector("#panel-help").hidden).toBe(false);
    await vi.waitFor(() => {
      expect(document.querySelector("#help-article h2").textContent).toBe("Mail");
    });
    treeJump.click();
    expect(document.querySelector("#help-article h2").textContent).toBe("Mail folders");
    const botsJump = document.querySelector(".bots-bar .help-jump");
    expect(botsJump).not.toBeNull();
    expect(botsJump.dataset.helpPage).toBe("bots");
    expect(botsJump.dataset.helpSection).toBe("section");
    botsJump.click();
    expect(document.querySelector("#help-article h2").textContent).toBe("Grok Bots");
    document.querySelector("#help-back").click();
    document.querySelector('[data-section="settings"]').click();
    document.querySelector('[data-heading="accounts"]').click();
    document.querySelector('.help-jump[data-help-section="accounts"]').click();
    expect(document.querySelector("#panel-help").hidden).toBe(false);
    expect(document.querySelector("#help-article h2").textContent).toBe("Accounts");
    expect(document.querySelector('#help-index [data-node-id="settings"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
    expect(document.querySelector('#help-index [data-node-id="settings.accounts"] [role="treeitem"]').getAttribute("aria-current")).toBe("true");
    const back = document.querySelector("#help-back");
    expect(back.disabled).toBe(false);
    back.click();
    expect(document.querySelector("#panel-help").hidden).toBe(true);
    expect(document.querySelector('[data-settings="accounts"]').hidden).toBe(false);
  } finally {
    unmount();
    el.remove();
  }
});

test("the Help chevron toggles the filter panel and rotates", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  try {
    await mount(el, createApi(mockTransport()));
    document.querySelector('[data-section="help"]').click();
    await vi.waitFor(() => {
      expect(document.querySelector("#help-toolbar .pav-module-title")).not.toBeNull();
    });
    const bar = document.querySelector("#help-toolbar");
    const title = bar.querySelector(".pav-module-title");
    const chevron = document.querySelector("#help-filter-toggle");
    expect(chevron).not.toBeNull();
    const chevronIcon = chevron.querySelector("[data-icon-key]");
    expect(chevronIcon.getAttribute("data-icon-key")).toBe("ui.disclosure");
    expect(chevronIcon.className).toContain("fa-chevron-right");
    expect(chevron.querySelector(".pav-filter-caret")).not.toBeNull();
    expect(chevron.querySelector(".pav-filter-caret").contains(chevronIcon)).toBe(true);
    /* chevron is the first child, followed by the separator and the title */
    expect(bar.firstElementChild).toBe(chevron);
    expect(chevron.previousElementSibling).toBeNull();
    const separator = bar.querySelector(".help-filter-separator");
    expect(separator).not.toBeNull();
    expect(chevron.nextElementSibling).toBe(separator);
    expect(separator.nextElementSibling).toBe(title);

    const panel = document.querySelector("#help-filter-panel");
    expect(panel).not.toBeNull();
    expect(panel.getAttribute("aria-hidden")).toBe("true");
    expect(chevron.getAttribute("aria-pressed")).toBe("false");
    expect(chevron.dataset.pavTipSide).toBe("left");
    const chips = [...panel.querySelectorAll(".pav-filter-chip")].map((button) => button.dataset.filter);
    expect(chips.slice(0, 3)).toEqual(["all", "collapse", "expand"]);

    chevron.click();
    expect(chevron.getAttribute("aria-pressed")).toBe("true");
    expect(panel.getAttribute("aria-hidden")).toBe("false");

    chevron.click();
    expect(chevron.getAttribute("aria-pressed")).toBe("false");
    expect(panel.getAttribute("aria-hidden")).toBe("true");

    /* Space and Enter also toggle */
    chevron.dispatchEvent(new KeyboardEvent("keydown", { key: " ", bubbles: true, cancelable: true }));
    expect(chevron.getAttribute("aria-pressed")).toBe("true");
    chevron.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    expect(chevron.getAttribute("aria-pressed")).toBe("false");
  } finally {
    unmount();
    el.remove();
  }
});

test("the filter strip shows pages that carry a pressed mark", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  try {
    await api.mark.set({ kind: "help", id: "developer", mark: "heart", on: true });
    await mount(el, api);
    document.querySelector('[data-section="help"]').click();
    await vi.waitFor(() => {
      expect(document.querySelector('#help-filter-panel [data-mark="heart"]')).not.toBeNull();
    });
    const panel = document.querySelector("#help-filter-panel");
    const heart = panel.querySelector('[data-mark="heart"]');
    const all = panel.querySelector('[data-filter="all"]');
    expect(heart).not.toBeNull();
    expect(all).not.toBeNull();
    await vi.waitFor(() => {
      expect(document.querySelector('#help-index [data-node-id="developer"] .pav-row-mark')).not.toBeNull();
    });
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");

    heart.click();
    expect(heart.getAttribute("aria-pressed")).toBe("true");
    expect(document.querySelector("#help-index").textContent).toContain("Developer Guide");
    expect(document.querySelector("#help-index").textContent).not.toContain("User Guide");

    all.click();
    expect(all.getAttribute("aria-pressed")).toBe("true");
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");

    const search = document.querySelector("#help-search");
    search.value = "toward";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");
    expect(document.querySelector("#help-index").textContent).not.toContain("Mail");
    heart.click();
    all.click();
    expect(search.value).toBe("");
    expect(heart.getAttribute("aria-pressed")).toBe("false");
    expect(document.querySelector("#help-index").textContent).toContain("User Guide");
    expect(document.querySelector('#help-index [data-node-id="developer"] .pav-row-mark')).not.toBeNull();
    const article = document.querySelector("#help-article").firstElementChild;
    all.click();
    expect(document.querySelector("#help-article").firstElementChild).toBe(article);
  } finally {
    unmount();
    el.remove();
  }
});

test("the Software License page is only the license text", () => {
  const root = document.createElement("div");
  // html-ok: static test fixture, not outside data.
  root.innerHTML = '<div id="help-toolbar"></div><div class="help-content"><div id="help-index"></div><div id="help-article"></div></div><div id="help-toolbar-bottom"></div>';
  document.body.append(root);
  const view = createHelpView(root, helpPages, { state: { expanded: [], selected: "app" } });
  try {
    expect(view.open("license", "mit")).toBe(true);
    const article = root.querySelector("#help-article");
    expect(article.getAttribute("aria-label")).toBe("Software License");
    expect(article.querySelector("h2, .help-code")).toBeNull();
    expect(article.querySelector(".help-license")).not.toBeNull();
    expect(article.textContent).toBe(licenseText);
    expect(view.open("introduction", "about")).toBe(true);
    expect(article.hasAttribute("aria-label")).toBe(false);
    expect(article.querySelector("h2").textContent).toBe("About Pavillion");
  } finally {
    view.destroy();
    root.remove();
  }
});

test("open reveals that settings page under Settings", () => {
  const root = document.createElement("div");
  // html-ok: static test fixture, not outside data.
  root.innerHTML = '<div id="help-toolbar"></div><div class="help-content"><div id="help-index"></div><div id="help-article"></div></div><div id="help-toolbar-bottom"></div>';
  document.body.append(root);
  const view = createHelpView(root, helpPages, { state: { expanded: [], selected: "app" } });
  try {
    expect(root.querySelector('[data-node-id="settings"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("false");
    expect(view.open("settings", "fonts")).toBe(true);
    expect(root.querySelector("#help-article h2").textContent).toBe("Fonts");
    expect(root.querySelector('[data-node-id="settings"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
    expect(root.querySelector('[data-node-id="settings.fonts"] [role="treeitem"]').getAttribute("aria-current")).toBe("true");
    expect(view.open("tabs", "restore")).toBe(true);
    expect(root.querySelector("#help-article h2").textContent).toBe("After a restart");
    expect(root.querySelector('[data-node-id="tabs"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
  } finally {
    view.destroy();
    root.remove();
  }
});

test("the Formats page links to Tokens", () => {
  const root = document.createElement("div");
  // html-ok: static test fixture, not outside data.
  root.innerHTML = '<div id="help-toolbar"></div><div class="help-content"><div id="help-index"></div><div id="help-article"></div></div><div id="help-toolbar-bottom"></div>';
  document.body.append(root);
  const view = createHelpView(root, helpPages, { state: { expanded: [], selected: "app" } });
  try {
    expect(view.open("settings", "formats")).toBe(true);
    const link = root.querySelector("#help-article .help-page-link");
    expect(link).not.toBeNull();
    expect(link.textContent).toBe("Tokens");
    expect(link.closest("p").textContent).toContain("see Tokens.");
    expect(root.querySelector('[data-node-id="settings.formats"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("false");
    link.click();
    expect(root.querySelector("#help-article h2").textContent).toBe("Tokens");
    expect(root.querySelector("#help-article table")).not.toBeNull();
    expect(root.querySelector('[data-node-id="settings"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
    expect(root.querySelector('[data-node-id="settings.formats"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
    expect(root.querySelector('[data-node-id="settings.formats.tokens"] [role="treeitem"]').getAttribute("aria-current")).toBe("true");
  } finally {
    view.destroy();
    root.remove();
  }
});

test("the tokens page is a table, and the tree keeps collapse, selection, and scroll", async () => {
  const root = document.createElement("div");
  // html-ok: static test fixture, not outside data.
  root.innerHTML = '<div id="help-toolbar"></div><div class="help-content"><div id="help-index"></div><div id="help-article"></div></div><div id="help-toolbar-bottom"></div>';
  document.body.append(root);
  const saved = [];
  const view = createHelpView(root, helpPages, {
    state: {
      expanded: ["settings", "settings.formats"],
      selected: "settings.formats.tokens",
      scroll: 12,
    },
    onPersist(id, patch) {
      saved.push({ id, patch });
    },
  });
  try {
    expect(root.querySelector("#help-article h2").textContent).toBe("Tokens");
    const table = root.querySelector("#help-article table");
    expect(table).not.toBeNull();
    expect(table.querySelector("caption").textContent).toBe("Date and time");
    expect(root.querySelector("#help-article").textContent).toContain("Wed");
    expect(root.querySelector("#help-article").textContent).toContain("184");
    expect(root.querySelector("#help-article").textContent).not.toContain("24-hour defaults");
    const row = root.querySelector('[data-node-id="settings.formats.tokens"] [role="treeitem"]');
    expect(row.getAttribute("aria-current")).toBe("true");
    expect(row.querySelector("[data-icon-key]").getAttribute("data-icon-key")).toBe("ui.page");
    expect(root.querySelector('[data-node-id="settings"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("true");
    expect(root.querySelector('[data-node-id="tabs"] [role="treeitem"]').getAttribute("aria-expanded")).toBe("false");
    expect(root.querySelector("#help-index").scrollTop).toBe(12);

    root.querySelector('#help-index button[data-help-section="zoom"]').click();
    expect(saved.some((entry) => entry.id === "help" && entry.patch.selected === "settings.zoom")).toBe(true);
    expect(root.querySelector("#help-article h2").textContent).toBe("Zooms");

    const index = root.querySelector("#help-index");
    index.scrollTop = 40;
    index.dispatchEvent(new Event("scroll"));
    await new Promise((resolve) => {
      setTimeout(resolve, 250);
    });
    expect(saved.some((entry) => entry.patch.scroll === 40)).toBe(true);
  } finally {
    view.destroy();
    root.remove();
  }
});
