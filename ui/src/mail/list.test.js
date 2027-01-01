/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";

const made = [];
vi.mock("tabulator-tables", () => {
  class Tabulator {
    static registered = [];
    static registerModule(list) {
      Tabulator.registered.push(...list);
    }
    constructor(el, options) {
      this.el = el;
      this.options = options;
      this.handlers = {};
      this.replaced = [];
      made.push(this);
    }
    on(name, fn) {
      this.handlers[name] = fn;
    }
    replaceData(data) {
      this.replaced.push(data);
      this.options.data = data;
      return Promise.resolve();
    }
    destroy() {
      this.destroyed = true;
    }
    deselectRow() {
      this.picked = null;
    }
    selectRow(id) {
      this.picked = id;
    }
    getRow(id) {
      const rows = this.options.data || [];
      return rows.some((row) => row.id === id) ? { id, reformat() {} } : null;
    }
    getRows() {
      return (this.options.data || []).map((row) => ({ getIndex: () => row.id }));
    }
    setFilter() {}
    clearFilter() {}
    getColumns() {
      return this.liveColumns || [];
    }
    scrollToRow() {
      return Promise.resolve();
    }
    setGroupValues() {}
    getGroups() {
      return [];
    }
  }
  const mod = (name) => name;
  return {
    Tabulator,
    FormatModule: mod("format"),
    InteractionModule: mod("interaction"),
    ResizeTableModule: mod("resizeTable"),
    GroupRowsModule: mod("groupRows"),
    SortModule: mod("sort"),
    ColumnCalcsModule: mod("columnCalcs"),
    SelectRowModule: mod("selectRow"),
    ExportModule: mod("export"),
    DownloadModule: mod("download"),
    ResizeColumnsModule: mod("resizeColumns"),
    MoveColumnsModule: mod("moveColumns"),
    FilterModule: mod("filter"),
    FrozenColumnsModule: mod("frozenColumns"),
    TabulatorFull: "full",
  };
});

import { createKeys } from "../common/keys.js";
import { setAppliedIcons } from "../common/icons/registry.js";
import { configureFormats, formatInstant } from "../formats.js";
import { dateGroupLabel } from "./groups.js";
import { createMailList, flagsColumnWidth, formatCompactSize, formatListCount } from "./list.js";

function fakeApi(replies) {
  const calls = [];
  const listeners = new Set();
  let n = 0;
  return {
    calls,
    message: {
      list(body) {
        calls.push(body);
        const reply = replies[Math.min(n, replies.length - 1)];
        n += 1;
        return Promise.resolve(reply);
      },
    },
    on(name, fn) {
      listeners.add({ name, fn });
      return () => {
        for (const item of listeners) {
          if (item.fn === fn) {
            listeners.delete(item);
          }
        }
      };
    },
    emit(name, payload) {
      for (const item of [...listeners]) {
        if (item.name === name) {
          item.fn(payload);
        }
      }
    },
  };
}

const first = {
  accountId: "foods",
  total: 5,
  messages: [
    { id: "a", from: "<img src=x onerror=alert(1)>", subject: "<b>Hi</b>" },
    { id: "b", from: "Ann", subject: "Hello" },
  ],
};

const second = {
  accountId: "foods",
  total: 12000,
  messages: [
    { id: "a", from: "Ann", subject: "Still", seen: false },
    { id: "c", from: "Bea", subject: "Next", seen: true },
  ],
};

test("formatListCount groups digits and says how many of the total are listed", () => {
  expect(formatListCount(3, 3)).toBe("3");
  expect(formatListCount(0, 0)).toBe("0");
  expect(formatListCount(1000, 1000)).toBe("1,000");
  expect(formatListCount(2, 5)).toBe("2 of 5");
  expect(formatListCount(1000, 12345)).toBe("1,000 of 12,345");
  expect(formatListCount(1.5, 2)).toBe("");
});

test("formatCompactSize uses a whole number and a unit under 1000", () => {
  expect(formatCompactSize(0)).toBe("0 B");
  expect(formatCompactSize(999)).toBe("999 B");
  expect(formatCompactSize(1000)).toBe("1 KB");
  expect(formatCompactSize(1536)).toBe("2 KB");
  expect(formatCompactSize(999500)).toBe("1 MB");
  expect(formatCompactSize(1500 + 2400)).toBe("4 KB");
  expect(formatCompactSize(-1)).toBe("");
  expect(flagsColumnWidth(0)).toBe(flagsColumnWidth(3));
  expect(flagsColumnWidth(5)).toBeGreaterThan(flagsColumnWidth(3));
});

function column(table, field) {
  return table.options.columns.find((item) => item.field === field);
}

function cell(data, field) {
  return {
    getValue: () => data[field],
    getRow: () => ({ getData: () => data }),
  };
}

test("the mail list shows the folder columns as text and reloads for that account", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const api = fakeApi([first, second, first]);
  const list = createMailList(api, pane, {
    keys,
    mailboxOf(id) {
      if (id === "mbx:foods/a1:out") {
        return { role: "sent", swatch: "#336699" };
      }
      return { role: "inbox", swatch: "red" };
    },
  });
  expect(pane.querySelector(".mail-list-count")).toBeNull();

  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(1));
  const table = made[0];
  expect(table.options.height).toBe("100%");
  expect(table.options.renderVertical).toBe("virtual");
  expect(table.options.pagination).toBeUndefined();
  expect(table.options.selectableRows).toBe(true);
  expect(typeof table.handlers.rowClick).toBe("function");
  expect(table.options.columns.map((item) => item.field)).toEqual([
    "__pav_indicator",
    "swatch",
    "flags",
    "from",
    "subject",
    "preview",
    "receivedAt",
    "size",
    "hasAttachment",
    "accountIcon",
    "accountName",
    "folder",
  ]);
  expect(column(table, "accountIcon").visible).toBe(false);
  expect(column(table, "accountName").visible).toBe(false);
  expect(column(table, "folder").visible).toBe(false);
  expect(column(table, "from").title).toBe("From");
  expect(column(table, "swatch").bottomCalc).toBeUndefined();
  expect(column(table, "from").bottomCalc([], [{ id: "a" }, { id: "b" }])).toBe(2);
  expect(column(table, "from").bottomCalcFormatter({ getValue: () => 1200 }).textContent).toBe("1,200");
  expect(column(table, "swatch")).toMatchObject({ width: 10, minWidth: 10, resizable: false });
  expect(column(table, "from")).toMatchObject({ width: 180, minWidth: 96 });
  expect(column(table, "from").widthGrow).toBeUndefined();
  expect(column(table, "subject")).toMatchObject({ widthGrow: 1, minWidth: 120 });
  expect(column(table, "subject").width).toBeUndefined();
  expect(column(table, "preview")).toMatchObject({ width: 160, minWidth: 80 });
  expect(column(table, "preview").widthGrow).toBeUndefined();
  expect(column(table, "subject").width).toBeUndefined();
  expect(column(table, "receivedAt")).toMatchObject({ width: 108, minWidth: 72 });
  expect(column(table, "flags")).toMatchObject({ width: flagsColumnWidth(3), minWidth: flagsColumnWidth(3) });
  expect(column(table, "size")).toMatchObject({ width: 72, minWidth: 64, hozAlign: "right" });
  expect(column(table, "size").bottomCalc([1000, 500])).toBe(1500);
  expect(column(table, "size").bottomCalcFormatter({ getValue: () => 1500 }).textContent).toBe("2 KB");
  expect(column(table, "hasAttachment")).toMatchObject({ width: 30, minWidth: 30, resizable: false });
  expect(table.options.layout).toBe("fitColumns");
  expect(table.options.movableColumns).toBe(true);
  expect(table.options.columnDefaults.resizable).toBe("header");
  expect(["from", "subject", "receivedAt", "size"].map((field) => column(table, field).headerSort)).not.toContain(false);
  expect(column(table, "from").sorter).toBe("string");
  expect(column(table, "subject").sorter).toBe("string");
  expect(column(table, "receivedAt").sorter).toBe("number");
  expect(column(table, "size").sorter).toBe("number");
  expect(["swatch", "flags", "preview", "hasAttachment"].every((field) => column(table, field).headerSort === false)).toBe(true);
  expect(table.options.columnDefaults.headerSortTristate).toBe(true);
  expect(table.options.data.map((row) => row.id)).toEqual(["b", "a"]);
  expect(pane.querySelector(".mail-list-count")).toBeNull();

  const sample = {
    id: "a",
    from: "<img src=x onerror=alert(1)>",
    to: "<b>Pat</b>",
    subject: "<b>Hi</b>",
    preview: "<script>x</script>",
    receivedAt: Date.parse("2020-01-15T20:00:00.000Z"),
    seen: false,
    flagged: true,
    answered: true,
    forwarded: true,
    hasAttachment: true,
    size: 1536,
    marks: ["heart", "star"],
  };
  const from = column(table, "from").formatter(cell(sample, "from"));
  const subject = column(table, "subject").formatter(cell(sample, "subject"));
  const preview = column(table, "preview").formatter(cell(sample, "preview"));
  const when = column(table, "receivedAt").formatter(cell(sample, "receivedAt"));
  const flags = column(table, "flags").formatter(cell(sample, "flags"));
  const file = column(table, "hasAttachment").formatter(cell(sample, "hasAttachment"));
  const bar = column(table, "swatch").formatter(cell(sample, "swatch"));
  expect(from.textContent).toBe("<img src=x onerror=alert(1)>");
  expect(from.querySelector("img")).toBeNull();
  expect(from.childNodes.length).toBe(1);
  expect(from.childNodes[0].nodeType).toBe(Node.TEXT_NODE);
  expect(subject.textContent).toBe("<b>Hi</b>");
  expect(subject.querySelector("b")).toBeNull();
  expect(preview.textContent).toBe("<script>x</script>");
  expect(preview.querySelector("script")).toBeNull();
  expect(when.textContent).toBe("2020-01-15");
  expect(when.textContent).toBe(formatInstant(sample.receivedAt, "dateShort"));
  expect(flags.querySelector(".mail-unread")).not.toBeNull();
  expect(flags.querySelector(".mail-flag").dataset.iconKey).toBe("mail.list.flag");
  expect(flags.querySelector(".mail-answered")).not.toBeNull();
  expect(flags.querySelector(".mail-forwarded")).not.toBeNull();
  expect(flags.querySelectorAll(".pav-row-mark")).toHaveLength(2);
  expect(flags.querySelector("img, b, script")).toBeNull();
  expect(column(table, "size").formatter(cell(sample, "size")).textContent).toBe("2 KB");
  expect(file.classList.contains("mail-file")).toBe(true);
  expect(file.dataset.iconKey).toBe("mail.list.file");
  expect(file.classList.contains("fa-paperclip")).toBe(true);
  setAppliedIcons({ "mail.list.file": "<i class=\"fa-solid fa-star\"></i>" });
  try {
    const changed = column(table, "hasAttachment").formatter(cell(sample, "hasAttachment"));
    expect(changed.dataset.iconKey).toBe("mail.list.file");
    expect(changed.classList.contains("fa-star")).toBe(true);
    expect(changed.classList.contains("mail-file")).toBe(true);
  } finally {
    setAppliedIcons({});
  }
  expect(bar.style.background).toBe("");

  pane.querySelector(".mail-list-table").click();
  expect(api.calls).toHaveLength(1);
  expect(api.calls[0]).toEqual({ view: { kind: "mailbox", id: "mbx:foods/a1:in" } });

  table.handlers.tableBuilt();
  table.handlers.rowClick(null, { getData: () => first.messages[1] });
  expect(table.picked).toBe("b");

  const host = pane.querySelector(".mail-list-table");
  host.focus();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "j", bubbles: true }));
  expect(table.picked).toBe("a");
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "k", bubbles: true }));
  expect(table.picked).toBe("b");
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  expect(table.picked).toBe("b");
  expect(api.calls).toHaveLength(1);

  api.emit("mail.messages_changed", { accountId: "courses", created: ["x"], updated: [], destroyed: [] });
  await Promise.resolve();
  expect(api.calls).toHaveLength(1);

  api.emit("mail.messages_changed", { accountId: "foods", created: ["c"], updated: [], destroyed: [] });
  await vi.waitFor(() => expect(api.calls).toHaveLength(2));
  expect(table.replaced.at(-1).map((row) => row.id)).toEqual(["c", "a"]);
  expect(pane.querySelector(".mail-list-count")).toBeNull();
  expect(table.picked).toBe("a");

  await list.open("mbx:foods/a1:out");
  await vi.waitFor(() => expect(made.length).toBe(2));
  expect(column(made[1], "to").title).toBe("To");
  const sentBar = column(made[1], "swatch").formatter(cell(sample, "swatch"));
  expect(sentBar.style.backgroundColor).toBe("rgb(51, 102, 153)");
  made[1].handlers.tableBuilt();

  await list.open("");
  expect(pane.querySelector(".mail-list-count")).toBeNull();
  expect(made[1].replaced.at(-1)).toEqual([]);

  api.emit("mail.messages_changed", { accountId: "foods", created: [], updated: ["a"], destroyed: [] });
  await Promise.resolve();
  expect(api.calls).toHaveLength(3);

  list.stop();
  expect(made[1].destroyed).toBe(true);
  keys.destroy();
  root.remove();
});

test("mail list zoom scales the table and leaves the pane alone", async () => {
  const pane = document.createElement("div");
  pane.className = "pane pane-list";
  document.body.append(pane);
  const list = createMailList(fakeApi([first]), pane);
  const before = made.length;
  list.setZoom(1.8, 1.5);
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  list.setZoom(1.8, 1.5);
  expect(pane.style.zoom).toBe("");
  expect(pane.querySelector(".mail-list-table").style.fontSize).toBe("150%");
  list.stop();
  pane.remove();
});

function sizedColumn(field, width, grow) {
  return {
    getField: () => field,
    getWidth: () => width,
    isVisible: () => true,
    getElement: () => null,
    getDefinition: () => (grow ? { field, widthGrow: grow } : { field, width }),
  };
}

test("saved From and preview widths stay fixed and Subject fills the pane", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const saved = [];
  let stored = { from: 200, subject: 300, preview: 100, receivedAt: 140, hasAttachment: 90 };
  const list = createMailList(fakeApi([first]), pane, {
    tableWidths: () => stored,
    saveTableWidths(id, widths) {
      saved.push([id, widths]);
      stored = widths;
    },
    mailboxOf(id) {
      return id.endsWith(":out") ? { role: "sent" } : { role: "inbox" };
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  expect(column(table, "from")).toMatchObject({ width: 200, minWidth: 96 });
  expect(column(table, "from").widthGrow).toBeUndefined();
  expect(column(table, "subject")).toMatchObject({ widthGrow: 1, minWidth: 120 });
  expect(column(table, "subject").width).toBeUndefined();
  expect(column(table, "preview")).toMatchObject({ width: 100, minWidth: 80 });
  expect(column(table, "preview").widthGrow).toBeUndefined();
  expect(column(table, "receivedAt")).toMatchObject({ width: 140, minWidth: 72 });
  expect(column(table, "hasAttachment")).toMatchObject({ width: 30, minWidth: 30, resizable: false });
  expect(column(table, "hasAttachment").lockWidth).toBeUndefined();
  table.liveColumns = [
    sizedColumn("from", 180, 200),
    sizedColumn("subject", 340, 300),
    sizedColumn("preview", 90, 100),
  ];
  table.handlers.tableBuilt();
  table.handlers.columnResized(sizedColumn("subject", 340, 300));
  expect(saved.at(-1)).toEqual(["mail", { receivedAt: 140, from: 180, preview: 90 }]);

  table.handlers.columnResized(sizedColumn("receivedAt", 150, 0));
  expect(saved.at(-1)).toEqual(["mail", { from: 180, preview: 90, receivedAt: 150 }]);
  table.handlers.columnResized(sizedColumn("hasAttachment", 80, 0));
  expect(saved.at(-1)).toEqual(["mail", { from: 180, preview: 90, receivedAt: 150 }]);

  await list.open("mbx:foods/a1:out");
  await vi.waitFor(() => expect(made.length).toBe(before + 2));
  expect(column(made[before + 1], "to")).toMatchObject({ width: 180, minWidth: 96 });
  expect(column(made[before + 1], "to").widthGrow).toBeUndefined();
  made[before + 1].liveColumns = [
    sizedColumn("to", 160, 180),
    sizedColumn("subject", 300, 340),
    sizedColumn("preview", 110, 90),
  ];
  made[before + 1].handlers.tableBuilt();
  made[before + 1].handlers.columnResized(sizedColumn("to", 160, 180));
  expect(saved.at(-1)).toEqual(["mail", { receivedAt: 150, from: 160, preview: 90 }]);
  list.stop();
  pane.remove();
});

test("a saved Subject width is ignored and an out-of-range From width uses 180", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const list = createMailList(fakeApi([first]), pane, {
    tableWidths: () => ({ subject: 300, from: 5000 }),
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made.at(-1);
  expect(column(table, "from")).toMatchObject({ width: 180, minWidth: 96 });
  expect(column(table, "subject")).toMatchObject({ widthGrow: 1, minWidth: 120 });
  expect(column(table, "preview")).toMatchObject({ width: 160, minWidth: 80 });
  list.stop();
  pane.remove();
});

test("opening a folder again selects that folder's message and scroll", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  let place = { mailbox: "mbx:foods/a1:in", selected: "b", top: 20, left: 4 };
  const other = {
    accountId: "foods",
    total: 1,
    messages: [{ id: "b", from: "Bea", subject: "Other" }],
  };
  const list = createMailList(fakeApi([first, other]), pane, {
    tablePlace: () => place,
    saveTablePlace(_id, next) {
      place = next;
    },
    mailboxOf() {
      return { role: "inbox" };
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  expect(table.options.scroll).toBeUndefined();
  const holder = document.createElement("div");
  holder.className = "tabulator-tableholder";
  table.el.append(holder);
  Object.defineProperty(table.el, "offsetWidth", { configurable: true, value: 400 });
  Object.defineProperty(table.el, "offsetHeight", { configurable: true, value: 300 });
  table.handlers.tableBuilt();
  expect(table.picked).toBe("b");
  expect(holder.scrollTop).toBe(20);
  expect(holder.scrollLeft).toBe(4);

  await list.open("mbx:foods/a1:else");
  expect(table.picked).toBe("b");
  expect(holder.scrollTop).toBe(0);
  expect(place.mailbox).toBe("mbx:foods/a1:else");
  expect(place.selected).toBe("b");
  list.stop();
  pane.remove();
});

test("page, home, and end move the selected message", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const messages = [
    { id: "a", from: "A", subject: "A" },
    { id: "b", from: "B", subject: "B" },
    { id: "c", from: "C", subject: "C" },
    { id: "d", from: "D", subject: "D" },
  ];
  const list = createMailList(fakeApi([{ accountId: "foods", total: 4, messages }]), pane, {
    keys,
    mailboxOf() {
      return { role: "inbox" };
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  const host = pane.querySelector(".mail-list-table");
  const row = document.createElement("div");
  row.className = "tabulator-row";
  row.getBoundingClientRect = () => ({ height: 20, width: 10, top: 0, left: 0, bottom: 20, right: 10, x: 0, y: 0 });
  const holder = document.createElement("div");
  holder.className = "tabulator-tableholder";
  Object.defineProperty(holder, "clientHeight", { value: 50 });
  host.append(row, holder);
  table.handlers.tableBuilt();
  host.tabIndex = 0;
  host.focus();
  const press = (key) => {
    document.dispatchEvent(new KeyboardEvent("keydown", { key, bubbles: true }));
  };
  press("End");
  expect(table.picked).toBe("a");
  press("Home");
  expect(table.picked).toBe("d");
  press("PageDown");
  expect(table.picked).toBe("b");
  press("PageUp");
  expect(table.picked).toBe("d");
  list.stop();
  keys.destroy();
  root.remove();
});

test("a click, k, and Enter tell the reader which message is selected", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const picked = [];
  const list = createMailList(fakeApi([first]), pane, {
    keys,
    onSelect(id) {
      picked.push(id);
    },
    mailboxOf() {
      return { role: "inbox" };
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  expect(picked.at(-1)).toBe("a");
  table.handlers.tableBuilt();
  expect(table.picked).toBe("a");
  table.handlers.rowClick(null, { getData: () => ({ id: "a" }) });
  expect(picked.at(-1)).toBe("a");
  expect(table.picked).toBe("a");
  const host = pane.querySelector(".mail-list-table");
  host.tabIndex = 0;
  host.focus();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "k", bubbles: true }));
  expect(picked.at(-1)).toBe("b");
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  expect(picked.at(-1)).toBe("b");
  expect(picked.filter((id) => id === "b").length).toBeGreaterThan(1);
  list.stop();
  keys.destroy();
  root.remove();
});

test("opening a folder selects a row without choosing it", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const picked = [];
  const chosen = [];
  const list = createMailList(fakeApi([first]), pane, {
    keys,
    onSelect(id) {
      picked.push(id);
    },
    onChoose(row) {
      chosen.push(row.id);
    },
    mailboxOf() {
      return { role: "inbox" };
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  table.handlers.tableBuilt();
  expect(picked.at(-1)).toBe("a");
  expect(chosen).toEqual([]);
  table.handlers.rowClick(null, { getData: () => ({ id: "a" }) });
  expect(chosen).toEqual(["a"]);
  const host = pane.querySelector(".mail-list-table");
  host.tabIndex = 0;
  host.focus();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "k", bubbles: true }));
  expect(picked.at(-1)).toBe("b");
  expect(chosen).toEqual(["a"]);
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  expect(chosen).toEqual(["a", "b"]);
  list.stop();
  keys.destroy();
  root.remove();
});

test("Ctrl+Enter opens the selected row in a tab and leaves the home pane", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const picked = [];
  const tabbed = [];
  const wired = {
    accountId: "foods",
    total: 1,
    messages: [{ id: "e1", raId: "foods/a1", from: "Ann", subject: "One" }],
  };
  const list = createMailList(fakeApi([wired]), pane, {
    keys,
    onSelect(id) {
      picked.push(id);
    },
    onOpenTab(row) {
      tabbed.push(row);
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  table.handlers.tableBuilt();
  const host = pane.querySelector(".mail-list-table");
  host.tabIndex = 0;
  host.focus();
  const opened = picked.length;
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", ctrlKey: true, bubbles: true }));
  expect(tabbed).toHaveLength(1);
  expect(tabbed[0].id).toBe("e1");
  expect(picked.length).toBe(opened);
  list.stop();
  keys.destroy();
  root.remove();
});

test("a row with raId opens as msg:<raId>:<id>", async () => {
  const root = document.createElement("div");
  const pane = document.createElement("div");
  root.append(pane);
  document.body.append(root);
  const keys = createKeys(root);
  const picked = [];
  const wired = {
    accountId: "foods",
    total: 2,
    messages: [
      { id: "e1", raId: "foods/a1", from: "Ann", subject: "One" },
      { id: "e:2", raId: "foods/a1", from: "Bea", subject: "Two" },
    ],
  };
  const list = createMailList(fakeApi([wired]), pane, {
    keys,
    onSelect(id) {
      picked.push(id);
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  table.handlers.tableBuilt();
  table.handlers.rowClick(null, { getData: () => ({ id: "e1" }) });
  expect(picked.at(-1)).toBe("msg:foods/a1:e1");
  expect(table.picked).toBe("e1");
  const host = pane.querySelector(".mail-list-table");
  host.tabIndex = 0;
  host.focus();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "k", bubbles: true }));
  expect(picked.at(-1)).toBe("msg:foods/a1:e:2");
  expect(table.picked).toBe("e:2");
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Enter", bubbles: true }));
  expect(picked.at(-1)).toBe("msg:foods/a1:e:2");
  list.stop();
  keys.destroy();
  root.remove();
});

test("the mail navigator uses the shared slots and leaves message edits unavailable", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  footer.className = "button-bar";
  document.body.append(pane, footer);
  const list = createMailList(fakeApi([first]), pane, {
    footer,
    menu: { open() {} },
  });
  expect([...footer.querySelectorAll(".pav-module-nav button")].map((b) => b.dataset.moduleAction || b.dataset.step)).toEqual([
    "first", "pagePrev", "prev", "refresh", "add", "clone", "delete", "export", "settings", "next", "pageNext", "last",
  ]);
  expect(footer.querySelectorAll(".pav-nav-gap")).toHaveLength(2);
  expect(footer.querySelector('[data-module-action="add"]').disabled).toBe(true);
  expect(footer.querySelector('[data-module-action="clone"]').disabled).toBe(true);
  expect(footer.querySelector('[data-module-action="delete"]').disabled).toBe(true);
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBeGreaterThan(0));
  made.at(-1).handlers.tableBuilt();
  expect(footer.querySelector('[data-module-action="export"]').disabled).toBe(false);
  list.stop();
  pane.remove();
  footer.remove();
});

test("indicator and Ctrl toggle the selection, Shift ranges, and a plain click opens one row", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const opened = [];
  const rows = {
    accountId: "foods",
    total: 3,
    messages: [
      { id: "a", from: "Ann", subject: "One", raId: "foods/a1" },
      { id: "b", from: "Bea", subject: "Two", raId: "foods/a1" },
      { id: "c", from: "Cy", subject: "Three", raId: "foods/a1" },
    ],
  };
  const list = createMailList(fakeApi([rows]), pane, {
    onSelect(id) {
      opened.push(id);
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  table.handlers.tableBuilt();
  expect(list.selectedRows().map((row) => row.id)).toEqual(["a"]);
  const indicator = document.createElement("div");
  indicator.className = "pav-table-indicator";
  table.handlers.rowClick({ target: indicator, ctrlKey: false, metaKey: false, shiftKey: false }, { getData: () => rows.messages[1] });
  expect(list.selectedRows().map((row) => row.id)).toEqual(["a", "b"]);
  expect(opened.at(-1)).toBe("msg:foods/a1:a");
  table.handlers.rowClick({ target: pane, ctrlKey: true, metaKey: false, shiftKey: false }, { getData: () => rows.messages[2] });
  expect(list.selectedRows().map((row) => row.id)).toEqual(["a", "b", "c"]);
  table.handlers.rowClick({ target: pane, ctrlKey: false, metaKey: false, shiftKey: true }, { getData: () => rows.messages[2] });
  expect(list.selectedRows().map((row) => row.id)).toEqual(["c", "b", "a"]);
  table.handlers.rowClick({ target: pane, ctrlKey: false, metaKey: false, shiftKey: false }, { getData: () => rows.messages[1] });
  expect(list.selectedRows().map((row) => row.id)).toEqual(["b"]);
  expect(opened.at(-1)).toBe("msg:foods/a1:b");
  list.stop();
  pane.remove();
});

test("archive shortcut and mark-read use the selected rows", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const keys = createKeys(pane);
  const archived = [];
  const marked = [];
  const ran = [];
  const rows = {
    accountId: "foods",
    total: 1,
    messages: [{ id: "a", from: "Ann", subject: "One", raId: "foods/a1", seen: false }],
  };
  const api = fakeApi([rows]);
  api.prefs = { get: async () => ({ mail: { markReadMs: 20 } }) };
  const list = createMailList(api, pane, {
    keys,
    actions: {
      archive() {
        archived.push(list.selectedRows().map((row) => row.id));
        ran.push("archive");
      },
      remove() {
        ran.push("remove");
      },
      move() {
        ran.push("move");
      },
      toggleFlag() {
        ran.push("flag");
      },
      markUnread() {
        ran.push("unread");
      },
      markSeen() {
        ran.push("read");
      },
      markRead(row) {
        marked.push(row.id);
        row.seen = true;
      },
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  made[before].handlers.tableBuilt();
  const host = pane.querySelector(".mail-list-table");
  host.focus();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "e", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "#", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Delete", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "m", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "s", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "*", bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "U", shiftKey: true, bubbles: true }));
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "I", shiftKey: true, bubbles: true }));
  expect(archived).toEqual([["a"]]);
  expect(ran).toEqual(["archive", "remove", "remove", "move", "flag", "flag", "unread", "read"]);
  await vi.waitFor(() => expect(marked).toEqual(["a"]));
  list.stop();
  keys.destroy();
  pane.remove();
});

test("explicit unread holds auto mark-read until another message is opened", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const marked = [];
  const unread = {
    accountId: "foods",
    total: 2,
    messages: [
      { id: "a", from: "Ann", subject: "One", raId: "foods/a1", seen: false },
      { id: "b", from: "Bea", subject: "Two", raId: "foods/a1", seen: true },
    ],
  };
  const api = fakeApi([unread, unread, unread]);
  api.prefs = { get: async () => ({ mail: { markReadMs: 20 } }) };
  const list = createMailList(api, pane, {
    actions: {
      markRead(row) {
        marked.push(row.id);
        row.seen = true;
      },
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  made[before].handlers.tableBuilt();
  await vi.waitFor(() => expect(marked).toEqual(["a"]));
  unread.messages[0].seen = false;
  list.holdUnread();
  api.emit("mail.messages_changed", { accountId: "foods", created: [], updated: ["a"], destroyed: [] });
  await vi.waitFor(() => expect(api.calls.length).toBeGreaterThan(1));
  await new Promise((resolve) => setTimeout(resolve, 50));
  expect(marked).toEqual(["a"]);
  made[before].handlers.rowClick(
    { target: pane, ctrlKey: false, metaKey: false, shiftKey: false },
    { getData: () => unread.messages[1] },
  );
  made[before].handlers.rowClick(
    { target: pane, ctrlKey: false, metaKey: false, shiftKey: false },
    { getData: () => unread.messages[0] },
  );
  await vi.waitFor(() => expect(marked).toEqual(["a", "a"]));
  list.stop();
  pane.remove();
});

test("a smart folder opens as a smart view", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const reply = {
    accountId: null,
    total: 1,
    messages: [{ id: "a", accountId: "foods", from: "A", subject: "One", receivedAt: 1, seen: true, flagged: false, answered: false, forwarded: false, hasAttachment: false }],
  };
  const api = fakeApi([reply]);
  const list = createMailList(api, pane);
  const before = made.length;
  await list.open("sf:inbox");
  await vi.waitFor(() => expect(api.calls[0]).toEqual({ view: { kind: "smart", id: "sf:inbox" } }));
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  list.stop();
  pane.remove();
});

test("Threaded groups the list, oldest thread first, and indents later rows", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const saved = [];
  const reply = {
    accountId: "foods",
    total: 5,
    messages: [
      { id: "b2", threadId: "tb", receivedAt: 40, from: "B", subject: "Later B" },
      { id: "a1", threadId: "ta", receivedAt: 10, from: "A", subject: "Early A" },
      { id: "solo", threadId: "", receivedAt: 30, from: "C", subject: "Solo" },
      { id: "a2", threadId: "ta", receivedAt: 20, from: "A", subject: "Later A" },
      { id: "a3", threadId: "ta", receivedAt: 25, from: "A", subject: "Latest A" },
    ],
  };
  const map = {};
  const list = createMailList(fakeApi([reply]), pane, {
    threadedMap() {
      return map;
    },
    saveThreaded(key, on) {
      saved.push([key, on]);
      if (on) {
        map[key] = true;
      } else {
        delete map[key];
      }
    },
  });
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBeGreaterThan(0));
  const table = made.at(-1);
  table.handlers.tableBuilt();
  expect(table.options.data.map((row) => row.id)).toEqual(["a3", "a2", "solo", "a1", "b2"]);
  await list.setThreaded(true);
  expect(saved).toEqual([["mbx:foods/a1:in", true]]);
  expect(table.options.data.map((row) => row.id)).toEqual(["a1", "a2", "a3", "solo", "b2"]);
  expect(table.options.data.map((row) => row.threadIndent)).toEqual([0, 1, 2, 0, 0]);
  expect(typeof table.options.rowFormatter).toBe("function");
  list.stop();
  pane.remove();
});

test("Date grouping keeps each message in one group and leaves the current group open", async () => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "24h", formats: { locale: "en" }, systemZone: "America/Vancouver" });
  const pane = document.createElement("div");
  document.body.append(pane);
  const now = Date.now();
  const oldAt = now - 400 * 24 * 60 * 60 * 1000;
  const reply = {
    accountId: "foods",
    total: 2,
    messages: [
      { id: "new", receivedAt: now, from: "Ann", fromDomain: "Ann.Example", subject: "New" },
      { id: "old", receivedAt: oldAt, from: "Bea", fromDomain: "old.example", subject: "Old" },
    ],
  };
  const map = { "mbx:foods/a1:in": "date" };
  const saved = [];
  const list = createMailList(fakeApi([reply]), pane, {
    threadedMap() {
      return map;
    },
    saveListMode(key, mode) {
      saved.push([key, mode]);
      map[key] = mode;
    },
  });
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  const table = made[before];
  table.handlers.tableBuilt();
  const data = table.options.data;
  expect(data.map((row) => row.id)).toEqual(["old", "new"]);
  expect(data.map((row) => row.listGroup)).toEqual([dateGroupLabel(oldAt, now), "Today"]);
  expect(new Set(data.map((row) => row.listGroup)).size).toBe(2);
  expect(table.options.groupBy).toBe("listGroup");
  expect(table.options.groupStartOpen(data[1].listGroup)).toBe(true);
  expect(table.options.groupStartOpen(data[0].listGroup)).toBe(false);
  expect(list.listMode()).toBe("date");
  await list.setListMode("domain");
  expect(saved).toEqual([["mbx:foods/a1:in", "domain"]]);
  expect(table.options.data.map((row) => row.listGroup)).toEqual(["old.example", "ann.example"]);
  expect(made.length).toBe(before + 1);
  await list.setListMode("domain");
  expect(saved).toEqual([["mbx:foods/a1:in", "domain"]]);
  list.stop();
  pane.remove();
});

test("a smart folder reloads when any account's mail changes", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const reply = {
    accountId: null,
    total: 1,
    messages: [{ id: "a", accountId: "foods", from: "A", subject: "One", receivedAt: 1, seen: true, flagged: false, answered: false, forwarded: false, hasAttachment: false }],
  };
  const api = fakeApi([reply, reply]);
  const list = createMailList(api, pane);
  const before = made.length;
  await list.open("sf:inbox");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  made[before].handlers.tableBuilt();
  api.emit("mail.messages_changed", { accountId: "courses", created: [], updated: ["x"], destroyed: [] });
  await vi.waitFor(() => expect(api.calls.length).toBe(2));
  expect(api.calls[1]).toEqual({ view: { kind: "smart", id: "sf:inbox" } });
  list.stop();
  pane.remove();
});

test("list refresh waits until every account is idle, then 200 ms", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi([first, second]);
  const list = createMailList(api, pane);
  const before = made.length;
  await list.open("mbx:foods/a1:in");
  await vi.waitFor(() => expect(made.length).toBe(before + 1));
  made[before].handlers.tableBuilt();
  expect(api.calls).toHaveLength(1);

  api.emit("sync.state", { accountId: "foods", state: "syncing" });
  api.emit("sync.state", { accountId: "courses", state: "syncing" });
  api.emit("mail.messages_changed", { accountId: "foods", created: ["c"], updated: [], destroyed: [] });
  await Promise.resolve();
  expect(api.calls).toHaveLength(1);

  api.emit("sync.state", { accountId: "foods", state: "idle" });
  await Promise.resolve();
  expect(api.calls).toHaveLength(1);

  api.emit("sync.state", { accountId: "courses", state: "idle" });
  await Promise.resolve();
  expect(api.calls).toHaveLength(1);

  await vi.waitFor(() => expect(api.calls).toHaveLength(2));
  expect(api.calls[1]).toEqual({ view: { kind: "mailbox", id: "mbx:foods/a1:in" } });
  list.stop();
  pane.remove();
});
