/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { destinationNodes, expandIds, openFolderPicker } from "./folder-picker.js";

const ACCOUNTS = [
  { id: "foods", number: "1", name: "Foods" },
  { id: "other", number: "2", name: "Other" },
];

function sample() {
  return [
    { id: "foods", parentId: null, kind: "account", label: "Foods", order: 0 },
    { id: "other", parentId: null, kind: "account", label: "Other", order: 1 },
    { id: "mbx:foods/a1:in", kind: "mailbox", label: "Inbox", role: "inbox", parentId: "foods", order: 0 },
    { id: "mbx:foods/a1:later", kind: "mailbox", label: "Later", parentId: "foods", order: 1 },
    { id: "mbx:foods/a1:sub", kind: "mailbox", label: "Sub", parentId: "mbx:foods/a1:later", order: 0 },
    { id: "mbx:other/a2:in", kind: "mailbox", label: "Other Inbox", role: "inbox", parentId: "other", order: 0 },
    { id: "sf:one", kind: "smart", label: "Smart" },
  ];
}

function byId(nodes, id) {
  return nodes.find((node) => node.id === id);
}

function treeRow(dialog, id) {
  return dialog.querySelector(`[role="treeitem"][data-node-id="${id}"]`);
}

test("a folder move shows every account and only offers its own other folders", () => {
  const source = sample();
  const lost = { id: "mbx:foods/a1:lost", kind: "mailbox", label: "Lost", parentId: "gone", order: 2 };
  source.push(lost);
  const nodes = destinationNodes(source, {
    mode: "folder",
    movingId: "mbx:foods/a1:later",
    accounts: ACCOUNTS,
  });
  expect(nodes.map((node) => node.id)).not.toContain("sf:one");
  expect(byId(nodes, "foods").label).toBe("1 Foods");
  expect(byId(nodes, "foods").iconOnSwatch).toBe(true);
  expect(byId(nodes, "foods").iconKey).toBe("");
  expect(byId(nodes, "foods").disabled).toBe(true);
  expect(byId(nodes, "other").label).toBe("2 Other");
  expect(byId(nodes, "other").disabled).toBe(true);
  expect(byId(nodes, "mbx:other/a2:in").disabled).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:later").disabled).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:sub").disabled).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:in").disabled).toBeUndefined();
  expect(byId(nodes, "mbx:foods/a1:in").iconKey).toBe("mail.role.inbox");
  expect(byId(nodes, "mbx:foods/a1:lost").parentId).toBeNull();
  expect(byId(nodes, "mbx:foods/a1:lost").disabled).toBeUndefined();
  expect(lost.parentId).toBe("gone");
  expect(byId(nodes, "foods").hasChildren).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:in").hasChildren).toBe(false);
});

test("moving a nested folder can land on its account or a folder above its parent", () => {
  const nodes = destinationNodes(sample(), {
    mode: "folder",
    movingId: "mbx:foods/a1:sub",
    accounts: ACCOUNTS,
  });
  expect(byId(nodes, "foods").disabled).toBeUndefined();
  expect(byId(nodes, "mbx:foods/a1:in").disabled).toBeUndefined();
  expect(byId(nodes, "mbx:foods/a1:later").disabled).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:sub").disabled).toBe(true);
  expect(byId(nodes, "other").disabled).toBe(true);
});

test("a settings tree keeps every account and folder enabled", () => {
  const nodes = destinationNodes(sample(), { mode: "tree", accounts: ACCOUNTS });
  expect(nodes.every((node) => node.disabled === undefined)).toBe(true);
  expect(byId(nodes, "foods").iconOnSwatch).toBe(true);
  expect(byId(nodes, "foods").label).toBe("1 Foods");
  expect(byId(nodes, "mbx:foods/a1:sub").parentId).toBe("mbx:foods/a1:later");
  expect(nodes.map((node) => node.id)).not.toContain("sf:one");
});

test("a message move can choose any folder and cannot choose an account", () => {
  const nodes = destinationNodes(sample(), { mode: "message", accounts: ACCOUNTS });
  expect(byId(nodes, "foods").disabled).toBe(true);
  expect(byId(nodes, "other").disabled).toBe(true);
  expect(byId(nodes, "mbx:foods/a1:in").disabled).toBeUndefined();
  expect(byId(nodes, "mbx:other/a2:in").disabled).toBeUndefined();
  expect(byId(nodes, "mbx:foods/a1:later").disabled).toBeUndefined();
});

test("the picker opens every account and the path to the moving folder", () => {
  const nodes = destinationNodes(sample(), { mode: "folder", movingId: "mbx:foods/a1:sub" });
  expect(expandIds(nodes, "mbx:foods/a1:sub")).toEqual([
    "foods",
    "other",
    "mbx:foods/a1:later",
  ]);
});

test("the picker tree selects a folder, skips a closed branch, and confirms", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const pending = openFolderPicker({
    root,
    title: "Move folder",
    nodes: sample(),
    accounts: ACCOUNTS,
    mode: "folder",
    movingId: "mbx:foods/a1:later",
  });
  try {
    const dialog = root.querySelector(".pav-folder-picker");
    const ok = dialog.querySelector(".pav-dialog-ok");
    expect(dialog.querySelector(".pav-dialog-title").textContent).toBe("Move folder");
    expect(ok.disabled).toBe(true);
    expect(treeRow(dialog, "foods").getAttribute("aria-expanded")).toBe("true");
    expect(treeRow(dialog, "mbx:foods/a1:sub").closest(".tree-group-collapsed")).toBeTruthy();
    expect(treeRow(dialog, "foods").tabIndex).toBe(0);
    expect(treeRow(dialog, "mbx:foods/a1:in").tabIndex).toBe(-1);

    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    expect(root.querySelector(".pav-folder-picker")).toBe(dialog);

    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:in").getAttribute("aria-selected")).toBe("true");
    expect(ok.disabled).toBe(false);
    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-selected")).toBe("true");
    expect(treeRow(dialog, "mbx:foods/a1:sub").getAttribute("aria-selected")).not.toBe("true");
    expect(ok.disabled).toBe(true);

    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowRight", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-expanded")).toBe("true");
    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowDown", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:sub").getAttribute("aria-selected")).toBe("true");
    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-selected")).toBe("true");
    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }));
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-expanded")).toBe("false");

    const arrow = treeRow(dialog, "foods").querySelector(".tree-row-disclosure");
    arrow.getBoundingClientRect = () => ({
      width: 8, height: 8, left: 0, top: 0, right: 8, bottom: 8, x: 0, y: 0, toJSON() { return {}; },
    });
    arrow.dispatchEvent(new MouseEvent("click", { bubbles: true, clientX: 2, clientY: 2 }));
    expect(treeRow(dialog, "foods").getAttribute("aria-expanded")).toBe("false");

    treeRow(dialog, "mbx:foods/a1:in").click();
    expect(ok.disabled).toBe(false);
    dialog.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
    await expect(pending).resolves.toBe("mbx:foods/a1:in");
    expect(root.querySelector(".pav-folder-picker")).toBeNull();
  } finally {
    const dialog = root.querySelector(".pav-folder-picker");
    if (dialog) {
      dialog.querySelector(".pav-dialog-cancel").click();
      await pending;
    }
    root.remove();
  }
});

test("double-click confirms a folder and cancel returns nothing", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const pending = openFolderPicker({
    root,
    title: "Move to",
    nodes: sample(),
    accounts: ACCOUNTS,
    mode: "message",
  });
  try {
    const dialog = root.querySelector(".pav-folder-picker");
    treeRow(dialog, "foods").dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    expect(root.querySelector(".pav-folder-picker")).toBe(dialog);
    dialog.querySelector(".pav-dialog-cancel").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    root.remove();
  }

  const again = document.createElement("div");
  again.className = "pav-root";
  document.body.append(again);
  const picked = openFolderPicker({
    root: again,
    nodes: sample(),
    mode: "message",
  });
  try {
    treeRow(again.querySelector(".pav-folder-picker"), "mbx:other/a2:in")
      .dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    await expect(picked).resolves.toBe("mbx:other/a2:in");
  } finally {
    const dialog = again.querySelector(".pav-folder-picker");
    if (dialog) {
      dialog.querySelector(".pav-dialog-cancel").click();
      await picked;
    }
    again.remove();
  }
});
