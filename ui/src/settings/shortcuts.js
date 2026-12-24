/* Settings → Shortcuts (N-6b). Tabulator of registered chords. Click a
   Shortcut cell and press the new keys. The footer navigator walks the
   shown rows. Defaults restores the shipped chords. */

import { createTable } from "../common/table.js";
import { createSearch, mountSearchOnBar } from "../common/search.js";
import { dbNavigator, moduleToolbar, mountBar, navTarget, paintFooterNav, tableNavAction } from "../common/module-bar.js";
import { keepSelected, shownIds } from "../common/row-select.js";
import {
  CHORD_MS,
  normalizeChord,
  tokenFromEvent,
} from "../common/keys.js";
import {
  railDigitOf,
  shortcutMatches,
  shortcutRows,
} from "../common/shortcut-catalog.js";

function shortcutCell(cell) {
  const data = cell.getRow().getData();
  const button = cell.getElement().ownerDocument.createElement("button");
  button.type = "button";
  button.className = "shortcut-cell";
  button.dataset.shortcutId = data.id;
  button.textContent = data.shortcut;
  button.setAttribute("aria-label", `Shortcut for ${data.action}`);
  return button;
}

export function createShortcutsSettings(root, options = {}) {
  const pane = root.querySelector('[data-settings="shortcuts"]');
  if (!pane) {
    return {
      refresh() {},
      destroy() {},
    };
  }

  const doc = root.ownerDocument;
  const view = doc.defaultView;
  let table = null;
  let search = null;
  let footer = null;
  let query = "";
  let capturing = "";
  let pending = [];
  let timer = 0;
  let mounted = false;
  let selectedId = "";
  let lastShown = [];

  const ui = () => (typeof options.ui === "function" ? options.ui() : {}) || {};

  function rows() {
    return shortcutRows(ui());
  }

  function report(text) {
    if (typeof options.onStatus === "function") {
      options.onStatus(text);
    }
  }

  function ids() {
    return table && typeof table.ids === "function" ? shownIds(table.ids().map((id) => String(id))) : [];
  }

  function paintNav() {
    if (footer) {
      paintFooterNav(footer, ids(), selectedId);
    }
  }

  function select(id, opts) {
    selectedId = id == null ? "" : String(id);
    if (table) {
      table.select(selectedId, opts);
    }
    paintNav();
  }

  function ensureSelected() {
    const shown = ids();
    const next = keepSelected(shown, selectedId, lastShown.length > 0 ? lastShown : shown);
    lastShown = shown;
    if (next !== selectedId) {
      select(next, { reveal: false });
    } else {
      paintNav();
    }
  }

  function paintFilter() {
    if (!table || typeof table.setFilter !== "function") {
      return;
    }
    table.setFilter((row) => shortcutMatches(row, query));
    ensureSelected();
  }

  function paint() {
    if (!table) {
      return;
    }
    table.setData(rows());
    paintFilter();
    if (selectedId) {
      table.select(selectedId, { reveal: false });
    }
    paintNav();
  }

  function clearTimer() {
    if (timer && view) {
      view.clearTimeout(timer);
    }
    timer = 0;
  }

  function stopCapture(repaint = true) {
    clearTimer();
    capturing = "";
    pending = [];
    if (options.keys && typeof options.keys.setCapturing === "function") {
      options.keys.setCapturing(false);
    }
    if (repaint) {
      paint();
    }
  }

  function finish(chords) {
    const id = capturing;
    stopCapture();
    if (!id) {
      return;
    }
    const row = rows().find((item) => item.id === id);
    if (!row) {
      return;
    }
    if (row.rail) {
      if (chords.length === 0) {
        options.onRail(row.rail, "");
        return;
      }
      const digit = railDigitOf(chords[0]);
      if (digit === "") {
        report("A feature shortcut is Ctrl+1 through Ctrl+9, or None.");
        paint();
        return;
      }
      options.onRail(row.rail, digit);
      return;
    }
    options.onKeys(id, chords);
  }

  function armFinish() {
    clearTimer();
    if (!view) {
      finish(pending.length ? [pending.slice()] : []);
      return;
    }
    timer = view.setTimeout(() => {
      timer = 0;
      finish(pending.length ? [normalizeChord(pending)] : []);
    }, CHORD_MS);
  }

  function onCapture(event) {
    if (!capturing) {
      return;
    }
    if (event.key === "Escape") {
      event.preventDefault();
      event.stopPropagation();
      stopCapture();
      return;
    }
    if (event.key === "Backspace" || event.key === "Delete") {
      event.preventDefault();
      event.stopPropagation();
      finish([]);
      return;
    }
    const token = tokenFromEvent(event);
    if (token === "") {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    pending = pending.concat([token]);
    if (pending.length >= 2) {
      finish([normalizeChord(pending)]);
      return;
    }
    armFinish();
  }

  function startCapture(id) {
    capturing = id;
    pending = [];
    clearTimer();
    select(id, { reveal: false });
    if (options.keys && typeof options.keys.setCapturing === "function") {
      options.keys.setCapturing(true);
    }
    const button = pane.querySelector(`[data-shortcut-id="${id}"]`);
    if (button) {
      button.textContent = "Press keys…";
      button.focus();
    }
  }

  function onClick(event) {
    const button = event.target instanceof Element ? event.target.closest("[data-shortcut-id]") : null;
    if (!button || !pane.contains(button)) {
      return;
    }
    event.preventDefault();
    startCapture(button.dataset.shortcutId);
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

  function onNavKey(event) {
    if (capturing) {
      return;
    }
    const target = event.target;
    if (target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement || target instanceof HTMLSelectElement || target instanceof HTMLButtonElement) {
      return;
    }
    const action = tableNavAction(event);
    if (action === "") {
      return;
    }
    event.preventDefault();
    navigate(action);
  }

  async function restoreDefaults() {
    stopCapture();
    const ask = typeof options.confirm === "function" ? options.confirm : () => Promise.resolve(false);
    const ok = await ask({
      title: "Restore default shortcuts?",
      text: "Every shortcut, including feature buttons, returns to the shipped keys.",
      okLabel: "Defaults",
      danger: true,
    });
    if (!ok) {
      return;
    }
    if (typeof options.onDefaults === "function") {
      options.onDefaults();
    }
  }

  async function mount() {
    if (mounted) {
      paint();
      return;
    }
    mounted = true;
    const toolbar = pane.querySelector("#shortcuts-toolbar");
    mountBar(toolbar, moduleToolbar({
      title: "Shortcuts",
      iconKey: "settings.nav.shortcuts",
    }));
    search = createSearch({
      id: "shortcuts-search",
      label: "Search shortcuts",
      history: false,
      onInput(value) {
        query = value;
        paintFilter();
      },
    }, doc);
    mountSearchOnBar(toolbar, search);
    const host = pane.querySelector("#shortcuts-table");
    table = createTable(host, {
      id: "shortcuts",
      filter: true,
      select: true,
      rowId: "id",
      data: rows(),
      onRowClick(data) {
        if (data && data.id) {
          select(String(data.id), { reveal: false });
        }
      },
      columns: [
        { field: "action", title: "Action", widthGrow: 2 },
        { field: "scope", title: "Scope", widthGrow: 1 },
        { field: "shortcut", title: "Shortcut", widthGrow: 1, formatter: shortcutCell },
      ],
    });
    footer = mountBar(pane.querySelector("#shortcuts-footer"), dbNavigator({
      label: "Shortcut navigation",
      noun: "shortcut",
      hideNever: true,
      middle: [{
        action: "defaults",
        iconKey: "ui.revert",
        label: "Defaults",
        text: "Defaults",
        onClick: () => {
          void restoreDefaults();
        },
      }],
      onNav: navigate,
    }, doc));
    pane.addEventListener("click", onClick);
    pane.addEventListener("keydown", onNavKey);
    doc.addEventListener("keydown", onCapture, true);
    ensureSelected();
  }

  return {
    refresh() {
      void mount();
    },
    destroy() {
      stopCapture(false);
      pane.removeEventListener("click", onClick);
      pane.removeEventListener("keydown", onNavKey);
      doc.removeEventListener("keydown", onCapture, true);
      if (search && typeof search.stop === "function") {
        search.stop();
      }
      if (table && typeof table.destroy === "function") {
        table.destroy();
      }
      table = null;
      search = null;
      footer = null;
      selectedId = "";
      lastShown = [];
      mounted = false;
    },
  };
}
