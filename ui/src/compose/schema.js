/* O-2 composer message schema. The parent checks event.source and every field.
   Unknown types and a message whose source is not that frame are dropped. */

export const COMPOSE_TYPES = ["init", "content", "command", "ready", "dirty", "zoom"];
const PARENT_TYPES = new Set(["init", "content", "command"]);
const FRAME_TYPES = new Set(["ready", "dirty", "zoom", "content", "command"]);
const COMMANDS = new Set(["save", "send", "get", "focus"]);
const FORMATS = new Set(["html", "plain"]);
const ICON_KEY = /^[a-z0-9_]+$/;

function isObject(value) {
  return value !== null && typeof value === "object" && !Array.isArray(value);
}

function textField(value) {
  return value === undefined || typeof value === "string";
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
    if (typeof data.delta !== "number" || !Number.isFinite(data.delta) || data.delta === 0) {
      return null;
    }
    return { type: "zoom", delta: data.delta };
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
  if (data.type === "init") {
    if (!textField(data.html) || !textField(data.text)) {
      return null;
    }
    if (data.format !== undefined && !FORMATS.has(data.format)) {
      return null;
    }
    if (data.zoom !== undefined && (typeof data.zoom !== "number" || !Number.isFinite(data.zoom) || data.zoom <= 0)) {
      return null;
    }
    if (!iconsOk(data.icons)) {
      return null;
    }
    return {
      type: "init",
      html: typeof data.html === "string" ? data.html : "",
      text: typeof data.text === "string" ? data.text : "",
      format: data.format === "plain" ? "plain" : "html",
      icons: isObject(data.icons) ? data.icons : {},
      zoom: typeof data.zoom === "number" ? data.zoom : 1,
    };
  }
  return null;
}
