/* Activity tab chrome: shared search, per-view filter panels, disclosure. */

import { createFilterStrip, wrapFilterCaret } from "../common/filter-strip.js";
import { createSearch, mountSearchOnBar, clampSearchHistory } from "../common/search.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../common/saved-searches.js";

const PLACEHOLDERS = {
  activity: "Search Activities",
  log: "Search Logs",
  watchdog: "Search Watchdogs",
};

const HISTORY_KEYS = {
  activity: "activitySearchHistory",
  log: "logSearchHistory",
  watchdog: "watchdogSearchHistory",
};

const SAVED_KEYS = {
  activity: "activitySavedSearches",
  log: "logSavedSearches",
  watchdog: "watchdogSavedSearches",
};

export function createActivityChrome(root, options = {}) {
  const views = {
    activity: options.activityView,
    log: options.logView,
    watchdog: options.watchdogView,
  };

  function viewOf(name) {
    const view = views[name];
    return typeof view === "function" ? view() : view;
  }
  const queries = { activity: "", log: typeof options.logText === "string" ? options.logText : "", watchdog: "" };
  const open = { activity: false, log: false, watchdog: false };
  const strips = {};
  let current = options.view === "activity" || options.view === "watchdog" ? options.view : "log";
  const chevron = root.querySelector("#activity-filter-toggle");
  const topbar = root.querySelector(".log-topbar");
  let search = null;

  function historyOf(name) {
    const key = HISTORY_KEYS[name];
    return clampSearchHistory(typeof options.historyOf === "function" ? options.historyOf(key) : []);
  }

  function savedOf(name) {
    const key = SAVED_KEYS[name];
    return clampSavedSearches(typeof options.savedOf === "function" ? options.savedOf(key) : []);
  }

  function persistHistory(name, rows) {
    if (typeof options.onHistory === "function") {
      options.onHistory(HISTORY_KEYS[name], clampSearchHistory(rows));
    }
  }

  function persistSaved(name, rows) {
    if (typeof options.onSaved === "function") {
      options.onSaved(SAVED_KEYS[name], clampSavedSearches(rows));
    }
    if (strips[name] && typeof strips[name].setSaved === "function") {
      strips[name].setSaved(rows);
    }
    if (search && typeof search.refreshHistory === "function") {
      search.refreshHistory();
    }
  }

  function apply(name) {
    const view = viewOf(name);
    if (!view) {
      return;
    }
    if (typeof view.setQuery === "function") {
      view.setQuery(queries[name]);
    }
    if (typeof view.setMarks === "function" && strips[name]) {
      view.setMarks(strips[name].pressed());
    }
  }

  function paintPanels() {
    for (const panel of root.querySelectorAll("[data-activity-filter]")) {
      const name = panel.dataset.activityFilter;
      const active = name === current;
      panel.hidden = !active;
      panel.setAttribute("aria-hidden", active && open[name] ? "false" : "true");
    }
    if (chevron) {
      chevron.setAttribute("aria-pressed", open[current] ? "true" : "false");
    }
  }

  function paintSearch() {
    if (!search) {
      return;
    }
    const placeholder = PLACEHOLDERS[current] || "Search";
    search.field.placeholder = placeholder;
    search.field.setAttribute("aria-label", placeholder);
    search.setHistory(historyOf(current));
    search.setValue(queries[current]);
  }

  async function saveSearch() {
    const text = search ? search.field.value.trim() : "";
    if (text === "") {
      return;
    }
    let saved = savedOf(current);
    if (savedByQuery(saved, text)) {
      persistSaved(current, dropSavedSearch(saved, text));
      return;
    }
    const name = await promptSavedName(options.prompt, text);
    if (name === "") {
      return;
    }
    persistSaved(current, putSavedSearch(saved, text, name));
  }

  async function editIcon(queryText) {
    const next = await editSavedSearchIcon({
      query: queryText,
      saved: savedOf(current),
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
    persistSaved(current, next);
  }

  if (chevron) {
    wrapFilterCaret(chevron);
  }

  for (const name of ["activity", "log", "watchdog"]) {
    const panel = root.querySelector(`[data-activity-filter="${name}"]`);
    if (!panel) {
      continue;
    }
    strips[name] = createFilterStrip(panel, {
      savedSearches: () => savedOf(name),
      tooltips: options.tooltips,
      onSaved(item) {
        queries[name] = item.query;
        if (name === current && search) {
          search.setValue(item.query);
        }
        apply(name);
      },
      onChange(pressed) {
        const view = viewOf(name);
        if (view && typeof view.setMarks === "function") {
          view.setMarks(pressed);
        }
      },
      onExpand() {
        const view = viewOf(name);
        if (view && typeof view.expandAll === "function") {
          view.expandAll();
        }
      },
      onCollapse() {
        const view = viewOf(name);
        if (view && typeof view.collapseAll === "function") {
          view.collapseAll();
        }
      },
      onAll() {
        queries[name] = "";
        if (name === current && search) {
          search.setValue("");
        }
        apply(name);
      },
    });
  }

  function onToggle() {
    open[current] = !open[current];
    paintPanels();
  }

  function onChevronKey(event) {
    if (event.key === " " || event.key === "Enter") {
      event.preventDefault();
      onToggle();
    }
  }

  if (chevron) {
    chevron.addEventListener("click", onToggle);
    chevron.addEventListener("keydown", onChevronKey);
  }

  if (topbar) {
    search = createSearch({
      id: "activity-search",
      label: PLACEHOLDERS[current],
      placeholder: PLACEHOLDERS[current],
      history: true,
      entries: historyOf(current),
      live: true,
      debounce: 0,
      runOnLive: false,
      onInput(value) {
        queries[current] = value;
        apply(current);
      },
      onHistory(rows) {
        persistHistory(current, rows);
      },
      onRun(value) {
        search.remember(value);
        queries[current] = value;
        apply(current);
      },
      paintOptions(menu, close) {
        paintSavedSearchOptions(menu, close, {
          saved: () => savedOf(current),
          onSave() {
            return saveSearch();
          },
          onRun(item) {
            queries[current] = item.query;
            search.setValue(item.query);
            apply(current);
          },
          onIcon(item) {
            return editIcon(item.query);
          },
          onDrop(item) {
            persistSaved(current, dropSavedSearch(savedOf(current), item.query));
          },
        });
      },
    });
    mountSearchOnBar(topbar, search);
    search.field.addEventListener("keydown", (event) => {
      if (event.key === "Escape" && search.field.value !== "") {
        search.setValue("");
        queries[current] = "";
        apply(current);
      }
    });
  }

  paintPanels();
  paintSearch();

  return {
    setView(name) {
      current = name === "activity" || name === "watchdog" ? name : "log";
      paintPanels();
      paintSearch();
      apply(current);
    },
    destroy() {
      if (chevron) {
        chevron.removeEventListener("click", onToggle);
        chevron.removeEventListener("keydown", onChevronKey);
      }
      if (search && typeof search.stop === "function") {
        search.stop();
      }
      for (const strip of Object.values(strips)) {
        if (strip && typeof strip.stop === "function") {
          strip.stop();
        }
      }
    },
  };
}
