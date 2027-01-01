/* Contacts list: shared Tabulator, letter bar, marks, and the split footer. */

import { hasMarks, marksOf } from "../common/marks.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { createTable } from "../common/table.js";
import { openColumnChooser } from "../common/column-chooser.js";
import { dbNavigator, mountBar, paintFooterNav } from "../common/module-bar.js";
import { closedExcept, domainGroupOrder, mailGroupHeader } from "../mail/groups.js";
import { accountSwatch } from "../settings/account-icon.js";

const HIDEABLE = ["fullName", "email", "organization", "phone", "accountIcon", "accountName", "addressBook"];
const OPTIONAL = ["accountIcon", "accountName", "addressBook"];
const LETTERS = [..."ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0-9"];

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function firstEmail(row) {
  if (row && typeof row.primaryEmail === "string" && row.primaryEmail.trim() !== "") {
    return row.primaryEmail;
  }
  if (!row || !Array.isArray(row.emails) || row.emails.length === 0) {
    return "";
  }
  const first = row.emails[0];
  return typeof first === "string" ? first : "";
}

function contactDomain(row) {
  const email = firstEmail(row).trim();
  const at = email.lastIndexOf("@");
  if (at > 0 && at < email.length - 1 && !/\s/.test(email)) {
    return email.slice(at + 1).toLowerCase();
  }
  return "Unknown";
}

function textCell(cell, doc) {
  const span = doc.createElement("span");
  const value = cell.getValue();
  span.textContent = typeof value === "string" ? value : "";
  return span;
}

export function paintLetterBar(root, pressed, onPick) {
  if (!root) {
    return;
  }
  root.replaceChildren();
  for (const letter of LETTERS) {
    const button = root.ownerDocument.createElement("button");
    button.type = "button";
    button.dataset.letter = letter;
    button.textContent = letter;
    button.setAttribute("aria-pressed", pressed === letter ? "true" : "false");
    button.addEventListener("click", () => {
      if (typeof onPick === "function") {
        onPick(letter);
      }
    });
    root.append(button);
  }
}

export function createContactsList(api, host, options = {}) {
  const doc = host.ownerDocument || globalThis.document;
  let table = null;
  let rows = [];
  let shown = [];
  let selected = "";
  let letter = "";
  let query = "";
  let view = {};
  let markPressed = [];
  let domainOn = false;
  let tableGrouped = false;
  let generation = 0;
  let accountsById = new Map();
  let booksById = new Map();
  let listScale = { width: 1, font: 1 };
  let footerEl = null;
  let rowMenu = null;
  const stops = [];

  function paintNav() {
    if (!footerEl) {
      return;
    }
    paintFooterNav(footerEl, shown.map((row) => row.id), selected);
  }

  function groupedRows(list) {
    if (!domainOn) {
      return list;
    }
    return list.map((row) => ({ ...row, listGroup: contactDomain(row) }));
  }

  function keptGroup(list) {
    const row = list.find((item) => item && item.id === selected) || list[0];
    return row && row.listGroup != null ? String(row.listGroup) : "";
  }

  function applyShown() {
    shown = markPressed.length === 0 ? rows.slice() : rows.filter((row) => hasMarks(row, markPressed));
    shown = groupedRows(shown);
    if (table && tableGrouped !== domainOn) {
      table.destroy();
      table = null;
    }
    ensureTable();
    if (table) {
      void Promise.resolve(table.setData(shown)).then(() => {
        if (selected && shown.some((row) => row.id === selected)) {
          table.select(selected, { reveal: false });
          if (typeof options.onSelect === "function") {
            options.onSelect(selected);
          }
        } else if (shown.length > 0) {
          choose(shown[0].id);
        } else {
          selected = "";
          if (typeof options.onSelect === "function") {
            options.onSelect("");
          }
        }
        paintNav();
        if (domainOn && typeof table.openOnly === "function") {
          table.openOnly(keptGroup(shown), true);
        }
        if (typeof table.refit === "function") {
          return table.refit();
        }
        return undefined;
      });
    }
  }

  function choose(id) {
    selected = typeof id === "string" ? id : "";
    if (table && selected !== "") {
      table.select(selected);
    }
    paintNav();
    if (typeof options.onSelect === "function") {
      options.onSelect(selected);
    }
    if (typeof options.saveTableSelected === "function") {
      options.saveTableSelected("contacts", selected);
    }
  }

  function hiddenColumns() {
    const raw = typeof options.tableHidden === "function" ? options.tableHidden("contacts") : [];
    const order = typeof options.tableOrder === "function" ? options.tableOrder("contacts") : [];
    const hide = Array.isArray(raw) ? raw.filter((field) => HIDEABLE.includes(field)) : [];
    const known = OPTIONAL.some((field) => hide.includes(field) || (Array.isArray(order) && order.includes(field)));
    if (!known) {
      for (const field of OPTIONAL) {
        if (!hide.includes(field)) {
          hide.push(field);
        }
      }
    }
    return hide;
  }

  function rememberOptionalColumns() {
    const order = typeof options.tableOrder === "function" ? options.tableOrder("contacts") : [];
    if (typeof options.saveTableOrder !== "function") {
      return;
    }
    const next = Array.isArray(order) ? [...order] : [];
    for (const field of OPTIONAL) {
      if (!next.includes(field)) {
        next.push(field);
      }
    }
    options.saveTableOrder("contacts", next);
  }

  function columns() {
    const hide = new Set(hiddenColumns());
    return [
      {
        title: "Name",
        field: "fullName",
        sorter: "string",
        widthGrow: 2,
        minWidth: 80,
        visible: !hide.has("fullName"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Email",
        field: "email",
        sorter: "string",
        widthGrow: 2,
        minWidth: 70,
        visible: !hide.has("email"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Organization",
        field: "organization",
        sorter: "string",
        widthGrow: 1,
        minWidth: 60,
        visible: !hide.has("organization"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Phone",
        field: "phone",
        sorter: "string",
        widthGrow: 1,
        minWidth: 60,
        visible: !hide.has("phone"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Account Icon",
        field: "accountIcon",
        headerSort: false,
        width: 56,
        minWidth: 40,
        visible: !hide.has("accountIcon"),
        formatter: (cell) => {
          const data = cell.getRow().getData();
          const account = accountsById.get(data && data.accountId) || { icon: "", color: "" };
          return accountSwatch(account, doc);
        },
      },
      {
        title: "Account Name",
        field: "accountName",
        sorter: "string",
        width: 120,
        minWidth: 72,
        visible: !hide.has("accountName"),
        formatter: (cell) => textCell(cell, doc),
      },
      {
        title: "Address book",
        field: "addressBook",
        sorter: "string",
        width: 140,
        minWidth: 72,
        visible: !hide.has("addressBook"),
        formatter: (cell) => textCell(cell, doc),
      },
    ];
  }

  function ensureTable() {
    if (table) {
      return;
    }
    host.replaceChildren();
    table = createTable(host, {
      id: "contacts",
      indicator: true,
      onIndicatorHeader(anchor) {
        openColumnChooser(anchor, {
          columns: [
            { field: "fullName", title: "Name" },
            { field: "email", title: "Email" },
            { field: "organization", title: "Organization" },
            { field: "phone", title: "Phone" },
            { field: "accountIcon", title: "Account Icon" },
            { field: "accountName", title: "Account Name" },
            { field: "addressBook", title: "Address book" },
          ],
          hidden: hiddenColumns(),
          onChange(next) {
            rememberOptionalColumns();
            if (typeof options.saveTableHidden === "function") {
              options.saveTableHidden("contacts", next);
            }
            const hide = new Set(Array.isArray(next) ? next : []);
            if (table && typeof table.setColumnVisible === "function") {
              for (const field of HIDEABLE) {
                table.setColumnVisible(field, !hide.has(field));
              }
            }
          },
        });
      },
      columns: columns(),
      data: [],
      rowId: "id",
      select: true,
      filter: true,
      ...(domainOn ? {
        groupBy: "listGroup",
        groupHeader: (value, count) => mailGroupHeader(value, count, doc),
        groupOrder: (groupRows) => {
          const labels = [];
          for (const row of Array.isArray(groupRows) ? groupRows : []) {
            const key = row && row.listGroup != null ? String(row.listGroup) : "";
            if (key !== "" && !labels.includes(key)) {
              labels.push(key);
            }
          }
          return domainGroupOrder(labels);
        },
        closedGroups: closedExcept(shown, keptGroup(shown)),
      } : {}),
      onRowClick(row) {
        if (row && typeof row.id === "string") {
          choose(row.id);
        }
      },
    });
    tableGrouped = domainOn;
    table.setScale(listScale.width, listScale.font);
    bindListMenu();
  }

  function bindListMenu() {
    if (rowMenu) {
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
        if (id !== "") {
          choose(id);
        }
      },
      actions(data) {
        return listActions(data);
      },
      selectedRow() {
        return host.querySelector(".tabulator-row.tabulator-selected")
          || host.querySelector(".tabulator-row:not(.tabulator-calcs)");
      },
      onMark(data, name, on) {
        void setMark(data, name, on);
      },
    });
  }

  function listActions(data) {
    const email = firstEmail(data);
    const phone = textOf(data && data.phone);
    return [
      {
        id: "compose",
        label: "Compose",
        icon: "mail.nav.compose",
        enabled: email !== "",
        onClick: () => {
          if (typeof options.onCompose === "function") {
            void options.onCompose(email, textOf(data && data.fullName));
          }
        },
      },
      {
        id: "copy-email",
        label: "Copy email",
        icon: "row.copy",
        enabled: email !== "",
        onClick: () => {
          if (typeof options.onCopy === "function") {
            void options.onCopy(email);
          }
        },
      },
      {
        id: "copy-phone",
        label: "Copy phone",
        icon: "row.copy",
        enabled: phone !== "",
        onClick: () => {
          if (typeof options.onCopy === "function") {
            void options.onCopy(phone);
          }
        },
      },
      {
        id: "delete",
        label: "Delete",
        icon: "row.delete",
        enabled: Boolean(data && typeof data.id === "string" && data.id !== ""),
        onClick: () => {
          if (typeof options.onDelete === "function") {
            void options.onDelete(data);
          }
        },
      },
      {
        id: "move",
        label: "Move",
        icon: "row.move",
        enabled: Boolean(data && typeof data.id === "string" && data.id !== ""),
        onClick: () => {
          if (typeof options.onMove === "function") {
            void options.onMove(data);
          }
        },
      },
      {
        id: "reload",
        label: "Reload",
        icon: "row.reload",
        enabled: true,
        onClick: () => {
          void refresh();
        },
      },
    ];
  }

  async function setMark(data, name, on) {
    if (!data || typeof data.id !== "string") {
      return;
    }
    const next = on ? [...new Set([...marksOf(data), name])] : marksOf(data).filter((item) => item !== name);
    data.marks = next;
    const row = rows.find((item) => item && item.id === data.id);
    if (row) {
      row.marks = next;
    }
    applyShown();
    try {
      const reply = await api.mark.set({ kind: "contact", id: data.id, mark: name, on });
      if (reply && Array.isArray(reply.marks)) {
        data.marks = reply.marks;
        if (row) {
          row.marks = reply.marks;
        }
        applyShown();
      }
    } catch (err) {
      if (typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    }
  }

  async function refresh() {
    const mine = ++generation;
    ensureTable();
    const args = { offset: 0, limit: 10000 };
    if (typeof view.bookId === "string" && view.bookId !== "") {
      args.bookId = view.bookId;
    }
    if (typeof view.smartId === "string" && view.smartId !== "") {
      args.smartId = view.smartId;
    }
    if (letter !== "") {
      args.letter = letter;
    }
    if (query !== "") {
      args.query = query;
    }
    try {
      const [reply, accounts, books] = await Promise.all([
        api.contact.list(args),
        api.account && typeof api.account.list === "function" ? api.account.list() : Promise.resolve({ accounts: [] }),
        api.addressbook && typeof api.addressbook.list === "function" ? api.addressbook.list() : Promise.resolve({ books: [] }),
      ]);
      if (mine !== generation) {
        return;
      }
      accountsById = new Map();
      for (const account of Array.isArray(accounts && accounts.accounts) ? accounts.accounts : []) {
        if (account && typeof account.id === "string") {
          accountsById.set(account.id, account);
        }
      }
      booksById = new Map();
      for (const book of Array.isArray(books && books.books) ? books.books : []) {
        if (book && typeof book.id === "string") {
          booksById.set(book.id, book);
          if (typeof book.raId === "string" && book.id.includes("/")) {
            booksById.set(book.id.slice(book.id.indexOf("/") + 1), book);
          }
        }
      }
      const list = Array.isArray(reply && reply.contacts) ? reply.contacts : [];
      const scoped = typeof view.accountId === "string" && view.accountId !== ""
        ? list.filter((row) => row && row.accountId === view.accountId)
        : list;
      rows = scoped.map((row) => {
        const account = accountsById.get(row.accountId) || {};
        const names = [];
        for (const bookId of Array.isArray(row.bookIds) ? row.bookIds : []) {
          const book = booksById.get(bookId) || booksById.get(`${row.raId}/${bookId}`);
          if (book && typeof book.name === "string" && book.name !== "" && !names.includes(book.name)) {
            names.push(book.name);
          }
        }
        names.sort((a, b) => a.localeCompare(b));
        return {
          ...row,
          email: firstEmail(row),
          fullName: textOf(row.fullName),
          organization: textOf(row.organization),
          phone: textOf(row.phone),
          accountName: typeof account.name === "string" ? account.name : "",
          addressBook: names.join(", "),
          marks: Array.isArray(row.marks) ? row.marks : [],
        };
      });
      const stored = typeof options.tableSelected === "function" ? options.tableSelected("contacts") : "";
      if (stored && rows.some((row) => row.id === stored)) {
        selected = stored;
      } else if (selected && !rows.some((row) => row.id === selected)) {
        selected = "";
      }
      applyShown();
    } catch (err) {
      if (mine === generation && typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    }
  }

  function paintLetters() {
    paintLetterBar(options.letters, letter, (next) => {
      letter = letter === next ? "" : next;
      paintLetters();
      void refresh();
      if (typeof options.onLetter === "function") {
        options.onLetter(letter);
      }
    });
    if (options.letters) {
      options.letters.style.fontSize = `${listScale.font}em`;
    }
  }

  paintLetters();

  if (options.footer) {
    footerEl = mountBar(options.footer, dbNavigator({
      label: "Contact navigation",
      noun: "contact",
      canAdd: true,
      onRefresh: () => void refresh(),
      actions: {
        add: { onClick: () => { if (typeof options.onAdd === "function") options.onAdd(); } },
        clone: { onClick: () => { if (typeof options.onClone === "function") options.onClone(); } },
        delete: { onClick: () => { if (typeof options.onDelete === "function") options.onDelete(); } },
      },
      onNav(action) {
        const ids = shown.map((row) => row.id);
        const index = ids.indexOf(selected);
        if (action === "first" && ids.length > 0) {
          choose(ids[0]);
        } else if (action === "last" && ids.length > 0) {
          choose(ids[ids.length - 1]);
        } else if ((action === "prev" || action === "pagePrev") && index > 0) {
          choose(ids[index - 1]);
        } else if ((action === "next" || action === "pageNext") && index >= 0 && index < ids.length - 1) {
          choose(ids[index + 1]);
        }
      },
      menu: options.menu || { open() {} },
    }, doc));
    paintNav();
  }

  if (typeof api.on === "function") {
    stops.push(api.on("contacts.changed", () => {
      void refresh();
    }));
  }

  return {
    open(next) {
      view = next && typeof next === "object" ? next : {};
      return refresh();
    },
    refresh,
    select(id) {
      choose(typeof id === "string" ? id : "");
    },
    setQuery(next) {
      query = typeof next === "string" ? next.trim() : "";
      return refresh();
    },
    query() {
      return query;
    },
    setLetter(next) {
      letter = typeof next === "string" ? next : "";
      paintLetters();
      return refresh();
    },
    letter() {
      return letter;
    },
    setMarkFilter(pressed) {
      markPressed = Array.isArray(pressed) ? pressed.filter((name) => typeof name === "string") : [];
      applyShown();
    },
    setDomain(on) {
      domainOn = on === true;
      applyShown();
    },
    domain() {
      return domainOn;
    },
    expandGroups() {
      if (table && typeof table.expandAll === "function") {
        table.expandAll();
      }
    },
    collapseGroups() {
      if (table && typeof table.collapseAll === "function") {
        table.collapseAll();
      }
    },
    clearBrowse() {
      query = "";
      letter = "";
      paintLetters();
      return refresh();
    },
    selectedId() {
      return selected;
    },
    selectedRow() {
      return shown.find((row) => row.id === selected) || null;
    },
    setZoom(widthScale, fontScale) {
      listScale = { width: widthScale, font: fontScale };
      if (table && typeof table.setScale === "function") {
        table.setScale(widthScale, fontScale);
      }
      if (options.letters) {
        options.letters.style.fontSize = `${fontScale}em`;
      }
      if (table && typeof table.refit === "function") {
        void table.refit();
      }
    },
    stop() {
      generation += 1;
      while (stops.length > 0) {
        const stop = stops.pop();
        stop();
      }
      if (table && typeof table.destroy === "function") {
        table.destroy();
      }
      table = null;
    },
  };
}
