/* Parent host for the sandboxed composer frame. Checks event.source and
   the message schema. Paints SunEditor icons after the kit swap and posts
   that HTML into the frame. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconNode, paintedKey } from "../common/icons/registry.js";
import { SUNEDITOR_ICON_NAMES } from "../common/icons/suneditor-defaults.js";
import { parseComposeMessage, parseComposeTheme } from "./schema.js";
import { composeStatsText, utf8Size } from "./stats.js";
import { fileCount, previewHtml } from "./attach.js";

export function composeFrameSrc() {
  return import.meta.env.DEV ? "compose.html" : "pav-compose://localhost/compose.html";
}

function scrubPaintAttrs(node) {
  if (!node || node.nodeType !== 1) {
    return;
  }
  for (const attr of [...node.attributes]) {
    const name = attr.name.toLowerCase();
    if (
      name === "data-prefix" ||
      name === "data-icon" ||
      name === "data-icon-key" ||
      name === "data-icon-source" ||
      name === "focusable"
    ) {
      node.removeAttribute(attr.name);
    }
  }
  for (const child of node.children) {
    scrubPaintAttrs(child);
  }
}

function iconHtml(node, doc) {
  if (!node || !node.outerHTML) {
    return "";
  }
  const clone = node.cloneNode(true);
  scrubPaintAttrs(clone);
  const painted = paintIcon(clone.outerHTML, doc);
  return painted.ok && painted.fragment.firstElementChild
    ? painted.fragment.firstElementChild.outerHTML
    : "";
}

/* The kit swaps an <i> only after it is in the document. Post that SVG
   so the frame draws the same glyph the Discard footer draws. */
async function paintIconsNow(doc) {
  const icons = {};
  for (const name of SUNEDITOR_ICON_NAMES) {
    icons[name] = "";
  }
  const hold = doc.createElement("div");
  hold.setAttribute("aria-hidden", "true");
  hold.style.cssText = "position:absolute;left:-9999px;width:0;height:0;overflow:hidden";
  for (const name of SUNEDITOR_ICON_NAMES) {
    const node = iconNode(`mail.compose.se.${name}`, { icons: appliedIcons(), documentRef: doc });
    if (node) {
      hold.append(node);
    }
  }
  const view = doc.defaultView;
  const fa = view && view.FontAwesome;
  if (hold.childElementCount && fa && fa.dom && typeof fa.dom.i2svg === "function") {
    doc.body.append(hold);
    try {
      await fa.dom.i2svg({ node: hold });
    } catch {
      /* Keep the Classic Solid <i> if the kit swap fails. */
    }
  }
  for (const node of hold.children) {
    const key = paintedKey(node);
    if (!key || !key.startsWith("mail.compose.se.")) {
      continue;
    }
    icons[key.slice("mail.compose.se.".length)] = iconHtml(node, doc);
  }
  hold.remove();
  return icons;
}

function kitOn(doc) {
  const view = doc && doc.defaultView;
  const fa = view && view.FontAwesome;
  return Boolean(fa && fa.dom && typeof fa.dom.i2svg === "function");
}

let paintedCache = null;
let paintedWait = null;
let paintedGen = 0;

export function dropPaintedIcons() {
  paintedCache = null;
  paintedWait = null;
  paintedGen += 1;
}

export async function paintedIcons(doc) {
  const applied = appliedIcons();
  const kit = kitOn(doc);
  if (paintedCache && paintedCache.applied === applied && paintedCache.kit === kit) {
    return paintedCache.icons;
  }
  if (paintedWait && paintedWait.applied === applied && paintedWait.kit === kit) {
    return paintedWait.promise;
  }
  const gen = paintedGen;
  const promise = paintIconsNow(doc).then((icons) => {
    if (gen === paintedGen) {
      paintedCache = { applied, kit, icons };
    }
    if (paintedWait && paintedWait.promise === promise) {
      paintedWait = null;
    }
    return icons;
  });
  paintedWait = { applied, kit, promise };
  return promise;
}

export function warmPaintedIcons(doc) {
  return paintedIcons(doc || document);
}

function frameRoot(doc) {
  return (doc && doc.querySelector(".pav-root")) || (doc && doc.body) || null;
}

function makeComposeFrame(doc) {
  const hold = doc.createElement("div");
  hold.className = "compose-frame-hold";
  hold.hidden = true;
  const iframe = doc.createElement("iframe");
  iframe.className = "compose-frame";
  iframe.setAttribute("sandbox", "allow-scripts");
  iframe.setAttribute("referrerpolicy", "no-referrer");
  hold.append(iframe);
  return { hold, iframe, ready: false };
}

function wrapVisible(wrap) {
  if (!wrap || !wrap.isConnected) {
    return false;
  }
  const rect = wrap.getBoundingClientRect();
  return rect.width >= 1 && rect.height >= 1;
}

function setHoldHidden(hold, hidden) {
  if (hold.hidden !== hidden) {
    hold.hidden = hidden;
  }
}

function placeHold(hold, wrap) {
  if (!hold) {
    return;
  }
  if (!wrapVisible(wrap)) {
    setHoldHidden(hold, true);
    return;
  }
  const rect = wrap.getBoundingClientRect();
  setHoldHidden(hold, false);
  hold.style.left = `${rect.left}px`;
  hold.style.top = `${rect.top}px`;
  hold.style.width = `${rect.width}px`;
  hold.style.height = `${rect.height}px`;
}

let warmFrame = null;

function onWarmMessage(event) {
  if (!warmFrame) {
    return;
  }
  const message = parseComposeMessage(event.data, event.source, warmFrame.iframe.contentWindow, true);
  if (message && message.type === "ready") {
    warmFrame.ready = true;
  }
}

export function startComposeWarm(doc) {
  const root = frameRoot(doc);
  if (warmFrame || !root) {
    return;
  }
  const made = makeComposeFrame(doc);
  made.hold.setAttribute("aria-hidden", "true");
  made.iframe.setAttribute("title", "Composer");
  root.append(made.hold);
  warmFrame = made;
  window.addEventListener("message", onWarmMessage);
  made.iframe.src = composeFrameSrc();
}

export function stopComposeWarm() {
  if (!warmFrame) {
    return;
  }
  window.removeEventListener("message", onWarmMessage);
  warmFrame.hold.remove();
  warmFrame = null;
}

function takeWarmFrame() {
  if (!warmFrame) {
    return null;
  }
  const taken = warmFrame;
  warmFrame = null;
  window.removeEventListener("message", onWarmMessage);
  taken.hold.removeAttribute("aria-hidden");
  return taken;
}

function cssPx(value, fallback, rootPx) {
  const raw = String(value || "").trim();
  const n = Number.parseFloat(raw);
  if (!Number.isFinite(n) || n <= 0) {
    return fallback;
  }
  if (raw.endsWith("rem")) {
    return n * rootPx;
  }
  return n;
}

function footerBar(doc, wrap) {
  const host = wrap && (wrap.closest(".mail-compose") || wrap.closest(".settings-detail") || wrap.parentElement);
  if (host) {
    const own = host.querySelector(".compose-actions.button-bar, .pav-detail-footer.button-bar");
    if (own) {
      return own;
    }
  }
  return doc.querySelector(".compose-actions.button-bar") || doc.querySelector(".button-bar");
}

function barZoomOf(bar, rect, layout) {
  const styled = Number.parseFloat(bar.style && bar.style.zoom);
  if (Number.isFinite(styled) && styled > 0) {
    return styled;
  }
  if (layout > 0 && rect.height > 0) {
    return rect.height / layout;
  }
  return 1;
}

/* A zoomed rect already includes the bar zoom. An unzoomed rect is the
   layout box, so the missing zoom still has to be applied. */
function screenPx(rect, layout, zoom) {
  if (rect > 0 && layout > 0) {
    const seen = rect / layout;
    if (Math.abs(seen - zoom) <= Math.abs(seen - 1)) {
      return rect;
    }
    return rect * (zoom / seen);
  }
  if (rect > 0) {
    return rect;
  }
  if (layout > 0) {
    return layout * zoom;
  }
  return 0;
}

export function composeChrome(doc, wrap) {
  const bar = footerBar(doc, wrap);
  const root = doc.querySelector(".pav-root") || doc.documentElement;
  const rootCs = root ? getComputedStyle(root) : null;
  const rootPx = cssPx(rootCs && rootCs.fontSize, 16, 16);
  const fallback = {
    height: 36,
    icon: 18.4,
    font: 14,
    padX: 14.4,
    padY: 8.8,
    background: "#160808",
    color: "#e8e8e8",
    border: "#333333",
    muted: "#b0b0b0",
  };
  if (!bar || !rootCs) {
    return parseComposeTheme(fallback);
  }
  const cs = getComputedStyle(bar);
  const rect = bar.getBoundingClientRect();
  const layout = bar.offsetHeight > 0 ? bar.offsetHeight : 0;
  const zoom = barZoomOf(bar, rect, layout);
  const button = bar.querySelector("button");
  const buttonCs = button ? getComputedStyle(button) : cs;
  const icon = bar.querySelector(".pav-labeled-action :is(.icon, svg, i)");
  const iconRect = icon ? icon.getBoundingClientRect().height : 0;
  const iconLayout = icon && icon.offsetHeight > 0 ? icon.offsetHeight : 0;
  const iconFont = icon ? cssPx(getComputedStyle(icon).fontSize, 0, rootPx) : 0;
  const barZoom = cssPx(cs.getPropertyValue("--pav-bar-zoom"), zoom, 1);
  const padYLayout = cssPx(rootCs.getPropertyValue("--pav-bar-pad-y"), 8.8, rootPx);
  const iconCss = iconFont > 0 ? iconFont : cssPx(rootCs.getPropertyValue("--pav-bar-icon-size"), 18.4, rootPx) * barZoom;
  const background = cs.backgroundImage && cs.backgroundImage !== "none" ? cs.backgroundImage : cs.backgroundColor;
  /* A hidden footer has no box. Button bars CSS still gives the on-screen size. */
  const height = screenPx(rect.height, layout, zoom) || (iconCss + padYLayout * 2) * zoom;
  const iconPx = screenPx(iconRect, iconLayout || iconFont, zoom) || iconCss * zoom;
  const theme = {
    /* The iframe is unzoomed. Post the footer pixels as they appear on screen. */
    height,
    icon: iconPx,
    font: cssPx(cs.fontSize, 14, rootPx) * zoom,
    padX: cssPx(buttonCs.paddingLeft, cssPx(rootCs.getPropertyValue("--pav-bar-pad-x"), 14.4, rootPx), rootPx) * zoom,
    padY: padYLayout * zoom,
    background: background && background !== "none" ? background : fallback.background,
    color: cs.color || fallback.color,
    border: rootCs.getPropertyValue("--pav-border").trim() || fallback.border,
    muted: rootCs.getPropertyValue("--pav-text-muted").trim() || fallback.muted,
  };
  return parseComposeTheme(theme) || parseComposeTheme(fallback);
}

export function createComposeHost(wrap, options = {}) {
  const doc = wrap.ownerDocument;
  const taken = takeWarmFrame();
  const made = taken || makeComposeFrame(doc);
  const iframe = made.iframe;
  const hold = made.hold;
  iframe.setAttribute("title", "Body");
  iframe.setAttribute("aria-label", "Body");
  if (!taken) {
    const root = frameRoot(doc) || doc.body;
    root.append(hold);
    iframe.src = composeFrameSrc();
  }
  wrap.replaceChildren();
  wrap.setAttribute("aria-label", "Body");

  let html = "";
  let text = "";
  let quoteHtml = "";
  let quoteText = "";
  let format = "html";
  let zoom = 1;
  let raId = "";
  let attachments = [];
  let signatures = [];
  let ready = Boolean(taken && taken.ready);
  let statsTimer = 0;
  let readingWpm = 250;
  let canUndo = false;
  let canRedo = false;
  const waiters = [];
  const settleWaiters = [];
  let settled = false;
  let initPosted = false;

  function source() {
    return iframe.contentWindow;
  }

  function post(message) {
    const win = source();
    if (win) {
      win.postMessage(message, "*");
    }
  }

  function sendTheme() {
    const theme = composeChrome(doc, wrap);
    if (theme) {
      post({ type: "theme", theme });
    }
  }

  async function sendInit() {
    initPosted = true;
    settled = false;
    const theme = composeChrome(doc, wrap);
    const message = {
      type: "init",
      html,
      text,
      quoteHtml,
      quoteText,
      format,
      icons: await paintedIcons(doc),
      zoom,
      signatures,
    };
    if (theme) {
      message.theme = theme;
    }
    post(message);
  }

  function noteSettled() {
    settled = true;
    while (settleWaiters.length > 0) {
      settleWaiters.shift()();
    }
  }

  function jsdom() {
    return typeof navigator !== "undefined" && /jsdom/i.test(navigator.userAgent);
  }

  function waitFor(check, ms) {
    if (check()) {
      return Promise.resolve();
    }
    return new Promise((resolve) => {
      const start = Date.now();
      const timer = setInterval(() => {
        if (check() || Date.now() - start >= ms) {
          clearInterval(timer);
          resolve();
        }
      }, 20);
    });
  }

  async function settle() {
    if (jsdom()) {
      return requestContent();
    }
    await waitFor(() => ready && Boolean(source()), 1500);
    if (!ready || !source()) {
      return { html, text };
    }
    if (!initPosted) {
      await sendInit();
      armStats();
    }
    await waitFor(() => initPosted, 1500);
    if (!settled) {
      await new Promise((resolve) => {
        const timer = setTimeout(resolve, 1500);
        settleWaiters.push(() => {
          clearTimeout(timer);
          resolve();
        });
      });
    }
    return requestContent();
  }

  async function sendIcons() {
    if (!ready) {
      return;
    }
    post({ type: "icons", icons: await paintedIcons(doc) });
  }

  async function sanitize(nextHtml, nextText) {
    if (!options.api || !options.api.html || typeof options.api.html.sanitize !== "function") {
      return { html: nextHtml, text: nextText, wordCount: 0, readingGrade: null };
    }
    const body = format === "plain" ? { text: nextText } : { html: nextHtml };
    const reply = await options.api.html.sanitize(body);
    return {
      html: reply && typeof reply.html === "string" ? reply.html : "",
      text: reply && typeof reply.text === "string" ? reply.text : "",
      wordCount: reply && Number.isSafeInteger(reply.wordCount) ? reply.wordCount : 0,
      readingGrade: reply && Number.isInteger(reply.readingGrade) ? reply.readingGrade : null,
    };
  }

  async function paintStats() {
    try {
      const safe = await sanitize(html, text);
      if (format === "html") {
        html = safe.html;
        text = safe.text;
      }
      post({
        type: "stats",
        text: composeStatsText({
          size: utf8Size(format === "plain" ? text : html),
          wordCount: safe.wordCount,
          readingGrade: safe.readingGrade,
          files: fileCount(attachments),
        }, readingWpm),
      });
    } catch (err) {
      if (typeof options.onError === "function") {
        options.onError(err);
      }
    }
  }

  function armStats() {
    if (statsTimer) {
      clearTimeout(statsTimer);
    }
    statsTimer = setTimeout(() => {
      statsTimer = 0;
      void paintStats();
    }, 250);
  }

  async function takeContent(nextHtml, nextText) {
    html = typeof nextHtml === "string" ? nextHtml : "";
    text = typeof nextText === "string" ? nextText : "";
    if (format === "html") {
      try {
        const safe = await sanitize(html, text);
        html = safe.html;
        text = safe.text;
      } catch (err) {
        if (typeof options.onError === "function") {
          options.onError(err);
        }
      }
    }
    const value = { html, text };
    while (waiters.length > 0) {
      waiters.shift()(value);
    }
  }

  function requestContent() {
    if (!ready || !source()) {
      return Promise.resolve({ html, text });
    }
    return new Promise((resolve) => {
      const timer = setTimeout(() => {
        resolve({ html, text });
      }, 1500);
      waiters.push((value) => {
        clearTimeout(timer);
        resolve(value);
      });
      post({ type: "command", name: "get" });
    });
  }

  function onMessage(event) {
    const message = parseComposeMessage(event.data, event.source, source(), true);
    if (!message) {
      return;
    }
    if (message.type === "ready") {
      ready = true;
      sendInit();
      armStats();
      return;
    }
    if (message.type === "dirty") {
      if (typeof options.onDirty === "function") {
        options.onDirty();
      }
      void refreshFromFrame();
      return;
    }
    if (message.type === "zoom") {
      if (typeof options.onZoom === "function") {
        options.onZoom(message.delta, message.bar === true);
      }
      return;
    }
    if (message.type === "color") {
      if (typeof options.onColor === "function") {
        options.onColor(message, iframe);
      }
      return;
    }
    if (message.type === "command") {
      if (typeof options.onCommand === "function") {
        options.onCommand(message.name);
      }
      return;
    }
    if (message.type === "history") {
      canUndo = message.undo;
      canRedo = message.redo;
      if (typeof options.onHistory === "function") {
        options.onHistory({ undo: canUndo, redo: canRedo });
      }
      return;
    }
    if (message.type === "content") {
      void takeContent(message.html, message.text).then(() => {
        noteSettled();
      });
      return;
    }
    if (message.type === "media") {
      if (typeof options.onMedia === "function") {
        options.onMedia(message.kind);
      }
      return;
    }
    if (message.type === "signature") {
      if (typeof options.onSignature === "function") {
        options.onSignature(message.id);
      }
    }
  }

  async function refreshFromFrame() {
    const now = await requestContent();
    html = now.html;
    text = now.text;
    armStats();
  }

  const view = doc.defaultView;
  let placing = false;
  function place() {
    if (placing) {
      return;
    }
    placing = true;
    try {
      placeHold(hold, wrap);
    } finally {
      placing = false;
    }
  }
  const onWin = () => {
    place();
  };
  if (view) {
    view.addEventListener("resize", onWin);
  }
  let observer = null;
  if (view && typeof view.ResizeObserver === "function") {
    observer = new view.ResizeObserver(() => {
      place();
    });
    observer.observe(wrap);
  }
  let mutations = null;
  if (view && typeof view.MutationObserver === "function" && doc.documentElement) {
    mutations = new view.MutationObserver((records) => {
      /* The hold's own hidden write must not call place again. */
      for (const record of records) {
        if (record.target !== hold) {
          place();
          return;
        }
      }
    });
    mutations.observe(doc.documentElement, { attributes: true, subtree: true, attributeFilter: ["hidden"] });
  }
  place();
  if (view && typeof view.requestAnimationFrame === "function") {
    view.requestAnimationFrame(place);
  }

  window.addEventListener("message", onMessage);
  if (ready) {
    void sendInit();
    armStats();
  }
  startComposeWarm(doc);

  if (options.api && options.api.prefs && typeof options.api.prefs.get === "function") {
    void options.api.prefs.get().then((prefs) => {
      const wpm = prefs && prefs.mail ? prefs.mail.readingWpm : 250;
      readingWpm = Number.isInteger(wpm) ? wpm : 250;
      if (ready) {
        armStats();
      }
    }).catch(() => {});
  }

  return {
    iframe,
    setZoom(next) {
      zoom = typeof next === "number" && Number.isFinite(next) && next > 0 ? next : 1;
      if (ready) {
        post({ type: "zoom", zoom });
        sendTheme();
      }
    },
    refreshChrome() {
      place();
      if (ready) {
        sendTheme();
      }
    },
    refreshIcons() {
      void sendIcons();
    },
    undo() {
      post({ type: "command", name: "undo" });
    },
    redo() {
      post({ type: "command", name: "redo" });
    },
    history() {
      return { undo: canUndo, redo: canRedo };
    },
    applyColor(kind, value) {
      post({ type: "color", kind, value: typeof value === "string" ? value : "" });
    },
    setDraft(next) {
      raId = next && typeof next.raId === "string" ? next.raId : raId;
      attachments = next && Array.isArray(next.attachments) ? next.attachments : attachments;
      signatures = next && Array.isArray(next.signatures) ? next.signatures : signatures;
      if (ready) {
        post({ type: "signature", signatures, html: "", text: "" });
        armStats();
      }
    },
    insertMedia(kind, url, mime) {
      if (!ready) {
        return;
      }
      post({
        type: "media",
        kind: kind === "video" ? "video" : "image",
        url: typeof url === "string" ? url : "",
        mime: typeof mime === "string" ? mime : "",
      });
    },
    insertSignature(nextHtml, nextText) {
      if (!ready) {
        return;
      }
      post({
        type: "signature",
        signatures,
        html: typeof nextHtml === "string" ? nextHtml : "",
        text: typeof nextText === "string" ? nextText : "",
      });
    },
    async set(next) {
      format = next && next.format === "plain" ? "plain" : "html";
      text = next && typeof next.text === "string" ? next.text : "";
      quoteText = next && typeof next.quoteText === "string" ? next.quoteText : "";
      quoteHtml = next && typeof next.quoteHtml === "string" ? next.quoteHtml : "";
      if (next && typeof next.raId === "string") {
        raId = next.raId;
      }
      if (next && Array.isArray(next.attachments)) {
        attachments = next.attachments;
      }
      if (next && Array.isArray(next.signatures)) {
        signatures = next.signatures;
      }
      const raw = next && typeof next.html === "string" ? next.html : "";
      if (format === "html" && raw !== "") {
        try {
          const safe = await sanitize(raw, text);
          html = previewHtml(safe.html, attachments, raId);
          text = safe.text;
        } catch (err) {
          if (typeof options.onError === "function") {
            options.onError(err);
          }
          html = "";
        }
      } else {
        html = raw;
      }
      if (format === "html" && quoteHtml !== "") {
        try {
          const safe = await sanitize(quoteHtml, quoteText);
          quoteHtml = previewHtml(safe.html, attachments, raId);
        } catch (err) {
          if (typeof options.onError === "function") {
            options.onError(err);
          }
          quoteHtml = "";
        }
      }
      if (ready) {
        sendInit();
        armStats();
      } else {
        initPosted = false;
        settled = false;
      }
    },
    get() {
      return requestContent();
    },
    settle() {
      return settle();
    },
    peek() {
      return { html, text };
    },
    destroy() {
      window.removeEventListener("message", onMessage);
      if (view) {
        view.removeEventListener("resize", onWin);
      }
      if (observer) {
        observer.disconnect();
      }
      if (mutations) {
        mutations.disconnect();
      }
      if (statsTimer) {
        clearTimeout(statsTimer);
      }
      hold.remove();
      wrap.replaceChildren();
    },
  };
}
