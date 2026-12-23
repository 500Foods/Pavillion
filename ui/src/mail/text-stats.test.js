import { expect, test } from "vitest";
import { textStats } from "./text-stats.js";

test("plain text stats count words and estimate an English grade", () => {
  const short = textStats("Hello there.");
  expect(short.words).toBe(2);
  expect(short.grade).toBeNull();
  const sample = Array.from({ length: 8 }, () => "The cat sat on the mat and looked at the dog.").join(" ");
  const stats = textStats(sample);
  expect(stats.words).toBeGreaterThan(20);
  expect(stats.grade).toBeGreaterThan(0);
});
