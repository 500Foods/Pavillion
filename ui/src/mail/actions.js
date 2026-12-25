/* N-5 mail and mailbox actions. Commands go through api.js. Each successful
   user action is one tab-bar undo entry. Auto mark-read is not an entry. */

import { openSmartSettings } from "./smart-settings.js";

const encoder = new TextEncoder();
const decoder = new TextDecoder();

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function wireId(row) {
  if (!row || typeof row.id !== "string" || row.id === "") {
    return "";
  }
  if (row.id.startsWith("msg:")) {
    return row.id;
  }
  const raId = textOf(row.raId);
  return raId !== "" ? `msg:${raId}:${row.id}` : row.id;
}

function raOfMailbox(id) {
  const raw = textOf(id);
  if (!raw.startsWith("mbx:")) {
    return "";
  }
  const rest = raw.slice(4);
  const cut = rest.lastIndexOf(":");
  return cut > 0 ? rest.slice(0, cut) : "";
}

function opIdsOf(reply) {
  if (reply && Array.isArray(reply.opIds)) {
    return reply.opIds.filter((id) => Number.isInteger(id) && id > 0);
  }
  if (reply && Number.isInteger(reply.opId) && reply.opId > 0) {
    return [reply.opId];
  }
  return [];
}

function encodeRecord(record) {
  return encoder.encode(JSON.stringify(record));
}

function decodeRecord(bytes) {
  try {
    const raw = JSON.parse(decoder.decode(bytes));
    return raw && typeof raw === "object" ? raw : null;
  } catch {
    return null;
  }
}

function groupByRa(rows) {
  const groups = new Map();
  for (const row of rows) {
    const id = wireId(row);
    if (id === "") {
      continue;
    }
    const ra = textOf(row.raId) || (id.startsWith("msg:") ? id.slice(4, id.lastIndexOf(":")) : "");
    if (!groups.has(ra)) {
      groups.set(ra, []);
    }
    groups.get(ra).push(id);
  }
  return groups;
}

export function createMailActions(options = {}) {
  const api = options.api || {};
  const onError = typeof options.onError === "function" ? options.onError : () => {};
  const dialogsOf = typeof options.dialogs === "function" ? options.dialogs : () => options.dialogs;
  const historyOf = typeof options.history === "function" ? options.history : () => options.history;
  const listOf = typeof options.list === "function" ? options.list : () => options.list;
  const treeOf = typeof options.tree === "function" ? options.tree : () => options.tree;
  let boxes = [];
  let actionScope = null;

  function fail(err, fallback) {
    const text = err instanceof Error && err.message ? err.message : fallback;
    onError(text);
  }

  async function loadBoxes() {
    if (!api.mailbox || typeof api.mailbox.list !== "function") {
      boxes = [];
      return boxes;
    }
    try {
      const reply = await api.mailbox.list();
      boxes = reply && Array.isArray(reply.nodes) ? reply.nodes : [];
    } catch (err) {
      boxes = [];
      fail(err, "Could not load folders");
    }
    return boxes;
  }

  function roleBox(raId, role) {
    return boxes.find((node) => {
      if (!node || node.kind !== "mailbox" || node.role !== role) {
        return false;
      }
      if (raId === "") {
        return true;
      }
      const nodeRa = raOfMailbox(node.id);
      return nodeRa === "" || nodeRa === raId;
    }) || null;
  }

  function selectedRows() {
    if (actionScope && Array.isArray(actionScope.rows)) {
      return actionScope.rows;
    }
    const list = listOf();
    if (list && typeof list.selectedRows === "function") {
      return list.selectedRows();
    }
    return [];
  }

  function folderRole() {
    const list = listOf();
    const scoped = actionScope && typeof actionScope.mailboxId === "string" ? actionScope.mailboxId : "";
    if (scoped === "" && (!list || typeof list.mailboxId !== "function")) {
      return "";
    }
    const id = scoped !== "" ? scoped : list.mailboxId();
    const tree = treeOf();
    if (tree && typeof tree.getNode === "function") {
      const node = tree.getNode(id);
      return node && typeof node.role === "string" ? node.role : "";
    }
    if (typeof options.mailboxOf === "function") {
      const meta = options.mailboxOf(id) || {};
      return typeof meta.role === "string" ? meta.role : "";
    }
    return "";
  }

  async function remember(label, command, args, replies) {
    const history = historyOf();
    if (!history || typeof history.push !== "function") {
      return;
    }
    const opIds = [];
    for (const reply of replies) {
      opIds.push(...opIdsOf(reply));
    }
    if (opIds.length === 0) {
      return;
    }
    await history.push({
      kind: "mail",
      label,
      iconKey: "nav.mail",
      target: "Mail",
      bytes: encodeRecord({ opIds, command, args, label }),
    });
  }

  async function eachGroup(rows, run) {
    const groups = groupByRa(rows);
    const replies = [];
    const calls = [];
    for (const [raId, ids] of groups) {
      const result = await run(raId, ids);
      if (Array.isArray(result)) {
        for (const item of result) {
          replies.push(item.reply);
          calls.push(item.args);
        }
      }
    }
    return { replies, calls };
  }

  async function setFlags(label, patch) {
    const rows = selectedRows();
    if (rows.length === 0 || !api.message || typeof api.message.setFlags !== "function") {
      return;
    }
    try {
      const { replies, calls } = await eachGroup(rows, async (raId, ids) => {
        const args = { ids, ...(raId !== "" ? { raId } : {}), ...patch };
        return [{ args, reply: await api.message.setFlags(args) }];
      });
      await remember(label, "message.set_flags", { calls }, replies);
      if (patch && patch.seen === false) {
        holdOpenUnread();
      }
    } catch (err) {
      fail(err, `Could not ${label.toLowerCase()}`);
    }
  }

  function holdOpenUnread() {
    const list = listOf();
    if (list && typeof list.holdUnread === "function") {
      list.holdUnread();
    }
  }

  async function markRead(row) {
    if (!row || row.seen === true || !api.message || typeof api.message.setFlags !== "function") {
      return;
    }
    const id = wireId(row);
    if (id === "") {
      return;
    }
    try {
      await api.message.setFlags({
        ids: [id],
        ...(textOf(row.raId) !== "" ? { raId: row.raId } : {}),
        seen: true,
      });
      row.seen = true;
    } catch (err) {
      fail(err, "Could not mark read");
    }
  }

  async function move() {
    const rows = selectedRows();
    if (rows.length === 0) {
      return;
    }
    await loadBoxes();
    const dialogs = dialogsOf();
    if (!dialogs || typeof dialogs.choose !== "function") {
      return;
    }
    const items = boxes
      .filter((node) => node && node.kind === "mailbox")
      .map((node) => ({ id: node.id, label: textOf(node.label) || node.id }));
    if (items.length === 0) {
      onError("No folder to move to");
      return;
    }
    const mailboxId = await dialogs.choose({ title: "Move to", items, okLabel: "Move" });
    if (typeof mailboxId !== "string" || mailboxId === "") {
      return;
    }
    try {
      const { replies, calls } = await eachGroup(rows, async (raId, ids) => {
        const args = { ids, mailboxId, ...(raId !== "" ? { raId } : {}) };
        return [{ args, reply: await api.message.move(args) }];
      });
      await remember("Move", "message.move", { calls }, replies);
    } catch (err) {
      fail(err, "Could not move");
    }
  }

  async function archive() {
    const rows = selectedRows();
    if (rows.length === 0 || !api.message || typeof api.message.archive !== "function") {
      return;
    }
    await loadBoxes();
    const replies = [];
    const calls = [];
    try {
      const groups = groupByRa(rows);
      for (const [raId, ids] of groups) {
        if (!roleBox(raId, "archive")) {
          const dialogs = dialogsOf();
          const ok = dialogs && typeof dialogs.confirm === "function"
            ? await dialogs.confirm({ title: "Create Archive?", text: "This account has no Archive folder.", okLabel: "Create" })
            : false;
          if (!ok) {
            return;
          }
          const createArgs = { name: "Archive", role: "archive", ...(raId !== "" ? { raId } : {}) };
          replies.push(await api.mailbox.create(createArgs));
          calls.push({ create: true, ...createArgs });
          await loadBoxes();
        }
        const args = { ids, ...(raId !== "" ? { raId } : {}) };
        replies.push(await api.message.archive(args));
        calls.push(args);
      }
      await remember("Archive", "message.archive", { calls }, replies);
    } catch (err) {
      fail(err, "Could not archive");
    }
  }

  async function junk() {
    const rows = selectedRows();
    if (rows.length === 0) {
      return;
    }
    await loadBoxes();
    const toJunk = folderRole() !== "junk";
    const replies = [];
    const calls = [];
    try {
      const groups = groupByRa(rows);
      for (const [raId, ids] of groups) {
        const dest = roleBox(raId, toJunk ? "junk" : "inbox");
        if (!dest) {
          onError(toJunk ? "No Junk folder" : "No Inbox folder");
          return;
        }
        const flagArgs = {
          ids,
          ...(raId !== "" ? { raId } : {}),
          keywords: toJunk ? { add: ["$junk"], remove: ["$notjunk"] } : { add: ["$notjunk"], remove: ["$junk"] },
        };
        const moveArgs = { ids, mailboxId: dest.id, ...(raId !== "" ? { raId } : {}) };
        replies.push(await api.message.setFlags(flagArgs));
        replies.push(await api.message.move(moveArgs));
        calls.push(flagArgs, moveArgs);
      }
      await remember(toJunk ? "Junk" : "Not junk", "mail.junk", { calls }, replies);
    } catch (err) {
      fail(err, "Could not change junk");
    }
  }

  async function remove() {
    const rows = selectedRows();
    if (rows.length === 0 || !api.message || typeof api.message.delete !== "function") {
      return;
    }
    const permanent = folderRole() === "trash";
    if (permanent) {
      const dialogs = dialogsOf();
      const ok = dialogs && typeof dialogs.confirm === "function"
        ? await dialogs.confirm({
          title: "Delete permanently?",
          text: "These messages will be removed from the server.",
          okLabel: "Delete",
          danger: true,
        })
        : false;
      if (!ok) {
        return;
      }
    }
    try {
      const extra = permanent ? { permanent: true } : {};
      const { replies, calls } = await eachGroup(rows, async (raId, ids) => {
        const args = { ids, ...(raId !== "" ? { raId } : {}), ...extra };
        return [{ args, reply: await api.message.delete(args) }];
      });
      await remember(permanent ? "Delete permanently" : "Delete", "message.delete", { calls }, replies);
    } catch (err) {
      fail(err, "Could not delete");
    }
  }

  async function toggleRead() {
    const rows = selectedRows();
    if (rows.length === 0) {
      return;
    }
    const seen = rows.every((row) => row && row.seen === true);
    await setFlags(seen ? "Unread" : "Read", { seen: !seen });
  }

  async function markUnread() {
    await setFlags("Unread", { seen: false });
  }

  async function markSeen() {
    await setFlags("Read", { seen: true });
  }

  async function toggleFlag() {
    const rows = selectedRows();
    if (rows.length === 0) {
      return;
    }
    const flagged = rows.every((row) => row && row.flagged === true);
    await setFlags(flagged ? "Unflag" : "Flag", { flagged: !flagged });
  }

  function mailMenu() {
    const rows = selectedRows();
    const enabled = rows.length > 0;
    const readOn = enabled && rows.every((row) => row && row.seen === true);
    return [
      { id: "move", label: "Move", icon: "row.move", enabled, onClick: () => void move() },
      { id: "archive", label: "Archive", icon: "mail.role.archive", enabled, onClick: () => void archive() },
      { id: "unread", label: "Unread", icon: "mail.list.unread", enabled, onClick: () => void markUnread() },
      { id: "delete", label: "Delete", icon: "row.delete", enabled, onClick: () => void remove() },
      { id: "read", label: readOn ? "Unread" : "Read", icon: "mail.tab.message", enabled, onClick: () => void toggleRead() },
      { id: "flag", label: "Flag", icon: "mail.list.flag", enabled, onClick: () => void toggleFlag() },
    ];
  }

  function treeNode() {
    const tree = treeOf();
    if (!tree || typeof tree.getNode !== "function") {
      return null;
    }
    const id = tree.viewState && tree.viewState.selected;
    return id ? tree.getNode(id) : null;
  }

  function descendantsOf(id) {
    const found = new Set([id]);
    let grew = true;
    while (grew) {
      grew = false;
      for (const node of boxes) {
        if (node && typeof node.parentId === "string" && found.has(node.parentId) && !found.has(node.id)) {
          found.add(node.id);
          grew = true;
        }
      }
    }
    return found;
  }

  let menuNode = null;

  function activeTreeNode() {
    return menuNode || treeNode();
  }

  async function createFolder(args) {
    try {
      const reply = await api.mailbox.create(args);
      await remember("New folder", "mailbox.create", args, [reply]);
    } catch (err) {
      fail(err, "Could not create the folder");
    }
  }

  async function newFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || !dialogs || typeof dialogs.prompt !== "function") {
      return;
    }
    const name = await dialogs.prompt({ title: "New folder", value: "" });
    if (typeof name !== "string" || name.trim() === "") {
      return;
    }
    const args = { name: name.trim() };
    if (node.kind === "account") {
      args.accountId = node.id;
    } else {
      const raId = raOfMailbox(node.id);
      if (raId !== "") {
        args.raId = raId;
      } else if (typeof node.parentId === "string" && node.parentId !== "") {
        args.accountId = node.parentId;
      }
      args.parentId = node.id;
    }
    await createFolder(args);
  }

  async function newFolderFromHeader() {
    const dialogs = dialogsOf();
    if (!dialogs || typeof dialogs.choose !== "function" || typeof dialogs.prompt !== "function") {
      return;
    }
    let listed;
    try {
      listed = await api.account.list();
    } catch (err) {
      fail(err, "Could not list the accounts");
      return;
    }
    const items = [];
    for (const account of (listed && listed.accounts) || []) {
      if (account && typeof account.id === "string" && account.id !== "") {
        items.push({ id: account.id, label: textOf(account.name) || account.id });
      }
    }
    if (items.length === 0) {
      return;
    }
    const accountId = await dialogs.choose({ title: "New folder", items, okLabel: "Create" });
    if (typeof accountId !== "string" || accountId === "") {
      return;
    }
    const name = await dialogs.prompt({ title: "New folder", value: "" });
    if (typeof name !== "string" || name.trim() === "") {
      return;
    }
    await createFolder({ name: name.trim(), accountId });
  }

  async function renameFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || node.kind !== "mailbox" || !dialogs || typeof dialogs.prompt !== "function") {
      return;
    }
    const name = await dialogs.prompt({ title: "Rename folder", value: textOf(node.label) });
    if (typeof name !== "string" || name.trim() === "" || name.trim() === node.label) {
      return;
    }
    const args = { id: node.id, name: name.trim() };
    try {
      const reply = await api.mailbox.rename(args);
      await remember("Rename", "mailbox.rename", args, [reply]);
    } catch (err) {
      fail(err, "Could not rename the folder");
    }
  }

  async function moveFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || node.kind !== "mailbox" || !dialogs || typeof dialogs.choose !== "function") {
      return;
    }
    await loadBoxes();
    const blocked = descendantsOf(node.id);
    const raId = raOfMailbox(node.id);
    const items = [{ id: "", label: "Account root" }];
    for (const box of boxes) {
      if (!box || box.kind !== "mailbox" || blocked.has(box.id)) {
        continue;
      }
      if (raId !== "" && raOfMailbox(box.id) !== "" && raOfMailbox(box.id) !== raId) {
        continue;
      }
      items.push({ id: box.id, label: textOf(box.label) || box.id });
    }
    const parentId = await dialogs.choose({ title: "Move folder", items, okLabel: "Move" });
    if (parentId === null) {
      return;
    }
    const args = parentId === "" ? { id: node.id } : { id: node.id, parentId };
    try {
      const reply = await api.mailbox.move(args);
      await remember("Move folder", "mailbox.move", args, [reply]);
    } catch (err) {
      fail(err, "Could not move the folder");
    }
  }

  async function deleteFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || node.kind !== "mailbox" || !dialogs || typeof dialogs.confirm !== "function") {
      return;
    }
    const ok = await dialogs.confirm({
      title: `Delete ${textOf(node.label) || "folder"}?`,
      text: "The folder and its messages will be removed.",
      okLabel: "Delete",
      danger: true,
    });
    if (!ok) {
      return;
    }
    const args = { id: node.id };
    try {
      const reply = await api.mailbox.delete(args);
      await remember("Delete folder", "mailbox.delete", args, [reply]);
    } catch (err) {
      fail(err, "Could not delete the folder");
    }
  }

  async function subscribeFolder() {
    const node = activeTreeNode();
    if (!node || node.kind !== "mailbox" || !api.mailbox || typeof api.mailbox.subscribe !== "function") {
      return;
    }
    const args = { id: node.id, subscribed: node.subscribed === false };
    try {
      const reply = await api.mailbox.subscribe(args);
      await remember(args.subscribed ? "Subscribe" : "Unsubscribe", "mailbox.subscribe", args, [reply]);
    } catch (err) {
      fail(err, "Could not change subscribe");
    }
  }

  async function newSmartFolder(parentId, query) {
    const dialogs = dialogsOf();
    if (!dialogs || typeof dialogs.prompt !== "function" || !api.smartfolder || typeof api.smartfolder.create !== "function") {
      return;
    }
    const name = await dialogs.prompt({ title: query ? "New search smart folder" : "New smart folder", value: "" });
    if (typeof name !== "string" || name.trim() === "") {
      return;
    }
    const args = { name: name.trim() };
    if (typeof parentId === "string" && parentId !== "") {
      args.parentId = parentId;
    }
    if (query) {
      const text = await dialogs.prompt({ title: "Search", value: "" });
      if (typeof text !== "string" || text.trim() === "") {
        return;
      }
      args.query = text.trim();
    }
    try {
      await api.smartfolder.create(args);
    } catch (err) {
      fail(err, "Could not create the smart folder");
    }
  }

  async function renameSmartFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || node.kind !== "smart" || !dialogs || typeof dialogs.prompt !== "function") {
      return;
    }
    const name = await dialogs.prompt({ title: "Rename smart folder", value: textOf(node.label) });
    if (typeof name !== "string" || name.trim() === "" || name.trim() === node.label) {
      return;
    }
    try {
      await api.smartfolder.rename({ id: node.id, name: name.trim() });
    } catch (err) {
      fail(err, "Could not rename the smart folder");
    }
  }

  async function deleteSmartFolder() {
    const node = activeTreeNode();
    const dialogs = dialogsOf();
    if (!node || node.kind !== "smart" || !dialogs || typeof dialogs.confirm !== "function") {
      return;
    }
    const ok = await dialogs.confirm({
      title: `Delete ${textOf(node.label) || "smart folder"}?`,
      text: "The smart folder is removed. Mail stays in its folders.",
      okLabel: "Delete",
      danger: true,
    });
    if (!ok) {
      return;
    }
    try {
      await api.smartfolder.delete({ id: node.id });
    } catch (err) {
      fail(err, "Could not delete the smart folder");
    }
  }

  async function settingsSmartFolder() {
    const node = activeTreeNode();
    if (!node || node.kind !== "smart") {
      return;
    }
    try {
      await openSmartSettings(api, node.id, {
        openIconWizard: options.openIconWizard,
        iconLibraries: options.iconLibraries,
        iconRecent: options.iconRecent,
        swatches: options.swatches,
        iconConfirm: options.iconConfirm,
        storeSvg: options.storeSvg,
        storePng: options.storePng,
        pickFile: options.pickFile,
      });
    } catch (err) {
      fail(err, "Could not save the smart folder");
    }
  }

  function treeMenu(data) {
    const tree = treeOf();
    const node = data && data.id && tree && typeof tree.getNode === "function"
      ? (tree.getNode(data.id) || data)
      : (data || treeNode());
    menuNode = node;
    const mailbox = Boolean(node && node.kind === "mailbox");
    const account = Boolean(node && node.kind === "account");
    const smart = Boolean(node && node.kind === "smart");
    if (smart) {
      return [
        { id: "settings", label: "Settings", icon: "mail.tree.settings", enabled: true, onClick: () => void settingsSmartFolder() },
        { id: "new-smart", label: "New smart folder", icon: "mail.role.folder", enabled: true, onClick: () => void newSmartFolder(node.id) },
        { id: "rename", label: "Rename", icon: "row.copy", enabled: true, onClick: () => void renameSmartFolder() },
        { id: "delete", label: "Delete", icon: "row.delete", enabled: true, onClick: () => void deleteSmartFolder() },
      ];
    }
    return [
      { id: "new", label: "New folder", icon: "mail.role.folder", enabled: mailbox || account, onClick: () => void newFolder() },
      { id: "new-smart", label: "New smart folder", icon: "mail.role.folder", enabled: account, onClick: () => void newSmartFolder("") },
      { id: "rename", label: "Rename", icon: "row.copy", enabled: mailbox, onClick: () => void renameFolder() },
      { id: "move", label: "Move", icon: "row.move", enabled: mailbox, onClick: () => void moveFolder() },
      { id: "delete", label: "Delete", icon: "row.delete", enabled: mailbox, onClick: () => void deleteFolder() },
      {
        id: "subscribe",
        label: mailbox && node.subscribed === false ? "Subscribe" : "Unsubscribe",
        icon: "mail.role.inbox",
        enabled: mailbox,
        onClick: () => void subscribeFolder(),
      },
    ];
  }

  async function replay(command, args) {
    const calls = args && Array.isArray(args.calls) ? args.calls : [];
    if (command === "message.set_flags") {
      const replies = [];
      for (const call of calls) {
        replies.push(await api.message.setFlags(call));
      }
      return replies;
    }
    if (command === "message.move") {
      const replies = [];
      for (const call of calls) {
        replies.push(await api.message.move(call));
      }
      return replies;
    }
    if (command === "message.archive") {
      const replies = [];
      for (const call of calls) {
        if (call && call.create) {
          const createArgs = { name: call.name || "Archive", role: call.role || "archive" };
          if (call.raId) {
            createArgs.raId = call.raId;
          }
          if (call.accountId) {
            createArgs.accountId = call.accountId;
          }
          replies.push(await api.mailbox.create(createArgs));
          continue;
        }
        replies.push(await api.message.archive(call));
      }
      return replies;
    }
    if (command === "message.delete") {
      const replies = [];
      for (const call of calls) {
        replies.push(await api.message.delete(call));
      }
      return replies;
    }
    if (command === "mail.junk") {
      const replies = [];
      for (let i = 0; i < calls.length; i += 2) {
        replies.push(await api.message.setFlags(calls[i]));
        replies.push(await api.message.move(calls[i + 1]));
      }
      return replies;
    }
    if (command === "mailbox.create") {
      return [await api.mailbox.create(args)];
    }
    if (command === "mailbox.rename") {
      return [await api.mailbox.rename(args)];
    }
    if (command === "mailbox.delete") {
      return [await api.mailbox.delete(args)];
    }
    if (command === "mailbox.move") {
      return [await api.mailbox.move(args)];
    }
    if (command === "mailbox.subscribe") {
      return [await api.mailbox.subscribe(args)];
    }
    throw new Error("cannot redo");
  }

  async function restore(bytes, verb) {
    const record = decodeRecord(bytes);
    if (!record || !Array.isArray(record.opIds)) {
      throw new Error("cannot undo");
    }
    if (verb === "redo") {
      const replies = await replay(record.command, record.args || {});
      const opIds = [];
      for (const reply of replies) {
        opIds.push(...opIdsOf(reply));
      }
      return encodeRecord({ ...record, opIds });
    }
    const ids = [...record.opIds].reverse();
    for (const opId of ids) {
      await api.undo.run({ opId });
    }
    return undefined;
  }

  return {
    mailMenu,
    setScope(scope) {
      actionScope = scope && typeof scope === "object" ? scope : null;
    },
    treeMenu,
    newSmartFolder() {
      return newSmartFolder("");
    },
    newSearchFolder() {
      return newSmartFolder("", true);
    },
    newFolderFromHeader,
    markRead,
    archive,
    remove,
    move,
    toggleRead,
    markUnread,
    markSeen,
    toggleFlag,
    junk,
    historyHandler() {
      return { needsCurrent: false, restore };
    },
  };
}
