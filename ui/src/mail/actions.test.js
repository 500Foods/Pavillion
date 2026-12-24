/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { createMailActions } from "./actions.js";

function setup(rows, extras = {}) {
  const calls = [];
  const pushed = [];
  const api = {
    account: {
      async list() {
        return { accounts: [{ id: "foods", name: "Foods" }] };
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
    "New folder", "New smart folder", "Rename", "Move", "Delete", "Unsubscribe",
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
    "New folder", "Rename", "Delete folder", "Unsubscribe",
  ]);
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
    "Settings", "New smart folder", "Rename", "Delete",
  ]);
});
