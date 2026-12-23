import { expect, test } from "vitest";
import { listCsv } from "./list-csv.js";

test("list CSV quotes cells and guards spreadsheet formulas", () => {
  const text = listCsv(
    [{ name: "A, B", note: "=1+1" }],
    ["name", "note"],
    ["Name", "Note"],
  );
  expect(text).toBe("Name,Note\r\n\"A, B\",'=1+1\r\n");
});
