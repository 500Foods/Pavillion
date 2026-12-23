/* Shared-table TRACE and watchdog breadcrumb (H Lock, 2026-12-23).
   Counts and durations only. The Logs table writes the breadcrumb and skips
   TRACE, so a live log paint cannot feed itself. */

import { noteWatchdogOp } from "../watchdog/beat.js";

export const TABLE_TRACE_SLOW_MS = 250;

let write = null;

export function bindTableTrace(api) {
  write = api && api.log && typeof api.log.client === "function"
    ? (message) => {
      void Promise.resolve(api.log.client({ subsystem: "table", level: "trace", message })).catch(() => {});
    }
    : null;
}

export function unbindTableTrace() {
  write = null;
}

function tableName(id) {
  return typeof id === "string" && id !== "" ? id : "table";
}

function rowCount(rows) {
  return Array.isArray(rows) ? rows.length : 0;
}

function trace(id, message) {
  if (id === "log" || typeof write !== "function") {
    return;
  }
  write(message);
}

export function beginTableReplace(id, rows) {
  const name = tableName(id);
  const count = rowCount(rows);
  noteWatchdogOp(`table ${name} ${count}`);
  trace(name, `replaceData ${name} rows ${count}`);
  const started = typeof performance !== "undefined" && typeof performance.now === "function"
    ? performance.now()
    : Date.now();
  return () => {
    noteWatchdogOp("idle");
    const now = typeof performance !== "undefined" && typeof performance.now === "function"
      ? performance.now()
      : Date.now();
    const ms = Math.round(now - started);
    if (ms >= TABLE_TRACE_SLOW_MS) {
      trace(name, `replaceData ${name} rows ${count} ${ms} ms`);
    }
  };
}
