/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { clampUndo, createUndo } from "./undo.js";

function memoryHistory(initial) {
  const files = new Map();
  const notes = [];
  let saved = null;
  const history = createUndo({
    initial,
    async put(id, bytes) {
      files.set(id, bytes.slice());
    },
    async get(id) {
      const found = files.get(id);
      if (!found) {
        throw new Error("that edit is gone");
      }
      return found.slice();
    },
    async drop(ids) {
      for (const id of ids) {
        files.delete(id);
      }
    },
    save(index) {
      saved = index;
    },
    status(text) {
      notes.push(text);
    },
  });
  return {
    history,
    files,
    notes,
    saved: () => saved,
  };
}

test("clamp keeps 30 entries and drops a bad id", () => {
  const undo = [];
  for (let i = 0; i < 32; i += 1) {
    undo.push({ id: `u${i}`, kind: "png", label: "Pen", iconKey: "nav.mail", target: "Mail" });
  }
  undo.push({ id: "../x", kind: "png", label: "Pen" });
  const redo = [{ id: "u31", kind: "png", label: "Pen", iconKey: "", target: "Mail" }];
  const clamped = clampUndo({ undo, redo });
  expect(clamped.undo).toHaveLength(30);
  expect(clamped.undo[0].id).toBe("u2");
  expect(clamped.redo).toHaveLength(0);
  expect(clampUndo(null)).toEqual({ undo: [], redo: [] });
});

test("undo waits until that icon is open, then swaps the bytes", async () => {
  const { history, notes, files, saved } = memoryHistory();
  const before = new Uint8Array([1, 2, 3]);
  const after = new Uint8Array([4, 5, 6]);
  let current = after.slice();
  expect(await history.push({
    kind: "png",
    label: "Pen",
    iconKey: "nav.mail",
    target: "Mail",
    bytes: before,
  })).toBe(true);
  expect(history.view().undoLabel).toBe("Pen");
  expect(files.size).toBe(1);
  expect(await history.undo()).toBe(false);
  expect(notes.at(-1)).toBe("Open Mail to undo");
  expect(history.view().canUndo).toBe(true);
  history.register("png", {
    reason(entry) {
      return entry.iconKey === "nav.mail" ? "" : "Open Mail to undo";
    },
    current() {
      return current.slice();
    },
    restore(bytes) {
      current = bytes.slice();
    },
  });
  expect(await history.undo()).toBe(true);
  expect(Array.from(current)).toEqual([1, 2, 3]);
  expect(history.view().canRedo).toBe(true);
  expect(history.view().redoLabel).toBe("Pen");
  expect(await history.redo()).toBe(true);
  expect(Array.from(current)).toEqual([4, 5, 6]);
  expect(history.view().canUndo).toBe(true);
  expect(await history.push({
    kind: "png",
    label: "Fill",
    iconKey: "nav.mail",
    target: "Mail",
    bytes: current.slice(),
  })).toBe(true);
  expect(history.view().canRedo).toBe(false);
  expect(history.view().undoLabel).toBe("Fill");
  expect(saved().undo).toHaveLength(2);
  expect(saved().redo).toHaveLength(0);
});

test("a mail entry undoes from its file and redo can replace the bytes", async () => {
  const { history, files } = memoryHistory({ undo: [], redo: [] });
  const seen = [];
  history.register("mail", {
    needsCurrent: false,
    async restore(bytes, verb) {
      seen.push(verb);
      if (verb === "redo") {
        return new TextEncoder().encode("{\"opIds\":[2]}");
      }
      return undefined;
    },
  });
  expect(await history.push({
    kind: "mail",
    label: "Flag",
    iconKey: "nav.mail",
    target: "Mail",
    bytes: new TextEncoder().encode("{\"opIds\":[1]}"),
  })).toBe(true);
  expect(await history.undo()).toBe(true);
  expect(seen).toEqual(["undo"]);
  expect(await history.redo()).toBe(true);
  expect(seen).toEqual(["undo", "redo"]);
  const stored = [...files.values()][0];
  expect(new TextDecoder().decode(stored)).toBe("{\"opIds\":[2]}");
});
