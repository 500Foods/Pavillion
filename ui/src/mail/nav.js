/* Mail nav: the mailbox tree from mailbox.list. The shell owns clicks,
   menus, and the toolbar. This module loads nodes, decorates them, and
   patches rows when the core reports a change. */

import { iconClass } from "../common/icons/registry.js";
import { createTreeController } from "../tree/tree.js";
import { createSyncHold } from "./sync-hold.js";

const ACCOUNT_ICON = iconClass("mail.role.account");
const FOLDER_ICON = iconClass("mail.role.folder");
const SEARCH_ICON = iconClass("ui.search.glass");
const ERROR_ICON = iconClass("mail.role.error");
const TIP_PERIOD_MS = 1000;

const ROLE_ICONS = {
  inbox: iconClass("mail.role.inbox"),
  drafts: iconClass("mail.role.drafts"),
  sent: iconClass("mail.role.sent"),
  archive: iconClass("mail.role.archive"),
  junk: iconClass("mail.role.junk"),
  trash: iconClass("mail.role.trash"),
};

const ROLE_KEYS = {
  inbox: "mail.role.inbox",
  drafts: "mail.role.drafts",
  sent: "mail.role.sent",
  archive: "mail.role.archive",
  junk: "mail.role.junk",
  trash: "mail.role.trash",
};

function roleKey(role) {
  return ROLE_KEYS[role] || "mail.role.folder";
}

const DEFAULT_REGIONS = ["leading", "label", "status", "count", "hover"];

export function mapSyncState(state) {
  if (state === "syncing") {
    return { state: "syncing", stateIcon: "" };
  }
  if (
    state === "error" ||
    state === "offline" ||
    state === "locked" ||
    (typeof state === "string" && state.startsWith("error:"))
  ) {
    return { state, stateIcon: ERROR_ICON };
  }
  return { state: "idle", stateIcon: "" };
}

function parentKey(node) {
  if (!node || node.parentId === null || node.parentId === undefined || node.parentId === "") {
    return null;
  }
  return node.parentId;
}

function accountIdOf(id, byId) {
  let current = byId.get(id);
  const seen = new Set();
  while (current && !seen.has(current.id)) {
    seen.add(current.id);
    if (current.kind === "account") {
      return current.id;
    }
    const parentId = parentKey(current);
    if (!parentId) {
      return null;
    }
    current = byId.get(parentId);
  }
  return null;
}

export function createMailNav(api, container, options = {}) {
  const tree = createTreeController(container, {
    id: options.id || "mail",
    label: options.label || "Mail",
    nodes: [],
    state: options.state || {},
    regions: options.regions || DEFAULT_REGIONS,
    onPersist: options.onPersist || null,
  });

  let numbers = new Map();
  let syncByAccount = new Map();
  let progressByAccount = new Map();
  let stopped = false;
  /* The shell defers until the Mail nav is visible. A Contacts-only restore
     must not build this tree during the first paint: the icon kit then
     replaces every row icon on the main thread. */
  let armed = options.defer !== true;
  let generation = 0;
  /* idle, then account.list, then mailbox.list. A change during account.list
     widens this load. A change after mailbox.list was sent waits, and runs
     once this load has painted. A foods change must not cancel the first
     full load and leave the other accounts out of an empty tree. */
  let phase = "idle";
  let flightScope = "";
  let pending = null;
  let heldMailboxes = null;
  const hold = createSyncHold(api);
  let readySettled = false;
  let resolveReady = () => {};
  const ready = new Promise((resolve) => {
    resolveReady = resolve;
  });
  const stops = [];

  function settleReady() {
    if (readySettled) {
      return;
    }
    readySettled = true;
    resolveReady();
  }

  /* Boot timing. The core already times the commands. These lines say when
     the page sent them, when it resumed, and when the tree was drawn. */
  function mark(message) {
    const write = api.log && api.log.client;
    if (typeof write !== "function") {
      return;
    }
    try {
      void Promise.resolve(write.call(api.log, { subsystem: "mail", level: "debug", message })).catch(() => {});
    } catch {
      /* A mark must not change the reload. */
    }
  }

  function nodeMap() {
    const byId = new Map();
    for (const node of tree.model.toArray()) {
      if (node && typeof node.id === "string") {
        byId.set(node.id, node);
      }
    }
    return byId;
  }

  function decorate(node) {
    const next = { ...node };
    next.parentId = parentKey(next);
    next.hasChildren = Boolean(next.hasChildren);
    if (typeof next.order !== "number") {
      next.order = 0;
    }
    if (next.kind === "account") {
      const name = typeof next.label === "string" && next.label !== "" ? next.label : next.id;
      const number = numbers.get(next.id);
      next.label = typeof number === "string" && number !== "" ? `${number} ${name}` : name;
      next.icon = ACCOUNT_ICON;
      next.iconKey = "mail.role.account";
      const prev = tree.getNode(next.id);
      const pending = syncByAccount.get(next.id);
      if (prev && typeof prev.state === "string") {
        next.state = prev.state;
        if (typeof prev.stateIcon === "string") {
          next.stateIcon = prev.stateIcon;
        }
        if (prev.state === "syncing") {
          next.syncTurn = prev.syncTurn;
          next.syncTip = prev.syncTip;
        }
      } else if (pending) {
        next.state = pending.state;
        next.stateIcon = pending.stateIcon;
        next.syncTurn = pending.syncTurn;
        next.syncTip = pending.syncTip;
      }
    } else if (next.kind === "mailbox") {
      next.icon = ROLE_ICONS[next.role] || FOLDER_ICON;
      next.iconKey = roleKey(next.role);
    } else if (next.kind === "smart") {
      const html = typeof next.icon === "string" && next.icon.startsWith("<") ? next.icon : "";
      next.iconHtml = html;
      if (html !== "") {
        next.iconKey = "";
      } else if (typeof next.query === "string" && next.query !== "") {
        next.icon = SEARCH_ICON;
        next.iconKey = "ui.search.glass";
      } else {
        next.icon = ROLE_ICONS[next.role] || FOLDER_ICON;
        next.iconKey = roleKey(next.role);
      }
      if (next.badge === "total") {
        next.unread = typeof next.total === "number" ? next.total : 0;
      } else if (next.badge === "size") {
        next.unread = typeof next.sizeBytes === "number" ? next.sizeBytes : 0;
      }
    }
    if (next.kind === "account" && typeof next.order === "number") {
      next.order += 1000;
    }
    return next;
  }

  function changed(old, node) {
    return (
      old.label !== node.label ||
      old.unread !== node.unread ||
      old.total !== node.total ||
      old.sizeBytes !== node.sizeBytes ||
      old.badge !== node.badge ||
      old.role !== node.role ||
      old.icon !== node.icon ||
      old.iconHtml !== node.iconHtml ||
      old.iconKey !== node.iconKey ||
      old.query !== node.query ||
      old.swatch !== node.swatch ||
      old.state !== node.state ||
      old.stateIcon !== node.stateIcon ||
      old.syncTurn !== node.syncTurn ||
      old.syncTip !== node.syncTip ||
      JSON.stringify(old.marks || []) !== JSON.stringify(node.marks || [])
    );
  }

  function apply(incoming, scopeAccountId) {
    const decorated = [];
    for (const node of incoming) {
      if (node && typeof node.id === "string" && node.id !== "") {
        decorated.push(decorate(node));
      }
    }
    const ids = new Set(decorated.map((node) => node.id));
    const byId = nodeMap();
    const remove = [];
    for (const old of byId.values()) {
      if (ids.has(old.id)) {
        continue;
      }
      if (!scopeAccountId || old.id === scopeAccountId || accountIdOf(old.id, byId) === scopeAccountId) {
        remove.push(old.id);
      }
    }
    let structure = remove.length > 0;
    if (!structure) {
      for (const node of decorated) {
        const old = byId.get(node.id);
        if (
          !old ||
          parentKey(old) !== parentKey(node) ||
          Boolean(old.hasChildren) !== node.hasChildren ||
          (typeof old.order === "number" ? old.order : 0) !== node.order
        ) {
          structure = true;
          break;
        }
      }
    }
    if (structure) {
      tree.model.remove(remove);
      tree.model.patch(decorated);
      tree.render();
      return;
    }
    for (const node of decorated) {
      const old = byId.get(node.id);
      if (old && changed(old, node)) {
        tree.patchNode(node.id, node);
      }
    }
  }

  function scopeOf(accountId) {
    return typeof accountId === "string" && accountId !== "" ? accountId : "";
  }

  /* "" is every account. Two different accounts become a full list. */
  function cover(current, next) {
    if (current === "" || next === "") {
      return "";
    }
    if (current === next) {
      return current;
    }
    return "";
  }

  function reload(accountId) {
    const scope = scopeOf(accountId);
    if (phase === "accounts") {
      flightScope = cover(flightScope, scope);
      return;
    }
    if (phase !== "idle") {
      pending = pending === null ? scope : cover(pending, scope);
      return;
    }
    void runReload(scope);
  }

  async function runReload(scope) {
    const gen = ++generation;
    phase = "accounts";
    flightScope = scope;
    const sent = scope || "all";
    try {
      mark(`reload ${gen} account.list sent ${sent}`);
      const listed = await api.account.list();
      const listedScope = flightScope;
      const listedLabel = listedScope || "all";
      mark(`reload ${gen} account.list returned ${listedLabel}`);
      if (stopped || gen !== generation) {
        mark(`reload ${gen} dropped after account.list`);
        return;
      }
      const nextNumbers = new Map();
      const accounts = listed && Array.isArray(listed.accounts) ? listed.accounts : [];
      for (const account of accounts) {
        if (account && typeof account.id === "string" && typeof account.number === "string") {
          nextNumbers.set(account.id, account.number);
        }
      }
      numbers = nextNumbers;
      phase = "boxes";
      mark(`reload ${gen} mailbox.list sent ${listedLabel}`);
      const result = await api.mailbox.list(listedScope ? { accountId: listedScope } : {});
      mark(`reload ${gen} mailbox.list returned ${listedLabel}`);
      if (stopped || gen !== generation) {
        mark(`reload ${gen} dropped after mailbox.list`);
        return;
      }
      mark(`reload ${gen} smartfolder.list sent`);
      const smart = api.smartfolder && typeof api.smartfolder.list === "function"
        ? await api.smartfolder.list()
        : { nodes: [] };
      mark(`reload ${gen} smartfolder.list returned`);
      if (stopped || gen !== generation) {
        mark(`reload ${gen} dropped after smartfolder.list`);
        return;
      }
      const boxes = result && Array.isArray(result.nodes) ? result.nodes : [];
      const folders = smart && Array.isArray(smart.nodes) ? smart.nodes : [];
      const nodes = folders.concat(boxes);
      mark(`reload ${gen} render started ${nodes.length}`);
      apply(nodes, listedScope);
      mark(`reload ${gen} render finished ${nodes.length}`);
    } catch (err) {
      if (stopped || gen !== generation) {
        return;
      }
      const code = err && typeof err.code === "string" && err.code !== "" ? err.code : "error";
      try {
        await api.log.client({ subsystem: "mail", level: "warn", message: `mailbox tree failed: ${code}` });
      } catch {
        /* Stopping can reject the log command. The tree stays as it was. */
      }
    } finally {
      const follow = !stopped && gen === generation ? pending : null;
      pending = null;
      phase = "idle";
      if (follow !== null) {
        await runReload(follow);
        return;
      }
      /* Stop bumps generation. This load settles the first paint when it is
         still the latest, including a failed list. */
      if (!stopped && gen === generation) {
        mark(`reload ${gen} ready`);
        settleReady();
      }
    }
  }

  function onMailboxes(payload) {
    if (!armed) {
      return;
    }
    const accountId = payload && typeof payload.accountId === "string" ? payload.accountId : "";
    const scope = scopeOf(accountId);
    mark(`mailboxes changed ${accountId || "all"}`);
    heldMailboxes = heldMailboxes === null ? scope : cover(heldMailboxes, scope);
    hold.request(() => {
      const next = heldMailboxes;
      heldMailboxes = null;
      if (next !== null) {
        reload(next);
      }
    });
  }

  function fractionTurn(progress) {
    if (!progress || !Number.isFinite(progress.done)) {
      return null;
    }
    if (!Number.isFinite(progress.total) || progress.total <= 0) {
      return null;
    }
    const raw = (progress.done / progress.total) * 100;
    if (!Number.isFinite(raw)) {
      return null;
    }
    return Math.max(0, Math.min(100, raw));
  }

  function tipFor(turn) {
    if (turn === null) {
      return "Syncing";
    }
    return `${Math.round(turn)}%`;
  }

  function remember(accountId) {
    const current = syncByAccount.get(accountId);
    if (!current || current.state !== "syncing") {
      return;
    }
    const progress = progressByAccount.get(accountId);
    syncByAccount.set(accountId, {
      state: "syncing",
      stateIcon: "",
      syncTurn: progress ? progress.turn : null,
      syncTip: progress ? progress.shown : "Syncing",
    });
  }

  function noteProgress(accountId, progress) {
    const turn = fractionTurn(progress);
    const tip = tipFor(turn);
    const now = Date.now();
    const prev = progressByAccount.get(accountId);
    const shown = prev ? prev.shown : "";
    const tipAt = prev ? prev.tipAt : 0;
    const percent = turn === null ? null : Math.round(turn);
    const becameKnown = shown === "Syncing" && tip !== "Syncing";
    const due =
      tip !== shown &&
      (tipAt === 0 || becameKnown || percent === 100 || now - tipAt >= TIP_PERIOD_MS);
    progressByAccount.set(accountId, {
      turn,
      shown: due ? tip : shown || tip,
      tipAt: due ? now : tipAt,
    });
    remember(accountId);
  }

  function paintProgress(accountId) {
    if (!tree.getNode(accountId) || tree.getNode(accountId).state !== "syncing") {
      return;
    }
    const progress = progressByAccount.get(accountId);
    if (!progress) {
      return;
    }
    tree.patchNode(accountId, {
      id: accountId,
      state: "syncing",
      stateIcon: "",
      syncTurn: progress.turn,
      syncTip: progress.shown,
    });
  }

  function onSync(payload) {
    const accountId = payload && typeof payload.accountId === "string" ? payload.accountId : "";
    if (!accountId) {
      return;
    }
    const state = payload && typeof payload.state === "string" ? payload.state : "idle";
    const prev = syncByAccount.get(accountId);
    if (state === "syncing") {
      if (!prev || prev.state !== "syncing") {
        progressByAccount.delete(accountId);
      }
    } else {
      progressByAccount.delete(accountId);
    }
    const mapped = mapSyncState(state);
    syncByAccount.set(accountId, {
      state: mapped.state,
      stateIcon: mapped.stateIcon,
      syncTurn: null,
      syncTip: state === "syncing" ? "Syncing" : "",
    });
    remember(accountId);
    const view = syncByAccount.get(accountId);
    if (!tree.getNode(accountId)) {
      return;
    }
    tree.patchNode(accountId, { id: accountId, ...view });
  }

  function onActivity(payload) {
    const activity = payload && payload.activity;
    if (!activity || typeof activity.accountId !== "string" || activity.accountId === "") {
      return;
    }
    if (typeof activity.kind !== "string" || !activity.kind.startsWith("sync.")) {
      return;
    }
    const state = activity.state;
    if (state !== "running" && state !== "queued" && state !== "done" && state !== "failed" && state !== "cancelled") {
      return;
    }
    noteProgress(activity.accountId, activity.progress);
    paintProgress(activity.accountId);
  }

  stops.push(api.on("mail.mailboxes_changed", onMailboxes));
  stops.push(api.on("mail.messages_changed", onMailboxes));
  stops.push(api.on("sync.state", onSync));
  stops.push(api.on("activity.changed", onActivity));
  stops.push(api.on("accounts.changed", () => {
    if (!armed) {
      return;
    }
    reload();
  }));
  if (armed) {
    reload();
  }

  return {
    tree,
    reload,
    start() {
      if (!armed) {
        armed = true;
        reload();
      }
      return ready;
    },
    ready,
    stop() {
      stopped = true;
      generation += 1;
      settleReady();
      hold.stop();
      heldMailboxes = null;
      while (stops.length > 0) {
        const stop = stops.pop();
        stop();
      }
      tree.destroy();
    },
  };
}
