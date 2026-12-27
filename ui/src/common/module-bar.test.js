/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { appliedIcons, paintedKey, setAppliedIcons } from "./icons/registry.js";
import { dbNavigator, moduleFooter, moduleToolbar, mountBar, navState, navTarget, paintFooterNav, placeBarTitle, tableNavAction } from "./module-bar.js";

test("the toolbar puts title, actions, spacer, search, then after-buttons", () => {
  const onInput = vi.fn();
  const back = vi.fn();
  const bar = moduleToolbar({
    title: "Help",
    actions: [{ action: "x", icon: "fa-plus", label: "X" }],
    search: { id: "s", label: "Search help", onInput },
    after: [{ id: "b", action: "back", icon: "fa-arrow-left", text: "Back", label: "Back", onClick: back }],
  });
  const kinds = [...bar.children].map((el) => el.className || el.tagName);
  expect(kinds).toEqual(["pav-module-title", "BUTTON", "pav-module-spacer", "pav-module-search", "pav-labeled-action"]);
  expect(bar.querySelector(".pav-module-title").textContent).toBe("Help");
  const input = bar.querySelector("#s");
  input.value = "abc";
  input.dispatchEvent(new Event("input"));
  expect(onInput).toHaveBeenLastCalledWith("abc");
  input.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape" }));
  expect(input.value).toBe("");
  expect(onInput).toHaveBeenLastCalledWith("");
  bar.querySelector("#b").click();
  expect(back).toHaveBeenCalledOnce();
});

test("the footer always starts with Refresh, then the navigator", () => {
  const onRefresh = vi.fn();
  const onNav = vi.fn();
  const bar = moduleFooter({ noun: "row", onRefresh, onNav, end: [{ action: "export", label: "Export" }] });
  const nav = [...bar.querySelectorAll(".pav-module-nav button")];
  expect(nav.map((b) => b.dataset.moduleAction || b.dataset.step)).toEqual(["refresh", "first", "prev", "next", "last"]);
  expect(nav[0].querySelector("i").className).toContain("fa-fw");
  expect(nav[1].getAttribute("aria-label")).toBe("First row");
  nav[0].click();
  expect(onRefresh).toHaveBeenCalledOnce();
  nav[3].click();
  expect(onNav).toHaveBeenCalledWith("next");
  expect(bar.querySelector(".pav-module-footer-end [data-module-action='export']")).not.toBeNull();
  paintFooterNav(bar, ["a", "b"], "a");
  expect(nav[1].disabled).toBe(true);
  expect(nav[3].disabled).toBe(false);
  const only = moduleFooter({});
  expect(only.querySelectorAll("button").length).toBe(1);
});

test("the database navigator keeps the shared slots and disables missing actions", () => {
  const onNav = vi.fn();
  const opened = [];
  const bar = dbNavigator({
    noun: "account",
    canAdd: true,
    onRefresh() {},
    onNav,
    menu: { open(_anchor, items) { opened.push(items.map((item) => item.label)); } },
    onExport() {},
    actions: { add: { onClick() {} } },
  });
  const nav = [...bar.querySelectorAll(".pav-module-nav button")];
  expect(nav.map((b) => b.dataset.moduleAction || b.dataset.step)).toEqual([
    "first", "pagePrev", "prev", "refresh", "add", "clone", "delete", "export", "settings", "next", "pageNext", "last",
  ]);
  const gaps = [...bar.querySelectorAll(".pav-nav-gap")];
  expect(gaps).toHaveLength(2);
  expect(gaps[0].className).toBe(gaps[1].className);
  expect(bar.querySelector('[data-module-action="clone"]').disabled).toBe(true);
  expect(bar.querySelector('[data-module-action="delete"]').dataset.unavailable).toBe("true");
  paintFooterNav(bar, ["a", "b"], "a");
  expect(bar.querySelector('[data-step="pagePrev"]').disabled).toBe(true);
  expect(bar.querySelector('[data-step="pageNext"]').disabled).toBe(false);
  expect(bar.querySelector('[data-module-action="export"]').disabled).toBe(false);
  expect(bar.querySelector('[data-module-action="clone"]').disabled).toBe(true);
  paintFooterNav(bar, ["a", "b"], "b");
  expect(bar.querySelector('[data-step="next"]').disabled).toBe(true);
  paintFooterNav(bar, ["a", "b"], "a");
  bar.querySelector('[data-step="pageNext"]').click();
  expect(onNav).toHaveBeenCalledWith("pageNext");
  bar.querySelector('[data-module-action="export"]').click();
  expect(opened.at(-1)).toEqual(["CSV", "XLS", "PDF"]);
  bar.querySelector('[data-module-action="settings"]').click();
  expect(opened.at(-1)).toEqual(["Summary: table totals", "Filters", "Groups"]);
});

test("a custom middle replaces the usual navigator actions", () => {
  const defaults = vi.fn();
  const bar = dbNavigator({
    noun: "shortcut",
    hideNever: true,
    middle: [{
      action: "defaults",
      iconKey: "ui.revert",
      label: "Defaults",
      text: "Defaults",
      onClick: defaults,
    }],
    onNav() {},
  });
  expect([...bar.querySelectorAll(".pav-module-nav button")].map((b) => b.dataset.moduleAction || b.dataset.step)).toEqual([
    "first", "pagePrev", "prev", "defaults", "next", "pageNext", "last",
  ]);
  const button = bar.querySelector('[data-module-action="defaults"]');
  expect(button.classList.contains("pav-labeled-action")).toBe(true);
  expect(button.textContent).toContain("Defaults");
  expect(bar.querySelector('[data-module-action="refresh"]')).toBeNull();
  expect(bar.querySelector('[data-module-action="export"]')).toBeNull();
  expect(bar.querySelector('[data-module-action="settings"]')).toBeNull();
  button.click();
  expect(defaults).toHaveBeenCalledTimes(1);
});

test("hideNever drops navigator actions that have no handler", () => {
  const bar = dbNavigator({
    noun: "activity",
    hideNever: true,
    onRefresh() {},
    onNav() {},
  });
  expect([...bar.querySelectorAll(".pav-module-nav button")].map((b) => b.dataset.moduleAction || b.dataset.step)).toEqual([
    "first", "pagePrev", "prev", "refresh", "export", "settings", "next", "pageNext", "last",
  ]);
  expect(bar.querySelector('[data-module-action="add"]')).toBeNull();
  expect(bar.querySelector('[data-module-action="clone"]')).toBeNull();
  expect(bar.querySelector('[data-module-action="delete"]')).toBeNull();
});

test("a title icon key paints that icon beside the title", () => {
  const bar = moduleToolbar({ title: "Accounts", iconKey: "settings.nav.accounts" });
  const title = bar.querySelector(".pav-module-title");
  expect(title.textContent).toBe("Accounts");
  const icon = title.querySelector("[data-icon-key]");
  expect(icon.getAttribute("data-icon-key")).toBe("settings.nav.accounts");
  expect(icon.className).toContain("fa-users");
  expect(title.firstElementChild).toBe(icon);
});

test("bar actions resolve overrides and retain their keys after a kit SVG swap", () => {
  const previous = appliedIcons();
  try {
    setAppliedIcons({ "module.refresh": '<i class="fa-solid fa-rocket"></i>' });
    const icon = moduleFooter({}).querySelector(".fa-rocket");
    expect(paintedKey(icon)).toBe("module.refresh");
    const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    svg.setAttribute("class", icon.className);
    expect(paintedKey(svg)).toBe("module.refresh");
  } finally {
    setAppliedIcons(previous);
  }
});

test("placeBarTitle puts the title first, after only a filter chevron", () => {
  const bar = document.createElement("div");
  const spacer = document.createElement("span");
  spacer.className = "pav-module-spacer";
  const title = document.createElement("span");
  title.className = "pav-module-title";
  title.textContent = "Libraries";
  const search = document.createElement("input");
  bar.append(spacer, title, search);
  placeBarTitle(bar);
  expect(bar.firstElementChild).toBe(title);
  const chevron = document.createElement("button");
  chevron.className = "pav-filter-chevron";
  const separator = document.createElement("div");
  separator.className = "help-filter-separator";
  bar.append(chevron, separator);
  placeBarTitle(bar);
  expect([...bar.children].slice(0, 3)).toEqual([chevron, separator, title]);
});

test("mountBar keeps an existing title on the left", () => {
  const host = document.createElement("div");
  host.className = "button-bar";
  const title = document.createElement("span");
  title.className = "pav-module-title";
  title.textContent = "Signatures";
  const help = document.createElement("button");
  help.className = "help-jump";
  host.append(title, help);
  mountBar(host, moduleToolbar({ title: "Signatures" }));
  expect(host.firstElementChild).toBe(title);
  expect(host.lastElementChild).toBe(help);
});

test("mountBar keeps the host and its own children last", () => {
  const host = document.createElement("div");
  host.className = "button-bar";
  const help = document.createElement("button");
  help.className = "help-jump";
  host.append(help);
  const out = mountBar(host, moduleToolbar({ title: "T" }));
  expect(out).toBe(host);
  expect(host.classList.contains("pav-module-toolbar")).toBe(true);
  expect(host.firstElementChild.textContent).toBe("T");
  expect(host.lastElementChild).toBe(help);
});

test("navState and navTarget", () => {
  expect(navState(["a", "b"], "b")).toEqual({ first: true, prev: true, next: false, last: false });
  expect(navTarget(["a", "b"], "a", "next")).toBe("b");
  expect(navTarget([], null, "first")).toBeNull();
  expect(navTarget(["a", "b", "c", "d"], "a", "pageNext", 2)).toBe("c");
  expect(navTarget(["a", "b", "c", "d"], "d", "pagePrev", 3)).toBe("a");
  expect(navTarget(["a", "b", "c"], "b", "pageNext", 10)).toBe("c");
  expect(tableNavAction({ key: "ArrowUp" })).toBe("prev");
  expect(tableNavAction({ key: "ArrowDown" })).toBe("next");
  expect(tableNavAction({ key: "PageUp" })).toBe("pagePrev");
  expect(tableNavAction({ key: "PageDown" })).toBe("pageNext");
  expect(tableNavAction({ key: "Home" })).toBe("first");
  expect(tableNavAction({ key: "End" })).toBe("last");
  expect(tableNavAction({ key: "Home", shiftKey: true })).toBe("");
  expect(tableNavAction({ key: "Enter" })).toBe("");
});

test("Refresh spins once per click, restarts mid-spin, and stops on animationend", () => {
  window.matchMedia = vi.fn(() => ({ matches: false }));
  const onRefresh = vi.fn();
  const bar = moduleFooter({ onRefresh }, document);
  document.body.append(bar);
  const refresh = bar.querySelector('button[data-module-action="refresh"]');
  refresh.click();
  expect(onRefresh).toHaveBeenCalledTimes(1);
  expect(refresh.classList.contains("is-spinning")).toBe(true);
  refresh.click(); /* mid-spin: removed and re-added */
  expect(refresh.classList.contains("is-spinning")).toBe(true);
  expect(onRefresh).toHaveBeenCalledTimes(2);
  refresh.querySelector("i").dispatchEvent(new Event("animationend", { bubbles: true }));
  expect(refresh.classList.contains("is-spinning")).toBe(false);
  bar.remove();
  delete window.matchMedia;
});

test("Refresh does not spin under prefers-reduced-motion, but still refreshes", () => {
  window.matchMedia = vi.fn((q) => ({ matches: q === "(prefers-reduced-motion: reduce)" }));
  const onRefresh = vi.fn();
  const bar = moduleFooter({ onRefresh }, document);
  const refresh = bar.querySelector('button[data-module-action="refresh"]');
  refresh.click();
  expect(onRefresh).toHaveBeenCalledTimes(1);
  expect(refresh.classList.contains("is-spinning")).toBe(false);
  delete window.matchMedia;
});

test("D-UI Tooltips: module bar buttons carry the shared tooltip, no native title", () => {
  const bar = moduleToolbar({ title: "T", actions: [{ action: "add", icon: "fa-plus", label: "Add an account" }] });
  const footer = moduleFooter({ actions: [{ action: "export", icon: "fa-file-export", label: "Export" }] });
  const buttons = [...bar.querySelectorAll("button"), ...footer.querySelectorAll("button")];
  expect(buttons.length).toBeGreaterThan(1);
  for (const button of buttons) {
    expect(button.hasAttribute("title")).toBe(false);
    expect(button.dataset.pavTip).toBeTruthy();
    expect(button.dataset.pavTip).toBe(button.getAttribute("aria-label"));
  }
});
