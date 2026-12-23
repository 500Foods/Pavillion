import { formatInstant } from "../formats.js";
import { includesText, mountListPane, textCell } from "../activity/list-pane.js";
import { hasMarks, marksOf, toggleMark } from "../common/marks.js";

function durationText(row) {
  if (row.ended == null || row.durationMs == null) {
    return "open";
  }
  if (row.durationMs < 1000) {
    return `${row.durationMs} ms`;
  }
  return `${(row.durationMs / 1000).toFixed(1)} s`;
}

function webkitText(value) {
  if (value === 1) {
    return "yes";
  }
  if (value === 0) {
    return "no";
  }
  return "";
}

function rssMb(kb) {
  if (!Number.isFinite(kb) || kb <= 0) {
    return null;
  }
  return Math.round((kb / 1024) * 10) / 10;
}

function rssText(kb) {
  const mb = rssMb(kb);
  return mb == null ? "" : `${mb.toFixed(1)} MB`;
}

export function createWatchdogView(pane, api, options = {}) {
  let shown = false;
  let stopListen = null;
  let query = "";
  let markPressed = [];
  let rows = [];
  let tableReady = Promise.resolve();
  const byId = new Map();

  const list = mountListPane(pane, {
    noun: "stall",
    label: "Watchdog navigation",
    tableId: "watchdog",
    chooserLabel: "Watchdog columns",
    tableHidden: options.tableHidden,
    saveTableHidden: options.saveTableHidden,
    tableWidths: options.tableWidths,
    saveTableWidths: options.saveTableWidths,
    tableOrder: options.tableOrder,
    saveTableOrder: options.saveTableOrder,
    onRefresh: () => {
      void load();
    },
    rowData(id) {
      const row = byId.get(id);
      return row ? { id, marks: marksOf(row) } : null;
    },
    actions(data) {
      return [
        {
          id: "copy",
          label: "Copy",
          icon: "row.copy",
          enabled: true,
          onClick() {
            const row = byId.get(String(data.id));
            if (!row) {
              return;
            }
            const text = [row.startedText, row.duration, row.side, row.name, row.jsOp].join("\t");
            if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") {
              void navigator.clipboard.writeText(text);
            }
          },
        },
        {
          id: "reload",
          label: "Reload",
          icon: "row.reload",
          enabled: true,
          onClick() {
            void load();
          },
        },
      ];
    },
    onMark(data, name, on) {
      void setMark(data.id, name, on);
    },
  });

  function tableRows() {
    byId.clear();
    return rows.map((row) => {
      const id = String(row.id);
      const painted = {
        id,
        startedText: formatInstant(row.started, "timeSeconds"),
        duration: durationText(row),
        durationMs: row.ended == null || row.durationMs == null ? Number.POSITIVE_INFINITY : row.durationMs,
        side: row.side || "",
        name: row.name || "",
        jsOp: row.jsOp || "",
        webkit: webkitText(row.webkitResponsive),
        core: rssMb(row.coreRssKb),
        children: rssMb(row.childrenRssKb),
        marks: marksOf(row),
      };
      painted.hay = [painted.startedText, painted.duration, painted.side, painted.name, painted.jsOp, painted.webkit, rssText(row.coreRssKb), rssText(row.childrenRssKb)].join(" ");
      byId.set(id, { ...row, ...painted });
      return painted;
    });
  }

  function applyFilter() {
    list.setFilter((row) => includesText(row.hay, query) && hasMarks(row, markPressed));
  }

  function paint() {
    tableReady = tableReady.then(() => list.setData(tableRows())).then(() => {
      applyFilter();
    });
    return tableReady;
  }

  async function load() {
    if (!shown) {
      return;
    }
    const result = await api.watchdog.list({ limit: 200 });
    rows = Array.isArray(result.rows) ? result.rows : [];
    await paint();
  }

  async function setMark(id, name, on) {
    const row = byId.get(String(id));
    if (!row) {
      return;
    }
    const next = on ? [...new Set([...marksOf(row), name])] : marksOf(row).filter((item) => item !== name);
    row.marks = next;
    const stored = rows.find((item) => String(item.id) === String(id));
    if (stored) {
      stored.marks = next;
    }
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({ kind: "watchdog", id: String(id), mark: name, on });
        if (reply && Array.isArray(reply.marks)) {
          row.marks = marksOf(reply);
          if (stored) {
            stored.marks = row.marks;
          }
        }
      } catch {
        const rolled = toggleMark(next, name);
        row.marks = rolled;
        if (stored) {
          stored.marks = rolled;
        }
      }
    }
    await paint();
  }

  tableReady = list.build({
    columns: [
      { title: "Started", field: "startedText", width: 120, formatter: (cell) => textCell(cell.getValue()) },
      {
        title: "Duration",
        field: "durationMs",
        width: 90,
        formatter: (cell) => textCell(cell.getRow().getData().duration),
      },
      { title: "Side", field: "side", width: 80, formatter: (cell) => textCell(cell.getValue()) },
      { title: "Name", field: "name", width: 110, formatter: (cell) => textCell(cell.getValue()) },
      { title: "Last operation", field: "jsOp", widthGrow: 1, formatter: (cell) => textCell(cell.getValue()) },
      { title: "WebKit", field: "webkit", width: 80, formatter: (cell) => textCell(cell.getValue()) },
      {
        title: "Core RSS",
        field: "core",
        width: 90,
        formatter: (cell) => textCell(cell.getValue() == null ? "" : `${Number(cell.getValue()).toFixed(1)} MB`),
      },
      {
        title: "Child RSS",
        field: "children",
        width: 90,
        formatter: (cell) => textCell(cell.getValue() == null ? "" : `${Number(cell.getValue()).toFixed(1)} MB`),
      },
    ],
    data: [],
    rowId: "id",
    placeholder: "No stalls.",
  });

  return {
    setShown(on) {
      shown = on === true;
      if (shown) {
        if (!stopListen) {
          stopListen = api.on("watchdog.change", () => {
            void load();
          });
        }
        void load();
      }
    },
    setQuery(next) {
      query = typeof next === "string" ? next : "";
      applyFilter();
    },
    setMarks(pressed) {
      markPressed = Array.isArray(pressed) ? pressed : [];
      applyFilter();
    },
    expandAll() {},
    collapseAll() {},
    setZoom(width, font) {
      list.setScale(width, font);
    },
    reload: load,
    ready() {
      return tableReady;
    },
    destroy() {
      if (stopListen) {
        stopListen();
        stopListen = null;
      }
      list.destroy();
    },
  };
}
