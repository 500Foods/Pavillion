/* O-2 composer message schema. The parent checks event.source and every field.
   Unknown types and a message whose source is not that frame are dropped. */

export const COMPOSE_TYPES = ["init", "content", "command", "ready", "dirty", "zoom", "color", "stats", "theme", "history", "icons", "signature", "media"];
const PARENT_TYPES = new Set(["init", "content", "command", "zoom", "color", "stats", "theme", "icons", "signature", "media"]);
const FRAME_TYPES = new Set(["ready", "dirty", "zoom", "content", "command", "color", "history", "signature", "media"]);
const MEDIA_KINDS = new Set(["image", "video"]);
const COMMANDS = new Set(["save", "send", "get", "focus", "undo", "redo", "close"]);
const FORMATS = new Set(["html", "plain"]);
const COLOR_KINDS = new Set(["font", "back"]);
const ICON_KEY = /^[A-Za-z][A-Za-z0-9_]*$/;
const STATS_MAX = 256;
const THEME_TEXT = 512;

function isObject(value) {
  return value !== null && typeof value === "object" && !Array.isArray(value);
}

function textField(value) {
  return value === undefined || typeof value === "string";
}

function finiteNumber(value) {
  return typeof value === "number" && Number.isFinite(value);
}

function positiveNumber(value) {
  return finiteNumber(value) && value > 0;
}

function iconsOk(icons) {
  if (icons === undefined) {
    return true;
  }
  if (!isObject(icons)) {
    return false;
  }
  for (const [key, html] of Object.entries(icons)) {
    if (!ICON_KEY.test(key) || typeof html !== "string" || html.length > 8192) {
      return false;
    }
  }
  return true;
}

function colorValue(value) {
  return typeof value === "string" && value.length <= 64;
}

function themeText(value) {
  return typeof value === "string" && value.length > 0 && value.length <= THEME_TEXT;
}

export function parseComposeTheme(value) {
  if (!isObject(value)) {
    return null;
  }
  if (
    !positiveNumber(value.height) ||
    !positiveNumber(value.icon) ||
    !positiveNumber(value.font) ||
    !positiveNumber(value.padX) ||
    !positiveNumber(value.padY)
  ) {
    return null;
  }
  if (
    !themeText(value.background) ||
    !themeText(value.color) ||
    !themeText(value.border) ||
    !themeText(value.muted)
  ) {
    return null;
  }
  return {
    height: value.height,
    icon: value.icon,
    font: value.font,
    padX: value.padX,
    padY: value.padY,
    background: value.background,
    color: value.color,
    border: value.border,
    muted: value.muted,
  };
}

export function parseComposeMessage(data, source, expectedSource, fromFrame) {
  if (expectedSource == null || source !== expectedSource) {
    return null;
  }
  if (!isObject(data) || typeof data.type !== "string" || !COMPOSE_TYPES.includes(data.type)) {
    return null;
  }
  const allowed = fromFrame ? FRAME_TYPES : PARENT_TYPES;
  if (!allowed.has(data.type)) {
    return null;
  }
  if (data.type === "ready" || data.type === "dirty") {
    return { type: data.type };
  }
  if (data.type === "zoom") {
    if (fromFrame) {
      if (!finiteNumber(data.delta) || data.delta === 0) {
        return null;
      }
      if (data.bar !== undefined && typeof data.bar !== "boolean") {
        return null;
      }
      return { type: "zoom", delta: data.delta, bar: data.bar === true };
    }
    if (!finiteNumber(data.zoom) || data.zoom <= 0) {
      return null;
    }
    return { type: "zoom", zoom: data.zoom };
  }
  if (data.type === "command") {
    if (typeof data.name !== "string" || !COMMANDS.has(data.name)) {
      return null;
    }
    return { type: "command", name: data.name };
  }
  if (data.type === "content") {
    if (!textField(data.html) || !textField(data.text)) {
      return null;
    }
    return {
      type: "content",
      html: typeof data.html === "string" ? data.html : "",
      text: typeof data.text === "string" ? data.text : "",
    };
  }
  if (data.type === "color") {
    if (typeof data.kind !== "string" || !COLOR_KINDS.has(data.kind) || !colorValue(data.value)) {
      return null;
    }
    if (fromFrame) {
      if (!finiteNumber(data.x) || !finiteNumber(data.y)) {
        return null;
      }
      return { type: "color", kind: data.kind, value: data.value, x: data.x, y: data.y };
    }
    return { type: "color", kind: data.kind, value: data.value };
  }
  if (data.type === "stats") {
    if (typeof data.text !== "string" || data.text.length > STATS_MAX) {
      return null;
    }
    return { type: "stats", text: data.text };
  }
  if (data.type === "theme") {
    const theme = parseComposeTheme(data.theme);
    if (!theme) {
      return null;
    }
    return { type: "theme", theme };
  }
  if (data.type === "icons") {
    if (!iconsOk(data.icons) || data.icons === undefined) {
      return null;
    }
    return { type: "icons", icons: data.icons };
  }
  if (data.type === "history") {
    if (typeof data.undo !== "boolean" || typeof data.redo !== "boolean") {
      return null;
    }
    return { type: "history", undo: data.undo, redo: data.redo };
  }
  if (data.type === "media") {
    if (typeof data.kind !== "string" || !MEDIA_KINDS.has(data.kind)) {
      return null;
    }
    if (fromFrame) {
      return { type: "media", kind: data.kind };
    }
    if (typeof data.url !== "string" || data.url === "" || data.url.length > 512 ||
        data.url.indexOf("pav-blob:") !== 0 || /["'<>]/.test(data.url)) {
      return null;
    }
    return {
      type: "media",
      kind: data.kind,
      url: data.url,
      mime: typeof data.mime === "string" ? data.mime : "",
    };
  }
  if (data.type === "signature") {
    if (fromFrame) {
      if (typeof data.id !== "string" || data.id === "" || data.id.length > 128) {
        return null;
      }
      return { type: "signature", id: data.id };
    }
    const signatures = Array.isArray(data.signatures) ? data.signatures : [];
    const list = [];
    for (const row of signatures) {
      if (!isObject(row) || typeof row.id !== "string" || typeof row.name !== "string") {
        return null;
      }
      list.push({ id: row.id, name: row.name });
    }
    return {
      type: "signature",
      signatures: list,
      html: typeof data.html === "string" ? data.html : "",
      text: typeof data.text === "string" ? data.text : "",
    };
  }
  if (data.type === "init") {
    if (!textField(data.html) || !textField(data.text)) {
      return null;
    }
    if (data.format !== undefined && !FORMATS.has(data.format)) {
      return null;
    }
    if (data.zoom !== undefined && (!finiteNumber(data.zoom) || data.zoom <= 0)) {
      return null;
    }
    if (!iconsOk(data.icons)) {
      return null;
    }
    const theme = data.theme === undefined ? undefined : parseComposeTheme(data.theme);
    if (data.theme !== undefined && !theme) {
      return null;
    }
    const signatures = [];
    if (data.signatures !== undefined) {
      if (!Array.isArray(data.signatures)) {
        return null;
      }
      for (const row of data.signatures) {
        if (!isObject(row) || typeof row.id !== "string" || typeof row.name !== "string") {
          return null;
        }
        signatures.push({ id: row.id, name: row.name });
      }
    }
    if (data.quoteHtml !== undefined && typeof data.quoteHtml !== "string") {
      return null;
    }
    if (data.quoteText !== undefined && typeof data.quoteText !== "string") {
      return null;
    }
    return {
      type: "init",
      html: typeof data.html === "string" ? data.html : "",
      text: typeof data.text === "string" ? data.text : "",
      quoteHtml: typeof data.quoteHtml === "string" ? data.quoteHtml : "",
      quoteText: typeof data.quoteText === "string" ? data.quoteText : "",
      format: data.format === "plain" ? "plain" : "html",
      icons: isObject(data.icons) ? data.icons : {},
      zoom: typeof data.zoom === "number" ? data.zoom : 1,
      theme,
      signatures,
    };
  }
  return null;
}
