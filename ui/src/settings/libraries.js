/* Settings → Libraries. Shipped families, grouped, with Add and Remove.
   A change to the address or enabled reloads the window after the save. */
import {
  LIBRARY_CATALOG,
  catalogById,
  fontAwesomeKitId,
  librariesError,
  libraryLoadSignature,
  libraryGroupId,
  libraryGroupLabel,
  libraryStyleId,
  libraryStyleLabel,
  libraryUrl,
  singleFontAwesome,
} from "../common/iconhosts.js";
import { growWeights } from "../common/column-widths.js";
import { keepSelected } from "../common/row-select.js";
import { detailFooter, mountBar } from "../common/module-bar.js";
import { ensureSplit, mountModuleTable } from "./split-table.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../common/saved-searches.js";
import { clampSearchHistory } from "../common/search.js";
import { storeSvgText } from "../common/icons/store-svg.js";

const CHOOSER = [
  { field: "on", title: "On" },
  { field: "name", title: "Name", locked: true },
  { field: "set", title: "Group" },
  { field: "styleLabel", title: "Style" },
  { field: "url", title: "URL" },
];

const WIDTH_FIELDS = ["on", "set", "styleLabel"];

function libraryId(name, list) {
  let base = String(name || "").trim().toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "");
  if (!/^[a-z]/.test(base)) {
    base = `lib${base ? `-${base}` : ""}`;
  }
  base = base.slice(0, 32).replace(/-$/g, "") || "library";
  let id = base;
  let n = 2;
  const taken = new Set((list || []).map((entry) => entry.id));
  while (taken.has(id)) {
    const suffix = `-${n}`;
    id = `${base.slice(0, 32 - suffix.length)}${suffix}`;
    n += 1;
  }
  return id;
}

function loadSignature(list) {
  return libraryLoadSignature(list);
}

export function mountLibrariesPanel(root, ctx) {
  const doc = root.ownerDocument;
  ensureSplit(root, {
    toolbar: "libraries-toolbar",
    footer: "libraries-footer",
    detailFooter: "libraries-detail-footer",
    tree: "libraries-tree",
    pane: "libraries-tree-pane",
    form: "libraries-form",
    split: "libraryPane",
    splitLabel: "Resize library panes",
  });
  const ui = () => (ctx && ctx.ui) || {};
  let selectedId = null;
  let drafting = false;
  let view = null;
  let savedSearches = clampSavedSearches(ui().librariesSavedSearches);
  let searchHistory = clampSearchHistory(ui().librariesSearchHistory);

  async function persistLibrariesSearch() {
    ui().librariesSavedSearches = savedSearches;
    ui().librariesSearchHistory = searchHistory;
    if (typeof ctx.saveNow === "function") {
      await ctx.saveNow();
    }
  }

  function runLibrariesSaved(item) {
    const field = root.querySelector("#libraries-search");
    if (field) {
      field.value = item.query;
      field.dispatchEvent(new Event("input", { bubbles: true }));
    }
    if (view && typeof view.applySearch === "function") {
      view.applySearch(item.query);
    }
  }

  async function saveLibrariesSearch(query) {
    const text = typeof query === "string" ? query.trim() : "";
    if (text === "") {
      return;
    }
    if (savedByQuery(savedSearches, text)) {
      savedSearches = dropSavedSearch(savedSearches, text);
      await persistLibrariesSearch();
      return;
    }
    const name = await promptSavedName(ctx.prompt, text);
    if (name === "") {
      return;
    }
    savedSearches = putSavedSearch(savedSearches, text, name);
    await persistLibrariesSearch();
  }

  async function editLibrariesSearchIcon(query) {
    savedSearches = await editSavedSearchIcon({
      query,
      saved: savedSearches,
      prompt: ctx.prompt,
      parent: root,
      openIconWizard: ctx.openIconWizard,
      libraries: ui().iconLibraries || [],
      recent: ui().iconRecent || [],
      swatches: typeof ctx.swatches === "function" ? ctx.swatches() : [],
      confirm: ctx.confirm,
      pickFile: ctx.pickFile,
      storePng: ctx.storePng,
      storeSvg: async (svg) => storeSvgText(ctx.api, svg),
    });
    await persistLibrariesSearch();
  }

  const form = doc.createElement("div");
  form.className = "settings-form";
  const title = doc.createElement("h2");
  title.className = "settings-form-title";
  const nameInput = doc.createElement("input");
  nameInput.type = "text";
  nameInput.autocomplete = "off";
  nameInput.spellcheck = false;
  nameInput.setAttribute("aria-label", "Library name");
  const groupInput = doc.createElement("select");
  groupInput.setAttribute("aria-label", "Library group");
  for (const spec of LIBRARY_CATALOG) {
    const option = doc.createElement("option");
    option.value = spec.id;
    option.textContent = spec.label;
    groupInput.append(option);
  }
  const styleInput = doc.createElement("select");
  styleInput.setAttribute("aria-label", "Library style");
  const kitInput = doc.createElement("input");
  kitInput.type = "text";
  kitInput.autocomplete = "off";
  kitInput.spellcheck = false;
  kitInput.setAttribute("aria-label", "Font Awesome kit id");
  const address = doc.createElement("p");
  address.className = "pav-icon-key";
  const enabledInput = doc.createElement("input");
  enabledInput.type = "checkbox";
  enabledInput.checked = true;
  const enabledLabel = doc.createElement("label");
  enabledLabel.className = "settings-check";
  enabledLabel.append(enabledInput, doc.createTextNode(" Enabled"));
  const error = doc.createElement("p");
  error.className = "pav-icon-note";
  const note = doc.createElement("p");
  note.className = "muted";
  note.textContent = "Save reloads the window when the address or the on/off switch changes. Only one Font Awesome library can be on. Turning another kit on turns the rest off. Another family, such as Iconify, can stay on with it. A Font Awesome style keeps the same address. Pavillion loads only the families it ships. Another family is added to the app.";

  function field(text, control) {
    const label = doc.createElement("label");
    label.className = "settings-field";
    const span = doc.createElement("span");
    span.textContent = text;
    label.append(span, control);
    return label;
  }

  const kitField = field("Kit id", kitInput);
  const addressField = field("Address", address);
  form.append(
    title,
    field("Name", nameInput),
    field("Group", groupInput),
    field("Style", styleInput),
    kitField,
    addressField,
    enabledLabel,
    error,
    note,
  );

  function fillStyles(spec, preferred) {
    const current = preferred || styleInput.value;
    styleInput.replaceChildren();
    for (const style of spec.styles) {
      const option = doc.createElement("option");
      option.value = style.id;
      option.textContent = style.label;
      styleInput.append(option);
    }
    styleInput.value = spec.styles.some((style) => style.id === current) ? current : spec.styles[0].id;
  }

  function syncGroupFields() {
    const fa = groupInput.value === "fontawesome";
    kitField.hidden = !fa;
    addressField.hidden = fa;
    address.textContent = libraryUrl(groupInput.value, styleInput.value, kitInput.value);
  }

  function list() {
    return Array.isArray(ui().iconLibraries) ? ui().iconLibraries : [];
  }

  function rows() {
    return list().map((entry) => ({
      id: entry.id,
      name: entry.name || entry.id,
      url: entry.url || "",
      on: entry.enabled === true,
      set: libraryGroupLabel(entry),
      styleLabel: libraryStyleLabel(entry),
      type: entry.type === "stylesheet" ? "stylesheet" : "script",
    }));
  }

  function selected() {
    return list().find((entry) => entry.id === selectedId) || null;
  }

  function showForm() {
    const pane = root.querySelector("#libraries-form");
    if (pane && !pane.contains(form)) {
      pane.replaceChildren(form);
    }
  }

  function paintEntry(entry) {
    const group = libraryGroupId(entry) || "fontawesome";
    const spec = catalogById(group) || LIBRARY_CATALOG[0];
    groupInput.value = spec.id;
    fillStyles(spec, libraryStyleId(entry));
    kitInput.value = spec.id === "fontawesome" ? fontAwesomeKitId(entry.url) : "";
    enabledInput.checked = entry.enabled === true;
    syncGroupFields();
  }

  function paintSave() {
    const saveBtn = root.querySelector("#library-save");
    if (saveBtn) {
      saveBtn.disabled = !drafting && !selected();
    }
  }

  function paintForm() {
    const pane = root.querySelector("#libraries-form");
    if (!pane) {
      return;
    }
    if (drafting) {
      showForm();
      title.textContent = "Add library";
      paintSave();
      return;
    }
    const entry = selected();
    if (!entry) {
      pane.replaceChildren();
      const empty = doc.createElement("p");
      empty.className = "settings-empty";
      empty.textContent = "Select a library, or add one.";
      pane.append(empty);
      paintSave();
      return;
    }
    showForm();
    title.textContent = entry.name || "Library";
    nameInput.value = entry.name || "";
    paintEntry(entry);
    error.textContent = "";
    paintSave();
  }

  function startDraft() {
    drafting = true;
    selectedId = null;
    nameInput.value = "Font Awesome";
    groupInput.value = "fontawesome";
    fillStyles(LIBRARY_CATALOG[0], "classic-solid");
    kitInput.value = "";
    enabledInput.checked = true;
    error.textContent = "";
    syncGroupFields();
    if (view) {
      view.reselect();
    }
    paintForm();
    nameInput.focus();
  }

  function cloneSelected() {
    const entry = selected();
    if (!entry) {
      return;
    }
    drafting = true;
    selectedId = null;
    nameInput.value = entry.name || "Font Awesome";
    groupInput.value = entry.group || "fontawesome";
    fillStyles(catalogById(groupInput.value) || LIBRARY_CATALOG[0], entry.style || "classic-solid");
    kitInput.value = entry.group === "fontawesome" ? (fontAwesomeKitId(entry.url) || "") : "";
    enabledInput.checked = false;
    error.textContent = "";
    syncGroupFields();
    if (view) {
      view.reselect();
    }
    paintForm();
    nameInput.focus();
  }

  async function commit(next) {
    const problem = librariesError(next);
    if (problem) {
      error.textContent = problem;
      return;
    }
    const previous = list();
    ui().iconLibraries = next;
    error.textContent = "";
    const saved = await ctx.saveNow();
    if (saved === false) {
      ui().iconLibraries = previous;
      return;
    }
    drafting = false;
    if (view) {
      view.paint();
    }
    paintForm();
    if (loadSignature(previous) !== loadSignature(next) && typeof ctx.reload === "function") {
      ctx.reload();
    }
  }

  async function saveForm() {
    const spec = catalogById(groupInput.value);
    if (!spec) {
      error.textContent = "an icon library group is not one Pavillion ships";
      return;
    }
    const style = styleInput.value;
    const kit = kitInput.value.trim();
    if (spec.id === "fontawesome" && !/^[A-Za-z0-9]+$/.test(kit)) {
      error.textContent = "a Font Awesome library needs a kit id";
      return;
    }
    const url = libraryUrl(spec.id, style, kit);
    const enabled = enabledInput.checked === true;
    const name = nameInput.value.trim();
    const next = list().map((entry) => ({ ...entry }));
    if (drafting || !selected()) {
      const id = libraryId(name || "library", next);
      next.push({ id, name: name || id, group: spec.id, style, type: spec.type, url, enabled });
      selectedId = id;
    } else {
      const index = next.findIndex((entry) => entry.id === selectedId);
      if (index < 0) {
        return;
      }
      next[index] = {
        ...next[index],
        name: name || next[index].id,
        group: spec.id,
        style,
        type: spec.type,
        url,
        enabled,
      };
    }
    await commit(singleFontAwesome(next, selectedId));
  }

  async function removeSelected() {
    const entry = selected();
    if (!entry) {
      return;
    }
    const ask = typeof ctx.confirm === "function"
      ? ctx.confirm
      : () => Promise.resolve(true);
    const ok = await ask({
      title: "Remove library?",
      text: `${entry.name || entry.id} is removed. The window reloads.`,
      okLabel: "Remove",
      danger: true,
    });
    if (!ok) {
      return;
    }
    const previous = list().map((item) => item.id);
    const next = list().filter((item) => item.id !== entry.id);
    selectedId = keepSelected(next.map((item) => item.id), entry.id, previous) || null;
    drafting = false;
    await commit(next);
  }

  function columns(documentRef, hidden, widths) {
    const off = new Set(hidden || []);
    const saved = widths || {};
    const share = growWeights(saved, ["name", "url"], { name: 1, url: 1 });
    const defs = [
      {
        title: "On",
        field: "on",
        width: saved.on || 56,
        ...(saved.on ? { lockWidth: true } : {}),
        minWidth: 40,
        resizable: true,
        hozAlign: "center",
        headerSort: false,
        formatter: (cell) => {
          if (cell.getValue() !== true) {
            return "";
          }
          const mark = documentRef.createElement("i");
          mark.className = "icon fa-solid fa-check";
          mark.setAttribute("aria-hidden", "true");
          mark.draggable = false;
          return mark;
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
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "Group",
        field: "set",
        width: saved.set || 148,
        ...(saved.set ? { lockWidth: true } : {}),
        minWidth: 96,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "Style",
        field: "styleLabel",
        width: saved.styleLabel || 168,
        ...(saved.styleLabel ? { lockWidth: true } : {}),
        minWidth: 96,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "URL",
        field: "url",
        minWidth: 160,
        widthGrow: share.url,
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

  groupInput.addEventListener("change", () => {
    const spec = catalogById(groupInput.value);
    if (spec) {
      fillStyles(spec);
    }
    syncGroupFields();
  });
  styleInput.addEventListener("change", syncGroupFields);
  kitInput.addEventListener("input", syncGroupFields);
  if (!selectedId) {
    const savedId = typeof ctx.tableSelected === "function" ? ctx.tableSelected("libraries") : "";
    const entries = list();
    if (savedId && entries.some((entry) => entry.id === savedId)) {
      selectedId = savedId;
    } else if (entries[0]) {
      selectedId = entries[0].id;
    }
  }

  view = mountModuleTable(root, {
    ids: {
      toolbar: "libraries-toolbar",
      footer: "libraries-footer",
      detailFooter: "libraries-detail-footer",
      tree: "libraries-tree",
      pane: "libraries-tree-pane",
    },
    tableId: "libraries",
    title: "Libraries",
    iconKey: "settings.nav.libraries",
    noun: "library",
    searchId: "libraries-search",
    searchLabel: "Search libraries",
    searchPlaceholder: "Search libraries",
    searchShared: true,
    searchHistory: () => searchHistory,
    onSearchHistory(rows) {
      searchHistory = clampSearchHistory(rows);
      ui().librariesSearchHistory = searchHistory;
      if (typeof ctx.saveNow === "function") {
        void ctx.saveNow();
      }
    },
    paintSearchOptions(menu, close) {
      paintSavedSearchOptions(menu, close, {
        saved: () => savedSearches,
        onSave() {
          const field = root.querySelector("#libraries-search");
          return saveLibrariesSearch(field ? field.value : "");
        },
        onRun(item) {
          runLibrariesSaved(item);
        },
        onIcon(item) {
          return editLibrariesSearchIcon(item.query);
        },
        onDrop(item) {
          savedSearches = dropSavedSearch(savedSearches, item.query);
          return persistLibrariesSearch();
        },
      });
    },
    empty: "No libraries yet.",
    chooserLabel: "Library columns",
    chooser: CHOOSER,
    widthFields: WIDTH_FIELDS,
    growFields: ["name", "url"],
    columns,
    groupBy: "set",
    groupOrder: (data) => {
      const labels = LIBRARY_CATALOG.map((spec) => spec.label).filter((name) => data.some((row) => row.set === name));
      if (data.some((row) => row.set === "Other")) {
        labels.push("Other");
      }
      return labels;
    },
    getRows: rows,
    match: (row, needle) => {
      const q = needle.toLowerCase();
      return row.name.toLowerCase().includes(q)
        || row.url.toLowerCase().includes(q)
        || row.set.toLowerCase().includes(q)
        || row.styleLabel.toLowerCase().includes(q);
    },
    getSelected: () => selectedId,
    allowEmpty: () => drafting,
    onSelect: (id) => {
      drafting = false;
      selectedId = id;
      if (typeof ctx.saveTableSelected === "function") {
        ctx.saveTableSelected("libraries", id);
      }
      paintForm();
      if (view) {
        view.reselect();
      }
    },
    api: ctx.api,
    host: ctx.host,
    menu: ctx.menu,
    canAdd: true,
    records: {
      add: { id: "library-add", onClick: () => startDraft() },
      clone: { id: "library-clone", onClick: () => cloneSelected() },
      delete: { id: "library-delete", onClick: () => void removeSelected() },
    },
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
  mountBar(root.querySelector("#libraries-detail-footer"), detailFooter({
    actions: [
      {
        id: "library-save",
        iconKey: "ui.save",
        text: "Save",
        label: "Save",
        onClick: () => {
          void saveForm();
        },
      },
    ],
  }, doc));
  paintForm();

  return {
    paint() {
      view.paint();
      paintForm();
    },
    setZoom(width, font) {
      if (view && typeof view.setZoom === "function") {
        view.setZoom(width, font);
      }
    },
  };
}
