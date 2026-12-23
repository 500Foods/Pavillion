/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import {
  cleanLabel,
  iconLabel,
  labelsOf,
  putLabel,
  queryWithMarkLabels,
  refreshIconLabels,
  savedLabel,
} from "./labels.js";

test("an empty label means the shipped name", () => {
  expect(cleanLabel("  Project  ")).toBe("Project");
  expect(savedLabel({}, "filter.briefcase")).toBe("");
  expect(iconLabel("filter.briefcase", {})).toBe("Briefcase");
  expect(putLabel({}, "filter.briefcase", "Briefcase")).toEqual({});
  expect(putLabel({}, "filter.briefcase", " Project ")).toEqual({ "filter.briefcase": "Project" });
  expect(labelsOf({ "filter.briefcase": "  Project  ", nope: 3 })).toEqual({ "filter.briefcase": "Project" });
});

test("a typed mark label becomes the stored mark name", () => {
  const labels = { "filter.briefcase": "Project" };
  expect(queryWithMarkLabels("Project", labels)).toBe("briefcase");
  expect(queryWithMarkLabels("from:ada Project", labels)).toBe("from:ada briefcase");
  expect(queryWithMarkLabels("\"Project\"", labels)).toBe("briefcase");
  expect(queryWithMarkLabels("-Project", labels)).toBe("-briefcase");
  expect(queryWithMarkLabels("briefcase", labels)).toBe("briefcase");
  expect(queryWithMarkLabels("subject:Project", labels)).toBe("subject:Project");
  expect(queryWithMarkLabels("Project", {})).toBe("Project");
});

test("an icon-only button tip follows the saved label", () => {
  const root = document.createElement("div");
  const button = document.createElement("button");
  button.setAttribute("aria-label", "Mail");
  const icon = document.createElement("i");
  icon.setAttribute("data-icon-key", "nav.mail");
  button.append(icon);
  root.append(button);
  refreshIconLabels(root, { "nav.mail": "Inbox" });
  expect(button.getAttribute("aria-label")).toBe("Inbox");
  refreshIconLabels(root, {});
  expect(button.getAttribute("aria-label")).toBe("Mail");
});
