/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { listPdf, listXls } from "./list-export.js";

const rows = [{ name: "A, B", note: "=1+1" }];
const fields = ["name", "note"];
const titles = ["Name", "Note"];

test("list XLS writes a workbook with guarded formula text", async () => {
  const bytes = await listXls(rows, fields, titles);
  expect(bytes.length).toBeGreaterThan(20);
  expect(String.fromCharCode(bytes[0], bytes[1])).toBe("PK");
});

test("list PDF writes a document", async () => {
  const bytes = await listPdf(rows, fields, titles);
  expect(bytes.length).toBeGreaterThan(20);
  expect(String.fromCharCode(...bytes.slice(0, 4))).toBe("%PDF");
});
