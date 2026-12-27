import { expect, test } from "vitest";
import { composeStatsText, utf8Size } from "./stats.js";

test("compose stats match the reader footer parts", () => {
  expect(composeStatsText({ size: 12, wordCount: 1, readingGrade: null }, 250)).toBe("12 b · 1 word · 1m");
  expect(composeStatsText({ size: 2048, wordCount: 500, readingGrade: 8, files: 2 }, 250)).toBe("2 kb · 500 words · 2 files · Grade 8 · 2m");
  expect(composeStatsText({ size: 0, wordCount: 0, readingGrade: null, files: 1 }, 250)).toBe("1 file");
  expect(composeStatsText({ size: 0, wordCount: 0, readingGrade: null }, 250)).toBe("");
  expect(utf8Size("Hi")).toBe(2);
});
