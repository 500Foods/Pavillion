/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { applyMotion, motionDuration, motionMs, motionMsOf } from "./motion.js";

test("motion clamps to 0 through 2500 and defaults to 600", () => {
  expect(motionMsOf(undefined)).toBe(600);
  expect(motionMsOf("nope")).toBe(600);
  expect(motionMsOf(-8)).toBe(0);
  expect(motionMsOf(9000)).toBe(2500);
  expect(motionMsOf(12.6)).toBe(13);
});

test("applyMotion writes the shared duration", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  expect(applyMotion(600, root)).toBe(600);
  expect(root.style.getPropertyValue("--pav-motion")).toBe("600ms");
  expect(motionMs()).toBe(600);
  expect(applyMotion(0, root)).toBe(0);
  expect(motionDuration(document)).toBe(0);
  applyMotion(600, root);
  root.remove();
});
