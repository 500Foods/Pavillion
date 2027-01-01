/* Reading pane. The basic header is the subject, the sender, and the date.
   HTML loads from htmlUrl in the sandboxed frame. The core stamps the pane
   id into that URL. Other tabs fill when they are selected. */

import { createHtmlPane, setMailMessagePaint } from "../common/htmlpane.js";
import { lastWatchdogOp, noteWatchdogOp } from "../watchdog/beat.js";
import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { createTable } from "../common/table.js";
import { openColumnChooser } from "../common/column-chooser.js";
import { clampWidth } from "../common/column-widths.js";
import { dbNavigator, mountBar, navTarget, paintFooterNav } from "../common/module-bar.js";
import { saveListExport } from "../common/list-export.js";
import { formatInstant } from "../formats.js";
import { prettyHtml } from "./pretty-html.js";

const SELECT_MESSAGE = "Select a message.";
const KNOWN_REMOTE = "Remote images are blocked.";
const UNKNOWN_REMOTE =
  "Remote content blocked for your protection. Loading it may reveal your IP address and confirm that you've opened this message.";

const VIEWS = [
  ["message", "Message", "mail.tab.message"],
  ["plain", "Plain", "mail.tab.plain"],
  ["translate", "Translate", "mail.tab.translate"],
  ["attachments", "Attachments", "mail.tab.attachments"],
  ["header", "Header", "mail.tab.header"],
  ["source", "Source", "mail.tab.source"],
];

const TAB_ZOOM = {
  message: "mailDetail",
  translate: "mailDetail",
  plain: "mailPlain",
  attachments: "mailAttachments",
  header: "mailHeader",
  source: "mailSource",
};

const TAB_ZOOM_LABEL = {
  mailDetail: "Message zoom",
  mailPlain: "Plain zoom",
  mailAttachments: "Attachments zoom",
  mailHeader: "Header zoom",
  mailSource: "Source zoom",
};

function tabForMessage(htmlUrl) {
  return htmlUrl !== "" ? "message" : "plain";
}

export function paneIdFromHtmlUrl(url) {
  if (typeof url !== "string" || !url.startsWith("pav-html://")) {
    return "";
  }
  const rest = url.slice("pav-html://".length);
  const slash = rest.indexOf("/");
  if (slash <= 0) {
    return "";
  }
  return rest.slice(0, slash);
}

function addressText(list) {
  if (!Array.isArray(list)) {
    return "";
  }
  const parts = [];
  for (const item of list) {
    if (!item || typeof item !== "object") {
      continue;
    }
    const name = typeof item.name === "string" ? item.name : "";
    const email = typeof item.email === "string" ? item.email : "";
    if (name !== "" && email !== "") {
      parts.push(`${name} <${email}>`);
    } else if (name !== "") {
      parts.push(name);
    } else if (email !== "") {
      parts.push(email);
    }
  }
  return parts.join(", ");
}

function linkHost(url) {
  try {
    return new URL(url).host.toLowerCase();
  } catch {
    return "";
  }
}

function hostMismatch(url, text) {
  const shown = typeof text === "string" ? text.trim() : "";
  if (!/^https?:\/\//i.test(shown) || !/^https?:\/\//i.test(url)) {
    return false;
  }
  const a = linkHost(shown);
  const b = linkHost(url);
  return a !== "" && b !== "" && a !== b;
}

function linkDialogText(url, text) {
  if (!hostMismatch(url, text)) {
    return url;
  }
  return `${url}\nThis link says it goes to ${text.trim()}`;
}

function showAttachment(part) {
  if (!part || typeof part !== "object") {
    return false;
  }
  const mime = typeof part.mime === "string" ? part.mime.toLowerCase() : "";
  const disposition = typeof part.disposition === "string" ? part.disposition.toLowerCase() : "";
  if (mime.startsWith("multipart/")) {
    return false;
  }
  if ((mime === "text/plain" || mime === "text/html") && disposition !== "attachment") {
    return false;
  }
  return true;
}

function groupDigits(text) {
  const [whole, frac] = String(text).split(".");
  const grouped = whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",");
  return frac != null ? `${grouped}.${frac}` : grouped;
}

export function formatAttachSize(size) {
  if (!Number.isInteger(size) || size < 0) {
    return "";
  }
  if (size < 1024) {
    return `${groupDigits(size)} b`;
  }
  if (size < 1024 * 1024) {
    const kb = size / 1024;
    const shown = Number.isInteger(kb) ? String(kb) : kb.toFixed(1);
    return `${groupDigits(shown)} kb`;
  }
  const mb = size / (1024 * 1024);
  const shown = Number.isInteger(mb) ? String(mb) : mb.toFixed(2);
  return `${groupDigits(shown)} mb`;
}

function formatLoadTime(ms) {
  const sec = Math.max(0, ms) / 1000;
  if (sec < 10) {
    return `Message loaded in ${sec.toFixed(1)}s`;
  }
  return `Message loaded in ${Math.round(sec)}s`;
}

/* Shorten a hover URL in the middle so the start and the end stay. A missing
   width leaves the full address, which is what the reader tests read. */
export function fitFooterUrl(url, width, measure) {
  const text = typeof url === "string" ? url : "";
  if (!(width > 0) || typeof measure !== "function" || measure(text) <= width) {
    return text;
  }
  const mark = "...";
  if (measure(mark) >= width || text.length < 2) {
    return mark;
  }
  let lo = 1;
  let hi = text.length - 1;
  let best = mark;
  while (lo <= hi) {
    const keep = Math.floor((lo + hi) / 2);
    const left = Math.ceil(keep / 2);
    const right = Math.floor(keep / 2);
    const next = `${text.slice(0, left)}${mark}${text.slice(text.length - right)}`;
    if (measure(next) <= width) {
      best = next;
      lo = keep + 1;
    } else {
      hi = keep - 1;
    }
  }
  return best;
}

function measureFooterText(node, text) {
  const doc = node && node.ownerDocument;
  const view = doc && doc.defaultView;
  if (!view || typeof view.getComputedStyle !== "function") {
    return text.length;
  }
  const canvas = measureFooterText.canvas || (measureFooterText.canvas = doc.createElement("canvas"));
  const ctx = canvas.getContext && canvas.getContext("2d");
  if (!ctx) {
    return text.length;
  }
  const style = view.getComputedStyle(node);
  ctx.font = style.font || `${style.fontSize} ${style.fontFamily}`;
  return ctx.measureText(text).width;
}

function readingWpmOf(value) {
  return Number.isInteger(value) && value >= 50 && value <= 1000 ? value : 250;
}

function messageStats(record, wpm) {
  const parts = [];
  const words = Number.isSafeInteger(record.wordCount) && record.wordCount > 0 ? record.wordCount : 0;
  const files = Array.isArray(record.files) ? record.files.length : 0;
  const rate = readingWpmOf(wpm);
  if (Number.isSafeInteger(record.size) && record.size > 0) {
    parts.push(formatAttachSize(record.size));
  }
  if (words === 1) {
    parts.push("1 word");
  } else if (words > 1) {
    parts.push(`${groupDigits(words)} words`);
  }
  if (files === 1) {
    parts.push("1 file");
  } else if (files > 1) {
    parts.push(`${groupDigits(files)} files`);
  }
  if (Number.isInteger(record.readingGrade) && record.readingGrade > 0) {
    parts.push(`Grade ${record.readingGrade}`);
  }
  if (words > 0) {
    parts.push(`${Math.max(1, Math.ceil(words / rate))}m`);
  }
  return parts.join(" · ");
}

function attachIconKey(mime) {
  const type = typeof mime === "string" ? mime.toLowerCase() : "";
  if (type.startsWith("image/")) {
    return "mail.attach.image";
  }
  if (type === "application/pdf") {
    return "mail.attach.pdf";
  }
  if (type.includes("spreadsheet") || type.includes("excel") || type === "text/csv") {
    return "mail.attach.sheet";
  }
  if (type.includes("zip") || type.includes("compressed") || type.includes("tar") || type.includes("gzip")) {
    return "mail.attach.archive";
  }
  if (type.startsWith("audio/")) {
    return "mail.attach.audio";
  }
  if (type.startsWith("video/")) {
    return "mail.attach.video";
  }
  if (type.startsWith("text/")) {
    return "mail.attach.text";
  }
  return "tab.file";
}

const ATTACH_FIELDS = ["preview", "sizeText", "name", "mime"];
const ATTACH_ORDER_OLD = ["preview", "name", "mime", "sizeText"];

function rowidFromUrl(url) {
  if (typeof url !== "string") {
    return "";
  }
  const match = /\/(\d+)(?:\?|$)/.exec(url);
  return match ? match[1] : "";
}

function cidUrl(rowid, cid) {
  if (rowid === "" || typeof cid !== "string" || cid === "") {
    return "";
  }
  return `pav-cid://${rowid}/${encodeURIComponent(cid)}`;
}

function raFromMessageId(id) {
  if (typeof id !== "string" || !id.startsWith("msg:")) {
    return "";
  }
  const rest = id.slice(4);
  const cut = rest.indexOf(":");
  return cut > 0 ? rest.slice(0, cut) : "";
}

function blobUrl(raId, hash) {
  if (typeof raId !== "string" || raId === "" || typeof hash !== "string" || !/^[0-9a-f]{64}$/.test(hash)) {
    return "";
  }
  return `pav-blob://localhost/${encodeURIComponent(raId)}/${hash}`;
}

function isImageMime(mime) {
  return typeof mime === "string" && mime.toLowerCase().startsWith("image/");
}

function isSvgMime(mime) {
  return typeof mime === "string" && mime.toLowerCase() === "image/svg+xml";
}

function markSvg(img, mime) {
  if (img && isSvgMime(mime)) {
    img.classList.add("mail-reader-svg");
  }
}

function isExecutableAttach(mime, name) {
  const type = typeof mime === "string" ? mime.toLowerCase() : "";
  const file = typeof name === "string" ? name.toLowerCase() : "";
  if (type === "application/x-executable" || type === "application/x-msdownload"
    || type === "application/javascript" || type === "text/javascript"
    || type === "application/java-archive") {
    return true;
  }
  return /\.(exe|bat|cmd|com|scr|js|jar|msi|sh|desktop|appimage)$/.test(file);
}

function attachRows(parts, rowid, raId) {
  const rows = [];
  if (!Array.isArray(parts)) {
    return rows;
  }
  for (const part of parts) {
    if (!showAttachment(part)) {
      continue;
    }
    const name = typeof part.name === "string" && part.name !== "" ? part.name : "Attachment";
    const mime = typeof part.mime === "string" ? part.mime : "";
    const cid = typeof part.cid === "string" ? part.cid : "";
    const hash = typeof part.blobId === "string" ? part.blobId : "";
    const preview = isImageMime(mime) ? (blobUrl(raId, hash) || cidUrl(rowid, cid)) : cidUrl(rowid, cid);
    const disposition = typeof part.disposition === "string" ? part.disposition : "";
    rows.push({
      id: typeof part.partId === "string" && part.partId !== "" ? part.partId : String(rows.length),
      name,
      mime,
      size: Number.isInteger(part.size) ? part.size : 0,
      sizeText: formatAttachSize(Number.isInteger(part.size) ? part.size : 0),
      preview,
      disposition,
      group: disposition.toLowerCase() === "attachment" ? "Attachments" : "Embedded Content",
    });
  }
  return rows;
}

function httpUrl(url) {
  return typeof url === "string" && (url.startsWith("https://") || url.startsWith("http://"));
}

function toolButton(doc, className, label, iconKey) {
  const button = doc.createElement("button");
  button.type = "button";
  button.className = className;
  button.setAttribute("aria-label", label);
  const icon = iconNode(iconKey, { documentRef: doc, icons: appliedIcons() });
  if (icon) {
    icon.draggable = false;
    icon.setAttribute("draggable", "false");
    button.append(icon);
  }
  return button;
}

export function createMailReader(pane, options = {}) {
  const doc = pane.ownerDocument || globalThis.document;
  const api = options.api || {};
  const confirm = typeof options.confirm === "function" ? options.confirm : () => Promise.resolve(false);
  const onTab = typeof options.onTab === "function" ? options.onTab : () => {};
  const hostServices = options.hostServices && typeof options.hostServices === "object" ? options.hostServices : {};

  const root = doc.createElement("div");
  root.className = "mail-reader";
  const footer = options.footer;
  const status = doc.createElement(footer ? "span" : "p");
  const stats = footer ? doc.createElement("span") : null;
  let attachNav = null;
  let attachSelected = "";
  let attachOpenGroups = new Set(["Attachments"]);
  function paintMessageFooter() {
    if (!footer) {
      return;
    }
    footer.classList.remove("pav-navigator");
    footer.classList.add("pav-module-footer", "pav-detail-footer", "mail-detail-footer");
    status.className = "mail-footer-info";
    status.setAttribute("role", "status");
    stats.className = "mail-footer-stats";
    stats.title = "Size, word count, attachments, estimated English reading grade, and reading time.";
    footer.replaceChildren(status, stats);
  }
  let footerWatch = null;
  if (footer) {
    paintMessageFooter();
    if (typeof ResizeObserver === "function") {
      footerWatch = new ResizeObserver(() => {
        if (hoverUrl !== "") {
          paintFooterLeft();
        }
      });
      footerWatch.observe(footer);
    }
  }

  const top = doc.createElement("div");
  top.className = "mail-reader-top";
  const tools = doc.createElement("div");
  tools.className = "mail-reader-tools";
  const headerTools = options.headerTools !== false;
  const composeTools = options.composeTools === true;
  const revealMore = options.revealMore === true;
  if (!headerTools) {
    tools.hidden = true;
  }
  const revealBtn = toolButton(doc, "mail-reader-reveal", "Cc, Bcc, and Reply-To", "mail.reveal");
  revealBtn.setAttribute("aria-expanded", "false");
  const ownTab = toolButton(doc, "mail-reader-own-tab", "Open in a tab", "mail.ownTab");
  if (options.ownTab === false) {
    ownTab.hidden = true;
  } else {
    ownTab.addEventListener("click", () => {
      if (typeof options.onOwnTab === "function") {
        options.onOwnTab();
      }
    });
  }
  const palette = toolButton(doc, "mail-reader-palette", "Actions", "mail.palette");
  palette.addEventListener("click", () => {
    if (typeof options.onActions === "function") {
      options.onActions(palette);
    }
  });
  tools.append(revealBtn, ownTab, palette);
  const composeBar = doc.createElement("div");
  composeBar.className = "mail-reader-compose";
  function composeLaunch(className, label, iconKey) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = className;
    button.setAttribute("aria-label", label);
    const icon = iconNode(iconKey, { documentRef: doc, icons: appliedIcons() });
    if (icon) {
      icon.draggable = false;
      icon.setAttribute("draggable", "false");
      const slot = doc.createElement("span");
      slot.className = "tab-icon";
      slot.setAttribute("aria-hidden", "true");
      slot.append(icon);
      button.append(slot);
    }
    const text = doc.createElement("span");
    text.textContent = label;
    button.append(text);
    return button;
  }
  const newBtn = composeLaunch("mail-reader-new", "New", "mail.toolbar.new");
  const replyBtn = composeLaunch("mail-reader-reply", "Reply", "mail.toolbar.reply");
  const replyAllBtn = composeLaunch("mail-reader-reply-all", "Reply all", "mail.toolbar.replyAll");
  const forwardBtn = composeLaunch("mail-reader-forward", "Forward", "mail.toolbar.forward");
  const forwardAttachBtn = composeLaunch("mail-reader-forward-attach", "Forward as attachment", "mail.toolbar.forwardAttach");
  replyBtn.disabled = true;
  replyAllBtn.disabled = true;
  forwardBtn.disabled = true;
  forwardAttachBtn.disabled = true;
  composeBar.append(newBtn, replyBtn, replyAllBtn, forwardBtn, forwardAttachBtn);
  if (!composeTools) {
    composeBar.hidden = true;
  }
  function paintCompose() {
    const on = composeTools && messageId !== "" && !(current && current.isDraft === true);
    replyBtn.disabled = !on;
    replyAllBtn.disabled = !on;
    forwardBtn.disabled = !on;
    forwardAttachBtn.disabled = !on;
  }
  function startCompose(mode) {
    if (typeof options.onCompose !== "function") {
      return;
    }
    if (mode === "new") {
      options.onCompose(mode, messageId);
      return;
    }
    if (messageId !== "") {
      options.onCompose(mode, messageId);
    }
  }
  newBtn.addEventListener("click", () => startCompose("new"));
  replyBtn.addEventListener("click", () => startCompose("reply"));
  replyAllBtn.addEventListener("click", () => startCompose("reply_all"));
  forwardBtn.addEventListener("click", () => startCompose("forward"));
  forwardAttachBtn.addEventListener("click", () => startCompose("forward_attach"));

  const head = doc.createElement("header");
  head.className = "mail-reader-head";
  const subject = doc.createElement("h2");
  subject.className = "mail-reader-subject";
  const from = doc.createElement("p");
  from.className = "mail-reader-from";
  const date = doc.createElement("p");
  date.className = "mail-reader-date";
  const more = doc.createElement("dl");
  more.className = "mail-reader-more";
  more.hidden = true;
  const photoBtn = doc.createElement("button");
  photoBtn.type = "button";
  photoBtn.className = "mail-reader-photo";
  photoBtn.setAttribute("aria-label", "Contact photo");
  photoBtn.disabled = true;
  const photoImg = doc.createElement("img");
  photoImg.className = "mail-reader-photo-img";
  photoImg.alt = "";
  photoImg.hidden = true;
  const photoEmpty = doc.createElement("i");
  photoEmpty.className = "icon fa-solid fa-user fa-fw";
  photoEmpty.classList.add("mail-reader-photo-empty");
  photoEmpty.setAttribute("aria-hidden", "true");
  photoBtn.append(photoImg, photoEmpty);
  const copy = doc.createElement("div");
  copy.className = "mail-reader-copy";
  copy.append(subject, from, date, more);
  head.append(photoBtn, copy);
  let photoContactId = "";
  photoBtn.addEventListener("click", () => {
    if (photoContactId !== "" && typeof options.onOpenContact === "function") {
      options.onOpenContact(photoContactId);
    }
  });
  const side = doc.createElement("div");
  side.className = "mail-reader-side";
  const themeBtn = toolButton(doc, "mail-reader-theme", "Light message", "mail.theme.sun");
  const trustBtn = toolButton(doc, "mail-reader-trust", "Trust this message", "mail.trust");
  trustBtn.setAttribute("aria-pressed", "false");
  const printBtn = toolButton(doc, "mail-reader-print", "Print", "mail.print");
  side.append(themeBtn, trustBtn, printBtn);
  top.append(tools, composeBar, head, side);

  const tabs = doc.createElement("div");
  tabs.className = "button-bar mail-reader-tabs";
  tabs.setAttribute("role", "tablist");
  const tabButtons = {};
  for (const [id, label, iconKey] of VIEWS) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "mail-reader-tab";
    button.dataset.view = id;
    const icon = iconNode(iconKey, { documentRef: doc, icons: appliedIcons() });
    if (icon) {
      icon.draggable = false;
      icon.setAttribute("draggable", "false");
      const slot = doc.createElement("span");
      slot.className = "tab-icon";
      slot.setAttribute("aria-hidden", "true");
      slot.append(icon);
      button.append(slot);
    }
    const text = doc.createElement("span");
    text.textContent = label;
    button.append(text);
    button.setAttribute("role", "tab");
    button.setAttribute("aria-selected", "false");
    tabs.append(button);
    tabButtons[id] = button;
  }
  const zoom = doc.createElement("label");
  zoom.className = "mail-reader-zoom";
  zoom.dataset.zoom = "mailDetail";
  const zoomInput = doc.createElement("input");
  zoomInput.type = "range";
  zoomInput.min = "0.05";
  zoomInput.max = "5";
  zoomInput.step = "0.05";
  zoomInput.value = "1";
  zoomInput.setAttribute("aria-label", "Message zoom");
  const zoomValue = doc.createElement("span");
  zoomValue.className = "zoom-value";
  zoomValue.textContent = "100%";
  zoom.append(zoomInput, zoomValue);
  tabs.append(zoom);

  const remoteRow = doc.createElement("div");
  remoteRow.className = "mail-reader-remote-row";
  remoteRow.hidden = true;
  const banner = doc.createElement("p");
  banner.className = "mail-reader-remote";
  banner.hidden = true;
  banner.textContent = KNOWN_REMOTE;
  const loadBtn = doc.createElement("button");
  loadBtn.type = "button";
  loadBtn.className = "mail-reader-load-remote";
  loadBtn.textContent = "Load";
  const rememberBtn = doc.createElement("button");
  rememberBtn.type = "button";
  rememberBtn.className = "mail-reader-remember-remote";
  rememberBtn.textContent = "Remember";
  rememberBtn.hidden = true;
  const remoteActions = doc.createElement("div");
  remoteActions.className = "mail-reader-remote-actions";
  const cancelBtn = doc.createElement("button");
  cancelBtn.type = "button";
  cancelBtn.className = "mail-reader-cancel-remote";
  cancelBtn.textContent = "Cancel";
  cancelBtn.hidden = true;
  const acceptBtn = doc.createElement("button");
  acceptBtn.type = "button";
  acceptBtn.className = "mail-reader-accept-remote";
  acceptBtn.textContent = "Accept";
  acceptBtn.hidden = true;
  const alwaysBtn = doc.createElement("button");
  alwaysBtn.type = "button";
  alwaysBtn.className = "mail-reader-always-remote";
  alwaysBtn.textContent = "Always";
  alwaysBtn.hidden = true;
  const bookPick = doc.createElement("select");
  bookPick.className = "mail-reader-remote-book";
  bookPick.setAttribute("aria-label", "Address book");
  bookPick.hidden = true;
  remoteActions.append(loadBtn, rememberBtn, cancelBtn, acceptBtn, alwaysBtn, bookPick);
  remoteRow.append(banner, remoteActions);

  const files = doc.createElement("div");
  files.className = "mail-reader-files";
  files.setAttribute("role", "tabpanel");
  const noHtml = doc.createElement("p");
  noHtml.className = "mail-reader-nohtml";
  noHtml.setAttribute("role", "tabpanel");
  noHtml.hidden = true;
  noHtml.textContent = "This message has no HTML.";
  const noPlain = doc.createElement("p");
  noPlain.className = "mail-reader-noplain";
  noPlain.setAttribute("role", "tabpanel");
  noPlain.hidden = true;
  noPlain.textContent = "This message has no plain text.";
  const noFiles = doc.createElement("p");
  noFiles.className = "mail-reader-nofiles";
  noFiles.hidden = true;
  noFiles.textContent = "No attachments.";

  const body = doc.createElement("div");
  body.className = "mail-reader-body";
  const frameHost = doc.createElement("div");
  frameHost.className = "mail-reader-frame-host";
  frameHost.setAttribute("role", "tabpanel");
  const text = doc.createElement("div");
  text.className = "mail-reader-text";
  text.setAttribute("role", "tabpanel");
  const headerHost = doc.createElement("div");
  headerHost.className = "mail-reader-header";
  headerHost.setAttribute("role", "tabpanel");
  const sourceHost = doc.createElement("div");
  sourceHost.className = "mail-reader-source";
  sourceHost.setAttribute("role", "tabpanel");
  const sourceBar = doc.createElement("div");
  sourceBar.className = "mail-reader-source-bar";
  sourceBar.hidden = true;
  const saveEml = doc.createElement("button");
  saveEml.type = "button";
  saveEml.className = "mail-reader-save-eml";
  saveEml.textContent = "Save .eml";
  sourceBar.append(saveEml);
  const imageStrip = doc.createElement("div");
  imageStrip.className = "mail-reader-images";
  imageStrip.hidden = true;
  const previewDialog = doc.createElement("div");
  previewDialog.className = "mail-reader-preview-dialog";
  previewDialog.hidden = true;
  previewDialog.setAttribute("role", "dialog");
  previewDialog.setAttribute("aria-modal", "true");
  const previewImg = doc.createElement("img");
  previewImg.alt = "";
  previewImg.draggable = false;
  previewImg.setAttribute("draggable", "false");
  const previewName = doc.createElement("p");
  previewName.className = "mail-reader-preview-name";
  const previewClose = toolButton(doc, "mail-reader-preview-close", "Close", "ui.cancel");
  previewDialog.append(previewClose, previewImg, previewName);
  previewDialog.addEventListener("click", (event) => {
    if (event.target === previewDialog) {
      closePreview();
    }
  });
  body.append(frameHost, imageStrip, text, headerHost, sourceBar, sourceHost);
  const threadBefore = doc.createElement("div");
  threadBefore.className = "mail-thread";
  threadBefore.hidden = true;
  const threadAfter = doc.createElement("div");
  threadAfter.className = "mail-thread";
  threadAfter.hidden = true;
  let attachClickAt = 0;
  let attachClickId = "";
  function attachRowFromEvent(event) {
    const target = event.target instanceof Element ? event.target : null;
    const rowEl = target ? (target.closest(".tabulator-row") || target.closest("tr[data-attach-id]")) : null;
    if (!rowEl || rowEl.classList.contains("tabulator-group") || !current || !Array.isArray(current.files)) {
      return null;
    }
    const id = rowEl.dataset.rowId || rowEl.dataset.attachId || "";
    return current.files.find((item) => item.id === id) || null;
  }
  function openAttachFromPointer(row) {
    if (!row) {
      return;
    }
    selectAttach(row.id);
    void openAttachRow(row);
  }
  files.addEventListener("click", (event) => {
    const row = attachRowFromEvent(event);
    if (!row) {
      return;
    }
    const now = Date.now();
    if (row.id === attachClickId && now - attachClickAt < 400) {
      attachClickAt = 0;
      attachClickId = "";
      openAttachFromPointer(row);
      return;
    }
    attachClickAt = now;
    attachClickId = row.id;
  }, true);
  files.addEventListener("dblclick", (event) => {
    const row = attachRowFromEvent(event);
    if (!row) {
      return;
    }
    event.preventDefault();
    attachClickAt = 0;
    attachClickId = "";
    openAttachFromPointer(row);
  }, true);
  root.append(threadBefore, top, tabs, remoteRow, noHtml, noPlain, files, noFiles);
  if (!footer) {
    root.append(status);
  }
  root.append(body, threadAfter);

  let notice = "";
  let coverLoading = false;
  let loadStarted = 0;
  let loadLabel = "";
  let hoverUrl = "";
  let readingWpm = 250;
  let attachScale = { width: 1, font: 1 };
  function leftFooter() {
    if (notice) {
      return notice;
    }
    if (hoverUrl) {
      return hoverUrl;
    }
    return loadLabel;
  }
  function setStatus(message) {
    notice = message;
    if (!footer) {
      status.className = message === SELECT_MESSAGE ? "mail-reader-empty" : "mail-reader-status";
      status.hidden = !message;
    }
    if (!footer) {
      status.textContent = message || "";
      return;
    }
    paintFooterLeft();
  }

  function paintFooterLeft() {
    const text = leftFooter();
    const hover = hoverUrl !== "" && text === hoverUrl;
    status.title = hover ? hoverUrl : "";
    if (!hover) {
      status.textContent = text;
      return;
    }
    const width = status.clientWidth;
    status.textContent = fitFooterUrl(hoverUrl, width, (sample) => measureFooterText(status, sample));
  }

  function paintStats() {
    if (!stats) {
      return;
    }
    /* The cover holds the footer still until it starts to fade out. */
    if (coverLoading) {
      return;
    }
    if (!current) {
      stats.textContent = "";
      return;
    }
    stats.textContent = messageStats(current, readingWpm);
  }

  function onLoading(active) {
    coverLoading = active;
    if (!active && loadStarted > 0) {
      loadLabel = formatLoadTime(Date.now() - loadStarted);
      loadStarted = 0;
      hoverUrl = "";
    }
    paintStats();
    setStatus(notice);
  }

  function onHover(href) {
    hoverUrl = typeof href === "string" ? href : "";
    if (hoverUrl.startsWith("pav-link://") && current) {
      const match = /^pav-link:\/\/([^/]+)\/(\d+)$/.exec(hoverUrl);
      if (match && match[1] === current.paneId) {
        const index = Number(match[2]);
        if (Number.isInteger(index) && index >= 0 && index < current.links.length) {
          hoverUrl = current.links[index];
        }
      }
    }
    setStatus(notice);
  }

  const paneWidget = createHtmlPane(frameHost, {
    ...(footer ? { onLoading, coverFrom: body, coverTo: footer } : {}),
    onHover,
    onLoad(active) {
      if (!active && lastWatchdogOp() === "message open") {
        noteWatchdogOp("idle");
      }
    },
  });
  let generation = 0;
  let current = null;
  let fetching = false;
  let view = "message";
  let messageId = "";
  let threaded = false;
  let loadingRemote = false;
  let trusted = false;
  let storedTheme = null;
  let stopEvents = null;
  const editors = {
    plain: { host: text, view: null, token: 0, lang: "plain" },
    header: { host: headerHost, view: null, token: 0, lang: "header" },
    source: { host: sourceHost, view: null, token: 0, lang: "html" },
  };
  let attachTable = null;
  let openedUrl = "";

  function dropEditor(slot) {
    slot.token += 1;
    if (slot.view) {
      slot.view.destroy();
      slot.view = null;
    }
  }

  function dropEditors() {
    dropEditor(editors.plain);
    dropEditor(editors.header);
    dropEditor(editors.source);
  }

  function dropTable() {
    if (attachTable) {
      attachTable.destroy();
      attachTable = null;
    }
    attachSelected = "";
    files.replaceChildren();
  }

  function attachIds() {
    if (attachTable && typeof attachTable.ids === "function") {
      return attachTable.ids();
    }
    return current && Array.isArray(current.files) ? current.files.map((row) => row.id) : [];
  }

  function paintAttachNav() {
    if (attachNav) {
      paintFooterNav(attachNav, attachIds(), attachSelected);
    }
    if (footer) {
      const has = attachSelected !== "" && attachIds().includes(attachSelected);
      const canSaveAll = Boolean(current && Array.isArray(current.files) && current.files.some((row) => row.group === "Attachments"));
      for (const button of footer.querySelectorAll("[data-attach-action]")) {
        button.disabled = button.dataset.attachAction === "saveAll" ? !canSaveAll : !has;
      }
    }
  }

  function selectedAttach() {
    if (!current || !Array.isArray(current.files)) {
      return null;
    }
    return current.files.find((row) => row.id === attachSelected) || null;
  }

  function closePreview() {
    previewDialog.hidden = true;
    previewImg.removeAttribute("src");
    previewName.textContent = "";
  }

  function mountPreview() {
    const host = doc.querySelector(".pav-root") || doc.body;
    if (previewDialog.parentNode !== host) {
      host.append(previewDialog);
    }
  }

  function openPreview(row) {
    if (!row || !row.preview) {
      return;
    }
    mountPreview();
    previewImg.src = row.preview;
    previewImg.classList.toggle("mail-reader-svg", isSvgMime(row.mime));
    previewName.textContent = row.name;
    previewDialog.hidden = false;
    previewClose.focus();
  }

  async function saveAllAttach() {
    const dialog = hostServices.dialog;
    if (messageId === "" || !api.attachment || typeof api.attachment.saveAll !== "function") {
      return;
    }
    if (!dialog || typeof dialog.open !== "function") {
      setStatus("Save is not available.");
      return;
    }
    try {
      const destDir = await dialog.open({ directory: true, title: "Save all attachments" });
      if (typeof destDir !== "string" || destDir === "") {
        return;
      }
      await api.attachment.saveAll({ messageId, destDir });
    } catch (err) {
      setStatus(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function saveSelectedAttach() {
    const row = selectedAttach();
    const dialog = hostServices.dialog;
    if (!row || messageId === "" || !api.attachment || typeof api.attachment.save !== "function") {
      return;
    }
    if (!dialog || typeof dialog.save !== "function") {
      setStatus("Save is not available.");
      return;
    }
    try {
      const path = await dialog.save({ title: "Save attachment", defaultPath: row.name });
      if (typeof path !== "string" || path === "") {
        return;
      }
      await api.attachment.save({ messageId, partId: typeof row.id === "string" ? row.id : String(row.id ?? ""), destPath: path });
    } catch (err) {
      setStatus(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  let attachOpenAt = 0;
  let attachOpenId = "";

  async function openAttachRow(row) {
    if (!row || messageId === "") {
      return;
    }
    const now = Date.now();
    const id = typeof row.id === "string" ? row.id : String(row.id ?? "");
    if (id !== "" && id === attachOpenId && now - attachOpenAt < 50) {
      return;
    }
    attachOpenAt = now;
    attachOpenId = id;
    if (isImageMime(row.mime) && row.preview) {
      openPreview(row);
      return;
    }
    if (isExecutableAttach(row.mime, row.name)) {
      const ok = await confirm({
        text: `${row.name} can run programs on this computer. Open it?`,
        okLabel: "Open",
      });
      if (!ok) {
        return;
      }
    }
    if (!api.attachment || typeof api.attachment.open !== "function") {
      return;
    }
    try {
      await api.attachment.open({ messageId, partId: typeof row.id === "string" ? row.id : String(row.id ?? "") });
    } catch (err) {
      setStatus(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  function openSelectedAttach() {
    return openAttachRow(selectedAttach());
  }

  async function saveRawMessage() {
    const dialog = hostServices.dialog;
    if (messageId === "" || !api.message || typeof api.message.raw !== "function") {
      return;
    }
    if (!dialog || typeof dialog.save !== "function") {
      setStatus("Save is not available.");
      return;
    }
    try {
      await api.message.raw({ id: messageId });
      const path = await dialog.save({ title: "Save .eml", defaultPath: "message.eml" });
      if (typeof path !== "string" || path === "") {
        return;
      }
      await api.message.raw({ id: messageId, destPath: path });
    } catch (err) {
      setStatus(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  function paintImageStrip() {
    imageStrip.replaceChildren();
    const rows = current && Array.isArray(current.files) ? current.files.filter((row) =>
      isImageMime(row.mime) && String(row.disposition || "").toLowerCase() === "attachment" && row.preview) : [];
    if (rows.length === 0) {
      imageStrip.hidden = true;
      return;
    }
    imageStrip.hidden = false;
    for (const row of rows) {
      const figure = doc.createElement("figure");
      figure.className = "mail-reader-image";
      const img = doc.createElement("img");
      img.src = row.preview;
      img.alt = "";
      markSvg(img, row.mime);
      const caption = doc.createElement("figcaption");
      caption.textContent = row.name;
      figure.append(img, caption);
      figure.addEventListener("click", () => openPreview(row));
      imageStrip.append(figure);
    }
  }

  function selectAttach(id) {
    attachSelected = typeof id === "string" ? id : "";
    if (attachTable && typeof attachTable.select === "function") {
      attachTable.select(attachSelected);
    }
    for (const row of files.querySelectorAll("tr[data-attach-id]")) {
      row.classList.toggle("tabulator-selected", row.dataset.attachId === attachSelected);
    }
    paintAttachNav();
  }

  function navigateAttach(action) {
    const page = (action === "pagePrev" || action === "pageNext") && attachTable && typeof attachTable.pageCount === "function"
      ? attachTable.pageCount()
      : 1;
    const id = navTarget(attachIds(), attachSelected, action, page);
    if (id) {
      selectAttach(id);
    }
  }

  async function exportAttach(format) {
    const rows = (current && current.files ? current.files : []).map((row) => ({
      name: row.name,
      mime: row.mime,
      sizeText: row.sizeText,
    }));
    try {
      await saveListExport(api, options.hostServices, "attachments", format, rows,
        ["name", "mime", "sizeText"],
        ["Filename", "Type", "Size"]);
    } catch (err) {
      setStatus(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  function paintReaderFooter() {
    if (!footer) {
      return;
    }
    if (view === "attachments" && current) {
      footer.replaceChildren();
      footer.classList.remove("pav-detail-footer", "mail-detail-footer");
      footer.classList.add("pav-navigator");
      attachNav = mountBar(footer, dbNavigator({
        label: "Attachment navigation",
        noun: "attachment",
        onRefresh: () => {
          if (messageId) {
            const id = messageId;
            messageId = "";
            void openMessage(id);
          }
        },
        onNav: navigateAttach,
        menu: options.menu || { open() {} },
        onExport: (format) => void exportAttach(format),
        middle: [
          { action: "refresh", iconKey: "module.refresh", label: "Reload" },
          { action: "save", iconKey: "module.save", label: "Save", onClick: () => void saveSelectedAttach() },
          { action: "open", iconKey: "module.open", label: "Open", onClick: () => void openSelectedAttach() },
          { action: "saveAll", iconKey: "module.saveAll", label: "Save all", onClick: () => void saveAllAttach() },
          { action: "export", iconKey: "module.export", label: "Export" },
          { action: "settings", iconKey: "module.settings", label: "Settings" },
        ],
      }, doc));
      for (const button of footer.querySelectorAll("[data-module-action='save'], [data-module-action='open'], [data-module-action='saveAll']")) {
        button.dataset.attachAction = button.dataset.moduleAction;
      }
      if (!attachSelected && current.files.length > 0) {
        const first = current.files.find((row) => row.group === "Attachments") || current.files[0];
        attachSelected = first.id;
      }
      paintAttachNav();
      return;
    }
    attachNav = null;
    paintMessageFooter();
    paintStats();
    setStatus(notice);
  }

  /* jsdom has no layout and the reader tests read this node's text. The window
     mounts a read-only CodeMirror view of the same text. */
  function showCode(slot, value) {
    let docText = typeof value === "string" ? value : "";
    if (slot.lang === "html") {
      docText = prettyHtml(docText);
    }
    const host = slot.host;
    if (typeof navigator !== "undefined" && /jsdom/i.test(navigator.userAgent)) {
      dropEditor(slot);
      host.textContent = docText;
      return;
    }
    const token = slot.token + 1;
    slot.token = token;
    if (slot.view) {
      const have = slot.view.state.doc.toString();
      if (have !== docText) {
        slot.view.dispatch({
          changes: { from: 0, to: slot.view.state.doc.length, insert: docText },
        });
      }
      return;
    }
    host.replaceChildren();
    const lang = slot.lang;
    Promise.all([
      import("@codemirror/state"),
      import("@codemirror/view"),
      import("@codemirror/language"),
      lang === "html" ? import("@codemirror/lang-html") : Promise.resolve(null),
    ]).then(([{ EditorState }, { EditorView }, language, htmlMod]) => {
      if (token !== slot.token || host.hidden || !host.isConnected) {
        return;
      }
      const extensions = [
        EditorView.lineWrapping,
        EditorView.editable.of(false),
        EditorState.readOnly.of(true),
        EditorView.theme({
          "&": {
            height: "100%",
            backgroundColor: "transparent",
          },
          "&.cm-focused": {
            outline: "none",
          },
          ".cm-content": {
            caretColor: "transparent",
          },
        }),
      ];
      if (lang === "html" && htmlMod) {
        extensions.unshift(htmlMod.html());
        extensions.push(language.syntaxHighlighting(language.defaultHighlightStyle, { fallback: true }));
      }
      slot.view = new EditorView({
        parent: host,
        state: EditorState.create({
          doc: docText,
          extensions,
        }),
      });
    }).catch(() => {
      if (token !== slot.token) {
        return;
      }
      host.textContent = docText;
    });
  }

  function previewCell(cell) {
    const row = cell.getRow().getData();
    const wrap = doc.createElement("span");
    wrap.className = "mail-reader-preview";
    if (row.preview) {
      const img = doc.createElement("img");
      img.src = row.preview;
      img.alt = "";
      img.draggable = false;
      img.setAttribute("draggable", "false");
      markSvg(img, row.mime);
      wrap.append(img);
    } else {
      const icon = iconNode(attachIconKey(row.mime), { documentRef: doc, icons: appliedIcons() });
      if (icon) {
        icon.draggable = false;
        icon.setAttribute("draggable", "false");
        wrap.append(icon);
      }
    }
    return wrap;
  }

  function attachHidden() {
    const raw = typeof options.tableHidden === "function" ? options.tableHidden("attachments") : [];
    if (!Array.isArray(raw)) {
      return [];
    }
    return raw.filter((field) => ATTACH_FIELDS.includes(field));
  }

  function attachWidths() {
    const raw = typeof options.tableWidths === "function" ? options.tableWidths("attachments") : {};
    return raw && typeof raw === "object" ? raw : {};
  }

  function sameOrder(left, right) {
    return Array.isArray(left) && left.length === right.length && left.every((field, index) => field === right[index]);
  }

  function attachOrder(cols) {
    const raw = typeof options.tableOrder === "function" ? options.tableOrder("attachments") : [];
    if (!Array.isArray(raw) || raw.length === 0 || sameOrder(raw, ATTACH_ORDER_OLD)) {
      if (sameOrder(raw, ATTACH_ORDER_OLD)) {
        if (typeof options.saveTableOrder === "function") {
          options.saveTableOrder("attachments", ATTACH_FIELDS.slice());
        }
        if (typeof options.saveTableWidths === "function") {
          const kept = { ...attachWidths() };
          delete kept.name;
          delete kept.mime;
          options.saveTableWidths("attachments", kept);
        }
      }
      return cols;
    }
    const rank = new Map();
    raw.forEach((field, index) => {
      if (!rank.has(field)) {
        rank.set(field, index);
      }
    });
    return [...cols].sort((a, b) => (rank.has(a.field) ? rank.get(a.field) : 1000) - (rank.has(b.field) ? rank.get(b.field) : 1000));
  }

  function chooseAttachColumns(anchor) {
    openColumnChooser(anchor, {
      label: "Attachment columns",
      placement: "below-right",
      columns: [
        { field: "preview", title: "Preview" },
        { field: "sizeText", title: "Size" },
        { field: "name", title: "Filename" },
        { field: "mime", title: "Type" },
      ],
      hidden: attachHidden(),
      onChange(hidden, field) {
        const next = (hidden || []).filter((name) => ATTACH_FIELDS.includes(name));
        if (field === null) {
          if (typeof options.saveTableWidths === "function") {
            options.saveTableWidths("attachments", {});
          }
          if (typeof options.saveTableOrder === "function") {
            options.saveTableOrder("attachments", []);
          }
        }
        if (typeof options.saveTableHidden === "function") {
          options.saveTableHidden("attachments", next);
        }
        if (attachTable) {
          for (const name of ATTACH_FIELDS) {
            attachTable.setColumnVisible(name, !next.includes(name));
          }
        }
      },
    });
  }

  function paintAttachScale() {
    if (attachTable && typeof attachTable.setScale === "function") {
      attachTable.setScale(attachScale.width, attachScale.font);
    }
    if (attachTable && typeof attachTable.refit === "function") {
      void attachTable.refit();
    }
  }

  function showAttachTable(rows) {
    dropTable();
    if (typeof navigator !== "undefined" && /jsdom/i.test(navigator.userAgent)) {
      const table = doc.createElement("table");
      const head = doc.createElement("tr");
      for (const title of ["Preview", "Size", "Filename", "Type"]) {
        const th = doc.createElement("th");
        th.textContent = title;
        head.append(th);
      }
      table.append(head);
      for (const group of ["Attachments", "Embedded Content"]) {
        const members = rows.filter((row) => row.group === group);
        if (members.length === 0) {
          continue;
        }
        const header = doc.createElement("tr");
        header.dataset.attachGroup = group;
        const cell = doc.createElement("td");
        cell.colSpan = 4;
        const wrap = doc.createElement("span");
        wrap.className = "pav-group";
        const label = doc.createElement("span");
        label.className = "pav-group-label";
        label.textContent = group;
        const num = doc.createElement("span");
        num.className = "pav-group-count";
        num.textContent = groupDigits(members.length);
        wrap.append(label, num);
        cell.append(wrap);
        header.append(cell);
        header.addEventListener("click", () => {
          if (attachOpenGroups.has(group)) {
            attachOpenGroups.delete(group);
          } else {
            attachOpenGroups.add(group);
          }
          showAttachTable(rows);
        });
        table.append(header);
        if (!attachOpenGroups.has(group)) {
          continue;
        }
        for (const row of members) {
          const tr = doc.createElement("tr");
          tr.dataset.attachId = row.id;
          tr.addEventListener("click", () => selectAttach(row.id));
          tr.addEventListener("dblclick", () => {
            selectAttach(row.id);
            void openAttachRow(row);
          });
          const preview = doc.createElement("td");
          preview.textContent = row.preview !== "" ? "preview" : "icon";
          const size = doc.createElement("td");
          size.textContent = row.sizeText;
          const name = doc.createElement("td");
          name.textContent = row.name;
          const mime = doc.createElement("td");
          mime.textContent = row.mime;
          tr.append(preview, size, name, mime);
          table.append(tr);
        }
      }
      files.append(table);
      if (!attachSelected) {
        const first = rows.find((row) => row.group === "Attachments") || rows[0];
        if (first) {
          selectAttach(first.id);
        } else {
          paintAttachNav();
        }
      } else {
        paintAttachNav();
      }
      return;
    }
    const columns = attachOrder([
        {
          title: "Preview",
          field: "preview",
          headerSort: false,
          formatter: previewCell,
          width: 72,
          visible: true,
        },
        {
          title: "Size",
          field: "sizeText",
          width: 88,
          visible: true,
          sorter: (_a, _b, aRow, bRow) => (aRow.getData().size || 0) - (bRow.getData().size || 0),
        },
        { title: "Filename", field: "name", visible: true },
        { title: "Type", field: "mime", widthGrow: 1, visible: true },
      ]);
    const saved = attachWidths();
    const hidden = new Set(attachHidden());
    const shown = (field) => !hidden.has(field);
    attachTable = createTable(files, {
      id: "attachments",
      columns: columns.map((column) => {
        const next = { ...column, visible: shown(column.field) };
        if (column.field === "preview") {
          next.width = saved.preview || 72;
          if (saved.preview) {
            next.lockWidth = true;
          }
        }
        if (column.field === "sizeText") {
          next.width = saved.sizeText || 88;
          if (saved.sizeText) {
            next.lockWidth = true;
          }
        }
        return next;
      }),
      data: rows,
      rowId: "id",
      groupBy: "group",
      groupHeader: (value, count) => {
        const wrap = doc.createElement("span");
        wrap.className = "pav-group";
        const toggle = doc.createElement("span");
        toggle.className = "pav-group-toggle";
        toggle.setAttribute("aria-hidden", "true");
        const chevron = iconNode("ui.disclosure", { documentRef: doc, icons: appliedIcons() });
        if (chevron) {
          chevron.setAttribute("aria-hidden", "true");
          toggle.append(chevron);
        }
        const label = doc.createElement("span");
        label.className = "pav-group-label pav-group-title";
        label.textContent = value;
        const num = doc.createElement("span");
        num.className = "pav-group-count";
        num.textContent = groupDigits(count);
        wrap.append(toggle, label, num);
        return wrap;
      },
      groupOrder: () => ["Attachments", "Embedded Content"],
      closedGroups: ["Embedded Content"],
      select: true,
      indicator: true,
      onIndicatorHeader: chooseAttachColumns,
      onRowClick: (row) => selectAttach(typeof row.id === "string" ? row.id : String(row.id ?? "")),
      onRowDblClick: (row) => {
        const id = typeof row.id === "string" ? row.id : String(row.id ?? "");
        selectAttach(id);
        void openAttachRow(current && Array.isArray(current.files)
          ? current.files.find((item) => item.id === id) || row
          : row);
      },
      onRender: () => paintAttachNav(),
      onColumnResized(field, width) {
        if (typeof options.saveTableWidths !== "function") {
          return;
        }
        const kept = clampWidth(width);
        if (kept === null) {
          return;
        }
        options.saveTableWidths("attachments", { ...attachWidths(), [field]: kept });
      },
      onColumnMoved(order) {
        if (typeof options.saveTableOrder === "function") {
          options.saveTableOrder("attachments", order);
        }
      },
    });
    paintAttachScale();
    if (!attachSelected) {
      const first = rows.find((row) => row.group === "Attachments") || rows[0];
      if (first) {
        selectAttach(first.id);
      }
    } else if (attachSelected) {
      attachTable.select(attachSelected);
      paintAttachNav();
    }
  }

  function fetchText(url) {
    return Promise.resolve()
      .then(() => fetch(url))
      .then((res) => {
        if (!res || res.ok !== true) {
          throw new Error("missing");
        }
        return res.text();
      });
  }

  function mount() {
    if (!root.isConnected) {
      pane.replaceChildren(root);
    }
  }

  function selectTab(name) {
    for (const [id, button] of Object.entries(tabButtons)) {
      const on = id === name;
      button.setAttribute("aria-selected", on ? "true" : "false");
      button.tabIndex = on ? 0 : -1;
    }
    const key = TAB_ZOOM[name] || "mailDetail";
    zoom.dataset.zoom = key;
    zoomInput.setAttribute("aria-label", TAB_ZOOM_LABEL[key] || "Message zoom");
  }

  function paintTrust() {
    trustBtn.setAttribute("aria-pressed", trusted ? "true" : "false");
  }

  function appTheme() {
    const root = doc.querySelector(".pav-root");
    if (root && root.dataset.theme === "light") {
      return "light";
    }
    if (doc.documentElement && doc.documentElement.dataset.pavTheme === "light") {
      return "light";
    }
    return "dark";
  }

  function messageScheme() {
    return storedTheme === "light" || storedTheme === "dark" ? storedTheme : appTheme();
  }

  function paintThemeButton() {
    const dark = messageScheme() === "dark";
    const key = dark ? "mail.theme.sun" : "mail.theme.moon";
    themeBtn.setAttribute("aria-label", dark ? "Light message" : "Dark message");
    themeBtn.replaceChildren();
    const icon = iconNode(key, { documentRef: doc, icons: appliedIcons() });
    if (icon) {
      icon.draggable = false;
      icon.setAttribute("draggable", "false");
      themeBtn.append(icon);
    }
  }

  function paintMessageTheme() {
    const light = messageScheme() === "light";
    setMailMessagePaint(light ? { fg: "#000000", bg: "#ffffff" } : { fg: "#ffffff", bg: "#000000" });
    paintThemeButton();
    if (typeof paneWidget.postView === "function") {
      paneWidget.postView();
    }
  }

  function loadMessageTheme() {
    if (!api.prefs || typeof api.prefs.get !== "function") {
      paintMessageTheme();
      return;
    }
    Promise.resolve()
      .then(() => api.prefs.get())
      .then((prefs) => {
        const theme = prefs && prefs.mail ? prefs.mail.messageTheme : null;
        storedTheme = theme === "light" || theme === "dark" ? theme : null;
        readingWpm = readingWpmOf(prefs && prefs.mail ? prefs.mail.readingWpm : 250);
        paintMessageTheme();
        paintStats();
      })
      .catch(() => {
        paintMessageTheme();
      });
  }

  function askPrint(url) {
    if (typeof url !== "string" || !url.startsWith("pav-html:")) {
      return;
    }
    if (typeof hostServices.printUrl === "function") {
      hostServices.printUrl(url);
    }
  }

  function printTab(tab) {
    if (!api.message || typeof api.message.print !== "function" || messageId === "") {
      return;
    }
    const mine = generation;
    Promise.resolve()
      .then(() => api.message.print({ id: messageId, tab }))
      .then((data) => {
        if (mine !== generation || !current) {
          return;
        }
        askPrint(data && typeof data.url === "string" ? data.url : "");
      })
      .catch(() => {});
  }

  function ensureFetched(key, urlKey) {
    if (typeof current[key] === "string") {
      return Promise.resolve(current[key]);
    }
    const url = current[urlKey];
    if (typeof url !== "string" || url === "") {
      return Promise.resolve("");
    }
    return fetchText(url).then((value) => {
      current[key] = value;
      return value;
    }).catch(() => {
      if (key !== "headerText") {
        return "";
      }
      return Promise.resolve()
        .then(() => api.message.get({ ...getArgs(current.remoteLoaded === true), headers: true }))
        .then(() => fetchText(url))
        .then((value) => {
          current[key] = value;
          return value;
        })
        .catch(() => "");
    });
  }

  function printOpen() {
    if (!current) {
      return;
    }
    if ((view === "message" || view === "translate") && current.htmlUrl !== "" && typeof paneWidget.printUrl === "function") {
      askPrint(paneWidget.printUrl());
      return;
    }
    if (view === "plain" || view === "attachments" || view === "header" || view === "source") {
      printTab(view);
      return;
    }
    printTab("plain");
  }

  function getArgs(allowRemote) {
    const args = { id: messageId, allowRemote: allowRemote === true };
    if (trusted) {
      args.trusted = true;
    }
    return args;
  }

  function setEmpty(message = SELECT_MESSAGE) {
    current = null;
    fetching = false;
    view = "message";
    messageId = "";
    paintCompose();
    loadStarted = 0;
    loadLabel = "";
    hoverUrl = "";
    loadingRemote = false;
    trusted = false;
    paintTrust();
    selectTab("message");
    top.hidden = true;
    tabs.hidden = true;
    remoteRow.classList.remove("is-switching", "is-unknown");
    remoteRow.hidden = true;
    banner.hidden = true;
    cancelBtn.hidden = true;
    acceptBtn.hidden = true;
    alwaysBtn.hidden = true;
    bookPick.hidden = true;
    loadBtn.hidden = false;
    rememberBtn.hidden = true;
    paintPhotoSlot("", "");
    attachOpenGroups = new Set(["Attachments"]);
    dropTable();
    files.hidden = true;
    noHtml.hidden = true;
    noPlain.hidden = true;
    noFiles.hidden = true;
    paintMessageFooter();
    if (stats) {
      stats.textContent = "";
    }
    dropEditors();
    text.textContent = "";
    text.hidden = true;
    headerHost.textContent = "";
    headerHost.hidden = true;
    sourceHost.textContent = "";
    sourceHost.hidden = true;
    sourceBar.hidden = true;
    imageStrip.hidden = true;
    closePreview();
    frameHost.hidden = true;
    body.hidden = true;
    clearThread();
    openedUrl = "";
    more.hidden = true;
    revealBtn.setAttribute("aria-expanded", revealMore ? "true" : "false");
    setRemoteBusy(false);
    selectTab("message");
    paneWidget.clear();
    setStatus(message);
    noteWatchdogOp("idle");
  }

  function addField(title, value) {
    if (typeof value !== "string" || value === "") {
      return;
    }
    const term = doc.createElement("dt");
    term.textContent = title;
    const desc = doc.createElement("dd");
    desc.textContent = value;
    more.append(term, desc);
  }

  function fillPlain() {
    if (current.textOmitted === true) {
      dropEditor(editors.plain);
      text.hidden = true;
      noPlain.hidden = false;
      noPlain.textContent = "This message is too large to show as plain text.";
      return;
    }
    if (current.plain === "") {
      dropEditor(editors.plain);
      text.hidden = true;
      noPlain.hidden = false;
      noPlain.textContent = "This message has no plain text.";
      return;
    }
    noPlain.hidden = true;
    text.hidden = false;
    showCode(editors.plain, current.plain);
  }

  function fillAttachments() {
    if (current.files.length === 0) {
      dropTable();
      files.hidden = true;
      noFiles.hidden = false;
      return;
    }
    noFiles.hidden = true;
    files.hidden = false;
    showAttachTable(current.files);
  }

  function fillFetched(slot, key, urlKey, failText) {
    const mine = generation;
    if (typeof current[key] === "string") {
      showCode(slot, current[key]);
      return;
    }
    const url = current[urlKey];
    if (typeof url !== "string" || url === "") {
      showCode(slot, "");
      return;
    }
    slot.host.textContent = "";
    fetchText(url)
      .then((value) => {
        if (mine !== generation || !current) {
          return;
        }
        current[key] = value;
        if ((key === "headerText" && view === "header") || (key === "sourceText" && view === "source")) {
          showCode(slot, value);
        }
      })
      .catch(() => {
        if (mine !== generation || !current || slot.host.hidden) {
          return;
        }
        if (key !== "headerText") {
          setStatus(failText);
          return;
        }
        Promise.resolve()
          .then(() => api.message.get({ ...getArgs(current.remoteLoaded === true), headers: true }))
          .then(() => fetchText(url))
          .then((value) => {
            if (mine !== generation || !current) {
              return;
            }
            current[key] = value;
            if (view === "header") {
              showCode(slot, value);
            }
          })
          .catch(() => {
            if (mine !== generation || slot.host.hidden) {
              return;
            }
            setStatus(failText);
          });
      });
  }

  function applyView() {
    if (!current) {
      return;
    }
    setStatus("");
    const letter = (view === "message" || view === "translate") && current.htmlUrl !== "";
    const plain = view === "plain";
    const attachments = view === "attachments";
    const header = view === "header";
    const source = view === "source";
    selectTab(view);
    frameHost.hidden = !letter;
    text.hidden = !plain;
    headerHost.hidden = !header;
    sourceHost.hidden = !source;
    sourceBar.hidden = !source;
    if (view === "message") {
      paintImageStrip();
    } else {
      imageStrip.hidden = true;
    }
    body.hidden = !(letter || plain || header || source || (view === "message" && !imageStrip.hidden));
    noHtml.hidden = !((view === "message" || view === "translate") && current.htmlUrl === "");
    noPlain.hidden = true;
    files.hidden = true;
    noFiles.hidden = true;
    paintRemoteBar();
    onTab();
    paintReaderFooter();
    if (letter) {
      if (openedUrl !== current.htmlUrl) {
        paneWidget.openUrl(current.htmlUrl, { htmlBytes: current.htmlBytes });
        openedUrl = current.htmlUrl;
      }
      return;
    }
    if (lastWatchdogOp() === "message open") {
      noteWatchdogOp("idle");
    }
    openedUrl = "";
    paneWidget.clear();
    if (plain) {
      fillPlain();
      return;
    }
    if (attachments) {
      fillAttachments();
      paintReaderFooter();
      return;
    }
    if (header) {
      fillFetched(editors.header, "headerText", "headerUrl", "Could not open the header.");
      return;
    }
    if (source) {
      fillFetched(editors.source, "sourceText", "sourceUrl", "Could not open the source.");
    }
  }

  function paint(data) {
    const record = data && typeof data === "object" ? data : {};
    const htmlUrl = typeof record.htmlUrl === "string" && record.htmlUrl.startsWith("pav-html:") ? record.htmlUrl : "";
    const links = Array.isArray(record.links) ? record.links.filter((item) => typeof item === "string") : [];
    const linkText = Array.isArray(record.linkText) ? record.linkText.map((item) => (typeof item === "string" ? item : "")) : [];
    top.hidden = false;
    tabs.hidden = false;
    head.hidden = false;
    subject.textContent = typeof record.subject === "string" && record.subject !== "" ? record.subject : "(No subject)";
    from.textContent = addressText(record.from);
    date.textContent = formatInstant(record.date, "datetime");
    more.replaceChildren();
    addField("Cc", addressText(record.cc));
    addField("Bcc", addressText(record.bcc));
    addField("Reply-To", addressText(record.replyTo));
    if (revealMore) {
      more.hidden = more.childElementCount === 0;
      revealBtn.setAttribute("aria-expanded", "true");
    } else {
      more.hidden = true;
      revealBtn.setAttribute("aria-expanded", "false");
    }
    attachOpenGroups = new Set(["Attachments"]);
    dropTable();
    hoverUrl = "";
    loadingRemote = false;
    setRemoteBusy(false);
    const headerUrl = typeof record.headerUrl === "string" && record.headerUrl.startsWith("pav-html:") ? record.headerUrl : "";
    const sourceUrl = typeof record.sourceUrl === "string" && record.sourceUrl.startsWith("pav-html:") ? record.sourceUrl : "";
    const rowid = rowidFromUrl(htmlUrl) || rowidFromUrl(headerUrl) || rowidFromUrl(sourceUrl);
    dropEditors();
    openedUrl = "";
    current = {
      htmlUrl,
      htmlBytes: typeof record.htmlBytes === "number" && Number.isFinite(record.htmlBytes) ? record.htmlBytes : 0,
      paneId: paneIdFromHtmlUrl(htmlUrl),
      links,
      linkText,
      plain: typeof record.text === "string" ? record.text : "",
      text: typeof record.text === "string" ? record.text : "",
      size: Number.isSafeInteger(record.size) ? record.size : 0,
      wordCount: Number.isSafeInteger(record.wordCount) ? record.wordCount : 0,
      readingGrade: Number.isInteger(record.readingGrade) ? record.readingGrade : null,
      textOmitted: record.textOmitted === true,
      headerUrl,
      sourceUrl,
      files: attachRows(record.attachments, rowid, raFromMessageId(typeof record.id === "string" ? record.id : messageId)),
      hasRemote: record.hasRemote === true,
      remoteLoaded: record.remoteLoaded === true,
      isDraft: record.isDraft === true,
      from: Array.isArray(record.from) ? record.from : [],
      remember: false,
      matches: [],
      unknownSender: false,
      barReady: false,
      remoteDismissed: false,
      askBook: false,
    };
    if (typeof record.id === "string" && record.id !== "") {
      messageId = record.id;
    }
    void paintContactPhoto();
    paintCompose();
    /* Choosing a message opens Message when it has HTML, and Plain when it does not. */
    view = tabForMessage(htmlUrl);
    applyView();
    paintStats();
  }

  function fail(mine, error) {
    if (mine !== generation) {
      return;
    }
    setEmpty(error && error.code === "network"
      ? "The mail server is not reachable. This message is not stored on this computer."
      : "Could not open that message.");
  }

  revealBtn.addEventListener("click", () => {
    const openMore = more.hidden;
    more.hidden = !openMore;
    revealBtn.setAttribute("aria-expanded", openMore ? "true" : "false");
  });

  tabs.addEventListener("click", (event) => {
    const button = event.target.closest("button.mail-reader-tab");
    if (!button || !current) {
      return;
    }
    const next = button.dataset.view;
    if (!next || next === view || !tabButtons[next]) {
      return;
    }
    view = next;
    applyView();
  });

  themeBtn.addEventListener("click", () => {
    const next = messageScheme() === "dark" ? "light" : "dark";
    storedTheme = next;
    paintMessageTheme();
    if (!api.prefs || typeof api.prefs.set !== "function") {
      return;
    }
    Promise.resolve()
      .then(() => api.prefs.set({ mail: { messageTheme: next } }))
      .catch(() => {});
  });

  printBtn.addEventListener("click", () => {
    printOpen();
  });

  trustBtn.addEventListener("click", () => {
    const mine = generation;
    if (!current || messageId === "") {
      return;
    }
    if (!api.message || typeof api.message.get !== "function") {
      return;
    }
    trusted = !trusted;
    paintTrust();
    const keepRemote = current.remoteLoaded === true;
    Promise.resolve()
      .then(() => api.message.get(getArgs(keepRemote)))
      .then((data) => {
        if (mine !== generation || !current) {
          return;
        }
        if (typeof data.htmlUrl === "string" && data.htmlUrl.startsWith("pav-html:")) {
          current.htmlUrl = data.htmlUrl;
          current.paneId = paneIdFromHtmlUrl(data.htmlUrl);
        }
        if (typeof data.htmlBytes === "number" && Number.isFinite(data.htmlBytes)) {
          current.htmlBytes = data.htmlBytes;
        }
        if (Array.isArray(data.links)) {
          current.links = data.links.filter((item) => typeof item === "string");
        }
        if (Array.isArray(data.linkText)) {
          current.linkText = data.linkText.map((item) => (typeof item === "string" ? item : ""));
        }
        current.hasRemote = data.hasRemote === true;
        current.remoteLoaded = data.remoteLoaded === true;
        if (Array.isArray(data.attachments)) {
          const rowid = rowidFromUrl(current.htmlUrl) || rowidFromUrl(current.headerUrl) || rowidFromUrl(current.sourceUrl);
          current.files = attachRows(data.attachments, rowid, raFromMessageId(messageId));
          dropTable();
        }
        paintStats();
        openedUrl = "";
        applyView();
      })
      .catch(() => {
        if (mine !== generation) {
          return;
        }
        trusted = !trusted;
        paintTrust();
        setStatus("Could not open that message.");
      });
  });

  function firstFromEmail(list) {
    if (!Array.isArray(list) || list.length === 0) {
      return "";
    }
    const email = list[0] && typeof list[0].email === "string" ? list[0].email.trim() : "";
    return email;
  }

  function firstFromName(list) {
    const email = firstFromEmail(list);
    const name = Array.isArray(list) && list[0] && typeof list[0].name === "string" ? list[0].name.trim() : "";
    return name !== "" ? name : email;
  }

  function paintRemoteBar() {
    const showRemote =
      current &&
      (view === "message" || view === "translate") &&
      current.hasRemote === true &&
      current.remoteLoaded !== true &&
      current.remoteDismissed !== true &&
      current.barReady === true;
    remoteRow.classList.remove("is-switching");
    remoteRow.hidden = !showRemote;
    banner.hidden = !showRemote;
    if (!showRemote) {
      remoteRow.classList.remove("is-unknown");
      loadBtn.hidden = false;
      rememberBtn.hidden = true;
      cancelBtn.hidden = true;
      acceptBtn.hidden = true;
      alwaysBtn.hidden = true;
      bookPick.hidden = true;
      return;
    }
    const unknown = current.unknownSender === true;
    remoteRow.classList.toggle("is-unknown", unknown);
    banner.textContent = unknown ? UNKNOWN_REMOTE : KNOWN_REMOTE;
    loadBtn.hidden = unknown;
    rememberBtn.hidden = unknown || current.remember !== true;
    cancelBtn.hidden = !unknown;
    acceptBtn.hidden = !unknown;
    alwaysBtn.hidden = !unknown;
    bookPick.hidden = !unknown || current.askBook !== true;
  }

  function setRemoteBusy(busy) {
    loadBtn.disabled = busy;
    rememberBtn.disabled = busy;
    cancelBtn.disabled = busy;
    acceptBtn.disabled = busy;
    alwaysBtn.disabled = busy;
    bookPick.disabled = busy;
  }

  function mailboxAddress(value) {
    const text = String(value ?? "").trim();
    const start = text.lastIndexOf("<");
    const end = start >= 0 ? text.indexOf(">", start + 1) : -1;
    if (start >= 0 && end > start + 1) {
      return text.slice(start + 1, end).trim();
    }
    return text;
  }

  function contactPhotoUrl(card, raId) {
    const photos = card && card.photos;
    if (!photos || typeof photos !== "object") {
      return "";
    }
    for (const item of Object.values(photos)) {
      const blob = item && typeof item.blobId === "string" ? item.blobId : "";
      if (blob !== "" && typeof raId === "string" && raId !== "") {
        return `pav-blob://localhost/${encodeURIComponent(raId)}/${encodeURIComponent(blob)}`;
      }
    }
    return "";
  }

  function paintPhotoSlot(url, contactId) {
    photoContactId = typeof contactId === "string" ? contactId : "";
    photoBtn.disabled = photoContactId === "";
    if (url !== "") {
      photoImg.src = url;
      photoImg.hidden = false;
      photoEmpty.hidden = true;
    } else {
      photoImg.removeAttribute("src");
      photoImg.hidden = true;
      photoEmpty.hidden = false;
    }
  }

  async function paintContactPhoto() {
    const mine = generation;
    paintPhotoSlot("", "");
    if (!current) {
      return;
    }
    const matches = await matchingContacts(firstFromEmail(current.from));
    if (mine !== generation) {
      return;
    }
    const row = matches[0];
    if (!row || typeof row.id !== "string") {
      return;
    }
    paintPhotoSlot("", row.id);
    if (!api.contact || typeof api.contact.get !== "function") {
      return;
    }
    try {
      const reply = await api.contact.get({ id: row.id });
      if (mine !== generation) {
        return;
      }
      paintPhotoSlot(contactPhotoUrl(reply && reply.card, reply && reply.raId), row.id);
    } catch {
      if (mine === generation) {
        paintPhotoSlot("", row.id);
      }
    }
  }

  async function matchingContacts(email) {
    if (email === "" || !api.contact || typeof api.contact.list !== "function") {
      return [];
    }
    const reply = await api.contact.list({ offset: 0, limit: 10000 });
    const rows = Array.isArray(reply && reply.contacts) ? reply.contacts : [];
    const want = mailboxAddress(email).toLowerCase();
    return rows.filter((row) => Array.isArray(row.emails) && row.emails.some((item) => mailboxAddress(item).toLowerCase() === want));
  }

  async function senderAllowsRemote(fromList) {
    const matches = await matchingContacts(firstFromEmail(fromList));
    return matches.some((row) => row.allowRemote === true);
  }

  async function paintRemember() {
    if (!current || current.hasRemote !== true || current.remoteLoaded === true) {
      if (current) {
        current.barReady = true;
        current.unknownSender = false;
        current.remember = false;
      }
      paintRemoteBar();
      return;
    }
    try {
      const matches = await matchingContacts(firstFromEmail(current.from));
      current.matches = matches;
      current.remember = matches.length > 0 && matches.every((row) => row.allowRemote !== true);
      current.unknownSender = matches.length === 0;
    } catch {
      current.remember = false;
      current.unknownSender = false;
    }
    current.barReady = true;
    paintRemoteBar();
  }

  rememberBtn.addEventListener("click", () => {
    const mine = generation;
    const matches = current && Array.isArray(current.matches) ? current.matches : [];
    if (!api.contact || typeof api.contact.allowRemote !== "function" || matches.length === 0) {
      return;
    }
    rememberBtn.disabled = true;
    Promise.resolve()
      .then(async () => {
        for (const row of matches) {
          await api.contact.allowRemote({ id: row.id, allow: true });
        }
        if (mine !== generation) {
          return;
        }
        rememberBtn.hidden = true;
        loadBtn.click();
      })
      .catch(() => {
        if (mine === generation) {
          setStatus("Could not remember that sender.");
        }
      })
      .finally(() => {
        rememberBtn.disabled = false;
      });
  });

  function loadRemote() {
    const mine = generation;
    const id = messageId;
    if (!current || id === "" || loadingRemote || current.remoteLoaded === true) {
      return;
    }
    if (!api.message || typeof api.message.get !== "function") {
      return;
    }
    loadingRemote = true;
    setRemoteBusy(true);
    Promise.resolve()
      .then(() => api.message.get(getArgs(true)))
      .then((data) => {
        if (mine !== generation || !current) {
          return;
        }
        loadingRemote = false;
        setRemoteBusy(false);
        if (!data || data.remoteLoaded !== true) {
          setStatus("Could not load remote images.");
          return;
        }
        current.remoteLoaded = true;
        if (typeof data.htmlUrl === "string" && data.htmlUrl.startsWith("pav-html:")) {
          current.htmlUrl = data.htmlUrl;
          current.paneId = paneIdFromHtmlUrl(data.htmlUrl);
        }
        if (typeof data.htmlBytes === "number" && Number.isFinite(data.htmlBytes)) {
          current.htmlBytes = data.htmlBytes;
        }
        if (Array.isArray(data.links)) {
          current.links = data.links.filter((item) => typeof item === "string");
        }
        if (Array.isArray(data.linkText)) {
          current.linkText = data.linkText.map((item) => (typeof item === "string" ? item : ""));
        }
        if (Array.isArray(data.attachments)) {
          const rowid = rowidFromUrl(current.htmlUrl) || rowidFromUrl(current.headerUrl) || rowidFromUrl(current.sourceUrl);
          current.files = attachRows(data.attachments, rowid, raFromMessageId(messageId));
          dropTable();
        }
        paintStats();
        openedUrl = "";
        applyView();
      })
      .catch(() => {
        if (mine !== generation) {
          return;
        }
        loadingRemote = false;
        setRemoteBusy(false);
        setStatus("Could not load remote images.");
      });
  }

  loadBtn.addEventListener("click", () => {
    loadRemote();
  });
  acceptBtn.addEventListener("click", () => {
    loadRemote();
  });
  cancelBtn.addEventListener("click", () => {
    if (!current) {
      return;
    }
    current.remoteDismissed = true;
    paintRemoteBar();
  });

  async function booksForMessage() {
    const ra = raFromMessageId(messageId);
    if (ra === "" || !api.addressbook || typeof api.addressbook.list !== "function") {
      return [];
    }
    const reply = await api.addressbook.list();
    const books = Array.isArray(reply && reply.books) ? reply.books : [];
    return books.filter((book) => book && typeof book.id === "string" && book.id !== "" && book.raId === ra);
  }

  function fillBookPick(books) {
    bookPick.replaceChildren();
    const blank = doc.createElement("option");
    blank.value = "";
    blank.textContent = "Choose a book";
    bookPick.append(blank);
    for (const book of books) {
      const option = doc.createElement("option");
      option.value = book.id;
      option.textContent = typeof book.name === "string" && book.name !== "" ? book.name : book.id;
      bookPick.append(option);
    }
  }

  async function saveAlways(bookId) {
    const mine = generation;
    const email = current ? firstFromEmail(current.from) : "";
    const name = current ? firstFromName(current.from) : "";
    if (!current || bookId === "" || email === "" || !api.contact || typeof api.contact.save !== "function") {
      setStatus("Could not save that sender.");
      return;
    }
    setRemoteBusy(true);
    try {
      const reply = await api.contact.save({
        bookId,
        card: {
          "@type": "Card",
          name: { full: name },
          emails: { "e-work": { address: email, contexts: { work: true } } },
        },
      });
      if (mine !== generation) {
        return;
      }
      if (!reply || typeof reply.id !== "string" || reply.id === "") {
        setStatus("Could not save that sender.");
        return;
      }
      if (api.contact.allowRemote) {
        await api.contact.allowRemote({ id: reply.id, allow: true });
      }
      if (mine !== generation) {
        return;
      }
      current.unknownSender = false;
      current.remember = false;
      loadRemote();
    } catch {
      if (mine === generation) {
        setStatus("Could not save that sender.");
      }
    } finally {
      if (mine === generation) {
        setRemoteBusy(false);
      }
    }
  }

  alwaysBtn.addEventListener("click", () => {
    const mine = generation;
    if (!current || current.unknownSender !== true) {
      return;
    }
    setRemoteBusy(true);
    Promise.resolve()
      .then(() => booksForMessage())
      .then((books) => {
        if (mine !== generation || !current) {
          return;
        }
        if (books.length === 0) {
          setStatus("Could not save that sender.");
          return;
        }
        if (books.length === 1) {
          return saveAlways(books[0].id);
        }
        fillBookPick(books);
        current.askBook = true;
        paintRemoteBar();
      })
      .catch(() => {
        if (mine === generation) {
          setStatus("Could not save that sender.");
        }
      })
      .finally(() => {
        if (mine === generation) {
          setRemoteBusy(false);
        }
      });
  });

  bookPick.addEventListener("change", () => {
    const bookId = bookPick.value;
    if (bookId === "") {
      return;
    }
    void saveAlways(bookId);
  });

  function onLink(payload) {
    const viewed = current;
    const mine = generation;
    if (!viewed || !payload || payload.paneId !== viewed.paneId || viewed.paneId === "" || viewed.paneId === "isolation") {
      return;
    }
    const index = payload.n;
    if (!Number.isInteger(index) || index < 0 || index >= viewed.links.length) {
      return;
    }
    const captured = viewed.links[index];
    const shown = Array.isArray(viewed.linkText) ? viewed.linkText[index] : "";
    const dialogText = linkDialogText(captured, shown);
    if (!httpUrl(captured)) {
      Promise.resolve(confirm({
        title: "This link is not opened",
        text: dialogText,
        okLabel: "Close",
      })).then(() => {}, () => {});
      return;
    }
    Promise.resolve(confirm({
      title: "Open this link?",
      text: dialogText,
      okLabel: "Open",
    })).then((yes) => {
      if (yes !== true || !api.link || typeof api.link.open !== "function") {
        return null;
      }
      return api.link.open({ url: captured });
    }, () => null).then((result) => result, () => {
      if (mine !== generation) {
        return;
      }
      setStatus("Could not open that link.");
    });
  }

  if (typeof api.on === "function") {
    stopEvents = api.on("link.clicked", onLink);
  }

  mount();
  saveEml.addEventListener("click", () => void saveRawMessage());
  previewClose.addEventListener("click", closePreview);
  function onPreviewKey(event) {
    if (event.key === "Escape" && !previewDialog.hidden) {
      event.preventDefault();
      closePreview();
    }
  }
  doc.addEventListener("keydown", onPreviewKey);

  setEmpty();
  loadMessageTheme();

  return {
    noteTheme() {
      paintMessageTheme();
    },
    noteZoom() {
      paintAttachScale();
      if (!current || frameHost.hidden) {
        return;
      }
      if (view !== "message" && view !== "translate") {
        return;
      }
      if (typeof paneWidget.postView === "function") {
        paneWidget.postView();
        return;
      }
      paneWidget.repaintZoom();
    },
    setAttachZoom(widthScale, fontScale) {
      attachScale = {
        width: Number.isFinite(widthScale) && widthScale > 0 ? widthScale : 1,
        font: Number.isFinite(fontScale) && fontScale > 0 ? fontScale : 1,
      };
      paintAttachScale();
    },
    open: openMessage,
    current() {
      return {
        messageId,
        subject: subject.textContent === "(No subject)" ? "" : subject.textContent,
        isDraft: Boolean(current && current.isDraft),
      };
    },
    setThreaded(on) {
      threaded = on === true;
      if (!threaded) {
        clearThread();
        return;
      }
      if (messageId !== "") {
        void loadThread(generation);
      }
    },
    stop() {
      generation += 1;
      if (typeof stopEvents === "function") {
        stopEvents();
      }
      stopEvents = null;
      if (footerWatch) {
        footerWatch.disconnect();
        footerWatch = null;
      }
      doc.removeEventListener("keydown", onPreviewKey);
      closePreview();
      previewDialog.remove();
      setEmpty();
    },
  };

  function wireOf(row) {
    const id = row && typeof row.id === "string" ? row.id : "";
    const raId = row && typeof row.raId === "string" ? row.raId : "";
    if (id === "") {
      return "";
    }
    return raId !== "" ? `msg:${raId}:${id}` : id;
  }

  function clearThread() {
    threadBefore.replaceChildren();
    threadAfter.replaceChildren();
    threadBefore.hidden = true;
    threadAfter.hidden = true;
  }

  function compactHeader(row) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "mail-thread-item";
    const from = doc.createElement("span");
    from.className = "mail-thread-from";
    from.textContent = typeof row.from === "string" ? row.from : "";
    const subject = doc.createElement("span");
    subject.className = "mail-thread-subject";
    subject.textContent = typeof row.subject === "string" && row.subject !== "" ? row.subject : "(No subject)";
    const date = doc.createElement("span");
    date.className = "mail-thread-date";
    date.textContent = formatInstant(row.receivedAt, "datetime");
    button.append(from, subject, date);
    button.addEventListener("click", () => {
      const wire = wireOf(row);
      const stored = typeof row.id === "string" ? row.id : "";
      if (wire === "" || typeof options.onThreadPick !== "function") {
        return;
      }
      options.onThreadPick(wire, stored, row);
    });
    return button;
  }

  function paintThread(messages) {
    clearThread();
    if (!threaded || !Array.isArray(messages) || messages.length < 2) {
      return;
    }
    let seen = false;
    for (const row of messages) {
      if (!row || typeof row !== "object") {
        continue;
      }
      const wire = wireOf(row);
      if (wire === messageId) {
        seen = true;
        continue;
      }
      (seen ? threadAfter : threadBefore).append(compactHeader(row));
    }
    threadBefore.hidden = threadBefore.childElementCount === 0;
    threadAfter.hidden = threadAfter.childElementCount === 0;
  }

  function loadThread(mine) {
    const on = threaded || (typeof options.threaded === "function" && options.threaded() === true);
    threaded = on;
    if (!on || messageId === "" || !api.message || typeof api.message.thread !== "function") {
      clearThread();
      return Promise.resolve();
    }
    const args = { id: messageId };
    const mailboxId = typeof options.mailboxId === "function" ? options.mailboxId() : "";
    if (typeof mailboxId === "string" && mailboxId !== "") {
      args.mailboxId = mailboxId;
    }
    return Promise.resolve()
      .then(() => api.message.thread(args))
      .then((data) => {
        if (mine !== generation) {
          return;
        }
        paintThread(data && Array.isArray(data.messages) ? data.messages : []);
      })
      .catch(() => {
        if (mine === generation) {
          clearThread();
        }
      });
  }

  function openMessage(id) {
      mount();
      const next = typeof id === "string" ? id : "";
      /* The same open message, or the same load still in flight, stays. */
      if (next !== "" && next === messageId && (current || fetching)) {
        return Promise.resolve();
      }
      const mine = generation + 1;
      generation = mine;
      messageId = next;
      trusted = false;
      paintTrust();
      if (next === "") {
        fetching = false;
        setEmpty();
        return Promise.resolve();
      }
      noteWatchdogOp("message open");
      if (!api.message || typeof api.message.get !== "function") {
        fetching = false;
        fail(mine);
        return Promise.resolve();
      }
      /* Keep the tab and fade the old frame. The footer keeps its text and
         stats until the cover starts to fade out. The cover starts with the
         remote-image line fade. That line keeps its space until the new
         message is painted. */
      current = null;
      loadStarted = Date.now();
      setRemoteBusy(true);
      noHtml.hidden = true;
      noPlain.hidden = true;
      noFiles.hidden = true;
      body.hidden = false;
      text.hidden = true;
      headerHost.hidden = true;
      sourceHost.hidden = true;
      sourceBar.hidden = true;
      imageStrip.hidden = true;
      closePreview();
      files.hidden = true;
      frameHost.hidden = false;
      paneWidget.prepare();
      if (!remoteRow.hidden) {
        remoteRow.classList.add("is-switching");
      }
      fetching = true;
      return Promise.resolve()
        .then(() => api.message.get({ id: next, allowRemote: false }))
        .then(async (data) => {
          if (mine !== generation) {
            return;
          }
          fetching = false;
          const allow = await senderAllowsRemote(data && data.from);
          if (mine !== generation) {
            return;
          }
          if (allow) {
            data = await api.message.get({ id: next, allowRemote: true });
            if (mine !== generation) {
              return;
            }
          }
          paint(data);
          await paintRemember();
          return loadThread(mine);
        })
        .catch((error) => {
          if (mine === generation) {
            fetching = false;
            noteWatchdogOp("idle");
          }
          fail(mine, error);
        });
  }
}
