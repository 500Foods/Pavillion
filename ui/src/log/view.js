import { LOG_LEVELS, SESSIONS, VIEW_LEVEL_NAMES, levelsAtOrAbove, lineVisible, normalizeFilter, queryArgs } from "./filter.js";
import { fromLocalInput, inRange, normalizeRange, rangeBounds, rangeWidened, toLocalInput } from "./range.js";
import { iconClass } from "../common/icons/registry.js";
import { postStatus } from "../common/status.js";
import { formatInstant } from "../formats.js";
import { localStamp, screenLine } from "./format.js";
import { includesText, mountListPane, textCell } from "../activity/list-pane.js";
import { hasMarks, marksOf, toggleMark } from "../common/marks.js";

/* One log.query page of history (H-4). Save uses the core's page cap. */
export const HISTORY_PAGE = 2000;
const EXPORT_PAGE = 10000;

function messageOf(err) {
  if (err instanceof Error) {
    return err.message;
  }
  return String(err);
}

function orderedLines(lines, sinceSeq) {
  const fresh = [];
  for (const line of lines) {
    if (!line || typeof line.seq !== "number" || !Number.isFinite(line.seq) || line.seq <= sinceSeq) {
      continue;
    }
    fresh.push(line);
  }
  fresh.sort((a, b) => a.seq - b.seq);
  return fresh;
}

export function createLogView(parent, api, options = {}) {
  let timeZone = options.timeZone || "America/Vancouver";
  let zoom = Number.isFinite(options.zoom) ? options.zoom : 1;
  let filter = normalizeFilter(options.filter);
  let generation = 0;
  let unsubscribe = null;
  let lastSeq = 0;
  let loaded = [];
  let isOpen = false;
  let subsystemKey = null;
  let session = filter.session;
  let currentSession = null;
  const sessionStarts = new Map();
  const sessionOf = (line) => (Number.isInteger(line.session) ? line.session : currentSession);
  const sessionLabel = (id) => {
    const started = sessionStarts.get(id);
    if (!Number.isFinite(started)) {
      return `Session ${id}`;
    }
    const when = formatInstant(started, "datetime", { zone: timeZone });
    const stamp = when === "" ? "" : ` · started ${when}`;
    return `Session ${id}${stamp}${id === currentSession ? " (this run)" : ""}`;
  };
  let exhausted = false;
  let olderPending = null;
  let query = filter.text;
  let markPressed = [];
  let tableReady = Promise.resolve();
  const bySeq = new Map();

  const menus = [];

  function closeMenus() {
    for (const menu of menus) {
      menu.panel.hidden = true;
      menu.button.setAttribute("aria-expanded", "false");
    }
  }

  function addMenu(align) {
    const root = document.createElement("div");
    root.className = "log-menu";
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
      const open = panel.hidden;
      closeMenus();
      if (open) {
        panel.hidden = false;
        button.setAttribute("aria-expanded", "true");
      }
    });
    root.append(button, panel);
    menus.push({ button, panel });
    return { root, button, panel };
  }

  function checkRow(text, onChange) {
    const label = document.createElement("label");
    label.className = "log-check";
    const box = document.createElement("input");
    box.type = "checkbox";
    box.addEventListener("change", () => onChange(box));
    label.append(box, document.createTextNode(` ${text}`));
    return { label, box };
  }

  function rule() {
    const line = document.createElement("div");
    line.className = "log-menu-rule";
    return line;
  }

  const severity = addMenu();
  severity.button.setAttribute("aria-label", "Severity");
  const severityAll = checkRow("All", (box) => {
    filter.levels = box.checked ? LOG_LEVELS.slice() : [];
    commit(true);
  });
  const severityNone = checkRow("None", (box) => {
    filter.levels = box.checked ? [] : LOG_LEVELS.slice();
    commit(true);
  });
  const severityBoxes = [];
  const severityItems = document.createElement("div");
  for (const name of LOG_LEVELS) {
    const row = checkRow(name, () => {
      filter.levels = severityBoxes.filter((item) => item.checked).map((item) => item.value);
      commit(true);
    });
    row.box.value = name;
    severityBoxes.push(row.box);
    severityItems.append(row.label);
  }
  severity.panel.append(severityAll.label, severityNone.label, rule(), severityItems);

  const subsystem = addMenu();
  subsystem.button.setAttribute("aria-label", "Subsystem");
  const subsystemAll = checkRow("All", (box) => {
    filter.subsystems = box.checked ? null : [];
    commit(true);
  });
  const subsystemNone = checkRow("None", (box) => {
    filter.subsystems = box.checked ? [] : null;
    commit(true);
  });
  const subsystemItems = document.createElement("div");
  subsystem.panel.append(subsystemAll.label, subsystemNone.label, rule(), subsystemItems);

  const RANGE_LABELS = { "1h": "1 h", "3h": "3 h", "6h": "6 h", "12h": "12 h", "24h": "24 h", "7d": "7 d", all: "All", custom: "Custom" };
  const rangeSelect = document.createElement("select");
  rangeSelect.className = "log-range";
  rangeSelect.setAttribute("aria-label", "Time range");
  for (const value of ["1h", "3h", "6h", "12h", "24h", "7d", "all", "custom"]) {
    const option = document.createElement("option");
    option.value = value;
    option.textContent = RANGE_LABELS[value];
    rangeSelect.append(option);
  }
  const custom = document.createElement("span");
  custom.className = "log-range-custom";
  const sinceInput = document.createElement("input");
  sinceInput.type = "datetime-local";
  sinceInput.setAttribute("aria-label", "From");
  const untilInput = document.createElement("input");
  untilInput.type = "datetime-local";
  untilInput.setAttribute("aria-label", "To");
  custom.append(sinceInput, untilInput);

  function paintRange() {
    const range = normalizeRange(filter.range);
    rangeSelect.value = typeof range === "string" ? range : "custom";
    custom.hidden = typeof range === "string";
    if (typeof range !== "string") {
      sinceInput.value = toLocalInput(range.since);
      untilInput.value = toLocalInput(range.until);
    }
  }

  function setRange(next) {
    const prev = filter.range;
    filter.range = normalizeRange(next);
    commit(false);
    paintRange();
    if (!isOpen) {
      return;
    }
    const widened = rangeWidened(prev, filter.range);
    open().then(() => (widened ? loadOlder() : undefined)).catch((err) => report(err));
  }

  rangeSelect.addEventListener("change", () => {
    if (rangeSelect.value !== "custom") {
      setRange(rangeSelect.value);
      return;
    }
    const bounds = currentBounds();
    custom.hidden = false;
    sinceInput.value = toLocalInput(bounds.since !== undefined ? bounds.since : Date.now() - 12 * 3600 * 1000);
    untilInput.value = "";
    setRange({ since: fromLocalInput(sinceInput.value) });
  });
  for (const input of [sinceInput, untilInput]) {
    input.addEventListener("change", () => {
      const since = fromLocalInput(sinceInput.value);
      const until = fromLocalInput(untilInput.value);
      const next = {};
      if (since !== null) {
        next.since = since;
      }
      if (until !== null) {
        next.until = until;
      }
      setRange(Object.keys(next).length > 0 ? next : "all");
    });
  }

  const sessionSelect = document.createElement("select");
  sessionSelect.className = "log-session";
  sessionSelect.setAttribute("aria-label", "Session");
  for (const item of SESSIONS) {
    const option = document.createElement("option");
    option.value = item.value;
    option.textContent = item.label;
    sessionSelect.append(option);
  }
  sessionSelect.value = session;
  sessionSelect.addEventListener("change", () => {
    session = sessionSelect.value;
    filter.session = session;
    commit(false);
    if (isOpen) {
      open().catch((err) => report(err));
    }
  });

  const follow = checkRow("Follow", (box) => {
    filter.follow = box.checked;
    commit(false);
    if (filter.follow) {
      scrollToEnd();
    }
  });
  const followBox = follow.box;
  followBox.checked = filter.follow;
  const wrapRow = checkRow("Wrap", (box) => {
    filter.wrap = box.checked;
    parent.classList.toggle("pav-log-wrap", filter.wrap);
    commit(false);
  });
  wrapRow.box.checked = filter.wrap;
  const levelField = document.createElement("label");
  levelField.className = "log-field";
  levelField.append(document.createTextNode("Default level"));
  const levelSelect = document.createElement("select");
  levelSelect.setAttribute("aria-label", "Default level");
  for (const name of VIEW_LEVEL_NAMES) {
    const option = document.createElement("option");
    option.value = name;
    option.textContent = name;
    levelSelect.append(option);
  }
  levelSelect.value = VIEW_LEVEL_NAMES.includes(options.logLevel) ? options.logLevel : "info";
  levelSelect.addEventListener("change", () => {
    filter.levels = levelsAtOrAbove(levelSelect.value);
    commit(true);
    if (typeof options.onLogLevel === "function") {
      Promise.resolve(options.onLogLevel(levelSelect.value)).catch((err) => report(err));
    }
  });
  levelField.append(levelSelect);

  const copy = document.createElement("button");
  copy.type = "button";
  copy.textContent = "Copy";
  copy.addEventListener("click", () => {
    copyVisible().catch((err) => report(err));
  });
  const save = document.createElement("button");
  save.type = "button";
  save.textContent = "Save";
  save.addEventListener("click", () => {
    saveVisible().catch((err) => report(err));
  });
  const print = document.createElement("button");
  print.type = "button";
  print.textContent = "Print";
  print.addEventListener("click", () => printVisible());

  const logChrome = [
    severity.root, subsystem.root, rangeSelect, custom, sessionSelect,
    follow.label, wrapRow.label, levelField, copy, save, print,
  ];

  const list = mountListPane(parent, {
    noun: "line",
    label: "Log navigation",
    tableId: "log",
    chooserLabel: "Log columns",
    tableHidden: options.tableHidden,
    saveTableHidden: options.saveTableHidden,
    tableWidths: options.tableWidths,
    saveTableWidths: options.saveTableWidths,
    tableOrder: options.tableOrder,
    saveTableOrder: options.saveTableOrder,
    onRefresh: () => {
      open().catch((err) => report(err));
    },
    rowData(id) {
      const entry = bySeq.get(id);
      return entry ? { id, marks: marksOf(entry) } : null;
    },
    actions() {
      return [
        { id: "copy", label: "Copy", icon: "row.copy", enabled: true, onClick() { copyVisible().catch((err) => report(err)); } },
        { id: "save", label: "Save", icon: "row.save", enabled: true, onClick() { saveVisible().catch((err) => report(err)); } },
        { id: "print", label: "Print", icon: "row.print", enabled: true, onClick() { printVisible(); } },
        { id: "reload", label: "Reload", icon: "row.reload", enabled: true, onClick() { open().catch((err) => report(err)); } },
      ];
    },
    onMark(data, name, on) {
      void setMark(data.id, name, on);
    },
  });
  parent.classList.add("pav-log");
  parent.classList.toggle("pav-log-wrap", filter.wrap === true);

  function setChrome(shown) {
    for (const el of logChrome) {
      el.hidden = shown !== true;
    }
    if (shown === true) {
      paintRange();
    }
    if (shown !== true) {
      closeMenus();
    }
  }

  const optionsbar = options.optionsbar instanceof Element ? options.optionsbar : null;
  if (optionsbar) {
    for (const el of logChrome) {
      el.hidden = true;
    }
    optionsbar.append(...logChrome);
  } else {
    const localTop = document.createElement("div");
    localTop.className = "button-bar log-options";
    localTop.append(...logChrome);
    parent.insertBefore(localTop, list.root);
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

  const listenRoot = options.root instanceof EventTarget ? options.root : null;
  const pointerTarget = listenRoot || document;
  const keyTarget = listenRoot || window;
  pointerTarget.addEventListener("pointerdown", onPointerDown);
  keyTarget.addEventListener("keydown", onEscape);
  paintSeverity();
  paintSubsystems();
  paintRange();

  function report(err) {
    if (typeof options.onError === "function") {
      options.onError(messageOf(err));
    }
  }

  function scrollToEnd() {
    const ids = list.ids();
    if (ids.length > 0) {
      list.select(ids[ids.length - 1]);
    }
  }

  function severityText() {
    if (filter.levels.length === LOG_LEVELS.length) {
      return "All severities";
    }
    if (filter.levels.length === 0) {
      return "No severity";
    }
    if (filter.levels.length === 1) {
      return filter.levels[0];
    }
    return `${filter.levels.length} severities`;
  }

  function summaryText() {
    if (filter.subsystems === null) {
      return "All subsystems";
    }
    if (filter.subsystems.length === 0) {
      return "No subsystems";
    }
    if (filter.subsystems.length === 1) {
      return filter.subsystems[0];
    }
    return `${filter.subsystems.length} subsystems`;
  }

  function paintSeverity() {
    for (const box of severityBoxes) {
      box.checked = filter.levels.includes(box.value);
    }
    severityAll.box.checked = filter.levels.length === LOG_LEVELS.length;
    severityNone.box.checked = filter.levels.length === 0;
    severity.button.textContent = severityText();
  }

  function paintSubsystems() {
    const names = [];
    for (const entry of loaded) {
      if (entry.subsystem !== "" && !names.includes(entry.subsystem)) {
        names.push(entry.subsystem);
      }
    }
    names.sort();
    const key = names.join("\0");
    if (key !== subsystemKey) {
      subsystemKey = key;
      subsystemItems.replaceChildren();
      for (const name of names) {
        const row = checkRow(name, () => {
          const boxes = [...subsystemItems.querySelectorAll("input")];
          const checked = boxes.filter((item) => item.checked).map((item) => item.value);
          filter.subsystems = checked.length === boxes.length ? null : checked;
          commit(true);
        });
        row.box.value = name;
        subsystemItems.append(row.label);
      }
    }
    const boxes = [...subsystemItems.querySelectorAll("input")];
    for (const box of boxes) {
      box.checked = filter.subsystems === null || filter.subsystems.includes(box.value);
    }
    subsystemAll.box.checked = filter.subsystems === null;
    subsystemNone.box.checked = Array.isArray(filter.subsystems) && filter.subsystems.length === 0;
    subsystem.button.textContent = summaryText();
  }

  function visibleLines() {
    const bounds = currentBounds();
    return loaded.filter((entry) => lineVisible(entry, { ...filter, text: "" }) && inRange(entry, bounds) && includesText(screenLine(entry, timeZone), query));
  }

  function tableRows() {
    bySeq.clear();
    return visibleLines().map((entry) => {
      const id = String(entry.seq);
      bySeq.set(id, entry);
      return {
        id,
        seq: entry.seq,
        time: localStamp(entry.ts, timeZone),
        utc: entry.ts,
        level: entry.level,
        subsystem: entry.subsystem,
        text: entry.text,
        session: entry.session,
        marks: marksOf(entry),
        hay: screenLine(entry, timeZone),
      };
    });
  }

  function applyFilter() {
    list.setFilter((row) => includesText(row.hay, query) && hasMarks(row, markPressed));
  }

  function paint() {
    const rows = tableRows();
    paintSeverity();
    paintSubsystems();
    tableReady = tableReady.then(() => list.setData(rows)).then(() => {
      applyFilter();
      if (filter.follow) {
        scrollToEnd();
      }
    });
    return tableReady;
  }

  function commit(repaint) {
    filter = normalizeFilter(filter);
    filter.text = query;
    if (repaint) {
      paint();
    }
    if (typeof options.onFilter === "function") {
      options.onFilter(normalizeFilter(filter));
    }
  }

  function remember(lines, replace) {
    const fresh = orderedLines(lines, replace ? 0 : lastSeq);
    const added = [];
    if (replace) {
      loaded = [];
      lastSeq = 0;
    }
    for (const line of fresh) {
      const entry = toEntry(line);
      if (entry.seq > lastSeq) {
        lastSeq = entry.seq;
      }
      loaded.push(entry);
      added.push(entry);
    }
    return added;
  }

  function toEntry(line) {
    return {
      seq: line.seq,
      ts: typeof line.ts === "string" ? line.ts : "",
      level: typeof line.level === "string" ? line.level : "",
      subsystem: typeof line.subsystem === "string" ? line.subsystem : "",
      text: typeof line.text === "string" ? line.text : "",
      session: sessionOf(line),
      marks: marksOf(line),
    };
  }

  function rememberOlder(lines) {
    const floor = loaded.length > 0 ? loaded[0].seq : Infinity;
    const older = orderedLines(lines, 0).filter((line) => line.seq < floor).map(toEntry);
    if (loaded.length === 0) {
      for (const entry of older) {
        if (entry.seq > lastSeq) {
          lastSeq = entry.seq;
        }
      }
    }
    loaded = older.concat(loaded);
    return older;
  }

  async function copyVisible() {
    const visible = visibleLines();
    const text = visible.length === 0 ? "" : `${visible.map((entry) => screenLine(entry, timeZone)).join("\n")}\n`;
    if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") {
      try {
        await navigator.clipboard.writeText(text);
        postStatus("Copied");
        return;
      } catch {
        /* The textarea path covers a webview that refuses the async clipboard. */
      }
    }
    const area = document.createElement("textarea");
    area.value = text;
    const sink = options.root instanceof Element ? options.root : document.body;
    sink.append(area);
    area.select();
    const copied = document.execCommand("copy");
    area.remove();
    if (copied) {
      postStatus("Copied");
    }
  }

  async function saveVisible() {
    const host = options.host;
    if (!host || !host.dialog || typeof host.dialog.save !== "function") {
      throw new Error("Save is not available");
    }
    const path = await host.dialog.save({
      title: "Save log",
      defaultPath: "pavillion.log",
      filters: [{ name: "Log", extensions: ["log", "txt"] }],
    });
    if (!path) {
      return;
    }
    const args = queryArgs({ ...filter, text: query }, session);
    const blocks = [];
    let beforeSeq;
    for (;;) {
      const pageArgs = { ...args, limit: EXPORT_PAGE };
      if (beforeSeq !== undefined) {
        pageArgs.beforeSeq = beforeSeq;
      }
      const reply = await api.log.query(pageArgs);
      const lines = reply && Array.isArray(reply.lines) ? reply.lines : [];
      blocks.unshift(lines.map((line) => screenLine({
        ts: typeof line.ts === "string" ? line.ts : "",
        level: typeof line.level === "string" ? line.level : "",
        subsystem: typeof line.subsystem === "string" ? line.subsystem : "",
        text: typeof line.text === "string" ? line.text : "",
      }, timeZone)));
      if (lines.length < EXPORT_PAGE) {
        break;
      }
      const oldest = lines[0] && lines[0].seq;
      if (!Number.isFinite(oldest) || (beforeSeq !== undefined && oldest >= beforeSeq)) {
        break;
      }
      beforeSeq = oldest;
    }
    const flat = blocks.flat();
    const text = flat.length === 0 ? "" : `${flat.join("\n")}\n`;
    await api.exports.writeText({ path, text });
  }

  function printVisible() {
    window.print();
  }

  function currentBounds() {
    return rangeBounds(filter.range);
  }

  function fetchPage(beforeSeq) {
    const args = { ...currentBounds(), session, limit: HISTORY_PAGE };
    if (Number.isFinite(beforeSeq)) {
      args.beforeSeq = beforeSeq;
    }
    if (!api.log || typeof api.log.query !== "function") {
      return Promise.resolve([]);
    }
    return api.log.query(args).then((reply) => {
      if (reply && Number.isInteger(reply.currentSession) && reply.currentSession > 0) {
        currentSession = reply.currentSession;
      }
      if (reply && reply.sessions && typeof reply.sessions === "object") {
        for (const [id, started] of Object.entries(reply.sessions)) {
          sessionStarts.set(Number(id), started);
        }
      }
      return reply && Array.isArray(reply.lines) ? reply.lines : [];
    });
  }

  function loadOlder() {
    if (!isOpen || exhausted || olderPending) {
      return olderPending || Promise.resolve();
    }
    const ticket = generation;
    const before = loaded.length > 0 ? loaded[0].seq : undefined;
    olderPending = fetchPage(before).then((lines) => {
      if (ticket !== generation) {
        return;
      }
      if (lines.length < HISTORY_PAGE) {
        exhausted = true;
      }
      rememberOlder(lines);
      paint();
    }).catch(() => {
      if (ticket === generation) {
        exhausted = true;
      }
    }).finally(() => {
      olderPending = null;
    });
    return olderPending;
  }

  async function setMark(id, name, on) {
    const entry = bySeq.get(String(id));
    if (!entry) {
      return;
    }
    const next = on ? [...new Set([...marksOf(entry), name])] : marksOf(entry).filter((item) => item !== name);
    entry.marks = next;
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({ kind: "log", id: String(entry.seq), mark: name, on });
        if (reply && Array.isArray(reply.marks)) {
          entry.marks = marksOf(reply);
        }
      } catch {
        entry.marks = toggleMark(next, name);
      }
    }
    paint();
  }

  let openedKey = null;
  let openPromise = null;
  const openKey = () => JSON.stringify([filter.range, session]);

  function openIfChanged() {
    if (isOpen && openPromise && openedKey === openKey()) {
      return openPromise;
    }
    return open();
  }

  function setLive(on) {
    if (api.log && typeof api.log.live === "function") {
      void api.log.live({ on }).catch(() => {});
    }
  }

  function open() {
    const ticket = generation + 1;
    openedKey = openKey();
    generation = ticket;
    isOpen = true;
    exhausted = false;
    olderPending = null;
    setLive(true);
    if (unsubscribe) {
      unsubscribe();
      unsubscribe = null;
    }
    const pending = [];
    let ready = false;
    const live = session !== "previous";
    unsubscribe = api.on("log.lines", (payload) => {
      if (ticket !== generation || !live) {
        return;
      }
      const lines = payload && Array.isArray(payload.lines) ? payload.lines : [];
      if (!ready) {
        pending.push(...lines);
        return;
      }
      remember(lines, false);
      paint();
    });
    const fromRing = () => api.log.tail({}).then((tail) => {
      const bounds = currentBounds();
      return (tail && Array.isArray(tail.lines) ? tail.lines : []).filter((line) => inRange(line, bounds));
    });
    const fromDb = () => fetchPage(undefined).then((lines) => {
      if (lines.length < HISTORY_PAGE) {
        exhausted = true;
      }
      return lines;
    });
    /* I-3: This run also reads log.query so marks come back with the rows. */
    const first = fromDb().catch(() => fromRing());
    openPromise = first.then((lines) => {
      if (ticket !== generation) {
        return;
      }
      ready = true;
      remember(lines, true);
      remember(pending, false);
      return paint();
    }).catch((err) => {
      if (ticket === generation && unsubscribe) {
        unsubscribe();
        unsubscribe = null;
        generation += 1;
        isOpen = false;
        setLive(false);
      }
      throw err;
    });
    return openPromise;
  }

  function close() {
    openedKey = null;
    openPromise = null;
    generation += 1;
    isOpen = false;
    if (unsubscribe) {
      unsubscribe();
      unsubscribe = null;
    }
    setLive(false);
  }

  tableReady = list.build({
    columns: [
      {
        title: "Time",
        field: "time",
        width: 120,
        formatter: (cell) => textCell(cell.getValue()),
      },
      {
        title: "UTC",
        field: "utc",
        width: 180,
        formatter: (cell) => textCell(cell.getValue()),
      },
      {
        title: "Level",
        field: "level",
        width: 80,
        formatter: (cell) => {
          const span = textCell(cell.getValue());
          const level = cell.getValue();
          if (typeof level === "string" && level !== "") {
            span.className = `pav-log-level-${level}`;
          }
          return span;
        },
      },
      {
        title: "Subsystem",
        field: "subsystem",
        width: 110,
        formatter: (cell) => textCell(cell.getValue()),
      },
      {
        title: "Message",
        field: "text",
        widthGrow: 1,
        formatter: (cell) => textCell(cell.getValue()),
      },
    ],
    data: [],
    rowId: "id",
    groupBy: "session",
    groupHeader: (value) => {
      const row = document.createElement("div");
      row.className = "pav-log-session";
      row.setAttribute("role", "separator");
      row.textContent = sessionLabel(Number(value));
      return row;
    },
    placeholder: "No log lines.",
    rowClass: (row) => (row && row.level ? `pav-log-level-${row.level}` : ""),
    onScroll(pos) {
      if (pos && pos.top < 40) {
        void loadOlder();
      }
      if (filter.follow && pos && Number.isFinite(pos.top)) {
        /* Follow turns off when the user leaves the end. The holder height is
           not known here, so a later live line still follows until they scroll. */
      }
    },
  }).then(() => {
    list.setScale(zoom, zoom);
  });

  return {
    open: openIfChanged,
    close,
    measure() {
      const table = list.table();
      if (table && typeof table.redraw === "function") {
        table.redraw();
      }
      if (filter.follow) {
        scrollToEnd();
      }
    },
    setZoom(scale) {
      zoom = Number.isFinite(scale) ? scale : 1;
      list.setScale(zoom, zoom);
    },
    setTimeZone(zone) {
      timeZone = zone || "America/Vancouver";
      paint();
    },
    setQuery(next) {
      query = typeof next === "string" ? next : "";
      filter.text = query;
      commit(true);
    },
    setMarks(pressed) {
      markPressed = Array.isArray(pressed) ? pressed : [];
      applyFilter();
    },
    expandAll() {
      list.expandAll();
    },
    collapseAll() {
      list.collapseAll();
    },
    setChrome,
    loadOlder,
    loadedCount() {
      return loaded.length;
    },
    copyVisible,
    saveVisible,
    printVisible,
    destroy() {
      close();
      keyTarget.removeEventListener("keydown", onEscape);
      pointerTarget.removeEventListener("pointerdown", onPointerDown);
      for (const el of logChrome) {
        el.remove();
      }
      list.destroy();
    },
  };
}
