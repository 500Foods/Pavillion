/* Mail list Date and Domain groups. One label per row. Empty labels
   are not emitted, so an empty group is never shown. */

import { DateTime } from "luxon";
import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { currentFormats } from "../formats.js";

const DATE_ORDER = [
  "Last Year",
  "This Year",
  "Last Month",
  "This Month",
  "Last Week",
  "This Week",
  "Yesterday",
  "Today",
];

export function dateGroupLabel(receivedAt, nowMs = Date.now()) {
  const { zone, locale } = currentFormats();
  const now = DateTime.fromMillis(Number(nowMs), { zone, locale });
  const when = DateTime.fromMillis(Number(receivedAt), { zone, locale });
  if (!now.isValid || !when.isValid) {
    return "Unknown";
  }
  const today = now.startOf("day");
  const day = when.startOf("day");
  if (day.toMillis() === today.toMillis()) {
    return "Today";
  }
  if (day.toMillis() === today.minus({ days: 1 }).toMillis()) {
    return "Yesterday";
  }
  const weekStart = today.startOf("week");
  if (day >= weekStart && day < weekStart.plus({ weeks: 1 })) {
    return "This Week";
  }
  if (day >= weekStart.minus({ weeks: 1 }) && day < weekStart) {
    return "Last Week";
  }
  if (day.hasSame(today, "month")) {
    return "This Month";
  }
  if (day.hasSame(today.minus({ months: 1 }), "month")) {
    return "Last Month";
  }
  if (day.hasSame(today, "year")) {
    return "This Year";
  }
  if (day.hasSame(today.minus({ years: 1 }), "year")) {
    return "Last Year";
  }
  return String(day.year);
}

/* Oldest group at the top, newest at the bottom. A year number is older
   than Last Year. Unknown, for a time that does not parse, sits first. */
export function dateGroupOrder(labels) {
  const present = new Set((Array.isArray(labels) ? labels : []).map((label) => String(label)));
  const years = [...present].filter((label) => /^\d+$/.test(label)).sort((a, b) => Number(a) - Number(b));
  const named = DATE_ORDER.filter((label) => present.has(label));
  const unknown = present.has("Unknown") ? ["Unknown"] : [];
  return [...unknown, ...years, ...named];
}

export function senderDomain(row) {
  const stored = row && typeof row.fromDomain === "string" ? row.fromDomain.trim().toLowerCase() : "";
  if (stored !== "") {
    return stored;
  }
  const from = row && typeof row.from === "string" ? row.from.trim() : "";
  const at = from.lastIndexOf("@");
  if (at > 0 && at < from.length - 1 && !/\s/.test(from)) {
    return from.slice(at + 1).toLowerCase();
  }
  return "Unknown";
}

export function domainGroupOrder(labels) {
  const names = (Array.isArray(labels) ? labels : []).map((label) => String(label));
  const known = names.filter((label) => label !== "Unknown").sort((a, b) => a.localeCompare(b));
  return names.includes("Unknown") ? [...known, "Unknown"] : known;
}

export function withListGroup(rows, mode) {
  const list = Array.isArray(rows) ? rows : [];
  if (mode === "date") {
    return list.map((row) => ({ ...row, listGroup: dateGroupLabel(row && row.receivedAt) }));
  }
  if (mode === "domain") {
    return list.map((row) => ({ ...row, listGroup: senderDomain(row) }));
  }
  return list;
}

export function closedExcept(rows, keep) {
  const hold = keep == null ? "" : String(keep);
  const keys = [];
  for (const row of Array.isArray(rows) ? rows : []) {
    const key = row && row.listGroup != null ? String(row.listGroup) : "";
    if (key !== "" && key !== hold && !keys.includes(key)) {
      keys.push(key);
    }
  }
  return keys;
}

/* Group row: chevron, label, count. The label is one of our fixed words
   or a domain or a year, still written with textContent. */
export function mailGroupHeader(value, count, documentRef = globalThis.document) {
  const toggle = documentRef.createElement("span");
  toggle.className = "pav-group-toggle";
  toggle.setAttribute("aria-hidden", "true");
  const chevron = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef }) || documentRef.createElement("i");
  chevron.setAttribute("aria-hidden", "true");
  toggle.append(chevron);
  const span = documentRef.createElement("span");
  span.className = "pav-group-label";
  span.textContent = value == null ? "" : String(value);
  const num = documentRef.createElement("span");
  num.className = "pav-group-count";
  num.textContent = String(count);
  const wrap = documentRef.createElement("span");
  wrap.className = "pav-group";
  wrap.append(toggle, span, num);
  return wrap;
}
