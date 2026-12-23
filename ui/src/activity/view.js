import {
  accountFace,
  activityMatches,
  formatEta,
  kindFace,
  listedActivity,
  localClock,
  preferActivity,
  progressText,
  stateLabel,
  syncSnapshot,
} from "./format.js";
import { iconCell, includesText, mountListPane, progressBar, textCell } from "./list-pane.js";
import { hasMarks, marksOf, toggleMark } from "../common/marks.js";

function text(el, value) {
  el.textContent = value == null ? "" : String(value);
}

function idOrder(left, right) {
  if (left.id < right.id) return -1;
  if (left.id > right.id) return 1;
  return 0;
}

/* Roots in id order, then each parent's children, also in id order. */
export function layoutActivities(records) {
  const ids = new Set(records.keys());
  const kids = new Map();
  const roots = [];
  for (const activity of records.values()) {
    const parent = typeof activity.parentId === "string" && ids.has(activity.parentId) ? activity.parentId : null;
    if (!parent) {
      roots.push(activity);
      continue;
    }
    if (!kids.has(parent)) {
      kids.set(parent, []);
    }
    kids.get(parent).push(activity);
  }
  roots.sort(idOrder);
  const out = [];
  function walk(activity) {
    out.push(activity);
    const nested = kids.get(activity.id);
    if (!nested) {
      return;
    }
    nested.sort(idOrder);
    for (const child of nested) {
      walk(child);
    }
  }
  for (const root of roots) {
    walk(root);
  }
  return out;
}

export function createActivityView(pane, api, options) {
  const opts = options || {};
  let timeZone = opts.timeZone || "America/Vancouver";
  let history = opts.history === true;
  let accounts = Array.isArray(opts.accounts) ? opts.accounts : [];
  const records = new Map();
  const open = new Set();
  const pending = [];
  let generation = 0;
  let loading = false;
  let ready = Promise.resolve();
  let loaded = false;
  let stopped = false;
  let live = true;
  let dirty = false;
  let paintJob = null;
  let kindPick = null;
  let accountPick = null;
  let kindKey = null;
  let accountKey = null;
  let query = "";
  let markPressed = [];
  let tableReady = Promise.resolve();

  const list = mountListPane(pane, {
    noun: "activity",
    label: "Activity navigation",
    tableId: "activity",
    chooserLabel: "Activity columns",
    tableHidden: opts.tableHidden,
    saveTableHidden: opts.saveTableHidden,
    tableWidths: opts.tableWidths,
    saveTableWidths: opts.saveTableWidths,
    tableOrder: opts.tableOrder,
    saveTableOrder: opts.saveTableOrder,
    onRefresh: () => {
      void reload();
    },
    rowData(id) {
      const activity = records.get(id);
      return activity ? { id, marks: marksOf(activity) } : null;
    },
    actions(data) {
      const activity = records.get(data.id);
      const canCancel = activity && activity.cancellable === true && (activity.state === "running" || activity.state === "queued");
      const canDismiss = activity && activity.state === "failed" && activity.dismissed !== true;
      return [
        {
          id: "cancel",
          label: "Cancel",
          icon: "row.cancel",
          enabled: canCancel === true,
          onClick() {
            if (canCancel) {
              api.activity.cancel(activity.id).catch((err) => fail(err));
            }
          },
        },
        {
          id: "dismiss",
          label: "Dismiss",
          icon: "row.dismiss",
          enabled: canDismiss === true,
          onClick() {
            if (canDismiss) {
              api.activity.dismiss(activity.id).then((result) => {
                if (result && result.id) {
                  accept(result);
                }
              }).catch((err) => fail(err));
            }
          },
        },
        {
          id: "reload",
          label: "Reload",
          icon: "row.reload",
          enabled: true,
          onClick() {
            void reload();
          },
        },
      ];
    },
    onMark(data, name, on) {
      void setMark(data.id, name, on);
    },
  });

  const menus = [];
  const chromeNodes = [];

  function closeMenus() {
    for (const menu of menus) {
      menu.panel.hidden = true;
      menu.button.setAttribute("aria-expanded", "false");
    }
  }

  function addMenu(align) {
    const wrap = document.createElement("div");
    wrap.className = "log-menu";
    const button = document.createElement("button");
    button.type = "button";
    button.className = "log-menu-button";
    button.setAttribute("aria-haspopup", "true");
    button.setAttribute("aria-expanded", "false");
    const panel = document.createElement("div");
    panel.className = "log-menu-panel";
    panel.hidden = true;
    if (align === "end") {
      panel.dataset.align = "end";
    }
    button.addEventListener("click", (event) => {
      event.stopPropagation();
      const next = panel.hidden;
      closeMenus();
      if (next) {
        panel.hidden = false;
        button.setAttribute("aria-expanded", "true");
      }
    });
    wrap.append(button, panel);
    menus.push({ button, panel });
    chromeNodes.push(wrap);
    return { root: wrap, button, panel };
  }

  function checkRow(labelText, onChange) {
    const label = document.createElement("label");
    label.className = "log-check";
    const box = document.createElement("input");
    box.type = "checkbox";
    box.addEventListener("change", () => onChange(box));
    label.append(box, document.createTextNode(` ${labelText}`));
    return { label, box };
  }

  function rule() {
    const line = document.createElement("div");
    line.className = "log-menu-rule";
    return line;
  }

  function menuAction(labelText, onClick) {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "log-menu-action";
    text(button, labelText);
    button.addEventListener("click", () => {
      closeMenus();
      onClick();
    });
    return button;
  }

  const kindMenu = addMenu();
  kindMenu.button.setAttribute("aria-label", "Action");
  text(kindMenu.button, "All actions");
  const kindAll = checkRow("All", (box) => {
    kindPick = box.checked ? null : [];
    paint();
  });
  const kindNone = checkRow("None", (box) => {
    kindPick = box.checked ? [] : null;
    paint();
  });
  const kindItems = document.createElement("div");
  kindMenu.panel.append(kindAll.label, kindNone.label, rule(), kindItems);

  const accountMenu = addMenu();
  accountMenu.button.setAttribute("aria-label", "Account");
  text(accountMenu.button, "All accounts");
  const accountAll = checkRow("All", (box) => {
    accountPick = box.checked ? null : [];
    paint();
  });
  const accountNone = checkRow("None", (box) => {
    accountPick = box.checked ? [] : null;
    paint();
  });
  const accountItems = document.createElement("div");
  accountMenu.panel.append(accountAll.label, accountNone.label, rule(), accountItems);

  const spacer = document.createElement("div");
  spacer.className = "log-bar-spacer";
  chromeNodes.push(spacer);

  const optionsMenu = addMenu("end");
  optionsMenu.button.setAttribute("aria-label", "Activity options");
  text(optionsMenu.button, "Options");
  const historyLabel = document.createElement("label");
  historyLabel.className = "log-check activity-history";
  const historyBox = document.createElement("input");
  historyBox.type = "checkbox";
  historyBox.checked = history;
  historyLabel.append(historyBox, document.createTextNode(" Show history"));
  const stopAll = menuAction("Stop all", () => {
    for (const id of cancellableIds()) {
      api.activity.cancel(id).catch((err) => fail(err));
    }
  });
  const clearAll = menuAction("Clear all", () => {
    const ids = failedIds();
    const hideHistory = history === true;
    Promise.all(ids.map((id) => api.activity.dismiss(id).then((result) => {
      if (result && result.id) {
        accept(result);
      }
    }))).then(() => {
      if (!hideHistory || !history) {
        return undefined;
      }
      history = false;
      historyBox.checked = false;
      if (typeof opts.onHistory === "function") {
        opts.onHistory(false);
      }
      return reload();
    }).catch((err) => fail(err));
  });
  optionsMenu.panel.append(historyLabel, rule(), stopAll, clearAll);
  stopAll.disabled = true;
  clearAll.disabled = true;

  const shared = opts.optionsbar instanceof Element;
  if (shared) {
    for (const el of chromeNodes) {
      el.hidden = true;
    }
    opts.optionsbar.append(...chromeNodes);
  } else {
    const bar = document.createElement("div");
    bar.className = "button-bar activity-bar";
    bar.setAttribute("role", "toolbar");
    bar.setAttribute("aria-label", "Activity");
    bar.append(...chromeNodes);
    list.root.insertBefore(bar, list.host);
  }

  function onPointerDown(event) {
    const target = event.target;
    if (target instanceof Element && target.closest(".log-menu")) {
      return;
    }
    closeMenus();
  }

  function onEscape(event) {
    if (event.key === "Escape") {
      closeMenus();
    }
  }

  const listenRoot = opts.root instanceof EventTarget ? opts.root : null;
  if (listenRoot) {
    listenRoot.addEventListener("pointerdown", onPointerDown);
    listenRoot.addEventListener("keydown", onEscape);
  }

  function setShown(shown) {
    if (!shared) {
      return;
    }
    for (const el of chromeNodes) {
      el.hidden = shown !== true;
    }
    if (shown !== true) {
      closeMenus();
    }
  }

  function report() {
    if (stopped || typeof opts.onSync !== "function") {
      return;
    }
    opts.onSync(syncSnapshot(records.values()));
  }

  function filterVisible(activity) {
    return activityMatches(activity, kindPick, accountPick);
  }

  function depthOf(activity) {
    let depth = 0;
    let parentId = activity.parentId;
    const seen = new Set();
    while (typeof parentId === "string" && records.has(parentId) && !seen.has(parentId)) {
      seen.add(parentId);
      const parent = records.get(parentId);
      if (filterVisible(parent)) {
        depth += 1;
      }
      parentId = parent.parentId;
    }
    return depth;
  }

  function rowShown(activity) {
    if (!filterVisible(activity)) {
      return false;
    }
    let parentId = activity.parentId;
    const seen = new Set();
    while (typeof parentId === "string" && records.has(parentId) && !seen.has(parentId)) {
      seen.add(parentId);
      const parent = records.get(parentId);
      if (filterVisible(parent) && !open.has(parentId)) {
        return false;
      }
      parentId = parent.parentId;
    }
    return true;
  }

  function hasChildren(id) {
    for (const activity of records.values()) {
      if (activity.parentId === id) {
        return true;
      }
    }
    return false;
  }

  function visibleChildren(id, seen) {
    if (seen.has(id)) {
      return false;
    }
    seen.add(id);
    for (const activity of records.values()) {
      if (activity.parentId !== id) {
        continue;
      }
      if (filterVisible(activity) || visibleChildren(activity.id, seen)) {
        return true;
      }
    }
    return false;
  }

  function cancellableIds() {
    const ids = [];
    for (const activity of records.values()) {
      if (activity.cancellable === true && (activity.state === "running" || activity.state === "queued")) {
        ids.push(activity.id);
      }
    }
    return ids;
  }

  function failedIds() {
    const ids = [];
    for (const activity of records.values()) {
      if (activity.state === "failed" && activity.dismissed !== true) {
        ids.push(activity.id);
      }
    }
    return ids;
  }

  function clearable() {
    if (failedIds().length > 0) {
      return true;
    }
    if (history !== true) {
      return false;
    }
    for (const activity of records.values()) {
      if (activity.state === "done" || activity.state === "cancelled" || activity.state === "failed") {
        return true;
      }
    }
    return false;
  }

  function accountKeyOf(activity) {
    return typeof activity.accountId === "string" ? activity.accountId : "";
  }

  function accountLabel(key) {
    const face = accountFace(key, accounts);
    return `${face.number} ${face.name}`;
  }

  function progressPct(activity) {
    const progress = activity && activity.progress;
    if (!progress || !Number.isFinite(progress.done)) {
      return null;
    }
    const finished = activity.state === "done" || activity.state === "failed" || activity.state === "cancelled";
    if (Number.isFinite(progress.total) && progress.total > 0) {
      if (finished) {
        return 100;
      }
      return Math.max(0, Math.min(100, (progress.done / progress.total) * 100));
    }
    return finished ? 100 : null;
  }

  function haystack(activity) {
    const kind = kindFace(activity.kind);
    const face = accountFace(activity.accountId, accounts);
    return [kind.label, face.number, face.name, activity.title, activity.detail, activity.error, progressText(activity.progress), stateLabel(activity.state)].join(" ");
  }

  function tableRows() {
    return layoutActivities(records).filter((activity) => rowShown(activity)).map((activity) => {
      const kind = kindFace(activity.kind);
      const face = accountFace(activity.accountId, accounts);
      return {
        id: activity.id,
        started: localClock(activity.startedMs, timeZone),
        kind: kind.label,
        kindIcon: kind.icon,
        account: `${face.number} ${face.name}`,
        accountNum: face.number,
        accountName: face.name,
        accountIcon: face.icon,
        title: activity.title || "",
        detail: activity.detail || "",
        error: activity.error || "",
        count: progressText(activity.progress),
        progress: progressPct(activity),
        eta: formatEta(activity.etaMs),
        state: stateLabel(activity.state),
        stateKey: activity.state || "unknown",
        depth: depthOf(activity),
        nested: visibleChildren(activity.id, new Set()),
        opened: open.has(activity.id),
        marks: marksOf(activity),
        hay: haystack(activity),
      };
    });
  }

  function applyFilter() {
    list.setFilter((row) => {
      if (!includesText(row.hay, query)) {
        return false;
      }
      return hasMarks(row, markPressed);
    });
  }

  function paintFilters() {
    const kinds = [];
    for (const activity of records.values()) {
      const kind = typeof activity.kind === "string" ? activity.kind : "";
      if (!kinds.includes(kind)) {
        kinds.push(kind);
      }
    }
    kinds.sort((a, b) => kindFace(a).label.localeCompare(kindFace(b).label, "en"));
    if (Array.isArray(kindPick)) {
      const kept = kindPick.filter((kind) => kinds.includes(kind));
      if (kept.length !== kindPick.length) {
        kindPick = kept.length === kinds.length ? null : kept;
      }
    }
    const nextKindKey = kinds.join("\0");
    if (nextKindKey !== kindKey) {
      kindKey = nextKindKey;
      kindItems.replaceChildren();
      for (const kind of kinds) {
        const row = checkRow(kindFace(kind).label, () => {
          const boxes = [...kindItems.querySelectorAll("input")];
          const checked = boxes.filter((item) => item.checked).map((item) => item.value);
          kindPick = checked.length === boxes.length ? null : checked;
          paint();
        });
        row.box.value = kind;
        kindItems.append(row.label);
      }
    }
    for (const box of kindItems.querySelectorAll("input")) {
      box.checked = kindPick === null || kindPick.includes(box.value);
    }
    kindAll.box.checked = kindPick === null;
    kindNone.box.checked = Array.isArray(kindPick) && kindPick.length === 0;
    text(kindMenu.button, kindSummary());

    const keys = [];
    for (const activity of records.values()) {
      const key = accountKeyOf(activity);
      if (!keys.includes(key)) {
        keys.push(key);
      }
    }
    keys.sort((a, b) => accountLabel(a).localeCompare(accountLabel(b), "en"));
    if (Array.isArray(accountPick)) {
      const kept = accountPick.filter((key) => keys.includes(key));
      if (kept.length !== accountPick.length) {
        accountPick = kept.length === keys.length ? null : kept;
      }
    }
    const nextAccountKey = keys.join("\0");
    if (nextAccountKey !== accountKey) {
      accountKey = nextAccountKey;
      accountItems.replaceChildren();
      for (const key of keys) {
        const row = checkRow(accountLabel(key), () => {
          const boxes = [...accountItems.querySelectorAll("input")];
          const checked = boxes.filter((item) => item.checked).map((item) => item.value);
          accountPick = checked.length === boxes.length ? null : checked;
          paint();
        });
        row.box.value = key;
        accountItems.append(row.label);
      }
    }
    for (const box of accountItems.querySelectorAll("input")) {
      box.checked = accountPick === null || accountPick.includes(box.value);
    }
    accountAll.box.checked = accountPick === null;
    accountNone.box.checked = Array.isArray(accountPick) && accountPick.length === 0;
    text(accountMenu.button, accountSummary());

    stopAll.disabled = cancellableIds().length === 0;
    clearAll.disabled = !clearable();
  }

  function kindSummary() {
    if (kindPick === null) {
      return "All actions";
    }
    if (kindPick.length === 0) {
      return "No actions";
    }
    if (kindPick.length === 1) {
      return kindFace(kindPick[0]).label;
    }
    return `${kindPick.length} actions`;
  }

  function accountSummary() {
    if (accountPick === null) {
      return "All accounts";
    }
    if (accountPick.length === 0) {
      return "No accounts";
    }
    if (accountPick.length === 1) {
      return accountLabel(accountPick[0]);
    }
    return `${accountPick.length} accounts`;
  }

  function paint() {
    paintFilters();
    if (!live) {
      dirty = true;
      return tableReady;
    }
    if (!paintJob) {
      paintJob = Promise.resolve().then(() => {
        paintJob = null;
        if (!live) {
          dirty = true;
          return;
        }
        dirty = false;
        const rows = tableRows();
        return Promise.resolve(list.setData(rows)).then(() => {
          applyFilter();
        });
      });
      tableReady = tableReady.then(() => paintJob);
    }
    return tableReady;
  }

  function accept(activity) {
    if (!activity || typeof activity.id !== "string") {
      return;
    }
    if (loading) {
      pending.push(activity);
      return;
    }
    const chosen = preferActivity(records.get(activity.id), activity);
    if (!listedActivity(chosen, history)) {
      records.delete(activity.id);
    } else {
      records.set(activity.id, chosen);
    }
    paint();
    report();
  }

  function drain() {
    loading = false;
    let activity = pending.shift();
    while (activity) {
      accept(activity);
      activity = pending.shift();
    }
  }

  function fail(err) {
    if (stopped || typeof opts.onError !== "function") {
      return;
    }
    const message = err instanceof Error ? err.message : String(err);
    opts.onError(message);
  }

  async function setMark(id, name, on) {
    const activity = records.get(id);
    if (!activity) {
      return;
    }
    const next = on ? [...new Set([...marksOf(activity), name])] : marksOf(activity).filter((item) => item !== name);
    activity.marks = next;
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({ kind: "activity", id, mark: name, on });
        if (reply && Array.isArray(reply.marks)) {
          activity.marks = marksOf(reply);
        }
      } catch {
        activity.marks = toggleMark(next, name);
      }
    }
    paint();
  }

  function reload() {
    const ticket = ++generation;
    const includeHistory = history;
    loading = true;
    loaded = true;
    ready = api.activity.list({ includeHistory }).then((result) => {
      if (stopped || ticket !== generation) {
        return;
      }
      const rows = result && Array.isArray(result.activities) ? result.activities : [];
      records.clear();
      for (const activity of rows) {
        if (activity && typeof activity.id === "string" && listedActivity(activity, includeHistory)) {
          records.set(activity.id, activity);
        }
      }
      drain();
      paint();
      report();
    }).catch((err) => {
      if (!stopped && ticket === generation) {
        drain();
        fail(err);
      }
    });
    return ready;
  }

  historyBox.addEventListener("change", () => {
    history = historyBox.checked;
    if (typeof opts.onHistory === "function") {
      opts.onHistory(history);
    }
    reload();
  });

  const unsubscribe = api.on("activity.changed", (payload) => {
    const activity = payload && payload.activity ? payload.activity : payload;
    accept(activity);
  });

  tableReady = list.build({
    columns: [
      {
        title: "Started",
        field: "started",
        width: 110,
        formatter: (cell) => textCell(cell.getValue()),
      },
      {
        title: "Action icon",
        field: "kindIcon",
        width: 56,
        headerSort: false,
        formatter: (cell) => iconCell(cell.getValue()),
      },
      {
        title: "Action",
        field: "kind",
        width: 120,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-kind-label";
          return span;
        },
      },
      {
        title: "Account",
        field: "accountNum",
        width: 72,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-account-num";
          return span;
        },
      },
      {
        title: "Account icon",
        field: "accountIcon",
        width: 56,
        headerSort: false,
        formatter: (cell) => {
          const icon = iconCell(cell.getValue());
          icon.classList.add("activity-account-icon");
          return icon;
        },
      },
      {
        title: "Account name",
        field: "accountName",
        width: 120,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-account-name";
          return span;
        },
      },
      {
        title: "Title",
        field: "title",
        widthGrow: 1,
        formatter: (cell) => {
          const row = cell.getRow().getData();
          const wrap = document.createElement("div");
          wrap.className = "activity-title";
          wrap.style.paddingLeft = `${(row.depth || 0) * 1.1}rem`;
          if (row.nested) {
            const fold = document.createElement("button");
            fold.type = "button";
            fold.className = "activity-fold";
            fold.textContent = row.opened ? "▾" : "▸";
            fold.setAttribute("aria-expanded", row.opened ? "true" : "false");
            fold.setAttribute("aria-label", `${row.opened ? "Hide" : "Show"} ${row.title || "activity"}`);
            fold.addEventListener("click", (event) => {
              event.stopPropagation();
              if (open.has(row.id)) {
                open.delete(row.id);
              } else {
                open.add(row.id);
              }
              paint();
            });
            wrap.append(fold);
          }
          const titleText = document.createElement("span");
          titleText.className = "activity-title-text";
          titleText.textContent = row.title || "";
          wrap.append(titleText);
          return wrap;
        },
      },
      {
        title: "Detail",
        field: "detail",
        width: 140,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-detail";
          return span;
        },
      },
      {
        title: "Error",
        field: "error",
        width: 140,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-error";
          return span;
        },
      },
      {
        title: "Progress",
        field: "progress",
        width: 100,
        formatter: (cell) => progressBar(cell.getValue()),
      },
      {
        title: "Count",
        field: "count",
        width: 80,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          span.className = "activity-progress-text";
          return span;
        },
      },
      {
        title: "ETA",
        field: "eta",
        width: 80,
        formatter: (cell) => textCell(cell.getValue()),
      },
      {
        title: "State",
        field: "state",
        width: 100,
        formatter: (cell) => {
          const row = cell.getRow().getData();
          const span = document.createElement("span");
          span.className = `activity-state activity-state-${row.stateKey || "unknown"}`;
          span.dataset.field = "state";
          span.textContent = row.state || "";
          return span;
        },
      },
    ],
    data: [],
    rowId: "id",
    placeholder: "No activity.",
  });

  if (opts.defer !== true) {
    reload();
  }

  return {
    start() {
      if (!loaded) {
        return reload();
      }
      return ready;
    },
    ready() {
      return ready.then(() => tableReady);
    },
    setAccounts(list) {
      accounts = Array.isArray(list) ? list : [];
      accountKey = null;
      paint();
    },
    setTimeZone(zone) {
      timeZone = zone || "America/Vancouver";
      paint();
    },
    setQuery(next) {
      query = typeof next === "string" ? next : "";
      applyFilter();
    },
    setMarks(pressed) {
      markPressed = Array.isArray(pressed) ? pressed : [];
      applyFilter();
    },
    expandAll() {
      for (const activity of records.values()) {
        if (hasChildren(activity.id)) {
          open.add(activity.id);
        }
      }
      paint();
    },
    collapseAll() {
      open.clear();
      paint();
    },
    setZoom(width, font) {
      list.setScale(width, font);
    },
    setShown,
    setLive(on) {
      live = on === true;
      if (live && dirty) {
        return paint();
      }
      return tableReady;
    },
    reload,
    destroy() {
      stopped = true;
      generation += 1;
      if (typeof unsubscribe === "function") {
        unsubscribe();
      }
      if (listenRoot) {
        listenRoot.removeEventListener("pointerdown", onPointerDown);
        listenRoot.removeEventListener("keydown", onEscape);
      }
      for (const el of chromeNodes) {
        el.remove();
      }
      records.clear();
      list.destroy();
    },
  };
}
