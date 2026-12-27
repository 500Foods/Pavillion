/* O-2 composer. From, Reply-To, To, Cc, Bcc, Subject, and a sandboxed
   SunEditor frame that fills the remaining space. Address fields turn a
   usable mailbox into a pill on space, Tab, or Enter. Autosave locally
   every 5 s while changed and on blur; save to the server every 30 s and
   on close. The footer has Discard on the left and Save, Save and Close,
   and Send on the right. Tab-bar close does the same Save and Close.
   Send stays disabled until O-5. Discard is explicit and goes on the
   tab-bar undo stack. Escape closes the tab: an unchanged draft closes
   at once; a changed draft asks Discard, Save as draft, or Cancel. */

import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { hexColor, mountColoris } from "../common/coloris.js";
import { createComposeHost } from "../compose/host.js";
import { blobUrl, fileAttachments, pathsOf, previewHtml } from "../compose/attach.js";
import { formatAttachSize } from "../compose/stats.js";

const LOCAL_MS = 5000;
const SERVER_MS = 30000;
const EMAIL_RE =
  /^[A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]+@[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?(?:\.[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)+$/;
const ADDR_FIELDS = ["replyTo", "to", "cc", "bcc"];
let dragAddr = null;

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function colorField(doc, form) {
  const input = doc.createElement("input");
  input.type = "text";
  input.className = "compose-color";
  input.setAttribute("aria-hidden", "true");
  input.tabIndex = -1;
  form.append(input);
  return input;
}

function placeComposeColor(input, left, top) {
  input.style.left = `${left}px`;
  input.style.top = `${top}px`;
  const field = input.parentElement;
  if (field && field.classList.contains("clr-field")) {
    field.style.left = `${left}px`;
    field.style.top = `${top}px`;
  }
}

function framePoint(frame, x, y) {
  if (!frame || typeof frame.getBoundingClientRect !== "function") {
    return { left: Number(x) || 0, top: Number(y) || 0 };
  }
  const box = frame.getBoundingClientRect();
  const width = frame.clientWidth || box.width || 1;
  const height = frame.clientHeight || box.height || 1;
  return {
    left: box.left + (Number(x) || 0) * (box.width / width),
    top: box.top + (Number(y) || 0) * (box.height / height),
  };
}

function openComposeColor(slot, request, frame) {
  if (!slot || !slot.colorInput || !request) {
    return;
  }
  const input = slot.colorInput;
  const point = framePoint(frame, request.x, request.y);
  placeComposeColor(input, point.left, point.top);
  const hex = hexColor(request.value);
  input.value = hex;
  slot.colorKind = request.kind === "back" ? "back" : "font";
  const swatches = typeof slot.swatches === "function" ? slot.swatches() : slot.swatches;
  void mountColoris(input, swatches).then(() => {
    placeComposeColor(input, point.left, point.top);
    input.click();
  });
}

export function usableEmail(text) {
  const raw = String(text || "").trim();
  if (raw === "") {
    return "";
  }
  const angled = raw.match(/<([^<>]+)>\s*$/);
  const email = (angled ? angled[1] : raw).trim();
  return EMAIL_RE.test(email) ? email : "";
}

function addrList(list) {
  const out = [];
  if (!Array.isArray(list)) {
    return out;
  }
  for (const item of list) {
    if (typeof item === "string") {
      const email = usableEmail(item);
      if (email !== "") {
        out.push({ name: "", email });
      }
      continue;
    }
    if (item && typeof item.email === "string") {
      const email = usableEmail(item.email) || item.email.trim();
      if (email !== "") {
        out.push({ name: textOf(item.name), email });
      }
    }
  }
  return out;
}

function paintLabelIcon(span, key, doc) {
  const node = iconNode(key, { icons: appliedIcons(), documentRef: doc });
  if (!node) {
    return;
  }
  node.setAttribute("aria-hidden", "true");
  node.draggable = false;
  span.append(node);
}

function headerRow(doc, label, name, iconKey, control) {
  const row = doc.createElement("div");
  row.className = "compose-row";
  const caption = doc.createElement("label");
  caption.className = "compose-label";
  caption.htmlFor = `compose-${name}`;
  const icon = doc.createElement("span");
  icon.className = "compose-label-icon";
  paintLabelIcon(icon, iconKey, doc);
  const text = doc.createElement("span");
  text.textContent = label;
  caption.append(icon, text);
  const focus = control.matches("input, select, textarea") ? control : control.querySelector("input");
  if (focus) {
    focus.id = `compose-${name}`;
    focus.setAttribute("aria-label", label);
  }
  row.append(caption, control);
  return row;
}

function createAddrField(doc, name, onChange, api) {
  const wrap = doc.createElement("div");
  wrap.className = "compose-addrs";
  wrap.dataset.addrField = name;
  const pills = doc.createElement("div");
  pills.className = "compose-pills";
  const input = doc.createElement("input");
  input.type = "text";
  input.name = name;
  input.autocomplete = "off";
  input.spellcheck = false;
  const suggest = doc.createElement("div");
  suggest.className = "compose-suggest";
  suggest.hidden = true;
  wrap.append(pills, input, suggest);
  const field = {
    wrap,
    input,
    addrs: [],
    name,
  };

  function paint() {
    pills.replaceChildren();
    field.addrs.forEach((addr, index) => {
      const pill = doc.createElement("span");
      pill.className = "compose-pill";
      pill.draggable = true;
      pill.dataset.index = String(index);
      const label = doc.createElement("span");
      label.className = "compose-pill-text";
      label.textContent = addr.email;
      const remove = doc.createElement("button");
      remove.type = "button";
      remove.className = "compose-pill-x";
      remove.setAttribute("aria-label", `Remove ${addr.email}`);
      remove.textContent = "×";
      remove.addEventListener("click", (event) => {
        event.preventDefault();
        field.addrs.splice(index, 1);
        paint();
        onChange();
      });
      pill.append(label, remove);
      pill.addEventListener("dragstart", (event) => {
        dragAddr = { from: name, index };
        if (event.dataTransfer) {
          event.dataTransfer.setData("text/plain", `${name}:${index}`);
          event.dataTransfer.effectAllowed = "move";
        }
        pill.classList.add("is-dragging");
      });
      pill.addEventListener("dragend", () => {
        pill.classList.remove("is-dragging");
        dragAddr = null;
      });
      pills.append(pill);
    });
  }

  function hideSuggest() {
    suggest.hidden = true;
    suggest.replaceChildren();
  }

  function addPill(nameText, email) {
    if (!field.addrs.some((item) => item.email.toLowerCase() === email.toLowerCase())) {
      field.addrs.push({ name: nameText || "", email });
    }
  }

  function commit(raw) {
    const email = usableEmail(raw);
    if (email === "") {
      return false;
    }
    const angled = String(raw || "").trim().match(/^(.*)<([^<>]+)>\s*$/);
    addPill(angled ? angled[1].trim().replace(/^"|"$/g, "") : "", email);
    input.value = "";
    input.classList.remove("is-invalid");
    hideSuggest();
    paint();
    onChange();
    return true;
  }

  function commitMany(raw) {
    const parts = String(raw || "").split(/[,;\n]+/);
    let kept = [];
    let added = false;
    for (const part of parts) {
      const email = usableEmail(part);
      if (email === "") {
        if (part.trim() !== "") {
          kept.push(part.trim());
        }
        continue;
      }
      const angled = part.trim().match(/^(.*)<([^<>]+)>\s*$/);
      addPill(angled ? angled[1].trim().replace(/^"|"$/g, "") : "", email);
      added = true;
    }
    input.value = kept.join(", ");
    if (added) {
      paint();
      onChange();
    }
    input.classList.toggle("is-invalid", kept.length > 0);
    hideSuggest();
    return kept.length === 0;
  }

  let suggestTimer = 0;
  function paintSuggest(matches) {
    suggest.replaceChildren();
    const rows = Array.isArray(matches) ? matches.slice(0, 8) : [];
    if (rows.length === 0) {
      hideSuggest();
      return;
    }
    rows.forEach((row, index) => {
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "compose-suggest-row";
      button.dataset.index = String(index);
      const bar = doc.createElement("span");
      bar.className = "compose-suggest-color";
      if (row && typeof row.color === "string" && row.color !== "") {
        bar.style.background = row.color;
      }
      const text = doc.createElement("span");
      text.className = "compose-suggest-text";
      const nameText = row && typeof row.name === "string" ? row.name : "";
      const email = row && typeof row.email === "string" ? row.email : "";
      text.textContent = nameText !== "" ? `${nameText} ${email}` : email;
      button.append(bar, text);
      button.addEventListener("mousedown", (event) => {
        event.preventDefault();
        if (email !== "") {
          addPill(nameText, email);
          input.value = "";
          paint();
          onChange();
        }
        hideSuggest();
      });
      suggest.append(button);
    });
    suggest.hidden = false;
  }

  function askSuggest() {
    const prefix = input.value.trim();
    if (prefix.length < 1 || !api || !api.contact || typeof api.contact.autocomplete !== "function") {
      hideSuggest();
      return;
    }
    void api.contact.autocomplete({ prefix, limit: 8 }).then((data) => {
      if (input.value.trim() !== prefix) {
        return;
      }
      paintSuggest(data && data.matches);
    }).catch(() => {
      hideSuggest();
    });
  }

  function takeDrop(payload) {
    const cut = String(payload || "").split(":");
    if (cut.length !== 2) {
      return null;
    }
    const from = cut[0];
    const index = Number(cut[1]);
    if (!ADDR_FIELDS.includes(from) || !Number.isInteger(index) || index < 0) {
      return null;
    }
    return { from, index };
  }

  input.addEventListener("keydown", (event) => {
    if (event.key === " " || event.key === "Tab" || event.key === "Enter") {
      if (input.value.trim() === "") {
        return;
      }
      if (!suggest.hidden && event.key === "Enter") {
        const first = suggest.querySelector(".compose-suggest-row");
        if (first) {
          event.preventDefault();
          first.dispatchEvent(new Event("mousedown"));
          return;
        }
      }
      if (commitMany(input.value) || commit(input.value)) {
        if (event.key !== "Tab") {
          event.preventDefault();
        }
        return;
      }
      input.classList.add("is-invalid");
      if (event.key !== "Tab") {
        event.preventDefault();
      }
    }
    if (event.key === "Escape") {
      if (!suggest.hidden) {
        event.preventDefault();
        event.stopPropagation();
        hideSuggest();
      }
    }
    if (event.key === "Backspace" && input.value === "" && field.addrs.length > 0) {
      field.addrs.pop();
      paint();
      onChange();
    }
  });
  input.addEventListener("input", () => {
    if (suggestTimer) {
      clearTimeout(suggestTimer);
    }
    suggestTimer = setTimeout(askSuggest, 80);
  });
  input.addEventListener("paste", (event) => {
    const text = event.clipboardData ? event.clipboardData.getData("text") : "";
    if (text !== "" && /[,;\n]/.test(text)) {
      event.preventDefault();
      commitMany(`${input.value}${text}`);
    }
  });
  input.addEventListener("blur", () => {
    hideSuggest();
    if (input.value.trim() !== "") {
      if (!commitMany(input.value) && !commit(input.value)) {
        input.classList.add("is-invalid");
      }
    }
  });
  wrap.addEventListener("dragover", (event) => {
    event.preventDefault();
    if (event.dataTransfer) {
      event.dataTransfer.dropEffect = "move";
    }
  });
  wrap.addEventListener("drop", (event) => {
    event.preventDefault();
    const payload = event.dataTransfer ? event.dataTransfer.getData("text/plain") : "";
    const move = takeDrop(payload) || dragAddr;
    dragAddr = null;
    if (!move) {
      return;
    }
    wrap.dispatchEvent(new CustomEvent("compose-addr-drop", { bubbles: true, detail: move }));
  });
  field.paint = paint;
  field.set = (list) => {
    field.addrs = addrList(list);
    input.value = "";
    input.classList.remove("is-invalid");
    paint();
  };
  field.value = () => field.addrs.map((item) => ({ name: item.name, email: item.email }));
  field.pending = () => input.value.trim();
  return field;
}

function paintChips(slot) {
  if (!slot || !slot.chips) {
    return;
  }
  const doc = slot.chips.ownerDocument;
  slot.chips.replaceChildren();
  for (const row of fileAttachments(slot.attachments)) {
    const chip = doc.createElement("span");
    chip.className = "compose-chip";
    const name = doc.createElement("span");
    name.className = "compose-chip-name";
    name.textContent = typeof row.name === "string" ? row.name : "";
    const size = doc.createElement("span");
    size.className = "compose-chip-size";
    size.textContent = formatAttachSize(row.size);
    const remove = doc.createElement("button");
    remove.type = "button";
    remove.className = "compose-chip-x";
    remove.setAttribute("aria-label", "Remove");
    remove.textContent = "×";
    remove.addEventListener("click", () => {
      void detachOne(slot, row.id);
    });
    chip.append(name, size, remove);
    slot.chips.append(chip);
  }
}

async function detachOne(slot, id) {
  if (!slot || !slot.draftId || typeof id !== "string") {
    return;
  }
  try {
    const draft = await apiDraft(slot).draft.detach({ draftId: slot.draftId, id });
    slot.attachments = draft && Array.isArray(draft.attachments) ? draft.attachments : [];
    paintChips(slot);
    if (slot.body && typeof slot.body.setDraft === "function") {
      slot.body.setDraft({ raId: slot.raId, attachments: slot.attachments });
    }
    markDirtySlot(slot);
  } catch (err) {
    reportSlot(slot, err);
  }
}

function apiDraft(slot) {
  return slot && slot.api ? slot.api : {};
}

function markDirtySlot(slot) {
  if (slot && typeof slot.markDirty === "function") {
    slot.markDirty();
  }
}

function reportSlot(slot, err) {
  if (slot && typeof slot.report === "function") {
    slot.report(err);
  }
}

function mediaPath(path) {
  return /\.(png|jpe?g|gif|webp|mp4|webm)$/i.test(typeof path === "string" ? path : "");
}

async function attachPaths(slot, paths, inlineDrop) {
  if (!slot || !slot.draftId || !Array.isArray(paths) || paths.length === 0) {
    return;
  }
  const api = apiDraft(slot);
  try {
    for (const path of paths) {
      const asInline = slot.forceMedia === true || (inlineDrop === true && mediaPath(path));
      const draft = await api.draft.attach({
        draftId: slot.draftId,
        path,
        inline: asInline,
      });
      slot.attachments = draft && Array.isArray(draft.attachments) ? draft.attachments : slot.attachments;
      slot.raId = draft && typeof draft.raId === "string" ? draft.raId : slot.raId;
      if (asInline && slot.body && typeof slot.body.insertMedia === "function") {
        const last = slot.attachments[slot.attachments.length - 1];
        if (last && last.hash) {
          const video = slot.mediaKind === "video" || (typeof last.mime === "string" && last.mime.startsWith("video/"));
          slot.body.insertMedia(video ? "video" : "image", blobUrl(slot.raId, last.hash), last.mime || "");
        }
      }
    }
    paintChips(slot);
    if (slot.body && typeof slot.body.setDraft === "function") {
      slot.body.setDraft({ raId: slot.raId, attachments: slot.attachments });
    }
    markDirtySlot(slot);
  } catch (err) {
    reportSlot(slot, err);
  }
}

async function pickAttach(slot, inline) {
  const host = slot && slot.host;
  const dialog = host && host.dialog;
  if (!dialog || typeof dialog.open !== "function") {
    return;
  }
  const picked = await dialog.open({
    multiple: inline !== true,
    title: inline === true ? "Insert" : "Attach",
  });
  await attachPaths(slot, pathsOf(picked), inline === true);
}

async function pickMedia(slot, kind) {
  if (slot) {
    slot.forceMedia = true;
    slot.mediaKind = kind;
  }
  await pickAttach(slot, true);
  if (slot) {
    slot.forceMedia = false;
  }
}

async function insertChosenSignature(slot, id) {
  const api = apiDraft(slot);
  const rows = Array.isArray(slot.signatureRows) ? slot.signatureRows : [];
  const row = rows.find((item) => item && item.id === id);
  if (!row || !slot.body) {
    return;
  }
  const html = previewHtml(typeof row.html === "string" ? row.html : "", row.parts, slot.raId);
  if (typeof slot.body.insertSignature === "function") {
    slot.body.insertSignature(html, typeof row.text === "string" ? row.text : "");
  }
  markDirtySlot(slot);
}

export function createDraftTabs(options = {}) {
  const api = options.api || {};
  const slots = new Map();

  function slotOf(tabId) {
    return typeof tabId === "string" ? slots.get(tabId) || null : null;
  }

  function report(err) {
    if (typeof options.onError === "function") {
      options.onError(err instanceof Error ? err.message : String(err));
    }
  }

  async function readForm(slot) {
    const from = slot.from.value;
    const body = slot.body && typeof slot.body.get === "function"
      ? await slot.body.get()
      : { html: "", text: "" };
    return {
      to: slot.to.value(),
      cc: slot.cc.value(),
      bcc: slot.bcc.value(),
      replyTo: slot.replyTo.value(),
      subject: slot.subject.value,
      html: body.html,
      text: body.text,
      identityId: from !== "" ? from : undefined,
    };
  }

  function snapshotOf(slot, form) {
    return {
      identityId: form && typeof form.identityId === "string" ? form.identityId : "",
      replyTo: form && Array.isArray(form.replyTo) ? form.replyTo : [],
      to: form && Array.isArray(form.to) ? form.to : [],
      cc: form && Array.isArray(form.cc) ? form.cc : [],
      bcc: form && Array.isArray(form.bcc) ? form.bcc : [],
      subject: form && typeof form.subject === "string" ? form.subject : "",
      html: form && typeof form.html === "string" ? form.html : "",
      text: form && typeof form.text === "string" ? form.text : "",
      pending: {
        replyTo: slot.replyTo && typeof slot.replyTo.pending === "function" ? slot.replyTo.pending() : "",
        to: slot.to && typeof slot.to.pending === "function" ? slot.to.pending() : "",
        cc: slot.cc && typeof slot.cc.pending === "function" ? slot.cc.pending() : "",
        bcc: slot.bcc && typeof slot.bcc.pending === "function" ? slot.bcc.pending() : "",
      },
    };
  }

  async function formChanged(slot) {
    if (!slot) {
      return false;
    }
    if (!slot.opened) {
      return slot.dirty === true;
    }
    const now = snapshotOf(slot, await readForm(slot));
    return JSON.stringify(now) !== JSON.stringify(slot.opened);
  }

  function fillFrom(slot, identities, chosen) {
    const select = slot.from;
    const doc = select.ownerDocument;
    select.replaceChildren();
    const groups = new Map();
    for (const row of Array.isArray(identities) ? identities : []) {
      if (!row || typeof row.id !== "string") {
        continue;
      }
      const number = typeof row.number === "string" && row.number !== "" ? row.number : (row.accountId || "");
      if (!groups.has(number)) {
        groups.set(number, []);
      }
      groups.get(number).push(row);
    }
    for (const [number, rows] of groups) {
      const group = doc.createElement("optgroup");
      group.label = number;
      for (const row of rows) {
        const option = doc.createElement("option");
        option.value = row.id;
        option.textContent = typeof row.email === "string" && row.email !== "" ? row.email : row.id;
        group.append(option);
      }
      select.append(group);
    }
    if (typeof chosen === "string" && chosen !== "") {
      select.value = chosen;
    }
    if (select.value === "" && select.options.length > 0) {
      select.selectedIndex = 0;
    }
  }

  async function paint(slot, draft) {
    fillFrom(slot, slot.identities, draft && draft.identityId);
    slot.replyTo.set(draft && draft.replyTo);
    slot.to.set(draft && draft.to);
    slot.cc.set(draft && draft.cc);
    slot.bcc.set(draft && draft.bcc);
    slot.subject.value = textOf(draft && draft.subject);
    slot.format = draft && draft.format === "plain" ? "plain" : "html";
    slot.raId = draft && typeof draft.raId === "string" ? draft.raId : slot.raId;
    slot.attachments = draft && Array.isArray(draft.attachments) ? draft.attachments : [];
    let signatures = [];
    if (api.signature && typeof api.signature.list === "function") {
      try {
        const listed = await api.signature.list();
        signatures = listed && Array.isArray(listed.signatures)
          ? listed.signatures.map((row) => ({ id: row.id, name: row.name }))
          : [];
        slot.signatureRows = listed && Array.isArray(listed.signatures) ? listed.signatures : [];
      } catch (err) {
        report(err);
      }
    }
    if (slot.body && typeof slot.body.set === "function") {
      await slot.body.set({
        html: textOf(draft && draft.html),
        text: textOf(draft && draft.text),
        quoteHtml: textOf(draft && draft.quoteHtml),
        quoteText: textOf(draft && draft.quoteText),
        format: slot.format,
        raId: slot.raId,
        attachments: slot.attachments,
        signatures,
      });
    }
    paintChips(slot);
    if (slot.body && typeof slot.body.settle === "function") {
      await slot.body.settle();
    }
    slot.opened = snapshotOf(slot, await readForm(slot));
    slot.dirty = false;
    if (typeof options.onTitle === "function") {
      options.onTitle(slot.tabId, slot.subject.value);
    }
  }

  function markDirty(slot) {
    slot.dirty = true;
    slot.needsServer = true;
  }

  async function save(slot, server, force) {
    if (!slot || slot.discarded || !slot.draftId) {
      return true;
    }
    if (force !== true) {
      if (server === true) {
        if (!slot.dirty && !slot.needsServer) {
          return true;
        }
      } else if (!slot.dirty) {
        return true;
      }
    }
    const body = { id: slot.draftId, ...(await readForm(slot)) };
    if (body.identityId === undefined) {
      delete body.identityId;
    }
    if (server === true) {
      body.server = true;
    }
    try {
      const draft = await api.draft.save(body);
      slot.dirty = false;
      if (server === true) {
        slot.needsServer = false;
      }
      if (draft && typeof draft.subject === "string" && typeof options.onTitle === "function") {
        options.onTitle(slot.tabId, draft.subject);
      }
      return true;
    } catch (err) {
      report(err);
      return false;
    }
  }

  function arm(slot) {
    if (!slot) {
      return;
    }
    if (slot.localTimer) {
      clearTimeout(slot.localTimer);
    }
    if (slot.serverTimer) {
      clearTimeout(slot.serverTimer);
    }
    slot.localTimer = setTimeout(() => {
      slot.localTimer = 0;
      if (slot.dirty) {
        void save(slot, false);
      }
    }, LOCAL_MS);
    slot.serverTimer = setTimeout(() => {
      slot.serverTimer = 0;
      if (slot.needsServer) {
        void save(slot, true);
      }
      arm(slot);
    }, SERVER_MS);
  }

  function clearTimers(slot) {
    if (!slot) {
      return;
    }
    if (slot.localTimer) {
      clearTimeout(slot.localTimer);
      slot.localTimer = 0;
    }
    if (slot.serverTimer) {
      clearTimeout(slot.serverTimer);
      slot.serverTimer = 0;
    }
  }

  async function saveNow(slot, close) {
    if (!slot) {
      return;
    }
    const local = await save(slot, false, true);
    const remote = local ? await save(slot, true, true) : false;
    if (remote && close && typeof options.onCloseTab === "function") {
      options.onCloseTab(slot.tabId);
    }
  }

  function toolButton(doc, key, label, text) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "pav-labeled-action";
    button.dataset.pavTip = label;
    button.setAttribute("aria-label", label);
    const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
    if (icon) {
      icon.draggable = false;
      button.append(icon);
    }
    const caption = doc.createElement("span");
    caption.className = "pav-action-label";
    caption.textContent = text;
    button.append(caption);
    return button;
  }

  async function discard(slot) {
    if (!slot || !slot.draftId) {
      return;
    }
    const saved = await save(slot, false);
    if (!saved) {
      return;
    }
    try {
      const reply = await api.draft.discard({ id: slot.draftId });
      slot.discarded = true;
      slot.dirty = false;
      if (typeof options.onDiscard === "function") {
        await options.onDiscard(reply, slot);
      }
      slot.quietClose = true;
      if (typeof options.onCloseTab === "function") {
        options.onCloseTab(slot.tabId);
      }
    } catch (err) {
      report(err);
    }
  }

  async function escapeClose(slot) {
    if (!slot || slot.discarded || slot.closing) {
      return;
    }
    slot.closing = true;
    try {
      if (slot.painting) {
        await slot.painting;
      }
      if (!(await formChanged(slot))) {
        slot.quietClose = true;
        if (typeof options.onCloseTab === "function") {
          options.onCloseTab(slot.tabId);
        }
        return;
      }
      const dialogs = options.dialogs;
      if (!dialogs || typeof dialogs.actions !== "function") {
        return;
      }
      const choice = await dialogs.actions({
        title: "Close this draft?",
        text: "This draft has changes.",
        buttons: [
          { id: "discard", label: "Discard", danger: true },
          { id: "save", label: "Save as draft" },
          { id: "cancel", label: "Cancel" },
        ],
      });
      if (choice === "discard") {
        await discard(slot);
      } else if (choice === "save") {
        await saveNow(slot, true);
      }
    } finally {
      slot.closing = false;
    }
  }

  const view = {
    resolve(ctx) {
      return Boolean(ctx && typeof ctx.draftId === "string" && ctx.draftId !== "");
    },
    create(el, ctx) {
      const doc = el.ownerDocument;
      const tabId = ctx && typeof ctx.id === "string" ? ctx.id : "";
      const draftId = ctx && typeof ctx.draftId === "string" ? ctx.draftId : "";
      el.classList.add("mail-compose");
      const form = doc.createElement("form");
      form.className = "compose-form";
      form.addEventListener("submit", (event) => {
        event.preventDefault();
      });
      const header = doc.createElement("div");
      header.className = "compose-header";
      const from = doc.createElement("select");
      from.name = "from";
      const slot = {
        tabId,
        draftId,
        from,
        replyTo: null,
        to: null,
        cc: null,
        bcc: null,
        subject: null,
        body: null,
        identities: [],
        dirty: false,
        needsServer: false,
        discarded: false,
        quietClose: false,
        closing: false,
        painting: null,
        opened: null,
        localTimer: 0,
        serverTimer: 0,
        raId: "",
        attachments: [],
        signatureRows: [],
        chips: null,
        host: options.host || null,
        api,
        report,
        markDirty() {
          markDirty(slot);
          arm(slot);
        },
      };
      const replyTo = createAddrField(doc, "replyTo", () => {
        markDirty(slot);
        arm(slot);
      }, api);
      const to = createAddrField(doc, "to", () => {
        markDirty(slot);
        arm(slot);
      }, api);
      const cc = createAddrField(doc, "cc", () => {
        markDirty(slot);
        arm(slot);
      }, api);
      const bcc = createAddrField(doc, "bcc", () => {
        markDirty(slot);
        arm(slot);
      }, api);
      const subject = doc.createElement("input");
      subject.type = "text";
      subject.name = "subject";
      const bodyWrap = doc.createElement("div");
      bodyWrap.className = "compose-body";
      const body = createComposeHost(bodyWrap, {
        api,
        onDirty() {
          markDirty(slot);
          arm(slot);
        },
        onZoom(delta, bar) {
          if (typeof options.onZoom === "function") {
            options.onZoom(delta, bar);
          }
        },
        onColor(request, frame) {
          openComposeColor(slot, request, frame);
        },
        onCommand(name) {
          if (name === "save") {
            void saveNow(slot, false);
          } else if (name === "close") {
            void escapeClose(slot);
          }
        },
        onError: report,
        onHistory() {
          if (typeof options.onHistory === "function") {
            options.onHistory();
          }
        },
        onMedia(kind) {
          void pickMedia(slot, kind);
        },
        onSignature(id) {
          void insertChosenSignature(slot, id);
        },
      });
      const actions = doc.createElement("div");
      actions.className = "compose-actions button-bar pav-module-footer";
      actions.setAttribute("role", "toolbar");
      actions.setAttribute("aria-label", "Composer");
      const discardBtn = toolButton(doc, "mail.compose.discard", "Discard", "Discard");
      const attachBtn = toolButton(doc, "mail.compose.attach", "Attach", "Attach");
      const chips = doc.createElement("div");
      chips.className = "compose-chips";
      const right = doc.createElement("div");
      right.className = "pav-module-footer-end";
      const saveBtn = toolButton(doc, "mail.compose.save", "Save", "Save");
      const saveCloseBtn = toolButton(doc, "mail.compose.saveClose", "Save and Close", "Save and Close");
      const sendBtn = toolButton(doc, "mail.compose.send", "Send", "Send");
      sendBtn.disabled = true;
      sendBtn.dataset.pavTip = "Send is not available yet";
      right.append(saveBtn, saveCloseBtn, sendBtn);
      actions.append(discardBtn, attachBtn, chips, right);
      slot.chips = chips;
      slot.attachBtn = attachBtn;
      header.append(
        headerRow(doc, "From", "from", "mail.compose.from", from),
        headerRow(doc, "Reply-To", "replyTo", "mail.compose.replyTo", replyTo.wrap),
        headerRow(doc, "To", "to", "mail.compose.to", to.wrap),
        headerRow(doc, "Cc", "cc", "mail.compose.cc", cc.wrap),
        headerRow(doc, "Bcc", "bcc", "mail.compose.bcc", bcc.wrap),
        headerRow(doc, "Subject", "subject", "mail.compose.subject", subject),
      );
      form.append(header, bodyWrap, actions);
      form.addEventListener("keydown", (event) => {
        if (event.key !== "Escape" || event.defaultPrevented) {
          return;
        }
        event.preventDefault();
        void escapeClose(slot);
      });
      el.append(form);
      slot.replyTo = replyTo;
      slot.to = to;
      slot.cc = cc;
      slot.bcc = bcc;
      slot.subject = subject;
      slot.body = body;
      slot.colorInput = colorField(doc, form);
      slot.swatches = options.swatches;
      slot.colorInput.addEventListener("input", () => {
        if (!slot.body || typeof slot.body.applyColor !== "function") {
          return;
        }
        const next = hexColor(slot.colorInput.value) || slot.colorInput.value;
        slot.body.applyColor(slot.colorKind === "back" ? "back" : "font", next);
      });
      slots.set(tabId, slot);
      form.addEventListener("compose-addr-drop", (event) => {
        const move = event.detail;
        const targetName = event.target.closest("[data-addr-field]")?.dataset.addrField;
        if (!move || !ADDR_FIELDS.includes(targetName) || move.from === targetName) {
          return;
        }
        const source = slot[move.from];
        const dest = slot[targetName];
        if (!source || !dest || !source.addrs[move.index]) {
          return;
        }
        const [addr] = source.addrs.splice(move.index, 1);
        if (!dest.addrs.some((item) => item.email.toLowerCase() === addr.email.toLowerCase())) {
          dest.addrs.push(addr);
        }
        source.paint();
        dest.paint();
        markDirty(slot);
        arm(slot);
      });
      for (const input of [slot.from, slot.subject]) {
        input.addEventListener("input", () => {
          markDirty(slot);
          arm(slot);
        });
        input.addEventListener("change", () => {
          markDirty(slot);
          arm(slot);
        });
        input.addEventListener("blur", () => {
          if (slot.dirty) {
            void save(slot, false);
          }
        });
      }
      for (const field of [slot.replyTo, slot.to, slot.cc, slot.bcc]) {
        field.input.addEventListener("blur", () => {
          if (slot.dirty) {
            void save(slot, false);
          }
        });
      }
      discardBtn.addEventListener("click", () => {
        void discard(slot);
      });
      attachBtn.addEventListener("click", () => {
        void pickAttach(slot, false);
      });
      form.addEventListener("dragover", (event) => {
        event.preventDefault();
      });
      form.addEventListener("drop", (event) => {
        event.preventDefault();
        const files = event.dataTransfer && event.dataTransfer.files ? [...event.dataTransfer.files] : [];
        const paths = files.map((file) => file.path).filter((path) => typeof path === "string" && path !== "");
        const onEditor = event.target && event.target.closest && event.target.closest(".compose-body");
        void attachPaths(slot, paths, onEditor === true || Boolean(onEditor));
      });
      saveBtn.addEventListener("click", () => {
        void saveNow(slot, false);
      });
      saveCloseBtn.addEventListener("click", () => {
        void saveNow(slot, true);
      });
      if (typeof options.onPaint === "function") {
        options.onPaint(el);
      }
      const load = ctx && ctx.messageId
        ? api.draft.get({ messageId: ctx.messageId })
        : api.draft.get({ id: draftId });
      void Promise.all([Promise.resolve(load), api.identity.list()]).then(([draft, listed]) => {
        if (!slots.has(tabId)) {
          return;
        }
        slot.identities = listed && Array.isArray(listed.identities) ? listed.identities : [];
        if (draft && typeof draft.id === "string") {
          slot.draftId = draft.id;
        }
        slot.raId = draft && typeof draft.raId === "string" ? draft.raId : "";
        slot.attachments = draft && Array.isArray(draft.attachments) ? draft.attachments : [];
        slot.painting = paint(slot, draft).then(() => {
          arm(slot);
        });
      }).catch(report);
    },
    onOpen(ctx) {
      const slot = slotOf(ctx && ctx.id);
      if (slot && slot.subject) {
        slot.subject.focus();
      }
      if (slot && slot.body && typeof slot.body.refreshChrome === "function") {
        slot.body.refreshChrome();
      }
    },
    async unsaved(ctx) {
      const slot = slotOf(ctx && ctx.id);
      if (!slot || slot.discarded || slot.quietClose) {
        return false;
      }
      const local = await save(slot, false, true);
      const remote = local ? await save(slot, true, true) : false;
      return remote !== true;
    },
    onClose(ctx) {
      const tabId = ctx && typeof ctx.id === "string" ? ctx.id : "";
      const slot = slotOf(tabId);
      if (slot) {
        clearTimers(slot);
        if (slot.body && typeof slot.body.destroy === "function") {
          slot.body.destroy();
        }
        slots.delete(tabId);
      }
    },
  };

  const host = options.host || null;
  if (host && typeof host.onFileDrop === "function") {
    host.onFileDrop((paths, point) => {
      const open = [...slots.values()].find((slot) => slot && slot.chips && slot.chips.isConnected);
      if (!open) {
        return;
      }
      const scale = typeof window !== "undefined" && window.devicePixelRatio ? window.devicePixelRatio : 1;
      const x = (point && point.x ? point.x : 0) / scale;
      const y = (point && point.y ? point.y : 0) / scale;
      const hit = typeof document !== "undefined" ? document.elementFromPoint(x, y) : null;
      const onEditor = Boolean(hit && hit.closest && hit.closest(".compose-body, .compose-frame-hold"));
      void attachPaths(open, pathsOf(paths), onEditor);
    });
  }

  return {
    view,
    saveAll(server) {
      const jobs = [];
      for (const slot of slots.values()) {
        jobs.push(save(slot, server === true));
      }
      return Promise.all(jobs);
    },
    stopAll() {
      for (const slot of slots.values()) {
        clearTimers(slot);
        if (slot.body && typeof slot.body.destroy === "function") {
          slot.body.destroy();
        }
      }
      slots.clear();
    },
    setBodyZoom(scale) {
      for (const slot of slots.values()) {
        if (slot.body && typeof slot.body.setZoom === "function") {
          slot.body.setZoom(scale);
        }
      }
    },
    refreshChrome() {
      for (const slot of slots.values()) {
        if (slot.body && typeof slot.body.refreshChrome === "function") {
          slot.body.refreshChrome();
        }
      }
    },
    refreshIcons() {
      for (const slot of slots.values()) {
        if (slot.body && typeof slot.body.refreshIcons === "function") {
          slot.body.refreshIcons();
        }
      }
    },
    history(tabId) {
      const slot = slotOf(tabId);
      if (!slot || !slot.body || typeof slot.body.history !== "function") {
        return { undo: false, redo: false };
      }
      return slot.body.history();
    },
    undo(tabId) {
      const slot = slotOf(tabId);
      if (!slot || !slot.body || typeof slot.body.undo !== "function") {
        return false;
      }
      const state = slot.body.history();
      if (!state.undo) {
        return false;
      }
      slot.body.undo();
      return true;
    },
    redo(tabId) {
      const slot = slotOf(tabId);
      if (!slot || !slot.body || typeof slot.body.redo !== "function") {
        return false;
      }
      const state = slot.body.history();
      if (!state.redo) {
        return false;
      }
      slot.body.redo();
      return true;
    },
  };
}

export function draftTitle(subject) {
  return typeof subject === "string" && subject.trim() !== "" ? subject : "New message";
}
