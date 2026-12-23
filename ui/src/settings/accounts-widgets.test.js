/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createTable } from "../common/table.js";
import { applyMotion } from "../common/motion.js";
import { mountColoris, releasePicker } from "../common/coloris.js";
import { serverGroupHeader } from "./accounts-table.js";

// Exercise the library event handlers, not the Accounts view's table fake.
test("the account swatch reopens the shared Coloris picker after the Wizard closes", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  const account = document.createElement("input");
  account.value = "#22aa77";
  const dialog = document.createElement("dialog");
  const wizard = document.createElement("input");
  wizard.value = "#ffffff";
  dialog.append(wizard);
  root.append(account, dialog);
  document.body.append(root);
  const agent = vi.spyOn(navigator, "userAgent", "get").mockReturnValue("WebKit");
  // Coloris round-trips a CSS color through canvas.fillStyle. These inputs
  // are already in canonical form, so jsdom only needs a writable property.
  const context = vi.spyOn(HTMLCanvasElement.prototype, "getContext").mockReturnValue({ fillStyle: "" });
  try {
    await mountColoris(account);
    await mountColoris(wizard);
    wizard.click();
    const picker = dialog.querySelector("#clr-picker.clr-open");
    expect(picker).not.toBeNull();
    releasePicker(dialog);
    dialog.remove();
    account.click();
    expect(root.querySelector(":scope > .pav-color-host > .clr-open")).toBe(picker);
    expect(root.querySelectorAll("#clr-picker")).toHaveLength(1);
  } finally {
    context.mockRestore();
    agent.mockRestore();
    root.remove();
  }
});

test("real Tabulator keeps the selected server open and animates mounted rows both ways", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  // jsdom has no layout. Supply only the box sizes Tabulator needs to mount its virtual window.
  const width = vi.spyOn(HTMLElement.prototype, "offsetWidth", "get").mockReturnValue(600);
  const height = vi.spyOn(HTMLElement.prototype, "offsetHeight", "get").mockImplementation(function () {
    return this === el || this.classList.contains("tabulator-tableholder") ? 300 : 24;
  });
  const ready = vi.fn();
  const table = createTable(el, {
    data: ["a", "b", "c"].map((id) => ({ id, server: id })),
    columns: [{ field: "id", title: "Number", headerSort: false }],
    groupBy: "server", groupHeader: (value, count) => serverGroupHeader(value, count),
    keepGroupSelection: true, select: true, onRender: ready,
  });
  applyMotion(100);
  try {
    await vi.waitFor(() => expect(ready).toHaveBeenCalled());
    table.select("b");
    table.collapseAll();
    expect(el.querySelectorAll(".pav-group-anim")).toHaveLength(2);
    await vi.waitFor(() => expect(el.querySelectorAll("[data-pav-group]")).toHaveLength(1));
    expect(el.querySelector("[data-pav-group]").dataset.rowId).toBe("b");
    table.expandAll();
    expect(el.querySelectorAll(".pav-group-anim")).toHaveLength(2);
    await vi.waitFor(() => expect(el.querySelector(".pav-group-anim")).toBeNull());
    expect(el.querySelectorAll("[data-pav-group]")).toHaveLength(3);
  } finally {
    table.destroy();
    height.mockRestore();
    width.mockRestore();
    applyMotion(600);
    el.remove();
  }
});
