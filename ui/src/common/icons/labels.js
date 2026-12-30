/* Saved icon labels. An empty label means the shipped name. */

import { MARKS } from "../marks.js";
import { registryEntry, registryRecord } from "./registry.js";

export const LABEL_MAX = 80;

let applied = {};

export function setAppliedLabels(labels) {
  applied = labelsOf(labels);
}

export function appliedLabels() {
  return applied;
}

export function cleanLabel(value) {
  if (typeof value !== "string") {
    return "";
  }
  return value.replace(/\s+/g, " ").trim().slice(0, LABEL_MAX);
}

export function labelsOf(raw) {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    return {};
  }
  const out = {};
  for (const [key, value] of Object.entries(raw)) {
    if (typeof key !== "string" || key.length === 0 || key.length > 80) {
      continue;
    }
    const label = cleanLabel(value);
    if (label !== "") {
      out[key] = label;
    }
  }
  return out;
}

export function savedLabel(labels, key) {
  if (!labels || typeof labels !== "object" || typeof key !== "string") {
    return "";
  }
  return cleanLabel(labels[key]);
}

export function shippedLabel(key) {
  const direct = registryRecord(key);
  if (direct && typeof direct.label === "string" && direct.label !== "") {
    return direct.label;
  }
  const entry = registryEntry(key);
  return entry && typeof entry.label === "string" ? entry.label : "";
}

export function iconLabel(key, labels) {
  return savedLabel(labels, key) || shippedLabel(key);
}

export function putLabel(labels, key, value) {
  const next = { ...(labels && typeof labels === "object" ? labels : {}) };
  const label = cleanLabel(value);
  const shipped = shippedLabel(key);
  if (label === "" || label === shipped) {
    delete next[key];
  } else {
    next[key] = label;
  }
  return next;
}

function markLabelMap(labels) {
  const map = new Map();
  const taken = new Set();
  for (const name of MARKS) {
    const label = iconLabel(`filter.${name}`, labels).toLowerCase();
    if (label === "" || label === name || MARKS.includes(label)) {
      continue;
    }
    if (map.has(label) || taken.has(label)) {
      map.delete(label);
      taken.add(label);
      continue;
    }
    map.set(label, name);
  }
  return map;
}

/* A bare word or a quoted phrase that equals a mark label becomes the stored mark. */
export function queryWithMarkLabels(query, labels) {
  const text = typeof query === "string" ? query : "";
  const map = markLabelMap(labels);
  if (map.size === 0 || text === "") {
    return text;
  }
  let out = "";
  let i = 0;
  while (i < text.length) {
    const ch = text[i];
    if (ch === "\"") {
      const end = text.indexOf("\"", i + 1);
      if (end < 0) {
        out += text.slice(i);
        break;
      }
      const inner = text.slice(i + 1, end).trim().toLowerCase();
      const mark = MARKS.includes(inner) ? "" : map.get(inner);
      out += mark || text.slice(i, end + 1);
      i = end + 1;
      continue;
    }
    if (/\s/.test(ch)) {
      out += ch;
      i += 1;
      continue;
    }
    let j = i + 1;
    while (j < text.length && !/\s/.test(text[j]) && text[j] !== "\"") {
      j += 1;
    }
    let token = text.slice(i, j);
    const neg = token.startsWith("-") ? "-" : "";
    const body = neg ? token.slice(1) : token;
    const lower = body.toLowerCase();
    if (body !== "" && !body.includes(":") && !MARKS.includes(lower)) {
      const mark = map.get(lower);
      if (mark) {
        token = `${neg}${mark}`;
      }
    }
    out += token;
    i = j;
  }
  return out;
}

/* Icon-only buttons whose tip is the icon name pick up the saved label. */
export function refreshIconLabels(root, labels, bind) {
  if (!root || typeof root.querySelectorAll !== "function") {
    return;
  }
  for (const icon of root.querySelectorAll("[data-icon-key]")) {
    const key = icon.getAttribute("data-icon-key");
    const button = icon.closest("button");
    if (!key || !button || button.textContent.trim() !== "") {
      continue;
    }
    const shipped = shippedLabel(key);
    const current = button.getAttribute("aria-label") || "";
    const previous = button.dataset.pavIconLabel || "";
    if (current !== "" && current !== shipped && current !== previous) {
      continue;
    }
    const next = iconLabel(key, labels);
    if (next === "") {
      continue;
    }
    button.setAttribute("aria-label", next);
    button.dataset.pavIconLabel = next;
    if (button.hasAttribute("data-pav-tip")) {
      button.setAttribute("data-pav-tip", next);
    }
    if (typeof bind === "function") {
      bind(button, next);
    }
  }
}
