/* Tab-bar history. Labels live in preferences.ui.undo. Each payload is a
   file the core stores by id. This module does not know which screen owns
   an entry. A screen registers a kind and restores its own bytes. */

const CAP = 30;
const RAW_MAX = 1024 * 1024;
const ID_RE = /^[A-Za-z0-9_-]{1,64}$/;
const KIND_RE = /^[a-z][a-z0-9_-]{0,15}$/;

function asBytes(value) {
  if (value instanceof Uint8Array) {
    return value;
  }
  if (ArrayBuffer.isView(value)) {
    return new Uint8Array(value.buffer, value.byteOffset, value.byteLength);
  }
  return null;
}

function clip(value, max) {
  if (typeof value !== "string") {
    return "";
  }
  const text = value.trim();
  return text.length > max ? text.slice(0, max) : text;
}

function entryOf(raw) {
  if (!raw || typeof raw !== "object") {
    return null;
  }
  const id = typeof raw.id === "string" ? raw.id : "";
  if (!ID_RE.test(id)) {
    return null;
  }
  const kind = typeof raw.kind === "string" ? raw.kind : "";
  if (!KIND_RE.test(kind)) {
    return null;
  }
  return {
    id,
    kind,
    label: clip(raw.label, 80) || "Edit",
    iconKey: clip(raw.iconKey, 80),
    target: clip(raw.target, 80),
  };
}

function listOf(raw) {
  if (!Array.isArray(raw)) {
    return [];
  }
  const out = [];
  const seen = new Set();
  for (const item of raw) {
    const entry = entryOf(item);
    if (!entry || seen.has(entry.id)) {
      continue;
    }
    seen.add(entry.id);
    out.push(entry);
  }
  return out;
}

export function clampUndo(raw) {
  const undo = listOf(raw && raw.undo);
  const taken = new Set(undo.map((entry) => entry.id));
  const redo = listOf(raw && raw.redo).filter((entry) => !taken.has(entry.id));
  const undoKept = undo.slice(-CAP);
  const room = CAP - undoKept.length;
  return { undo: undoKept, redo: redo.slice(-room) };
}

function copyEntry(entry) {
  return {
    id: entry.id,
    kind: entry.kind,
    label: entry.label,
    iconKey: entry.iconKey,
    target: entry.target,
  };
}

export function bytesToBase64(bytes) {
  let text = "";
  const chunk = 0x8000;
  for (let i = 0; i < bytes.length; i += chunk) {
    text += String.fromCharCode(...bytes.subarray(i, i + chunk));
  }
  return btoa(text);
}

export function base64ToBytes(text) {
  const bin = atob(String(text));
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i += 1) {
    out[i] = bin.charCodeAt(i);
  }
  return out;
}

function newId() {
  const rand = Math.random().toString(36).slice(2, 10);
  return `u${Date.now().toString(36)}${rand}`.slice(0, 64);
}

function messageOf(err, fallback) {
  return err instanceof Error && err.message ? err.message : fallback;
}

export function createUndo(options = {}) {
  const put = options.put;
  const get = options.get;
  const drop = options.drop;
  const save = options.save;
  const status = typeof options.status === "function" ? options.status : () => {};
  const stored = clampUndo(options.initial);
  let undo = stored.undo;
  let redo = stored.redo;
  const handlers = new Map();
  const listeners = new Set();
  let busy = false;

  function snapshot() {
    return {
      undo: undo.map(copyEntry),
      redo: redo.map(copyEntry),
    };
  }

  function view() {
    const back = undo[undo.length - 1];
    const forward = redo[redo.length - 1];
    return {
      canUndo: Boolean(back),
      canRedo: Boolean(forward),
      undoLabel: back ? back.label : "",
      redoLabel: forward ? forward.label : "",
    };
  }

  function emit() {
    const next = view();
    for (const fn of listeners) {
      fn(next);
    }
  }

  async function remember() {
    if (typeof save === "function") {
      await save(snapshot());
    }
  }

  function register(kind, handler) {
    if (!KIND_RE.test(kind) || !handler || typeof handler.restore !== "function") {
      return () => {};
    }
    let list = handlers.get(kind);
    if (!list) {
      list = [];
      handlers.set(kind, list);
    }
    list.push(handler);
    return () => {
      const at = list.indexOf(handler);
      if (at >= 0) {
        list.splice(at, 1);
      }
    };
  }

  function chooseHandler(entry, verb) {
    const list = handlers.get(entry.kind) || [];
    if (list.length === 0) {
      return { handler: null, reason: "" };
    }
    let fallback = "";
    for (let i = list.length - 1; i >= 0; i -= 1) {
      const handler = list[i];
      if (typeof handler.blocking === "function" && handler.blocking()) {
        return { handler: null, reason: "", blocked: true };
      }
      const reason = typeof handler.reason === "function" ? handler.reason(entry, verb) : "";
      if (typeof reason === "string" && reason !== "") {
        if (fallback === "") {
          fallback = reason;
        }
        continue;
      }
      return { handler, reason: "" };
    }
    return { handler: null, reason: fallback };
  }

  async function push(raw) {
    const incoming = raw ? asBytes(raw.bytes) : null;
    if (busy || !raw || !incoming || incoming.length === 0) {
      return false;
    }
    if (incoming.length > RAW_MAX) {
      status("That edit is too large to undo");
      return false;
    }
    const entry = entryOf({
      id: newId(),
      kind: raw.kind,
      label: raw.label,
      iconKey: raw.iconKey,
      target: raw.target,
    });
    if (!entry) {
      return false;
    }
    const bytes = incoming.slice();
    busy = true;
    const prevUndo = undo;
    const prevRedo = redo;
    try {
      const dropped = redo.map((row) => row.id);
      const nextUndo = undo.slice();
      while (nextUndo.length >= CAP) {
        dropped.push(nextUndo.shift().id);
      }
      if (dropped.length > 0 && typeof drop === "function") {
        await drop(dropped);
      }
      if (typeof put === "function") {
        await put(entry.id, bytes);
      }
      undo = nextUndo.concat([entry]);
      redo = [];
      try {
        await remember();
      } catch (err) {
        undo = prevUndo;
        redo = prevRedo;
        if (typeof drop === "function") {
          await drop([entry.id]);
        }
        throw err;
      }
      emit();
      return true;
    } catch (err) {
      status(messageOf(err, "Could not record that edit"));
      return false;
    } finally {
      busy = false;
    }
  }

  async function step(fromName) {
    const from = fromName === "undo" ? undo : redo;
    const verb = fromName === "undo" ? "undo" : "redo";
    if (busy || from.length === 0) {
      return false;
    }
    const entry = from[from.length - 1];
    const chosen = chooseHandler(entry, verb);
    const handler = chosen.handler;
    if (chosen.blocked) {
      return false;
    }
    if (!handler) {
      const name = entry.target || "that icon";
      status(chosen.reason || `Open ${name} to ${verb}`);
      return false;
    }
    busy = true;
    const prevUndo = undo.map(copyEntry);
    const prevRedo = redo.map(copyEntry);
    try {
      const bytes = asBytes(typeof get === "function" ? await get(entry.id) : null);
      const current = asBytes(typeof handler.current === "function" ? handler.current() : null);
      const needsCurrent = handler.needsCurrent !== false;
      if (!bytes || bytes.length === 0) {
        const name = entry.target || "that icon";
        status(`Open ${name} to ${verb}`);
        return false;
      }
      if (needsCurrent && (!current || current.length === 0)) {
        const name = entry.target || "that icon";
        status(`Open ${name} to ${verb}`);
        return false;
      }
      if (needsCurrent && typeof put === "function") {
        await put(entry.id, current.slice());
      }
      const nextBytes = asBytes(await handler.restore(bytes, verb));
      if (nextBytes && nextBytes.length > 0 && typeof put === "function") {
        await put(entry.id, nextBytes.slice());
      }
      if (fromName === "undo") {
        undo = undo.slice(0, -1);
        redo = redo.concat([copyEntry(entry)]);
      } else {
        redo = redo.slice(0, -1);
        undo = undo.concat([copyEntry(entry)]);
      }
      try {
        await remember();
      } catch (err) {
        undo = prevUndo;
        redo = prevRedo;
        throw err;
      }
      emit();
      return true;
    } catch (err) {
      status(messageOf(err, `Could not ${verb}`));
      return false;
    } finally {
      busy = false;
    }
  }

  return {
    view,
    register,
    push,
    undo() {
      return step("undo");
    },
    redo() {
      return step("redo");
    },
    subscribe(fn) {
      if (typeof fn !== "function") {
        return () => {};
      }
      listeners.add(fn);
      return () => listeners.delete(fn);
    },
  };
}
