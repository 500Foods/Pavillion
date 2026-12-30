/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { closeRadialMenu, openRadialMenu } from "../common/radial-menu.js";
import { createMailActions } from "./actions.js";

function setup(rows, extras = {}) {
  const calls = [];
  const pushed = [];
  const api = {
    account: {
      async list() {
        return { accounts: extras.accounts || [{ id: "foods", name: "Foods" }] };
      },
    },
    smartfolder: {
      async create(args) {
        calls.push({ cmd: "smartfolder.create", args });
        return { id: "sf:u1" };
      },
    },
    mailbox: {
      async list() {
        return {
          nodes: extras.nodes || [
            { id: "mbx:foods/a1:in", kind: "mailbox", label: "Inbox", role: "inbox", parentId: "foods" },
            { id: "mbx:foods/a1:archive", kind: "mailbox", label: "Archive", role: "archive", parentId: "foods" },
            { id: "mbx:foods/a1:junk", kind: "mailbox", label: "Junk", role: "junk", parentId: "foods" },
            { id: "mbx:foods/a1:trash", kind: "mailbox", label: "Trash", role: "trash", parentId: "foods" },
          ],
        };
      },
      async create(args) {
        calls.push({ cmd: "mailbox.create", args });
        return { opId: 9 };
      },
      async rename(args) {
        calls.push({ cmd: "mailbox.rename", args });
        return { opId: 10 };
      },
      async delete(args) {
        calls.push({ cmd: "mailbox.delete", args });
        return { opId: 11 };
      },
      async move(args) {
        calls.push({ cmd: "mailbox.move", args });
        return { opId: 12 };
      },
      async subscribe(args) {
        calls.push({ cmd: "mailbox.subscribe", args });
        return { opId: 13 };
      },
    },
    message: {
      async setFlags(args) {
        calls.push({ cmd: "message.set_flags", args });
        return { opId: calls.length, opIds: [calls.length] };
      },
      async archive(args) {
        calls.push({ cmd: "message.archive", args });
        return { opId: calls.length, opIds: [calls.length] };
      },
      async delete(args) {
        calls.push({ cmd: "message.delete", args });
        return { opId: calls.length, opIds: [calls.length] };
      },
      async move(args) {
        calls.push({ cmd: "message.move", args });
        return { opId: calls.length, opIds: [calls.length] };
      },
    },
    undo: {
      async run(args) {
        calls.push({ cmd: "undo.run", args });
        return {};
      },
    },
  };
  const actions = createMailActions({
    api,
    list: () => ({
      selectedRows: () => rows,
      mailboxId: () => extras.mailboxId || "mbx:foods/a1:in",
      holdUnread: extras.holdUnread,
    }),
    tree: () => ({
      viewState: { selected: extras.selected || "mbx:foods/a1:in" },
      getNode(id) {
        if (extras.node && extras.node.id === id) {
          return extras.node;
        }
        if (id === "mbx:foods/a1:trash") {
          return { id, kind: "mailbox", role: "trash", label: "Trash" };
        }
        return { id, kind: "mailbox", role: extras.role || "inbox", label: "Inbox", subscribed: true };
      },
    }),
    history: {
      async push(entry) {
        pushed.push(entry);
        return true;
      },
    },
    dialogs: extras.dialogs || {
      confirm: async () => true,
      prompt: async () => "Later",
      choose: async () => "mbx:foods/a1:archive",
    },
    onError: extras.onError,
    root: extras.root,
  });
  return { actions, calls, pushed };
}

test("archive flags the selected messages and records one undo entry", async () => {
  const { actions, calls, pushed } = setup([
    { id: "e1", raId: "foods/a1", seen: false, flagged: false },
  ]);
  await actions.archive();
  expect(calls).toEqual([{ cmd: "message.archive", args: { ids: ["msg:foods/a1:e1"], raId: "foods/a1" } }]);
  expect(pushed).toHaveLength(1);
  expect(pushed[0].kind).toBe("mail");
  expect(pushed[0].label).toBe("Archive");
});

test("delete in Trash asks, then destroys", async () => {
  const asked = [];
  const { actions, calls } = setup(
    [{ id: "e1", raId: "foods/a1" }],
    {
      mailboxId: "mbx:foods/a1:trash",
      role: "trash",
      dialogs: {
        confirm: async (spec) => {
          asked.push(spec.title);
          return true;
        },
      },
    },
  );
  await actions.remove();
  expect(asked).toEqual(["Delete permanently?"]);
  expect(calls[0]).toEqual({
    cmd: "message.delete",
    args: { ids: ["msg:foods/a1:e1"], raId: "foods/a1", permanent: true },
  });
});

test("undo of a mail entry runs undo.run for each op", async () => {
  const { actions, calls } = setup([]);
  const bytes = new TextEncoder().encode(JSON.stringify({
    opIds: [4, 5],
    command: "message.archive",
    args: { calls: [{ ids: ["msg:foods/a1:e1"] }] },
    label: "Archive",
  }));
  await actions.historyHandler().restore(bytes, "undo");
  expect(calls).toEqual([
    { cmd: "undo.run", args: { opId: 5 } },
    { cmd: "undo.run", args: { opId: 4 } },
  ]);
});

test("archive asks to create the Archive folder when the role is missing", async () => {
  const asked = [];
  const { actions, calls, pushed } = setup(
    [{ id: "e1", raId: "foods/a1" }],
    {
      nodes: [
        { id: "mbx:foods/a1:in", kind: "mailbox", label: "Inbox", role: "inbox", parentId: "foods" },
      ],
      dialogs: {
        confirm: async (spec) => {
          asked.push(spec.title);
          return true;
        },
      },
    },
  );
  await actions.archive();
  expect(asked).toEqual(["Create Archive?"]);
  expect(calls.map((item) => item.cmd)).toEqual(["mailbox.create", "message.archive"]);
  expect(calls[0].args).toEqual({ name: "Archive", role: "archive", raId: "foods/a1" });
  expect(pushed).toHaveLength(1);
});

test("junk flags and moves the selected messages", async () => {
  const { actions, calls, pushed } = setup([
    { id: "e1", raId: "foods/a1" },
  ]);
  await actions.junk();
  expect(calls.map((item) => item.cmd)).toEqual(["message.set_flags", "message.move"]);
  expect(calls[1].args.mailboxId).toBe("mbx:foods/a1:junk");
  expect(pushed[0].label).toBe("Junk");
});

test("the mail radial names Move, Archive, Unread, Delete, Read, and Flag", () => {
  const { actions } = setup([{ id: "e1", raId: "foods/a1", seen: false, flagged: false }]);
  expect(actions.mailMenu().map((item) => item.label)).toEqual([
    "Move", "Archive", "Unread", "Delete", "Read", "Flag",
  ]);
  expect(actions.mailMenu()[2].icon).toBe("mail.list.unread");
});

test("Unread marks the selected messages unread and holds auto mark-read", async () => {
  const held = [];
  const { actions, calls } = setup(
    [{ id: "e1", raId: "foods/a1", seen: true }],
    { holdUnread: () => held.push("hold") },
  );
  await actions.markUnread();
  expect(calls[0]).toEqual({
    cmd: "message.set_flags",
    args: { ids: ["msg:foods/a1:e1"], raId: "foods/a1", seen: false },
  });
  expect(held).toEqual(["hold"]);
});

test("mailbox tree actions create, rename, delete, and subscribe", async () => {
  const node = { id: "mbx:foods/a1:in", kind: "mailbox", role: "inbox", label: "Inbox", subscribed: true };
  const { actions, calls, pushed } = setup([], { node, selected: node.id });
  const menu = actions.treeMenu(node);
  expect(menu.map((item) => item.label)).toEqual([
    "New folder", "New smart folder", "Rename folder", "Move", "Delete", "Unsubscribe",
  ]);
  expect(menu.map((item) => item.icon)).toEqual([
    "mail.nav.newFolder", "mail.nav.newSmart", "mail.tree.rename", "row.move", "row.delete", "mail.tree.unsubscribe",
  ]);
  await menu[0].onClick();
  await menu[2].onClick();
  await menu[4].onClick();
  await menu[5].onClick();
  expect(calls.map((item) => item.cmd)).toEqual([
    "mailbox.create",
    "mailbox.rename",
    "mailbox.delete",
    "mailbox.subscribe",
  ]);
  expect(pushed.map((item) => item.label)).toEqual([
    "New folder", "Rename folder", "Delete folder", "Unsubscribe",
  ]);
});

test("the mailbox radial center names each action", () => {
  const node = { id: "mbx:foods/a1:in", kind: "mailbox", role: "inbox", label: "Inbox", subscribed: true };
  const { actions } = setup([], { node, selected: node.id });
  const root = document.createElement("div");
  root.className = "pav-root";
  const anchor = document.createElement("button");
  root.append(anchor);
  document.body.append(root);
  openRadialMenu(anchor, node, { actions: actions.treeMenu(node) });
  const radial = root.querySelector(".pav-radial");
  const names = [...radial.querySelectorAll(".pav-radial-action")].map((button) => button.getAttribute("aria-label"));
  expect(names.slice(0, 6)).toEqual([
    "New folder", "New smart folder", "Rename folder", "Move", "Delete", "Unsubscribe",
  ]);
  closeRadialMenu();
  root.remove();
});

test("the mailbox header creates a smart folder, a folder, and a search folder", async () => {
  const prompts = [];
  const { actions, calls } = setup([], {
    dialogs: {
      confirm: async () => true,
      prompt: async (opts) => {
        prompts.push(opts.title);
        if (opts.title === "Search") {
          return "is:unread";
        }
        return "Later";
      },
      choose: async () => "foods",
    },
  });
  await actions.newSmartFolder();
  await actions.newFolderFromHeader();
  await actions.newSearchFolder();
  expect(prompts).toEqual(["New smart folder", "New folder", "New search smart folder", "Search"]);
  expect(calls).toEqual([
    { cmd: "smartfolder.create", args: { name: "Later" } },
    { cmd: "mailbox.create", args: { name: "Later", accountId: "foods" } },
    { cmd: "smartfolder.create", args: { name: "Later", query: "is:unread" } },
  ]);
});

test("a smart folder radial names Settings, New, Rename, and Delete", () => {
  const node = { id: "sf:inbox", kind: "smart", role: "inbox", label: "Inbox" };
  const { actions } = setup([], { node, selected: node.id });
  expect(actions.treeMenu(node).map((item) => item.label)).toEqual([
    "Settings", "New smart folder", "Rename folder", "Delete",
  ]);
});

function treeRow(dialog, id) {
  return dialog.querySelector(`[role="treeitem"][data-node-id="${id}"]`);
}

async function pickerOf(root) {
  for (let i = 0; i < 12; i += 1) {
    const dialog = root.querySelector(".pav-folder-picker");
    if (dialog) {
      return dialog;
    }
    await Promise.resolve();
  }
  return root.querySelector(".pav-folder-picker");
}

function moveNodes() {
  return [
    { id: "foods", parentId: null, kind: "account", label: "Foods", order: 0, hasChildren: true },
    { id: "other", parentId: null, kind: "account", label: "Other", order: 1, hasChildren: true },
    { id: "mbx:foods/a1:in", kind: "mailbox", label: "Inbox", role: "inbox", parentId: "foods", order: 0 },
    { id: "mbx:foods/a1:later", kind: "mailbox", label: "Later", parentId: "foods", order: 1 },
    { id: "mbx:foods/a1:sub", kind: "mailbox", label: "Sub", parentId: "mbx:foods/a1:later", order: 0 },
    { id: "mbx:other/a2:in", kind: "mailbox", label: "Other Inbox", role: "inbox", parentId: "other", order: 0 },
  ];
}

test("Move on a folder reparents inside that account", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const later = { id: "mbx:foods/a1:later", kind: "mailbox", label: "Later", parentId: "foods" };
  const { actions, calls } = setup([], {
    node: later,
    selected: later.id,
    nodes: moveNodes(),
    accounts: [
      { id: "foods", name: "Foods", number: "1" },
      { id: "other", name: "Other", number: "2" },
    ],
    root,
    dialogs: { choose: async () => { throw new Error("choose"); } },
  });
  const pending = actions.treeMenu(later).find((item) => item.id === "move").onClick();
  try {
    const dialog = await pickerOf(root);
    expect(dialog).toBeTruthy();
    expect(treeRow(dialog, "foods").querySelector(".tree-row-text").textContent).toBe("1 Foods");
    expect(treeRow(dialog, "foods").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "other").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "mbx:other/a2:in").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "mbx:foods/a1:sub").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "mbx:foods/a1:in").getAttribute("aria-disabled")).toBeNull();
    expect(dialog.querySelector(".pav-dialog-ok").disabled).toBe(true);
    treeRow(dialog, "mbx:foods/a1:in").click();
    dialog.querySelector(".pav-dialog-ok").click();
    await pending;
    expect(calls.at(-1)).toEqual({
      cmd: "mailbox.move",
      args: { id: later.id, parentId: "mbx:foods/a1:in" },
    });
  } finally {
    const dialog = root.querySelector(".pav-folder-picker");
    if (dialog) {
      dialog.querySelector(".pav-dialog-cancel").click();
      await pending;
    }
    root.remove();
  }
});

test("Move onto the account sends the folder to that account root", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const sub = { id: "mbx:foods/a1:sub", kind: "mailbox", label: "Sub", parentId: "mbx:foods/a1:later" };
  const { actions, calls } = setup([], {
    node: sub,
    nodes: moveNodes(),
    root,
  });
  const pending = actions.treeMenu(sub).find((item) => item.id === "move").onClick();
  try {
    const dialog = await pickerOf(root);
    expect(treeRow(dialog, "foods").getAttribute("aria-disabled")).toBeNull();
    expect(treeRow(dialog, "mbx:foods/a1:later").getAttribute("aria-disabled")).toBe("true");
    treeRow(dialog, "foods").click();
    dialog.querySelector(".pav-dialog-ok").click();
    await pending;
    expect(calls.at(-1)).toEqual({ cmd: "mailbox.move", args: { id: sub.id } });
  } finally {
    const dialog = root.querySelector(".pav-folder-picker");
    if (dialog) {
      dialog.querySelector(".pav-dialog-cancel").click();
      await pending;
    }
    root.remove();
  }
});

test("Cancel on folder Move does not call mailbox.move", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const later = { id: "mbx:foods/a1:later", kind: "mailbox", label: "Later", parentId: "foods" };
  const { actions, calls } = setup([], { node: later, nodes: moveNodes(), root });
  const pending = actions.treeMenu(later).find((item) => item.id === "move").onClick();
  const dialog = await pickerOf(root);
  dialog.querySelector(".pav-dialog-cancel").click();
  await pending;
  expect(calls.map((item) => item.cmd)).not.toContain("mailbox.move");
  expect(root.querySelector(".pav-folder-picker")).toBeNull();
  root.remove();
});

test("Move on a message picks a folder from the account tree", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const { actions, calls } = setup(
    [{ id: "e1", raId: "foods/a1" }],
    { nodes: moveNodes(), root },
  );
  const pending = actions.move();
  try {
    const dialog = await pickerOf(root);
    expect(treeRow(dialog, "foods").getAttribute("aria-disabled")).toBe("true");
    expect(treeRow(dialog, "mbx:other/a2:in").getAttribute("aria-disabled")).toBeNull();
    treeRow(dialog, "mbx:foods/a1:in").click();
    dialog.querySelector(".pav-dialog-ok").click();
    await pending;
    expect(calls.at(-1)).toEqual({
      cmd: "message.move",
      args: { ids: ["msg:foods/a1:e1"], mailboxId: "mbx:foods/a1:in", raId: "foods/a1" },
    });
  } finally {
    const dialog = root.querySelector(".pav-folder-picker");
    if (dialog) {
      dialog.querySelector(".pav-dialog-cancel").click();
      await pending;
    }
    root.remove();
  }
});

test("message Move reports when there is no folder", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const errors = [];
  const { actions } = setup(
    [{ id: "e1", raId: "foods/a1" }],
    {
      nodes: [{ id: "foods", kind: "account", label: "Foods" }],
      root,
      onError: (text) => errors.push(text),
    },
  );
  await actions.move();
  expect(errors).toEqual(["No folder to move to"]);
  expect(root.querySelector(".pav-folder-picker")).toBeNull();
  root.remove();
});
