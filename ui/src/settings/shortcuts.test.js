/**
 * @vitest-environment jsdom
 */
import { afterEach, beforeEach, expect, test, vi } from "vitest";
import { createApi } from "../api.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";
import { collisionOf, shortcutMatches, shortcutRows } from "../common/shortcut-catalog.js";
import { clampUi } from "../prefs.js";
import { stubTableLayout } from "../activity/jsdom-layout.js";

let restoreLayout = null;
beforeEach(() => {
  restoreLayout = stubTableLayout();
});
afterEach(() => {
  unmount();
  if (restoreLayout) {
    restoreLayout();
  }
  vi.useRealTimers();
  document.body.replaceChildren();
});

function tick() {
  return new Promise((resolve) => setTimeout(resolve, 0));
}

async function flush() {
  for (let i = 0; i < 12; i += 1) {
    await tick();
  }
}

async function waitFor(testFn) {
  await vi.waitFor(() => {
    expect(Boolean(testFn())).toBe(true);
  }, { timeout: 4000 });
}

function key(target, name, extra = {}) {
  const event = new KeyboardEvent("keydown", {
    key: name,
    bubbles: true,
    cancelable: true,
    ...extra,
  });
  target.dispatchEvent(event);
  return event;
}

async function boot(ui) {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  if (ui) {
    await api.prefs.ui.set(ui);
  }
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector('[data-section="settings"]').click();
  root.querySelector('[data-heading="shortcuts"]').click();
  await flush();
  return { root, api, transport };
}

test("shortcut rows include rail, workspace, tree, and list bindings", () => {
  const rows = shortcutRows(clampUi({}));
  expect(rows.find((row) => row.id === "section.mail").shortcut).toBe("Ctrl+1");
  expect(rows.find((row) => row.id === "tab.close").shortcut).toBe("Ctrl+W, Ctrl+F4");
  expect(rows.find((row) => row.id === "list.next").shortcut).toBe("j");
  expect(rows.find((row) => row.id === "tree.expand").shortcut).toBe("+, ArrowRight");
  expect(shortcutMatches(rows.find((row) => row.id === "list.next"), "next message")).toBe(true);
  expect(collisionOf("tab.close", [["Ctrl+r"]], clampUi({}))).toBe("Reload tab");
  expect(collisionOf("list.next", [["Ctrl+1"]], clampUi({}))).toBe("Mail");
  expect(collisionOf("list.next", [["*"]], clampUi({}))).toBe("Toggle flag");
  expect(collisionOf("tree.expand", [["j"]], clampUi({}))).toBe("");
});

test("Settings → Shortcuts lists chords, remaps, refuses a collision, and clears to None", async () => {
  const { root, api } = await boot();
  const pane = root.querySelector('[data-settings="shortcuts"]');
  expect(pane.hidden).toBe(false);
  expect(pane.querySelector(".pav-module-title").textContent).toBe("Shortcuts");
  expect(pane.querySelector("#shortcuts-toolbar").firstElementChild.classList.contains("pav-module-title")).toBe(true);
  expect(pane.querySelector("#shortcuts-search")).not.toBeNull();
  await waitFor(() => pane.querySelector('[data-shortcut-id="tab.close"]'));
  expect(pane.querySelector('[data-shortcut-id="list.next"]').textContent).toBe("j");
  expect(pane.querySelector('[data-shortcut-id="section.mail"]').textContent).toBe("Ctrl+1");

  pane.querySelector('[data-shortcut-id="tab.close"]').click();
  expect(pane.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Press keys…");
  key(document, "q", { ctrlKey: true });
  await vi.waitFor(() => {
    expect(pane.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Ctrl+Q");
  }, { timeout: 1500 });
  root.querySelector('[data-section="mail"]').click();
  await flush();
  key(document.body, "w", { ctrlKey: true });
  expect(root.querySelector('[data-tab-id="mail:home"]')).not.toBeNull();
  key(document.body, "q", { ctrlKey: true });
  await flush();
  expect(root.querySelector('[data-tab-id="mail:home"]')).toBeNull();
  root.querySelector('[data-section="settings"]').click();
  root.querySelector('[data-heading="shortcuts"]').click();
  await flush();
  await waitFor(() => pane.querySelector('[data-shortcut-id="tab.close"]'));

  pane.querySelector('[data-shortcut-id="tab.close"]').click();
  key(document, "r", { ctrlKey: true });
  await vi.waitFor(() => {
    expect(pane.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Ctrl+Q");
  }, { timeout: 1500 });

  pane.querySelector('[data-shortcut-id="list.next"]').click();
  key(document, "Backspace");
  await flush();
  expect(pane.querySelector('[data-shortcut-id="list.next"]').textContent).toBe("None");

  pane.querySelector('[data-shortcut-id="section.contacts"]').click();
  key(document, "1", { ctrlKey: true });
  await vi.waitFor(() => {
    expect(pane.querySelector('[data-shortcut-id="section.contacts"]').textContent).toBe("Ctrl+2");
  }, { timeout: 1500 });
  expect(root.querySelector('[data-chord="contacts"]').value).toBe("2");

  pane.querySelector('[data-shortcut-id="section.contacts"]').click();
  key(document, "8", { ctrlKey: true });
  await vi.waitFor(() => {
    expect(pane.querySelector('[data-shortcut-id="section.contacts"]').textContent).toBe("Ctrl+8");
  }, { timeout: 1500 });
  expect(root.querySelector('[data-chord="contacts"]').value).toBe("8");

  const search = pane.querySelector("#shortcuts-search");
  search.value = "reload";
  search.dispatchEvent(new Event("input", { bubbles: true }));
  await flush();

  await new Promise((resolve) => setTimeout(resolve, 400));
  unmount();
  const again = document.createElement("div");
  document.body.append(again);
  await mount(again, api, { hostServices: { setRootFontSize() {} } });
  const next = again.querySelector(".pav-root");
  next.querySelector('[data-section="settings"]').click();
  next.querySelector('[data-heading="shortcuts"]').click();
  await flush();
  await waitFor(() => next.querySelector('[data-shortcut-id="tab.close"]'));
  expect(next.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Ctrl+Q");
  expect(next.querySelector('[data-shortcut-id="list.next"]').textContent).toBe("None");
  expect(next.querySelector('[data-chord="contacts"]').value).toBe("8");
}, 20000);

test("Shortcuts navigator walks rows, and Defaults restores the shipped chords", async () => {
  const { root } = await boot({
    keys: { "tab.close": ["Ctrl+Q"] },
    chords: { contacts: "8", mail: "1", calendars: "3", files: "5" },
  });
  const pane = root.querySelector('[data-settings="shortcuts"]');
  await waitFor(() => pane.querySelector('[data-shortcut-id="tab.close"]'));
  const footer = pane.querySelector("#shortcuts-footer");
  expect([...footer.querySelectorAll(".pav-module-nav button")].map((button) => button.dataset.moduleAction || button.dataset.step)).toEqual([
    "first", "pagePrev", "prev", "defaults", "next", "pageNext", "last",
  ]);
  expect(footer.querySelector('[data-module-action="refresh"]')).toBeNull();
  expect(footer.querySelector('[data-module-action="defaults"]').textContent).toContain("Defaults");
  expect(pane.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Ctrl+Q");
  expect(root.querySelector('[data-chord="contacts"]').value).toBe("8");

  footer.querySelector('[data-step="next"]').click();
  await flush();
  footer.querySelector('[data-step="first"]').click();
  await flush();
  expect(footer.querySelector('[data-step="first"]').disabled).toBe(true);

  footer.querySelector('[data-module-action="defaults"]').click();
  await waitFor(() => root.querySelector(".pav-dialog-ok"));
  expect(root.querySelector(".pav-dialog-title").textContent).toBe("Restore default shortcuts?");
  root.querySelector(".pav-dialog-cancel").click();
  await flush();
  expect(pane.querySelector('[data-shortcut-id="tab.close"]').textContent).toBe("Ctrl+Q");
  expect(root.querySelector('[data-chord="contacts"]').value).toBe("8");

  footer.querySelector('[data-module-action="defaults"]').click();
  await waitFor(() => root.querySelector(".pav-dialog-ok"));
  root.querySelector(".pav-dialog-ok").click();
  await waitFor(() => pane.querySelector('[data-shortcut-id="tab.close"]')?.textContent === "Ctrl+W, Ctrl+F4");
  expect(pane.querySelector('[data-shortcut-id="section.contacts"]').textContent).toBe("Ctrl+2");
  expect(root.querySelector('[data-chord="contacts"]').value).toBe("2");
  expect(root.querySelector('[data-chord="mail"]').value).toBe("1");
}, 20000);
