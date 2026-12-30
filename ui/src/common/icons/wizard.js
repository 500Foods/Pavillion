/* Icon Wizard. Its own dialog. Foundry text is never inserted as HTML. */
import { colorZoomOf, mountColoris, pickerZoomAfter, releasePicker } from "../coloris.js";
import { zoomStatus } from "../status.js";
import { paintIcon, removedText, sanitizeIconHtml } from "../iconsan.js";
import { glyphClone, hasGlyphKit, warmGlyphs } from "./glyphs.js";
import { SYSTEM_ICONS, iconNode, registryEntry } from "./registry.js";
import { SUNEDITOR_ICONS } from "./suneditor.js";
import { cleanLabel } from "./labels.js";
import {
  FA_FLAG_GROUPS,
  PNG_RENDER,
  addClassAt,
  assetId,
  assetSnippet,
  bakeSvg,
  dragOffset,
  faCatalog,
  floodClear,
  floodFill,
  faChoiceFromHtml,
  faFamilyList,
  faIconPlace,
  faKitNames,
  foundryFromLibrary,
  iconFormat,
  iconFormatLabel,
  iconHex,
  iconMask,
  librarySnippet,
  needsFoundry,
  paintRender,
  scaleFromNotches,
  fittedScale,
  sourcePixel,
  sourcePoint,
  stampDisc,
  stampSegment,
  toleranceFromPercent,
  wrapRange,
} from "./snippet.js";
import { renderPngBytes } from "./bytes.js";
import { createSearch } from "../search.js";

/* "alarm-clock" is shown as "Alarm Clock" until a catalog label replaces it. */
function faWords(name) {
  return String(name || "").split("-").filter(Boolean).map((part) => {
    return part.charAt(0).toUpperCase() + part.slice(1);
  }).join(" ");
}

const MODE_LABELS = {
  library: "Icon Library",
  foundry: "Icon Foundry",
  svg: "SVG",
  png: "PNG",
};

const HIT_BASE = 40;

function hitSize(scale) {
  return `${Math.round(HIT_BASE * scale)}px`;
}

function resultZoomOf(raw) {
  if (raw === undefined || raw === null || raw === "" || !Number.isFinite(Number(raw))) {
    return 1;
  }
  return colorZoomOf(raw);
}

function flagBoxPx(raw) {
  if (!raw || typeof raw !== "object") {
    return null;
  }
  const width = Math.round(Number(raw.width));
  const height = Math.round(Number(raw.height));
  if (!Number.isFinite(width) || !Number.isFinite(height)) {
    return null;
  }
  return { width, height };
}

function show(dialog) {
  if (typeof dialog.showModal === "function") {
    try {
      dialog.showModal();
      return;
    } catch {
      /* jsdom has no showModal. The open attribute still shows it. */
    }
  }
  dialog.setAttribute("open", "");
}

function button(doc, label, className) {
  const el = doc.createElement("button");
  el.type = "button";
  el.className = className;
  el.textContent = label;
  return el;
}

function fieldLabel(doc, text, control) {
  const label = doc.createElement("label");
  label.className = "pav-icon-field";
  const caption = doc.createElement("span");
  caption.className = "pav-icon-label";
  caption.textContent = text;
  label.append(caption, control);
  return label;
}

function selectOf(doc, options, value) {
  const select = doc.createElement("select");
  for (const item of options) {
    const option = doc.createElement("option");
    option.value = item.id;
    option.textContent = item.label;
    select.append(option);
  }
  select.value = value;
  return select;
}

async function mountFoundry(parent, text, onInput) {
  const doc = parent.ownerDocument;
  const area = doc.createElement("textarea");
  area.className = "pav-icon-foundry";
  area.value = text;
  area.spellcheck = false;
  area.setAttribute("aria-label", "Icon HTML");
  parent.append(area);
  const editor = {
    value: () => area.value,
    cursor: () => area.selectionStart || 0,
    range: () => [area.selectionStart || 0, area.selectionEnd || 0],
    set(next) {
      area.value = next;
    },
  };
  area.addEventListener("input", () => onInput(area.value));
  if (typeof navigator !== "undefined" && /jsdom/i.test(navigator.userAgent)) {
    return editor;
  }
  try {
    const [{ EditorState }, { EditorView }, { html }] = await Promise.all([
      import("@codemirror/state"),
      import("@codemirror/view"),
      import("@codemirror/lang-html"),
    ]);
    const view = new EditorView({
      state: EditorState.create({
        doc: text,
        extensions: [
          html(),
          EditorView.lineWrapping,
          EditorView.updateListener.of((update) => {
            if (update.docChanged) {
              area.value = update.state.doc.toString();
              onInput(area.value);
            }
          }),
        ],
      }),
      parent,
    });
    area.hidden = true;
    editor.value = () => view.state.doc.toString();
    editor.cursor = () => view.state.selection.main.head;
    editor.range = () => {
      const main = view.state.selection.main;
      return [main.from, main.to];
    };
    editor.set = (next) => {
      view.dispatch({ changes: { from: 0, to: view.state.doc.length, insert: next } });
      area.value = next;
    };
  } catch {
    /* The textarea remains the document. */
  }
  return editor;
}

function bytesOf(text) {
  return new TextEncoder().encode(text).length;
}

export { utf8Base64 } from "./store-svg.js";

const liveWizards = new Set();

/* The Zooms row and a wheel over an open Wizard share this value. */
export function applyIconWizardZoom(scale) {
  const next = colorZoomOf(scale);
  for (const slot of liveWizards) {
    slot.zoom = next;
    if (slot.dialog) {
      slot.dialog.style.setProperty("--pav-wizard-zoom", String(next));
    }
  }
}

/* The search grid has its own zoom. Shell does not multiply it. */
export function applyIconResultZoom(scale) {
  const next = resultZoomOf(scale);
  for (const slot of liveWizards) {
    slot.resultZoom = next;
    if (slot.grid) {
      slot.grid.style.setProperty("--pav-icon-hit-size", hitSize(next));
    }
  }
}

/* The tool column and the picture each have a zoom. Shell does not multiply either. */
export function applyIconBenchZoom(scale) {
  const next = resultZoomOf(scale);
  for (const slot of liveWizards) {
    slot.benchZoom = next;
    for (const node of slot.toolColumns || []) {
      node.style.setProperty("--pav-icon-bench-zoom", String(next));
    }
  }
}

export function applyIconEditorZoom(scale) {
  const next = resultZoomOf(scale);
  for (const slot of liveWizards) {
    slot.editorZoom = next;
    for (const node of slot.canvases || []) {
      node.style.setProperty("--pav-icon-editor-zoom", String(next));
    }
    const percent = String(Math.round(next * 100));
    for (const input of slot.editorZoomInputs || []) {
      input.value = percent;
    }
  }
}

let suneditorPresetsReady = false;

function attachSuneditorPresets() {
  if (suneditorPresetsReady) {
    return;
  }
  suneditorPresetsReady = true;
  for (const row of SUNEDITOR_ICONS) {
    const entry = registryEntry(row.key);
    if (entry) {
      entry.presets = row.presets;
    }
  }
}

export function openIconWizard(parent, options = {}) {
  if (!(parent instanceof Element)) {
    return Promise.resolve(null);
  }
  attachSuneditorPresets();
  const doc = parent.ownerDocument;
  const modes = (Array.isArray(options.modes) && options.modes.length
    ? options.modes
    : ["library", "foundry", "svg", "png"]
  ).filter((mode) => MODE_LABELS[mode]);
  const shelves = [
    { id: "fa", label: iconFormatLabel("fa"), mode: "library" },
    { id: "other", label: iconFormatLabel("other"), mode: "library" },
    { id: "png", label: iconFormatLabel("png"), mode: "png" },
    { id: "svg", label: iconFormatLabel("svg"), mode: "svg" },
    { id: "custom", label: iconFormatLabel("custom"), mode: "foundry" },
  ].filter((item) => modes.includes(item.mode));
  function shelfFor(html, kind) {
    return iconFormat(html, kind);
  }
  const maxBytes = Number.isInteger(options.maxBytes) ? options.maxBytes : 8192;
  let current = typeof options.current === "string" ? options.current : "";
  const defaultHtml = typeof options.defaultHtml === "string" ? options.defaultHtml : "";
  let shelf = shelfFor(current, options.assetKind);
  if (!shelves.some((item) => item.id === shelf)) {
    shelf = shelves.length ? shelves[0].id : "fa";
  }
  let mode = (shelves.find((item) => item.id === shelf) || { mode: "library" }).mode;

  const library = {
    libraryId: "",
    family: "sharp-duotone",
    style: "solid",
    name: "star",
    color: "",
    rotate: 0,
    flip: "",
    fixed: false,
    size: "",
    materialStyle: "sharp",
    system: "",
    query: "",
    flags: [],
  };
  let faOpened = false;
  if (shelf === "fa") {
    const opened = faChoiceFromHtml(current);
    if (opened) {
      faOpened = true;
      library.name = opened.name;
      library.family = opened.family;
      if (opened.style) {
        library.style = opened.style;
      }
      if (opened.color) {
        library.color = opened.color;
      }
      library.flags = opened.flags;
    }
  }
  const image = {
    svg: { tx: 0, ty: 0, scale: 1, rotate: 0, flipH: false, flipV: false, crop: true, background: "none", mask: "square", color: "", source: "" },
    png: { tx: 0, ty: 0, scale: 1, rotate: 0, flipH: false, flipV: false, crop: true, background: "none", mask: "square", color: "", source: "" },
  };
  let pngBytes = null;
  let pngBitmap = null;
  let pngSurface = null;
  let pngGeneration = 0;
  let assetLoad = 0;
  let pngPainting = false;
  let unregisterPng = () => {};
  const pngFields = { scale: null, scaleValue: null, rotate: null, rotateValue: null, mask: null, background: null };
  const previews = {};
  let svgHtml = mode === "svg" ? current : "";
  let pngHtml = mode === "png" ? current : "";
  let foundryText = current;
  let pinned = shelf === "fa" || shelf === "other" ? current : "";
  let settled = false;
  let edited = false;
  const slot = {
    zoom: options.zoom === undefined || options.zoom === null || options.zoom === ""
      ? 1
      : colorZoomOf(options.zoom),
    resultZoom: resultZoomOf(options.resultZoom),
    benchZoom: resultZoomOf(options.benchZoom),
    editorZoom: resultZoomOf(options.editorZoom),
    dialog: null,
    grid: null,
    toolColumns: [],
    canvases: [],
    editorZoomInputs: [],
  };
  liveWizards.add(slot);
  let wheelRemainder = 0;
  const embed = options.embed === true;
  const control = {
    isDirty() {
      return false;
    },
    abandon() {},
    canAccept() {
      return false;
    },
    accept() {
      return Promise.resolve();
    },
    cancel() {
      return Promise.resolve();
    },
  };

  const pending = new Promise((resolve) => {
    const dialog = doc.createElement(embed ? "div" : "dialog");
    dialog.className = embed ? "pav-icon-wizard is-embedded" : "pav-dialog pav-icon-wizard";
    slot.dialog = dialog;
    dialog.style.setProperty("--pav-wizard-zoom", String(slot.zoom));
    const title = doc.createElement("h2");
    title.className = "pav-dialog-title pav-icon-crumb";
    function crumbPart(className, text, strong) {
      const el = doc.createElement(strong ? "strong" : "span");
      el.className = className;
      el.textContent = text;
      return el;
    }
    function crumbSep() {
      const sep = doc.createElement("span");
      sep.className = "pav-icon-crumb-sep";
      sep.setAttribute("aria-hidden", "true");
      sep.textContent = ">";
      title.append(sep);
    }
    let groupEl = null;
    if (options.section) {
      groupEl = crumbPart("pav-icon-crumb-group pav-icon-label", options.section, true);
      title.append(groupEl);
      crumbSep();
    }
    let shippedLabel = typeof options.shippedLabel === "string" && options.shippedLabel !== ""
      ? options.shippedLabel
      : (options.title || "Icon");
    let startLabel = typeof options.label === "string" && options.label !== ""
      ? options.label
      : shippedLabel;
    let labelInput = null;
    if (options.key) {
      labelInput = doc.createElement("input");
      labelInput.type = "text";
      labelInput.className = "pav-icon-crumb-name pav-icon-label-field";
      labelInput.value = startLabel;
      labelInput.maxLength = 80;
      labelInput.setAttribute("aria-label", "Label");
      labelInput.addEventListener("keydown", (event) => {
        event.stopPropagation();
      });
      title.append(labelInput);
    } else {
      title.append(crumbPart("pav-icon-crumb-name", options.title || "Icon", false));
    }
    let keyEl = null;
    if (options.key) {
      crumbSep();
      keyEl = crumbPart("pav-icon-crumb-key", options.key, false);
      title.append(keyEl);
    }
    crumbSep();
    const formatCrumb = crumbPart("pav-icon-crumb-format", iconFormatLabel(shelf), false);
    title.append(formatCrumb);
    const closeBtn = doc.createElement("button");
    closeBtn.type = "button";
    closeBtn.className = "pav-icon-close";
    closeBtn.setAttribute("aria-label", "Close");
    closeBtn.setAttribute("data-pav-tip", "Close");
    const closeIcon = doc.createElement("i");
    closeIcon.className = "icon fa-solid fa-xmark";
    closeIcon.setAttribute("aria-hidden", "true");
    closeIcon.draggable = false;
    closeBtn.append(closeIcon);
    const barCrumb = doc.createElement("div");
    barCrumb.className = "button-bar pav-module-toolbar pav-icon-bar pav-icon-crumb-bar";
    barCrumb.setAttribute("role", "toolbar");
    barCrumb.setAttribute("aria-label", "Icon");
    const crumbSpacer = doc.createElement("div");
    crumbSpacer.className = "pav-module-spacer";
    if (embed) {
      barCrumb.append(title, crumbSpacer);
    } else {
      barCrumb.append(title, crumbSpacer, closeBtn);
    }

    const layout = doc.createElement("div");
    layout.className = "pav-icon-layout";
    const previewCol = doc.createElement("div");
    previewCol.className = "pav-icon-preview-col";
    const square = doc.createElement("div");
    square.className = "pav-icon-square";
    square.setAttribute("aria-hidden", "true");
    const themeLabel = doc.createElement("div");
    themeLabel.className = "pav-icon-theme-label";
    themeLabel.textContent = "Theme";
    function themeCaption(text) {
      const cap = doc.createElement("div");
      cap.className = "pav-icon-theme-label";
      cap.textContent = text;
      return cap;
    }
    function themeChip(kind) {
      const chip = doc.createElement("div");
      chip.className = `pav-icon-chip is-${kind}`;
      chip.setAttribute("aria-hidden", "true");
      return chip;
    }
    const chipDark = themeChip("dark");
    const chipLight = themeChip("light");
    previewCol.append(square, themeLabel, chipDark, themeCaption("Dark"), chipLight, themeCaption("Light"));

    const barPresets = doc.createElement("div");
    barPresets.className = "button-bar pav-module-toolbar pav-icon-bar pav-icon-presets";
    barPresets.setAttribute("role", "toolbar");
    barPresets.setAttribute("aria-label", "Icon presets");
    const presetDefault = button(doc, "Default", "pav-icon-preset pav-icon-preset-pin");
    const presetScroll = doc.createElement("div");
    presetScroll.className = "pav-icon-preset-scroll";
    for (const system of SYSTEM_ICONS) {
      const preset = button(doc, system.label, "pav-icon-preset");
      preset.dataset.system = system.id;
      presetScroll.append(preset);
    }
    const rowPresets = registryEntry(options.key);
    for (const snippet of rowPresets && Array.isArray(rowPresets.presets) ? rowPresets.presets : []) {
      if (typeof snippet !== "string" || snippet === "") {
        continue;
      }
      const chip = button(doc, "Preset", "pav-icon-preset");
      chip.dataset.snippet = snippet;
      const painted = paintIcon(snippet, doc);
      chip.replaceChildren();
      if (painted.ok && painted.fragment.firstElementChild) {
        chip.append(painted.fragment.firstElementChild);
      } else {
        chip.textContent = "Preset";
      }
      presetScroll.append(chip);
    }
    function paintRecents(list) {
      for (const old of presetScroll.querySelectorAll(".pav-icon-recent")) {
        old.remove();
      }
      for (const recent of list || []) {
        if (typeof recent !== "string" || recent === "") {
          continue;
        }
        const chip = button(doc, "Recent", "pav-icon-preset pav-icon-recent");
        chip.dataset.snippet = recent;
        const painted = paintIcon(recent, doc);
        chip.replaceChildren();
        if (painted.ok && painted.fragment.firstElementChild) {
          chip.append(painted.fragment.firstElementChild);
        } else {
          chip.textContent = "Recent";
        }
        presetScroll.append(chip);
      }
    }
    paintRecents(options.recent);
    function actionIcon(key, label, className) {
      const el = doc.createElement("button");
      el.type = "button";
      el.className = className;
      el.setAttribute("aria-label", label);
      el.setAttribute("data-pav-tip", label);
      const icon = iconNode(key, { icons: options.icons, documentRef: doc });
      if (icon) {
        icon.draggable = false;
        el.append(icon);
      }
      return el;
    }
    const acceptBtn = embed
      ? { disabled: true }
      : actionIcon("ui.check", "Accept", "pav-dialog-ok");
    const cancelBtn = embed
      ? null
      : actionIcon("ui.cancel", "Cancel", "pav-dialog-cancel");
    function noteDraft() {
      if (typeof options.onDraftChange === "function") {
        options.onDraftChange();
      }
    }
    function setAccept(disabled) {
      acceptBtn.disabled = Boolean(disabled);
      noteDraft();
    }
    function markEdited() {
      edited = true;
      noteDraft();
    }
    const spacer = doc.createElement("div");
    spacer.className = "pav-module-spacer";
    if (embed) {
      barPresets.append(presetDefault, presetScroll, spacer);
    } else {
      barPresets.append(presetDefault, presetScroll, spacer, acceptBtn, cancelBtn);
    }
    if (labelInput) {
      labelInput.addEventListener("input", noteDraft);
    }

    const barSource = doc.createElement("div");
    barSource.className = "button-bar pav-module-toolbar pav-icon-bar";
    barSource.setAttribute("role", "toolbar");
    barSource.setAttribute("aria-label", "Icon Format");
    const formatTitle = doc.createElement("span");
    formatTitle.className = "pav-module-title pav-icon-label";
    formatTitle.textContent = "Icon Format";
    barSource.append(formatTitle);
    const shelfButtons = new Map();
    for (const item of shelves) {
      const tab = button(doc, item.label, "pav-icon-mode");
      tab.dataset.shelf = item.id;
      tab.setAttribute("aria-pressed", item.id === shelf ? "true" : "false");
      shelfButtons.set(item.id, tab);
      barSource.append(tab);
    }

    const barTools = doc.createElement("div");
    barTools.className = "button-bar pav-module-toolbar pav-icon-bar pav-icon-toolsbar";
    barTools.setAttribute("role", "toolbar");
    barTools.setAttribute("aria-label", "Icon tools");

    const bars = doc.createElement("div");
    bars.className = "pav-icon-bars";
    bars.append(barCrumb, barPresets, barSource, barTools);
    const main = doc.createElement("div");
    main.className = "pav-icon-main";
    const work = doc.createElement("div");
    work.className = "pav-icon-work";
    const note = doc.createElement("p");
    note.className = "pav-icon-note";
    main.append(bars, work, note);
    layout.append(previewCol, main);
    dialog.append(layout);
    parent.append(dialog);

    let foundry = null;
    const pages = {};
    let grid = null;
    let syncLibrary = () => {};
    let syncSearchChrome = () => {};
    let armLibrary = () => {};
    let seedLibrary = () => {};
    let flagObserver = null;
    const menuObservers = [];
    let escapeClearsSearch = false;
    let cancelSearch = () => {};
    let dropChosen = () => {};

    function closePops() {
      for (const menu of dialog.querySelectorAll(".pav-icon-pop")) {
        menu.hidden = true;
      }
      for (const trigger of dialog.querySelectorAll("button.pav-icon-menu")) {
        trigger.setAttribute("aria-expanded", "false");
      }
    }

    function placePop(trigger, menu) {
      const rect = trigger.getBoundingClientRect();
      const z = slot.zoom || 1;
      menu.hidden = false;
      menu.style.left = `${rect.left / z}px`;
      menu.style.top = `${rect.bottom / z}px`;
      trigger.setAttribute("aria-expanded", "true");
    }

    function openPop(trigger, menu) {
      const wasClosed = menu.hidden;
      closePops();
      if (wasClosed) {
        placePop(trigger, menu);
      }
    }

    /* The select stays in the label so tests and refillStyles keep .value.
       The button is what you see. A label click on that button must not open
       the native list. */
    function attachMenu(select, caption) {
      select.hidden = true;
      select.tabIndex = -1;
      select.setAttribute("aria-hidden", "true");
      const trigger = doc.createElement("button");
      trigger.type = "button";
      trigger.className = "pav-icon-menu";
      trigger.setAttribute("aria-haspopup", "listbox");
      trigger.setAttribute("aria-expanded", "false");
      const name = doc.createElement("span");
      name.className = "pav-icon-menu-label";
      const caret = doc.createElement("span");
      caret.className = "pav-icon-caret";
      caret.setAttribute("aria-hidden", "true");
      trigger.append(name, caret);
      select.after(trigger);
      const menu = doc.createElement("div");
      menu.className = "pav-icon-pop pav-icon-choice-menu";
      menu.hidden = true;
      menu.setAttribute("role", "listbox");
      menu.setAttribute("aria-label", caption);
      dialog.append(menu);
      function paint() {
        const picked = [...select.options].find((option) => option.value === select.value) || select.options[0] || null;
        const text = picked && picked.textContent ? picked.textContent : "";
        name.textContent = text;
        trigger.setAttribute("aria-label", text ? `${caption}: ${text}` : caption);
        for (const row of menu.querySelectorAll(".pav-icon-flag")) {
          const on = row.dataset.value === select.value && select.value !== "";
          row.setAttribute("aria-pressed", on ? "true" : "false");
          row.setAttribute("aria-selected", on ? "true" : "false");
        }
      }
      function rebuild() {
        menu.replaceChildren();
        for (const option of select.options) {
          if (!option.textContent) {
            continue;
          }
          const row = doc.createElement("button");
          row.type = "button";
          row.className = "pav-icon-flag";
          row.dataset.value = option.value;
          row.setAttribute("role", "option");
          const mark = doc.createElement("span");
          mark.className = "pav-icon-flag-check";
          mark.setAttribute("aria-hidden", "true");
          const label = doc.createElement("span");
          label.className = "pav-icon-flag-label";
          label.textContent = option.textContent;
          row.append(mark, label);
          menu.append(row);
        }
        paint();
      }
      const observer = new MutationObserver(() => rebuild());
      observer.observe(select, { childList: true });
      menuObservers.push(() => observer.disconnect());
      rebuild();
      select.addEventListener("change", paint);
      trigger.addEventListener("click", (event) => {
        event.preventDefault();
        event.stopPropagation();
        openPop(trigger, menu);
      });
      menu.addEventListener("click", (event) => {
        const row = event.target instanceof Element ? event.target.closest(".pav-icon-flag") : null;
        if (!row) {
          return;
        }
        event.stopPropagation();
        if (select.value !== row.dataset.value) {
          select.value = row.dataset.value;
          select.dispatchEvent(new Event("input", { bubbles: true }));
          select.dispatchEvent(new Event("change", { bubbles: true }));
        }
        closePops();
      });
      return rebuild;
    }

    function activeHtml() {
      if (mode === "library") {
        if (pinned) {
          return pinned;
        }
        if (!Array.isArray(library.flags) && needsFoundry(library)) {
          return "";
        }
        return librarySnippet(library);
      }
      if (mode === "foundry") {
        return foundry ? foundry.value() : foundryText;
      }
      if (mode === "svg") {
        return svgHtml;
      }
      return pngHtml;
    }

    function labelValue() {
      if (!labelInput) {
        return undefined;
      }
      return labelInput.value;
    }

    function labelDirty() {
      if (!labelInput) {
        return false;
      }
      const next = cleanLabel(labelInput.value);
      const start = cleanLabel(startLabel);
      const shipped = cleanLabel(shippedLabel);
      const nextSaved = next === "" || next === shipped ? "" : next;
      const startSaved = start === "" || start === shipped ? "" : start;
      return nextSaved !== startSaved;
    }

    function isDirty() {
      return (edited && (Boolean(image.svg.source) || Boolean(pngBytes) || activeHtml() !== current))
        || labelDirty();
    }

    function paintSquare(html, live) {
      if (mode === "foundry" && !live) {
        return;
      }
      square.replaceChildren();
      chipDark.replaceChildren();
      chipLight.replaceChildren();
      const painted = paintIcon(html || "", doc);
      if (!html) {
        note.textContent = needsFoundry(library) && mode === "library" ? "Open in Custom" : "";
        setAccept(true);
        return;
      }
      if (!painted.ok || bytesOf(html) > maxBytes) {
        note.textContent = painted.ok ? "The icon is over the size limit." : removedText(painted.removed);
        setAccept(true);
        return;
      }
      note.textContent = "";
      setAccept(false);
      const node = painted.fragment.firstElementChild;
      if (node) {
        square.append(node);
        chipDark.append(node.cloneNode(true));
        chipLight.append(node.cloneNode(true));
      }
    }

    function toolsetOn(which) {
      if (which === "tone") {
        return shelf === "fa" || shelf === "other";
      }
      return which === shelf;
    }

    function ensurePage(id) {
      const pageId = id === "fa" || id === "other" ? "library" : id === "custom" ? "foundry" : id;
      if (pages[pageId]) {
        return;
      }
      let page = null;
      if (pageId === "library" && modes.includes("library")) {
        page = libraryPage();
      } else if (pageId === "foundry" && modes.includes("foundry")) {
        page = foundryPage();
      } else if ((pageId === "svg" || pageId === "png") && modes.includes(pageId)) {
        page = imagePage(pageId);
      }
      if (!page) {
        return;
      }
      pages[pageId] = page;
      work.append(page);
    }

    function showShelf(id) {
      const item = shelves.find((entry) => entry.id === id);
      if (!item) {
        return;
      }
      const previous = shelf;
      shelf = item.id;
      if (shelf !== "fa") {
        dropChosen();
      }
      closePops();
      mode = item.mode;
      ensurePage(shelf);
      formatCrumb.textContent = item.label;
      for (const [key, tab] of shelfButtons) {
        tab.setAttribute("aria-pressed", key === shelf ? "true" : "false");
      }
      for (const group of barTools.querySelectorAll(".pav-icon-toolset")) {
        group.hidden = !toolsetOn(group.dataset.toolset);
      }
      barTools.hidden = shelf === "png" || shelf === "svg";
      for (const [key, page] of Object.entries(pages)) {
        const on = key === "library"
          ? shelf === "fa" || shelf === "other"
          : key === "foundry"
            ? shelf === "custom"
            : key === shelf;
        page.hidden = !on;
      }
      const penMark = dialog.querySelector(".pav-icon-pen-cursor");
      if (penMark && shelf !== "png") {
        penMark.hidden = true;
      }
      if ((previous === "fa" || previous === "other") && previous !== shelf && grid) {
        grid.replaceChildren();
        if (note.textContent === "No icons match.") {
          note.textContent = "";
        }
      }
      syncLibrary();
      syncSearchChrome();
      if (mode !== "foundry") {
        paintSquare(activeHtml(), true);
      }
      if (previews[shelf]) {
        previews[shelf]();
      }
    }

    function resetPngView() {
      const png = image.png;
      png.tx = 0;
      png.ty = 0;
      png.scale = 1;
      png.rotate = 0;
      png.flipH = false;
      png.flipV = false;
      png.background = "none";
      png.mask = "square";
      png.originalId = "";
      if (pngFields.scale) {
        pngFields.scale.value = "1";
      }
      if (pngFields.scaleValue) {
        pngFields.scaleValue.value = "1";
      }
      if (pngFields.rotate) {
        pngFields.rotate.value = "0";
      }
      if (pngFields.rotateValue) {
        pngFields.rotateValue.value = "0";
      }
      if (pngFields.mask) {
        pngFields.mask.value = "square";
      }
      if (pngFields.background) {
        pngFields.background.value = "none";
      }
    }

    function pushPngUndo(before, label) {
      if (!before || !options.history || typeof options.history.push !== "function") {
        return;
      }
      const target = typeof options.title === "string" && options.title.trim() !== ""
        ? options.title.trim()
        : "this icon";
      void options.history.push({
        kind: "png",
        label: typeof label === "string" && label !== "" ? label : "Edit",
        iconKey: typeof options.key === "string" ? options.key : "",
        target,
        bytes: before,
      });
    }

    function swapPng(next) {
      const current = pngBytes ? pngBytes.slice() : null;
      pngBytes = next;
      pngBitmap = null;
      pngSurface = null;
      markEdited();
      if (previews.png) {
        previews.png();
      }
      return current;
    }

    function pngSameIcon(entry) {
      const key = typeof options.key === "string" ? options.key : "";
      if (key !== "") {
        return key === (entry && entry.iconKey || "");
      }
      const title = typeof options.title === "string" ? options.title : "";
      return title !== "" && title === (entry && entry.target || "");
    }

    function pngReason(entry, verb) {
      const name = entry && entry.target ? entry.target : "that icon";
      if (!dialog.isConnected || !pngSameIcon(entry)) {
        return `Open ${name} to ${verb}`;
      }
      if (mode !== "png") {
        return `Open the PNG editor to ${verb}`;
      }
      return "";
    }

    if (options.history && typeof options.history.register === "function") {
      unregisterPng = options.history.register("png", {
        blocking() {
          return pngPainting;
        },
        reason: pngReason,
        current() {
          return pngBytes ? pngBytes.slice() : null;
        },
        restore(bytes) {
          swapPng(bytes);
        },
      });
    }

    dialog.addEventListener("keydown", (event) => {
      if (!options.history || event.defaultPrevented || event.isComposing) {
        return;
      }
      if (event.altKey || event.metaKey || !event.ctrlKey) {
        return;
      }
      if (event.key !== "z" && event.key !== "Z") {
        return;
      }
      const el = doc.activeElement;
      if (el instanceof Element) {
        if (el.closest("input, textarea, select")) {
          return;
        }
        const editable = el.closest("[contenteditable]");
        if (editable instanceof Element && editable.getAttribute("contenteditable") !== "false") {
          return;
        }
      }
      event.preventDefault();
      if (event.shiftKey) {
        void options.history.redo();
      } else {
        void options.history.undo();
      }
    });

    function isPng(bytes) {
      return Boolean(bytes && bytes.length >= 8
        && bytes[0] === 0x89 && bytes[1] === 0x50 && bytes[2] === 0x4e && bytes[3] === 0x47);
    }

    /* A recent chip is only the asset id. The bytes say whether it is a PNG,
       and the canvas has nothing to draw until those bytes are here. */
    async function revealPng(html, id) {
      const ticket = assetLoad + 1;
      assetLoad = ticket;
      if (typeof options.readAsset !== "function") {
        note.textContent = "Could not load that icon.";
        setAccept(true);
        return;
      }
      let bytes;
      try {
        bytes = await options.readAsset(id);
      } catch (err) {
        if (ticket !== assetLoad) {
          return;
        }
        note.textContent = err instanceof Error ? err.message : "Could not load that icon.";
        setAccept(true);
        return;
      }
      if (ticket !== assetLoad) {
        return;
      }
      if (!isPng(bytes)) {
        applySnippet(html);
        return;
      }
      pngBytes = bytes;
      pngBitmap = null;
      pngSurface = null;
      pngHtml = html;
      resetPngView();
      if (shelves.some((item) => item.id === "png")) {
        showShelf("png");
      } else if (previews.png) {
        previews.png();
      }
    }

    function applySnippet(html) {
      markEdited();
      foundryText = html;
      if (foundry) {
        foundry.set(html);
      }
      const kind = assetId(html) && typeof options.kindFor === "function" ? options.kindFor(html) : options.assetKind;
      const next = shelfFor(html, kind);
      if (next === "svg") {
        svgHtml = html;
        pinned = "";
      } else if (next === "png") {
        pngHtml = html;
        pinned = "";
      } else {
        pinned = html;
        library.system = String(html).includes("pav-system:mark") ? "mark" : "";
      }
      if (shelves.some((item) => item.id === next)) {
        showShelf(next);
      }
      paintSquare(html, true);
    }

    function loadSnippet(html) {
      dropChosen();
      markEdited();
      const id = assetId(html);
      const kind = id && typeof options.kindFor === "function" ? String(options.kindFor(html) || "") : "";
      if (id && kind !== "svg") {
        pngHtml = html;
        pinned = "";
        foundryText = html;
        if (foundry) {
          foundry.set(html);
        }
        if (kind === "png-render" || kind === "png-original" || kind === "image/png") {
          if (shelves.some((item) => item.id === "png")) {
            showShelf("png");
          }
        }
        void revealPng(html, id);
        return;
      }
      applySnippet(html);
    }

    function libraryPage() {
      const menuSync = [];
      function syncMenus() {
        for (const rebuild of menuSync) {
          rebuild();
        }
      }
      const page = doc.createElement("div");
      page.className = "pav-icon-page";
      const libs = (options.libraries || []).filter((item) => item && item.enabled);
      const others = libs.filter((item) => item.id !== "fontawesome");
      const libSelect = selectOf(
        doc,
        others.map((item) => ({ id: item.id, label: item.name || item.id })),
        (others[0] && others[0].id) || "",
      );
      const familyRows = faFamilyList();
      const family = selectOf(doc, familyRows, "");
      const style = doc.createElement("select");
      const materialFace = selectOf(doc, [
        { id: "sharp", label: "Sharp" },
        { id: "outlined", label: "Outlined" },
        { id: "rounded", label: "Rounded" },
      ], library.materialStyle);
      const familyField = fieldLabel(doc, "Family", family);
      const styleField = fieldLabel(doc, "Style", style);
      const materialField = fieldLabel(doc, "Material style", materialFace);
      function stylesFor(familyId) {
        const row = familyRows.find((item) => item.id === familyId);
        return row ? row.styles : [];
      }
      function refillStyles() {
        const styles = stylesFor(family.value);
        const hide = styles.length === 0;
        styleField.hidden = hide;
        const previous = style.value || library.style;
        style.replaceChildren();
        const items = hide ? [{ id: "", label: "" }] : styles;
        for (const item of items) {
          const option = doc.createElement("option");
          option.value = item.id;
          option.textContent = item.label;
          style.append(option);
        }
        const keep = items.some((item) => item.id === previous);
        style.value = keep ? previous : items[0].id;
        syncMenus();
      }
      if (!familyRows.some((item) => item.id === library.family) && familyRows[0]) {
        library.family = familyRows[0].id;
      }
      family.value = library.family;
      refillStyles();
      library.style = style.value;
      const searchCtl = createSearch({
        label: "Search Font Awesome",
        placeholder: "Search Font Awesome",
        history: false,
        live: true,
        runOnLive: false,
        debounce: 0,
        onInput() {
          scheduleSearch(500);
        },
      }, doc);
      const search = searchCtl.field;
      const searchSpacer = doc.createElement("span");
      searchSpacer.className = "pav-module-spacer";
      const helpBtn = doc.createElement("button");
      helpBtn.type = "button";
      helpBtn.className = "help-jump";
      helpBtn.dataset.helpPage = "settings";
      helpBtn.dataset.helpSection = "fontawesome";
      helpBtn.dataset.wizardHelp = "true";
      helpBtn.dataset.shelfOn = "true";
      helpBtn.setAttribute("aria-label", "Help for Font Awesome");
      const helpIcon = iconNode("nav.help", {
        icons: options.icons,
        themeHtml: typeof options.helpThemeHtml === "string" ? options.helpThemeHtml : "",
        documentRef: doc,
      });
      if (helpIcon) {
        helpIcon.draggable = false;
        helpBtn.append(helpIcon);
      }
      helpBtn.addEventListener("click", (event) => {
        if (typeof options.onHelp !== "function") {
          return;
        }
        event.stopPropagation();
        options.onHelp();
      });
      grid = doc.createElement("div");
      grid.className = "pav-icon-grid";
      slot.grid = grid;
      grid.style.setProperty("--pav-icon-hit-size", hitSize(slot.resultZoom));
      let resultsShelf = "";
      let resultRows = [];
      const color = doc.createElement("input");
      color.type = "text";
      color.placeholder = "#800000";
      color.setAttribute("aria-label", "Color");
      if (library.color) {
        color.value = library.color;
      }
      void mountColoris(color, options.swatches);
      const flagsBtn = button(doc, "", "pav-icon-tool pav-icon-menu");
      flagsBtn.setAttribute("aria-haspopup", "true");
      flagsBtn.setAttribute("aria-expanded", "false");
      flagsBtn.setAttribute("aria-label", "Flags");
      const flagsLabel = doc.createElement("span");
      flagsLabel.className = "pav-icon-menu-label";
      flagsLabel.textContent = "Flags";
      const flagsCaret = doc.createElement("span");
      flagsCaret.className = "pav-icon-caret";
      flagsCaret.setAttribute("aria-hidden", "true");
      flagsBtn.append(flagsLabel, flagsCaret);
      const clearFlags = actionIcon("ui.cancel", "Clear flags", "pav-icon-flag-clear");
      clearFlags.hidden = true;
      const flagsWrap = doc.createElement("div");
      flagsWrap.className = "pav-icon-flags";
      flagsWrap.append(flagsBtn, clearFlags);
      const flagMenu = doc.createElement("div");
      flagMenu.className = "pav-icon-pop pav-icon-flag-menu";
      flagMenu.hidden = true;
      for (const group of FA_FLAG_GROUPS) {
        const section = doc.createElement("div");
        section.className = "pav-icon-flag-section";
        section.setAttribute("role", "group");
        section.setAttribute("aria-label", group.label);
        const heading = doc.createElement("div");
        heading.className = "pav-icon-flag-heading";
        heading.setAttribute("aria-hidden", "true");
        heading.textContent = group.label;
        section.append(heading);
        for (const item of group.items) {
          const choice = button(doc, "", "pav-icon-flag");
          choice.dataset.flag = item.id;
          choice.dataset.exclusive = group.exclusive ? "true" : "false";
          choice.setAttribute("aria-pressed", "false");
          const mark = doc.createElement("span");
          mark.className = "pav-icon-flag-check";
          mark.setAttribute("aria-hidden", "true");
          const name = doc.createElement("span");
          name.className = "pav-icon-flag-label";
          name.textContent = item.label;
          choice.append(mark, name);
          section.append(choice);
        }
        flagMenu.append(section);
      }
      dialog.append(flagMenu);
      const openedBox = flagBoxPx(options.flagBox);
      if (openedBox) {
        flagMenu.style.width = `${openedBox.width}px`;
        flagMenu.style.height = `${openedBox.height}px`;
      }
      let flagBoxWidth = 0;
      let flagBoxHeight = 0;
      let flagBoxSeen = false;
      if (typeof ResizeObserver === "function") {
        flagObserver = new ResizeObserver(() => {
          if (flagMenu.hidden) {
            return;
          }
          const width = Math.round(flagMenu.offsetWidth);
          const height = Math.round(flagMenu.offsetHeight);
          if (width < 160 || height < 120) {
            return;
          }
          if (!flagBoxSeen) {
            flagBoxSeen = true;
            flagBoxWidth = width;
            flagBoxHeight = height;
            return;
          }
          if (width === flagBoxWidth && height === flagBoxHeight) {
            return;
          }
          flagBoxWidth = width;
          flagBoxHeight = height;
          if (typeof options.onFlagBox === "function") {
            options.onFlagBox({ width, height });
          }
        });
        flagObserver.observe(flagMenu);
      }
      function paintFlags() {
        const on = new Set(library.flags);
        const count = library.flags.length;
        flagsLabel.textContent = count > 0 ? `Flags (${count})` : "Flags";
        clearFlags.hidden = count === 0;
        for (const choice of flagMenu.querySelectorAll(".pav-icon-flag")) {
          choice.setAttribute("aria-pressed", on.has(choice.dataset.flag) ? "true" : "false");
        }
      }
      flagsBtn.addEventListener("click", (event) => {
        event.stopPropagation();
        openPop(flagsBtn, flagMenu);
      });
      flagMenu.addEventListener("click", (event) => {
        const choice = event.target instanceof Element ? event.target.closest(".pav-icon-flag") : null;
        if (!choice) {
          return;
        }
        event.stopPropagation();
        const cls = choice.dataset.flag;
        const flags = new Set(library.flags);
        if (flags.has(cls)) {
          flags.delete(cls);
        } else {
          if (choice.dataset.exclusive === "true") {
            for (const other of choice.parentElement.querySelectorAll(".pav-icon-flag")) {
              flags.delete(other.dataset.flag);
            }
          }
          flags.add(cls);
        }
        library.flags = FA_FLAG_GROUPS.flatMap((group) => group.items.map((item) => item.id)).filter((id) => flags.has(id));
        paintFlags();
        onField();
      });
      paintFlags();
      const foundryBtn = button(doc, "Open in Custom", "pav-icon-tool");
      foundryBtn.hidden = true;
      function markHits() {
        for (const hit of grid.querySelectorAll(".pav-icon-hit")) {
          const on = hit.dataset.name === library.name && !library.system && resultsShelf === shelf;
          hit.setAttribute("aria-pressed", on ? "true" : "false");
        }
      }
      function noHitNote() {
        const fa = globalThis.FontAwesome;
        if (library.libraryId === "fontawesome" && fa && typeof fa.findIconDefinition === "function" && faCatalog().source === "kit") {
          return "No icons in the loaded kit match.";
        }
        return "No icons in this family and style match.";
      }
      function chooseHit(row, hit) {
        const placeFamily = hit.dataset.family || "";
        const placeStyle = hit.dataset.style || "";
        if (placeFamily && placeFamily !== family.value) {
          family.value = placeFamily;
          refillStyles();
        }
        if (placeStyle && [...style.options].some((opt) => opt.value === placeStyle)) {
          style.value = placeStyle;
        }
        syncMenus();
        library.system = "";
        library.name = row.name;
        refresh();
      }
      let hitPaint = 0;
      function hitEntries(rows) {
        const entries = [];
        for (const row of rows) {
          if (entries.length >= 80) {
            break;
          }
          if (!row || typeof row.name !== "string" || row.name === "") {
            continue;
          }
          let drawFamily = library.family;
          let drawStyle = library.style;
          if (library.libraryId === "fontawesome") {
            if (row.family === "brands") {
              drawFamily = "brands";
              drawStyle = "";
            } else {
              const place = faIconPlace(library.family, library.style, row.name);
              if (place) {
                drawFamily = place.family;
                drawStyle = place.style;
              } else if (row.keep) {
                drawFamily = library.family;
                drawStyle = library.style;
              } else {
                continue;
              }
            }
          }
          const label = row.label || row.name;
          entries.push({
            row,
            drawFamily,
            drawStyle,
            label,
            snippet: librarySnippet({
              ...library,
              family: drawFamily,
              style: drawStyle,
              system: "",
              name: row.name,
            }),
          });
        }
        return entries;
      }
      function hitNode(snippet) {
        const node = glyphClone(snippet, doc);
        if (node) {
          node.classList.remove("icon", "fa-fw");
        }
        return node;
      }
      function appendHit(entry) {
        const hit = button(doc, "", "pav-icon-hit");
        hit.dataset.name = entry.row.name;
        if (library.libraryId === "fontawesome") {
          hit.dataset.family = entry.drawFamily;
          hit.dataset.style = entry.drawStyle;
        }
        hit.setAttribute("aria-label", entry.label);
        hit.setAttribute("data-pav-tip", entry.label);
        const node = hitNode(entry.snippet);
        if (node) {
          hit.append(node);
        }
        const caption = doc.createElement("span");
        caption.className = "pav-icon-hit-name";
        caption.textContent = entry.label;
        hit.append(caption);
        hit.addEventListener("click", () => chooseHit(entry.row, hit));
        if (!embed) {
          hit.addEventListener("dblclick", () => {
            chooseHit(entry.row, hit);
            accept();
          });
        }
        grid.append(hit);
      }
      /* No kit: the batch is cached before this returns, so a style change
         still shows the new <i> on this turn. A kit converts that batch once,
         off the grid, and a later paint drops a stale batch. */
      function paintHits(rows) {
        const entries = hitEntries(rows);
        const ticket = ++hitPaint;
        const snippets = entries.map((entry) => entry.snippet);
        if (!hasGlyphKit(doc)) {
          warmGlyphs(snippets, doc);
          if (ticket !== hitPaint) {
            return entries.length;
          }
          grid.replaceChildren();
          for (const entry of entries) {
            appendHit(entry);
          }
          markHits();
          return entries.length;
        }
        grid.replaceChildren();
        warmGlyphs(snippets, doc).then(() => {
          if (ticket !== hitPaint) {
            return;
          }
          grid.replaceChildren();
          for (const entry of entries) {
            appendHit(entry);
          }
          markHits();
        });
        return entries.length;
      }
      syncLibrary = () => {
        if (shelf === "fa") {
          library.libraryId = "fontawesome";
        } else if (shelf === "other") {
          library.libraryId = libSelect.value;
        }
        library.family = family.value;
        library.style = style.value;
        library.materialStyle = materialFace.value;
        library.color = color.value.trim();
        materialField.hidden = !(shelf === "other" && library.libraryId === "material");
        foundryBtn.hidden = shelf !== "fa" || !needsFoundry(library);
        if (resultsShelf === shelf && resultRows.length) {
          const shown = paintHits(resultRows);
          if (!shown) {
            note.textContent = noHitNote();
          } else if (note.textContent === "No icons in this family and style match." || note.textContent === "No icons in the loaded kit match.") {
            note.textContent = "";
          }
        } else {
          markHits();
        }
        syncSearchChrome();
      };
      const refresh = () => {
        markEdited();
        pinned = "";
        syncLibrary();
        paintSquare(activeHtml(), true);
      };
      const onField = () => {
        library.system = "";
        refresh();
      };
      clearFlags.addEventListener("click", (event) => {
        event.stopPropagation();
        event.preventDefault();
        if (!library.flags.length) {
          return;
        }
        library.flags = [];
        paintFlags();
        onField();
      });
      family.addEventListener("change", () => {
        refillStyles();
      });
      for (const control of [libSelect, family, style, materialFace, color]) {
        control.addEventListener("input", onField);
        control.addEventListener("change", onField);
      }
      let searchGen = 0;
      let searchTimer = 0;
      let searchBusy = false;
      let searchWait = false;
      let searchClosed = false;
      let reseed = false;
      let chosenTimer = 0;
      let chosenGen = 0;
      dropChosen = () => {
        chosenGen += 1;
        if (chosenTimer) {
          clearTimeout(chosenTimer);
          chosenTimer = 0;
        }
      };
      cancelSearch = () => {
        searchClosed = true;
        dropChosen();
        if (searchTimer) {
          clearTimeout(searchTimer);
          searchTimer = 0;
        }
        searchGen += 1;
      };
      /* A row change drops the in-flight query without closing search.
         The empty field must not start a catalog dump. */
      function dropSearch() {
        dropChosen();
        if (searchTimer) {
          clearTimeout(searchTimer);
          searchTimer = 0;
        }
        searchGen += 1;
        searchWait = false;
        if (searchBusy) {
          reseed = true;
        }
      }
      function finishSearch() {
        searchBusy = false;
        if (reseed) {
          reseed = false;
          searchWait = false;
          queueChosen();
          return;
        }
        if (!searchClosed && searchWait) {
          searchWait = false;
          scheduleSearch(500);
        }
      }
      function scheduleSearch(delay) {
        dropChosen();
        if (searchClosed) {
          return;
        }
        if (searchBusy) {
          searchWait = true;
          return;
        }
        if (searchTimer) {
          clearTimeout(searchTimer);
        }
        searchTimer = setTimeout(() => {
          searchTimer = 0;
          void runSearch();
        }, delay);
      }
      search.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
          event.preventDefault();
          scheduleSearch(0);
        }
      });
      async function runSearch() {
        if (typeof options.search !== "function") {
          return;
        }
        if (shelf === "other" && !libSelect.value) {
          note.textContent = "Turn on a library under Settings → Libraries.";
          return;
        }
        if (searchBusy) {
          searchWait = true;
          return;
        }
        searchBusy = true;
        const gen = ++searchGen;
        try {
          syncLibrary();
          note.textContent = "Searching.";
          library.query = search.value;
          let rows = [];
          try {
            const payload = await options.search({ id: library.libraryId, query: library.query, limit: 200 });
            if (gen !== searchGen) {
              return;
            }
            rows = Array.isArray(payload) ? payload : (payload && payload.icons) || [];
          } catch (err) {
            if (gen !== searchGen) {
              return;
            }
            note.textContent = err instanceof Error ? err.message : "Search failed.";
            return;
          }
          if (library.libraryId === "fontawesome") {
            const have = new Set(rows.map((row) => row && row.name).filter(Boolean));
            for (const name of faKitNames(library.query)) {
              if (!have.has(name)) {
                rows.push({ name, label: name });
                have.add(name);
              }
            }
          }
          if (gen !== searchGen) {
            return;
          }
          resultsShelf = shelf;
          if (!rows.length) {
            resultRows = [];
            grid.replaceChildren();
            note.textContent = "No icons match.";
            return;
          }
          resultRows = rows;
          const shown = paintHits(rows);
          note.textContent = shown ? "" : noHitNote();
        } finally {
          finishSearch();
        }
      }
      /* The icon already set is one result, so its name is visible before a
         query. The field stays empty, and painting it is not an edit. A search
         for that name then keeps only that row, so the catalog label replaces
         the one built from the class. */
      function chosenSeed() {
        return {
          name: library.name,
          label: faWords(library.name),
          family: library.family === "brands" ? "brands" : "",
          keep: true,
        };
      }
      if (faOpened && shelf === "fa" && library.name) {
        resultsShelf = "fa";
        resultRows = [chosenSeed()];
      }
      function queueChosen() {
        if (!faOpened || shelf !== "fa" || typeof options.search !== "function" || !library.name) {
          return;
        }
        chosenTimer = setTimeout(() => {
          chosenTimer = 0;
          void lookupChosen();
        }, 0);
      }
      async function lookupChosen() {
        if (searchClosed || searchBusy || !faOpened || shelf !== "fa" || search.value.trim() !== "") {
          return;
        }
        const wanted = library.name;
        const ticket = chosenGen;
        const gen = ++searchGen;
        searchBusy = true;
        try {
          let rows = [];
          try {
            const payload = await options.search({ id: "fontawesome", query: wanted, limit: 200 });
            if (searchClosed || ticket !== chosenGen || gen !== searchGen || shelf !== "fa" || search.value.trim() !== "" || library.name !== wanted) {
              return;
            }
            rows = Array.isArray(payload) ? payload : (payload && payload.icons) || [];
          } catch {
            return;
          }
          if (searchClosed || ticket !== chosenGen || gen !== searchGen || shelf !== "fa" || search.value.trim() !== "" || library.name !== wanted) {
            return;
          }
          const exact = rows.filter((row) => row && row.name === wanted);
          const pick = exact.find((row) => row.family === library.family) || exact[0];
          if (!pick) {
            return;
          }
          resultsShelf = "fa";
          resultRows = [{
            name: pick.name,
            label: pick.label || faWords(pick.name),
            family: pick.family || (library.family === "brands" ? "brands" : ""),
            keep: true,
          }];
          if (shelf === "fa" && search.value.trim() === "") {
            const shown = paintHits(resultRows);
            if (shown) {
              note.textContent = "";
            }
          }
        } finally {
          finishSearch();
        }
      }
      armLibrary = () => {
        dropSearch();
        resultRows = [];
        resultsShelf = "";
        hitPaint += 1;
        grid.replaceChildren();
        search.value = "";
        if (familyRows.some((item) => item.id === library.family)) {
          family.value = library.family;
        }
        style.value = "";
        refillStyles();
        color.value = library.color || "";
        paintFlags();
        syncMenus();
      };
      seedLibrary = () => {
        if (!faOpened || shelf !== "fa" || !library.name) {
          return;
        }
        resultsShelf = "fa";
        resultRows = [chosenSeed()];
        paintHits(resultRows);
        if (!searchBusy) {
          queueChosen();
        }
      };
      queueChosen();
      let resultRemainder = 0;
      grid.addEventListener("wheel", (event) => {
        if (!event.ctrlKey) {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        const steps = notchesFrom(event, () => resultRemainder, (value) => {
          resultRemainder = value;
        });
        if (!steps) {
          return;
        }
        const toward = typeof options.toward === "function" && options.toward();
        const next = pickerZoomAfter(slot.resultZoom, steps, toward);
        if (next !== slot.resultZoom) {
          slot.resultZoom = next;
          grid.style.setProperty("--pav-icon-hit-size", hitSize(next));
          if (typeof options.onResultZoom === "function") {
            options.onResultZoom(next);
          }
        }
        zoomStatus("Icon results", next);
      }, { passive: false });
      foundryBtn.addEventListener("click", () => {
        markEdited();
        const nested = foundryFromLibrary(library);
        foundryText = nested;
        if (foundry) {
          foundry.set(nested);
        }
        showShelf("custom");
        paintSquare(nested, true);
      });
      function addToolset(id, ...nodes) {
        const group = doc.createElement("div");
        group.className = "pav-icon-toolset";
        group.dataset.toolset = id;
        group.append(...nodes);
        barTools.append(group);
      }
      const libraryField = fieldLabel(doc, "Library", libSelect);
      menuSync.push(attachMenu(family, "Family"), attachMenu(style, "Style"), attachMenu(libSelect, "Library"), attachMenu(materialFace, "Material style"));
      addToolset("fa", familyField, styleField, flagsWrap, foundryBtn);
      addToolset("other", libraryField, materialField);
      addToolset("tone", fieldLabel(doc, "Color", color));
      barSource.append(searchSpacer, searchCtl.root, helpBtn);
      syncSearchChrome = () => {
        const libraryOn = shelf === "fa" || shelf === "other";
        searchSpacer.hidden = !libraryOn;
        searchCtl.root.hidden = !libraryOn;
        const picked = libSelect.options[libSelect.selectedIndex];
        const prompt = shelf === "fa"
          ? "Search Font Awesome"
          : (picked && picked.textContent ? `Search ${picked.textContent}` : "Search icons");
        search.placeholder = prompt;
        search.setAttribute("aria-label", prompt);
        helpBtn.dataset.shelfOn = libraryOn ? "true" : "false";
        helpBtn.hidden = !libraryOn || options.showHelp === false;
      };
      page.append(grid);
      return page;
    }

    function foundryPage() {
      const page = doc.createElement("div");
      page.className = "pav-icon-page";
      const tools = doc.createElement("div");
      tools.className = "pav-icon-toolset";
      tools.dataset.toolset = "custom";
      const host = doc.createElement("div");
      host.className = "pav-icon-editor";
      const preview = button(doc, "Preview", "pav-icon-tool");
      preview.addEventListener("click", () => {
        markEdited();
        foundryText = foundry ? foundry.value() : foundryText;
        paintSquare(foundryText, true);
      });
      const actions = [
        ["Layers", () => edit((text, range) => wrapRange(text, range[0], range[1], '<span class="fa-layers">', "</span>"))],
        ["Stack", () => edit((text, range) => wrapRange(text, range[0], range[1], '<span class="fa-stack">', "</span>"))],
        ["Flip H", () => edit((text, _range, cursor) => addClassAt(text, cursor, "fa-flip-horizontal"))],
        ["Flip V", () => edit((text, _range, cursor) => addClassAt(text, cursor, "fa-flip-vertical"))],
        ["Rotate", () => edit((text, _range, cursor) => addClassAt(text, cursor, "fa-rotate-90"))],
        ["Spin", () => edit((text, _range, cursor) => addClassAt(text, cursor, "fa-spin"))],
      ];
      for (const [label, fn] of actions) {
        const tool = button(doc, label, "pav-icon-tool");
        tool.addEventListener("click", fn);
        tools.append(tool);
      }
      tools.append(preview);
      barTools.append(tools);
      page.append(host);
      mountFoundry(host, foundryText, (value) => {
        markEdited();
        foundryText = value;
      }).then((editor) => {
        foundry = editor;
      });
      function edit(fn) {
        if (!foundry) {
          return;
        }
        const text = foundry.value();
        const next = fn(text, foundry.range(), foundry.cursor());
        foundry.set(next);
        foundryText = next;
        markEdited();
      }
      return page;
    }

    function imagePage(kind) {
      const page = doc.createElement("div");
      page.className = "pav-icon-page pav-icon-bench";
      const stage = doc.createElement("div");
      stage.className = "pav-icon-canvas";
      stage.setAttribute("aria-label", kind === "svg" ? "SVG canvas" : "PNG canvas");
      const vector = doc.createElement("div");
      vector.className = "pav-icon-vector";
      const bitmap = doc.createElement("canvas");
      bitmap.className = "pav-icon-bitmap";
      bitmap.width = PNG_RENDER;
      bitmap.height = PNG_RENDER;
      stage.append(kind === "svg" ? vector : bitmap);
      const tools = doc.createElement("div");
      tools.className = "pav-icon-bench-tools";
      const mask = selectOf(doc, [
        { id: "square", label: "Square" },
        { id: "round", label: "Round" },
        { id: "rounded", label: "Rounded" },
      ], "square");
      mask.setAttribute("aria-label", "Mask");
      const background = doc.createElement("input");
      background.type = "text";
      background.placeholder = "None";
      background.setAttribute("aria-label", "Background");
      const color = doc.createElement("input");
      color.type = "text";
      color.placeholder = "currentColor";
      color.setAttribute("aria-label", "Icon color");
      const tolerance = doc.createElement("input");
      tolerance.type = "number";
      tolerance.min = "0";
      tolerance.max = "100";
      tolerance.step = "1";
      tolerance.value = "0";
      tolerance.setAttribute("aria-label", "Tolerance");
      const load = button(doc, "Load", "pav-icon-tool");
      const save = button(doc, "Save", "pav-icon-tool");
      const editorZoom = doc.createElement("input");
      editorZoom.type = "range";
      editorZoom.min = "100";
      editorZoom.max = "300";
      editorZoom.step = "5";
      editorZoom.value = String(Math.round(slot.editorZoom * 100));
      editorZoom.setAttribute("aria-label", "Zoom");
      editorZoom.dataset.editorZoom = "";
      const editorZoomBox = doc.createElement("input");
      editorZoomBox.type = "number";
      editorZoomBox.min = "100";
      editorZoomBox.max = "300";
      editorZoomBox.step = "5";
      editorZoomBox.value = editorZoom.value;
      editorZoomBox.setAttribute("aria-label", "Zoom percent");
      editorZoomBox.dataset.editorZoom = "";
      const scale = doc.createElement("input");
      scale.type = "range";
      scale.min = "0.2";
      scale.max = "4";
      scale.step = "0.01";
      scale.value = "1";
      scale.setAttribute("aria-label", "Scale");
      const scaleBox = doc.createElement("input");
      scaleBox.type = "number";
      scaleBox.min = "0.2";
      scaleBox.max = "4";
      scaleBox.step = "0.01";
      scaleBox.value = "1";
      scaleBox.setAttribute("aria-label", "Scale value");
      const rotate = doc.createElement("input");
      rotate.type = "range";
      rotate.min = "0";
      rotate.max = "360";
      rotate.step = "0.1";
      rotate.value = "0";
      rotate.setAttribute("aria-label", "Rotate");
      const rotateBox = doc.createElement("input");
      rotateBox.type = "number";
      rotateBox.min = "0";
      rotateBox.max = "360";
      rotateBox.step = "0.1";
      rotateBox.value = "0";
      rotateBox.setAttribute("aria-label", "Rotate degrees");
      const flipH = button(doc, "Flip H", "pav-icon-tool");
      const flipV = button(doc, "Flip V", "pav-icon-tool");
      const turn = button(doc, "Rotate 90", "pav-icon-tool");
      const pen = button(doc, "Pen", "pav-icon-tool");
      const lineTool = button(doc, "Line", "pav-icon-tool");
      const erase = button(doc, "Erase", "pav-icon-tool");
      const fill = button(doc, "Fill", "pav-icon-tool");
      const penColor = doc.createElement("input");
      penColor.type = "text";
      penColor.value = "#000000";
      penColor.setAttribute("aria-label", "Pen color");
      const size = doc.createElement("input");
      size.type = "range";
      size.min = "1";
      size.max = "64";
      size.step = "1";
      size.value = "8";
      size.setAttribute("aria-label", "Point size");
      const sizeBox = doc.createElement("input");
      sizeBox.type = "number";
      sizeBox.min = "1";
      sizeBox.max = "64";
      sizeBox.step = "1";
      sizeBox.value = "8";
      sizeBox.setAttribute("aria-label", "Point size");
      const fillColor = doc.createElement("input");
      fillColor.type = "text";
      fillColor.value = "#000000";
      fillColor.setAttribute("aria-label", "Fill color");
      let paintTool = "";
      const paintButtons = [
        ["pen", pen],
        ["line", lineTool],
        ["fill", fill],
        ["erase", erase],
      ];
      function showPaintFields() {
        if (kind !== "png") {
          return;
        }
        const drawing = paintTool === "pen" || paintTool === "line";
        penSection.hidden = !drawing;
        sizeSection.hidden = !drawing;
        fillSection.hidden = paintTool !== "fill";
        toleranceSection.hidden = paintTool !== "fill" && paintTool !== "erase";
        const sizeName = paintTool === "line" ? "Line width" : "Point size";
        size.setAttribute("aria-label", sizeName);
        sizeBox.setAttribute("aria-label", sizeName);
      }
      let penPointer = null;
      let penCursor = null;
      if (kind === "png") {
        penCursor = doc.createElement("div");
        penCursor.className = "pav-icon-pen-cursor";
        penCursor.setAttribute("aria-hidden", "true");
        penCursor.hidden = true;
        dialog.append(penCursor);
      }
      function setPaintTool(next) {
        paintTool = paintTool === next ? "" : next;
        for (const [name, node] of paintButtons) {
          const on = paintTool === name;
          node.setAttribute("aria-pressed", on ? "true" : "false");
          stage.classList.toggle(`is-${name}`, on);
        }
        showPaintFields();
        syncPenCursor();
      }
      let penSection = null;
      let sizeSection = null;
      let fillSection = null;
      let toleranceSection = null;
      const transform = image[kind];
      let scaleRemainder = 0;
      let drag = null;
      function paintMask() {
        const next = iconMask(transform.mask);
        stage.classList.toggle("is-round", next === "round");
        stage.classList.toggle("is-rounded", next === "rounded");
      }
      function finiteScale(raw) {
        const text = String(raw).trim();
        if (!/^\d+(?:\.\d+)?$/.test(text)) {
          return null;
        }
        const n = Number(text);
        if (!Number.isFinite(n)) {
          return null;
        }
        return Math.round(Math.min(4, Math.max(0.2, n)) * 100) / 100;
      }
      function finiteRotate(raw) {
        const text = String(raw).trim();
        if (!/^\d+(?:\.\d+)?$/.test(text)) {
          return null;
        }
        const n = Number(text);
        if (!Number.isFinite(n)) {
          return null;
        }
        const rounded = Math.round(n * 10) / 10;
        if (rounded <= 360) {
          return rounded;
        }
        return Math.round((rounded % 360) * 10) / 10;
      }
      function showScale(value) {
        const text = String(value);
        scale.value = text;
        scaleBox.value = text;
        transform.scale = value;
        syncPenCursor();
      }
      function showRotate(value) {
        const text = String(value);
        rotate.value = text;
        rotateBox.value = text;
        transform.rotate = value;
      }
      function readScale(raw, fromBox) {
        const next = finiteScale(raw);
        if (next === null) {
          return;
        }
        markEdited();
        transform.scale = next;
        scale.value = String(next);
        if (!fromBox) {
          scaleBox.value = String(next);
        }
        syncPenCursor();
        preview();
      }
      function readRotate(raw, fromBox) {
        const next = finiteRotate(raw);
        if (next === null) {
          return;
        }
        markEdited();
        transform.rotate = next;
        rotate.value = String(next);
        if (!fromBox) {
          rotateBox.value = String(next);
        }
        preview();
      }
      function preview() {
        paintMask();
        if (kind === "svg") {
          previewSvg();
          return;
        }
        void previewPng();
      }
      function previewSvg() {
        if (!image.svg.source) {
          vector.replaceChildren();
          return;
        }
        const baked = bakeSvg(image.svg.source, { ...image.svg, crop: true }, doc);
        if (!baked.ok) {
          note.textContent = removedText(baked.removed);
          setAccept(true);
          vector.replaceChildren();
          return;
        }
        const painted = paintIcon(baked.svg, doc);
        vector.replaceChildren();
        if (!painted.ok) {
          note.textContent = removedText(painted.removed);
          setAccept(true);
          return;
        }
        const node = painted.fragment.firstElementChild;
        if (node) {
          vector.append(node);
        }
        paintSquare(baked.svg, true);
      }
      async function ensureSurface() {
        if (pngSurface || !pngBytes || typeof createImageBitmap !== "function") {
          return pngSurface;
        }
        const bitmap = await createImageBitmap(new Blob([pngBytes], { type: "image/png" }));
        const surface = doc.createElement("canvas");
        surface.width = bitmap.width;
        surface.height = bitmap.height;
        const ctx = surface.getContext("2d");
        if (!ctx) {
          return null;
        }
        ctx.drawImage(bitmap, 0, 0);
        pngBitmap = bitmap;
        pngSurface = surface;
        return surface;
      }
      async function previewPng() {
        if (!pngBytes) {
          return;
        }
        const generation = pngGeneration + 1;
        pngGeneration = generation;
        if (!pngSurface) {
          try {
            await ensureSurface();
          } catch (err) {
            if (generation !== pngGeneration) {
              return;
            }
            note.textContent = err instanceof Error ? err.message : "Could not read the PNG.";
            setAccept(true);
            return;
          }
        }
        if (generation !== pngGeneration || !pngSurface) {
          return;
        }
        drawPng(bitmap);
        drawPngHost(square);
        drawPngHost(chipDark);
        drawPngHost(chipLight);
        if (generation !== pngGeneration) {
          return;
        }
        note.textContent = "";
        setAccept(false);
      }
      function fillChannels() {
        const hex = iconHex(fillColor.value);
        if (!hex) {
          return null;
        }
        return [
          Number.parseInt(hex.slice(1, 3), 16),
          Number.parseInt(hex.slice(3, 5), 16),
          Number.parseInt(hex.slice(5, 7), 16),
        ];
      }
      function brushChannels() {
        const hex = iconHex(penColor.value);
        if (!hex) {
          return null;
        }
        return [
          Number.parseInt(hex.slice(1, 3), 16),
          Number.parseInt(hex.slice(3, 5), 16),
          Number.parseInt(hex.slice(5, 7), 16),
        ];
      }
      function brushSize() {
        const n = Math.round(Number(size.value));
        if (!Number.isFinite(n)) {
          return 8;
        }
        return Math.min(64, Math.max(1, n));
      }
      function stagePoint(event) {
        const rect = stage.getBoundingClientRect();
        const width = rect.width || PNG_RENDER;
        const height = rect.height || PNG_RENDER;
        return {
          px: ((event.clientX - rect.left) / width) * PNG_RENDER,
          py: ((event.clientY - rect.top) / height) * PNG_RENDER,
        };
      }
      /* Viewport diameter of the point. The canvas rect already includes Icon editor zoom. */
      function syncPenCursor() {
        if (!penCursor) {
          return;
        }
        if (page.hidden || kind !== "png" || paintTool !== "pen" || !penPointer) {
          penCursor.hidden = true;
          return;
        }
        const rect = stage.getBoundingClientRect();
        const span = rect.width;
        if (!(span > 0)) {
          penCursor.hidden = true;
          return;
        }
        const imageW = pngSurface && pngSurface.width > 0 ? pngSurface.width : PNG_RENDER;
        const imageH = pngSurface && pngSurface.height > 0 ? pngSurface.height : PNG_RENDER;
        const diameter = brushSize() * fittedScale(transform, imageW, imageH) * (span / PNG_RENDER);
        if (!(diameter > 0)) {
          penCursor.hidden = true;
          return;
        }
        penCursor.hidden = false;
        penCursor.style.width = "100px";
        penCursor.style.height = "100px";
        penCursor.style.left = "0px";
        penCursor.style.top = "0px";
        const box = penCursor.getBoundingClientRect();
        const ratio = box.width > 0 ? box.width / 100 : 1;
        const size = diameter / ratio;
        penCursor.style.width = `${size}px`;
        penCursor.style.height = `${size}px`;
        penCursor.style.left = `${(penPointer.x - diameter / 2 - box.left) / ratio}px`;
        penCursor.style.top = `${(penPointer.y - diameter / 2 - box.top) / ratio}px`;
      }
      function rememberPen(event) {
        if (kind !== "png") {
          return;
        }
        penPointer = { x: event.clientX, y: event.clientY };
        syncPenCursor();
      }
      function hitPoint(event) {
        if (!pngSurface) {
          return null;
        }
        const point = stagePoint(event);
        return sourcePoint(image.png, pngSurface.width, pngSurface.height, point.px, point.py);
      }
      function liveFrame() {
        if (!pngSurface) {
          return null;
        }
        const ctx = pngSurface.getContext("2d");
        if (!ctx || typeof ctx.getImageData !== "function" || typeof ctx.putImageData !== "function") {
          return null;
        }
        const frame = ctx.getImageData(0, 0, pngSurface.width, pngSurface.height);
        if (!frame || !frame.data) {
          return null;
        }
        return { ctx, frame };
      }
      function paintFrame(ctx, frame) {
        ctx.putImageData(frame, 0, 0);
        drawPng(bitmap);
        drawPngHost(square);
        drawPngHost(chipDark);
        drawPngHost(chipLight);
      }
      async function commitSurface(before, label) {
        const surface = pngSurface;
        if (surface && typeof surface.toBlob === "function") {
          const blob = await new Promise((resolve) => {
            surface.toBlob((out) => resolve(out), "image/png");
          });
          if (blob) {
            pngBytes = new Uint8Array(await blob.arrayBuffer());
          }
        }
        pushPngUndo(before, label);
        markEdited();
        preview();
      }
      async function paintAt(event, modeName) {
        const surface = pngSurface;
        if (!surface || pngPainting) {
          return;
        }
        const point = stagePoint(event);
        const hit = sourcePixel(image.png, surface.width, surface.height, point.px, point.py);
        const ctx = surface.getContext("2d");
        if (!hit || !ctx || typeof ctx.getImageData !== "function") {
          return;
        }
        const frame = ctx.getImageData(0, 0, surface.width, surface.height);
        const tol = toleranceFromPercent(tolerance.value);
        let changed = 0;
        if (modeName === "fill") {
          const channels = fillChannels();
          if (!channels) {
            note.textContent = "Pick a fill color.";
            return;
          }
          changed = floodFill(frame.data, frame.width, frame.height, hit.x, hit.y, tol, channels[0], channels[1], channels[2]);
        } else {
          changed = floodClear(frame.data, frame.width, frame.height, hit.x, hit.y, tol);
        }
        if (!changed || !pngBytes) {
          return;
        }
        const before = pngBytes.slice();
        pngPainting = true;
        try {
          ctx.putImageData(frame, 0, 0);
          await commitSurface(before, modeName === "fill" ? "Fill" : "Erase");
        } finally {
          pngPainting = false;
        }
      }
      let stroke = null;
      function beginStroke(event, kindName) {
        const channels = brushChannels();
        if (!channels) {
          note.textContent = "Pick a color.";
          return;
        }
        const hit = hitPoint(event);
        const live = liveFrame();
        if (!hit || !live || !pngBytes || pngPainting) {
          return;
        }
        const before = pngBytes.slice();
        pngPainting = true;
        try {
          stage.setPointerCapture(event.pointerId);
        } catch {
          /* The stroke still follows later moves on this canvas. */
        }
        if (kindName === "line") {
          stroke = {
            kind: "line",
            id: event.pointerId,
            before,
            base: new Uint8ClampedArray(live.frame.data),
            x: hit.x,
            y: hit.y,
            channels,
            moved: false,
            changed: 0,
          };
          return;
        }
        const changed = stampDisc(
          live.frame.data,
          live.frame.width,
          live.frame.height,
          hit.x,
          hit.y,
          brushSize(),
          channels[0],
          channels[1],
          channels[2],
        );
        paintFrame(live.ctx, live.frame);
        stroke = {
          kind: "pen",
          id: event.pointerId,
          before,
          x: hit.x,
          y: hit.y,
          channels,
          changed,
        };
      }
      function moveStroke(event) {
        if (!stroke || event.pointerId !== stroke.id) {
          return;
        }
        const hit = hitPoint(event);
        const live = liveFrame();
        if (!hit || !live) {
          return;
        }
        const channels = stroke.channels;
        const diameter = brushSize();
        if (stroke.kind === "line") {
          live.frame.data.set(stroke.base);
          stroke.changed = stampSegment(
            live.frame.data,
            live.frame.width,
            live.frame.height,
            stroke.x,
            stroke.y,
            hit.x,
            hit.y,
            diameter,
            channels[0],
            channels[1],
            channels[2],
          );
          stroke.moved = true;
          paintFrame(live.ctx, live.frame);
          return;
        }
        const changed = stampSegment(
          live.frame.data,
          live.frame.width,
          live.frame.height,
          stroke.x,
          stroke.y,
          hit.x,
          hit.y,
          diameter,
          channels[0],
          channels[1],
          channels[2],
        );
        stroke.x = hit.x;
        stroke.y = hit.y;
        stroke.changed += changed;
        paintFrame(live.ctx, live.frame);
      }
      async function endStroke(event) {
        if (!stroke || event.pointerId !== stroke.id) {
          return;
        }
        const done = stroke;
        stroke = null;
        try {
          if (done.kind === "line" && !done.moved) {
            const live = liveFrame();
            if (live) {
              done.changed = stampDisc(
                live.frame.data,
                live.frame.width,
                live.frame.height,
                done.x,
                done.y,
                brushSize(),
                done.channels[0],
                done.channels[1],
                done.channels[2],
              );
              paintFrame(live.ctx, live.frame);
            }
          }
          if (done.changed) {
            await commitSurface(done.before, done.kind === "line" ? "Line" : "Pen");
          }
        } finally {
          pngPainting = false;
        }
      }
      function drawPng(canvas) {
        const ctx = canvas.getContext("2d");
        if (ctx && pngSurface) {
          paintRender(ctx, pngSurface, image.png);
        }
      }
      function drawPngHost(host) {
        let canvas = host.querySelector(":scope > canvas.pav-icon-live");
        if (!canvas) {
          host.replaceChildren();
          canvas = doc.createElement("canvas");
          canvas.className = "pav-icon-live";
          host.append(canvas);
        }
        drawPng(canvas);
      }
      function applyBackground(raw) {
        const text = String(raw || "").trim();
        if (text === "" || text.toLowerCase() === "none") {
          return "none";
        }
        return iconHex(text);
      }
      flipH.addEventListener("click", () => {
        markEdited();
        transform.flipH = !transform.flipH;
        preview();
      });
      flipV.addEventListener("click", () => {
        markEdited();
        transform.flipV = !transform.flipV;
        preview();
      });
      turn.addEventListener("click", () => {
        const next = finiteRotate((Number(rotateBox.value) || 0) + 90);
        markEdited();
        showRotate(next);
        preview();
      });
      scale.addEventListener("input", () => readScale(scale.value, false));
      scaleBox.addEventListener("input", () => readScale(scaleBox.value, true));
      scaleBox.addEventListener("change", () => {
        const next = finiteScale(scaleBox.value);
        showScale(next === null ? transform.scale : next);
      });
      rotate.addEventListener("input", () => readRotate(rotate.value, false));
      rotateBox.addEventListener("input", () => readRotate(rotateBox.value, true));
      rotateBox.addEventListener("change", () => {
        const next = finiteRotate(rotateBox.value);
        showRotate(next === null ? transform.rotate : next);
      });
      mask.addEventListener("change", () => {
        markEdited();
        transform.mask = iconMask(mask.value);
        preview();
      });
      background.addEventListener("input", () => {
        const next = applyBackground(background.value);
        if (!next || next === transform.background) {
          return;
        }
        markEdited();
        transform.background = next;
        preview();
      });
      color.addEventListener("input", () => {
        const text = color.value.trim();
        const next = text === "" ? "" : iconHex(text);
        if (text !== "" && !next) {
          return;
        }
        if (next === transform.color) {
          return;
        }
        markEdited();
        transform.color = next;
        preview();
      });
      function showSize(value) {
        const text = String(value);
        size.value = text;
        sizeBox.value = text;
      }
      function readSize(raw, fromBox) {
        const text = String(raw).trim();
        if (!/^\d+$/.test(text)) {
          return;
        }
        const next = Math.min(64, Math.max(1, Number(text)));
        size.value = String(next);
        if (!fromBox) {
          sizeBox.value = String(next);
        }
      }
      size.addEventListener("input", () => {
        readSize(size.value, false);
        syncPenCursor();
      });
      sizeBox.addEventListener("input", () => {
        readSize(sizeBox.value, true);
        syncPenCursor();
      });
      sizeBox.addEventListener("change", () => {
        const text = String(sizeBox.value).trim();
        if (!/^\d+$/.test(text)) {
          showSize(size.value);
        } else {
          showSize(Math.min(64, Math.max(1, Number(text))));
        }
        syncPenCursor();
      });
      let benchRemainder = 0;
      let editorRemainder = 0;
      function publishEditorZoom(rawPercent, status) {
        const next = resultZoomOf(Number(rawPercent) / 100);
        applyIconEditorZoom(next);
        if (typeof options.onEditorZoom === "function") {
          options.onEditorZoom(next);
        }
        if (status) {
          zoomStatus("Icon editor", next);
        }
        syncPenCursor();
      }
      editorZoom.addEventListener("input", () => publishEditorZoom(editorZoom.value, false));
      editorZoom.addEventListener("change", () => publishEditorZoom(editorZoom.value, true));
      editorZoomBox.addEventListener("change", () => publishEditorZoom(editorZoomBox.value, true));
      stage.addEventListener("pointerdown", (event) => {
        rememberPen(event);
        if (event.button !== 0) {
          return;
        }
        if (kind === "svg" && !image.svg.source) {
          return;
        }
        if (kind === "png" && !pngBytes) {
          return;
        }
        if (kind === "png" && (paintTool === "fill" || paintTool === "erase")) {
          void paintAt(event, paintTool);
          return;
        }
        if (kind === "png" && (paintTool === "pen" || paintTool === "line")) {
          beginStroke(event, paintTool);
          return;
        }
        stage.setPointerCapture(event.pointerId);
        drag = { id: event.pointerId, x: event.clientX, y: event.clientY, tx: transform.tx, ty: transform.ty };
      });
      stage.addEventListener("pointermove", (event) => {
        rememberPen(event);
        if (stroke && event.pointerId === stroke.id) {
          moveStroke(event);
          return;
        }
        if (!drag || event.pointerId !== drag.id) {
          return;
        }
        const rect = stage.getBoundingClientRect();
        const next = dragOffset(drag, event.clientX - drag.x, event.clientY - drag.y, rect.width, rect.height);
        transform.tx = next.tx;
        transform.ty = next.ty;
        markEdited();
        preview();
      });
      function endDrag(event) {
        if (!drag || event.pointerId !== drag.id) {
          return;
        }
        drag = null;
      }
      function endPointer(event) {
        endDrag(event);
        void endStroke(event);
      }
      stage.addEventListener("pointerup", endPointer);
      stage.addEventListener("pointercancel", endPointer);
      stage.addEventListener("pointerleave", () => {
        if (stroke && stroke.kind === "pen") {
          return;
        }
        penPointer = null;
        syncPenCursor();
      });
      stage.addEventListener("wheel", (event) => {
        if (event.ctrlKey) {
          event.preventDefault();
          event.stopPropagation();
          const steps = notchesFrom(event, () => editorRemainder, (value) => {
            editorRemainder = value;
          });
          if (!steps) {
            return;
          }
          const toward = typeof options.toward === "function" && options.toward();
          const next = pickerZoomAfter(slot.editorZoom, steps, toward);
          applyIconEditorZoom(next);
          if (typeof options.onEditorZoom === "function") {
            options.onEditorZoom(next);
          }
          zoomStatus("Icon editor", next);
          syncPenCursor();
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        if (kind === "svg" && !image.svg.source) {
          return;
        }
        if (kind === "png" && !pngBytes) {
          return;
        }
        const steps = notchesFrom(event, () => scaleRemainder, (value) => {
          scaleRemainder = value;
        });
        if (!steps) {
          return;
        }
        showScale(scaleFromNotches(transform.scale, steps));
        markEdited();
        preview();
      }, { passive: false });
      tools.addEventListener("wheel", (event) => {
        if (!event.ctrlKey) {
          return;
        }
        event.preventDefault();
        event.stopPropagation();
        const steps = notchesFrom(event, () => benchRemainder, (value) => {
          benchRemainder = value;
        });
        if (!steps) {
          return;
        }
        const toward = typeof options.toward === "function" && options.toward();
        const next = pickerZoomAfter(slot.benchZoom, steps, toward);
        applyIconBenchZoom(next);
        if (typeof options.onBenchZoom === "function") {
          options.onBenchZoom(next);
        }
        zoomStatus("Icon tools", next);
      }, { passive: false });
      load.addEventListener("click", () => importImage(kind));
      save.addEventListener("click", () => {
        const nextScale = finiteScale(scaleBox.value);
        const nextRotate = finiteRotate(rotateBox.value);
        if (nextScale !== null) {
          showScale(nextScale);
        }
        if (nextRotate !== null) {
          showRotate(nextRotate);
        }
        void saveImage();
      });
      async function saveImage() {
        if (typeof options.saveFile !== "function") {
          note.textContent = "Save is not available.";
          return;
        }
        try {
          let path = null;
          if (kind === "svg") {
            if (!image.svg.source) {
              note.textContent = "Load an SVG.";
              return;
            }
            const baked = bakeSvg(image.svg.source, { ...image.svg, crop: true }, doc);
            if (!baked.ok) {
              note.textContent = removedText(baked.removed);
              return;
            }
            path = await options.saveFile({ kind: "svg", text: baked.svg, name: options.key });
          } else {
            if (!pngBytes) {
              note.textContent = "Load a PNG.";
              return;
            }
            pngGeneration += 1;
            const raw = await renderPngBytes(pngBytes, image.png, doc);
            path = await options.saveFile({ kind: "png", bytes: raw, name: options.key });
          }
          if (typeof path === "string" && path !== "") {
            note.textContent = "Saved.";
          }
        } catch (err) {
          const fallback = kind === "svg" ? "Could not save the SVG." : "Could not save the PNG.";
          note.textContent = err instanceof Error && err.message ? err.message : fallback;
        }
      }
      void mountColoris(background, options.swatches);
      if (kind === "svg") {
        void mountColoris(color, options.swatches);
      }
      function pair(left, right) {
        const wrap = doc.createElement("div");
        wrap.className = "pav-icon-pair";
        wrap.append(left, right);
        return wrap;
      }
      function actions(...nodes) {
        const wrap = doc.createElement("div");
        wrap.className = "pav-icon-bench-actions";
        wrap.append(...nodes);
        return wrap;
      }
      function section(...nodes) {
        const wrap = doc.createElement("div");
        wrap.className = "pav-icon-bench-section";
        wrap.append(...nodes);
        return wrap;
      }
      function percentField(input) {
        const wrap = doc.createElement("span");
        wrap.className = "pav-icon-percent";
        const mark = doc.createElement("span");
        mark.setAttribute("aria-hidden", "true");
        mark.textContent = "%";
        wrap.append(input, mark);
        return wrap;
      }
      const sections = [
        section(actions(load, save)),
        section(fieldLabel(doc, "Zoom", pair(editorZoom, editorZoomBox))),
        section(fieldLabel(doc, "Scale", pair(scale, scaleBox))),
        section(fieldLabel(doc, "Rotate", pair(rotate, rotateBox))),
        section(actions(flipH, flipV, turn)),
        section(fieldLabel(doc, "Mask", mask)),
        section(fieldLabel(doc, "Background", background)),
      ];
      tools.append(...sections);
      if (kind === "svg") {
        tools.append(section(fieldLabel(doc, "Color", color)));
      } else {
        const drawSection = section(actions(pen, lineTool, fill, erase));
        penSection = section(fieldLabel(doc, "Color", penColor));
        sizeSection = section(fieldLabel(doc, "Size", pair(size, sizeBox)));
        fillSection = section(fieldLabel(doc, "Fill", fillColor));
        toleranceSection = section(fieldLabel(doc, "Tolerance", percentField(tolerance)));
        tools.append(drawSection, penSection, sizeSection, fillSection, toleranceSection);
        showPaintFields();
        for (const [name, node] of paintButtons) {
          node.setAttribute("aria-pressed", "false");
          node.addEventListener("click", () => setPaintTool(name));
        }
        void mountColoris(penColor, options.swatches);
        void mountColoris(fillColor, options.swatches);
      }
      tools.style.setProperty("--pav-icon-bench-zoom", String(slot.benchZoom));
      stage.style.setProperty("--pav-icon-editor-zoom", String(slot.editorZoom));
      slot.toolColumns.push(tools);
      slot.canvases.push(stage);
      slot.editorZoomInputs.push(editorZoom, editorZoomBox);
      page.append(tools, stage);
      previews[kind] = preview;
      if (kind === "png") {
        pngFields.scale = scale;
        pngFields.scaleValue = scaleBox;
        pngFields.rotate = rotate;
        pngFields.rotateValue = rotateBox;
        pngFields.mask = mask;
        pngFields.background = background;
      }
      return page;
    }

    async function importImage(kind) {
      let text = "";
      let bytes = null;
      if (typeof options.pickFile === "function") {
        let picked;
        try {
          picked = await options.pickFile(kind);
        } catch (err) {
          note.textContent = err instanceof Error ? err.message : "Could not import the file.";
          setAccept(true);
          return;
        }
        if (!picked) {
          return;
        }
        if (kind === "svg") {
          text = picked.text || "";
        } else {
          bytes = picked.bytes || null;
          image.png.originalId = picked.id || "";
        }
      }
      markEdited();
      if (kind === "svg") {
        image.svg.source = text;
        if (!text) {
          note.textContent = "Load an SVG.";
          setAccept(true);
          return;
        }
        if (previews.svg) {
          previews.svg();
        }
        return;
      }
      if (!bytes) {
        note.textContent = "Load a PNG.";
        setAccept(true);
        return;
      }
      assetLoad += 1;
      pngBytes = bytes;
      pngBitmap = null;
      pngSurface = null;
      if (previews.png) {
        previews.png();
      }
    }

    async function commitSvg() {
      if (!image.svg.source) {
        note.textContent = "Load an SVG.";
        setAccept(true);
        return false;
      }
      const baked = bakeSvg(image.svg.source, { ...image.svg, crop: true }, doc);
      if (!baked.ok) {
        note.textContent = removedText(baked.removed);
        setAccept(true);
        return false;
      }
      if (typeof options.storeSvg !== "function") {
        note.textContent = "Cannot store the SVG.";
        return false;
      }
      try {
        const stored = await options.storeSvg(baked.svg);
        if (!stored || !stored.id) {
          return false;
        }
        svgHtml = assetSnippet(stored.id);
        paintSquare(svgHtml, true);
        return true;
      } catch (err) {
        note.textContent = err instanceof Error ? err.message : "Could not store the SVG.";
        setAccept(true);
        return false;
      }
    }

    async function commitPng() {
      pngGeneration += 1;
      if (!pngBytes) {
        note.textContent = "Load a PNG.";
        setAccept(true);
        return false;
      }
      if (typeof options.storePng !== "function") {
        note.textContent = "Cannot store the PNG.";
        return false;
      }
      try {
        const stored = await options.storePng(pngBytes, image.png);
        if (!stored || !stored.id) {
          return false;
        }
        pngHtml = assetSnippet(stored.id);
        paintSquare(pngHtml, true);
        return true;
      } catch (err) {
        note.textContent = err instanceof Error ? err.message : "Could not store the PNG.";
        setAccept(true);
        return false;
      }
    }

    async function accept() {
      if (mode === "svg" && image.svg.source) {
        const stored = await commitSvg();
        if (!stored) {
          return;
        }
      } else if (mode === "png" && pngBytes) {
        const stored = await commitPng();
        if (!stored) {
          return;
        }
      }
      const html = activeHtml();
      const checked = sanitizeIconHtml(html, doc);
      if (!html || !checked.ok || bytesOf(html) > maxBytes) {
        note.textContent = !checked.ok ? removedText(checked.removed) : "The icon is over the size limit.";
        setAccept(true);
        paintSquare(html, true);
        return;
      }
      const value = labelInput ? { html, label: labelValue() } : { html };
      if (embed) {
        if (typeof options.onAccept === "function") {
          await options.onAccept(value);
        }
        current = html;
        if (value.label !== undefined) {
          startLabel = value.label === "" ? shippedLabel : value.label;
          if (labelInput) {
            labelInput.value = startLabel;
          }
        }
        edited = false;
        noteDraft();
        pngBytes = null;
        image.svg.source = "";
        foundryText = current;
        pinned = current;
        if (mode === "svg") {
          svgHtml = current;
        }
        if (mode === "png") {
          pngHtml = current;
        }
        return;
      }
      finish(value);
    }

    function notchesFrom(event, read, write) {
      const delta = event.deltaY;
      if (!Number.isFinite(delta) || delta === 0) {
        return 0;
      }
      if (event.deltaMode !== 0 || Math.abs(delta) >= 100) {
        write(0);
        return delta > 0 ? 1 : -1;
      }
      let remainder = read() + delta;
      if (Math.abs(remainder) < 100) {
        write(remainder);
        return 0;
      }
      const steps = remainder > 0 ? 1 : -1;
      remainder -= steps * 100;
      write(remainder);
      return steps;
    }

    function wizardNotches(event) {
      return notchesFrom(event, () => wheelRemainder, (value) => {
        wheelRemainder = value;
      });
    }

    async function requestClose() {
      if (isDirty() && typeof options.confirm === "function") {
        const ok = await options.confirm({
          title: "Discard icon changes?",
          text: "Closing leaves the saved icon and label unchanged.",
          okLabel: "Discard",
        });
        if (!ok) {
          return;
        }
      }
      finish(null);
    }

    function finish(value) {
      if (settled) {
        return;
      }
      settled = true;
      cancelSearch();
      unregisterPng();
      unregisterPng = () => {};
      liveWizards.delete(slot);
      if (flagObserver) {
        flagObserver.disconnect();
      }
      for (const disconnect of menuObservers) {
        disconnect();
      }
      releasePicker(dialog);
      dialog.remove();
      resolve(value);
    }

    control.isDirty = () => isDirty();
    control.abandon = () => finish(null);
    control.canAccept = () => !acceptBtn.disabled;
    control.accept = () => accept();
    control.cancel = () => requestClose();
    control.setLabel = (next) => {
      const text = typeof next === "string" && next !== "" ? next : shippedLabel;
      startLabel = text;
      if (labelInput) {
        labelInput.value = text;
      }
    };

    function blankImage() {
      return {
        tx: 0,
        ty: 0,
        scale: 1,
        rotate: 0,
        flipH: false,
        flipV: false,
        crop: true,
        background: "none",
        mask: "square",
        color: "",
        source: "",
      };
    }

    function clearCanvases() {
      const bitmap = dialog.querySelector(".pav-icon-bitmap");
      if (bitmap && typeof bitmap.getContext === "function") {
        const ctx = bitmap.getContext("2d");
        if (ctx && typeof ctx.clearRect === "function") {
          ctx.clearRect(0, 0, bitmap.width, bitmap.height);
        }
      }
      const vector = dialog.querySelector(".pav-icon-vector");
      if (vector) {
        vector.replaceChildren();
      }
    }

    function readLibrary(html, nextShelf) {
      faOpened = false;
      library.family = "sharp-duotone";
      library.style = "solid";
      library.name = "star";
      library.color = "";
      library.flags = [];
      library.system = "";
      library.query = "";
      library.rotate = 0;
      library.flip = "";
      library.fixed = false;
      library.size = "";
      if (nextShelf !== "fa") {
        return;
      }
      const opened = faChoiceFromHtml(html);
      if (!opened) {
        return;
      }
      faOpened = true;
      library.name = opened.name;
      library.family = opened.family;
      if (opened.style) {
        library.style = opened.style;
      }
      if (opened.color) {
        library.color = opened.color;
      }
      library.flags = Array.isArray(opened.flags) ? opened.flags : [];
    }

    /* The embedded Wizard stays mounted. Point it at the next icon. */
    function loadIcon(next) {
      if (settled || !next || typeof next !== "object") {
        return;
      }
      for (const name of [
        "onAccept", "title", "label", "shippedLabel", "section", "key",
        "current", "assetKind", "defaultHtml", "recent", "kindFor", "smallChrome",
      ]) {
        if (Object.prototype.hasOwnProperty.call(next, name)) {
          options[name] = next[name];
        }
      }
      shippedLabel = typeof options.shippedLabel === "string" && options.shippedLabel !== ""
        ? options.shippedLabel
        : (options.title || "Icon");
      startLabel = typeof options.label === "string" && options.label !== ""
        ? options.label
        : shippedLabel;
      if (labelInput) {
        labelInput.value = startLabel;
      }
      if (groupEl) {
        groupEl.textContent = typeof options.section === "string" ? options.section : "";
      }
      if (keyEl) {
        keyEl.textContent = typeof options.key === "string" ? options.key : "";
      }
      current = typeof options.current === "string" ? options.current : "";
      let nextShelf = shelfFor(current, options.assetKind);
      if (!shelves.some((item) => item.id === nextShelf)) {
        nextShelf = shelves.length ? shelves[0].id : "fa";
      }
      readLibrary(current, nextShelf);
      image.svg = blankImage();
      image.png = blankImage();
      pngBytes = null;
      pngBitmap = null;
      pngSurface = null;
      pngGeneration += 1;
      assetLoad += 1;
      resetPngView();
      clearCanvases();
      foundryText = current;
      pinned = nextShelf === "fa" || nextShelf === "other" ? current : "";
      svgHtml = nextShelf === "svg" ? current : "";
      pngHtml = nextShelf === "png" ? current : "";
      edited = false;
      const hadLibrary = Boolean(pages.library);
      if (hadLibrary) {
        armLibrary();
      }
      showShelf(nextShelf);
      if (hadLibrary) {
        seedLibrary();
      }
      if (nextShelf === "png") {
        const openId = assetId(pngHtml);
        if (openId) {
          void revealPng(pngHtml, openId);
        }
      }
      paintRecents(options.recent);
      if (foundry) {
        foundry.set(foundryText);
      }
      edited = false;
      noteDraft();
    }

    control.load = (next) => loadIcon(next);
    for (const [name, tab] of shelfButtons) {
      tab.addEventListener("click", () => showShelf(name));
    }
    barPresets.addEventListener("click", (event) => {
      const target = event.target instanceof Element ? event.target.closest("button") : null;
      if (!target || target === acceptBtn || target === cancelBtn) {
        return;
      }
      if (target.dataset.suppressClick === "true") {
        delete target.dataset.suppressClick;
        return;
      }
      if (target.classList.contains("pav-icon-preset-pin")) {
        loadSnippet(defaultHtml);
        return;
      }
      if (!presetScroll.contains(target)) {
        return;
      }
      if (target.dataset.system) {
        library.system = target.dataset.system;
        loadSnippet(SYSTEM_ICONS.find((item) => item.id === target.dataset.system).html);
        return;
      }
      if (target.dataset.snippet) {
        loadSnippet(target.dataset.snippet);
      }
    });
    let presetDrag = null;
    presetScroll.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) {
        return;
      }
      presetDrag = { x: event.clientX, left: presetScroll.scrollLeft, moved: false, pointer: event.pointerId };
    });
    presetScroll.addEventListener("pointermove", (event) => {
      if (!presetDrag || event.pointerId !== presetDrag.pointer) {
        return;
      }
      const dx = event.clientX - presetDrag.x;
      if (Math.abs(dx) > 3) {
        presetDrag.moved = true;
      }
      if (!presetDrag.moved) {
        return;
      }
      presetScroll.scrollLeft = presetDrag.left - dx;
    });
    function endPresetDrag(event) {
      if (!presetDrag || event.pointerId !== presetDrag.pointer) {
        return;
      }
      if (presetDrag.moved && event.target instanceof Element) {
        const dragged = event.target.closest("button");
        if (dragged) {
          dragged.dataset.suppressClick = "true";
        }
      }
      presetDrag = null;
    }
    presetScroll.addEventListener("pointerup", endPresetDrag);
    presetScroll.addEventListener("pointercancel", endPresetDrag);
    presetScroll.addEventListener("wheel", (event) => {
      if (event.ctrlKey) {
        return;
      }
      const delta = Math.abs(event.deltaX) > Math.abs(event.deltaY) ? event.deltaX : event.deltaY;
      if (!delta) {
        return;
      }
      presetScroll.scrollLeft += delta;
      event.preventDefault();
      event.stopPropagation();
    }, { passive: false });
    if (!embed) {
      acceptBtn.addEventListener("click", accept);
      cancelBtn.addEventListener("click", () => requestClose());
    }
    if (!embed) {
      closeBtn.addEventListener("click", () => requestClose());
    }
    if (!embed) {
      dialog.addEventListener("cancel", (event) => {
        event.preventDefault();
        if (escapeClearsSearch) {
          escapeClearsSearch = false;
          return;
        }
        requestClose();
      });
      dialog.addEventListener("click", (event) => {
        const rect = dialog.getBoundingClientRect();
        const outside = event.clientX < rect.left || event.clientX > rect.right
          || event.clientY < rect.top || event.clientY > rect.bottom;
        if (outside) {
          requestClose();
        }
      });
    }
    dialog.addEventListener("keydown", (event) => {
      if (event.key !== "Escape") {
        return;
      }
      const field = event.target instanceof Element ? event.target.closest(".pav-module-search") : null;
      if (field && field.value !== "") {
        event.preventDefault();
        event.stopPropagation();
        escapeClearsSearch = true;
        field.value = "";
        field.dispatchEvent(new Event("input"));
        return;
      }
      const open = [...dialog.querySelectorAll(".pav-icon-pop")].some((menu) => !menu.hidden);
      if (!open) {
        return;
      }
      event.preventDefault();
      event.stopPropagation();
      closePops();
    }, true);
    dialog.addEventListener("click", (event) => {
      const open = [...dialog.querySelectorAll(".pav-icon-pop")].some((menu) => !menu.hidden);
      if (!open) {
        return;
      }
      if (event.target instanceof Element && (event.target.closest(".pav-icon-pop") || event.target.closest("button.pav-icon-menu"))) {
        return;
      }
      closePops();
    });
    dialog.addEventListener("wheel", (event) => {
      if (!event.ctrlKey) {
        return;
      }
      if (event.target instanceof Element && event.target.closest(".pav-icon-bar")) {
        return;
      }
      if (event.target instanceof Element && (event.target.closest(".pav-icon-bench-tools") || event.target.closest(".pav-icon-canvas"))) {
        return;
      }
      if (event.target instanceof Element && (event.target.closest("#clr-picker") || event.target.closest(".pav-icon-grid") || event.target.closest(".pav-icon-pop"))) {
        return;
      }
      event.preventDefault();
      const steps = wizardNotches(event);
      if (!steps) {
        return;
      }
      const toward = typeof options.toward === "function" && options.toward();
      const next = pickerZoomAfter(slot.zoom, steps, toward);
      if (next !== slot.zoom) {
        slot.zoom = next;
        dialog.style.setProperty("--pav-wizard-zoom", String(slot.zoom));
        if (typeof options.onZoom === "function") {
          options.onZoom(slot.zoom);
        }
      }
      zoomStatus("Icon Wizard", next);
    }, { capture: true, passive: false });
    showShelf(shelf);
    paintSquare(current || activeHtml(), true);
    if (shelf === "png") {
      const openId = assetId(pngHtml);
      if (openId) {
        void revealPng(pngHtml, openId);
      }
    }
    if (!embed) {
      show(dialog);
    }
    dialog.dataset.renderSize = String(PNG_RENDER);
  });
  if (embed) {
    pending.isDirty = () => control.isDirty();
    pending.abandon = () => control.abandon();
    pending.load = (next) => control.load(next);
    pending.setLabel = (next) => control.setLabel(next);
    pending.canAccept = () => control.canAccept();
    pending.accept = () => control.accept();
    pending.cancel = () => control.cancel();
  }
  return pending;
}

export { paintRender, PNG_RENDER };
