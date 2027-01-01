/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { bookPickerNodes, onlyBookId, openBookPicker } from "./book-picker.js";

test("the book picker lists accounts and disables the card's only book", () => {
  const nodes = bookPickerNodes(
    { accounts: [{ id: "default", name: "Home" }] },
    { books: [
      { id: "default/a1/b1", accountId: "default", name: "Personal" },
      { id: "default/a1/b2", accountId: "default", name: "Work" },
    ] },
    "default/a1/b1",
  );
  expect(nodes.map((node) => node.id)).toEqual(["acct:default", "default/a1/b1", "default/a1/b2"]);
  expect(nodes[0].disabled).toBe(true);
  expect(nodes[1].disabled).toBe(true);
  expect(nodes[2].disabled).toBe(false);
  expect(onlyBookId({ raId: "foods/a1", bookIds: ["ab1"] })).toBe("foods/a1/ab1");
  expect(onlyBookId({ raId: "foods/a1", bookIds: ["ab1", "ab2"] })).toBe("");
});

test("choosing a book resolves that id", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const pending = openBookPicker({
    root,
    accounts: { accounts: [{ id: "default", name: "Home" }] },
    books: { books: [
      { id: "default/a1/b1", accountId: "default", name: "Personal" },
      { id: "default/a1/b2", accountId: "default", name: "Work" },
    ] },
    blockedId: "default/a1/b1",
  });
  const row = root.querySelector('[data-node-id="default/a1/b2"][role="treeitem"]')
    || root.querySelector('[data-node-id="default/a1/b2"] [role="treeitem"]');
  expect(row).not.toBeNull();
  row.dispatchEvent(new MouseEvent("click", { bubbles: true }));
  const ok = root.querySelector(".pav-dialog-ok");
  expect(ok.disabled).toBe(false);
  ok.click();
  await expect(pending).resolves.toBe("default/a1/b2");
  root.remove();
});
