/* Mail query field (Q-2). The shared search control runs a local search
   as the query settles. Search server widens it. History and saved
   searches live in preferences.ui. */

import { createSearch, clampSearchHistory } from "../common/search.js";

const UI_MAX = 64 * 1024;
const DEFAULTS = {
  caseSensitive: false,
  includeArchive: true,
  includeJunk: true,
  location: "auto",
};

function textOf(value) {
  return typeof value === "string" ? value.trim() : "";
}

export function clampHistory(raw) {
  return clampSearchHistory(raw);
}

export function clampSaved(raw) {
  const out = [];
  if (!Array.isArray(raw)) {
    return out;
  }
  for (const item of raw) {
    if (!item || typeof item !== "object") {
      continue;
    }
    const name = textOf(item.name);
    const query = textOf(item.query);
    if (name === "" || query === "") {
      continue;
    }
    const id = textOf(item.id) || `s${out.length + 1}`;
    if (out.some((row) => row.id === id)) {
      continue;
    }
    out.push({ id, name, query });
  }
  return out;
}

export function clampSearchOptions(raw) {
  const src = raw && typeof raw === "object" ? raw : {};
  return {
    caseSensitive: src.caseSensitive === true,
    includeArchive: src.includeArchive !== false,
    includeJunk: src.includeJunk !== false,
    location: src.location === "local" || src.location === "server" ? src.location : "auto",
  };
}

function uiBytes(blob) {
  return new TextEncoder().encode(JSON.stringify(blob)).length;
}

function optionsDiffer(opts) {
  return opts.caseSensitive !== DEFAULTS.caseSensitive
    || opts.includeArchive !== DEFAULTS.includeArchive
    || opts.includeJunk !== DEFAULTS.includeJunk
    || opts.location !== DEFAULTS.location;
}

export function createMailSearch(api, pane, options = {}) {
  const doc = pane.ownerDocument || globalThis.document;
  const toolbar = options.toolbar instanceof Element ? options.toolbar : pane;
  const title = doc.createElement("p");
  const listPane = doc.createElement("div");
  const savedHost = options.savedHost || null;
  let history = clampHistory(options.history);
  let saved = clampSaved(options.saved);
  let searchOpts = clampSearchOptions(options.searchOptions);
  let previousMailbox = "";
  let activeQuery = "";
  let serverMode = false;
  let pending = false;
  let ticket = 0;
  const stops = [];

  title.className = "mail-search-title";
  title.hidden = true;
  listPane.className = "mail-list-body";
  pane.replaceChildren(title, listPane);

  const control = createSearch({
    id: "mail-query",
    label: "Search mail",
    placeholder: "Search mail",
    history: true,
    entries: history,
    live: true,
    debounce: 300,
    onHistory(rows) {
      history = clampHistory(rows);
      persist();
    },
    onRun(value) {
      void run(value);
    },
    paintOptions(menu, close) {
      paintOptions(menu, close);
    },
  }, doc);
  control.root.classList.add("mail-query-field");
  if (toolbar === pane) {
    pane.prepend(control.root);
  } else {
    toolbar.append(control.root);
  }

  function uiBlob() {
    return typeof options.uiBlob === "function" ? options.uiBlob() : {};
  }

  function persist() {
    if (typeof options.onPersist === "function") {
      options.onPersist({
        searchHistory: history,
        savedSearches: saved,
        searchOptions: searchOpts,
      });
    }
  }

  function viewFlags() {
    return {
      caseSensitive: searchOpts.caseSensitive,
      includeArchive: searchOpts.includeArchive,
      includeJunk: searchOpts.includeJunk,
    };
  }

  function paintSaved() {
    if (!savedHost) {
      return;
    }
    savedHost.replaceChildren();
    savedHost.hidden = saved.length === 0;
    for (const item of saved) {
      const row = doc.createElement("div");
      const open = doc.createElement("button");
      const remove = doc.createElement("button");
      row.className = "mail-saved-row";
      open.type = "button";
      open.className = "mail-saved-open";
      open.textContent = item.name;
      open.addEventListener("click", () => {
        control.setValue(item.query);
        void run(item.query);
      });
      remove.type = "button";
      remove.className = "mail-saved-remove";
      remove.setAttribute("aria-label", `Remove ${item.name}`);
      remove.textContent = "Remove";
      remove.addEventListener("click", () => {
        saved = saved.filter((rowItem) => rowItem.id !== item.id);
        persist();
        paintSaved();
      });
      row.append(open, remove);
      savedHost.append(row);
    }
  }

  function remember(query) {
    control.remember(query);
    history = control.history();
    const blob = { ...uiBlob(), searchHistory: history, savedSearches: saved, searchOptions: searchOpts };
    while (history.length > 0 && uiBytes(blob) > UI_MAX) {
      const drop = [...history].reverse().find((row) => !row.pinned);
      if (!drop) {
        break;
      }
      history = history.filter((row) => row.query !== drop.query);
      blob.searchHistory = history;
    }
    control.setHistory(history);
    persist();
  }

  function setBar(query, waiting) {
    activeQuery = query;
    title.hidden = query === "";
    title.textContent = query === "" ? "" : `Search: ${query}`;
    const moreBtn = control.root.querySelector(".pav-search-options-toggle");
    if (moreBtn) {
      moreBtn.disabled = waiting === true;
    }
  }

  function dismiss() {
    activeQuery = "";
    serverMode = false;
    pending = false;
    setBar("", false);
    control.closeMenus();
  }

  function leave() {
    const back = previousMailbox;
    dismiss();
    if (typeof options.onLeave === "function") {
      return options.onLeave(back);
    }
    return Promise.resolve();
  }

  function run(query) {
    const text = textOf(query);
    const mine = ticket + 1;
    ticket = mine;
    if (text === "") {
      if (activeQuery !== "") {
        return leave();
      }
      return Promise.resolve();
    }
    if (typeof options.currentMailbox === "function") {
      const current = options.currentMailbox();
      if (typeof current === "string" && current !== "") {
        previousMailbox = current;
      }
    }
    remember(text);
    control.setValue(text);
    control.closeMenus();
    serverMode = false;
    pending = false;
    setBar(text, false);
    const local = typeof options.showLocal === "function"
      ? options.showLocal(text, viewFlags())
      : Promise.resolve();
    return Promise.resolve(local).then(() => {
      if (mine !== ticket) {
        return;
      }
      if (searchOpts.location === "server") {
        return runServer();
      }
      return undefined;
    });
  }

  function runServer() {
    const text = activeQuery;
    const mine = ticket + 1;
    ticket = mine;
    if (text === "" || pending) {
      return Promise.resolve();
    }
    pending = true;
    setBar(text, true);
    return api.search.run({
      query: text,
      server: true,
      limit: 1000,
      ...viewFlags(),
    }).then((data) => {
      if (mine !== ticket) {
        return;
      }
      pending = false;
      serverMode = true;
      setBar(text, false);
      if (typeof options.showServer === "function") {
        return options.showServer(text, data);
      }
      return undefined;
    }).catch((err) => {
      if (mine !== ticket) {
        return;
      }
      pending = false;
      setBar(text, false);
      if (typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err));
      }
    });
  }

  function saveSearch() {
    const query = activeQuery || textOf(control.value());
    if (query === "" || typeof options.prompt !== "function") {
      return Promise.resolve();
    }
    return Promise.resolve(options.prompt({ title: "Save search", text: "Name", value: query })).then((name) => {
      const label = textOf(name);
      if (label === "") {
        return;
      }
      const id = `s${Date.now()}`;
      saved = clampSaved([...saved, { id, name: label, query }]);
      persist();
      paintSaved();
    });
  }

  function setOption(patch) {
    searchOpts = clampSearchOptions({ ...searchOpts, ...patch });
    control.setModified(optionsDiffer(searchOpts));
    persist();
    if (activeQuery !== "") {
      void run(activeQuery);
    }
  }

  function paintOptions(menu, close) {
    const rows = [
      { key: "caseSensitive", label: "Case sensitive", kind: "toggle" },
      { key: "includeArchive", label: "Include archived mail", kind: "toggle" },
      { key: "includeJunk", label: "Include spam and trash", kind: "toggle" },
    ];
    for (const spec of rows) {
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "pav-search-option";
      button.setAttribute("role", "menuitemcheckbox");
      button.setAttribute("aria-checked", searchOpts[spec.key] ? "true" : "false");
      button.textContent = spec.label;
      button.addEventListener("click", () => {
        setOption({ [spec.key]: !searchOpts[spec.key] });
        close();
      });
      menu.append(button);
    }
    const locLabel = doc.createElement("div");
    locLabel.className = "pav-search-option-label";
    locLabel.textContent = "Search location";
    menu.append(locLabel);
    for (const spec of [
      { id: "auto", label: "Automatic" },
      { id: "local", label: "Local mail only" },
      { id: "server", label: "Search server" },
    ]) {
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "pav-search-option";
      button.setAttribute("role", "menuitemradio");
      button.setAttribute("aria-checked", searchOpts.location === spec.id ? "true" : "false");
      button.textContent = spec.label;
      button.addEventListener("click", () => {
        setOption({ location: spec.id });
        close();
      });
      menu.append(button);
    }
    const save = doc.createElement("button");
    save.type = "button";
    save.className = "mail-search-save pav-search-option";
    save.setAttribute("role", "menuitem");
    save.textContent = "Save this search";
    save.addEventListener("click", () => {
      close();
      void saveSearch();
    });
    const advanced = doc.createElement("button");
    advanced.type = "button";
    advanced.className = "pav-search-option";
    advanced.setAttribute("role", "menuitem");
    advanced.textContent = "Advanced search";
    advanced.addEventListener("click", () => close());
    const reset = doc.createElement("button");
    reset.type = "button";
    reset.className = "pav-search-option";
    reset.setAttribute("role", "menuitem");
    reset.textContent = "Reset to defaults";
    reset.addEventListener("click", () => {
      searchOpts = clampSearchOptions(DEFAULTS);
      control.setModified(false);
      persist();
      close();
      if (activeQuery !== "") {
        void run(activeQuery);
      }
    });
    menu.append(save, advanced, reset);
  }

  function onFieldKey(event) {
    if (event.key !== "Escape" || event.defaultPrevented) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    if (control.value() !== "") {
      control.setValue("");
      void run("");
      return;
    }
    if (activeQuery !== "") {
      void leave();
    }
  }

  function onPaneKey(event) {
    if (event.key !== "Escape") {
      return;
    }
    if (event.target === control.field) {
      return;
    }
    if (activeQuery === "") {
      return;
    }
    event.preventDefault();
    void leave();
  }

  control.field.addEventListener("keydown", onFieldKey);
  pane.addEventListener("keydown", onPaneKey);
  stops.push(() => {
    control.field.removeEventListener("keydown", onFieldKey);
    pane.removeEventListener("keydown", onPaneKey);
    control.stop();
  });

  control.setModified(optionsDiffer(searchOpts));
  paintSaved();

  return {
    listPane,
    focus() {
      control.focus();
    },
    run,
    leave,
    dismiss,
    active() {
      return activeQuery !== "";
    },
    query() {
      return activeQuery;
    },
    serverMode() {
      return serverMode;
    },
    reload() {
      if (activeQuery === "") {
        return Promise.resolve();
      }
      if (serverMode || searchOpts.location === "server") {
        return runServer();
      }
      if (typeof options.showLocal === "function") {
        return options.showLocal(activeQuery, viewFlags());
      }
      return Promise.resolve();
    },
    setSaved(next) {
      saved = clampSaved(next);
      paintSaved();
    },
    setHistory(next) {
      history = clampHistory(next);
      control.setHistory(history);
    },
    stop() {
      ticket += 1;
      for (const stop of stops) {
        stop();
      }
    },
  };
}
