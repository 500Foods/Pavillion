/* Shared Activity-tab table pane: Tabulator host, navigator footer, row menu. */

import { openColumnChooser } from "../common/column-chooser.js";
import { dbNavigator, mountBar, navTarget, paintFooterNav, tableNavAction } from "../common/module-bar.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { createTable } from "../common/table.js";

function applyOrder(columns, order) {
  if (!Array.isArray(order) || order.length === 0) {
    return columns;
  }
  const byField = new Map(columns.map((column) => [column.field, column]));
  const out = [];
  for (const field of order) {
    if (byField.has(field)) {
      out.push(byField.get(field));
      byField.delete(field);
    }
  }
  for (const column of columns) {
    if (byField.has(column.field)) {
      out.push(column);
    }
  }
  return out;
}

export function mountListPane(pane, options = {}) {
  pane.replaceChildren();
  const root = document.createElement("div");
  root.className = "activity-view";
  const host = document.createElement("div");
  host.className = "activity-table-host";
  const footerHost = document.createElement("div");
  footerHost.className = "button-bar";
  root.append(host, footerHost);
  pane.append(root);

  let table = null;
  let selectedId = "";
  let rowMenu = null;
  let chooserColumns = [];
  const tableId = typeof options.tableId === "string" ? options.tableId : "";
  const footer = mountBar(footerHost, dbNavigator({
    label: options.label || "List navigation",
    noun: options.noun || "row",
    hideNever: true,
    onRefresh: () => {
      if (typeof options.onRefresh === "function") {
        options.onRefresh();
      }
    },
    onNav: (action) => navigate(action),
  }));

  function ids() {
    return table && typeof table.ids === "function" ? table.ids().map((id) => String(id)) : [];
  }

  function paintNav() {
    paintFooterNav(footer, ids(), selectedId);
  }

  function select(id, opts) {
    selectedId = id == null ? "" : String(id);
    if (table) {
      table.select(selectedId, opts);
    }
    paintNav();
    if (typeof options.onSelect === "function") {
      options.onSelect(selectedId);
    }
  }

  function navigate(action) {
    const page = action === "pagePrev" || action === "pageNext"
      ? (table && typeof table.pageCount === "function" ? table.pageCount() : 1)
      : 1;
    const next = navTarget(ids(), selectedId, action, page);
    if (next !== null && next !== selectedId) {
      select(next);
    }
  }

  function onKey(event) {
    if (event.target instanceof HTMLInputElement || event.target instanceof HTMLButtonElement || event.target instanceof HTMLSelectElement) {
      return;
    }
    const action = tableNavAction(event);
    if (action === "") {
      return;
    }
    event.preventDefault();
    navigate(action);
  }

  function hiddenColumns() {
    const raw = tableId && typeof options.tableHidden === "function" ? options.tableHidden(tableId) : [];
    if (!Array.isArray(raw)) {
      return [];
    }
    const allowed = new Set(chooserColumns.map((column) => column.field));
    return raw.filter((field) => allowed.has(field));
  }

  function savedWidths() {
    const raw = tableId && typeof options.tableWidths === "function" ? options.tableWidths(tableId) : {};
    return raw && typeof raw === "object" && !Array.isArray(raw) ? raw : {};
  }

  function savedOrder() {
    const raw = tableId && typeof options.tableOrder === "function" ? options.tableOrder(tableId) : [];
    return Array.isArray(raw) ? raw : [];
  }

  function layoutColumns(columns) {
    const hidden = new Set(hiddenColumns());
    const widths = savedWidths();
    const laid = columns.map((column) => {
      const next = { ...column, visible: !hidden.has(column.field) };
      const width = Number(widths[column.field]);
      if (Number.isFinite(width) && width > 0) {
        next.width = width;
        next.lockWidth = true;
        delete next.widthGrow;
      }
      return next;
    });
    return applyOrder(laid, savedOrder());
  }

  function chooseColumns(anchor) {
    openColumnChooser(anchor, {
      label: options.chooserLabel || "Columns",
      placement: "below-right",
      columns: chooserColumns,
      hidden: hiddenColumns(),
      onChange(hidden, field) {
        const allowed = new Set(chooserColumns.map((column) => column.field));
        const next = (hidden || []).filter((name) => allowed.has(name));
        if (field === null) {
          if (typeof options.saveTableWidths === "function") {
            options.saveTableWidths(tableId, {});
          }
          if (typeof options.saveTableOrder === "function") {
            options.saveTableOrder(tableId, []);
          }
        }
        if (typeof options.saveTableHidden === "function") {
          options.saveTableHidden(tableId, next);
        }
        if (table) {
          for (const column of chooserColumns) {
            table.setColumnVisible(column.field, !next.includes(column.field));
          }
        }
      },
    });
  }

  host.addEventListener("keydown", onKey);

  return {
    root,
    host,
    footer,
    ids,
    selected() {
      return selectedId;
    },
    select,
    paintNav,
    table() {
      return table;
    },
    async build(spec) {
      const columns = Array.isArray(spec.columns) ? spec.columns : [];
      chooserColumns = columns.map((column) => ({ field: column.field, title: column.title || column.field }));
      table = createTable(host, {
        ...spec,
        id: tableId,
        columns: layoutColumns(columns),
        select: true,
        filter: true,
        indicator: true,
        onIndicatorHeader: chooseColumns,
        onColumnResized(field, width) {
          if (!tableId || typeof options.saveTableWidths !== "function" || !field) {
            return;
          }
          options.saveTableWidths(tableId, { ...savedWidths(), [field]: width });
        },
        onColumnMoved(order) {
          if (!tableId || typeof options.saveTableOrder !== "function" || !Array.isArray(order)) {
            return;
          }
          const allowed = new Set(chooserColumns.map((column) => column.field));
          options.saveTableOrder(tableId, order.filter((field) => allowed.has(field)));
        },
        onRowClick(row) {
          const id = row && row.id != null ? String(row.id) : "";
          if (id) {
            select(id, { reveal: false });
          }
          if (typeof spec.onRowClick === "function") {
            spec.onRowClick(row);
          }
        },
        onRender() {
          paintNav();
          if (typeof spec.onRender === "function") {
            spec.onRender();
          }
        },
      });
      if (!rowMenu) {
        rowMenu = bindRowMenu(host, {
          rowSelector: ".tabulator-row:not(.tabulator-calcs)",
          rowData(row) {
            if (typeof options.rowData !== "function") {
              return null;
            }
            return options.rowData(row.dataset.rowId || "");
          },
          onSelect(row) {
            const id = row.dataset.rowId || "";
            if (id) {
              select(id, { reveal: false });
            }
          },
          selectedRow() {
            return selectedId ? host.querySelector(".tabulator-row.tabulator-selected") || host.querySelector(`[data-row-id="${selectedId}"]`) : null;
          },
          actions: typeof options.actions === "function" ? (data) => options.actions(data) : options.actions,
          onMark(data, name, on) {
            if (typeof options.onMark === "function") {
              options.onMark(data, name, on);
            }
          },
        });
      }
      return table;
    },
    setData(rows) {
      if (!table) {
        return Promise.resolve();
      }
      return Promise.resolve(table.setData(rows)).then(() => {
        paintNav();
      });
    },
    setFilter(fn) {
      if (table) {
        table.setFilter(fn);
      }
    },
    setScale(width, font) {
      if (table && typeof table.setScale === "function") {
        table.setScale(width, font);
      }
    },
    expandAll() {
      if (table && typeof table.expandAll === "function") {
        table.expandAll();
      }
    },
    collapseAll() {
      if (table && typeof table.collapseAll === "function") {
        table.collapseAll();
      }
    },
    destroy() {
      host.removeEventListener("keydown", onKey);
      if (rowMenu && typeof rowMenu.stop === "function") {
        rowMenu.stop();
      }
      if (table) {
        table.destroy();
        table = null;
      }
      pane.replaceChildren();
    },
  };
}

export function textCell(value) {
  const span = document.createElement("span");
  span.textContent = value == null ? "" : String(value);
  return span;
}

export function iconCell(className) {
  const icon = document.createElement("i");
  icon.className = `icon ${className || ""}`.trim();
  icon.setAttribute("aria-hidden", "true");
  return icon;
}

/* Static Tabulator-style progress bar. Empty when there is no percent. */
export function progressBar(value) {
  if (value == null || !Number.isFinite(Number(value))) {
    return textCell("");
  }
  const pct = Math.max(0, Math.min(100, Number(value)));
  const wrap = document.createElement("div");
  wrap.className = "pav-progress";
  wrap.setAttribute("role", "progressbar");
  wrap.setAttribute("aria-valuemin", "0");
  wrap.setAttribute("aria-valuemax", "100");
  wrap.setAttribute("aria-valuenow", String(Math.round(pct)));
  const bar = document.createElement("div");
  bar.className = "pav-progress-bar";
  bar.style.width = `${pct}%`;
  wrap.append(bar);
  return wrap;
}

export function includesText(hay, needle) {
  if (typeof needle !== "string" || needle.trim() === "") {
    return true;
  }
  return String(hay || "").toLowerCase().includes(needle.trim().toLowerCase());
}
