/* Settings → Icons. The registry table, with the Wizard in the right pane.
   Overrides save on tab-bar Save. Cancel never writes the blob. */
import { dropIconPaint } from "../iconsan.js";
import { REGISTRY, appliedIcons, iconClass, iconNode, registryEntry, resolveIcon } from "./registry.js";
import { iconLabel, putLabel, savedLabel } from "./labels.js";
import { libraryLoadSignature } from "../iconhosts.js";
import { postStatus } from "../status.js";
import { readAssetBytes } from "./bytes.js";
import { assetId, dropOverride, iconFormat, iconFormatLabel, iconOverrideDocument, iconPackFromText, pushRecent, putOverride } from "./snippet.js";
import { openIconWizard, utf8Base64 } from "./wizard.js";
import { growWeights } from "../column-widths.js";
import { detailFooter, mountBar } from "../module-bar.js";
import { ensureSplit, mountModuleTable } from "../../settings/split-table.js";
import { createFilterStrip, wrapFilterCaret } from "../filter-strip.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../saved-searches.js";
import { clampSearchHistory } from "../search.js";
import { hasMarks, marksMapOf, marksOf } from "../marks.js";
import { bindRowMenu } from "../radial-menu.js";

const CHOOSER = [
  { field: "fallback", title: "Default" },
  { field: "glyph", title: "Icon", locked: true },
  { field: "name", title: "Name", locked: true },
  { field: "label", title: "Label" },
  { field: "format", title: "Icon Format" },
  { field: "key", title: "Key" },
];

const WIDTH_FIELDS = ["fallback", "glyph", "label", "format"];

export async function storeSvgText(api, svg) {
  return api.asset.put({ mime: "image/svg+xml", kind: "svg", base64: utf8Base64(svg) });
}

function sectionOrder(rows) {
  const order = [];
  for (const row of rows) {
    if (!order.includes(row.set)) {
      order.push(row.set);
    }
  }
  return order;
}

export function mountIconsPanel(root, ctx) {
  const doc = root.ownerDocument;
  ensureSplit(root, {
    toolbar: "icons-toolbar",
    footer: "icons-footer",
    detailFooter: "icons-detail-footer",
    tree: "icons-tree",
    pane: "icons-tree-pane",
    form: "icons-form",
    split: "iconPane",
    splitLabel: "Resize icon panes",
  });
  const ui = () => ctx.ui;
  let selectedId = null;
  let editor = null;
  let generation = 0;
  let view = null;
  let markPressed = [];
  let savedSearches = clampSavedSearches(ui().iconsSavedSearches);
  let searchHistory = clampSearchHistory(ui().iconsSearchHistory);
  let strip = null;
  const assetKinds = new Map();

  function kindFor(html) {
    const id = assetId(html);
    return id ? assetKinds.get(id) || "" : "";
  }

  function remember(stored, kind) {
    if (stored && stored.id && kind) {
      assetKinds.set(stored.id, kind);
    }
    return stored;
  }

  function themeHtml(entry) {
    return typeof ctx.themeHtml === "function" ? ctx.themeHtml(entry) : "";
  }

  function rows() {
    return REGISTRY.filter((entry) => !entry.alias).map((entry) => {
      const resolved = resolveIcon(entry.key, { icons: ui().icons, themeHtml: themeHtml(entry) });
      return {
        id: entry.key,
        key: entry.key,
        name: entry.label,
        label: savedLabel(ui().iconLabels, entry.key),
        set: entry.section,
        fallback: resolved.source !== "override" && savedLabel(ui().iconLabels, entry.key) === "",
        format: iconFormatLabel(iconFormat(resolved.html, kindFor(resolved.html))),
        marks: marksOf({ marks: marksMapOf(ui().iconMarks)[entry.key] || [] }),
      };
    });
  }

  function entryOf(id) {
    return REGISTRY.find((entry) => entry.key === id) || null;
  }

  async function persistIconsSearch() {
    ui().iconsSavedSearches = savedSearches;
    ui().iconsSearchHistory = searchHistory;
    if (typeof ctx.saveNow === "function") {
      await ctx.saveNow();
    }
    if (strip && typeof strip.setSaved === "function") {
      strip.setSaved(savedSearches);
    }
  }

  function runIconsSaved(item) {
    const field = root.querySelector("#icons-search");
    if (field) {
      field.value = item.query;
      field.dispatchEvent(new Event("input", { bubbles: true }));
    }
    if (view && typeof view.applySearch === "function") {
      view.applySearch(item.query);
    }
  }

  async function saveIconsSearch(query) {
    const text = typeof query === "string" ? query.trim() : "";
    if (text === "") {
      return;
    }
    if (savedByQuery(savedSearches, text)) {
      savedSearches = dropSavedSearch(savedSearches, text);
      await persistIconsSearch();
      return;
    }
    const name = await promptSavedName(ctx.prompt, text);
    if (name === "") {
      return;
    }
    savedSearches = putSavedSearch(savedSearches, text, name);
    await persistIconsSearch();
  }

  async function editIconsSearchIcon(query) {
    savedSearches = await editSavedSearchIcon({
      query,
      saved: savedSearches,
      prompt: ctx.prompt,
      parent: root,
      openIconWizard: typeof ctx.openIconWizard === "function"
        ? ctx.openIconWizard
        : (parent, opts) => openIconWizard(parent, {
          ...opts,
          search: ctx.search,
          libraries: ui().iconLibraries || [],
          recent: ui().iconRecent || [],
          swatches: typeof ctx.swatches === "function" ? ctx.swatches() : [],
          confirm: ctx.confirm,
          pickFile: ctx.pickFile,
          storePng: ctx.storePng,
          storeSvg: async (svg) => storeSvgText(ctx.api, svg),
        }),
      libraries: ui().iconLibraries || [],
      recent: ui().iconRecent || [],
      swatches: typeof ctx.swatches === "function" ? ctx.swatches() : [],
      confirm: ctx.confirm,
      pickFile: ctx.pickFile,
      storePng: ctx.storePng,
      storeSvg: async (svg) => storeSvgText(ctx.api, svg),
    });
    await persistIconsSearch();
  }

  function paintIconsSearchOptions(menu, close) {
    paintSavedSearchOptions(menu, close, {
      saved: () => savedSearches,
      onSave() {
        const field = root.querySelector("#icons-search");
        return saveIconsSearch(field ? field.value : "");
      },
      onRun(item) {
        runIconsSaved(item);
      },
      onIcon(item) {
        return editIconsSearchIcon(item.query);
      },
      onDrop(item) {
        savedSearches = dropSavedSearch(savedSearches, item.query);
        return persistIconsSearch();
      },
    });
  }

  async function saveLabel(entry, value) {
    ui().iconLabels = putLabel(ui().iconLabels, entry.key, value);
    await ctx.saveNow();
    paintRows();
    if (typeof ctx.repaint === "function") {
      ctx.repaint();
    }
    if (selectedId === entry.key && editor && typeof editor.setLabel === "function" && !(typeof editor.isDirty === "function" && editor.isDirty())) {
      editor.setLabel(iconLabel(entry.key, ui().iconLabels));
    }
  }

  async function applyResult(entry, html, label) {
    const had = Object.prototype.hasOwnProperty.call(ui().icons || {}, entry.key);
    const previous = had ? ui().icons[entry.key] : "";
    const previousLabel = savedLabel(ui().iconLabels, entry.key);
    ui().icons = putOverride(ui().icons, entry.key, html);
    if (label !== undefined) {
      ui().iconLabels = putLabel(ui().iconLabels, entry.key, label);
    }
    ui().iconRecent = pushRecent(ui().iconRecent, html, ui().iconRecentMax);
    dropIconPaint(previous);
    dropIconPaint(html);
    await ctx.saveNow();
    paintRows();
    if (typeof ctx.repaint === "function") {
      ctx.repaint();
    }
    if (typeof ctx.toast === "function") {
      ctx.toast(`${iconLabel(entry.key, ui().iconLabels)} updated.`, {
        action: "Undo",
        onAction: () => {
          ui().icons = had ? putOverride(ui().icons, entry.key, previous) : dropOverride(ui().icons, entry.key);
          ui().iconLabels = putLabel(ui().iconLabels, entry.key, previousLabel);
          dropIconPaint(html);
          ctx.saveNow();
          if (typeof ctx.repaint === "function") {
            ctx.repaint();
          }
          paintRows();
          if (selectedId === entry.key) {
            mountEditor(entry);
          }
        },
      });
    }
  }

  function mountEditor(entry) {
    const gen = ++generation;
    const pane = root.querySelector("#icons-form");
    if (!pane) {
      return;
    }
    pane.replaceChildren();
    editor = null;
    if (!entry) {
      const empty = doc.createElement("p");
      empty.className = "settings-empty";
      empty.textContent = "Select an icon.";
      pane.append(empty);
      return;
    }
    const resolved = resolveIcon(entry.key, { icons: ui().icons, themeHtml: themeHtml(entry) });
    const pending = openIconWizard(pane, {
      embed: true,
      title: iconLabel(entry.key, ui().iconLabels),
      label: iconLabel(entry.key, ui().iconLabels),
      shippedLabel: entry.label,
      section: entry.section,
      key: entry.key,
      history: typeof ctx.history === "function" ? ctx.history() : ctx.history,
      current: resolved.html,
      assetKind: kindFor(resolved.html),
      kindFor: (html) => kindFor(html),
      readAsset: ctx.api ? (id) => readAssetBytes(ctx.api, id) : undefined,
      defaultHtml: entry.default,
      onAccept: async (result) => {
        if (result && result.html) {
          await applyResult(entry, result.html, result.label);
        }
      },
      smallChrome: entry.smallChrome,
      recent: ui().iconRecent || [],
      libraries: ui().iconLibraries || [],
      zoom: typeof ctx.wizardZoom === "function" ? ctx.wizardZoom() : undefined,
      onZoom: ctx.onWizardZoom,
      resultZoom: typeof ctx.resultZoom === "function" ? ctx.resultZoom() : undefined,
      onResultZoom: ctx.onResultZoom,
      benchZoom: typeof ctx.benchZoom === "function" ? ctx.benchZoom() : undefined,
      onBenchZoom: ctx.onBenchZoom,
      editorZoom: typeof ctx.editorZoom === "function" ? ctx.editorZoom() : undefined,
      onEditorZoom: ctx.onEditorZoom,
      flagBox: typeof ctx.flagBox === "function" ? ctx.flagBox() : ctx.flagBox,
      onFlagBox: ctx.onFlagBox,
      showHelp: ctx.showHelp,
      onHelp: ctx.onHelp,
      icons: ui().icons,
      helpThemeHtml: themeHtml({ cssVar: "--pav-icon-help" }),
      toward: ctx.toward,
      maxBytes: 8192,
      search: ctx.search,
      confirm: ctx.confirm,
      onDraftChange: noteDraft,
      swatches: typeof ctx.swatches === "function" ? ctx.swatches() : ctx.swatches,
      storeSvg: async (svg) => remember(await storeSvgText(ctx.api, svg), "svg"),
      storePng: typeof ctx.storePng === "function"
        ? async (bytes, transform) => remember(await ctx.storePng(bytes, transform), "png-render")
        : ctx.storePng,
      pickFile: ctx.pickFile,
      saveFile: ctx.saveFile,
    });
    editor = pending;
    pending.then(async (result) => {
      if (gen !== generation) {
        return;
      }
      editor = null;
      if (result && result.html) {
        await applyResult(entry, result.html, result.label);
      }
      if (gen !== generation) {
        return;
      }
      mountEditor(entryOf(selectedId));
      noteDraft();
    });
    noteDraft();
  }

  async function choose(id, choice) {
    const reveal = !choice || choice.reveal !== false;
    if (id === selectedId && editor) {
      if (view) {
        view.reselect(reveal);
      }
      return;
    }
    if (editor && typeof editor.isDirty === "function" && editor.isDirty()) {
      const ask = typeof ctx.confirm === "function" ? ctx.confirm : () => Promise.resolve(true);
      const ok = await ask({
        title: "Discard icon changes?",
        text: "Closing leaves the saved icon and label unchanged.",
        okLabel: "Discard",
      });
      if (!ok) {
        if (view) {
          view.reselect();
        }
        return;
      }
    }
    if (editor && typeof editor.abandon === "function") {
      editor.abandon();
    }
    selectedId = id;
    if (typeof ctx.saveTableSelected === "function") {
      ctx.saveTableSelected("icons", id);
    }
    if (view) {
      view.reselect(reveal);
    }
    mountEditor(entryOf(id));
    noteDraft();
  }

  function checkCell(documentRef, on) {
    const span = documentRef.createElement("span");
    span.className = "pav-icon-default";
    if (!on) {
      span.setAttribute("aria-label", "Changed");
      return span;
    }
    span.dataset.default = "1";
    span.setAttribute("aria-label", "Default");
    const mark = documentRef.createElement("i");
    mark.className = "icon fa-solid fa-check";
    mark.setAttribute("aria-hidden", "true");
    mark.draggable = false;
    span.append(mark);
    return span;
  }

  function columns(documentRef, hidden, widths) {
    const off = new Set(hidden || []);
    const saved = widths || {};
    const share = growWeights(saved, ["name", "key"], { name: 1, key: 1 });
    const defs = [
      {
        title: "Default",
        field: "fallback",
        width: saved.fallback || 72,
        ...(saved.fallback ? { lockWidth: true } : {}),
        minWidth: 64,
        resizable: true,
        hozAlign: "center",
        headerSort: false,
        formatter: (cell) => checkCell(documentRef, cell.getValue() === true),
      },
      {
        title: "Icon",
        field: "glyph",
        width: saved.glyph || 56,
        ...(saved.glyph ? { lockWidth: true } : {}),
        minWidth: 40,
        resizable: true,
        headerSort: false,
        formatter: (cell) => {
          const data = cell.getRow().getData();
          const entry = entryOf(data.id);
          const wrap = documentRef.createElement("span");
          wrap.className = "pav-icon-cell";
          const node = iconNode(data.id, {
            icons: ui().icons,
            themeHtml: entry ? themeHtml(entry) : "",
            documentRef,
          });
          if (node) {
            node.draggable = false;
            wrap.append(node);
          }
          return wrap;
        },
      },
      {
        title: "Name",
        field: "name",
        minWidth: 120,
        widthGrow: share.name,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.className = "pav-icon-name";
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "Label",
        field: "label",
        width: saved.label || 120,
        ...(saved.label ? { lockWidth: true } : {}),
        minWidth: 80,
        resizable: true,
        formatter: (cell) => {
          const data = cell.getRow().getData();
          const input = documentRef.createElement("input");
          input.type = "text";
          input.className = "pav-icon-label-edit";
          input.value = cell.getValue() || "";
          input.maxLength = 80;
          input.setAttribute("aria-label", `Label for ${data.name || data.key || "icon"}`);
          input.addEventListener("pointerdown", (event) => {
            event.stopPropagation();
          });
          input.addEventListener("click", (event) => {
            event.stopPropagation();
          });
          input.addEventListener("keydown", (event) => {
            event.stopPropagation();
          });
          input.addEventListener("change", () => {
            const entry = entryOf(data.id);
            if (entry) {
              void saveLabel(entry, input.value);
            }
          });
          return input;
        },
      },
      {
        title: "Icon Format",
        field: "format",
        width: saved.format || 160,
        ...(saved.format ? { lockWidth: true } : {}),
        minWidth: 96,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.className = "pav-icon-format";
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "Key",
        field: "key",
        minWidth: 80,
        widthGrow: share.key,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.textContent = cell.getValue();
          return span;
        },
      },
    ];
    for (const column of defs) {
      if (off.has(column.field)) {
        column.visible = false;
      }
    }
    return defs;
  }

  function toast(text) {
    if (typeof ctx.toast === "function") {
      ctx.toast(text);
    }
  }

  async function exportIcons() {
    const dialog = ctx.host && ctx.host.dialog;
    const write = ctx.api && ctx.api.exports && ctx.api.exports.writeText;
    if (!dialog || typeof dialog.save !== "function" || typeof write !== "function") {
      toast("Export is not available.");
      return;
    }
    let path;
    try {
      path = await dialog.save({
        title: "Export icons",
        defaultPath: "pavillion-icons.json",
        filters: [{ name: "JSON", extensions: ["json"] }],
      });
    } catch {
      toast("Export is not available.");
      return;
    }
    if (path == null || path === "" || Array.isArray(path)) {
      return;
    }
    try {
      const libraries = Array.isArray(ui().iconLibraries) ? ui().iconLibraries : [];
      await write({ path: String(path), text: iconOverrideDocument(ui().icons, libraries, ui().iconLabels) });
      postStatus("Exported");
    } catch {
      toast("Could not export icons.");
    }
  }

  async function importIcons() {
    const dialog = ctx.host && ctx.host.dialog;
    const read = ctx.api && ctx.api.exports && ctx.api.exports.readText;
    if (!dialog || typeof dialog.open !== "function" || typeof read !== "function") {
      toast("Import is not available.");
      return;
    }
    let path;
    try {
      path = await dialog.open({
        title: "Import icons",
        filters: [{ name: "JSON", extensions: ["json"] }],
      });
    } catch {
      toast("Import is not available.");
      return;
    }
    if (path == null || path === "" || Array.isArray(path)) {
      return;
    }
    let payload;
    try {
      payload = await read({ path: String(path) });
    } catch {
      toast("Could not import icons.");
      return;
    }
    const pack = iconPackFromText(payload && payload.text);
    if (pack == null) {
      toast("That file is not an icon export.");
      return;
    }
    if (pack.error) {
      toast(pack.error);
      return;
    }
    const ask = typeof ctx.confirm === "function" ? ctx.confirm : () => Promise.resolve(true);
    const withLibraries = pack.libraries !== null;
    const ok = await ask({
      title: "Import icons?",
      text: withLibraries
        ? "Replace saved icons, labels, and the libraries with this file?"
        : "Replace saved icons and labels with this file?",
      okLabel: "Import",
    });
    if (!ok) {
      return;
    }
    if (editor && typeof editor.abandon === "function") {
      editor.abandon();
    }
    const previousIcons = ui().icons;
    const previousLabels = ui().iconLabels;
    const previousLibraries = ui().iconLibraries;
    ui().icons = pack.icons;
    if (pack.labels) {
      ui().iconLabels = pack.labels;
    }
    if (withLibraries) {
      ui().iconLibraries = pack.libraries;
    }
    dropIconPaint();
    const saved = await ctx.saveNow();
    if (saved === false) {
      ui().icons = previousIcons;
      ui().iconLabels = previousLabels;
      ui().iconLibraries = previousLibraries;
      return;
    }
    const reloadLibraries = withLibraries
      && libraryLoadSignature(previousLibraries) !== libraryLoadSignature(pack.libraries);
    if (withLibraries && typeof ctx.onLibraries === "function") {
      ctx.onLibraries();
    }
    if (reloadLibraries && typeof ctx.reload === "function") {
      ctx.reload();
    }
    if (typeof ctx.repaint === "function") {
      ctx.repaint();
    }
    paintRows();
    mountEditor(entryOf(selectedId));
  }

  async function revertAll() {
    const ask = typeof ctx.confirm === "function" ? ctx.confirm : () => Promise.resolve(true);
    const ok = await ask({
      title: "Revert all icons?",
      text: "Every saved icon and label returns to its theme or shipped default.",
      okLabel: "Revert all",
      danger: true,
    });
    if (!ok) {
      return;
    }
    if (editor && typeof editor.abandon === "function") {
      editor.abandon();
    }
    ui().icons = {};
    ui().iconLabels = {};
    dropIconPaint();
    await ctx.saveNow();
    if (typeof ctx.repaint === "function") {
      ctx.repaint();
    }
    paintRows();
    mountEditor(entryOf(selectedId));
  }

  const known = rows();
  const savedId = typeof ctx.tableSelected === "function" ? ctx.tableSelected("icons") : "";
  if (savedId && known.some((row) => row.id === savedId)) {
    selectedId = savedId;
  }

  view = mountModuleTable(root, {
    ids: {
      toolbar: "icons-toolbar",
      footer: "icons-footer",
      detailFooter: "icons-detail-footer",
      tree: "icons-tree",
      pane: "icons-tree-pane",
    },
    tableId: "icons",
    title: "Icons",
    iconKey: "settings.nav.icons",
    noun: "icon",
    searchId: "icons-search",
    searchLabel: "Search icons",
    searchPlaceholder: "Search icons",
    searchShared: true,
    searchHistory: () => searchHistory,
    onSearchHistory(rows) {
      searchHistory = clampSearchHistory(rows);
      ui().iconsSearchHistory = searchHistory;
      if (typeof ctx.saveNow === "function") {
        void ctx.saveNow();
      }
    },
    paintSearchOptions: paintIconsSearchOptions,
    empty: "No icons.",
    chooserLabel: "Icon columns",
    chooser: CHOOSER,
    widthFields: WIDTH_FIELDS,
    growFields: ["name", "key"],
    columns,
    groupBy: "set",
    groupOrder: sectionOrder,
    getRows: rows,
    match(row, needle) {
      const q = needle.toLowerCase();
      const text = row.name.toLowerCase().includes(q)
        || String(row.label || "").toLowerCase().includes(q)
        || row.key.toLowerCase().includes(q)
        || row.set.toLowerCase().includes(q)
        || String(row.format || "").toLowerCase().includes(q);
      return text && hasMarks(row, markPressed);
    },
    getSelected: () => selectedId,
    onSelect: (id) => {
      void choose(id);
    },
    api: ctx.api,
    host: ctx.host,
    menu: ctx.menu,
    tableHidden: ctx.tableHidden,
    saveTableHidden: ctx.saveTableHidden,
    tableWidths: ctx.tableWidths,
    saveTableWidths: ctx.saveTableWidths,
    tableOrder: ctx.tableOrder,
    saveTableOrder: ctx.saveTableOrder,
    tableSelected: ctx.tableSelected,
    saveTableSelected: ctx.saveTableSelected,
    tableScroll: ctx.tableScroll,
    saveTableScroll: ctx.saveTableScroll,
  });
  mountBar(root.querySelector("#icons-detail-footer"), detailFooter({
    end: [
      {
        action: "import",
        icon: iconClass("ui.import"),
        text: "Import",
        label: "Import",
        className: "pav-labeled-action",
        onClick: () => {
          void importIcons();
        },
      },
      {
        action: "export",
        icon: iconClass("ui.export"),
        text: "Export",
        label: "Export",
        className: "pav-labeled-action",
        onClick: () => {
          void exportIcons();
        },
      },
      {
        action: "revert",
        icon: iconClass("ui.revert"),
        text: "Revert all",
        label: "Revert all",
        className: "pav-labeled-action",
        onClick: () => {
          void revertAll();
        },
      },
    ],
  }, doc));
  bindIconsStrip();

  const openingScroll = typeof ctx.tableScroll === "function" ? ctx.tableScroll("icons") : null;
  const pinned = Boolean(openingScroll && (openingScroll.top > 0 || openingScroll.left > 0));
  const openId = selectedId || (known[0] && known[0].id);
  if (openId) {
    void choose(openId, { reveal: !pinned });
  }

  function paintRows() {
    if (view) {
      view.paint();
    }
  }

  function bindIconsStrip() {
    const pane = root.querySelector("#icons-tree-pane");
    const toolbar = root.querySelector("#icons-toolbar");
    let panel = root.querySelector("#icons-filter-panel");
    if (pane && !panel) {
      panel = doc.createElement("div");
      panel.id = "icons-filter-panel";
      panel.className = "pav-filter-panel";
      panel.setAttribute("aria-hidden", "true");
      const list = pane.querySelector(".settings-list") || pane;
      list.insertBefore(panel, list.firstChild);
    }
    if (toolbar && !toolbar.querySelector("#icons-filter-toggle")) {
      const chevron = doc.createElement("button");
      chevron.type = "button";
      chevron.id = "icons-filter-toggle";
      chevron.className = "pav-filter-chevron help-filter-chevron";
      chevron.setAttribute("aria-label", "Toggle filter panel");
      chevron.setAttribute("aria-pressed", "false");
      chevron.dataset.pavTip = "Toggle filter panel";
      chevron.dataset.pavTipSide = "left";
      const chevronIcon = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef: doc });
      wrapFilterCaret(chevron, chevronIcon);
      toolbar.insertBefore(chevron, toolbar.firstChild);
      if (panel) {
        chevron.addEventListener("click", () => {
          const open = chevron.getAttribute("aria-pressed") !== "true";
          chevron.setAttribute("aria-pressed", open ? "true" : "false");
          panel.setAttribute("aria-hidden", open ? "false" : "true");
        });
      }
      if (!toolbar.querySelector(".help-filter-separator")) {
        const separator = doc.createElement("div");
        separator.className = "help-filter-separator";
        separator.setAttribute("aria-hidden", "true");
        toolbar.insertBefore(separator, chevron.nextSibling);
      }
    }
    if (panel) {
      strip = createFilterStrip(panel, {
        tooltips: ctx.tooltips,
        savedSearches: () => savedSearches,
        onSaved(item) {
          runIconsSaved(item);
        },
        onChange(pressed) {
          markPressed = pressed;
          paintRows();
        },
        onExpand() {
          if (view && typeof view.expandAll === "function") {
            view.expandAll();
          }
        },
        onCollapse() {
          if (view && typeof view.collapseAll === "function") {
            view.collapseAll();
          }
        },
        onAll() {
          const field = root.querySelector("#icons-search");
          if (field) {
            field.value = "";
            field.dispatchEvent(new Event("input", { bubbles: true }));
          } else if (view && typeof view.applySearch === "function") {
            view.applySearch("");
          }
        },
      });
    }
    const treeEl = root.querySelector("#icons-tree");
    if (treeEl) {
      bindRowMenu(treeEl, {
        rowSelector: ".tabulator-row:not(.tabulator-calcs), [data-row-id]",
        rowData(row) {
          const id = row.dataset.rowId || "";
          const found = rows().find((item) => item.id === id);
          return found ? { id, marks: marksOf(found) } : null;
        },
        onSelect(row) {
          const id = row.dataset.rowId || "";
          if (id) {
            void choose(id);
          }
        },
        selectedRow() {
          return selectedId
            ? treeEl.querySelector(".tabulator-row.tabulator-selected") || treeEl.querySelector(`[data-row-id="${selectedId}"]`)
            : null;
        },
        onMark(data, name, on) {
          void setIconMark(data.id, name, on);
        },
      });
    }
  }

  async function setIconMark(id, name, on) {
    const map = marksMapOf(ui().iconMarks);
    const have = map[id] || [];
    const next = on ? [...new Set([...have, name])] : have.filter((item) => item !== name);
    if (next.length > 0) {
      map[id] = next;
    } else {
      delete map[id];
    }
    ui().iconMarks = map;
    await ctx.saveNow();
    paintRows();
  }

  void (async () => {
    try {
      if (!ctx.api || !ctx.api.asset || typeof ctx.api.asset.list !== "function") {
        return;
      }
      const listed = await ctx.api.asset.list();
      for (const asset of (listed && listed.assets) || []) {
        if (asset && asset.id && asset.kind) {
          assetKinds.set(asset.id, asset.kind);
        }
      }
      paintRows();
      if (editor && selectedId && !(typeof editor.isDirty === "function" && editor.isDirty())) {
        mountEditor(entryOf(selectedId));
      }
    } catch {
      /* The format stays SVG until the asset list can be read. */
    }
  })();

  function noteDraft() {
    if (typeof ctx.onDraftChange === "function") {
      ctx.onDraftChange();
    }
  }

  function draftState() {
    const dirty = Boolean(editor && typeof editor.isDirty === "function" && editor.isDirty());
    const valid = Boolean(editor && typeof editor.canAccept === "function" && editor.canAccept());
    return {
      save: dirty && valid,
      cancel: dirty,
      saveTip: "Save",
    };
  }

  async function save() {
    if (!editor || typeof editor.accept !== "function") {
      return;
    }
    await editor.accept();
    noteDraft();
  }

  async function cancel() {
    if (!editor || typeof editor.cancel !== "function") {
      return;
    }
    await editor.cancel();
    noteDraft();
  }

  return {
    paintRows,
    registryEntry,
    draftState,
    save,
    cancel,
    setZoom(width, font) {
      if (view && typeof view.setZoom === "function") {
        view.setZoom(width, font);
      }
    },
  };
}
