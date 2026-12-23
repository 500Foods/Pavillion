/**
 * @vitest-environment jsdom
 */
import { afterEach, beforeEach, expect, test, vi } from "vitest";
import { stubTableLayout } from "./jsdom-layout.js";
import { createActivityView } from "./view.js";

let restoreLayout = null;
beforeEach(() => {
  restoreLayout = stubTableLayout();
});
afterEach(() => {
  if (restoreLayout) restoreLayout();
  document.body.replaceChildren();
});

function row(extra) {
  return {
    id: "act-1",
    kind: "sync.mail",
    accountId: null,
    title: "Demo activity",
    detail: null,
    state: "running",
    startedMs: Date.parse("2026-10-14T17:04:01.123Z"),
    endedMs: null,
    progress: { done: 1, total: 8, unit: "steps" },
    etaMs: 5000,
    cancellable: true,
    error: null,
    parentId: null,
    dismissed: false,
    marks: [],
    ...extra,
  };
}

function harness(initial, options) {
  const store = initial.map((item) => ({ ...item }));
  let listener = null;
  const calls = [];
  const api = {
    activity: {
      list({ includeHistory }) {
        calls.push(includeHistory);
        const activities = store.filter((item) => {
          if (item.state === "running" || item.state === "queued") return true;
          if (item.state === "failed" && item.dismissed !== true) return true;
          return includeHistory === true;
        });
        return Promise.resolve({ activities });
      },
      cancel(id) {
        calls.push(["cancel", id]);
        return Promise.resolve({ id });
      },
      dismiss(id) {
        calls.push(["dismiss", id]);
        const item = store.find((entry) => entry.id === id);
        if (item) item.dismissed = true;
        return Promise.resolve({ ...item });
      },
    },
    mark: {
      set({ id, mark, on }) {
        const item = store.find((entry) => entry.id === id);
        const have = new Set(item && Array.isArray(item.marks) ? item.marks : []);
        if (on) have.add(mark);
        else have.delete(mark);
        if (item) item.marks = [...have];
        return Promise.resolve({ kind: "activity", id, marks: [...have] });
      },
    },
    on(name, fn) {
      if (name === "activity.changed") listener = fn;
      return () => {
        listener = null;
      };
    },
  };
  const pane = document.createElement("div");
  document.body.append(pane);
  const view = createActivityView(pane, api, { timeZone: "America/Vancouver", ...(options || {}) });
  return {
    pane,
    view,
    calls,
    store,
    emit(activity) {
      const index = store.findIndex((item) => item.id === activity.id);
      if (index >= 0) {
        store[index] = { ...activity };
      } else {
        store.push({ ...activity });
      }
      listener({ activity });
    },
  };
}

async function tableReady(pane) {
  await vi.waitFor(() => {
    expect(pane.querySelector(".tabulator")).not.toBeNull();
  }, { timeout: 4000 });
}

function rowEl(pane, id) {
  return pane.querySelector(`[data-row-id="${id}"]`);
}

async function openMenu(pane, id) {
  const row = rowEl(pane, id);
  row.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, clientX: 8, clientY: 8 }));
  await vi.waitFor(() => {
    expect(document.querySelector(".pav-radial")).not.toBeNull();
  });
}

test("a demo row keeps its element, cancels, and shows the app account", async () => {
  const { pane, view, calls, emit } = harness([row({})]);
  await view.ready();
  await tableReady(pane);
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).not.toBeNull(), { timeout: 4000 });
  expect([...pane.querySelectorAll(".tabulator-col-title")].map((cell) => cell.textContent)).toEqual(expect.arrayContaining(["Action", "Account", "Account name", "Title", "Detail", "Progress", "Count"]));
  expect(pane.querySelector(".pav-table-indicator")).not.toBeNull();
  expect(pane.querySelector('[data-module-action="add"]')).toBeNull();
  expect(pane.querySelector('[data-module-action="clone"]')).toBeNull();
  expect(pane.querySelector('[data-module-action="delete"]')).toBeNull();
  const tr = rowEl(pane, "act-1");
  expect(tr.textContent).toContain("10:04:01.123");
  expect(tr.querySelector(".activity-kind-label").textContent).toBe("Mail sync");
  expect(tr.querySelector(".activity-account-num").textContent).toBe("000");
  expect(tr.querySelector(".activity-account-name").textContent).toBe("Pavillion");
  expect(tr.querySelector(".activity-account-icon").className).toContain("fa-solid fa-paper-plane");
  expect(tr.querySelector(".activity-progress-text").textContent).toBe("1/8");
  expect(tr.textContent).toContain("in 5s");
  expect(tr.querySelector("progress")).toBeNull();
  expect(tr.querySelector(".pav-progress").getAttribute("aria-valuenow")).toBe("13");

  emit(row({ progress: { done: 4, total: 8, unit: "steps" }, detail: "step 4", etaMs: 120000 }));
  await vi.waitFor(() => expect(rowEl(pane, "act-1").querySelector(".activity-progress-text").textContent).toBe("4/8"));
  expect(rowEl(pane, "act-1").querySelector(".activity-detail").textContent).toBe("step 4");
  expect(rowEl(pane, "act-1").querySelector(".pav-progress").getAttribute("aria-valuenow")).toBe("50");
  expect(rowEl(pane, "act-1").textContent).toContain("2m");

  await openMenu(pane, "act-1");
  document.querySelector('.pav-radial [data-action="cancel"]').click();
  expect(calls).toContainEqual(["cancel", "act-1"]);

  emit(row({ state: "cancelled", endedMs: Date.parse("2026-10-14T17:04:05.000Z"), etaMs: null }));
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).toBeNull());

  pane.querySelector(".activity-history input").click();
  await view.ready();
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).not.toBeNull());
  expect(rowEl(pane, "act-1").querySelector('[data-field="state"]').textContent).toBe("Cancelled");
  expect(rowEl(pane, "act-1").querySelector('[data-field="state"]').className).toContain("activity-state-cancelled");
  view.destroy();
  expect(pane.childNodes).toHaveLength(0);
});

test("children stay folded, a failure can be dismissed, and an account shows all three parts", async () => {
  const parent = row({ id: "act-1", title: "Sync", accountId: "a-500foods-andrew" });
  const child = row({
    id: "act-2",
    kind: "body.fetch",
    title: "Fetch body",
    parentId: "act-1",
    cancellable: false,
    accountId: null,
  });
  const failed = row({
    id: "act-3",
    kind: "import",
    title: "Import",
    state: "failed",
    error: "disk full",
    cancellable: false,
    progress: null,
    etaMs: null,
  });
  const { pane, view, calls } = harness([parent, child, failed]);
  await view.ready();
  view.setAccounts([
    { id: "a-500foods-andrew", number: "001", name: "Andrew", icon: "fa-sharp fa-thin fa-envelope" },
  ]);
  await tableReady(pane);
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).not.toBeNull());
  const parentRow = rowEl(pane, "act-1");
  expect(parentRow.querySelector(".activity-account-num").textContent).toBe("001");
  expect(parentRow.querySelector(".activity-account-name").textContent).toBe("Andrew");
  expect(parentRow.querySelector(".activity-account-icon").className).toContain("fa-envelope");
  expect(parentRow.querySelector(".activity-fold").getAttribute("aria-label")).toBe("Show Sync");
  expect(parentRow.querySelector(".activity-fold").textContent).toBe("▸");
  expect(rowEl(pane, "act-2")).toBeNull();
  parentRow.querySelector(".activity-fold").click();
  await vi.waitFor(() => expect(rowEl(pane, "act-2")).not.toBeNull());
  expect(rowEl(pane, "act-2").querySelector(".activity-kind-label").textContent).toBe("Fetch body");
  view.collapseAll();
  await vi.waitFor(() => expect(rowEl(pane, "act-2")).toBeNull());
  view.expandAll();
  await vi.waitFor(() => expect(rowEl(pane, "act-2")).not.toBeNull());

  const failedRow = rowEl(pane, "act-3");
  expect(failedRow.querySelector(".activity-error").textContent).toBe("disk full");
  await openMenu(pane, "act-3");
  document.querySelector('.pav-radial [data-action="dismiss"]').click();
  await Promise.resolve();
  expect(calls).toContainEqual(["dismiss", "act-3"]);
  await vi.waitFor(() => expect(rowEl(pane, "act-3")).toBeNull());
  view.destroy();
});

test("action and account menus filter rows, and options stop or clear them", async () => {
  const optionsbar = document.createElement("div");
  document.body.append(optionsbar);
  const saved = [];
  const parent = row({ id: "act-1", title: "Sync", accountId: "a-1" });
  const child = row({
    id: "act-2",
    kind: "body.fetch",
    title: "Body",
    parentId: "act-1",
    cancellable: false,
    accountId: null,
  });
  const failed = row({
    id: "act-3",
    kind: "import",
    title: "Import",
    state: "failed",
    error: "disk full",
    cancellable: false,
    progress: null,
    etaMs: null,
    accountId: null,
  });
  const done = row({
    id: "act-4",
    kind: "export",
    title: "Export",
    state: "done",
    cancellable: false,
    progress: null,
    etaMs: null,
    accountId: null,
  });
  const { pane, view, calls } = harness([parent, child, failed, done], {
    optionsbar,
    onHistory(value) {
      saved.push(value);
    },
  });
  await view.ready();
  view.setShown(true);
  await tableReady(pane);
  const action = optionsbar.querySelector('[aria-label="Action"]');
  const account = optionsbar.querySelector('[aria-label="Account"]');
  expect(action.textContent).toBe("All actions");
  expect(account.textContent).toBe("All accounts");
  expect(action.closest(".log-menu").hidden).toBe(false);
  view.setShown(false);
  expect(action.closest(".log-menu").hidden).toBe(true);
  view.setShown(true);

  const mail = [...optionsbar.querySelectorAll(".log-check")].find((label) => label.textContent.includes("Mail sync"));
  mail.querySelector("input").click();
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).toBeNull());
  expect(rowEl(pane, "act-2")).not.toBeNull();
  expect(action.textContent).toBe("2 actions");

  const pavillion = [...optionsbar.querySelectorAll(".log-check")].find((label) => label.textContent.includes("000 Pavillion"));
  pavillion.querySelector("input").click();
  await vi.waitFor(() => expect(rowEl(pane, "act-2")).toBeNull());
  expect(account.textContent).toBe("— a-1");

  function allIn(button) {
    const panel = button.parentElement.querySelector(".log-menu-panel");
    const label = [...panel.querySelectorAll(".log-check")].find((item) => item.textContent === " All");
    return label.querySelector("input");
  }
  allIn(action).click();
  allIn(account).click();
  expect(action.textContent).toBe("All actions");
  expect(account.textContent).toBe("All accounts");
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).not.toBeNull());
  expect(rowEl(pane, "act-2")).toBeNull();

  optionsbar.querySelector(".activity-history input").click();
  await view.ready();
  await vi.waitFor(() => expect(rowEl(pane, "act-4")).not.toBeNull());
  expect(rowEl(pane, "act-4").querySelector('[data-field="state"]').textContent).toBe("Done");
  expect(rowEl(pane, "act-4").querySelector(".pav-progress")).toBeNull();
  expect(saved).toEqual([true]);

  const stop = [...optionsbar.querySelectorAll(".log-menu-action")].find((button) => button.textContent === "Stop all");
  expect(stop.disabled).toBe(false);
  stop.click();
  expect(calls).toContainEqual(["cancel", "act-1"]);

  const clear = [...optionsbar.querySelectorAll(".log-menu-action")].find((button) => button.textContent === "Clear all");
  clear.click();
  for (let i = 0; i < 6; i += 1) {
    await Promise.resolve();
  }
  await view.ready();
  expect(calls).toContainEqual(["dismiss", "act-3"]);
  expect(saved).toEqual([true, false]);
  await vi.waitFor(() => expect(rowEl(pane, "act-3")).toBeNull());
  expect(rowEl(pane, "act-4")).toBeNull();
  expect(rowEl(pane, "act-1")).not.toBeNull();
  view.destroy();
  expect(optionsbar.childNodes).toHaveLength(0);
  optionsbar.remove();
});

test("a hidden Activity tab keeps the rows and paints once when it is shown", async () => {
  const { pane, view, emit } = harness([row({})]);
  await view.ready();
  await tableReady(pane);
  await vi.waitFor(() => expect(rowEl(pane, "act-1")).not.toBeNull(), { timeout: 4000 });
  view.setLive(false);
  emit(row({ progress: { done: 4, total: 8, unit: "steps" }, detail: "step 4", etaMs: 120000 }));
  emit(row({ id: "act-2", title: "Second", progress: { done: 1, total: 2, unit: "steps" } }));
  await Promise.resolve();
  await Promise.resolve();
  expect(rowEl(pane, "act-1").querySelector(".activity-progress-text").textContent).toBe("1/8");
  expect(rowEl(pane, "act-2")).toBeNull();
  await view.setLive(true);
  await vi.waitFor(() => expect(rowEl(pane, "act-1").querySelector(".activity-progress-text").textContent).toBe("4/8"));
  expect(rowEl(pane, "act-2")).not.toBeNull();
  view.destroy();
  pane.remove();
});
