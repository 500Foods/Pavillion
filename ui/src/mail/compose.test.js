// @vitest-environment jsdom
import { afterEach, beforeEach, expect, test } from "vitest";
import { stubTableLayout } from "../activity/jsdom-layout.js";
import { createApi } from "../api.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";
import { usableEmail } from "./compose.js";

let restoreLayout = null;
beforeEach(() => {
  restoreLayout = stubTableLayout();
});

afterEach(() => {
  unmount();
  if (restoreLayout) {
    restoreLayout();
  }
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

function typeAddr(input, value, key) {
  input.value = value;
  input.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true }));
}

test("usableEmail accepts a mailbox and Name <mailbox>", () => {
  expect(usableEmail("user@example.com")).toBe("user@example.com");
  expect(usableEmail("Pat <pat@example.com>")).toBe("pat@example.com");
  expect(usableEmail("not-an-address")).toBe("");
  expect(usableEmail("user@localhost")).toBe("");
});

test("Compose opens a composer with From, Reply-To, To, Cc, Bcc, Subject, and a body", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  expect(panel).not.toBeNull();
  expect(panel.querySelector(".compose-header")).not.toBeNull();
  expect(panel.querySelector(".compose-body")).not.toBeNull();
  expect(panel.querySelector('[aria-label="From"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Reply-To"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="To"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Cc"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Bcc"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Subject"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Body"]')).not.toBeNull();
  expect(root.querySelector(".compose-frame-hold iframe.compose-frame[aria-label='Body']")).not.toBeNull();
  expect(panel.querySelector(".compose-color")).not.toBeNull();
  expect(panel.querySelectorAll(".compose-label")).toHaveLength(6);
  expect(panel.querySelector(".compose-actions").classList.contains("button-bar")).toBe(true);
  expect(panel.querySelector('[aria-label="Discard"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Attach"]')).not.toBeNull();
  expect(panel.querySelector(".compose-chips")).not.toBeNull();
  expect(panel.querySelector('[aria-label="Save"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Save and Close"]')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Send"]').disabled).toBe(true);
  expect(transport.seen.some((item) => item.cmd === "draft.new")).toBe(true);
});

test("New on the Mail toolbar opens a blank draft", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  const newbie = root.querySelector("#mail-new");
  expect(newbie).not.toBeNull();
  expect(newbie.disabled).toBe(false);
  expect(newbie.textContent).toBe("New");
  newbie.click();
  await flush();
  expect(root.querySelector(".mail-compose")).not.toBeNull();
  expect(transport.seen.some((item) => item.cmd === "draft.new" && item.args && item.args.mode === "new")).toBe(true);
});

test("a usable address becomes a pill on space, and a pill can move to Cc", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  const to = panel.querySelector('[aria-label="To"]');
  typeAddr(to, "user@example.com", " ");
  expect(panel.querySelector(".compose-pill-text").textContent).toBe("user@example.com");
  expect(to.value).toBe("");
  typeAddr(to, "nope", "Enter");
  expect(to.classList.contains("is-invalid")).toBe(true);
  expect(panel.querySelectorAll(".compose-pill")).toHaveLength(1);

  const pill = panel.querySelector(".compose-pill");
  const ccWrap = panel.querySelector('[data-addr-field="cc"]');
  const transfer = {
    data: "",
    setData(_type, value) {
      this.data = value;
    },
    getData() {
      return this.data;
    },
    dropEffect: "",
    effectAllowed: "",
  };
  const start = new Event("dragstart", { bubbles: true, cancelable: true });
  start.dataTransfer = transfer;
  pill.dispatchEvent(start);
  const drop = new Event("drop", { bubbles: true, cancelable: true });
  drop.dataTransfer = transfer;
  ccWrap.dispatchEvent(drop);
  expect(panel.querySelector('[data-addr-field="to"] .compose-pill')).toBeNull();
  expect(panel.querySelector('[data-addr-field="cc"] .compose-pill-text').textContent).toBe("user@example.com");

  panel.querySelector(".compose-pill-x").click();
  expect(panel.querySelector(".compose-pill")).toBeNull();
});

test("paste of many addresses makes a pill for each usable mailbox", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  const to = panel.querySelector('[aria-label="To"]');
  const paste = new Event("paste", { bubbles: true, cancelable: true });
  paste.clipboardData = { getData: () => "Ann <ann@example.com>, bea@example.com; nope" };
  to.dispatchEvent(paste);
  const pills = [...panel.querySelectorAll('[data-addr-field="to"] .compose-pill-text')].map((node) => node.textContent);
  expect(pills).toEqual(["ann@example.com", "bea@example.com"]);
  expect(to.value).toBe("nope");
  expect(to.classList.contains("is-invalid")).toBe(true);
});

test("Save writes the draft and Save and Close asks to close the tab", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  expect(panel.querySelector('[aria-label="Discard"] :is(.icon, svg, i)')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Save"] :is(.icon, svg, i)')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Save and Close"] :is(.icon, svg, i)')).not.toBeNull();
  expect(panel.querySelector('[aria-label="Send"] :is(.icon, svg, i)')).not.toBeNull();
  expect(panel.querySelector(".compose-actions").firstElementChild.getAttribute("aria-label")).toBe("Discard");
  expect([...panel.querySelectorAll(".pav-module-footer-end button")].map((button) => button.getAttribute("aria-label"))).toEqual([
    "Save",
    "Save and Close",
    "Send",
  ]);
  panel.querySelector('[aria-label="Subject"]').value = "Keep this";
  panel.querySelector('[aria-label="Subject"]').dispatchEvent(new Event("input", { bubbles: true }));
  panel.querySelector('[aria-label="Save"]').click();
  await flush();
  expect(transport.seen.some((item) => item.cmd === "draft.save" && item.args && item.args.server === true)).toBe(true);
  expect(root.querySelector(".mail-compose")).not.toBeNull();
  panel.querySelector('[aria-label="Save and Close"]').click();
  await flush();
  expect(root.querySelector(".mail-compose")).toBeNull();
});

test("tab-bar close saves the draft and closes the composer", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  panel.querySelector('[aria-label="Subject"]').value = "Close me";
  panel.querySelector('[aria-label="Subject"]').dispatchEvent(new Event("input", { bubbles: true }));
  const tab = root.querySelector('#tablist [data-tab-id^="mail:draft:"]');
  tab.querySelector(".tab-close").click();
  await flush();
  expect(transport.seen.some((item) => item.cmd === "draft.save" && item.args && item.args.server === true)).toBe(true);
  expect(root.querySelector(".mail-compose")).toBeNull();
  expect(root.querySelector('#tablist [data-tab-id="mail:home"]').getAttribute("aria-selected")).toBe("true");
});

test("Drafts and the Mail tab stay on Mail home when a draft exists", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  panel.querySelector('[aria-label="Subject"]').value = "Listed draft";
  panel.querySelector('[aria-label="Subject"]').dispatchEvent(new Event("input", { bubbles: true }));
  panel.querySelector('[aria-label="Save"]').click();
  await flush();
  const drafts = root.querySelector('[data-nav="mail"] [role="treeitem"][data-node-id="sf:drafts"]')
    || root.querySelector('[data-nav="mail"] [role="treeitem"][data-node-id="drafts"]');
  expect(drafts).not.toBeNull();
  drafts.click();
  await flush();
  expect(root.querySelector('#tablist [data-tab-id="mail:home"]').getAttribute("aria-selected")).toBe("true");
  expect(root.querySelector("#panel-mail").hidden).toBe(false);
  expect(root.querySelector(".mail-compose").closest(".panel").hidden).toBe(true);
  root.querySelector('#tablist [data-tab-id="mail:home"]').click();
  await flush();
  expect(root.querySelector('#tablist [data-tab-id="mail:home"]').getAttribute("aria-selected")).toBe("true");
  expect(root.querySelector("#panel-mail").hidden).toBe(false);
});

test("a Drafts row opens the reader on click and the composer on double-click", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const panel = root.querySelector(".mail-compose");
  panel.querySelector('[aria-label="Subject"]').value = "Listed draft";
  panel.querySelector('[aria-label="Subject"]').dispatchEvent(new Event("input", { bubbles: true }));
  panel.querySelector('[aria-label="Save"]').click();
  await flush();
  const drafts = root.querySelector('[data-nav="mail"] [role="treeitem"][data-node-id="sf:drafts"]')
    || root.querySelector('[data-nav="mail"] [role="treeitem"][data-node-id="drafts"]');
  expect(drafts).not.toBeNull();
  drafts.click();
  await flush();
  const row = root.querySelector("#panel-mail .tabulator-row:not(.tabulator-calcs)");
  expect(row).not.toBeNull();
  row.click();
  await flush();
  expect(root.querySelector("#panel-mail .mail-reader")).not.toBeNull();
  expect(root.querySelector('#tablist [data-tab-id^="mail:draft:"]').getAttribute("aria-selected")).toBe("false");
  row.dispatchEvent(new MouseEvent("dblclick", { bubbles: true }));
  await flush();
  expect(root.querySelector('#tablist [data-tab-id^="mail:draft:"]').getAttribute("aria-selected")).toBe("true");
  expect(root.querySelector(".mail-compose")).not.toBeNull();
});

test("Escape closes an unchanged composer, and a changed draft asks first", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const api = createApi(mockTransport());
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector("#mail-nav-compose").click();
  await flush();
  const subject = root.querySelector('.mail-compose [aria-label="Subject"]');
  expect(subject).not.toBeNull();
  subject.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
  await flush();
  expect(root.querySelector('#tablist [data-tab-id^="mail:draft:"]')).toBeNull();

  root.querySelector("#mail-nav-compose").click();
  await flush();
  const again = root.querySelector('.mail-compose [aria-label="Subject"]');
  again.value = "Changed";
  again.dispatchEvent(new Event("input", { bubbles: true }));
  again.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
  await flush();
  const dialog = document.querySelector(".pav-dialog");
  expect(dialog).not.toBeNull();
  expect([...dialog.querySelectorAll(".pav-dialog-actions button")].map((button) => button.textContent)).toEqual([
    "Discard",
    "Save as draft",
    "Cancel",
  ]);
  dialog.querySelector("[data-dialog-action='cancel']").click();
  await flush();
  expect(root.querySelector('#tablist [data-tab-id^="mail:draft:"]')).not.toBeNull();
  again.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
  await flush();
  document.querySelector("[data-dialog-action='save']").click();
  await flush();
  expect(root.querySelector('#tablist [data-tab-id^="mail:draft:"]')).toBeNull();
});
