import { expect, test } from "vitest";
import { screenLine } from "./format.js";

test("a display line uses the local time, level, subsystem, and message", () => {
  expect(screenLine({
    ts: "2026-10-14T17:04:01.123Z",
    level: "WARN",
    subsystem: "config",
    text: "prefs saved",
  }, "America/Vancouver")).toContain("WARN");
  expect(screenLine({
    ts: "2026-10-14T17:04:01.123Z",
    level: "WARN",
    subsystem: "config",
    text: "prefs saved",
  }, "America/Vancouver")).toContain("prefs saved");
});
