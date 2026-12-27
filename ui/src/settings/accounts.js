import { formatInstant } from "../formats.js";
import { postStatus } from "../common/status.js";
import { keepSelected, shownIds } from "../common/row-select.js";
import { createFilterStrip, wrapFilterCaret } from "../common/filter-strip.js";
import { createSearch, mountSearchOnBar, clampSearchHistory } from "../common/search.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../common/saved-searches.js";
import { hasMarks, marksOf, toggleMark } from "../common/marks.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { createTable, INDICATOR_WIDTH } from "../common/table.js";
import { appliedIcons, iconNode, resolveIcon } from "../common/icons/registry.js";
import { storeSvgText } from "../common/icons/store-svg.js";
import { accountSwatch } from "./account-icon.js";
import { dbNavigator, detailFooter, moduleToolbar, mountBar, paintFooterNav, placeBarTitle, tableNavAction } from "../common/module-bar.js";
import { saveListExport } from "../common/list-export.js";
import { accountDocument, accountFromText } from "./account-transfer.js";
import { openColumnChooser } from "../common/column-chooser.js";
import { cleanOrder, orderColumns } from "./split-table.js";
import {
  accountColumns,
  accountMatches,
  accountRows,
  EXPORT_FIELDS,
  EXPORT_TITLES,
  CHOOSER_COLUMNS,
  cleanHidden,
  cleanWidths,
  fitTitleFields,
  WIDTH_FIELDS,
  cloneAccount,
  navTarget,
  serverGroupHeader,
  tableMinWidth,
} from "./accounts-table.js";

export function createAccountsView(api, root, options = {}) {
  let table = null;
  let footerEl = null;
  let detailEl = null;
  let toolbarEl = null;
  /* D-10: the toolbar search text. */
  let query = "";
  let markPressed = [];
  let strip = null;
  let accountSearch = null;
  let savedSearches = clampSavedSearches(options.savedSearches);
  let searchHistory = clampSearchHistory(options.searchHistory);
  let rowMenu = null;
  let filterToggle = null;
  /* K-Q10: an unsaved form keeps its last verified Test and sends it on Add. */
  let formCaps = null;
  const timeZone = () => (typeof options.timeZone === "function" ? options.timeZone() : options.timeZone);
  /* K-Q7: the inline note after Detect or Test saved the session URL. */
  let urlNote = "";
  let accounts = [];
  let selectedId = null;
  let lastShown = [];
  let blankForm = false;
  let returnId = null;
  let saving = false;
  let testPending = false;
  let testResult = { ok: false, capabilities: [], error: "" };
  /* IMAP/SMTP Test has no server call. These lines replace the JMAP result. */
  let probeLines = null;
  const TEST_WAIT_MS = 30000;
  /* Elapsed Test time, and server counts from cache.usage when that read has them. */
  let accessMs = null;
  let serviceCounts = null;
  let formError = "";
  let signatureRows = [];
  let signatureDefaults = [];
  let signatureIdentities = [];
  /* Email follows the username until the field is edited. */
  let email = "";
  let emailTouched = false;
  let detectPending = false;
  let detectResult = { text: "", error: "" };
  const formState = {
    name: "",
    displayName: "",
    groupName: "",
    organization: "",
    replyAddress: "",
    sessionUrl: "",
    apiUrl: "",
    apiUrlDetected: "",
    username: "",
    secret: "",
    color: "#2a7",
    icon: "",
    kind: "jmap",
    auth: "basic",
    syncMail: true,
    syncContacts: true,
    syncCalendars: true,
    syncFiles: true,
    fetchBodies: "recent",
    enabled: true,
    caFile: "",
    caOn: null,
    mailVia: "jmap",
    sessionOn: null,
    apiOn: null,
    imapOn: null,
    smtpOn: null,
    imapHost: "",
    imapPort: "",
    imapSecurity: "ssl",
    smtpHost: "",
    smtpPort: "",
    smtpSecurity: "ssl",
  };
  const empty = { ...formState, email: "" };
  let baseline = empty;

  // Compare editable fields, not the derived routing flags or test results.
  // Never copy a typed password into the baseline.
  function changes() {
    const fields = Object.keys(formState).filter((key) =>
      key !== "kind" && key !== "mailVia" && formState[key] !== baseline[key]);
    if (effectiveEmail() !== baseline.email) fields.push("email");
    return fields;
  }

  function appearancePatch(fields) {
    if (!selectedId || !fields.length || fields.some((key) => key !== "color" && key !== "icon")) return null;
    return Object.fromEntries(fields.map((key) => [key, formState[key]]));
  }

  function draftState() {
    const fields = changes();
    const pending = (blankForm && Boolean(returnId)) || fields.length > 0;
    const idle = !saving && !detectPending && !testPending;
    const save = idle && pending && (Boolean(appearancePatch(fields)) || isSaveReady());
    return {
      save, cancel: idle && pending,
      saveTip: pending && idle && !save && switchOn("#account-session-on") && !testResult.ok
        ? "Test the account before saving" : "Save",
    };
  }

  function cancel() {
    const id = selectedId || returnId;
    if (id && accounts.some((account) => account.id === id)) {
      selectAccount(id);
      return;
    }
    clearForm();
    clearSecretField();
    paintTree();
    paintForm();
    paintNavState();
  }

  function textContent(el, text) {
    if (el) {
      el.textContent = typeof text === "string" ? text : String(text ?? "");
    }
  }

  function clearForm() {
    email = "";
    emailTouched = false;
    formCaps = null;
    detectResult = { text: "", error: "" };
    formState.name = "";
    formState.displayName = "";
    formState.groupName = "";
    formState.organization = "";
    formState.replyAddress = "";
    formState.sessionUrl = "";
    formState.apiUrl = "";
    formState.apiUrlDetected = "";
    formState.username = "";
    formState.secret = "";
    formState.color = "#2a7";
    formState.icon = "";
    urlNote = "";
    formState.kind = "jmap";
    formState.auth = "basic";
    formState.syncMail = true;
    formState.syncContacts = true;
    formState.syncCalendars = true;
    formState.syncFiles = true;
    formState.fetchBodies = "recent";
    accessMs = null;
    serviceCounts = null;
    formState.enabled = true;
    formState.caFile = "";
    formState.caOn = null;
    formState.mailVia = "jmap";
    formState.sessionOn = null;
    formState.apiOn = null;
    formState.imapOn = null;
    formState.smtpOn = null;
    formState.imapHost = "";
    formState.imapPort = "";
    formState.imapSecurity = "ssl";
    formState.smtpHost = "";
    formState.smtpPort = "";
    formState.smtpSecurity = "ssl";
    selectedId = null;
    blankForm = false;
    baseline = empty;
    testResult = { ok: false, capabilities: [], error: "" };
    probeLines = null;
    formError = "";
  }

  function selectedAccount() {
    return accounts.find((a) => a.id === selectedId) || null;
  }

  function formValue(key) {
    return formState[key];
  }

  function looksLikeEmail(value) {
    return typeof value === "string" && /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(value.trim());
  }

  /* The Email field follows the username until the user types in it. */
  function effectiveEmail() {
    if (emailTouched) {
      return email;
    }
    return looksLikeEmail(formState.username) ? formState.username.trim() : email;
  }

  function portOk(port) {
    return Number.isInteger(port) && port >= 1 && port <= 65535;
  }

  /* The port shown beside a JMAP URL. https with no port is 443. */
  function urlPort(url) {
    try {
      const parsed = new URL(url);
      if (parsed.protocol !== "https:") return "";
      return parsed.port ? Number(parsed.port) : 443;
    } catch {
      return "";
    }
  }

  function urlWithPort(url, port) {
    try {
      const parsed = new URL(url);
      parsed.port = !portOk(port) || port === 443 ? "" : String(port);
      return parsed.toString();
    } catch {
      return url;
    }
  }

  function flagOr(flag, present) {
    if (flag === true || flag === false) return flag;
    return Boolean(present);
  }

  function fieldFilled(id) {
    const el = root.querySelector(id);
    return Boolean(el && String(el.value).trim() !== "");
  }

  /* A server row is on only when every value is filled and the user has not
     turned it off. An incomplete row stays off and cannot be checked. */
  function paintSwitch(id, key, complete) {
    const box = root.querySelector(id);
    if (!box) return;
    box.disabled = !complete;
    box.checked = complete && flagOr(formValue(key), true);
  }

  function boxOn(id, flag, present) {
    const el = root.querySelector(id);
    if (el) return el.checked;
    return flagOr(flag, present);
  }

  /* One line after Test. Counts stay off the line until cache.usage has an integer. */
  function serviceSentence(available, noun, count) {
    if (accessMs == null || !available) return "";
    const seconds = accessMs / 1000;
    const shown = seconds < 10 ? seconds.toFixed(1) : String(Math.round(seconds));
    let line = `Accessed in ${shown}s`;
    if (Number.isInteger(count) && count >= 0) {
      line += `, ${count.toLocaleString("en-US")} ${count === 1 ? noun.one : noun.many}`;
    }
    return line;
  }

  function clearServerFields() {
    formState.sessionUrl = "";
    formState.apiUrl = "";
    formState.apiUrlDetected = "";
    formState.sessionOn = false;
    formState.apiOn = false;
    formState.imapOn = false;
    formState.smtpOn = false;
    formState.imapHost = "";
    formState.imapPort = "";
    formState.imapSecurity = "ssl";
    formState.smtpHost = "";
    formState.smtpPort = "";
    formState.smtpSecurity = "ssl";
    formState.mailVia = "jmap";
    formState.kind = kindForStore();
  }

  function readPort(value) {
    if (typeof value !== "string" || value.trim() === "") return "";
    const n = Number(value);
    return portOk(n) ? n : "";
  }

  function securityOk(value) {
    return value === "ssl" || value === "starttls";
  }

  function endpointReady(host, port, security) {
    return typeof host === "string" && host.trim() !== "" && portOk(port) && securityOk(security);
  }

  function imapReady() {
    return endpointReady(formState.imapHost, formState.imapPort, formState.imapSecurity);
  }

  function smtpReady() {
    return endpointReady(formState.smtpHost, formState.smtpPort, formState.smtpSecurity);
  }

  /* A server row counts only while its checkbox is on. */
  function switchOn(id) {
    const el = root.querySelector(id);
    return Boolean(el && el.checked && !el.disabled);
  }

  /* A blank password is fine when the selected account has one saved.
     JMAP, IMAP, or SMTP is enough. The session row has to be on. */
  function isTestReady() {
    const username = typeof formState.username === "string" ? formState.username.trim() : "";
    const creds = username !== "" && (Boolean(formState.secret) || Boolean(selectedId));
    if (!creds) return false;
    return switchOn("#account-session-on") || switchOn("#account-imap-on") || switchOn("#account-smtp-on");
  }

  function endpointPhrase(kind, host, port, security) {
    const mode = security === "starttls" ? "STARTTLS" : "SSL";
    return `${kind} ${host}:${port} ${mode}`;
  }

  /* One line per mail server. M-8 logs in; this pass only names them. */
  function mailServerLines() {
    const lines = [];
    if (switchOn("#account-imap-on")) {
      lines.push(endpointPhrase("IMAP", formState.imapHost, formState.imapPort, formState.imapSecurity));
    }
    if (switchOn("#account-smtp-on")) {
      lines.push(endpointPhrase("SMTP", formState.smtpHost, formState.smtpPort, formState.smtpSecurity));
    }
    return lines.join("\n");
  }

  function mailProbeLines() {
    return {
      mail: mailServerLines(),
      contacts: "CardDAV is not set.",
      calendars: "CalDAV is not set.",
      files: "WebDAV is not set.",
    };
  }

  /* One budget for the whole Test, including a redirect's second call. */
  function raceTest(work, deadline) {
    const left = deadline - Date.now();
    if (left <= 0) return Promise.resolve({ timedOut: true });
    let timer = 0;
    const timeout = new Promise((resolve) => {
      timer = setTimeout(() => resolve({ timedOut: true }), left);
    });
    return Promise.race([
      Promise.resolve(work).then((result) => ({ result }), (err) => ({ err })),
      timeout,
    ]).finally(() => clearTimeout(timer));
  }

  /* JMAP still needs a successful Test. IMAP and SMTP can be saved from the servers alone. */
  function isSaveReady() {
    if (!formState.name || formState.name.trim() === "") {
      return false;
    }
    if (formState.mailVia === "imap" && imapReady() && smtpReady() && formState.username &&
        (formState.secret || selectedId)) {
      return true;
    }
    if (!isTestReady()) {
      return false;
    }
    return testResult.ok;
  }

  function kindForStore() {
    const session = (formState.sessionUrl || "").trim();
    if (session.startsWith("https://")) return "jmap";
    if (formState.mailVia === "imap") return "imap";
    return "jmap";
  }

  function showBanner(err) {
    const banner = root.querySelector("#banner");
    if (banner) {
      banner.hidden = false;
      banner.textContent = err instanceof Error ? err.message : String(err ?? "");
    }
  }

  /* Date and time, unless the last click asked for Relative. The shell
     remembers that choice. A string option is only the starting value. */
  let stampKind = options.stampKind === "relative" ? "relative" : "datetime";

  function currentStampKind() {
    const fromOpt = typeof options.stampKind === "function" ? options.stampKind() : null;
    if (fromOpt === "relative" || fromOpt === "datetime") {
      return fromOpt;
    }
    return stampKind;
  }

  function paintHeader() {
    const header = root.querySelector("#accounts-form-header");
    if (!header) {
      return;
    }
    const selected = selectedAccount();
    const title = header.querySelector("#account-form-title");
    textContent(header.querySelector("#account-form-number"), selected && selected.number ? selected.number : "");
    const modified = selected && typeof selected.modified === "number" && Number.isFinite(selected.modified)
      ? selected.modified
      : null;
    if (!title) {
      return;
    }
    if (modified === null) {
      textContent(title, selected ? "" : "Add account");
      title.removeAttribute("aria-label");
      return;
    }
    const kind = currentStampKind();
    const when = formatInstant(modified, kind);
    textContent(title, when ? `Last Modified ${when}` : "Last Modified");
    title.setAttribute(
      "aria-label",
      kind === "relative"
        ? "Last modified, relative. Click for the date and time."
        : "Last modified, date and time. Click for relative.",
    );
  }

  function toggleStamp() {
    const selected = selectedAccount();
    if (!selected || typeof selected.modified !== "number") {
      return;
    }
    const next = currentStampKind() === "relative" ? "datetime" : "relative";
    stampKind = next;
    if (typeof options.onStampKind === "function") {
      options.onStampKind(next);
    }
    paintHeader();
  }

  function selectAccount(id) {
    formCaps = null;
    formError = "";
    const selected = accounts.find((a) => a.id === id);
    if (!selected) {
      return;
    }
    selectedId = id;
    returnId = id;
    blankForm = false;
    if (typeof options.saveTableSelected === "function") {
      options.saveTableSelected("accounts", id);
    }
    syncFormState(selected);
    detectResult = { text: "", error: "" };
    urlNote = "";
    clearSecretField();
    testResult = { ok: false, capabilities: [], error: "" };
    probeLines = null;
    accessMs = null;
    serviceCounts = null;
    if (table) {
      table.select(id);
      paintNavState();
    } else {
      paintTree();
    }
    paintHeader();
    paintForm();
  }

  /* K-Q8, K-Q12: the accounts table; a row click, the navigator, or Up and
     Down select a row and load the form. */
  function paintTree() {
    const treeEl = root.querySelector("#accounts-tree");
    if (!treeEl) {
      return;
    }
    if (accounts.length === 0) {
      if (table) {
        table.destroy();
        table = null;
      }
      treeEl.replaceChildren();
      const empty = document.createElement("p");
      empty.className = "accounts-empty";
      empty.textContent = "No accounts yet.";
      treeEl.append(empty);
      lastShown = [];
      return;
    }
    const rows = accountRows(accounts, timeZone());
    let created = false;
    let openingScroll = null;
    if (!table) {
      created = true;
      openingScroll = savedScroll();
      treeEl.replaceChildren();
      const columns = currentColumns();
      sizePane(columns);
      table = createTable(treeEl, {
        id: "accounts",
        indicator: true,
        onIndicatorHeader: (anchor) => chooseColumns(anchor),
        columns,
        data: rows,
        rowId: "id",
        onRowClick: (row) => {
          if (row.id !== selectedId) selectAccount(row.id);
        },
        groupBy: "server",
        keepGroupSelection: true,
        groupHeader: (value, count) => serverGroupHeader(value, count, document),
        groupOrder: (data) => [...new Set(data.map((row) => row.server))],
        select: true,
        filter: true,
        onRender: () => {
          paintNavState();
          sizePane(currentColumns());
        },
        fitTitles: fitTitleFields(savedWidths()),
        onWidths: () => sizePane(currentColumns()),
        onColumnResized,
        onColumnMoved,
        scroll: openingScroll,
        onScroll(pos) {
          if (typeof options.saveTableScroll === "function") {
            options.saveTableScroll("accounts", pos);
          }
        },
      });
      table.setScale(tableScale.width, tableScale.font);
      applyAccountFilter();
      if (!treeEl.dataset.keys) {
        treeEl.dataset.keys = "1";
        treeEl.addEventListener("keydown", onTreeKey);
      }
    } else {
      table.setData(rows);
    }
    if (!blankForm) {
      const shown = table && typeof table.ids === "function" ? shownIds(table.ids()) : shownIds(rows.map((row) => row.id));
      const next = keepSelected(shown, selectedId || "", lastShown.length > 0 ? lastShown : shown);
      lastShown = shown;
      if (next !== "" && next !== selectedId) {
        selectAccount(next);
      }
    }
    table.select(blankForm ? null : selectedId, { reveal: created ? !pinnedScroll(openingScroll) : false });
    paintNavState();
  }

  function savedScroll() {
    return typeof options.tableScroll === "function" ? options.tableScroll("accounts") : null;
  }

  function pinnedScroll(pos) {
    return Boolean(pos && (pos.top > 0 || pos.left > 0));
  }

  /* D-10: the module footer navigator, Export, and Clone follow the shown
     rows and the selection. */
  /* Column chooser (TABULATOR.md): hidden fields from preferences.ui.tables.accounts. */
  function hiddenColumns() {
    return cleanHidden(typeof options.tableHidden === "function" ? options.tableHidden("accounts") : []);
  }

  /* K-Q14 zoom in place: width scale = Shell x Accounts table, font scale =
     Accounts table (the root rem already carries Shell). */
  let tableScale = { width: 1, font: 1 };
  let restoringOrder = false;

  function savedWidths() {
    return cleanWidths(typeof options.tableWidths === "function" ? options.tableWidths("accounts") : {});
  }

  function savedOrder() {
    const raw = typeof options.tableOrder === "function" ? options.tableOrder("accounts") : [];
    return cleanOrder(raw, CHOOSER_COLUMNS.map((column) => column.field));
  }

  /* K-Q12: the pane minimum from the columns, with live widths (fitted or
     resized) for the fixed columns when the table has them; Name keeps its
     minWidth. */
  function sizePane(columns) {
    const pane = root.querySelector(".accounts-tree-pane");
    if (!pane) {
      return;
    }
    const live = table && typeof table.widths === "function" ? table.widths() : {};
    const sized = columns.map((c) => (c.field !== "name" && Number.isFinite(live[c.field]) ? { ...c, width: live[c.field] } : c));
    /* K-Q14: base (100%) widths, so zoom never moves the pane. */
    const bar = table && typeof table.scrollbarWidth === "function" ? table.scrollbarWidth() : 0;
    const panel = root.querySelector("#accounts-filter-panel");
    const stripWidth = panel?.getBoundingClientRect().width || 0;
    pane.style.minWidth = `${Math.ceil(tableMinWidth(sized) + INDICATOR_WIDTH + bar + stripWidth) + 2}px`;
  }

  function currentColumns() {
    return orderColumns(accountColumns(document, hiddenColumns(), savedWidths()), savedOrder());
  }

  function onColumnMoved(order) {
    if (restoringOrder || typeof options.saveTableOrder !== "function") {
      return;
    }
    options.saveTableOrder("accounts", cleanOrder(order, CHOOSER_COLUMNS.map((column) => column.field)));
  }

  function onColumnResized(field, width) {
    if (typeof options.saveTableWidths === "function") {
      const next = { ...savedWidths() };
      let write = false;
      if (WIDTH_FIELDS.includes(field)) {
        const kept = cleanWidths({ [field]: width })[field];
        if (kept !== undefined) {
          next[field] = kept;
          write = true;
        }
      } else if (table && typeof table.widths === "function") {
        /* Dragging Name moves the fixed column beside it. That column does
           not get its own columnResized, so save the live fixed widths. */
        const live = cleanWidths(table.widths());
        for (const name of WIDTH_FIELDS) {
          if (live[name] !== undefined && next[name] !== live[name]) {
            next[name] = live[name];
            write = true;
          }
        }
      }
      if (write) {
        options.saveTableWidths("accounts", next);
      }
    }
    sizePane(currentColumns());
  }

  function chooseColumns(anchor) {
    openColumnChooser(anchor, {
      label: "Account columns",
      placement: "below-right",
      columns: CHOOSER_COLUMNS,
      hidden: hiddenColumns(),
      onChange(hidden, field) {
        const next = cleanHidden(hidden);
        if (field === null) {
          /* Reset (TABULATOR.md): every column shown, the coded widths back, and the shipped order. */
          if (typeof options.saveTableWidths === "function") {
            options.saveTableWidths("accounts", {});
          }
          if (typeof options.saveTableOrder === "function") {
            options.saveTableOrder("accounts", []);
          }
          if (table && typeof table.setColumnOrder === "function") {
            restoringOrder = true;
            try {
              table.setColumnOrder(accountColumns(document).map((column) => column.field));
            } finally {
              restoringOrder = false;
            }
          }
          if (table) {
            for (const column of accountColumns(document)) {
              if (WIDTH_FIELDS.includes(column.field)) {
                table.setColumnWidth(column.field, column.width);
              }
            }
          }
        }
        if (typeof options.saveTableHidden === "function") {
          options.saveTableHidden("accounts", next);
        }
        if (table) {
          for (const column of CHOOSER_COLUMNS) {
            if (!column.locked) {
              table.setColumnVisible(column.field, !next.includes(column.field));
            }
          }
        }
        sizePane(accountColumns(document, next, savedWidths()));
      },
    });
  }

  function paintNavState() {
    const ids = table ? table.ids() : [];
    if (footerEl) {
      paintFooterNav(footerEl, ids, selectedId);
    }
    if (detailEl) {
      const saved = Boolean(selectedAccount());
      for (const action of ["print", "export"]) {
        const button = detailEl.querySelector(`[data-module-action="${action}"]`);
        if (button) button.disabled = !saved;
      }
    }
  }

  function applySearch(value) {
    query = String(value || "");
    applyAccountFilter();
    if (!blankForm && table) {
      const shown = shownIds(table.ids());
      const next = keepSelected(shown, selectedId || "", lastShown.length > 0 ? lastShown : shown);
      lastShown = shown;
      if (next !== "" && next !== selectedId) {
        selectAccount(next);
        table.select(next);
        paintHeader();
        paintForm();
        paintNavState();
      }
    }
  }

  /* D-10 Clone: the selected account minus username, password, id, number,
     and capabilities, opened unsaved in the form for Add. Nothing secret is
     read: account rows never carry the password. */
  function cloneSelected() {
    const selected = selectedAccount();
    if (!selected) {
      return;
    }
    const copy = cloneAccount(selected);
    clearForm();
    blankForm = true;
    clearSecretField();
    syncFormState({ ...copy, username: "" });
    if (table) {
      table.select(null);
    }
    paintHeader();
    paintForm();
    paintNavState();
  }

  /* D-10 (D-Q21) Add: a blank unsaved form; the form's Add creates it. */
  function newAccount() {
    clearForm();
    blankForm = true;
    clearSecretField();
    if (table) {
      table.select(null);
    }
    paintHeader();
    paintForm();
    paintNavState();
    const name = root.querySelector("#account-name-input");
    if (name && typeof name.focus === "function") {
      name.focus();
    }
  }

  /* D-10 (D-Q21) Delete: confirm, then account.remove with purgeLocal; the
     core deletes the stored secret with the account. */
  async function removeSelected() {
    const selected = selectedAccount();
    if (!selected) {
      return;
    }
    const name = selected.name || selected.id;
    const ask = typeof options.confirm === "function"
      ? options.confirm
      : (text) => Promise.resolve(typeof window.confirm === "function" ? window.confirm(text) : true);
    const ok = await ask(`Delete ${name}? Its saved password and local mail and data are deleted.`, name);
    if (!ok) {
      return;
    }
    try {
      await api.account.remove(selected.id, true);
      clearForm();
      await refresh();
    } catch (err) {
      showBanner(err);
    }
  }

  function applyAccountFilter() {
    if (!table) {
      return;
    }
    const text = query.trim();
    if (text === "" && markPressed.length === 0) {
      table.setFilter(null);
      return;
    }
    table.setFilter((row) => (text === "" || accountMatches(row, query)) && hasMarks(row, markPressed));
  }

  function bindAccountStrip() {
    const pane = root.querySelector(".accounts-list");
    const toolbar = root.querySelector("#accounts-toolbar");
    let panel = root.querySelector("#accounts-filter-panel");
    if (pane && !panel) {
      panel = document.createElement("div");
      panel.id = "accounts-filter-panel";
      panel.className = "pav-filter-panel";
      panel.setAttribute("aria-hidden", "true");
      pane.insertBefore(panel, pane.firstChild);
    }
    if (toolbar && !toolbar.querySelector("#accounts-filter-toggle")) {
      const chevron = document.createElement("button");
      chevron.type = "button";
      chevron.id = "accounts-filter-toggle";
      chevron.className = "pav-filter-chevron help-filter-chevron";
      chevron.setAttribute("aria-label", "Toggle filter panel");
      chevron.setAttribute("aria-pressed", "false");
      chevron.dataset.pavTip = "Toggle filter panel";
      chevron.dataset.pavTipSide = "left";
      const chevronIcon = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef: document });
      wrapFilterCaret(chevron, chevronIcon);
      toolbar.insertBefore(chevron, toolbar.firstChild);
      placeBarTitle(toolbar);
      if (panel) {
        filterToggle = { chevron, panel };
        chevron.addEventListener("click", () => {
          const open = chevron.getAttribute("aria-pressed") !== "true";
          chevron.setAttribute("aria-pressed", open ? "true" : "false");
          panel.setAttribute("aria-hidden", open ? "false" : "true");
        });
      }
    }
    if (panel) {
      strip = createFilterStrip(panel, {
        savedSearches: () => savedSearches,
        onSaved(item) {
          query = item.query;
          if (accountSearch) {
            accountSearch.setValue(item.query);
          }
          applySearch(item.query);
        },
        onChange(pressed) {
          markPressed = pressed;
          applySearch(query);
        },
        onExpand() {
          if (table && typeof table.expandAll === "function") {
            table.expandAll();
          }
        },
        onCollapse() {
          if (table && typeof table.collapseAll === "function") {
            table.collapseAll();
          }
        },
        onAll() {
          query = "";
          if (accountSearch) {
            accountSearch.setValue("");
          }
          applySearch("");
        },
      });
    }
    const treeEl = root.querySelector("#accounts-tree");
    if (treeEl) {
      rowMenu = bindRowMenu(treeEl, {
        rowSelector: ".tabulator-row:not(.tabulator-calcs)",
        rowData(row) {
          const id = row.dataset.rowId || "";
          const account = accounts.find((item) => item && item.id === id);
          return account ? { id, marks: marksOf(account) } : null;
        },
        onSelect(row) {
          const id = row.dataset.rowId || "";
          if (id) {
            selectAccount(id);
          }
        },
        selectedRow() {
          return selectedId ? treeEl.querySelector(".tabulator-row.tabulator-selected") || treeEl.querySelector(`[data-row-id="${selectedId}"]`) : null;
        },
        onMark(data, name, on) {
          void setAccountMark(data.id, name, on);
        },
      });
    }
    placeBarTitle(toolbar);
  }

  async function setAccountMark(id, name, on) {
    const account = accounts.find((item) => item && item.id === id);
    if (!account) {
      return;
    }
    const next = on ? [...new Set([...marksOf(account), name])] : marksOf(account).filter((item) => item !== name);
    account.marks = next;
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({ kind: "account", id, mark: name, on });
        if (reply && Array.isArray(reply.marks)) {
          account.marks = marksOf(reply);
        }
      } catch {
        account.marks = toggleMark(next, name);
      }
    }
    if (table) {
      table.setData(accountRows(accounts, timeZone()));
      applyAccountFilter();
    }
  }

  function persistAccountSearch() {
    if (typeof options.onSavedSearches === "function") {
      options.onSavedSearches(savedSearches);
    }
    if (strip && typeof strip.setSaved === "function") {
      strip.setSaved(savedSearches);
    }
    if (accountSearch && typeof accountSearch.refreshHistory === "function") {
      accountSearch.refreshHistory();
    }
  }

  async function saveAccountSearch(queryText) {
    const text = typeof queryText === "string" ? queryText.trim() : "";
    if (text === "") {
      return;
    }
    if (savedByQuery(savedSearches, text)) {
      savedSearches = dropSavedSearch(savedSearches, text);
      persistAccountSearch();
      return;
    }
    const name = await promptSavedName(options.prompt, text);
    if (name === "") {
      return;
    }
    savedSearches = putSavedSearch(savedSearches, text, name);
    persistAccountSearch();
  }

  async function editAccountSearchIcon(queryText) {
    savedSearches = await editSavedSearchIcon({
      query: queryText,
      saved: savedSearches,
      prompt: options.prompt,
      parent: root,
      openIconWizard: options.openIconWizard,
      libraries: options.iconLibraries,
      recent: options.iconRecent,
      swatches: options.swatches,
      confirm: options.iconConfirm,
      storePng: options.storePng,
      pickFile: options.pickFile,
    });
    persistAccountSearch();
  }

  function bindBars() {
    toolbarEl = mountBar(root.querySelector("#accounts-toolbar"), moduleToolbar({
      title: "Accounts",
      iconKey: "settings.nav.accounts",
    }, document));
    accountSearch = createSearch({
      id: "accounts-search",
      label: "Search accounts",
      placeholder: "Search accounts",
      history: true,
      entries: searchHistory,
      live: true,
      debounce: 0,
      runOnLive: false,
      onInput: applySearch,
      onHistory(rows) {
        searchHistory = clampSearchHistory(rows);
        if (typeof options.onSearchHistory === "function") {
          options.onSearchHistory(searchHistory);
        }
      },
      onRun(value) {
        accountSearch.remember(value);
        applySearch(value);
      },
      paintOptions(menu, close) {
        paintSavedSearchOptions(menu, close, {
          saved: () => savedSearches,
          onSave() {
            return saveAccountSearch(accountSearch ? accountSearch.field.value : query);
          },
          onRun(item) {
            query = item.query;
            if (accountSearch) {
              accountSearch.setValue(item.query);
            }
            applySearch(item.query);
          },
          onIcon(item) {
            return editAccountSearchIcon(item.query);
          },
          onDrop(item) {
            savedSearches = dropSavedSearch(savedSearches, item.query);
            persistAccountSearch();
          },
        });
      },
    }, document);
    mountSearchOnBar(toolbarEl, accountSearch);
    accountSearch.field.addEventListener("keydown", (event) => {
      if (event.key === "Escape" && accountSearch.field.value !== "") {
        accountSearch.setValue("");
        applySearch("");
      }
    });
    footerEl = mountBar(root.querySelector("#accounts-footer"), dbNavigator({
      label: "Account navigation",
      noun: "account",
      canAdd: true,
      onRefresh: () => void refreshAndRefit(),
      onNav: (action) => navigate(action, action === "pagePrev" || action === "pageNext"
        ? (table && typeof table.pageCount === "function" ? table.pageCount() : 1)
        : 1),
      menu: options.menu,
      onExport: (format) => void exportList(format),
      actions: {
        add: { id: "account-new", onClick: newAccount },
        clone: { id: "account-clone", onClick: cloneSelected },
        delete: { id: "account-delete", onClick: () => void removeSelected() },
      },
    }, document));
    detailEl = mountBar(root.querySelector("#accounts-detail-footer"), detailFooter({
      actions: [
        { id: "account-detect", iconKey: "accounts.detect", text: "Autodetect", label: "Autodetect account settings", onClick: runDetect },
        { id: "account-test", iconKey: "accounts.test", text: "Test", label: "Test account", onClick: runTest },
      ],
      end: [
        { action: "print", iconKey: "accounts.print", text: "Print", label: "Print this account", onClick: () => void printAccount() },
        { action: "import", iconKey: "accounts.import", text: "Import", label: "Import an account", onClick: () => void importAccount() },
        { action: "export", iconKey: "accounts.export", text: "Export", label: "Export this account as JSON", onClick: () => void exportAccount() },
      ],
    }, document));
    paintNavState();
  }

  function navigate(action, page = 1) {
    if (!table) {
      return;
    }
    const id = navTarget(table.ids(), selectedId, action, page);
    if (id !== null && id !== selectedId) {
      selectAccount(id);
    }
  }

  function onTreeKey(event) {
    if (event.target instanceof HTMLInputElement || event.target instanceof HTMLButtonElement) {
      return;
    }
    const action = tableNavAction(event);
    if (action === "") {
      return;
    }
    event.preventDefault();
    const page = action === "pagePrev" || action === "pageNext"
      ? (typeof table.pageCount === "function" ? table.pageCount() : 1)
      : 1;
    navigate(action, page);
  }

  function outputRows() {
    const byId = new Map(accountRows(accounts, timeZone()).map((row) => [row.id, row]));
    return table.ids().map((id) => byId.get(id)).filter(Boolean);
  }

  async function printAccount() {
    const selected = selectedAccount();
    const host = options.host;
    if (!selected || !host || typeof host.printUrl !== "function") {
      showBanner("Print is not available");
      return;
    }
    try {
      const data = await api.account.print(selected.id);
      const url = data && typeof data.url === "string" ? data.url : "";
      if (!url.startsWith("pav-html:")) {
        throw new Error("Print is not available");
      }
      host.printUrl(url);
    } catch (err) {
      showBanner(err);
    }
  }

  /* The shown rows in display order, as CSV, XLS, or PDF, to a path from the
     host save dialog, written by the core. */
  async function exportList(format) {
    if (!table) return;
    const rows = outputRows();
    const kind = format === "xls" || format === "pdf" ? format : "csv";
    try {
      if (!await saveListExport(api, options.host, "accounts", kind, rows, EXPORT_FIELDS, EXPORT_TITLES)) return;
    } catch (err) {
      showBanner(err);
      return;
    }
    const count = rows.length;
    const label = kind === "xls" ? "XLS" : kind === "pdf" ? "PDF" : "CSV";
    void Promise.resolve(api.log && api.log.client
      ? api.log.client({ subsystem: "accounts", level: "info", message: `exported ${count} ${count === 1 ? "account" : "accounts"} to ${label}` })
      : null).catch(() => {});
  }

  async function exportAccount() {
    const selected = selectedAccount();
    const host = options.host;
    if (!selected || !host?.dialog?.save) {
      showBanner("Export is not available");
      return;
    }
    try {
      const text = await accountDocument(api, selected);
      const path = await host.dialog.save({
        title: "Export account",
        defaultPath: "pavillion-account.json",
        filters: [{ name: "JSON", extensions: ["json"] }],
      });
      if (!path) return;
      await api.exports.writeText({ path, text });
      postStatus("Exported");
    } catch (err) {
      showBanner(err);
    }
  }

  async function importAccount() {
    const host = options.host;
    if (!host?.dialog?.open) {
      showBanner("Import is not available");
      return;
    }
    try {
      const path = await host.dialog.open({ title: "Import account" });
      if (!path) return;
      const reply = await api.exports.readText({ path });
      const account = await accountFromText(api, reply && reply.text);
      clearForm();
      blankForm = true;
      clearSecretField();
      syncFormState(account);
      if (table) table.select(null);
      paintHeader();
      paintForm();
      paintNavState();
    } catch (err) {
      showBanner(err);
    }
  }

  /* K-Q9: the account icon is chosen in the Icon Wizard. The button shows the current swatch. */
  function paintIconChoices(formEl) {
    const host = formEl.querySelector("#account-icon-choose");
    if (!host) {
      return;
    }
    host.replaceChildren(accountSwatch({ icon: formState.icon, color: formState.color }, document));
  }

  async function chooseAccountIcon() {
    if (typeof options.openIconWizard !== "function") {
      return;
    }
    const defaultHtml = resolveIcon("accounts.default", { icons: appliedIcons() }).html;
    const result = await options.openIconWizard(root, {
      title: "Account icon",
      section: "Accounts",
      current: formState.icon,
      defaultHtml,
      maxBytes: 4096,
      libraries: typeof options.iconLibraries === "function" ? options.iconLibraries() : [],
      recent: typeof options.iconRecent === "function" ? options.iconRecent() : [],
      swatches: typeof options.swatches === "function" ? options.swatches() : [],
      confirm: options.iconConfirm,
      storeSvg: (svg) => storeSvgText(api, svg),
      storePng: options.storePng,
      pickFile: options.pickFile,
    });
    if (!result || typeof result.html !== "string") {
      return;
    }
    formState.icon = result.html === defaultHtml ? "" : result.html;
    paintForm();
  }

  function paintForm() {
    const formEl = root.querySelector("#accounts-form");
    if (!formEl) {
      return;
    }
    const selected = selectedAccount();
    const editing = Boolean(selected);

    const nameInput = formEl.querySelector("#account-name-input");
    if (nameInput) {
      nameInput.value = formValue("name") || "";
    }
    const displayInput = formEl.querySelector("#account-display-input");
    const groupInput = formEl.querySelector("#account-group-input");
    const orgInput = formEl.querySelector("#account-org-input");
    const replyInput = formEl.querySelector("#account-reply-input");
    if (displayInput) displayInput.value = formValue("displayName") || "";
    if (groupInput) groupInput.value = formValue("groupName") || "";
    if (orgInput) orgInput.value = formValue("organization") || "";
    if (replyInput) replyInput.value = formValue("replyAddress") || "";
    paintAccountSignature(formEl, selected);

    const sessionUrlInput = formEl.querySelector("#account-session-url-input");
    if (sessionUrlInput) {
      sessionUrlInput.value = formValue("sessionUrl") || "";
    }
    const apiUrlInput = formEl.querySelector("#account-api-url-input");
    if (apiUrlInput) {
      apiUrlInput.value = formValue("apiUrl") || "";
    }
    const usernameInput = formEl.querySelector("#account-username-input");
    if (usernameInput) {
      usernameInput.value = formValue("username") || "";
    }
    const caFileInput = formEl.querySelector("#account-ca-file-input");
    if (caFileInput) {
      caFileInput.value = formValue("caFile") || "";
    }
    const colorInput = formEl.querySelector("#account-color-input");
    if (colorInput) {
      colorInput.value = formValue("color") || "#2a7";
      const field = colorInput.parentElement;
      if (field && field.classList.contains("clr-field")) {
        field.style.color = colorInput.value;
      }
    }
    const sessionPort = formEl.querySelector("#account-session-port");
    const apiPort = formEl.querySelector("#account-api-port");
    if (sessionPort && document.activeElement !== sessionPort) {
      const port = urlPort(formValue("sessionUrl"));
      sessionPort.value = port === "" ? "" : String(port);
    }
    if (apiPort && document.activeElement !== apiPort) {
      const port = urlPort(formValue("apiUrl"));
      apiPort.value = port === "" ? "" : String(port);
    }
    const imapHost = formEl.querySelector("#account-imap-host");
    const imapPort = formEl.querySelector("#account-imap-port");
    const imapSecurity = formEl.querySelector("#account-imap-security");
    const smtpHost = formEl.querySelector("#account-smtp-host");
    const smtpPort = formEl.querySelector("#account-smtp-port");
    const smtpSecurity = formEl.querySelector("#account-smtp-security");
    if (imapHost) imapHost.value = formValue("imapHost") || "";
    if (imapPort) imapPort.value = portOk(formValue("imapPort")) ? String(formValue("imapPort")) : "";
    if (imapSecurity) imapSecurity.value = securityOk(formValue("imapSecurity")) ? formValue("imapSecurity") : "ssl";
    if (smtpHost) smtpHost.value = formValue("smtpHost") || "";
    if (smtpPort) smtpPort.value = portOk(formValue("smtpPort")) ? String(formValue("smtpPort")) : "";
    if (smtpSecurity) smtpSecurity.value = securityOk(formValue("smtpSecurity")) ? formValue("smtpSecurity") : "ssl";
    paintSwitch(
      "#account-session-on",
      "sessionOn",
      fieldFilled("#account-session-url-input") && fieldFilled("#account-session-port") && fieldFilled("#account-session-kind") && urlPort(formValue("sessionUrl")) !== "",
    );
    paintSwitch(
      "#account-api-on",
      "apiOn",
      fieldFilled("#account-api-url-input") && fieldFilled("#account-api-port") && fieldFilled("#account-api-kind") && urlPort(formValue("apiUrl")) !== "",
    );
    paintSwitch("#account-imap-on", "imapOn", imapReady() && fieldFilled("#account-imap-host") && fieldFilled("#account-imap-port") && fieldFilled("#account-imap-security"));
    paintSwitch("#account-smtp-on", "smtpOn", smtpReady() && fieldFilled("#account-smtp-host") && fieldFilled("#account-smtp-port") && fieldFilled("#account-smtp-security"));
    paintSwitch("#account-ca-on", "caOn", fieldFilled("#account-ca-file-input"));

    const known = (word) => {
      const selectedNow = selectedAccount();
      const caps = selectedNow ? selectedNow.capabilities : (formCaps && formCaps.capabilities);
      const checked = selectedNow ? selectedNow.capabilitiesChecked : (formCaps && formCaps.checked);
      if (!checked) return true;
      return Array.isArray(caps) && caps.includes(word);
    };
    const paintFeature = (id, on, word) => {
      const box = formEl.querySelector(id);
      if (!box) return;
      box.checked = on;
      box.disabled = !known(word);
      const row = box.closest(".accounts-row");
      const label = row ? row.querySelector(".accounts-label") : null;
      if (label) label.classList.toggle("accounts-off", box.disabled);
    };
    paintFeature("#account-sync-mail", formValue("syncMail") !== false, "mail");
    paintFeature("#account-sync-contacts", formValue("syncContacts") !== false, "contacts");
    paintFeature("#account-sync-calendars", formValue("syncCalendars") !== false, "calendars");
    paintFeature("#account-sync-files", formValue("syncFiles") !== false, "files");
    const counts = serviceCounts || {};
    const serviceRows = [
      ["#account-mail-summary", "mail", { one: "message found", many: "messages found" }, counts.mail],
      ["#account-contacts-summary", "contacts", { one: "contact found", many: "contacts found" }, counts.contacts],
      ["#account-calendars-summary", "calendars", { one: "calendar entry found", many: "calendar entries found" }, counts.calendars],
      ["#account-files-summary", "files", { one: "file found", many: "files found" }, counts.files],
    ];
    for (const [id, word, noun, count] of serviceRows) {
      const el = formEl.querySelector(id);
      if (!el) continue;
      let text = "";
      const servers = word === "mail" ? mailServerLines() : "";
      if (testPending) text = "Testing….";
      else if (probeLines) text = probeLines[word] || "";
      else if (testResult.error) text = testResult.error;
      else if (word === "mail" && testResult.ok && servers) {
        const jmap = known("mail") ? serviceSentence(true, noun, count) : "Not offered";
        text = `JMAP ${jmap}\n${servers}`;
      } else if (testResult.ok && !known(word)) text = "Not offered";
      else text = serviceSentence(known(word), noun, count);
      textContent(el, text);
      if (text) el.title = text;
      else el.removeAttribute("title");
    }
    for (const id of ["#account-session-kind", "#account-api-kind", "#account-imap-security", "#account-smtp-security"]) {
      const sel = formEl.querySelector(id);
      if (!sel || sel.options.length > 1) continue;
      if (sel.options[0]) sel.value = sel.options[0].value;
      sel.disabled = true;
    }
    const enabledBox = formEl.querySelector("#account-enabled");
    if (enabledBox) enabledBox.checked = formValue("enabled") !== false;

    const testBtn = detailEl.querySelector("#account-test");
    testBtn.disabled = saving || testPending || detectPending || !isTestReady();
    textContent(formEl.querySelector("#account-test-status"), "");

    options.onDraftChange?.();

    const capabilitiesEl = formEl.querySelector("#account-test-capabilities");
    capabilitiesEl.textContent = "";

    const errorEl = formEl.querySelector("#account-test-error");
    errorEl.textContent = formError || "";

    const secretInput = formEl.querySelector("#account-secret-input");
    if (secretInput && document.activeElement !== secretInput) {
      secretInput.placeholder = editing && !formState.secret ? "••••••••••••" : "";
    }

    const emailInput = formEl.querySelector("#account-email-input");
    if (emailInput && emailInput.value !== effectiveEmail()) {
      emailInput.value = effectiveEmail();
    }
    const detectBtn = detailEl.querySelector("#account-detect");
    if (detectBtn) {
      detectBtn.disabled = saving || testPending || detectPending || !looksLikeEmail(effectiveEmail());
    }
    textContent(formEl.querySelector("#account-detect-status"), detectPending ? "Detecting…" : detectResult.text);
    textContent(formEl.querySelector("#account-detect-error"), detectResult.error);
    textContent(formEl.querySelector("#account-url-note"), urlNote);
    paintNavState();
    paintIconChoices(formEl);
    paintHeader();
  }

  function updateFormState(event) {
    const nameInput = root.querySelector("#account-name-input");
    const displayInput = root.querySelector("#account-display-input");
    const groupInput = root.querySelector("#account-group-input");
    const orgInput = root.querySelector("#account-org-input");
    const replyInput = root.querySelector("#account-reply-input");
    const sessionUrlInput = root.querySelector("#account-session-url-input");
    const sessionPortInput = root.querySelector("#account-session-port");
    const apiUrlInput = root.querySelector("#account-api-url-input");
    const apiPortInput = root.querySelector("#account-api-port");
    const usernameInput = root.querySelector("#account-username-input");
    const colorInput = root.querySelector("#account-color-input");
    const secretInput = root.querySelector("#account-secret-input");
    const viaInput = root.querySelector('input[name="account-mail-via"]:checked');
    const imapHostInput = root.querySelector("#account-imap-host");
    const imapPortInput = root.querySelector("#account-imap-port");
    const imapSecurityInput = root.querySelector("#account-imap-security");
    const smtpHostInput = root.querySelector("#account-smtp-host");
    const smtpPortInput = root.querySelector("#account-smtp-port");
    const smtpSecurityInput = root.querySelector("#account-smtp-security");
    const caFileInput = root.querySelector("#account-ca-file-input");
    const emailInput = root.querySelector("#account-email-input");
    if (emailInput && emailInput.value !== effectiveEmail()) {
      email = emailInput.value;
      emailTouched = true;
    }
    if (nameInput) {
      formState.name = nameInput.value;
    }
    if (displayInput) formState.displayName = displayInput.value;
    if (groupInput) formState.groupName = groupInput.value;
    if (orgInput) formState.organization = orgInput.value;
    if (replyInput) formState.replyAddress = replyInput.value;
    if (sessionUrlInput) {
      const typed = sessionUrlInput.value;
      const port = sessionPortInput ? readPort(sessionPortInput.value) : "";
      if (document.activeElement === sessionPortInput && port !== "" && port !== urlPort(typed) && typed.startsWith("https://")) {
        formState.sessionUrl = urlWithPort(typed, port);
      } else {
        formState.sessionUrl = typed;
      }
    }
    if (apiUrlInput) {
      const typed = apiUrlInput.value.trim();
      const port = apiPortInput ? readPort(apiPortInput.value) : "";
      if (document.activeElement === apiPortInput && port !== "" && port !== urlPort(typed) && typed.startsWith("https://")) {
        formState.apiUrl = urlWithPort(typed, port);
      } else {
        formState.apiUrl = typed;
      }
    }
    if (usernameInput) {
      formState.username = usernameInput.value;
    }
    if (colorInput) {
      formState.color = colorInput.value;
    }
    const takeFlag = (id, key) => {
      const el = root.querySelector(id);
      if (el && event && event.target === el) formState[key] = el.checked;
    };
    takeFlag("#account-session-on", "sessionOn");
    takeFlag("#account-api-on", "apiOn");
    takeFlag("#account-imap-on", "imapOn");
    takeFlag("#account-smtp-on", "smtpOn");
    takeFlag("#account-ca-on", "caOn");
    if (imapHostInput) formState.imapHost = imapHostInput.value.trim();
    if (imapPortInput) formState.imapPort = readPort(imapPortInput.value);
    if (imapSecurityInput) formState.imapSecurity = imapSecurityInput.value === "starttls" ? "starttls" : "ssl";
    if (smtpHostInput) formState.smtpHost = smtpHostInput.value.trim();
    if (smtpPortInput) formState.smtpPort = readPort(smtpPortInput.value);
    if (smtpSecurityInput) formState.smtpSecurity = smtpSecurityInput.value === "starttls" ? "starttls" : "ssl";
    const sessionLive = flagOr(formState.sessionOn, (formState.sessionUrl || "").trim().startsWith("https://"));
    if (sessionLive) formState.mailVia = "jmap";
    else if (flagOr(formState.imapOn, formState.imapHost) && flagOr(formState.smtpOn, formState.smtpHost) && imapReady() && smtpReady()) {
      formState.mailVia = "imap";
    } else if (viaInput) formState.mailVia = viaInput.value === "imap" ? "imap" : "jmap";
    else formState.mailVia = "jmap";
    formState.kind = kindForStore();
    if (caFileInput) {
      formState.caFile = caFileInput.value.trim();
    }
    if (secretInput) {
      formState.secret = secretInput.value;
    }
    const syncMail = root.querySelector("#account-sync-mail");
    const syncContacts = root.querySelector("#account-sync-contacts");
    const syncCalendars = root.querySelector("#account-sync-calendars");
    const syncFiles = root.querySelector("#account-sync-files");
    const enabledInput = root.querySelector("#account-enabled");
    if (syncMail && !syncMail.disabled) formState.syncMail = syncMail.checked;
    if (syncContacts && !syncContacts.disabled) formState.syncContacts = syncContacts.checked;
    if (syncCalendars && !syncCalendars.disabled) formState.syncCalendars = syncCalendars.checked;
    if (syncFiles && !syncFiles.disabled) formState.syncFiles = syncFiles.checked;
    if (enabledInput) formState.enabled = enabledInput.checked;
    formState.fetchBodies = "recent";
  }

  function syncFormState(selected) {
    if (selected) {
      formState.name = selected.name;
      formState.displayName = typeof selected.displayName === "string" ? selected.displayName : "";
      formState.groupName = typeof selected.groupName === "string" ? selected.groupName : "";
      formState.organization = typeof selected.organization === "string" ? selected.organization : "";
      formState.replyAddress = typeof selected.replyAddress === "string" ? selected.replyAddress : "";
      formState.sessionUrl = selected.sessionUrl || "";
      formState.apiUrl = selected.apiUrl || "";
      formState.apiUrlDetected = selected.apiUrlDetected || "";
      formState.username = selected.username || "";
      formState.color = selected.color || "#2a7";
      formState.icon = typeof selected.icon === "string" ? selected.icon : "";
      formState.kind = selected.kind || "jmap";
      formState.auth = selected.auth || "basic";
      formState.syncMail = selected.syncMail !== false;
      formState.syncContacts = selected.syncContacts !== false;
      formState.syncCalendars = selected.syncCalendars !== false;
      formState.syncFiles = selected.syncFiles !== false;
      formState.enabled = selected.enabled !== false;
      formState.caFile = selected.caFile || "";
      formState.caOn = typeof selected.caOn === "boolean" ? selected.caOn : null;
      formState.mailVia = selected.mailVia === "imap" ? "imap" : "jmap";
      formState.sessionOn = typeof selected.sessionOn === "boolean" ? selected.sessionOn : null;
      formState.apiOn = typeof selected.apiOn === "boolean" ? selected.apiOn : null;
      formState.imapOn = typeof selected.imapOn === "boolean" ? selected.imapOn : null;
      formState.smtpOn = typeof selected.smtpOn === "boolean" ? selected.smtpOn : null;
      formState.fetchBodies = "recent";
      formState.imapHost = typeof selected.imapHost === "string" ? selected.imapHost : "";
      formState.imapPort = portOk(selected.imapPort) ? selected.imapPort : "";
      formState.imapSecurity = securityOk(selected.imapSecurity) ? selected.imapSecurity : "ssl";
      formState.smtpHost = typeof selected.smtpHost === "string" ? selected.smtpHost : "";
      formState.smtpPort = portOk(selected.smtpPort) ? selected.smtpPort : "";
      formState.smtpSecurity = securityOk(selected.smtpSecurity) ? selected.smtpSecurity : "ssl";
      email = selected.email || "";
      emailTouched = Boolean(selected.email);
      if (selected.id) {
        returnId = selected.id;
        baseline = { ...formState, secret: "", email: effectiveEmail() };
      }
    }
  }

  /* D-UI footer Refresh: reload, then refit the table to its container. */
  async function refreshAndRefit() {
    await refresh();
    if (table && typeof table.refit === "function") {
      await table.refit();
    }
    paintNavState();
  }

  async function refresh() {
    try {
      const result = await api.account.list();
      accounts = result.accounts || [];
      if (selectedId && !accounts.find((a) => a.id === selectedId)) {
        const gone = selectedId;
        const next = keepSelected(accounts.map((row) => row.id), gone, lastShown.length > 0 ? lastShown : accounts.map((row) => row.id));
        if (next !== "") {
          selectedId = next;
          const match = accounts.find((row) => row.id === next);
          if (match) {
            syncFormState(match);
          }
        } else {
          clearForm();
        }
      }
      if (!blankForm && !selectedId && typeof options.tableSelected === "function") {
        const savedId = options.tableSelected("accounts");
        const match = accounts.find((a) => a.id === savedId);
        if (match) {
          selectedId = match.id;
          syncFormState(match);
        }
      }
      await loadAccountSignatures();
      paintTree();
      paintHeader();
      paintForm();
      if (!blankForm && !selectedId && accounts.length > 0) {
        selectedId = accounts[0].id;
        syncFormState(accounts[0]);
        if (table) {
          table.select(selectedId, { reveal: !pinnedScroll(savedScroll()) });
        }
        paintHeader();
        paintForm();
      }
      paintNavState();
    } catch (err) {
      showBanner(err);
    }
  }

  function clearSecretField() {
    const input = root.querySelector("#account-secret-input");
    if (input) {
      input.value = "";
    }
    formState.secret = "";
  }

  /* K-Q13: add the form as a new account. Used by the form Add button and by
     Save when the form has no account id (toolbar Add, Clone). A missing field
     is an inline error, never silent; a failure is shown and logged (without
     the secret). On success the table reloads with the new row selected. */
  /* A blank port is "". A deleted key is not a started server. */
  function endpointStarted(host, port) {
    const hostSet = typeof host === "string" && host.trim() !== "";
    return hostSet || (port !== "" && port !== undefined && port !== null);
  }

  function missingForAdd(body) {
    const missing = [];
    if (!body.name || body.name.trim() === "") missing.push("name");
    if (!body.username || body.username.trim() === "") missing.push("username");
    if (!body.secret) missing.push("password");
    if (body.mailVia === "imap") {
      if (!imapReady()) missing.push("IMAP server");
      if (!smtpReady()) missing.push("SMTP server");
    } else if (!body.sessionUrl || String(body.sessionUrl).trim() === "") {
      missing.push("session URL");
    }
    if (body.mailVia !== "imap") {
      if (endpointStarted(formState.imapHost, formState.imapPort) && !imapReady()) missing.push("IMAP server");
      if (endpointStarted(formState.smtpHost, formState.smtpPort) && !smtpReady()) missing.push("SMTP server");
    }
    return missing;
  }

  function putEndpoint(body, prefix, ready, host, port, security) {
    const hostKey = `${prefix}Host`;
    const portKey = `${prefix}Port`;
    const securityKey = `${prefix}Security`;
    if (ready) {
      body[hostKey] = host.trim();
      body[portKey] = port;
      body[securityKey] = security;
      return;
    }
    delete body[hostKey];
    delete body[portKey];
    delete body[securityKey];
  }

  function logFailure(what, err) {
    const text = err instanceof Error ? err.message : String(err ?? "");
    if (api.log && typeof api.log.client === "function") {
      void Promise.resolve(api.log.client({ subsystem: "accounts", level: "warn", message: `${what} failed: ${text}` })).catch(() => {});
    }
  }

  async function addAccount() {
    updateFormState();
    const body = { ...formState };
    body.email = effectiveEmail().trim();
    if (!body.caFile) {
      delete body.caFile;
    }
    if (!body.apiUrl) {
      delete body.apiUrl;
    }
    if (!body.apiUrlDetected) {
      delete body.apiUrlDetected;
    }
    body.mailVia = body.mailVia === "imap" ? "imap" : "jmap";
    body.kind = kindForStore();
    body.fetchBodies = "recent";
    body.syncFiles = formState.syncFiles !== false;
    body.sessionOn = boxOn("#account-session-on", formState.sessionOn, body.sessionUrl);
    body.apiOn = boxOn("#account-api-on", formState.apiOn, body.apiUrl);
    body.imapOn = boxOn("#account-imap-on", formState.imapOn, body.imapHost);
    body.smtpOn = boxOn("#account-smtp-on", formState.smtpOn, body.smtpHost);
    body.caOn = boxOn("#account-ca-on", formState.caOn, body.caFile);
    if (!body.displayName) delete body.displayName;
    if (!body.groupName) delete body.groupName;
    if (!body.organization) delete body.organization;
    if (!body.replyAddress) delete body.replyAddress;
    putEndpoint(body, "imap", imapReady(), body.imapHost, body.imapPort, body.imapSecurity);
    putEndpoint(body, "smtp", smtpReady(), body.smtpHost, body.smtpPort, body.smtpSecurity);
    if (!body.sessionUrl || !String(body.sessionUrl).trim()) {
      delete body.sessionUrl;
    }
    delete body.id;
    delete body.number;
    if (formCaps) {
      body.capabilities = formCaps.capabilities;
      body.capabilitiesChecked = formCaps.checked;
    }
    const missing = missingForAdd(body);
    if (missing.length > 0) {
      formError = `Cannot add the account: missing ${missing.join(", ")}.`;
      logFailure("account add", new Error(`missing ${missing.join(", ")}`));
      paintForm();
      return;
    }
    formError = "";
    try {
      const result = await api.account.add(body);
      const added = result && result.account ? result.account : result;
      clearForm();
      clearSecretField();
      if (added && typeof added.id === "string") {
        selectedId = added.id;
      }
      await refresh();
      const fresh = accounts.find((a) => a.id === selectedId);
      if (fresh) {
        selectAccount(fresh.id);
      }
      postStatus("Account saved");
    } catch (err) {
      formError = err instanceof Error ? err.message : String(err ?? "");
      logFailure("account add", err);
      showBanner(err);
      paintForm();
    }
  }

  function accountPatch() {
    const patch = {
      name: formState.name,
      apiUrl: formState.apiUrl,
      apiUrlDetected: formState.apiUrlDetected,
      username: formState.username,
      email: effectiveEmail().trim(),
      color: formState.color,
      icon: formState.icon,
      syncMail: formState.syncMail,
      syncContacts: formState.syncContacts,
      syncCalendars: formState.syncCalendars,
      syncFiles: formState.syncFiles !== false,
      fetchBodies: "recent",
      enabled: formState.enabled,
      displayName: formState.displayName,
      groupName: formState.groupName,
      organization: formState.organization,
      replyAddress: formState.replyAddress,
      sessionOn: boxOn("#account-session-on", formState.sessionOn, formState.sessionUrl),
      apiOn: boxOn("#account-api-on", formState.apiOn, formState.apiUrl),
      imapOn: boxOn("#account-imap-on", formState.imapOn, formState.imapHost),
      smtpOn: boxOn("#account-smtp-on", formState.smtpOn, formState.smtpHost),
      caOn: boxOn("#account-ca-on", formState.caOn, formState.caFile),
      caFile: formState.caFile,
      mailVia: formState.mailVia === "imap" ? "imap" : "jmap",
      kind: kindForStore(),
    };
    if ((formState.sessionUrl || "").trim()) patch.sessionUrl = formState.sessionUrl;
    putEndpoint(patch, "imap", imapReady(), formState.imapHost, formState.imapPort, formState.imapSecurity);
    putEndpoint(patch, "smtp", smtpReady(), formState.smtpHost, formState.smtpPort, formState.smtpSecurity);
    patch.imapHost ??= "";
    patch.smtpHost ??= "";
    return patch;
  }

  async function save() {
    if (saving) return;
    updateFormState();
    const id = selectedId;
    if (id && !draftState().save) return;
    saving = true;
    paintForm();
    try {
      if (!id) {
        await addAccount();
        return;
      }
      const patch = appearancePatch(changes()) || accountPatch();
      const secret = formState.secret;
      await api.account.update(id, patch);
      if (secret) await api.account.setSecret(id, secret);
      await refresh();
      if (id === selectedId && selectedAccount()) {
        clearSecretField();
        syncFormState(selectedAccount());
      }
      postStatus("Account saved");
    } catch (err) {
      logFailure("account update", err);
      showBanner(err);
    } finally {
      saving = false;
      paintForm();
    }
  }

  /* K-Q15: fill API URL from the session when the field is empty or still
     holds the last published value. A typed value stays. Returns whether
     the saved pair changed. */
  function adoptApi(published) {
    if (typeof published !== "string" || !published.startsWith("https://")) {
      return false;
    }
    const current = (formState.apiUrl || "").trim();
    const last = formState.apiUrlDetected || "";
    let changed = false;
    if (current === "" || current === last) {
      if (current !== published) {
        formState.apiUrl = published;
        changed = true;
      }
    }
    if (last !== published) {
      formState.apiUrlDetected = published;
      changed = true;
    }
    return changed;
  }

  async function persistPatch(patch) {
    if (!selectedId || Object.keys(patch).length === 0) {
      return false;
    }
    const id = selectedId;
    await api.account.update(id, patch);
    if (id !== selectedId) return false;
    baseline = { ...baseline, ...patch };
    accounts = accounts.map((a) => (a.id === id ? { ...a, ...patch } : a));
    if (patch.apiUrl === "") {
      const row = accounts.find((a) => a.id === selectedId);
      if (row) {
        delete row.apiUrl;
      }
    }
    if (patch.apiUrlDetected === "") {
      const row = accounts.find((a) => a.id === selectedId);
      if (row) {
        delete row.apiUrlDetected;
      }
    }
    return true;
  }

  function discoveredEndpoint(raw) {
    if (!raw || typeof raw !== "object") return null;
    const host = typeof raw.host === "string" ? raw.host.trim() : "";
    const security = raw.security === "ssl" || raw.security === "starttls" ? raw.security : "";
    if (!host || !portOk(raw.port) || !security) return null;
    return { host, port: raw.port, security };
  }

  function assignDiscovered(prefix, endpoint, patch) {
    if (!endpoint) return;
    formState[`${prefix}Host`] = endpoint.host;
    formState[`${prefix}Port`] = endpoint.port;
    formState[`${prefix}Security`] = endpoint.security;
    patch[`${prefix}Host`] = endpoint.host;
    patch[`${prefix}Port`] = endpoint.port;
    patch[`${prefix}Security`] = endpoint.security;
  }

  /* K-Q7: store a found session URL at once on an existing account (a new
     account keeps it in the form and saves it on Add). K-Q15 stores the
     API URL in the same patch when adoptApi changed it. K-Q16 stores the
     username when Detect filled an empty field. K-Q17 stores IMAP and SMTP
     when the result has them, and the Use choice when it changes. */
  async function applyDiscover(result, address) {
    const patch = {};
    const session = typeof result.sessionUrl === "string" ? result.sessionUrl : "";
    const imap = discoveredEndpoint(result.imap);
    const smtp = discoveredEndpoint(result.smtp);
    if (session.startsWith("https://")) {
      formState.sessionUrl = session;
      patch.sessionUrl = session;
    }
    formState.sessionOn = session.startsWith("https://");
    formState.apiOn = typeof result.apiUrl === "string" && result.apiUrl.startsWith("https://");
    formState.imapOn = Boolean(imap);
    formState.smtpOn = Boolean(smtp);
    /* The table reads these flags. A saved account has to store them with the hosts. */
    patch.sessionOn = formState.sessionOn;
    patch.apiOn = formState.apiOn;
    patch.imapOn = formState.imapOn;
    patch.smtpOn = formState.smtpOn;
    /* No JMAP session means no file store yet. CardDAV and CalDAV stay for S-5 and T-7. */
    if (!session.startsWith("https://")) {
      formState.syncFiles = false;
      patch.syncFiles = false;
    }
    if (adoptApi(typeof result.apiUrl === "string" ? result.apiUrl : "")) {
      patch.apiUrl = formState.apiUrl;
      patch.apiUrlDetected = formState.apiUrlDetected;
    }
    if ((formState.username || "").trim() === "") {
      const offered = typeof result.username === "string" ? result.username.trim() : "";
      const username = offered.includes("@") ? offered : address;
      formState.username = username;
      patch.username = username;
    }
    assignDiscovered("imap", imap, patch);
    assignDiscovered("smtp", smtp, patch);
    let nextVia = formState.mailVia === "imap" ? "imap" : "jmap";
    if (session.startsWith("https://")) nextVia = "jmap";
    else if (imap && smtp) nextVia = "imap";
    if (nextVia !== formState.mailVia) {
      patch.mailVia = nextVia;
    }
    formState.mailVia = nextVia;
    formState.kind = kindForStore();
    if (selectedId) {
      const selected = selectedAccount();
      if (selected && selected.kind && selected.kind !== formState.kind) {
        patch.kind = formState.kind;
      }
    }
    return persistPatch(patch);
  }

  function discoverViaLabel(via) {
    if (via === "autoconfig" || via === "autodiscover" || via === "well-known") {
      return via;
    }
    return "SRV";
  }

  async function loadServiceCounts() {
    serviceCounts = null;
    if (!selectedId || !api.cache || typeof api.cache.usage !== "function") return;
    try {
      const usage = await api.cache.usage();
      const row = Array.isArray(usage && usage.accounts) ? usage.accounts.find((item) => item.id === selectedId) : null;
      if (!row) return;
      const count = (store) => (store && Number.isInteger(store.count) ? store.count : null);
      serviceCounts = {
        mail: count(row.mail),
        contacts: count(row.contacts),
        calendars: count(row.calendars),
        files: count(row.files),
      };
    } catch (err) {
      logFailure("service counts", err);
    }
  }

  /* The path is sent only while the CA row is on. Off keeps the path. */
  function caForRequest() {
    const path = (formState.caFile || "").trim();
    if (!path) return "";
    const box = root.querySelector("#account-ca-on");
    if (box && !box.checked) return "";
    return path;
  }

  async function testOnce(sessionUrl, secret) {
    const caFile = caForRequest();
    return api.account.test({
      sessionUrl,
      username: formState.username,
      auth: formState.auth,
      secret,
      ...(selectedId && !secret ? { id: selectedId } : {}),
      ...(caFile ? { caFile } : {}),
    });
  }

  async function runTest() {
    updateFormState();
    const secret = formState.secret;
    if (testPending || !isTestReady()) {
      return;
    }
    probeLines = null;
    urlNote = "";
    testResult = { ok: false, capabilities: [], error: "" };
    accessMs = null;
    serviceCounts = null;
    /* IMAP and SMTP have no connection test yet. Report that at once. */
    if (!switchOn("#account-session-on")) {
      probeLines = mailProbeLines();
      paintForm();
      return;
    }
    testPending = true;
    const started = typeof performance !== "undefined" && typeof performance.now === "function" ? performance.now() : Date.now();
    paintForm();
    const deadline = Date.now() + TEST_WAIT_MS;
    try {
      let raced = await raceTest(testOnce(formState.sessionUrl, secret), deadline);
      if (raced.timedOut) {
        testResult = { ok: false, capabilities: [], error: "Timed out" };
        logFailure("account test", new Error("Timed out"));
        return;
      }
      if (raced.err) throw raced.err;
      let result = raced.result;
      /* K-Q7: a redirect ended elsewhere: keep the final URL, and when the
         hop changed host (Authorization dropped) test it once more so the
         password is checked. The 30s budget covers both calls. */
      let sessionChanged = false;
      if (typeof result.sessionUrl === "string" && result.sessionUrl !== "" && result.sessionUrl !== formState.sessionUrl) {
        formState.sessionUrl = result.sessionUrl;
        sessionChanged = true;
        if (result.authSent === false) {
          raced = await raceTest(testOnce(formState.sessionUrl, secret), deadline);
          if (raced.timedOut) {
            testResult = { ok: false, capabilities: [], error: "Timed out" };
            logFailure("account test", new Error("Timed out"));
            return;
          }
          if (raced.err) throw raced.err;
          result = raced.result;
        }
      }
      const apiChanged = adoptApi(result.apiUrl);
      if (sessionChanged || apiChanged) {
        const patch = {};
        if (sessionChanged) {
          patch.sessionUrl = formState.sessionUrl;
        }
        if (apiChanged) {
          patch.apiUrl = formState.apiUrl;
          patch.apiUrlDetected = formState.apiUrlDetected;
        }
        await persistPatch(patch);
      }
      if (sessionChanged) {
        urlNote = selectedId ? "Session URL updated" : "Session URL updated; saved on Add";
      }
      testResult = { ok: true, capabilities: result.capabilities || [], error: "" };
      if (selectedId) {
        /* K-Q10: the core stored a verified result; reload the list. */
        if (result.authSent !== false) {
          await refresh();
        }
      } else if (result.authSent !== false) {
        formCaps = { capabilities: testResult.capabilities, checked: new Date().toISOString() };
      }
      const now = typeof performance !== "undefined" && typeof performance.now === "function" ? performance.now() : Date.now();
      accessMs = now - started;
      await loadServiceCounts();
      const caps = (result.capabilities || []).join(", ");
      if (api.log && typeof api.log.client === "function") {
        void Promise.resolve(api.log.client({ subsystem: "accounts", level: "info", message: caps ? `account test ok: ${caps}` : "account test ok" })).catch(() => {});
      }
    } catch (err) {
      testResult = { ok: false, capabilities: [], error: err instanceof Error ? err.message : String(err ?? "") };
      accessMs = null;
      serviceCounts = null;
      logFailure("account test", err);
    } finally {
      testPending = false;
      paintForm();
    }
  }

  async function runDetect() {
    updateFormState();
    const address = effectiveEmail().trim();
    if (!looksLikeEmail(address) || detectPending) {
      return;
    }
    detectPending = true;
    clearServerFields();
    detectResult = { text: "", error: "" };
    urlNote = "";
    probeLines = null;
    paintForm();
    try {
      const caFile = caForRequest();
      const result = await api.account.discover({
        email: address,
        ...(caFile ? { caFile } : {}),
      });
      const via = `Found via ${discoverViaLabel(result.via)}`;
      testResult = { ok: false, capabilities: [], error: "" };
      const saved = await applyDiscover(result, address);
      detectResult = { text: saved ? `${via} · Saved` : via, error: "" };
      if (saved) paintTree();
    } catch (err) {
      detectResult = { text: "", error: err instanceof Error ? err.message : String(err ?? "") };
      logFailure("account detect", err);
    } finally {
      detectPending = false;
      paintForm();
    }
  }

  function bindSecretInput() {
    const secretInput = root.querySelector("#account-secret-input");
    if (secretInput) {
      secretInput.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
          event.preventDefault();
          void runTest();
        }
      });
    }
  }

  function bindFormInputs() {
    const formEl = root.querySelector("#accounts-form");
    if (!formEl) {
      return;
    }
    formEl.addEventListener("click", (event) => {
      const choice = event.target instanceof Element ? event.target.closest("#account-icon-choose") : null;
      if (!choice || !formEl.contains(choice)) {
        return;
      }
      event.preventDefault();
      void chooseAccountIcon();
    });
    const colorInput = formEl.querySelector("#account-color-input");
    if (colorInput) {
      void import("../common/coloris.js").then(({ mountColoris }) => {
        mountColoris(colorInput, typeof options.swatches === "function" ? options.swatches() : undefined);
      });
    }
    const browse = formEl.querySelector("#account-ca-browse");
    if (browse) {
      browse.addEventListener("click", () => {
        const dialog = options.host && options.host.dialog;
        if (!dialog || typeof dialog.open !== "function") return;
        void Promise.resolve(dialog.open({ title: "CA file" })).then((picked) => {
          if (typeof picked !== "string" || picked === "") return;
          formState.caFile = picked;
          formState.caOn = true;
          const input = formEl.querySelector("#account-ca-file-input");
          if (input) input.value = picked;
          paintForm();
        });
      });
    }
    const stamp = formEl.querySelector("#account-form-title");
    if (stamp) stamp.addEventListener("click", () => toggleStamp());
    formEl.addEventListener("submit", (event) => event.preventDefault());
    formEl.addEventListener("input", (event) => {
      updateFormState(event);
      paintForm();
    });
    formEl.addEventListener("change", (event) => {
      const target = event.target;
      if (target instanceof Element && target.id === "account-signature-input") {
        void saveAccountSignature(target.value);
        return;
      }
      updateFormState(event);
      paintForm();
    });
  }

  async function loadAccountSignatures() {
    if (!api.signature || typeof api.signature.list !== "function") {
      signatureRows = [];
      signatureDefaults = [];
      signatureIdentities = [];
      return;
    }
    try {
      const [listed, idents] = await Promise.all([
        api.signature.list(),
        api.identity && typeof api.identity.list === "function" ? api.identity.list() : Promise.resolve({ identities: [] }),
      ]);
      signatureRows = listed && Array.isArray(listed.signatures) ? listed.signatures : [];
      signatureDefaults = listed && Array.isArray(listed.defaults) ? listed.defaults : [];
      signatureIdentities = idents && Array.isArray(idents.identities) ? idents.identities : [];
    } catch (err) {
      signatureRows = [];
      signatureDefaults = [];
      signatureIdentities = [];
      logFailure("signature list", err);
    }
  }

  function accountRaId(account) {
    if (!account || typeof account.id !== "string") {
      return "";
    }
    const match = signatureIdentities.find((row) => row.accountId === account.id);
    return match && typeof match.raId === "string" ? match.raId : "";
  }

  function paintAccountSignature(formEl, account) {
    const select = formEl.querySelector("#account-signature-input");
    if (!select) {
      return;
    }
    const raId = accountRaId(account);
    select.replaceChildren();
    const empty = select.ownerDocument.createElement("option");
    empty.value = "";
    empty.textContent = "None";
    select.append(empty);
    for (const row of signatureRows) {
      if (!row || typeof row.id !== "string") {
        continue;
      }
      const option = select.ownerDocument.createElement("option");
      option.value = row.id;
      option.textContent = typeof row.name === "string" ? row.name : row.id;
      select.append(option);
    }
    const chosen = signatureDefaults.find((row) => row.raId === raId);
    select.value = chosen && typeof chosen.signatureId === "string" ? chosen.signatureId : "";
    select.disabled = !account || raId === "";
  }

  async function saveAccountSignature(signatureId) {
    const account = selectedAccount();
    const raId = accountRaId(account);
    if (!account || raId === "" || !api.signature || typeof api.signature.set !== "function") {
      return;
    }
    try {
      await api.signature.set({
        accountId: account.id,
        raId,
        signatureId: signatureId === "" ? null : signatureId,
      });
      await loadAccountSignatures();
      paintForm();
    } catch (err) {
      logFailure("signature default", err);
      showBanner(err);
    }
  }

  bindBars();
  bindAccountStrip();
  bindSecretInput();
  bindFormInputs();
  paintTree();
  paintForm();

  function repaintTimes() {
    if (table) {
      table.setData(accountRows(accounts, timeZone()));
    }
    paintHeader();
  }

  return {
    draftState,
    save,
    cancel,
    refresh,
    repaintTimes,
    setZoom(widthScale, fontScale) {
      tableScale = { width: widthScale, font: fontScale };
      if (table) {
        table.setScale(widthScale, fontScale);
      }
    },
    /* K-Q14: after a zoom change, redraw and re-measure the table. */
    redraw() {
      if (table && typeof table.redraw === "function") {
        table.redraw();
      }
      sizePane(currentColumns());
    },
    destroy() {
      if (accountSearch) {
        accountSearch.stop();
        accountSearch = null;
      }
      if (strip) {
        strip.stop();
        strip = null;
      }
      if (rowMenu) {
        rowMenu.stop();
        rowMenu = null;
      }
      if (table) {
        table.destroy();
        table = null;
      }
      clearForm();
    },
  };
}
