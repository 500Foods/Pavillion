/* O-2 composer frame. SunEditor DIV mode and KaTeX, bundled here.
   Talks to the parent only by postMessage. No Font Awesome kit. */

import SUNEDITOR from "suneditor";
import {
  align,
  blockStyle,
  font,
  fontColor,
  backgroundColor,
  fontSize,
  image,
  link,
  list,
  math,
  table,
  video,
} from "suneditor/plugins";
import katex from "katex";
import "suneditor/css/editor";
import "suneditor/css/contents";
import "katex/dist/katex.min.css";
import "@fortawesome/fontawesome-free/css/all.min.css";
import { attachScrollbar } from "../common/scrollbar.js";
import { codeMirrorAdapter } from "./codemirror.js";
import { parseComposeMessage } from "./schema.js";
import { paintQuotePane, paintQuoteZoom } from "./quote.js";
import { nodeFromPostedIcon } from "./postedicon.js";
import "./frame.css";

const BUTTONS = [
  ["font", "fontSize", "blockStyle"],
  ["finder"],
  ["bold", "underline", "italic", "strike"],
  ["fontColor", "backgroundColor"],
  ["indent", "outdent"],
  ["align"],
  ["list"],
  ["table"],
  ["link", "image", "video"],
  ["math"],
  ["codeView"],
];

const COMMAND_ICON = {
  finder: "finder",
  bold: "bold",
  underline: "underline",
  italic: "italic",
  strike: "strike",
  fontColor: "font_color",
  backgroundColor: "background_color",
  indent: "indent",
  outdent: "outdent",
  align: "align_left",
  list: "list_numbered",
  table: "table",
  link: "link",
  image: "image",
  video: "video",
  math: "math",
  codeView: "code_view",
};

const root = document.getElementById("compose-root");
let editor = null;
let plain = null;
let format = "html";
let lastHtml = "";
let lastText = "";
let quoteHtml = "";
let quoteText = "";
let quoteShare = 0.45;
let bodyZoom = 1;
let statsText = "";
let savedRange = null;
let baseline = "";
let undone = false;
let chromeIcon = 18;
let chromeFont = 14;
let lastIcons = {};
let signatureRows = [];

function post(message) {
  parent.postMessage(message, "*");
}

function current() {
  if (format === "plain") {
    const text = plain ? plain.value : lastText;
    return { html: lastHtml, text };
  }
  const html = editor && editor.$ && editor.$.html ? editor.$.html.get() : lastHtml;
  return { html: typeof html === "string" ? html : "", text: lastText };
}

function postContent() {
  const now = current();
  lastHtml = now.html;
  lastText = now.text;
  post({ type: "content", html: now.html, text: now.text });
}

function snapshot() {
  const now = current();
  return `${now.html}\n${now.text}`;
}

function postHistory() {
  post({ type: "history", undo: snapshot() !== baseline, redo: undone });
}

function markDirty() {
  const now = current();
  lastHtml = now.html;
  lastText = now.text;
  undone = false;
  post({ type: "dirty" });
  postHistory();
}

function closeSignatureMenu() {
  const menu = document.querySelector("#compose-root .compose-signature-list");
  if (menu) {
    menu.hidden = true;
  }
  const button = document.querySelector("#compose-root .compose-signature");
  if (button) {
    button.setAttribute("aria-expanded", "false");
  }
}

function paintSignatureSelect(rows) {
  signatureRows = Array.isArray(rows) ? rows : signatureRows;
  const toolbar = document.querySelector("#compose-root .sun-editor .se-toolbar .se-btn-tray")
    || document.querySelector("#compose-root .sun-editor .se-toolbar");
  if (!toolbar) {
    return;
  }
  const named = signatureRows.filter((row) => row && typeof row.id === "string" && typeof row.name === "string");
  let wrap = toolbar.querySelector(".compose-signature-wrap");
  if (named.length === 0) {
    if (wrap) {
      wrap.remove();
    }
    return;
  }
  if (!wrap) {
    wrap = document.createElement("div");
    wrap.className = "compose-signature-wrap";
    const button = document.createElement("button");
    button.type = "button";
    button.className = "se-btn compose-signature";
    button.setAttribute("aria-label", "Signature");
    button.setAttribute("aria-haspopup", "listbox");
    button.setAttribute("aria-expanded", "false");
    button.dataset.command = "signature";
    const menu = document.createElement("ul");
    menu.className = "compose-signature-list";
    menu.setAttribute("role", "listbox");
    menu.hidden = true;
    button.addEventListener("click", (event) => {
      event.preventDefault();
      event.stopPropagation();
      const open = menu.hidden;
      closeSignatureMenu();
      menu.hidden = !open;
      button.setAttribute("aria-expanded", open ? "true" : "false");
    });
    wrap.append(button, menu);
    toolbar.insertBefore(wrap, toolbar.firstChild);
    document.addEventListener("click", closeSignatureMenu);
  }
  const button = wrap.querySelector(".compose-signature");
  const menu = wrap.querySelector(".compose-signature-list");
  const glyph = lastIcons.signature ? nodeFromPostedIcon(lastIcons.signature, document) : null;
  if (button) {
    button.replaceChildren();
    if (glyph) {
      button.append(glyph);
    } else {
      const fallback = document.createElement("span");
      fallback.textContent = "S";
      button.append(fallback);
    }
  }
  if (menu) {
    menu.replaceChildren();
    for (const row of named) {
      const item = document.createElement("li");
      item.setAttribute("role", "option");
      item.dataset.signatureId = row.id;
      item.textContent = row.name;
      item.addEventListener("click", (event) => {
        event.preventDefault();
        event.stopPropagation();
        post({ type: "signature", id: row.id });
        closeSignatureMenu();
      });
      menu.append(item);
    }
  }
  paintToolbarIcons();
}

function bindMediaButtons() {
  for (const button of document.querySelectorAll('.se-toolbar button[data-command="image"], .se-toolbar button[data-command="video"]')) {
    if (button.dataset.pavMedia === "1") {
      continue;
    }
    button.dataset.pavMedia = "1";
    button.addEventListener("click", (event) => {
      event.preventDefault();
      event.stopPropagation();
      post({ type: "media", kind: button.getAttribute("data-command") === "video" ? "video" : "image" });
    }, true);
  }
}

function insertHtml(html) {
  if (format === "plain" && plain) {
    plain.value = `${plain.value}${plain.value !== "" ? "\n" : ""}${html.replace(/<[^>]+>/g, "")}`;
    markDirty();
    return;
  }
  if (editor && editor.$ && editor.$.html && typeof editor.$.html.insert === "function") {
    editor.$.html.insert(html);
  } else if (editor && editor.$ && editor.$.html) {
    editor.$.html.set(`${editor.$.html.get() || ""}${html}`);
  }
  markDirty();
}

function insertMedia(kind, url, mime) {
  if (typeof url !== "string" || url === "") {
    return;
  }
  if (kind === "video") {
    const type = typeof mime === "string" && mime !== "" ? mime : "video/mp4";
    insertHtml(`<video controls src="${url}"><source src="${url}" type="${type}"></video>`);
    return;
  }
  insertHtml(`<img src="${url}" alt="">`);
}

function insertSignature(html) {
  const wrap = `<div class="pav-signature">${typeof html === "string" ? html : ""}</div>`;
  const rootEl = document.querySelector(".sun-editor .se-wrapper-wysiwyg") || document.querySelector(".se-wrapper-inner");
  const existing = rootEl ? rootEl.querySelector(".pav-signature") : null;
  if (existing) {
    const parsed = new DOMParser().parseFromString(wrap, "text/html");
    const next = parsed.body.firstElementChild;
    if (next) {
      existing.replaceWith(document.importNode(next, true));
    }
    markDirty();
    return;
  }
  insertHtml(wrap);
}

function paintStats(text) {
  statsText = typeof text === "string" ? text : "";
  for (const node of document.querySelectorAll(".compose-stats")) {
    node.textContent = statsText;
  }
}

function ensureStats(host) {
  if (!host) {
    return null;
  }
  let node = host.querySelector(":scope > .compose-stats");
  if (!node) {
    node = document.createElement("span");
    node.className = "compose-stats";
    host.append(node);
  }
  node.textContent = statsText;
  return node;
}

function applyZoom(zoom) {
  const scale = typeof zoom === "number" && Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  bodyZoom = scale;
  document.documentElement.style.removeProperty("zoom");
  document.documentElement.style.setProperty("--compose-body-zoom", String(scale));
  paintQuoteZoom(root ? root.querySelector(":scope > .compose-quote") : null, bodyZoom);
}

function pinStatusBar() {
  const bar = document.querySelector("#compose-root .se-status-bar, #compose-root .compose-plain-bar");
  if (bar && root && bar.parentElement !== root) {
    root.append(bar);
  }
}

function bindQuoteSplit(split) {
  if (!split || split.dataset.pavSplit === "1") {
    return;
  }
  split.dataset.pavSplit = "1";
  split.addEventListener("pointerdown", (event) => {
    if (event.button !== 0) {
      return;
    }
    event.preventDefault();
    const pane = root.querySelector(":scope > .compose-quote");
    const editor = root.querySelector(":scope > .sun-editor, :scope > .compose-plain-wrap");
    if (!pane || !editor || pane.hidden) {
      return;
    }
    const startY = event.clientY;
    const startEditor = editor.getBoundingClientRect().height;
    const startQuote = pane.getBoundingClientRect().height;
    const total = startEditor + startQuote;
    split.setPointerCapture(event.pointerId);
    function move(ev) {
      const nextQuote = Math.min(total - 64, Math.max(64, startQuote - (ev.clientY - startY)));
      quoteShare = total > 0 ? nextQuote / total : quoteShare;
      pane.style.flex = `0 0 ${nextQuote}px`;
      editor.style.flex = "1 1 auto";
    }
    function up(ev) {
      split.releasePointerCapture(ev.pointerId);
      split.removeEventListener("pointermove", move);
      split.removeEventListener("pointerup", up);
    }
    split.addEventListener("pointermove", move);
    split.addEventListener("pointerup", up);
  });
}

function paintFrameQuote() {
  if (!root) {
    return;
  }
  pinStatusBar();
  let split = root.querySelector(":scope > .compose-quote-split");
  let pane = root.querySelector(":scope > .compose-quote");
  if (!split) {
    split = document.createElement("div");
    split.className = "compose-quote-split";
    split.setAttribute("role", "separator");
    split.setAttribute("aria-orientation", "horizontal");
    split.setAttribute("aria-label", "Resize quote");
    bindQuoteSplit(split);
  }
  if (!pane) {
    pane = document.createElement("div");
    pane.className = "compose-quote";
  }
  const bar = root.querySelector(":scope > .se-status-bar, :scope > .compose-plain-bar");
  if (bar) {
    root.insertBefore(split, bar);
    root.insertBefore(pane, bar);
  } else {
    root.append(split, pane);
  }
  paintQuotePane(pane, quoteHtml, quoteText, format);
  paintQuoteZoom(pane, bodyZoom);
  split.hidden = pane.hidden;
  const editor = root.querySelector(":scope > .sun-editor, :scope > .compose-plain-wrap");
  if (pane.hidden) {
    pane.style.flex = "";
    if (editor) {
      editor.style.flex = "";
    }
  } else {
    pane.style.flex = `0 0 ${Math.round(quoteShare * 100)}%`;
  }
}

function barWheel(target) {
  return target instanceof Element && !!target.closest(".se-toolbar, .se-status-bar, .compose-plain-bar");
}

function onWheelZoom(event) {
  if (!event.ctrlKey) {
    return;
  }
  event.preventDefault();
  event.stopPropagation();
  post({ type: "zoom", delta: event.deltaY < 0 ? 1 : -1, bar: barWheel(event.target) });
}

function glyphOf(button) {
  for (const node of button.children) {
    if (node.classList.contains("se-tooltip-inner") || node.classList.contains("se-txt")) {
      continue;
    }
    const tag = (node.localName || "").toLowerCase();
    if (tag === "svg" || tag === "i" || tag === "img" || node.classList.contains("icon")) {
      return node;
    }
  }
  return null;
}

function replaceGlyph(button, html) {
  const next = nodeFromPostedIcon(html);
  if (!next) {
    return;
  }
  const current = glyphOf(button);
  if (current) {
    current.replaceWith(next);
    return;
  }
  const tip = button.querySelector(":scope > .se-tooltip-inner");
  if (tip) {
    button.insertBefore(next, tip);
  } else {
    button.append(next);
  }
}

function iconNameFor(button) {
  const value = button.getAttribute("data-value");
  if (value === "dec") {
    return "minus";
  }
  if (value === "inc") {
    return "plus";
  }
  const command = button.getAttribute("data-command") || "";
  if (
    button.classList.contains("se-sub-arrow-btn") ||
    (button.classList.contains("se-btn-select") && button.querySelector(":scope > .se-txt"))
  ) {
    return "arrow_down";
  }
  if (command === "signature") {
    return "signature";
  }
  if (COMMAND_ICON[command]) {
    return COMMAND_ICON[command];
  }
  if (lastIcons[command]) {
    return command;
  }
  const snake = command.replace(/[A-Z]/g, (ch) => `_${ch.toLowerCase()}`);
  return lastIcons[snake] ? snake : "";
}

function applyToolbarIcons(icons) {
  lastIcons = icons && typeof icons === "object" ? icons : {};
  if (editor && editor.$ && editor.$.icons && typeof editor.$.icons === "object") {
    Object.assign(editor.$.icons, lastIcons);
  }
  const toolbar = document.querySelector("#compose-root .sun-editor .se-toolbar");
  if (!toolbar) {
    return;
  }
  for (const button of toolbar.querySelectorAll(".se-btn")) {
    const name = iconNameFor(button);
    if (name && lastIcons[name]) {
      replaceGlyph(button, lastIcons[name]);
    }
  }
  paintToolbarIcons();
}

function paintToolbarIcons() {
  const toolbar = document.querySelector("#compose-root .sun-editor .se-toolbar");
  if (!toolbar) {
    return;
  }
  const iconPx = `${chromeIcon}px`;
  const fontPx = `${chromeFont}px`;
  for (const button of toolbar.querySelectorAll(".se-btn")) {
    const select = button.classList.contains("se-btn-select");
    if (!select) {
      button.style.setProperty("font-size", iconPx, "important");
    }
    for (const node of button.querySelectorAll("svg, i, .icon, img")) {
      if (node.closest(".se-tooltip-inner")) {
        continue;
      }
      const chevron = select && node.localName === "svg" && node.parentElement === button;
      const size = chevron ? fontPx : iconPx;
      node.style.setProperty("font-size", size, "important");
      node.style.setProperty("width", size, "important");
      node.style.setProperty("height", size, "important");
    }
  }
}

function applyTheme(theme) {
  if (!theme) {
    return;
  }
  const rootEl = document.documentElement;
  chromeIcon = theme.icon;
  chromeFont = theme.font;
  rootEl.style.setProperty("--compose-bar-height", `${theme.height}px`);
  rootEl.style.setProperty("--compose-bar-icon", `${theme.icon}px`);
  rootEl.style.setProperty("--se-icon-size", `${theme.icon}px`);
  rootEl.style.setProperty("--compose-bar-font", `${theme.font}px`);
  rootEl.style.setProperty("--compose-bar-pad-x", `${theme.padX}px`);
  rootEl.style.setProperty("--compose-bar-pad-y", `${theme.padY}px`);
  rootEl.style.setProperty("--compose-bar-bg", theme.background);
  rootEl.style.setProperty("--compose-bar-color", theme.color);
  rootEl.style.setProperty("--compose-bar-border", theme.border);
  rootEl.style.setProperty("--compose-bar-muted", theme.muted);
  paintToolbarIcons();
}

function runHistory(dir) {
  if (format === "plain" && plain) {
    plain.focus();
    document.execCommand(dir === "redo" ? "redo" : "undo");
    const now = current();
    lastHtml = now.html;
    lastText = now.text;
    undone = dir === "undo";
    post({ type: "dirty" });
    postHistory();
    return;
  }
  if (!editor || !editor.$ || !editor.$.history) {
    return;
  }
  if (dir === "redo" && typeof editor.$.history.redo === "function") {
    editor.$.history.redo();
  } else if (typeof editor.$.history.undo === "function") {
    editor.$.history.undo();
  }
  const now = current();
  lastHtml = now.html;
  lastText = now.text;
  undone = dir === "undo";
  post({ type: "dirty" });
  postHistory();
}

function bindKeys(target) {
  target.addEventListener("keydown", (event) => {
    if (event.key === "Escape") {
      event.preventDefault();
      post({ type: "command", name: "close" });
      return;
    }
    if (!(event.ctrlKey || event.metaKey)) {
      return;
    }
    if (event.key === "s" || event.key === "S") {
      event.preventDefault();
      post({ type: "command", name: "save" });
    } else if (event.key === "Enter") {
      event.preventDefault();
      post({ type: "command", name: "send" });
    }
  });
}

function pluginOf(name) {
  const plugins = editor && editor.$ && editor.$.pluginManager ? editor.$.pluginManager.plugins : null;
  return plugins && plugins[name] ? plugins[name] : null;
}

function currentColor(kind) {
  const node = editor && editor.$ && editor.$.selection ? editor.$.selection.getNode() : null;
  if (!node || !node.ownerDocument || !node.ownerDocument.defaultView) {
    return "";
  }
  const style = node.ownerDocument.defaultView.getComputedStyle(node.nodeType === 1 ? node : node.parentElement);
  if (!style) {
    return "";
  }
  return kind === "back" ? style.backgroundColor : style.color;
}

function colorButton(event) {
  return event.target.closest('.se-toolbar button[data-command="fontColor"], .se-toolbar button[data-command="backgroundColor"]');
}

function bindColors() {
  document.addEventListener("pointerdown", (event) => {
    const button = colorButton(event);
    if (!button || !editor) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    if (editor.$ && editor.$.selection && typeof editor.$.selection.getRange === "function") {
      savedRange = editor.$.selection.getRange();
    }
    const kind = button.getAttribute("data-command") === "backgroundColor" ? "back" : "font";
    const box = button.getBoundingClientRect();
    post({
      type: "color",
      kind,
      value: currentColor(kind),
      x: box.left,
      y: box.bottom,
    });
  }, true);
  document.addEventListener("click", (event) => {
    if (!colorButton(event) || !editor) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
  }, true);
}

function applyColor(kind, value) {
  if (!editor) {
    return;
  }
  if (savedRange && editor.$ && editor.$.selection && typeof editor.$.selection.setRange === "function") {
    editor.$.selection.setRange(savedRange);
  }
  const plugin = pluginOf(kind === "back" ? "backgroundColor" : "fontColor");
  if (plugin && typeof plugin.colorPickerAction === "function") {
    plugin.colorPickerAction(value);
    markDirty();
  }
}

function showPlain(text) {
  if (editor && typeof editor.destroy === "function") {
    editor.destroy();
    editor = null;
  }
  root.replaceChildren();
  const wrap = document.createElement("div");
  wrap.className = "compose-plain-wrap";
  plain = document.createElement("textarea");
  plain.className = "compose-plain";
  plain.setAttribute("aria-label", "Body");
  plain.value = text;
  plain.addEventListener("input", markDirty);
  bindKeys(plain);
  const bar = document.createElement("div");
  bar.className = "compose-plain-bar";
  wrap.append(plain, bar);
  root.append(wrap);
  ensureStats(bar);
  paintFrameQuote();
}

function showHtml(html, icons) {
  if (plain) {
    plain = null;
  }
  root.replaceChildren();
  const area = document.createElement("textarea");
  root.append(area);
  editor = SUNEDITOR.create(area, {
    plugins: {
      font,
      fontSize,
      blockStyle,
      fontColor,
      backgroundColor,
      align,
      list,
      table,
      link,
      image,
      video,
      math,
    },
    buttonList: BUTTONS,
    icons: icons && typeof icons === "object" ? icons : {},
    iframe: false,
    height: "100%",
    allowedClassName: "^pav-signature$",
    statusbar: true,
    statusbar_resizeEnable: false,
    externalLibs: { katex: { src: katex }, codeMirror: { src: codeMirrorAdapter() } },
    events: {
      onChange: markDirty,
      onload() {
        if (editor && editor.$ && editor.$.html) {
          editor.$.html.set(html || "");
        }
        bindMediaButtons();
        paintSignatureSelect(signatureRows);
        const scroller = document.querySelector(".sun-editor .se-wrapper .se-wrapper-inner");
        if (scroller) {
          attachScrollbar(scroller);
        }
        ensureStats(document.querySelector(".se-status-bar"));
        paintToolbarIcons();
        paintFrameQuote();
        baseline = snapshot();
        undone = false;
        postHistory();
        postContent();
      },
    },
  });
  paintToolbarIcons();
  bindKeys(document);
}

function applyInit(message) {
  format = message.format === "plain" ? "plain" : "html";
  lastHtml = message.html;
  lastText = message.text;
  quoteHtml = typeof message.quoteHtml === "string" ? message.quoteHtml : "";
  quoteText = typeof message.quoteText === "string" ? message.quoteText : "";
  signatureRows = Array.isArray(message.signatures) ? message.signatures : [];
  applyZoom(message.zoom);
  applyTheme(message.theme);
  if (format === "plain") {
    showPlain(message.text);
    paintFrameQuote();
    baseline = snapshot();
    undone = false;
    postHistory();
    postContent();
  } else {
    lastIcons = message.icons && typeof message.icons === "object" ? message.icons : {};
    showHtml(message.html, lastIcons);
  }
}

window.addEventListener("message", (event) => {
  const message = parseComposeMessage(event.data, event.source, parent, false);
  if (!message) {
    return;
  }
  if (message.type === "init") {
    applyInit(message);
    return;
  }
  if (message.type === "content") {
    lastHtml = message.html;
    lastText = message.text;
    if (format === "plain" && plain) {
      plain.value = message.text;
    } else if (editor && editor.$ && editor.$.html) {
      editor.$.html.set(message.html);
    }
    return;
  }
  if (message.type === "zoom") {
    applyZoom(message.zoom);
    return;
  }
  if (message.type === "theme") {
    applyTheme(message.theme);
    return;
  }
  if (message.type === "icons") {
    applyToolbarIcons(message.icons);
    return;
  }
  if (message.type === "stats") {
    paintStats(message.text);
    return;
  }
  if (message.type === "color") {
    applyColor(message.kind, message.value);
    return;
  }
  if (message.type === "command" && message.name === "get") {
    const now = current();
    lastHtml = now.html;
    lastText = now.text;
    post({ type: "content", html: now.html, text: now.text });
    return;
  }
  if (message.type === "command" && (message.name === "undo" || message.name === "redo")) {
    runHistory(message.name);
    return;
  }
  if (message.type === "media") {
    insertMedia(message.kind, message.url, message.mime);
    return;
  }
  if (message.type === "signature") {
    if (Array.isArray(message.signatures) && message.html === "" && message.text === "") {
      paintSignatureSelect(message.signatures);
      return;
    }
    if (Array.isArray(message.signatures)) {
      paintSignatureSelect(message.signatures);
    }
    if (message.html !== "" || message.text !== "") {
      insertSignature(format === "plain" ? message.text : message.html);
    }
  }
});

bindColors();
document.addEventListener("wheel", onWheelZoom, { passive: false, capture: true });
post({ type: "ready" });
