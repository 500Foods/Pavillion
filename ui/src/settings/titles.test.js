/**
 * @vitest-environment jsdom
 */
import { afterEach, expect, test } from "vitest";
import { moduleToolbar, mountBar, placeBarTitle } from "../common/module-bar.js";
import { shellMarkup } from "../shell/template.js";

afterEach(() => {
  document.body.replaceChildren();
});

const HEADINGS = [
  "accounts",
  "assets",
  "composer",
  "features",
  "fonts",
  "formats",
  "icons",
  "libraries",
  "limits",
  "log",
  "mail",
  "shortcuts",
  "signatures",
  "tabs",
  "theme",
  "zoom",
];

const MOUNT_TITLES = {
  accounts: "Accounts",
  formats: "Formats",
  limits: "Limits",
  mail: "Mail",
  shortcuts: "Shortcuts",
};

function titleOf(bar) {
  return bar.querySelector(":scope > .pav-module-title, :scope > .settings-bar-title");
}

function expectTitleLeft(bar, heading) {
  const title = titleOf(bar);
  expect(title, heading).not.toBeNull();
  const chevron = bar.querySelector(":scope > .pav-filter-chevron");
  if (chevron) {
    expect(bar.firstElementChild, heading).toBe(chevron);
    const next = chevron.nextElementSibling;
    if (next && next.classList.contains("help-filter-separator")) {
      expect(next.nextElementSibling, heading).toBe(title);
    } else {
      expect(next, heading).toBe(title);
    }
  } else {
    expect(bar.firstElementChild, heading).toBe(title);
  }
}

test("each Settings toolbar puts the page title at the left", () => {
  const root = document.createElement("div");
  root.innerHTML = shellMarkup; // html-ok: static shell markup
  document.body.append(root);
  for (const heading of HEADINGS) {
    const pane = root.querySelector(`[data-settings="${heading}"]`);
    const bar = pane.querySelector(":scope > .button-bar");
    if (!titleOf(bar)) {
      mountBar(bar, moduleToolbar({ title: MOUNT_TITLES[heading] || heading }));
    }
    if (heading === "accounts" || heading === "icons") {
      const chevron = document.createElement("button");
      chevron.className = "pav-filter-chevron";
      bar.insertBefore(chevron, bar.firstChild);
      if (heading === "icons") {
        const separator = document.createElement("div");
        separator.className = "help-filter-separator";
        bar.insertBefore(separator, chevron.nextSibling);
      }
      placeBarTitle(bar);
    } else {
      placeBarTitle(bar);
    }
    expectTitleLeft(bar, heading);
  }
});
