/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createFilterStrip } from "./filter-strip.js";
import { hasMarks, marksOf, toggleMark } from "./marks.js";
import { bindRowMenu, openRadialMenu } from "./radial-menu.js";

test("the strip combines pressed marks and All clears them", () => {
  const panel = document.createElement("div");
  document.body.append(panel);
  const seen = [];
  const strip = createFilterStrip(panel, {
    onChange(pressed) {
      seen.push(pressed);
    },
  });
  expect(panel.querySelector('[data-filter="all"]').getAttribute("aria-pressed")).toBe("true");
  panel.querySelector('[data-mark="heart"]').click();
  panel.querySelector('[data-mark="star"]').click();
  expect(strip.pressed()).toEqual(["heart", "star"]);
  expect(seen.at(-1)).toEqual(["heart", "star"]);
  panel.querySelector('[data-filter="all"]').click();
  expect(strip.pressed()).toEqual([]);
  strip.stop();
  panel.remove();
});

test("marks combine as AND and toggle", () => {
  expect(hasMarks({ marks: ["heart", "star"] }, ["heart", "star"])).toBe(true);
  expect(hasMarks({ marks: ["heart"] }, ["heart", "star"])).toBe(false);
  expect(toggleMark(["heart"], "star")).toEqual(["heart", "star"]);
  expect(marksOf({ marks: ["heart", "nope"] })).toEqual(["heart"]);
});

test("the radial menu toggles a mark and leaves the right half disabled", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const row = document.createElement("div");
  row.setAttribute("role", "treeitem");
  row.dataset.nodeId = "inbox";
  root.append(row);
  document.body.append(root);
  const marks = [];
  const menu = bindRowMenu(root, {
    rowData() {
      return { id: "inbox", marks: ["heart"] };
    },
    selectedRow() {
      return row;
    },
    onMark(data, name, on) {
      marks.push({ id: data.id, name, on });
    },
  });
  expect(row.querySelector(".pav-row-menu")).toBeNull();
  row.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, clientX: 40, clientY: 50 }));
  const radial = document.querySelector(".pav-radial");
  expect(radial).not.toBeNull();
  expect(radial.style.left).toBe("40px");
  expect(radial.style.top).toBe("50px");
  expect(radial.querySelector('[data-mark="heart"]').dataset.hour).toBe("9");
  expect(radial.querySelector('[data-mark="briefcase"]').dataset.hour).toBe("2");
  expect(radial.querySelector('[data-action="move"]').dataset.hour).toBe("3");
  expect(radial.querySelector('[data-action="reload"]').dataset.hour).toBe("8");
  expect(radial.querySelector('[data-mark="heart"]').getAttribute("aria-checked")).toBe("true");
  expect(radial.querySelector('[data-action="move"]').disabled).toBe(true);
  radial.querySelector('[data-mark="star"]').click();
  expect(marks).toEqual([{ id: "inbox", name: "star", on: true }]);
  radial.querySelector(".pav-radial-disc").click();
  menu.stop();
  root.remove();
});

test("openRadialMenu places the menu on the nearest pav-root", () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const anchor = document.createElement("button");
  root.append(anchor);
  document.body.append(root);
  openRadialMenu(anchor, { marks: [] });
  expect(root.querySelector(".pav-radial")).not.toBeNull();
  root.remove();
});
