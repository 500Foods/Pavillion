/* Shipped shortcut bindings the Settings → Shortcuts page lists (N-6b).
   Rail digits live in preferences.ui.chords. Every other remap lives in
   preferences.ui.keys. */

import { RAIL_ITEMS } from "../prefs.js";
import { chordsClash, chordsFromStored, formatChords, scopesTogether } from "./keys.js";

const FIXED = [
  { id: "edit.undo", scope: "global", label: "Undo", chords: [["Ctrl+Z"]] },
  { id: "edit.redo", scope: "global", label: "Redo", chords: [["Ctrl+Shift+Z"]] },
  { id: "tab.next", scope: "workspace", label: "Next tab", chords: [["Ctrl+Tab"]] },
  { id: "tab.previous", scope: "workspace", label: "Previous tab", chords: [["Ctrl+Shift+Tab"]] },
  { id: "tab.close", scope: "workspace", label: "Close tab", chords: [["Ctrl+W"], ["Ctrl+F4"]] },
  { id: "tab.new", scope: "workspace", label: "New browse tab", chords: [["Ctrl+T"]] },
  { id: "tab.reopen", scope: "workspace", label: "Reopen closed tab", chords: [["Ctrl+Shift+T"]] },
  { id: "tab.reload", scope: "workspace", label: "Reload tab", chords: [["Ctrl+R"]] },
  { id: "tab.goto.1", scope: "workspace", label: "Go to tab 1", chords: [["Alt+1"]] },
  { id: "tab.goto.2", scope: "workspace", label: "Go to tab 2", chords: [["Alt+2"]] },
  { id: "tab.goto.3", scope: "workspace", label: "Go to tab 3", chords: [["Alt+3"]] },
  { id: "tab.goto.4", scope: "workspace", label: "Go to tab 4", chords: [["Alt+4"]] },
  { id: "tab.goto.5", scope: "workspace", label: "Go to tab 5", chords: [["Alt+5"]] },
  { id: "tab.goto.6", scope: "workspace", label: "Go to tab 6", chords: [["Alt+6"]] },
  { id: "tab.goto.7", scope: "workspace", label: "Go to tab 7", chords: [["Alt+7"]] },
  { id: "tab.goto.8", scope: "workspace", label: "Go to tab 8", chords: [["Alt+8"]] },
  { id: "tab.goto.9", scope: "workspace", label: "Go to tab 9", chords: [["Alt+9"]] },
  { id: "mail.search", scope: "workspace", label: "Search mail", chords: [["/"]] },
  { id: "search.focus", scope: "workspace", label: "Focus search", chords: [["Ctrl+K"]] },
  { id: "tree.expand", scope: "tree", label: "Expand folder", chords: [["+"], ["ArrowRight"]] },
  { id: "tree.collapse", scope: "tree", label: "Collapse folder", chords: [["-"], ["ArrowLeft"]] },
  { id: "tree.toggle", scope: "tree", label: "Toggle folder", chords: [["Enter"], [" "]] },
  { id: "tree.expandSiblings", scope: "tree", label: "Expand siblings", chords: [["*"]] },
  { id: "tree.selectParent", scope: "tree", label: "Parent folder", chords: [["ArrowUp"]] },
  { id: "tree.selectChild", scope: "tree", label: "Child folder", chords: [["ArrowDown"]] },
  { id: "list.next", scope: "list", label: "Next message", chords: [["j"]] },
  { id: "list.prev", scope: "list", label: "Previous message", chords: [["k"]] },
  { id: "list.pageNext", scope: "list", label: "Next page", chords: [["PageDown"]] },
  { id: "list.pagePrev", scope: "list", label: "Previous page", chords: [["PageUp"]] },
  { id: "list.home", scope: "list", label: "First message", chords: [["Home"]] },
  { id: "list.end", scope: "list", label: "Last message", chords: [["End"]] },
  { id: "list.open", scope: "list", label: "Open message", chords: [["Enter"]] },
  { id: "list.openTab", scope: "list", label: "Open message in a tab", chords: [["Ctrl+Enter"]] },
  { id: "list.archive", scope: "list", label: "Archive", chords: [["e"]] },
  { id: "list.delete", scope: "list", label: "Delete", chords: [["#"], ["Delete"]] },
  { id: "list.move", scope: "list", label: "Move", chords: [["m"]] },
  { id: "list.flag", scope: "list", label: "Toggle flag", chords: [["s"], ["*"]] },
  { id: "list.unread", scope: "list", label: "Mark unread", chords: [["Shift+U"]] },
  { id: "list.read", scope: "list", label: "Mark read", chords: [["Shift+I"]] },
];

const SCOPE_LABEL = {
  global: "Global",
  workspace: "Workspace",
  tree: "Tree",
  list: "List",
  composer: "Composer",
};

export function shortcutCatalog() {
  const rail = RAIL_ITEMS.map((item) => ({
    id: `section.${item.key}`,
    scope: "global",
    label: item.label,
    rail: item.key,
    chords: item.chord ? [[`Ctrl+${item.chord}`]] : [],
  }));
  return [...rail, ...FIXED];
}

export function scopeLabel(scope) {
  return SCOPE_LABEL[scope] || scope;
}

function railChords(ui, key) {
  const digit = ui && ui.chords && typeof ui.chords[key] === "string" ? ui.chords[key] : "";
  return /^[1-9]$/.test(digit) ? [[`Ctrl+${digit}`]] : [];
}

export function currentChords(entry, ui) {
  if (entry.rail) {
    return railChords(ui, entry.rail);
  }
  const stored = ui && ui.keys && Object.prototype.hasOwnProperty.call(ui.keys, entry.id)
    ? chordsFromStored(ui.keys[entry.id])
    : null;
  if (stored) {
    return stored;
  }
  return entry.chords.map((chord) => chord.slice());
}

export function shortcutRows(ui) {
  return shortcutCatalog().map((entry) => {
    const chords = currentChords(entry, ui);
    return {
      id: entry.id,
      action: entry.label,
      scope: scopeLabel(entry.scope),
      scopeId: entry.scope,
      shortcut: formatChords(chords),
      chords,
      rail: entry.rail || "",
    };
  });
}

export function shortcutMatches(row, query) {
  const needle = String(query || "").trim().toLowerCase();
  if (needle === "") {
    return true;
  }
  return [row.action, row.scope, row.shortcut].some((text) => String(text).toLowerCase().includes(needle));
}

export function railDigitOf(chord) {
  const steps = Array.isArray(chord) ? chord : [];
  if (steps.length !== 1) {
    return "";
  }
  const token = String(steps[0]);
  const match = /^Ctrl\+([1-9])$/.exec(token);
  return match ? match[1] : "";
}

export function collisionOf(id, chords, ui) {
  const catalog = shortcutCatalog();
  const self = catalog.find((entry) => entry.id === id);
  if (!self) {
    return "";
  }
  const next = Array.isArray(chords) ? chords : [];
  if (next.length === 0) {
    return "";
  }
  for (const entry of catalog) {
    if (entry.id === id) {
      continue;
    }
    if (!scopesTogether(self.scope, entry.scope)) {
      continue;
    }
    if (chordsClash(next, currentChords(entry, ui))) {
      return entry.label;
    }
  }
  return "";
}
