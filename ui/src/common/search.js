/* Shared search control (D Lock, 2026-12-21). Inset glass, clear, optional
   history and options. Outside data is textContent. */

import { appliedIcons, iconNode } from "./icons/registry.js";

const HISTORY_MAX = 20;
const DAY_MS = 24 * 60 * 60 * 1000;

function textOf(value) {
  return typeof value === "string" ? value.trim() : "";
}

export function historyWhen(at, now = Date.now()) {
  const stamp = Number(at);
  if (!Number.isFinite(stamp) || stamp <= 0) {
    return "Older";
  }
  const start = new Date(now);
  start.setHours(0, 0, 0, 0);
  const today = start.getTime();
  if (stamp >= today) {
    return "Today";
  }
  if (stamp >= today - DAY_MS) {
    return "Yesterday";
  }
  if (stamp >= today - 7 * DAY_MS) {
    return "Last week";
  }
  return "Older";
}

export function clampSearchHistory(raw) {
  const out = [];
  if (!Array.isArray(raw)) {
    return out;
  }
  for (const item of raw) {
    let query = "";
    let at = 0;
    let pinned = false;
    if (typeof item === "string") {
      query = textOf(item);
    } else if (item && typeof item === "object") {
      query = textOf(item.query);
      at = Number(item.at);
      pinned = item.pinned === true;
    }
    if (query === "" || out.some((row) => row.query === query)) {
      continue;
    }
    out.push({
      query,
      at: Number.isFinite(at) && at > 0 ? at : 0,
      pinned,
    });
  }
  out.sort((left, right) => Number(right.pinned) - Number(left.pinned));
  return out.slice(0, HISTORY_MAX);
}

function paintIcon(button, key, documentRef) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    button.append(icon);
  }
}

function accountMark(query) {
  const match = /(?:^|\s)account:(\S+)/i.exec(query);
  return match ? match[1] : "";
}

/* options: { id, label, placeholder, history, options, live, debounce,
   onInput(value), onRun(value), onHistory(rows), paintOptions(menu, close) } */
export function createSearch(options = {}, documentRef = globalThis.document) {
  const doc = documentRef;
  const root = doc.createElement("div");
  const fieldWrap = doc.createElement("div");
  const glass = doc.createElement("button");
  const field = doc.createElement("input");
  const clear = doc.createElement("button");
  const historyBtn = doc.createElement("button");
  const optionsBtn = doc.createElement("button");
  const historyDrop = doc.createElement("div");
  const optionsDrop = doc.createElement("div");
  const wantHistory = options.history !== false;
  const wantOptions = typeof options.paintOptions === "function";
  const live = options.live !== false;
  const runOnLive = options.runOnLive !== false;
  const debounceMs = Number.isFinite(options.debounce) ? options.debounce : 0;
  let history = clampSearchHistory(options.entries);
  let active = -1;
  let timer = 0;
  let modified = false;

  root.className = "pav-search";
  fieldWrap.className = "pav-search-field";
  glass.type = "button";
  glass.className = "pav-search-glass";
  glass.setAttribute("aria-label", "Search");
  glass.dataset.pavTip = "Search";
  paintIcon(glass, "ui.search.glass", doc);
  field.type = "search";
  field.className = "pav-module-search";
  if (options.id) {
    field.id = options.id;
  }
  field.setAttribute("aria-label", options.label || "Search");
  field.placeholder = options.placeholder || options.label || "Search";
  field.spellcheck = false;
  field.autocomplete = "off";
  clear.type = "button";
  clear.className = "pav-search-clear";
  clear.setAttribute("aria-label", "Clear search");
  clear.dataset.pavTip = "Clear search";
  clear.hidden = true;
  paintIcon(clear, "ui.search.clear", doc);
  historyBtn.type = "button";
  historyBtn.className = "pav-search-history-toggle";
  historyBtn.setAttribute("aria-label", "Search history");
  historyBtn.setAttribute("aria-haspopup", "listbox");
  historyBtn.dataset.pavTip = "Search history";
  paintIcon(historyBtn, "ui.search.history", doc);
  optionsBtn.type = "button";
  optionsBtn.className = "pav-search-options-toggle";
  optionsBtn.setAttribute("aria-label", "Search options");
  optionsBtn.setAttribute("aria-haspopup", "menu");
  optionsBtn.dataset.pavTip = "Search options";
  paintIcon(optionsBtn, "ui.search.options", doc);
  historyDrop.className = "pav-search-history";
  historyDrop.hidden = true;
  historyDrop.setAttribute("role", "listbox");
  optionsDrop.className = "pav-search-options";
  optionsDrop.hidden = true;
  optionsDrop.setAttribute("role", "menu");
  fieldWrap.append(glass, field, clear);
  root.append(fieldWrap);
  if (wantHistory) {
    root.append(historyBtn, historyDrop);
  }
  if (wantOptions) {
    root.append(optionsBtn, optionsDrop);
  }

  function persistHistory() {
    if (typeof options.onHistory === "function") {
      options.onHistory(history);
    }
  }

  function closeMenus() {
    historyDrop.hidden = true;
    optionsDrop.hidden = true;
    historyBtn.classList.remove("is-open");
    optionsBtn.classList.remove("is-open");
    active = -1;
  }

  function paintClear() {
    clear.hidden = field.value === "";
  }

  function paintHistory() {
    historyDrop.replaceChildren();
    history.forEach((row, index) => {
      const item = doc.createElement("div");
      const pick = doc.createElement("button");
      const when = doc.createElement("span");
      const mark = doc.createElement("span");
      const pin = doc.createElement("button");
      const remove = doc.createElement("button");
      item.className = "pav-search-history-row";
      if (index === active) {
        item.classList.add("is-active");
      }
      pick.type = "button";
      pick.className = "pav-search-history-pick";
      pick.setAttribute("role", "option");
      pick.textContent = row.query;
      when.className = "pav-search-history-when";
      when.textContent = historyWhen(row.at);
      mark.className = "pav-search-history-account";
      mark.textContent = accountMark(row.query);
      pin.type = "button";
      pin.className = "pav-search-history-pin";
      pin.setAttribute("aria-label", row.pinned ? "Unpin search" : "Pin search");
      pin.dataset.pavTip = row.pinned ? "Unpin search" : "Pin search";
      paintIcon(pin, "ui.search.pin", doc);
      if (row.pinned) {
        pin.classList.add("is-pinned");
      }
      remove.type = "button";
      remove.className = "pav-search-history-remove";
      remove.setAttribute("aria-label", "Remove search");
      remove.dataset.pavTip = "Remove search";
      paintIcon(remove, "ui.cancel", doc);
      pick.addEventListener("click", () => {
        field.value = row.query;
        paintClear();
        closeMenus();
        field.focus();
        runNow();
      });
      pin.addEventListener("click", (event) => {
        event.stopPropagation();
        row.pinned = !row.pinned;
        history = clampSearchHistory(history);
        persistHistory();
        paintHistory();
      });
      remove.addEventListener("click", (event) => {
        event.stopPropagation();
        history = history.filter((itemRow) => itemRow.query !== row.query);
        persistHistory();
        paintHistory();
      });
      item.append(pick, when);
      if (mark.textContent !== "") {
        item.append(mark);
      }
      item.append(pin, remove);
      historyDrop.append(item);
    });
    const wipe = doc.createElement("button");
    wipe.type = "button";
    wipe.className = "pav-search-history-clear";
    wipe.textContent = "Clear history";
    wipe.addEventListener("click", () => {
      history = [];
      persistHistory();
      paintHistory();
      closeMenus();
    });
    historyDrop.append(wipe);
  }

  function paintOptions() {
    optionsDrop.replaceChildren();
    if (typeof options.paintOptions === "function") {
      options.paintOptions(optionsDrop, closeMenus);
    }
    optionsBtn.classList.toggle("is-modified", modified);
  }

  function fireInput() {
    paintClear();
    if (typeof options.onInput === "function") {
      options.onInput(field.value);
    }
  }

  function runNow() {
    if (timer) {
      clearTimeout(timer);
      timer = 0;
    }
    fireInput();
    if (typeof options.onRun === "function") {
      options.onRun(field.value);
    }
  }

  function scheduleLive() {
    fireInput();
    if (!live || !runOnLive || typeof options.onRun !== "function") {
      return;
    }
    if (timer) {
      clearTimeout(timer);
    }
    if (debounceMs <= 0) {
      options.onRun(field.value);
      return;
    }
    timer = setTimeout(() => {
      timer = 0;
      options.onRun(field.value);
    }, debounceMs);
  }

  function remember(query) {
    const text = textOf(query);
    if (text === "") {
      return;
    }
    history = clampSearchHistory([{ query: text, at: Date.now(), pinned: false }, ...history.filter((row) => row.query !== text)]);
    persistHistory();
    paintHistory();
  }

  field.addEventListener("input", scheduleLive);
  field.addEventListener("keydown", (event) => {
    if (event.key === "Enter") {
      event.preventDefault();
      if (active >= 0 && history[active]) {
        field.value = history[active].query;
        paintClear();
        closeMenus();
      }
      runNow();
      return;
    }
    if ((event.key === "ArrowDown" || event.key === "ArrowUp") && wantHistory && !historyDrop.hidden) {
      event.preventDefault();
      if (history.length === 0) {
        return;
      }
      if (event.key === "ArrowDown") {
        active = active < history.length - 1 ? active + 1 : 0;
      } else {
        active = active > 0 ? active - 1 : history.length - 1;
      }
      paintHistory();
      return;
    }
    if (event.key === "Escape") {
      if (!historyDrop.hidden || !optionsDrop.hidden) {
        event.preventDefault();
        event.stopPropagation();
        closeMenus();
      }
    }
  });
  glass.addEventListener("click", () => {
    field.focus();
    runNow();
  });
  clear.addEventListener("click", () => {
    field.value = "";
    paintClear();
    field.focus();
    runNow();
  });
  historyBtn.addEventListener("click", () => {
    const open = historyDrop.hidden;
    closeMenus();
    if (open) {
      paintHistory();
      historyDrop.hidden = false;
      historyBtn.classList.add("is-open");
    }
  });
  optionsBtn.addEventListener("click", () => {
    const open = optionsDrop.hidden;
    closeMenus();
    if (open) {
      paintOptions();
      optionsDrop.hidden = false;
      optionsBtn.classList.add("is-open");
    }
  });
  function onDocPointer(event) {
    if (!(event.target instanceof Node) || root.contains(event.target)) {
      return;
    }
    closeMenus();
  }
  doc.addEventListener("pointerdown", onDocPointer);

  paintHistory();
  paintClear();

  return {
    root,
    field,
    focus() {
      field.focus();
      field.select();
    },
    value() {
      return field.value;
    },
    setValue(next) {
      field.value = typeof next === "string" ? next : "";
      paintClear();
    },
    remember,
    setHistory(next) {
      history = clampSearchHistory(next);
      paintHistory();
    },
    history() {
      return history.slice();
    },
    setModified(on) {
      modified = on === true;
      optionsBtn.classList.toggle("is-modified", modified);
    },
    closeMenus,
    stop() {
      if (timer) {
        clearTimeout(timer);
      }
      doc.removeEventListener("pointerdown", onDocPointer);
    },
  };
}
