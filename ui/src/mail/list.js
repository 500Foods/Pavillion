/* Mail list (N-3). One message.list reply for the selected folder.
   Columns are text, or an element built from a class name. The time column
   calls formats.js. j and k move the selection. Enter opens that row.
   Ctrl+Enter opens that row in its own tab.
   A mail.messages_changed for that account loads the reply again and
   keeps the selected id when that row is still there. While any account
   is syncing, that reload waits until every account in the update is idle,
   then 200 ms. Rows past the cap are not fetched. */

import { clampWidth } from "../common/column-widths.js";
import { cleanPlace } from "../common/table-place.js";
import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { keepSelected, shownIds } from "../common/row-select.js";
import { hasMarks, marksOf, toggleMark } from "../common/marks.js";
import { queryWithMarkLabels } from "../common/icons/labels.js";
import { bindRowMenu, openRadialMenu } from "../common/radial-menu.js";
import { createTable } from "../common/table.js";
import { openColumnChooser } from "../common/column-chooser.js";
import { dbNavigator, mountBar, navTarget, paintFooterNav } from "../common/module-bar.js";
import { saveListExport } from "../common/list-export.js";
import { formatInstant } from "../formats.js";
import { closedExcept, dateGroupOrder, domainGroupOrder, mailGroupHeader, withListGroup } from "./groups.js";
import { groupThreaded, listModeOn, threadedOn, viewKeyOf } from "./thread.js";
import { createSyncHold } from "./sync-hold.js";
import { accountSwatch } from "../settings/account-icon.js";

const SWATCH = /^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/;
/* Fixed columns remember a user width. The attachment column is 30 px and
   is not one of them: a saved width does not apply and it does not resize.
   Subject is the only column that grows with the pane. From and the preview
   stay at a fixed width. The address column is stored as "from" (To in Sent
   and Drafts uses the same slot). A saved Subject width is ignored. */
const FIXED_FIELDS = ["receivedAt", "flags", "size", "from", "preview"];
export const FROM_COLUMN_WIDTH = 180;
export const PREVIEW_COLUMN_WIDTH = 160;
const MAIL_HIDEABLE = ["from", "subject", "preview", "receivedAt", "flags", "size", "hasAttachment", "accountIcon", "accountName", "folder"];
const MAIL_OPTIONAL = ["accountIcon", "accountName", "folder"];
const SIZE_UNITS = ["B", "KB", "MB", "GB", "TB"];
/* One flag glyph, the gap between glyphs, and the cell's horizontal padding,
   at the list's unscaled font. Three glyphs is the floor. */
const FLAG_SLOT = 16;
const FLAG_GAP = 3;
const FLAG_PAD = 12;

/* Groups of three digits. Locale-independent, so 10000 is always 10,000. */
function groupDigits(n) {
  return String(n).replace(/\B(?=(\d{3})+(?!\d))/g, ",");
}

/* Whole number, a space, then a unit. The unit steps at 1,000 so the number
   stays under 1,000. A sum can pass MB, so GB and TB are in the same steps. */
export function formatCompactSize(bytes) {
  const n = Number(bytes);
  if (!Number.isFinite(n) || n < 0) {
    return "";
  }
  let value = n;
  let unit = 0;
  while (unit < SIZE_UNITS.length - 1 && value >= 1000) {
    value /= 1000;
    unit += 1;
  }
  let rounded = Math.round(value);
  if (rounded >= 1000 && unit < SIZE_UNITS.length - 1) {
    rounded = Math.round(rounded / 1000);
    unit += 1;
  }
  return `${rounded} ${SIZE_UNITS[unit]}`;
}

/* Width for `slots` flag glyphs, and at least three. */
export function flagsColumnWidth(slots) {
  const count = Number.isFinite(slots) ? Math.floor(slots) : 0;
  const n = Math.max(3, count);
  return FLAG_PAD + n * FLAG_SLOT + (n - 1) * FLAG_GAP;
}

function flagSlots(row) {
  if (!row || typeof row !== "object") {
    return 0;
  }
  let n = 0;
  if (row.seen === false) n += 1;
  if (row.flagged === true) n += 1;
  if (row.answered === true) n += 1;
  if (row.forwarded === true) n += 1;
  if (row.serverOnly === true) n += 3;
  n += marksOf(row).length;
  return n;
}

function widestFlags(rows) {
  let n = 0;
  for (const row of rows || []) {
    n = Math.max(n, flagSlots(row));
  }
  return n;
}

/* Plain number when the folder fits. Otherwise how many of total are listed. */
export function formatListCount(shown, total) {
  if (!Number.isInteger(shown) || !Number.isInteger(total) || shown < 0 || total < 0) {
    return "";
  }
  if (shown === total) {
    return groupDigits(shown);
  }
  return `${groupDigits(shown)} of ${groupDigits(total)}`;
}

function textCell(cell, doc) {
  const span = doc.createElement("span");
  const value = cell.getValue();
  span.textContent = typeof value === "string" ? value : "";
  return span;
}

function rowData(cell) {
  if (!cell || typeof cell.getRow !== "function") {
    return {};
  }
  const row = cell.getRow();
  if (!row || typeof row.getData !== "function") {
    return {};
  }
  const data = row.getData();
  return data && typeof data === "object" ? data : {};
}

const LIST_ICON_KEYS = {
  "fa-flag": "mail.list.flag",
  "fa-reply": "mail.list.reply",
  "fa-share": "mail.list.share",
  "fa-paperclip": "mail.list.file",
};

/* Settings → Icons wins. The shipped class is only the fallback. */
function icon(doc, name, mark) {
  const key = LIST_ICON_KEYS[name];
  const node = key ? iconNode(key, { icons: appliedIcons(), documentRef: doc }) : null;
  const el = node || doc.createElement("i");
  if (!node) {
    el.className = `fa-solid ${name}`;
  }
  if (mark) {
    el.classList.add(mark);
  }
  el.setAttribute("aria-hidden", "true");
  el.draggable = false;
  el.style.pointerEvents = "none";
  el.style.setProperty("-webkit-user-drag", "none");
  return el;
}

export function createMailList(api, pane, options = {}) {
  const doc = pane.ownerDocument || globalThis.document;
  const host = doc.createElement("div");
  const keys = options.keys || null;
  const mailboxOf = typeof options.mailboxOf === "function" ? options.mailboxOf : () => ({});
  host.className = "mail-list-table";
  pane.replaceChildren(host);

  let table = null;
  let pinchOnShow = false;
  let listScale = { width: 1, font: 1 };
  let tableAddress = "";
  let generation = 0;
  let mailboxId = "";
  let searchQuery = "";
  let accountId = "";
  let selected = "";
  let picked = [];
  let markReadMs = 1000;
  let markReadTimer = 0;
  let heldUnread = "";
  let markPressed = [];
  let rowMenu = null;
  let shown = [];
  let rawRows = [];
  let accountsById = new Map();
  let lastShown = [];
  let scrollMailbox = "";
  let addressField = "from";
  let addressTitle = "From";
  let folderSwatch = "";
  let stopEvents = null;
  let footerEl = null;
  const stops = [];
  const hold = createSyncHold(api);

  function readWidths(fields) {
    const raw = typeof options.tableWidths === "function" ? options.tableWidths("mail") : {};
    const out = {};
    if (raw && typeof raw === "object") {
      for (const field of fields) {
        const value = clampWidth(raw[field]);
        if (value !== null) {
          out[field] = value;
        }
      }
    }
    return out;
  }

  function savedWidths() {
    return readWidths(FIXED_FIELDS);
  }

  function sameOrder(left, right) {
    return left.length === right.length && left.every((name, index) => name === right[index]);
  }

  /* A saved order from before Flags moved and Size arrived keeps a custom
     drag. The old default is rewritten so Flags is first and Size sits
     before the attachment. */
  function migrateMailOrder(raw) {
    const names = [];
    for (const field of raw) {
      if (typeof field !== "string" || field === "") {
        continue;
      }
      const name = field === "from" || field === "to" ? addressField : field;
      if (!names.includes(name)) {
        names.push(name);
      }
    }
    const old = ["swatch", addressField, "subject", "preview", "receivedAt", "flags", "hasAttachment"];
    const bare = [addressField, "subject", "preview", "receivedAt", "flags", "hasAttachment"];
    if (sameOrder(names, old) || sameOrder(names, bare)) {
      return ["swatch", "flags", addressField, "subject", "preview", "receivedAt", "size", "hasAttachment"];
    }
    if (!names.includes("size")) {
      const at = names.indexOf("hasAttachment");
      if (at >= 0) {
        names.splice(at, 0, "size");
      } else {
        names.push("size");
      }
    }
    if (!names.includes("flags")) {
      const swatch = names.indexOf("swatch");
      names.splice(swatch >= 0 ? swatch + 1 : 0, 0, "flags");
    }
    return names;
  }

  function applyOrder(cols) {
    const raw = typeof options.tableOrder === "function" ? options.tableOrder("mail") : [];
    if (!Array.isArray(raw) || raw.length === 0) {
      return cols;
    }
    const rank = new Map();
    migrateMailOrder(raw).forEach((name, index) => {
      if (!rank.has(name)) {
        rank.set(name, index);
      }
    });
    return [...cols].sort((a, b) => (rank.has(a.field) ? rank.get(a.field) : 1000) - (rank.has(b.field) ? rank.get(b.field) : 1000));
  }

  function storedMailField(field) {
    return field === addressField ? "from" : field;
  }

  function hiddenColumns() {
    const raw = typeof options.tableHidden === "function" ? options.tableHidden("mail") : [];
    const order = typeof options.tableOrder === "function" ? options.tableOrder("mail") : [];
    const hide = Array.isArray(raw) ? raw.filter((field) => MAIL_HIDEABLE.includes(field)) : [];
    const known = MAIL_OPTIONAL.some((field) => hide.includes(field) || (Array.isArray(order) && order.includes(field)));
    if (!known) {
      for (const field of MAIL_OPTIONAL) {
        if (!hide.includes(field)) {
          hide.push(field);
        }
      }
    }
    return hide;
  }

  function rememberOptionalColumns() {
    const order = typeof options.tableOrder === "function" ? options.tableOrder("mail") : [];
    if (typeof options.saveTableOrder !== "function") {
      return;
    }
    const next = Array.isArray(order) ? [...order] : [];
    for (const field of MAIL_OPTIONAL) {
      if (!next.includes(field)) {
        next.push(field);
      }
    }
    options.saveTableOrder("mail", next);
  }

  function mailChooser() {
    return [
      { field: "flags", title: "Flags" },
      { field: addressField, title: addressTitle },
      { field: "subject", title: "Subject" },
      { field: "preview", title: "Preview" },
      { field: "receivedAt", title: "Time" },
      { field: "size", title: "Size" },
      { field: "hasAttachment", title: "Attachment" },
      { field: "accountIcon", title: "Account Icon" },
      { field: "accountName", title: "Account Name" },
      { field: "folder", title: "Folder" },
    ];
  }

  function chooseColumns(anchor) {
    openColumnChooser(anchor, {
      label: "Mail columns",
      placement: "below-right",
      columns: mailChooser(),
      hidden: hiddenColumns().map((field) => (field === "from" ? addressField : field)),
      onChange(hidden, field) {
        const next = (hidden || []).map((name) => storedMailField(name)).filter((name) => MAIL_HIDEABLE.includes(name));
        if (field === null) {
          if (typeof options.saveTableWidths === "function") {
            options.saveTableWidths("mail", {});
          }
          if (typeof options.saveTableOrder === "function") {
            options.saveTableOrder("mail", []);
          }
        }
        rememberOptionalColumns();
        if (typeof options.saveTableHidden === "function") {
          options.saveTableHidden("mail", next);
        }
        if (table) {
          for (const column of mailChooser()) {
            table.setColumnVisible(column.field, !next.includes(storedMailField(column.field)));
          }
        }
      },
    });
  }

  function columns() {
    const rows = shown;
    const saved = savedWidths();
    const hidden = new Set(hiddenColumns());
    const columnShown = (field) => !hidden.has(storedMailField(field));
    const fixed = (field, width, minWidth, extra) => ({
      field,
      width: saved[field] || width,
      minWidth,
      ...(saved[field] ? { lockWidth: true } : {}),
      visible: columnShown(field),
      ...extra,
    });
    return applyOrder([
      {
        title: "",
        field: "swatch",
        headerSort: false,
        width: 10,
        minWidth: 10,
        resizable: false,
        hozAlign: "center",
        cssClass: "mail-col-swatch",
        formatter: () => {
          const bar = doc.createElement("span");
          bar.className = "mail-swatch";
          if (SWATCH.test(folderSwatch)) {
            bar.style.background = folderSwatch;
          }
          return bar;
        },
      },
      {
        title: "Flags",
        field: "flags",
        headerSort: false,
        hozAlign: "center",
        width: Math.max(flagsColumnWidth(widestFlags(rows)), saved.flags || 0),
        minWidth: flagsColumnWidth(3),
        lockWidth: true,
        visible: columnShown("flags"),
        formatter: (cell) => {
          const data = rowData(cell);
          const wrap = doc.createElement("span");
          wrap.className = "mail-flags";
          if (data.seen === false) {
            const dot = doc.createElement("span");
            dot.className = "mail-unread";
            wrap.append(dot);
          }
          if (data.flagged === true) {
            wrap.append(icon(doc, "fa-flag", "mail-flag"));
          }
          if (data.answered === true) {
            wrap.append(icon(doc, "fa-reply", "mail-answered"));
          }
          if (data.forwarded === true) {
            wrap.append(icon(doc, "fa-share", "mail-forwarded"));
          }
          if (data.serverOnly === true) {
            const mark = doc.createElement("span");
            mark.className = "mail-server-only";
            mark.textContent = "server";
            wrap.append(mark);
          }
          for (const name of marksOf(data)) {
            const node = iconNode(`filter.${name}`, { icons: appliedIcons(), documentRef: doc });
            if (!node) {
              continue;
            }
            node.classList.add("pav-row-mark");
            node.draggable = false;
            node.style.pointerEvents = "none";
            node.style.setProperty("-webkit-user-drag", "none");
            wrap.append(node);
          }
          return wrap;
        },
      },
      {
        title: addressTitle,
        field: addressField,
        sorter: "string",
        width: saved.from || FROM_COLUMN_WIDTH,
        minWidth: 96,
        ...(saved.from ? { lockWidth: true } : {}),
        visible: columnShown(addressField),
        formatter: (cell) => textCell(cell, doc),
        bottomCalc(_values, data) {
          return Array.isArray(data) ? data.length : 0;
        },
        bottomCalcFormatter(cell) {
          const span = doc.createElement("span");
          const n = Number(cell.getValue());
          span.textContent = Number.isFinite(n) ? groupDigits(n) : "";
          return span;
        },
      },
      {
        title: "Subject",
        field: "subject",
        sorter: "string",
        widthGrow: 1,
        minWidth: 120,
        visible: columnShown("subject"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Preview",
        field: "preview",
        headerSort: false,
        width: saved.preview || PREVIEW_COLUMN_WIDTH,
        minWidth: 80,
        ...(saved.preview ? { lockWidth: true } : {}),
        visible: columnShown("preview"),
        formatter: (cell) => textCell(cell, doc),
      },
      fixed("receivedAt", 108, 72, {
        title: "Time",
        sorter: "number",
        formatter: (cell) => {
          const span = doc.createElement("span");
          span.textContent = formatInstant(cell.getValue(), "dateShort");
          return span;
        },
      }),
      {
        field: "size",
        title: "Size",
        sorter: "number",
        width: Math.max(saved.size || 0, 72),
        minWidth: 64,
        lockWidth: true,
        visible: columnShown("size"),
        hozAlign: "right",
        formatter: (cell) => {
          const span = doc.createElement("span");
          span.className = "mail-size";
          span.textContent = formatCompactSize(cell.getValue());
          return span;
        },
        bottomCalc(values) {
          let sum = 0;
          for (const value of Array.isArray(values) ? values : []) {
            const n = Number(value);
            if (Number.isFinite(n) && n > 0) {
              sum += n;
            }
          }
          return sum;
        },
        bottomCalcFormatter(cell) {
          const span = doc.createElement("span");
          span.className = "mail-size";
          span.textContent = formatCompactSize(cell.getValue());
          return span;
        },
      },
      {
        field: "hasAttachment",
        title: "",
        headerSort: false,
        width: 30,
        minWidth: 30,
        resizable: false,
        hozAlign: "center",
        visible: columnShown("hasAttachment"),
        formatter: (cell) => {
          if (cell.getValue() !== true) {
            return textCell({ getValue: () => "" }, doc);
          }
          return icon(doc, "fa-paperclip", "mail-file");
        },
      },
      {
        title: "Account Icon",
        field: "accountIcon",
        headerSort: false,
        width: 56,
        minWidth: 40,
        visible: columnShown("accountIcon"),
        formatter: (cell) => {
          const data = rowData(cell);
          const account = accountsById.get(data && data.accountId) || { icon: "", color: data && data.swatch };
          return accountSwatch(account, doc);
        },
      },
      {
        title: "Account Name",
        field: "accountName",
        sorter: "string",
        width: 120,
        minWidth: 72,
        visible: columnShown("accountName"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Folder",
        field: "folder",
        sorter: "string",
        width: 120,
        minWidth: 72,
        visible: columnShown("folder"),
        formatter: (cell) => textCell(cell, doc),
      },
    ]);
  }

  function readPlace() {
    if (typeof options.tablePlace !== "function") {
      return null;
    }
    return cleanPlace(options.tablePlace("mail"));
  }

  function savePlace(patch) {
    if (mailboxId === "" || typeof options.saveTablePlace !== "function") {
      return;
    }
    const prev = readPlace();
    const base = prev && prev.mailbox === mailboxId
      ? { mailbox: mailboxId, selected: prev.selected, top: prev.top, left: prev.left }
      : { mailbox: mailboxId, selected: "", top: 0, left: 0 };
    options.saveTablePlace("mail", { ...base, ...patch, mailbox: mailboxId });
  }

  function pinnedScroll(pos) {
    return Boolean(pos && (pos.top > 0 || pos.left > 0));
  }

  function applyMailbox(id) {
    const meta = mailboxOf(id) || {};
    const role = typeof meta.role === "string" ? meta.role : "";
    addressField = role === "sent" || role === "drafts" ? "to" : "from";
    addressTitle = addressField === "to" ? "To" : "From";
    folderSwatch = typeof meta.swatch === "string" ? meta.swatch : "";
  }

  function markList(message) {
    const write = api.log && api.log.client;
    if (typeof write !== "function") {
      return;
    }
    try {
      void Promise.resolve(write.call(api.log, { subsystem: "mail", level: "debug", message })).catch(() => {});
    } catch {
      /* A mark must not change the list. */
    }
  }

  function currentViewKey() {
    return viewKeyOf(mailboxId, searchQuery !== "");
  }

  function modeMap() {
    return typeof options.threadedMap === "function" ? options.threadedMap() : {};
  }

  function listModeNow() {
    return listModeOn(modeMap(), currentViewKey());
  }

  function threadedNow() {
    return threadedOn(modeMap(), currentViewKey());
  }

  function groupedNow() {
    const mode = listModeNow();
    return mode === "date" || mode === "domain";
  }

  function ordered(rows) {
    const list = Array.isArray(rows) ? rows : [];
    if (threadedNow()) {
      return groupThreaded(list);
    }
    /* The command returns newest first. The list shows oldest at the top.
       Unthreaded search stays in relevance order. */
    const flat = searchQuery !== "" ? list.slice() : list.slice().reverse();
    if (groupedNow()) {
      return withListGroup(flat, listModeNow());
    }
    return flat;
  }

  function keptGroup(rows) {
    const ids = (Array.isArray(rows) ? rows : []).map((row) => row && row.id).filter((id) => typeof id === "string" && id !== "");
    const id = selected !== "" && ids.includes(selected) ? selected : defaultShownId(ids);
    const row = (Array.isArray(rows) ? rows : []).find((item) => item && item.id === id);
    return row && row.listGroup != null ? String(row.listGroup) : "";
  }

  function groupOrderFor(rows) {
    const labels = [];
    for (const row of Array.isArray(rows) ? rows : []) {
      const key = row && row.listGroup != null ? String(row.listGroup) : "";
      if (key !== "" && !labels.includes(key)) {
        labels.push(key);
      }
    }
    return listModeNow() === "domain" ? domainGroupOrder(labels) : dateGroupOrder(labels);
  }

  function defaultShownId(nextIds) {
    if (nextIds.length === 0) {
      return "";
    }
    if (searchQuery !== "" && !threadedNow()) {
      return nextIds[0];
    }
    return nextIds[nextIds.length - 1];
  }

  /* Threaded keeps conversation order. The four sortable columns turn
     off while that view is on, and an active sort is cleared. */
  function syncHeaderSort() {
    if (!table || typeof table.setHeaderSort !== "function") {
      return;
    }
    const on = !threadedNow();
    for (const field of [addressField, "subject", "receivedAt", "size"]) {
      table.setHeaderSort(field, on);
    }
    if (!on && typeof table.clearSort === "function") {
      table.clearSort();
    }
  }

  /* Width follows the marks on the listed rows. The header is not measured:
     its title stretches to the column, so that measure grew on every redraw. */
  function fitFlagColumn() {
    if (!table || typeof table.setColumnWidth !== "function") {
      return;
    }
    const saved = savedWidths().flags || 0;
    table.setColumnWidth("flags", Math.max(flagsColumnWidth(widestFlags(shown)), saved), true);
  }

  function decorateMailRow(row) {
    const account = accountsById.get(row && row.accountId) || {};
    const folders = Array.isArray(row && row.folders) ? row.folders.filter((name) => typeof name === "string" && name !== "") : [];
    return {
      ...row,
      accountName: typeof account.name === "string" ? account.name : "",
      folder: folders.join(", "),
    };
  }

  async function loadAccounts() {
    if (!api.account || typeof api.account.list !== "function") {
      return;
    }
    try {
      const reply = await api.account.list();
      const next = new Map();
      for (const account of Array.isArray(reply && reply.accounts) ? reply.accounts : []) {
        if (account && typeof account.id === "string") {
          next.set(account.id, account);
        }
      }
      accountsById = next;
    } catch {
      /* The list still paints without account names. */
    }
  }

  function show(rows) {
    rawRows = (Array.isArray(rows) ? rows : []).map((row) => decorateMailRow(row));
    shown = ordered(rawRows);
    const rowCount = shown.length;
    let noted = false;
    const noteBuilt = () => {
      if (noted) {
        return;
      }
      noted = true;
      markList(`wait stop: mail list ${rowCount} (ready)`);
      if (pinchOnShow && table && typeof table.openOnly === "function") {
        pinchOnShow = false;
        table.openOnly(keptGroup(shown), true);
      }
    };
    markList(`wait start: mail list ${rowCount}`);
    const switching = scrollMailbox !== mailboxId;
    const place = readPlace();
    const placeMatches = Boolean(place && place.mailbox === mailboxId);
    if (switching && placeMatches && place.selected !== "" && shown.some((row) => row && row.id === place.selected)) {
      selected = place.selected;
    }
    const scroll = placeMatches ? { top: place.top, left: place.left } : null;
    if (table && tableAddress !== addressField) {
      table.destroy();
      table = null;
    }
    tableAddress = addressField;
    const grouped = groupedNow();
    if (!table) {
      table = createTable(host, {
        id: "mail",
        columns: columns(),
        data: shown,
        rowMarks: false,
        rowId: "id",
        select: "many",
        ...(grouped ? {
          groupBy: "listGroup",
          groupHeader: (value, count) => mailGroupHeader(value, count, doc),
          groupOrder: (rows) => groupOrderFor(rows),
          closedGroups: closedExcept(shown, keptGroup(shown)),
        } : {}),
        filter: true,
        indicator: true,
        onIndicatorHeader: chooseColumns,
        scroll: placeMatches ? scroll : null,
        onScroll(pos) {
          savePlace({ selected, top: pos.top, left: pos.left });
        },
        rowClass(data) {
          const marks = [];
          if (data && data.seen === false) {
            marks.push("pav-row-unread");
          }
          if (data && data.serverOnly === true) {
            marks.push("pav-row-server");
          }
          if (data && Number.isInteger(data.threadIndent) && data.threadIndent > 0) {
            marks.push("pav-row-thread-indent");
          }
          return marks.join(" ");
        },
        onRowClick(data, event) {
          onListClick(data, event);
        },
        onColumnResized(field, width) {
          if (typeof options.saveTableWidths !== "function") {
            return;
          }
          const stored = field === "from" || field === "to" ? "from" : field;
          /* Dragging Subject, the only grow column, moves the fixed column
             beside it. Save that neighbor. Subject itself is not saved. */
          if (stored === "subject") {
            if (!table || typeof table.widths !== "function") {
              return;
            }
            const live = table.widths();
            const next = { ...savedWidths() };
            const address = clampWidth(live[addressField]);
            const preview = clampWidth(live.preview);
            if (address !== null) {
              next.from = address;
            }
            if (preview !== null) {
              next.preview = preview;
            }
            delete next.subject;
            options.saveTableWidths("mail", next);
            return;
          }
          if (!FIXED_FIELDS.includes(stored)) {
            return;
          }
          const kept = clampWidth(width);
          if (kept === null) {
            return;
          }
          const next = { ...savedWidths(), [stored]: kept };
          delete next.subject;
          options.saveTableWidths("mail", next);
        },
        onColumnMoved(order) {
          if (typeof options.saveTableOrder !== "function") {
            return;
          }
          options.saveTableOrder("mail", order.map((field) => (field === addressField ? "from" : field)));
        },
        onRender: noteBuilt,
      });
      if (typeof table.setScale === "function") {
        table.setScale(listScale.width, listScale.font);
      }
      applyMarkFilter();
      bindListMenu();
      fitFlagColumn();
      syncHeaderSort();
      scrollMailbox = mailboxId;
      return Promise.resolve(selectShown(shown, switching, scroll));
    }
    const stamp = mailboxId;
    scrollMailbox = mailboxId;
    const loading = table.setData(shown);
    return Promise.resolve(loading).then(() => {
      noteBuilt();
      if (!table || mailboxId !== stamp) {
        return;
      }
      /* replaceData keeps the previous folder's scroll. A saved place
         comes back. Anything else starts at the top, then the newest
         row is revealed. */
      if (switching && typeof table.setScroll === "function") {
        table.setScroll(placeMatches && scroll ? scroll : { top: 0, left: 0 });
      }
      fitFlagColumn();
      applyMarkFilter();
      syncHeaderSort();
      if (switching && groupedNow() && typeof table.openOnly === "function") {
        table.openOnly(keptGroup(shown), false);
      }
      return selectShown(shown, switching, scroll);
    });
  }

  /* The table keeps the stored email id. message.get wants msg:<raId>:<id>. */
  function wireId(id) {
    if (typeof id !== "string" || id === "") {
      return "";
    }
    const row = shown.find((item) => item && item.id === id);
    const raId = row && typeof row.raId === "string" ? row.raId : "";
    if (raId !== "") {
      return `msg:${raId}:${id}`;
    }
    return id;
  }

  function publish(id) {
    const stored = typeof id === "string" ? id : "";
    armMarkRead(stored);
    if (typeof options.onSelect !== "function") {
      return undefined;
    }
    return options.onSelect(stored === "" ? "" : wireId(stored));
  }

  function chooseRow(id) {
    if (typeof options.onChoose !== "function") {
      return;
    }
    const row = shown.find((item) => item && item.id === id) || null;
    if (row) {
      options.onChoose(row);
    }
  }

  function paintPicked() {
    if (table && typeof table.selectMany === "function") {
      table.selectMany(picked);
    }
    if (table && selected !== "") {
      table.select(selected, { reveal: false });
    }
  }

  function keepOne(next) {
    const ids = Array.isArray(next) ? next.filter((id) => typeof id === "string" && id !== "") : [];
    if (ids.length > 0) {
      return ids;
    }
    return selected !== "" ? [selected] : [];
  }

  function clearHoldIfOther(id) {
    if (heldUnread !== "" && heldUnread !== id) {
      heldUnread = "";
    }
  }

  function chooseMessage(id) {
    host.focus();
    if (typeof id !== "string" || id === "") {
      return;
    }
    clearHoldIfOther(id);
    selected = id;
    picked = [id];
    savePlace({ selected });
    paintPicked();
    paintNav();
    publish(selected);
    chooseRow(selected);
  }

  function togglePick(id) {
    if (typeof id !== "string" || id === "") {
      return;
    }
    host.focus();
    const next = picked.includes(id) ? picked.filter((item) => item !== id) : picked.concat([id]);
    picked = keepOne(next);
    paintPicked();
  }

  function rangePick(id) {
    if (typeof id !== "string" || id === "") {
      return;
    }
    host.focus();
    const rows = ids();
    const from = rows.indexOf(selected);
    const to = rows.indexOf(id);
    if (from < 0 || to < 0) {
      chooseMessage(id);
      return;
    }
    const start = Math.min(from, to);
    const end = Math.max(from, to);
    picked = rows.slice(start, end + 1);
    paintPicked();
  }

  function onListClick(data, event) {
    const id = data && typeof data.id === "string" ? data.id : "";
    if (id === "") {
      return;
    }
    const target = event && event.target instanceof Element ? event.target : null;
    const indicator = Boolean(target && target.closest(".pav-table-indicator"));
    if (indicator || (event && (event.ctrlKey || event.metaKey))) {
      togglePick(id);
      return;
    }
    if (event && event.shiftKey) {
      rangePick(id);
      return;
    }
    chooseMessage(id);
  }

  function selectedRows() {
    const byId = new Map(shown.map((row) => [row && row.id, row]));
    const rows = picked.map((id) => byId.get(id)).filter(Boolean);
    if (rows.length > 0) {
      return rows;
    }
    const one = byId.get(selected);
    return one ? [one] : [];
  }

  function rowIds(rows) {
    return shownIds((Array.isArray(rows) ? rows : []).map((row) => (row && typeof row.id === "string" ? row.id : "")));
  }

  function applyMarkFilter() {
    if (!table || typeof table.setFilter !== "function") {
      return;
    }
    table.setFilter(markPressed.length === 0 ? null : (row) => hasMarks(row, markPressed));
  }

  function bindListMenu() {
    if (rowMenu || !host) {
      return;
    }
    rowMenu = bindRowMenu(host, {
      rowSelector: ".tabulator-row:not(.tabulator-calcs)",
      shiftOpensMenu: false,
      rowData(row) {
        const id = row.dataset.rowId || "";
        return shown.find((item) => item && item.id === id) || null;
      },
      onSelect(row) {
        const id = row.dataset.rowId || "";
        if (id !== "" && !picked.includes(id)) {
          chooseMessage(id);
        }
      },
      actions() {
        return typeof options.mailMenu === "function" ? options.mailMenu() : undefined;
      },
      selectedRow() {
        if (!selected) {
          return null;
        }
        return host.querySelector(".tabulator-row.tabulator-selected") || host.querySelector(".tabulator-row:not(.tabulator-calcs)");
      },
      onMark(data, name, on) {
        void setMessageMark(data, name, on);
      },
      onDoubleClick(data) {
        if (data && data.draft === true && typeof options.onDraft === "function") {
          options.onDraft(data);
          return true;
        }
        return false;
      },
    });
  }

  async function setMessageMark(data, name, on) {
    if (!data || typeof data.id !== "string") {
      return;
    }
    const next = on ? [...new Set([...marksOf(data), name])] : marksOf(data).filter((item) => item !== name);
    data.marks = next;
    const row = shown.find((item) => item && item.id === data.id);
    if (row) {
      row.marks = next;
    }
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({
          kind: "message",
          id: data.id,
          raId: typeof data.raId === "string" ? data.raId : "",
          mark: name,
          on,
        });
        if (reply && Array.isArray(reply.marks)) {
          data.marks = marksOf(reply);
          if (row) {
            row.marks = data.marks;
          }
        }
      } catch {
        data.marks = toggleMark(next, name);
        if (row) {
          row.marks = data.marks;
        }
      }
    }
    if (table && typeof table.setData === "function") {
      void Promise.resolve(table.setData(shown)).then(() => fitFlagColumn());
    }
    applyMarkFilter();
  }

  function selectShown(rows, switching, scroll) {
    if (!table) {
      return;
    }
    const nextIds = typeof table.ids === "function" ? shownIds(table.ids()) : rowIds(rows);
    const opening = selected === "";
    let next = keepSelected(nextIds, selected, lastShown.length > 0 ? lastShown : nextIds);
    if (opening && nextIds.length > 0) {
      next = defaultShownId(nextIds);
    }
    const jumpToNewest = opening && next !== "" && next === nextIds[nextIds.length - 1];
    lastShown = nextIds;
    if (next !== "") {
      const changed = selected !== next;
      if (changed) {
        clearHoldIfOther(next);
      }
      selected = next;
      picked = keepOne(picked.filter((id) => nextIds.includes(id)));
      if (!picked.includes(selected)) {
        picked = [selected];
      }
      table.selectMany(picked);
      table.select(selected, { reveal: jumpToNewest || (switching && !pinnedScroll(scroll)) });
      if (changed) {
        savePlace({ selected });
      }
    } else {
      const had = selected !== "";
      selected = "";
      picked = [];
      table.selectMany([]);
      table.select(null, { reveal: false });
      if (had) {
        savePlace({ selected: "" });
      }
    }
    paintNav();
    return publish(selected);
  }

  function paintNav() {
    if (footerEl) paintFooterNav(footerEl, ids(), selected);
  }

  function ids() {
    if (!table) {
      return [];
    }
    return shownIds(table.ids());
  }

  function moveTo(index) {
    const rows = ids();
    if (rows.length === 0) {
      return;
    }
    const next = Math.max(0, Math.min(rows.length - 1, index));
    if (rows[next] === selected) {
      return;
    }
    clearHoldIfOther(rows[next]);
    selected = rows[next];
    picked = [selected];
    paintPicked();
    table.select(selected);
    savePlace({ selected });
    host.focus();
    paintNav();
    publish(selected);
  }

  function move(delta) {
    const rows = ids();
    if (rows.length === 0) {
      return;
    }
    const index = rows.indexOf(selected);
    if (index < 0) {
      moveTo(delta < 0 ? rows.length - 1 : 0);
      return;
    }
    moveTo(index + delta);
  }

  function selectedRow() {
    return shown.find((item) => item && item.id === selected) || null;
  }

  /* Ctrl+Enter opens the selected row in its own tab. The home pane stays. */
  function openTab() {
    const row = selectedRow();
    if (!row || typeof options.onOpenTab !== "function") {
      return;
    }
    options.onOpenTab(row);
  }

  /* Enter loads the home pane, including when that row is already selected. */
  function choose() {
    const rows = ids();
    if (selected === "" && rows.length > 0) {
      selected = defaultShownId(rows);
      picked = [selected];
      paintPicked();
      savePlace({ selected });
    }
    host.focus();
    if (selected !== "") {
      publish(selected);
      chooseRow(selected);
    }
  }

  function paintReply(data, mine) {
    if (mine !== generation) {
      return;
    }
    const messages = data && Array.isArray(data.messages) ? data.messages : [];
    accountId = data && typeof data.accountId === "string" ? data.accountId : "";
    return loadAccounts().then(() => {
      if (mine !== generation) {
        return;
      }
      return show(messages);
    });
  }

  function failPaint(mine) {
    if (mine !== generation) {
      return;
    }
    accountId = "";
    heldUnread = "";
    selected = "";
    picked = [];
    shown = [];
    rawRows = [];
    lastShown = [];
    publish("");
    if (table) {
      table.select(null);
      table.setData([]);
    }
    paintNav();
  }

  function open(id) {
    const mine = generation + 1;
    const nextId = typeof id === "string" ? id : "";
    generation = mine;
    searchQuery = "";
    const switchingMailbox = nextId !== mailboxId;
    if (switchingMailbox) {
      heldUnread = "";
      selected = "";
      shown = [];
      lastShown = [];
      publish("");
    }
    mailboxId = nextId;
    applyMailbox(mailboxId);
    if (mailboxId === "") {
      accountId = "";
      selected = "";
      shown = [];
      lastShown = [];
      scrollMailbox = "";
      if (table) {
        table.select(null);
        table.setData([]);
      }
      if (!switchingMailbox) {
        publish("");
      }
      if (typeof options.onView === "function") {
        options.onView();
      }
      return Promise.resolve();
    }
    return Promise.resolve()
      .then(() => api.message.list({
        view: mailboxId.startsWith("sf:")
          ? { kind: "smart", id: mailboxId }
          : { kind: "mailbox", id: mailboxId },
      }))
      .then((data) => paintReply(data, mine))
      .then(() => {
        if (mine === generation && typeof options.onView === "function") {
          options.onView();
        }
      })
      .catch(() => {
        failPaint(mine);
      });
  }

  function showSearch(query, data, flags) {
    const mine = generation + 1;
    generation = mine;
    searchQuery = typeof query === "string" ? query : "";
    mailboxId = "";
    applyMailbox("");
    selected = "";
    shown = [];
    lastShown = [];
    scrollMailbox = "";
    if (searchQuery === "") {
      if (table) {
        table.select(null);
        table.setData([]);
      }
      publish("");
      if (typeof options.onView === "function") {
        options.onView();
      }
      return Promise.resolve();
    }
    if (data) {
      return Promise.resolve(paintReply(data, mine)).then(() => {
        if (mine === generation && typeof options.onView === "function") {
          options.onView();
        }
      });
    }
    const labels = typeof options.iconLabels === "function" ? options.iconLabels() : options.iconLabels;
    const view = { kind: "search", query: queryWithMarkLabels(searchQuery, labels) };
    if (flags && typeof flags === "object") {
      view.caseSensitive = flags.caseSensitive === true;
      view.includeArchive = flags.includeArchive !== false;
      view.includeJunk = flags.includeJunk !== false;
    }
    return Promise.resolve()
      .then(() => api.message.list({ view }))
      .then((reply) => paintReply(reply, mine))
      .then(() => {
        if (mine === generation && typeof options.onView === "function") {
          options.onView();
        }
      })
      .catch(() => {
        failPaint(mine);
      });
  }

  if (typeof api.on === "function") {
    stopEvents = api.on("mail.messages_changed", (payload) => {
      if (searchQuery !== "") {
        hold.request(() => {
          if (typeof options.onSearchChange === "function") {
            options.onSearchChange();
          }
        });
        return;
      }
      if (mailboxId === "") {
        return;
      }
      if (mailboxId.startsWith("sf:")) {
        hold.request(() => {
          void open(mailboxId);
        });
        return;
      }
      if (accountId === "" || !payload || payload.accountId !== accountId) {
        return;
      }
      hold.request(() => {
        void open(mailboxId);
      });
    });
  }

  async function refreshList() {
    if (searchQuery !== "") {
      if (typeof options.onSearchChange === "function") await options.onSearchChange();
    } else if (mailboxId !== "") {
      await open(mailboxId);
    }
    if (table && typeof table.refit === "function") await table.refit();
    paintNav();
  }

  function navigate(action) {
    const page = action === "pagePrev" || action === "pageNext"
      ? (table && typeof table.pageCount === "function" ? table.pageCount() : 1)
      : 1;
    const id = navTarget(ids(), selected, action, page);
    if (id) chooseMessage(id);
  }

  async function exportList(format) {
    const byId = new Map(shown.map((row) => [row.id, row]));
    const rows = ids().map((id) => byId.get(id)).filter(Boolean).map((row) => ({
      from: row.from,
      to: row.to,
      subject: row.subject,
      preview: row.preview,
      receivedAt: row.receivedAt,
      seen: row.seen === true,
      flagged: row.flagged === true,
      size: formatCompactSize(row.size),
      hasAttachment: row.hasAttachment === true,
    }));
    try {
      await saveListExport(api, options.host, "messages", format, rows,
        ["from", "to", "subject", "preview", "receivedAt", "seen", "flagged", "size", "hasAttachment"],
        ["From", "To", "Subject", "Preview", "Time", "Read", "Flagged", "Size", "Attachment"]);
    } catch (err) {
      if (typeof options.onError === "function") options.onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  if (options.footer) {
    footerEl = mountBar(options.footer, dbNavigator({
      label: "Message navigation",
      noun: "message",
      onRefresh: () => void refreshList(),
      onNav: navigate,
      menu: options.menu || { open() {} },
      onExport: (format) => void exportList(format),
    }, doc));
    paintNav();
  }

  if (keys && typeof keys.setScope === "function") {
    const onFocus = () => keys.setScope("list");
    const onBlur = (event) => {
      const next = event.relatedTarget;
      if (!(next instanceof Node) || !pane.contains(next)) {
        keys.setScope("workspace");
      }
    };
    host.addEventListener("focusin", onFocus);
    host.addEventListener("focusout", onBlur);
    stops.push(() => {
      host.removeEventListener("focusin", onFocus);
      host.removeEventListener("focusout", onBlur);
    });
  }
  if (keys && typeof keys.register === "function") {
    const page = () => (table && typeof table.pageCount === "function" ? table.pageCount() : 1);
    stops.push(keys.register({ id: "list.next", scope: "list", chords: [["j"]], run: () => move(1) }));
    stops.push(keys.register({ id: "list.prev", scope: "list", chords: [["k"]], run: () => move(-1) }));
    stops.push(keys.register({ id: "list.pageNext", scope: "list", chords: [["PageDown"]], run: () => move(page()) }));
    stops.push(keys.register({ id: "list.pagePrev", scope: "list", chords: [["PageUp"]], run: () => move(-page()) }));
    stops.push(keys.register({ id: "list.home", scope: "list", chords: [["Home"]], run: () => moveTo(0) }));
    stops.push(keys.register({ id: "list.end", scope: "list", chords: [["End"]], run: () => moveTo(1e6) }));
    stops.push(keys.register({ id: "list.open", scope: "list", chords: [["Enter"]], run: () => choose() }));
    stops.push(keys.register({ id: "list.openTab", scope: "list", chords: [["Ctrl+Enter"]], run: () => openTab() }));
    const act = (name) => () => {
      if (options.actions && typeof options.actions[name] === "function") {
        void options.actions[name]();
      }
    };
    stops.push(keys.register({ id: "list.archive", scope: "list", chords: [["e"]], run: act("archive") }));
    stops.push(keys.register({ id: "list.delete", scope: "list", chords: [["#"], ["Delete"]], run: act("remove") }));
    stops.push(keys.register({ id: "list.move", scope: "list", chords: [["m"]], run: act("move") }));
    stops.push(keys.register({ id: "list.flag", scope: "list", chords: [["s"], ["*"]], run: act("toggleFlag") }));
    stops.push(keys.register({ id: "list.unread", scope: "list", chords: [["Shift+U"]], run: act("markUnread") }));
    stops.push(keys.register({ id: "list.read", scope: "list", chords: [["Shift+I"]], run: act("markSeen") }));
  }

  function clearMarkRead() {
    if (markReadTimer) {
      clearTimeout(markReadTimer);
      markReadTimer = 0;
    }
  }

  function armMarkRead(id) {
    clearMarkRead();
    if (markReadMs <= 0 || typeof id !== "string" || id === "") {
      return;
    }
    if (heldUnread !== "" && heldUnread === id) {
      return;
    }
    const row = shown.find((item) => item && item.id === id);
    armMarkReadRow(row, id, true);
  }

  function armMarkReadRow(row, id, requireSelected) {
    if (markReadMs <= 0 || !row || row.seen === true) {
      return;
    }
    markReadTimer = setTimeout(() => {
      markReadTimer = 0;
      if (requireSelected && selected !== id) {
        return;
      }
      if (options.actions && typeof options.actions.markRead === "function") {
        void Promise.resolve(options.actions.markRead(row)).then(() => {
          if (table && typeof table.setData === "function") {
            void Promise.resolve(table.setData(shown)).then(() => fitFlagColumn());
          }
        });
      }
    }, markReadMs);
  }

  if (api.prefs && typeof api.prefs.get === "function") {
    void Promise.resolve(api.prefs.get()).then((prefs) => {
      const value = prefs && prefs.mail && prefs.mail.markReadMs;
      if (Number.isInteger(value) && value >= 0 && value <= 60000) {
        markReadMs = value;
      }
      if (selected !== "") {
        armMarkRead(selected);
      }
    }).catch(() => {});
  }

  return {
    open,
    showSearch,
    mailboxId() {
      return mailboxId;
    },
    selectedRows,
    selectedRow,
    holdUnread() {
      heldUnread = selected;
      clearMarkRead();
    },
    openActions(anchor) {
      const row = shown.find((item) => item && item.id === selected) || { marks: [] };
      openRadialMenu(anchor, row, {
        actions: typeof options.mailMenu === "function" ? options.mailMenu() : undefined,
        onMark(name, on) {
          void setMessageMark(row, name, on);
        },
      });
    },
    searching() {
      return searchQuery !== "";
    },
    setMarkFilter(pressed) {
      markPressed = Array.isArray(pressed) ? pressed.filter((name) => typeof name === "string") : [];
      applyMarkFilter();
      if (table) {
        selectShown(shown, false, null);
      }
    },
    threaded() {
      return threadedNow();
    },
    listMode() {
      return listModeNow();
    },
    viewKey() {
      return currentViewKey();
    },
    setThreaded(on) {
      return this.setListMode(on === true ? "threaded" : "unthreaded");
    },
    setListMode(mode) {
      const next = mode === "threaded" || mode === "date" || mode === "domain" ? mode : "unthreaded";
      const key = currentViewKey();
      if (key === "" || listModeNow() === next) {
        return Promise.resolve();
      }
      const wasGrouped = groupedNow();
      const save = typeof options.saveListMode === "function"
        ? options.saveListMode(key, next)
        : (typeof options.saveThreaded === "function" ? options.saveThreaded(key, next === "threaded") : undefined);
      return Promise.resolve(save).then(() => {
        const willGroup = next === "date" || next === "domain";
        if (table && wasGrouped !== willGroup) {
          table.destroy();
          table = null;
        }
        pinchOnShow = willGroup;
        if (!table) {
          return show(rawRows);
        }
        shown = ordered(rawRows);
        return Promise.resolve(table.setData(shown)).then(() => {
          fitFlagColumn();
          syncHeaderSort();
          if (pinchOnShow && typeof table.openOnly === "function") {
            pinchOnShow = false;
            table.openOnly(keptGroup(shown), true);
          }
          return selectShown(shown, false, null);
        });
      });
    },
    expandGroups() {
      if (groupedNow() && table && typeof table.expandAll === "function") {
        table.expandAll();
      }
    },
    collapseGroups() {
      if (groupedNow() && table && typeof table.collapseAll === "function") {
        table.collapseAll();
      }
    },
    hasId(id) {
      return typeof id === "string" && id !== "" && shown.some((row) => row && row.id === id);
    },
    selectId(id) {
      if (typeof id !== "string" || id === "") {
        return;
      }
      selected = id;
      picked = [id];
      paintPicked();
      savePlace({ selected });
      publish(id);
    },
    armRow(row) {
      clearMarkRead();
      if (!row || typeof row.id !== "string" || row.id === "") {
        return;
      }
      armMarkReadRow(row, row.id, false);
    },
    refreshIcons() {
      if (table && typeof table.reformat === "function") {
        table.reformat();
      }
    },
    setZoom(widthScale, fontScale) {
      listScale = { width: widthScale, font: fontScale };
      if (table && typeof table.setScale === "function") {
        table.setScale(widthScale, fontScale);
      }
    },
    stop() {
      generation += 1;
      clearMarkRead();
      heldUnread = "";
      mailboxId = "";
      searchQuery = "";
      accountId = "";
      selected = "";
      picked = [];
      lastShown = [];
      hold.stop();
      if (typeof stopEvents === "function") {
        stopEvents();
        stopEvents = null;
      }
      for (const stop of stops) {
        if (typeof stop === "function") {
          stop();
        }
      }
      stops.length = 0;
      if (rowMenu) {
        rowMenu.stop();
        rowMenu = null;
      }
      if (table) {
        table.destroy();
        table = null;
      }
      paintNav();
    },
  };
}
