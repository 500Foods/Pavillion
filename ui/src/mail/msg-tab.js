/* Message tabs (N-6d). A mail:msg tab is one reader, titled by subject. */

import { createMailReader } from "./reader.js";

export function parseWireId(wire) {
  if (typeof wire !== "string" || !wire.startsWith("msg:")) {
    return null;
  }
  const rest = wire.slice(4);
  const cut = rest.indexOf(":");
  if (cut <= 0 || cut === rest.length - 1) {
    return null;
  }
  return { raId: rest.slice(0, cut), emailId: rest.slice(cut + 1), id: wire };
}

export function tabKeyOf(raId, emailId) {
  if (typeof raId !== "string" || raId === "" || typeof emailId !== "string" || emailId === "") {
    return "";
  }
  return `${raId}/${emailId}`;
}

export function tabTitle(subject) {
  return typeof subject === "string" && subject.trim() !== "" ? subject : "(no subject)";
}

export function wireFromTab(tab) {
  const ctx = tab && tab.context && typeof tab.context === "object" ? tab.context : null;
  if (ctx && typeof ctx.messageId === "string" && ctx.messageId.startsWith("msg:")) {
    return ctx.messageId;
  }
  const key = tab && typeof tab.key === "string" ? tab.key : "";
  const cut = key.lastIndexOf("/");
  if (cut <= 0 || cut === key.length - 1) {
    return "";
  }
  return `msg:${key.slice(0, cut)}:${key.slice(cut + 1)}`;
}

export function contextFromRow(row, mailboxId) {
  const emailId = row && typeof row.id === "string" ? row.id : "";
  const raId = row && typeof row.raId === "string" ? row.raId : "";
  const parsed = emailId.startsWith("msg:") ? parseWireId(emailId) : null;
  const id = parsed ? parsed.emailId : emailId;
  const ra = parsed ? parsed.raId : raId;
  const messageId = ra !== "" && id !== "" ? `msg:${ra}:${id}` : "";
  if (messageId === "") {
    return null;
  }
  return {
    messageId,
    raId: ra,
    emailId: id,
    subject: row && typeof row.subject === "string" ? row.subject : "",
    mailboxId: typeof mailboxId === "string" ? mailboxId : "",
    seen: row && row.seen === true,
    flagged: row && row.flagged === true,
    marks: row && Array.isArray(row.marks) ? row.marks : [],
  };
}

export function contextFromWire(wire, subject, mailboxId) {
  const parsed = parseWireId(wire);
  if (!parsed) {
    return null;
  }
  return {
    messageId: parsed.id,
    raId: parsed.raId,
    emailId: parsed.emailId,
    subject: typeof subject === "string" ? subject : "",
    mailboxId: typeof mailboxId === "string" ? mailboxId : "",
    seen: false,
    flagged: false,
    marks: [],
  };
}

export function rowFromContext(ctx) {
  const parsed = parseWireId(ctx && ctx.messageId);
  if (!parsed) {
    return null;
  }
  return {
    id: parsed.emailId,
    raId: parsed.raId,
    subject: ctx && typeof ctx.subject === "string" ? ctx.subject : "",
    seen: ctx && ctx.seen === true,
    flagged: ctx && ctx.flagged === true,
    marks: ctx && Array.isArray(ctx.marks) ? ctx.marks : [],
  };
}

export async function missingMessageTabs(tabs, get) {
  const gone = new Set();
  if (!Array.isArray(tabs) || typeof get !== "function") {
    return gone;
  }
  for (const tab of tabs) {
    if (!tab || tab.kind !== "msg") {
      continue;
    }
    const id = typeof tab.id === "string" ? tab.id : "";
    const wire = wireFromTab(tab);
    if (wire === "") {
      if (id !== "") {
        gone.add(id);
      }
      continue;
    }
    try {
      await get({ id: wire, allowRemote: false });
    } catch (err) {
      if (err && err.code === "not_found" && id !== "") {
        gone.add(id);
      }
    }
  }
  return gone;
}

export function createMsgTabs(options = {}) {
  const api = options.api || {};
  const slots = new Map();
  let markReadMs = 1000;

  function slotOf(tabId) {
    return typeof tabId === "string" ? slots.get(tabId) || null : null;
  }

  function clearTimer(slot) {
    if (slot && slot.timer) {
      clearTimeout(slot.timer);
      slot.timer = 0;
    }
  }

  function armMarkRead(slot) {
    clearTimer(slot);
    if (!slot || markReadMs <= 0 || !slot.row || slot.row.seen === true) {
      return;
    }
    slot.timer = setTimeout(() => {
      slot.timer = 0;
      if (typeof options.markRead === "function") {
        void Promise.resolve(options.markRead(slot.row));
      }
    }, markReadMs);
  }

  if (api.prefs && typeof api.prefs.get === "function") {
    void Promise.resolve(api.prefs.get()).then((prefs) => {
      const value = prefs && prefs.mail && prefs.mail.markReadMs;
      if (Number.isInteger(value) && value >= 0 && value <= 60000) {
        markReadMs = value;
      }
    }).catch(() => {});
  }

  const view = {
    resolve(ctx) {
      return Boolean(ctx && typeof ctx.messageId === "string" && ctx.messageId.startsWith("msg:"));
    },
    create(el, ctx) {
      const doc = el.ownerDocument;
      el.classList.add("mail-msg");
      const stack = doc.createElement("div");
      stack.className = "mail-detail-stack";
      const pane = doc.createElement("div");
      pane.className = "pane pane-detail";
      const footer = doc.createElement("div");
      footer.className = "button-bar pav-module-footer pav-detail-footer mail-detail-footer";
      stack.append(pane, footer);
      el.append(stack);
      const tabId = ctx && typeof ctx.id === "string" ? ctx.id : "";
      const reader = createMailReader(pane, {
        api,
        hostServices: options.hostServices,
        footer,
        menu: options.menu,
        ownTab: false,
        headerTools: false,
        composeTools: true,
        revealMore: true,
        confirm: options.confirm,
        onTab: options.onTab,
        onCompose: options.onCompose,
      });
      slots.set(tabId, {
        reader,
        pane,
        footer,
        timer: 0,
        row: rowFromContext(ctx),
        mailboxId: ctx && typeof ctx.mailboxId === "string" ? ctx.mailboxId : "",
        messageId: ctx && typeof ctx.messageId === "string" ? ctx.messageId : "",
      });
      if (typeof options.afterCreate === "function") {
        options.afterCreate(pane, reader);
      }
    },
    onOpen(ctx) {
      const tabId = ctx && typeof ctx.id === "string" ? ctx.id : "";
      const slot = slotOf(tabId);
      if (!slot) {
        return;
      }
      slot.row = rowFromContext(ctx) || slot.row;
      slot.mailboxId = ctx && typeof ctx.mailboxId === "string" ? ctx.mailboxId : slot.mailboxId;
      slot.messageId = ctx && typeof ctx.messageId === "string" ? ctx.messageId : slot.messageId;
      if (typeof options.setScope === "function") {
        options.setScope({
          rows: slot.row ? [slot.row] : [],
          mailboxId: slot.mailboxId,
        });
      }
      if (slot.messageId !== "") {
        void slot.reader.open(slot.messageId);
      }
      armMarkRead(slot);
      if (typeof options.onShow === "function") {
        options.onShow(slot.reader);
      }
    },
    onClose(ctx) {
      const tabId = ctx && typeof ctx.id === "string" ? ctx.id : "";
      if (tabId !== "") {
        const slot = slotOf(tabId);
        if (slot) {
          clearTimer(slot);
          slot.reader.stop();
          slots.delete(tabId);
        }
        return;
      }
      for (const slot of slots.values()) {
        clearTimer(slot);
        slot.reader.stop();
      }
      slots.clear();
    },
  };

  return {
    view,
    readers() {
      return [...slots.values()].map((slot) => slot.reader);
    },
    stopAll() {
      view.onClose();
    },
  };
}
