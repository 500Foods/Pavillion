import { expect, test } from "vitest";
import { groupThreaded, threadedOn, viewKeyOf } from "./thread.js";

test("viewKeyOf uses search, otherwise the mailbox id", () => {
  expect(viewKeyOf("mbx:foods/a1:in", false)).toBe("mbx:foods/a1:in");
  expect(viewKeyOf("sf:inbox", false)).toBe("sf:inbox");
  expect(viewKeyOf("mbx:foods/a1:in", true)).toBe("search");
  expect(viewKeyOf("", false)).toBe("");
});

test("threadedOn is true only for a stored true", () => {
  expect(threadedOn({ "mbx:a": true }, "mbx:a")).toBe(true);
  expect(threadedOn({ "mbx:a": false }, "mbx:a")).toBe(false);
  expect(threadedOn({}, "mbx:a")).toBe(false);
  expect(threadedOn({ "mbx:a": true }, "")).toBe(false);
});

test("groupThreaded puts the newest thread first and stacks indent down the thread", () => {
  const rows = [
    { id: "new-b", threadId: "tb", receivedAt: 40 },
    { id: "old-a", threadId: "ta", receivedAt: 10 },
    { id: "solo", threadId: "", receivedAt: 30 },
    { id: "mid-a", threadId: "ta", receivedAt: 15 },
    { id: "new-a", threadId: "ta", receivedAt: 20 },
    { id: "old-b", threadId: "tb", receivedAt: 5 },
  ];
  const grouped = groupThreaded(rows);
  expect(grouped.map((row) => row.id)).toEqual(["old-b", "new-b", "solo", "old-a", "mid-a", "new-a"]);
  expect(grouped.map((row) => row.threadIndent)).toEqual([0, 1, 0, 0, 1, 2]);
});
