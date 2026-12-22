/* K-Q8, K-Q11: Settings → Accounts list, the first Tabulator table. Columns:
   the number, the color swatch with the account icon (not sortable), Name,
   JMAP, IMAP, SMTP, then one read-only checkbox per feature with the main
   nav icon as its header.
   Rows are grouped by server (accountServer) and the footer counts them.
   A box is on when the stored capabilities (K-Q10) include it and the
   account syncs it.
   Files uses syncFiles the same way (K-Q18). Absent means on. */
import { clampWidth } from "../common/column-widths.js";
import { appliedIcons, iconClass, iconNode } from "../common/icons/registry.js";
import { formatInstant } from "../formats.js";
import { accountSwatch } from "./account-icon.js";

export const FEATURES = [
  { key: "mail", section: "mail", title: "Mail", fallback: iconClass("accounts.column.mail"), cap: "mail", flag: "syncMail" },
  { key: "contacts", section: "contacts", title: "Contacts", fallback: iconClass("nav.contacts"), cap: "contacts", flag: "syncContacts" },
  { key: "calendars", section: "calendars", title: "Calendars", fallback: iconClass("nav.calendars"), cap: "calendars", flag: "syncCalendars" },
  { key: "files", section: "files", title: "Files", fallback: iconClass("nav.files"), cap: "files", flag: "syncFiles" },
];

/* Protocol columns (K-Q11, header-row round): JMAP is on when the account
   has saved capabilities, which come from its JMAP session (K-Q10). IMAP and
   SMTP are on only when the saved list names them; nothing detects them yet. */
export const PROTOCOLS = [
  { key: "jmap", title: "JMAP", cap: null },
  { key: "imap", title: "IMAP", cap: "imap" },
  { key: "smtp", title: "SMTP", cap: "smtp" },
];

export function protocolOn(protocol, caps) {
  if (!Array.isArray(caps)) {
    return false;
  }
  return protocol.cap === null ? true : caps.includes(protocol.cap);
}

/* The nav button's live icon classes (user overrides included). */
export function navIconClass(feature, documentRef = globalThis.document) {
  const icon = documentRef.querySelector(`.nav-buttons [data-section="${feature.section}"] i[data-icon-definition], [data-rail="${feature.section}"] i[data-icon-definition]`);
  const value = icon ? icon.getAttribute("data-icon-definition") : "";
  return value || feature.fallback;
}

/* Whether a feature box is on: stored capability (K-Q10; null: unknown,
   treated as off) and the account's sync flag. */
export function featureOn(account, feature, caps) {
  const capable = Array.isArray(caps) && caps.includes(feature.cap);
  if (!capable) {
    return false;
  }
  return feature.flag ? account[feature.flag] !== false : true;
}

/* K-Q10: the feature tooltip, date plus timeSeconds in the profile zone,
   or `Not checked yet`. */
export function checkedTitle(iso, timeZone) {
  const ms = typeof iso === "string" ? Date.parse(iso) : Number.NaN;
  if (!Number.isFinite(ms)) {
    return "Not checked yet";
  }
  const zone = typeof timeZone === "string" && timeZone !== "" ? timeZone : "America/Vancouver";
  const date = formatInstant(ms, "date", { zone });
  const time = formatInstant(ms, "timeSeconds", { zone });
  if (date === "" || time === "") {
    return "Not checked yet";
  }
  return `Checked ${date} ${time}`;
}

export const NO_SERVER = "(no server)";

/* Host of a session URL (TABULATOR.md Table look). "(no server)" when the
   URL is empty or does not parse. accountServer chooses which host to show. */
export function serverGroup(sessionUrl) {
  const text = typeof sessionUrl === "string" ? sessionUrl.trim() : "";
  if (text === "") {
    return NO_SERVER;
  }
  let url;
  try {
    url = new URL(text);
  } catch {
    return NO_SERVER;
  }
  if (url.hostname === "") {
    return NO_SERVER;
  }
  return url.hostname;
}

/* The table's server: the JMAP session host when that row is on, otherwise
   the IMAP host, then the SMTP host. A row that is off (flag false) is
   skipped. Absent means on. "(no server)" when none of those is set. */
function endpointHost(account, prefix) {
  if (!account || account[`${prefix}On`] === false) return "";
  const host = account[`${prefix}Host`];
  return typeof host === "string" ? host.trim() : "";
}

export function accountServer(account) {
  if (!account || typeof account !== "object") return NO_SERVER;
  if (account.sessionOn !== false) {
    const host = serverGroup(account.sessionUrl);
    if (host !== NO_SERVER) return host;
  }
  const imap = endpointHost(account, "imap");
  if (imap) return imap;
  const smtp = endpointHost(account, "smtp");
  if (smtp) return smtp;
  return NO_SERVER;
}

/* The footer: "1 account", "3 accounts". */
export function accountCountText(count) {
  return count === 1 ? "1 account" : `${count} accounts`;
}

/* A group header row: chevron toggle, the host, and a count badge, built
   with textContent. The chevron is Disclosure and turns when the group opens. */
export function serverGroupHeader(value, count, documentRef = globalThis.document) {
  const toggle = documentRef.createElement("span");
  toggle.className = "pav-group-toggle";
  toggle.setAttribute("aria-hidden", "true");
  const chevron = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef }) || documentRef.createElement("i");
  chevron.setAttribute("aria-hidden", "true");
  toggle.append(chevron);
  const span = documentRef.createElement("span");
  span.className = "pav-group-label";
  span.textContent = value;
  const num = documentRef.createElement("span");
  num.className = "pav-group-count";
  num.textContent = String(count);
  num.dataset.pavTip = accountCountText(count);
  const wrap = documentRef.createElement("span");
  wrap.className = "pav-group";
  wrap.append(toggle, span, num);
  return wrap;
}

export function accountRows(accounts, timeZone) {
  return accounts.map((account) => {
    const caps = Array.isArray(account.capabilities) ? account.capabilities : null;
    const row = {
      id: account.id,
      name: account.name || account.id,
      number: account.number || "",
      server: accountServer(account),
      email: typeof account.email === "string" ? account.email : "",
      account,
      marks: Array.isArray(account.marks) ? account.marks : [],
      checked: checkedTitle(account.capabilitiesChecked, timeZone),
    };
    for (const protocol of PROTOCOLS) {
      row[protocol.key] = protocolOn(protocol, caps);
    }
    for (const feature of FEATURES) {
      row[feature.key] = featureOn(account, feature, caps);
    }
    return row;
  });
}

function headerIcon(feature, documentRef) {
  const span = documentRef.createElement("span");
  const icon = documentRef.createElement("i");
  icon.className = `icon ${navIconClass(feature, documentRef)}`;
  icon.setAttribute("aria-hidden", "true");
  span.dataset.pavTip = feature.title;
  span.setAttribute("aria-label", feature.title);
  span.append(icon);
  return span;
}

function checkbox(on, label, documentRef) {
  const box = documentRef.createElement("input");
  box.type = "checkbox";
  box.checked = on;
  box.disabled = true;
  box.setAttribute("aria-label", label);
  return box;
}

/* TABULATOR.md Header row: title + 2 px gap + sort icon + padding, no clipping. */
export const PROTOCOL_WIDTH = 100; /* fallback; createTable fitTitles widens to the measured title */
export const FEATURE_WIDTH = 68;

/* K-Q12: the pane is never narrower than the fixed columns plus Name's
   minimum, so every column stays visible without a horizontal scrollbar. */
export function tableMinWidth(columns) {
  return columns
    .filter((c) => c.visible !== false)
    .reduce((sum, c) => sum + (Number.isFinite(c.width) ? c.width : c.minWidth || 0), 0);
}

/* K-Q12: the CSV columns, in order. Nothing else is exported. */
export const EXPORT_FIELDS = ["number", "name", "server", "jmap", "imap", "smtp", "mail", "contacts", "calendars", "files", "email"];

/* The fields a Tabulator CSV download takes from these columns. */
export function exportFields(columns) {
  return columns
    .filter((c) => (c.visible === false ? c.download === true : c.download !== false))
    .map((c) => c.field);
}

const yesNo = (value) => (value === true ? "yes" : "no");

/* Columns the chooser lists (TABULATOR.md Column chooser); Name is locked. */
export const CHOOSER_COLUMNS = [
  { field: "number", title: "Number" },
  { field: "account", title: "Icon" },
  { field: "name", title: "Name", locked: true },
  ...PROTOCOLS.map((p) => ({ field: p.key, title: p.title })),
  ...FEATURES.map((f) => ({ field: f.key, title: f.title })),
];

/* Stored hidden fields, keeping only known, unlocked chooser fields. */
export function cleanHidden(hidden) {
  const allowed = new Set(CHOOSER_COLUMNS.filter((c) => !c.locked).map((c) => c.field));
  return Array.isArray(hidden) ? [...new Set(hidden.filter((f) => allowed.has(f)))] : [];
}

/* A read-only checkbox column (TABULATOR.md Header row): tri-state sort,
   footer checked count, last-checked tooltip, yes/no in the CSV. */
function checkColumn(field, title, width, titleFormatter, documentRef, extraClass = "") {
  return {
    title,
    ...(titleFormatter ? { titleFormatter } : {}),
    field,
    hozAlign: "center",
    cssClass: extraClass ? `pav-col-check ${extraClass}` : "pav-col-check",
    sorter: "boolean",
    accessorDownload: yesNo,
    bottomCalc: (values) => values.filter((v) => v === true).length,
    width,
    resizable: true,
    formatter: (cell) => {
      const wrap = documentRef.createElement("span");
      wrap.className = "accounts-feature-cell";
      wrap.dataset.pavTip = cell.getRow().getData().checked || "Not checked yet";
      wrap.append(checkbox(cell.getValue() === true, `${title} for ${cell.getRow().getData().name}`, documentRef));
      return wrap;
    },
  };
}

/* Saved widths for resizable fixed columns only. Name stretches and is not
   saved: dragging it moves the fixed column beside it, and that width is
   what is stored. Whole px from 30 to 4000. */
export const WIDTH_FIELDS = ["number", ...PROTOCOLS.map((p) => p.key), ...FEATURES.map((f) => f.key)];

export function cleanWidths(widths) {
  const out = {};
  if (widths && typeof widths === "object" && !Array.isArray(widths)) {
    for (const field of WIDTH_FIELDS) {
      const value = clampWidth(widths[field]);
      if (value !== null) {
        out[field] = value;
      }
    }
  }
  return out;
}

/* Fields whose header width is measured at runtime (no saved width). */
export function fitTitleFields(widths = {}) {
  const saved = cleanWidths(widths);
  return WIDTH_FIELDS.filter((f) => f !== "number" && !(f in saved));
}

export function accountColumns(documentRef = globalThis.document, hidden = [], widths = {}) {
  const off = new Set(cleanHidden(hidden));
  const saved = cleanWidths(widths);
  const columns = [
    {
      title: "#",
      titleDownload: "Number",
      field: "number",
      width: 60,
      resizable: true,
      hozAlign: "center",
      cssClass: "pav-col-center",
      /* K-Q11: the footer shows the account count under #. */
      bottomCalc: (values) => values.length,
      sorter: "string",
      formatter: (cell) => {
        const num = documentRef.createElement("span");
        num.className = "accounts-tree-number";
        num.textContent = cell.getValue();
        return num;
      },
    },
    {
      title: "Account icon",
      titleFormatter: () => "",
      field: "account",
      width: 44,
      resizable: false,
      cssClass: "pav-col-divider-left",
      download: false,
      headerSort: false,
      formatter: (cell) => accountSwatch(cell.getValue(), documentRef),
    },
    {
      title: "Name",
      field: "name",
      widthGrow: 1,
      minWidth: 120,
      resizable: true,
      sorter: "string",
      formatter: (cell) => {
        const span = documentRef.createElement("span");
        span.className = "accounts-name-cell";
        span.textContent = cell.getValue();
        return span;
      },
    },
    { title: "Server", field: "server", visible: false, download: true },
  ];
  for (const protocol of PROTOCOLS) {
    columns.push(checkColumn(protocol.key, protocol.title, PROTOCOL_WIDTH, null, documentRef, protocol.key === "jmap" ? "pav-col-divider-left" : ""));
  }
  for (const feature of FEATURES) {
    columns.push(checkColumn(feature.key, feature.title, FEATURE_WIDTH, () => headerIcon(feature, documentRef), documentRef, feature.key === "mail" ? "pav-col-divider-left" : ""));
  }
  for (const column of columns) {
    if (off.has(column.field)) {
      column.visible = false;
    }
    if (column.field in saved) {
      column.width = saved[column.field];
      column.lockWidth = true;
    }
  }
  columns.push({ title: "Email", field: "email", visible: false, download: true });
  return columns;
}

/* K-Q12 navigator state lives in the shared module footer (D-10). */
export { navState, navTarget } from "../common/module-bar.js";

/* D-10 Clone: every field except the username, the password, the id and
   number (Add assigns them), and the capabilities (they belong to the
   credentials). The account rows never carry a secret. */
export const CLONE_DROPPED = ["id", "number", "username", "secret", "password", "capabilities", "capabilitiesChecked"];

export function cloneAccount(account) {
  const copy = {};
  for (const [key, value] of Object.entries(account || {})) {
    if (!CLONE_DROPPED.includes(key)) {
      copy[key] = value;
    }
  }
  const name = typeof copy.name === "string" && copy.name !== "" ? copy.name : (account && account.id) || "";
  copy.name = name ? `${name} (copy)` : "";
  return copy;
}

/* D-10 search: case-insensitive substring over name, number, email,
   username, and the server label. A blank query keeps every row. */
export function accountMatches(row, query) {
  const q = String(query || "").trim().toLowerCase();
  if (q === "") {
    return true;
  }
  const account = row.account || {};
  return [row.name, row.number, row.email, account.username, row.server]
    .some((value) => typeof value === "string" && value.toLowerCase().includes(q));
}

/* D-10 Export: the CSV text for rows in display order, EXPORT_FIELDS only
   (no username, no secret). A cell starting with = + - @ gets a leading
   apostrophe so a spreadsheet does not run it as a formula. */
export const EXPORT_TITLES = ["Number", "Name", "Server", "JMAP", "IMAP", "SMTP", "Mail", "Contacts", "Calendars", "Files", "Email"];

function csvCell(value) {
  let text = typeof value === "boolean" ? yesNo(value) : String(value ?? "");
  if (/^[=+\-@]/.test(text)) {
    text = `'${text}`;
  }
  return /[",\r\n]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
}

export function accountsCsv(rows) {
  const lines = [EXPORT_TITLES.map(csvCell).join(",")];
  for (const row of rows) {
    lines.push(EXPORT_FIELDS.map((field) => csvCell(row[field])).join(","));
  }
  return `${lines.join("\r\n")}\r\n`;
}
