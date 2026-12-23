/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { clampSearchHistory, createSearch, historyWhen } from "./search.js";

test("history keeps twenty unique queries and pinned rows first", () => {
  const raw = [];
  for (let i = 0; i < 25; i += 1) {
    raw.push(`q${i}`);
  }
  raw.unshift({ query: "pin me", pinned: true, at: 1 });
  const rows = clampSearchHistory(raw);
  expect(rows).toHaveLength(20);
  expect(rows[0]).toEqual({ query: "pin me", at: 1, pinned: true });
  expect(clampSearchHistory(["  hello  ", "hello", "", 3])).toEqual([{ query: "hello", at: 0, pinned: false }]);
});

test("history dates use Today, Yesterday, Last week, and Older", () => {
  const now = Date.parse("2026-12-21T15:00:00");
  expect(historyWhen(now, now)).toBe("Today");
  expect(historyWhen(now - 24 * 60 * 60 * 1000, now)).toBe("Yesterday");
  expect(historyWhen(now - 3 * 24 * 60 * 60 * 1000, now)).toBe("Last week");
  expect(historyWhen(now - 10 * 24 * 60 * 60 * 1000, now)).toBe("Older");
});

test("the shared field clears without losing the control", () => {
  const onRun = vi.fn();
  const search = createSearch({
    id: "s",
    label: "Search help",
    placeholder: "Search help",
    live: true,
    runOnLive: false,
    onRun,
  });
  document.body.append(search.root);
  expect(search.field.placeholder).toBe("Search help");
  expect(search.root.querySelector(".pav-search-glass")).not.toBeNull();
  expect(search.root.querySelector(".pav-search-glass .icon").classList.contains("fa-fw")).toBe(true);
  expect(search.root.querySelector(".pav-search-history-toggle .icon").classList.contains("fa-fw")).toBe(true);
  expect(search.root.querySelector(".pav-search-clear").hidden).toBe(true);
  search.field.value = "zoom";
  search.field.dispatchEvent(new Event("input"));
  expect(search.root.querySelector(".pav-search-clear").hidden).toBe(false);
  search.root.querySelector(".pav-search-clear").click();
  expect(search.field.value).toBe("");
  expect(onRun).toHaveBeenCalled();
  search.root.querySelector(".pav-search-history-toggle").click();
  expect(search.root.querySelector(".pav-search-history").hidden).toBe(false);
  expect(search.root.querySelector(".pav-search-history-toggle").classList.contains("is-open")).toBe(true);
  search.stop();
  search.root.remove();
});

test("a history row is the query, and Clear history sits at the bottom", () => {
  const search = createSearch({
    id: "s",
    label: "Search help",
    placeholder: "Search help",
    history: true,
    entries: [{ query: "zoom", at: 1, pinned: false }],
    paintOptions(menu) {
      const save = document.createElement("button");
      save.className = "pav-search-option";
      save.textContent = "Save this search";
      menu.append(save);
    },
  });
  document.body.append(search.root);
  search.root.querySelector(".pav-search-history-toggle").click();
  const history = search.root.querySelector(".pav-search-history");
  expect(history.querySelector(".pav-search-history-pick").textContent).toBe("zoom");
  expect(history.querySelector(".pav-search-history-save")).toBeNull();
  expect(history.querySelector(".pav-search-history-icon")).toBeNull();
  expect(history.querySelector(".pav-search-history-pin")).toBeNull();
  expect(history.lastElementChild.className).toBe("pav-search-history-clear");
  expect(history.lastElementChild.textContent).toBe("Clear history");
  expect(search.root.querySelector(".pav-search-options-toggle .icon").classList.contains("fa-fw")).toBe(true);
  search.root.querySelector(".pav-search-options-toggle").click();
  expect(search.root.querySelector(".pav-search-option").textContent).toBe("Save this search");
  search.stop();
  search.root.remove();
});
