import { expect, test } from "vitest";
import { keepSelected } from "./row-select.js";

test("a shown selection stays, and a missing one moves to the next shown row", () => {
  expect(keepSelected(["a", "b", "c"], "b", ["a", "b", "c"])).toBe("b");
  expect(keepSelected(["a", "c"], "b", ["a", "b", "c"])).toBe("c");
  expect(keepSelected(["a", "b"], "c", ["a", "b", "c"])).toBe("b");
  expect(keepSelected(["a", "b"], "", [])).toBe("a");
  expect(keepSelected([], "a", ["a"])).toBe("");
});
