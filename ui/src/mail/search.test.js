/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { clampHistory, clampSaved, createMailSearch } from "./search.js";

function tick() {
  return new Promise((resolve) => setTimeout(resolve, 0));
}

test("history keeps twenty newest unique queries", () => {
  const raw = [];
  for (let i = 0; i < 25; i += 1) {
    raw.push(`q${i}`);
  }
  raw.unshift("q0");
  expect(clampHistory(raw)).toHaveLength(20);
  expect(clampHistory(["  hello  ", "hello", "", 3])).toEqual([{ query: "hello", at: 0, pinned: false }]);
});

test("saved searches keep a name and a query", () => {
  expect(clampSaved([
    { id: "a", name: "Unread", query: "is:unread" },
    { name: "", query: "x" },
    { name: "Hello", query: "hello" },
  ])).toEqual([
    { id: "a", name: "Unread", query: "is:unread" },
    { id: "s2", name: "Hello", query: "hello" },
  ]);
  expect(clampSaved([
    { id: "b", name: "Star", query: "star", icon: '<i class="fa-solid fa-star"></i>' },
  ])).toEqual([{ id: "b", name: "Star", query: "star", icon: '<i class="fa-solid fa-star"></i>' }]);
});

test("the query field mounts on the toolbar host", () => {
  const pane = document.createElement("div");
  const toolbar = document.createElement("div");
  document.body.append(pane, toolbar);
  const search = createMailSearch({ search: { run: vi.fn() } }, pane, { toolbar });
  expect(toolbar.querySelector("#mail-query")).not.toBeNull();
  expect(toolbar.querySelector(".pav-search-history-toggle")).not.toBeNull();
  expect(toolbar.querySelector(".pav-search-options-toggle")).not.toBeNull();
  expect(pane.querySelector("#mail-query")).toBeNull();
  expect(pane.querySelector(".mail-search-title")).not.toBeNull();
  search.stop();
  pane.remove();
  toolbar.remove();
});

test("Enter runs the query and Escape clears then leaves", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const local = [];
  const left = [];
  const search = createMailSearch({
    search: { run: vi.fn() },
  }, pane, {
    currentMailbox: () => "mbx:foods/a1:in",
    showLocal(query) {
      local.push(query);
      return Promise.resolve();
    },
    onLeave(mailbox) {
      left.push(mailbox);
      return Promise.resolve();
    },
    uiBlob: () => ({}),
    onPersist() {},
  });
  const field = pane.querySelector("#mail-query");
  field.value = "hello";
  field.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  await tick();
  expect(local).toEqual(["hello"]);
  expect(pane.querySelector(".mail-search-title").textContent).toBe("Search: hello");
  field.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }));
  await tick();
  expect(field.value).toBe("");
  expect(left).toEqual(["mbx:foods/a1:in"]);
  field.value = "again";
  field.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  await tick();
  await search.clear();
  expect(field.value).toBe("");
  expect(left).toEqual(["mbx:foods/a1:in", "mbx:foods/a1:in"]);
  search.stop();
  pane.remove();
});

test("Search server asks search.run and history drops the oldest at 64 KB", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const run = vi.fn(() => Promise.resolve({
    accountId: null,
    total: 1,
    messages: [{ id: "e0", serverOnly: true }],
    serverPending: false,
  }));
  const persisted = [];
  const fat = "x".repeat(60 * 1024);
  const search = createMailSearch({ search: { run } }, pane, {
    showLocal: () => Promise.resolve(),
    showServer() {},
    uiBlob: () => ({ pad: fat }),
    onPersist(patch) {
      persisted.push(patch);
    },
  });
  const field = pane.querySelector("#mail-query");
  field.value = "older";
  field.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  await tick();
  expect(pane.querySelector(".mail-search-title").textContent).toBe("Search: older");
  pane.querySelector(".pav-search-options-toggle").click();
  const server = [...pane.querySelectorAll(".pav-search-option")].find((row) => row.textContent === "Search server");
  server.click();
  await tick();
  expect(run).toHaveBeenCalledWith({
    query: "older",
    server: true,
    limit: 1000,
    caseSensitive: false,
    includeArchive: true,
    includeJunk: true,
  });
  expect(persisted.at(-1).searchHistory[0].query).toBe("older");
  expect(JSON.stringify({ pad: fat, searchHistory: persisted.at(-1).searchHistory }).length).toBeLessThanOrEqual(64 * 1024);
  pane.querySelector(".pav-search-history-toggle").click();
  const history = pane.querySelector(".pav-search-history");
  expect(history.hidden).toBe(false);
  expect(history.lastElementChild.className).toBe("pav-search-history-clear");
  expect(history.lastElementChild.textContent).toBe("Clear history");
  search.stop();
  pane.remove();
});

test("Search server sends the stored mark for a saved label and keeps the typed label", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const run = vi.fn(() => Promise.resolve({
    accountId: null,
    total: 0,
    messages: [],
    serverPending: false,
  }));
  const persisted = [];
  const search = createMailSearch({ search: { run } }, pane, {
    showLocal: () => Promise.resolve(),
    showServer() {},
    uiBlob: () => ({ iconLabels: { "filter.briefcase": "Project" } }),
    onPersist(patch) {
      persisted.push(patch);
    },
  });
  const field = pane.querySelector("#mail-query");
  field.value = "Project";
  field.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  await tick();
  pane.querySelector(".pav-search-options-toggle").click();
  const server = [...pane.querySelectorAll(".pav-search-option")].find((row) => row.textContent === "Search server");
  server.click();
  await tick();
  expect(run).toHaveBeenCalledWith({
    query: "briefcase",
    server: true,
    limit: 1000,
    caseSensitive: false,
    includeArchive: true,
    includeJunk: true,
  });
  expect(field.value).toBe("Project");
  expect(pane.querySelector(".mail-search-title").textContent).toBe("Search: Project");
  expect(persisted.at(-1).searchHistory[0].query).toBe("Project");
  search.stop();
  pane.remove();
});
