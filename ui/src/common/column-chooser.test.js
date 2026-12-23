/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { hiddenAfter, openColumnChooser } from "./column-chooser.js";

const COLUMNS = [
  { field: "name", title: "Name", locked: true },
  { field: "number", title: "Number" },
  { field: "mail", title: "Mail" },
];

function setup(hidden = []) {
  document.body.replaceChildren();
  const anchor = document.createElement("button");
  document.body.append(anchor);
  const onChange = vi.fn();
  const chooser = openColumnChooser(anchor, { label: "Columns", columns: COLUMNS, hidden, onChange });
  return { anchor, onChange, chooser };
}

test("hiddenAfter adds and removes without duplicates", () => {
  expect(hiddenAfter(["a"], "b", false)).toEqual(["a", "b"]);
  expect(hiddenAfter(["a", "b"], "a", true)).toEqual(["b"]);
  expect(hiddenAfter(["a"], "a", false)).toEqual(["a"]);
});

test("checkboxes reflect hidden, locked is disabled, change reports the new list", () => {
  const { anchor, onChange, chooser } = setup(["mail"]);
  const box = chooser.element;
  expect(anchor.getAttribute("aria-expanded")).toBe("true");
  const name = box.querySelector('[data-field="name"]');
  expect(name.disabled).toBe(true);
  expect(name.checked).toBe(true);
  expect(box.querySelector('[data-field="mail"]').checked).toBe(false);
  const number = box.querySelector('[data-field="number"]');
  number.checked = false;
  number.dispatchEvent(new Event("change"));
  expect(onChange).toHaveBeenLastCalledWith(["mail", "number"], "number", false);
});

test("Reset shows every column, and Escape or an outside click closes", () => {
  const { anchor, onChange, chooser } = setup(["mail", "number"]);
  chooser.element.querySelector("[data-reset]").click();
  expect(onChange).toHaveBeenLastCalledWith([], null, true);
  expect([...document.querySelectorAll(".pav-column-chooser input")].every((i) => i.checked)).toBe(true);
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape" }));
  expect(document.querySelector(".pav-column-chooser")).toBeNull();
  expect(anchor.getAttribute("aria-expanded")).toBe("false");
  setup();
  document.body.dispatchEvent(new Event("pointerdown", { bubbles: true }));
  expect(document.querySelector(".pav-column-chooser")).toBeNull();
});

test("opening again replaces the old popover", () => {
  const { anchor } = setup();
  const other = document.createElement("button");
  anchor.after(other);
  openColumnChooser(other, { columns: COLUMNS, hidden: [], onChange() {} });
  expect(document.querySelectorAll(".pav-column-chooser").length).toBe(1);
});

test("opening again on the same anchor toggles it closed", () => {
  const { anchor } = setup();
  expect(openColumnChooser(anchor, { columns: COLUMNS, hidden: [], onChange() {} })).toBeNull();
  expect(document.querySelector(".pav-column-chooser")).toBeNull();
  expect(anchor.getAttribute("aria-expanded")).toBe("false");
});

test("a column name uses title, then label, and never the word undefined", () => {
  document.body.replaceChildren();
  const anchor = document.createElement("button");
  document.body.append(anchor);
  const chooser = openColumnChooser(anchor, {
    columns: [{ field: "set", label: "Group" }, { field: "bare" }],
    hidden: [],
    onChange() {},
  });
  const labels = [...chooser.element.querySelectorAll("label")].map((node) => node.textContent);
  expect(labels[0]).toBe("Group");
  expect(labels[1]).toBe("");
  expect(chooser.element.textContent).not.toContain("undefined");
  chooser.close();
});

test("below-right puts the popover's left edge at the anchor's left", () => {
  document.body.replaceChildren();
  const anchor = document.createElement("button");
  document.body.append(anchor);
  anchor.getBoundingClientRect = () => ({ left: 40, right: 60, top: 10, bottom: 30, width: 20, height: 20 });
  const chooser = openColumnChooser(anchor, { columns: COLUMNS, hidden: [], onChange() {}, placement: "below-right" });
  expect(chooser.element.style.left).toBe("40px");
  expect(chooser.element.style.top).toBe("30px");
  chooser.close();
});

test("the navigator opens the chooser above the footer", () => {
  const anchor = document.createElement("button");
  document.body.append(anchor);
  const bottom = window.innerHeight;
  anchor.getBoundingClientRect = () => ({ left: 40, right: 60, top: bottom - 30, bottom });
  const size = vi.spyOn(HTMLDivElement.prototype, "getBoundingClientRect").mockReturnValue({ width: 120, height: 200 });
  try {
    const chooser = openColumnChooser(anchor, { columns: COLUMNS, placement: "below-right" });
    expect(chooser.element.style.top).toBe(`${bottom - 230}px`);
    chooser.close();
  } finally {
    size.mockRestore();
    anchor.remove();
  }
});
