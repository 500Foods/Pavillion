// @vitest-environment jsdom
import { expect, test } from "vitest";
import { paintIcon } from "../iconsan.js";
import { REGISTRY } from "./registry.js";
import { parseComposeMessage } from "../../compose/schema.js";
import { SUNEDITOR_ICONS, SUNEDITOR_ICON_NAMES } from "./suneditor.js";

test("all 179 SunEditor icons are Composer rows with a Classic Solid default and an SVG preset", () => {
  expect(SUNEDITOR_ICONS).toHaveLength(179);
  expect(SUNEDITOR_ICON_NAMES).toHaveLength(179);
  for (const row of SUNEDITOR_ICONS) {
    expect(row.key.startsWith("mail.compose.se.")).toBe(true);
    expect(row.section).toBe("Composer");
    expect(row.default).toMatch(/^<i class="fa-solid /);
    expect(row.presets).toHaveLength(1);
    expect(REGISTRY.some((entry) => entry.key === row.key)).toBe(true);
    const painted = paintIcon(row.presets[0], document);
    expect(painted.ok).toBe(true);
  }
  const icons = {};
  for (const name of SUNEDITOR_ICON_NAMES) {
    icons[name] = "<i></i>";
  }
  const frame = { id: "frame" };
  expect(parseComposeMessage({
    type: "init",
    html: "",
    text: "",
    format: "html",
    icons,
    zoom: 1,
  }, frame, frame, false)).toMatchObject({ type: "init" });
});
