/* Settings → Signatures. Tabulator split, name and editor on the right. */

import { blobUrl, pathsOf, previewHtml } from "../compose/attach.js";
import { createComposeHost } from "../compose/host.js";
import { formatInstant } from "../formats.js";
import { growWeights } from "../common/column-widths.js";
import { detailFooter, mountBar } from "../common/module-bar.js";
import { clampSavedSearches, dropSavedSearch, editSavedSearchIcon, paintSavedSearchOptions, promptSavedName, putSavedSearch, savedByQuery } from "../common/saved-searches.js";
import { storeSvgText } from "../common/icons/store-svg.js";
import { clampSearchHistory } from "../common/search.js";
import { ensureSplit, mountModuleTable } from "./split-table.js";

const CHOOSER = [
  { field: "name", title: "Name", locked: true },
  { field: "group", title: "Group" },
  { field: "updated", title: "Updated" },
];

const WIDTH_FIELDS = ["group", "updated"];

function messageOf(err) {
  return err instanceof Error ? err.message : String(err);
}

export function createSignaturesSettings(api, root, options = {}) {
  const pane = root.querySelector('[data-settings="signatures"]');
  if (!pane) {
    return {
      refresh: () => Promise.resolve(),
      paint() {},
      setZoom() {},
      destroy() {},
    };
  }

  ensureSplit(pane, {
    toolbar: "signatures-toolbar",
    footer: "signatures-footer",
    detailFooter: "signatures-detail-footer",
    tree: "signatures-tree",
    pane: "signatures-tree-pane",
    form: "signatures-form",
    split: "signaturePane",
    splitLabel: "Resize signature panes",
  });

  const ui = () => (options.ui && typeof options.ui === "object" ? options.ui : {});
  const form = pane.querySelector("#signatures-form");
  let ticket = 0;
  let current = null;
  let drafting = false;
  let rows = [];
  let identities = [];
  let host = null;
  let raId = "";
  let view = null;
  let savedSearches = clampSavedSearches(ui().signaturesSavedSearches);
  let searchHistory = clampSearchHistory(ui().signaturesSearchHistory);

  function report(err) {
    if (typeof options.onError === "function") {
      options.onError(messageOf(err));
    }
  }

  function tableRows() {
    return rows.map((row) => ({
      id: row.id,
      name: typeof row.name === "string" ? row.name : "",
      group: typeof row.group === "string" ? row.group : "",
      updated: Number.isSafeInteger(row.updatedMs) ? formatInstant(row.updatedMs, "datetime") : "",
      updatedMs: Number.isSafeInteger(row.updatedMs) ? row.updatedMs : 0,
    }));
  }

  function paintDetail() {
    if (!form) {
      return;
    }
    const show = Boolean(current);
    form.hidden = !show;
    const name = form.querySelector("#signatures-name");
    if (name && document.activeElement !== name) {
      name.value = current && typeof current.name === "string" ? current.name : "";
    }
    const group = form.querySelector("#signatures-group");
    if (group && document.activeElement !== group) {
      group.value = current && typeof current.group === "string" ? current.group : "";
    }
  }

  async function persistSearch() {
    ui().signaturesSavedSearches = savedSearches;
    ui().signaturesSearchHistory = searchHistory;
    if (typeof options.saveNow === "function") {
      await options.saveNow();
    }
  }

  async function openRow(row) {
    current = row;
    drafting = Boolean(row && !row.id);
    paintDetail();
    const body = form && form.querySelector("#signatures-body");
    if (!host && body) {
      host = createComposeHost(body, {
        api,
        onMedia() {
          void insertImage();
        },
        onZoom(delta, bar) {
          if (typeof options.onZoom === "function") {
            options.onZoom(delta, bar);
          }
        },
        onError: report,
      });
      if (typeof host.setZoom === "function") {
        host.setZoom(typeof options.bodyZoom === "function" ? options.bodyZoom() : 1);
      }
      if (typeof host.refreshChrome === "function") {
        host.refreshChrome();
      }
    }
    if (host && typeof host.set === "function") {
      await host.set({
        html: previewHtml(row && row.html, row && row.parts, raId),
        text: row && typeof row.text === "string" ? row.text : "",
        format: "html",
        raId,
        attachments: row && Array.isArray(row.parts) ? row.parts : [],
        signatures: [],
      });
    }
  }

  function hideEditor() {
    current = null;
    drafting = false;
    paintDetail();
  }

  async function insertImage() {
    const dialog = options.host && options.host.dialog;
    if (!dialog || typeof dialog.open !== "function" || !current) {
      return;
    }
    const picked = await dialog.open({ title: "Insert", multiple: false });
    const paths = pathsOf(picked);
    if (paths.length === 0) {
      return;
    }
    try {
      const name = form && form.querySelector("#signatures-name");
      const group = form && form.querySelector("#signatures-group");
      const saved = await api.signature.set({
        id: current.id || undefined,
        name: name && name.value !== "" ? name.value : current.name,
        group: group ? group.value : (current.group || ""),
        html: host ? (await host.get()).html : current.html,
        text: host ? (await host.get()).text : current.text,
        parts: current.parts,
        attachPath: paths[0],
        attachInline: true,
      });
      current = saved;
      const part = saved && Array.isArray(saved.parts) ? saved.parts[saved.parts.length - 1] : null;
      if (part && host && typeof host.insertMedia === "function") {
        host.insertMedia("image", blobUrl(raId, part.hash), part.mime || "");
      }
      await refresh();
    } catch (err) {
      report(err);
    }
  }

  async function saveCurrent() {
    const name = form && form.querySelector("#signatures-name");
    const group = form && form.querySelector("#signatures-group");
    if (!name || name.value.trim() === "") {
      return;
    }
    const content = host && typeof host.get === "function" ? await host.get() : { html: "", text: "" };
    try {
      const saved = await api.signature.set({
        id: current && current.id ? current.id : undefined,
        name: name.value.trim(),
        group: group ? group.value.trim() : "",
        html: content.html,
        text: content.text,
        parts: current && Array.isArray(current.parts) ? current.parts : [],
      });
      current = saved;
      drafting = false;
      await refresh();
    } catch (err) {
      report(err);
    }
  }

  function startDraft() {
    current = { id: "", name: "New signature", group: "", html: "", text: "", parts: [] };
    drafting = true;
    if (view) {
      view.reselect();
    }
    void openRow(current);
  }

  function removeSelected() {
    if (!current || !current.id) {
      hideEditor();
      return Promise.resolve();
    }
    return api.signature.delete({ id: current.id }).then(() => {
      hideEditor();
      return refresh();
    }).catch(report);
  }

  function columns(documentRef, hidden, widths) {
    const off = new Set(hidden || []);
    const saved = widths || {};
    const share = growWeights(saved, ["name"], { name: 1 });
    const defs = [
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
        field: "group",
        width: saved.group || 120,
        ...(saved.group ? { lockWidth: true } : {}),
        minWidth: 80,
        resizable: true,
        formatter: (cell) => {
          const span = documentRef.createElement("span");
          span.textContent = cell.getValue();
          return span;
        },
      },
      {
        title: "Updated",
        field: "updated",
        width: saved.updated || 160,
        ...(saved.updated ? { lockWidth: true } : {}),
        minWidth: 96,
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

  function refresh() {
    const mine = ticket + 1;
    ticket = mine;
    return Promise.all([api.signature.list(), api.identity.list()]).then(async ([listed, idents]) => {
      if (mine !== ticket) {
        return null;
      }
      rows = listed && Array.isArray(listed.signatures) ? listed.signatures : [];
      identities = idents && Array.isArray(idents.identities) ? idents.identities : [];
      raId = identities[0] && typeof identities[0].raId === "string" ? identities[0].raId : "";
      if (view) {
        view.paint();
      }
      if (drafting && current && !current.id) {
        paintDetail();
        return listed;
      }
      if (current && current.id) {
        const next = rows.find((row) => row.id === current.id);
        if (next) {
          await openRow(next);
        } else {
          hideEditor();
        }
      } else if (!drafting) {
        const savedId = typeof options.tableSelected === "function" ? options.tableSelected("signatures") : "";
        const pick = (savedId && rows.find((row) => row.id === savedId)) || null;
        if (pick) {
          await openRow(pick);
        } else {
          hideEditor();
        }
      }
      return listed;
    }).catch((err) => {
      if (mine === ticket) {
        report(err);
      }
      return null;
    });
  }

  if (form && !form.querySelector("#signatures-name")) {
    const fields = form.ownerDocument.createElement("div");
    fields.className = "compose-header signatures-fields";
    const nameLabel = form.ownerDocument.createElement("label");
    nameLabel.className = "signatures-field";
    nameLabel.append("Name");
    const input = form.ownerDocument.createElement("input");
    input.id = "signatures-name";
    input.type = "text";
    input.setAttribute("aria-label", "Signature name");
    nameLabel.append(input);
    const groupLabel = form.ownerDocument.createElement("label");
    groupLabel.className = "signatures-field";
    groupLabel.append("Group");
    const groupInput = form.ownerDocument.createElement("input");
    groupInput.id = "signatures-group";
    groupInput.type = "text";
    groupInput.setAttribute("aria-label", "Signature group");
    groupLabel.append(groupInput);
    fields.append(nameLabel, groupLabel);
    const body = form.ownerDocument.createElement("div");
    body.id = "signatures-body";
    body.className = "compose-body signatures-editor";
    form.append(fields, body);
  }

  view = mountModuleTable(pane, {
    ids: {
      toolbar: "signatures-toolbar",
      footer: "signatures-footer",
      detailFooter: "signatures-detail-footer",
      tree: "signatures-tree",
      pane: "signatures-tree-pane",
    },
    tableId: "signatures",
    title: "Signatures",
    iconKey: "settings.nav.signatures",
    noun: "signature",
    searchId: "signatures-search",
    searchLabel: "Search signatures",
    searchPlaceholder: "Search signatures",
    searchShared: true,
    searchHistory: () => searchHistory,
    onSearchHistory(next) {
      searchHistory = clampSearchHistory(next);
      ui().signaturesSearchHistory = searchHistory;
      if (typeof options.saveNow === "function") {
        void options.saveNow();
      }
    },
    paintSearchOptions(menu, close) {
      paintSavedSearchOptions(menu, close, {
        saved: () => savedSearches,
        onSave() {
          const field = pane.querySelector("#signatures-search");
          const text = field ? field.value.trim() : "";
          if (text === "") {
            return Promise.resolve();
          }
          if (savedByQuery(savedSearches, text)) {
            savedSearches = dropSavedSearch(savedSearches, text);
            return persistSearch();
          }
          return promptSavedName(options.prompt, text).then((name) => {
            if (name === "") {
              return null;
            }
            savedSearches = putSavedSearch(savedSearches, text, name);
            return persistSearch();
          });
        },
        onRun(item) {
          const field = pane.querySelector("#signatures-search");
          if (field) {
            field.value = item.query;
            field.dispatchEvent(new Event("input", { bubbles: true }));
          }
          if (view && typeof view.applySearch === "function") {
            view.applySearch(item.query);
          }
        },
        onIcon(item) {
          return editSavedSearchIcon({
            query: item.query,
            saved: savedSearches,
            prompt: options.prompt,
            parent: pane,
            openIconWizard: options.openIconWizard,
            libraries: ui().iconLibraries || [],
            recent: ui().iconRecent || [],
            swatches: typeof options.swatches === "function" ? options.swatches() : [],
            confirm: options.confirm,
            pickFile: options.pickFile,
            storePng: options.storePng,
            storeSvg: async (svg) => storeSvgText(api, svg),
          }).then((next) => {
            savedSearches = next;
            return persistSearch();
          });
        },
        onDrop(item) {
          savedSearches = dropSavedSearch(savedSearches, item.query);
          return persistSearch();
        },
      });
    },
    empty: "No signatures yet.",
    chooserLabel: "Signature columns",
    chooser: CHOOSER,
    widthFields: WIDTH_FIELDS,
    growFields: ["name"],
    columns,
    groupBy: "group",
    getRows: tableRows,
    match: (row, needle) => {
      const q = needle.toLowerCase();
      return row.name.toLowerCase().includes(q)
        || row.group.toLowerCase().includes(q)
        || String(row.updated).toLowerCase().includes(q);
    },
    getSelected: () => (current && current.id ? current.id : null),
    allowEmpty: () => drafting,
    onSelect: (id) => {
      drafting = false;
      const next = rows.find((row) => row.id === id);
      if (typeof options.saveTableSelected === "function") {
        options.saveTableSelected("signatures", id);
      }
      if (next) {
        void openRow(next);
      } else {
        hideEditor();
      }
      if (view) {
        view.reselect();
      }
    },
    api,
    host: options.host,
    menu: options.menu,
    canAdd: true,
    records: {
      add: { id: "signature-add", onClick: () => startDraft() },
      delete: { id: "signature-delete", onClick: () => void removeSelected() },
    },
    tableHidden: options.tableHidden,
    saveTableHidden: options.saveTableHidden,
    tableWidths: options.tableWidths,
    saveTableWidths: options.saveTableWidths,
    tableOrder: options.tableOrder,
    saveTableOrder: options.saveTableOrder,
    tableSelected: options.tableSelected,
    saveTableSelected: options.saveTableSelected,
    tableScroll: options.tableScroll,
    saveTableScroll: options.saveTableScroll,
  });

  mountBar(pane.querySelector("#signatures-detail-footer"), detailFooter({
    actions: [
      {
        id: "signature-save",
        iconKey: "ui.save",
        text: "Save",
        label: "Save",
        onClick: () => {
          void saveCurrent();
        },
      },
    ],
  }, pane.ownerDocument));
  hideEditor();

  return {
    refresh,
    paint() {
      if (view) {
        view.paint();
      }
      paintDetail();
    },
    setZoom(width, font) {
      if (view && typeof view.setZoom === "function") {
        view.setZoom(width, font);
      }
    },
    setBodyZoom(scale) {
      if (host && typeof host.setZoom === "function") {
        host.setZoom(scale);
      }
    },
    refreshChrome() {
      if (host && typeof host.refreshChrome === "function") {
        host.refreshChrome();
      }
    },
    destroy() {
      if (host && typeof host.destroy === "function") {
        host.destroy();
      }
    },
  };
}
