/* Contacts list: shared Tabulator, letter bar, marks, and the split footer. */

import { hasMarks, marksOf } from "../common/marks.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { createTable } from "../common/table.js";
import { openColumnChooser } from "../common/column-chooser.js";
import { dbNavigator, mountBar, paintFooterNav } from "../common/module-bar.js";
import { closedExcept, domainGroupOrder, mailGroupHeader } from "../mail/groups.js";

const HIDEABLE = ["fullName", "email", "organization", "phone"];
const LETTERS = [..."ABCDEFGHIJKLMNOPQRSTUVWXYZ", "0-9"];

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function firstEmail(row) {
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

  function columns() {
    const hidden = typeof options.tableHidden === "function" ? options.tableHidden("contacts") : [];
    const hide = new Set(Array.isArray(hidden) ? hidden : []);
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
          columns: HIDEABLE.map((field) => ({ field, title: field === "fullName" ? "Name" : field[0].toUpperCase() + field.slice(1) })),
          hidden: typeof options.tableHidden === "function" ? options.tableHidden("contacts") : [],
          onChange(next) {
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
      null,
      null,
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
      const reply = await api.contact.list(args);
      if (mine !== generation) {
        return;
      }
      const list = Array.isArray(reply && reply.contacts) ? reply.contacts : [];
      const scoped = typeof view.accountId === "string" && view.accountId !== ""
        ? list.filter((row) => row && row.accountId === view.accountId)
        : list;
      rows = scoped.map((row) => ({
        ...row,
        email: firstEmail(row),
        fullName: textOf(row.fullName),
        organization: textOf(row.organization),
        phone: textOf(row.phone),
        marks: Array.isArray(row.marks) ? row.marks : [],
      }));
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
      hideNever: true,
      onRefresh: () => void refresh(),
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
