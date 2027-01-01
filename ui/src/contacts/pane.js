/* Contact pane. When a contact is open, the pane is the editor. Known fields
   stay visible and blank when empty. Header Email starts a draft. Header
   phone copies the number. */

import { createHtmlPane } from "../common/htmlpane.js";
import { appliedIcons, iconNode } from "../common/icons/registry.js";

const EMAIL_SLOTS = [
  { id: "e-work", label: "Work email", kinds: ["work"] },
  { id: "e-personal", label: "Personal email", kinds: ["personal", "home", "private"] },
];
const PHONE_SLOTS = [
  { id: "p-mobile", label: "Mobile", kinds: ["mobile", "cell"] },
  { id: "p-work", label: "Work phone", kinds: ["work"] },
  { id: "p-home", label: "Home phone", kinds: ["home"] },
];
const TABS = [
  { id: "timeline", label: "Timeline", icon: "filter.clock", empty: "A timeline for this person comes later." },
  { id: "mail", label: "Mail", icon: "ui.envelope", empty: "Mail with this person comes later." },
  { id: "calendar", label: "Calendar", icon: "nav.calendars", empty: "Calendar events with this person come later." },
  { id: "files", label: "Files", icon: "nav.files", empty: "Files for this person come later." },
];

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function looksHtml(value) {
  return typeof value === "string" && /<\/?[a-z][\s\S]*>/i.test(value);
}

function cloneCard(card) {
  return card && typeof card === "object" ? structuredClone(card) : {};
}

function mapEntries(map) {
  if (!map || typeof map !== "object" || Array.isArray(map)) {
    return [];
  }
  return Object.entries(map).filter(([, item]) => item && typeof item === "object");
}

function firstPhoto(card, raId) {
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

function namePart(card, kind) {
  const comps = card && card.name && Array.isArray(card.name.components) ? card.name.components : [];
  for (const item of comps) {
    if (item && item.kind === kind && typeof item.value === "string") {
      return item.value;
    }
  }
  return "";
}

function setNamePart(card, kind, value) {
  if (!card.name || typeof card.name !== "object") {
    card.name = {};
  }
  const comps = Array.isArray(card.name.components) ? card.name.components.filter((item) => item && item.kind !== kind) : [];
  if (value !== "") {
    comps.push({ kind, value });
  }
  card.name.components = comps;
  const given = namePart(card, "given");
  const surname = namePart(card, "surname");
  card.name.full = [given, surname].filter((part) => part !== "").join(" ") || textOf(card.name.full);
}

function typedMap(card, key) {
  if (!card[key] || typeof card[key] !== "object" || Array.isArray(card[key])) {
    card[key] = {};
  }
  return card[key];
}

function nextKey(map, prefix) {
  let n = 1;
  while (map[`${prefix}${n}`]) {
    n += 1;
  }
  return `${prefix}${n}`;
}

function noteValue(card) {
  for (const item of Object.values((card && card.notes) || {})) {
    if (item && typeof item.note === "string") {
      return item.note;
    }
  }
  return "";
}

function birthdayValue(card) {
  for (const item of Object.values((card && card.anniversaries) || {})) {
    if (item && (item.kind === "birth" || item.kind === "birthday") && item.date && typeof item.date.year === "number") {
      const month = String(item.date.month || 1).padStart(2, "0");
      const day = String(item.date.day || 1).padStart(2, "0");
      return `${item.date.year}-${month}-${day}`;
    }
    if (item && typeof item.date === "string") {
      return item.date;
    }
  }
  return "";
}

function kindOf(item) {
  const contexts = item && item.contexts && typeof item.contexts === "object" ? item.contexts : {};
  for (const key of Object.keys(contexts)) {
    if (contexts[key]) {
      return key.toLowerCase();
    }
  }
  return textOf(item && item.type).toLowerCase();
}

function itemFilled(item, valueKey) {
  return textOf(item && item[valueKey]).trim() !== "";
}

function assignSlots(map, slots, valueKey) {
  const used = new Set();
  const assigned = {};
  for (const slot of slots) {
    for (const [id, item] of mapEntries(map)) {
      if (used.has(id) || (valueKey && !itemFilled(item, valueKey))) {
        continue;
      }
      if (slot.kinds.includes(kindOf(item))) {
        assigned[slot.id] = { id, item };
        used.add(id);
        break;
      }
    }
  }
  for (const slot of slots) {
    if (assigned[slot.id]) {
      continue;
    }
    for (const [id, item] of mapEntries(map)) {
      if (used.has(id)) {
        continue;
      }
      if (valueKey && !itemFilled(item, valueKey)) {
        continue;
      }
      assigned[slot.id] = { id, item };
      used.add(id);
      break;
    }
  }
  return {
    assigned,
    extras: mapEntries(map).filter(([id]) => !used.has(id)),
  };
}

function primaryEmail(map) {
  const rows = mapEntries(map);
  const marked = rows.find(([, item]) => item.pref === 1 && textOf(item.address).trim() !== "");
  if (marked) {
    return textOf(marked[1].address).trim();
  }
  const personal = rows.find(([, item]) => ["personal", "home", "private"].includes(kindOf(item)) && textOf(item.address).trim() !== "");
  if (personal) {
    return textOf(personal[1].address).trim();
  }
  const work = rows.find(([, item]) => kindOf(item) === "work" && textOf(item.address).trim() !== "");
  if (work) {
    return textOf(work[1].address).trim();
  }
  for (const [, item] of rows) {
    const value = textOf(item.address).trim();
    if (value !== "") {
      return value;
    }
  }
  return "";
}

function setPrimaryEmail(card, id) {
  const map = typedMap(card, "emails");
  for (const [key, item] of mapEntries(map)) {
    if (key === id) {
      item.pref = 1;
    } else {
      delete item.pref;
    }
  }
}

function firstFilled(map, valueKey, slots) {
  if (valueKey === "address") {
    return primaryEmail(map);
  }
  const { assigned, extras } = assignSlots(map, slots, valueKey);
  for (const slot of slots) {
    const row = assigned[slot.id];
    const value = row ? textOf(row.item[valueKey]).trim() : "";
    if (value !== "") {
      return value;
    }
  }
  for (const [, item] of extras) {
    const value = textOf(item[valueKey]).trim();
    if (value !== "") {
      return value;
    }
  }
  return "";
}

function firstMapItem(card, key) {
  const rows = mapEntries(card && card[key]);
  return rows.length > 0 ? rows[0] : null;
}

function displayName(card) {
  const full = textOf(card && card.name && card.name.full).trim();
  if (full !== "") {
    return full;
  }
  return [namePart(card, "given"), namePart(card, "surname")].filter((part) => part !== "").join(" ");
}

function orgName(card) {
  const row = firstMapItem(card, "organizations");
  return row ? textOf(row[1].name).trim() : "";
}

function titleName(card) {
  const row = firstMapItem(card, "titles");
  return row ? textOf(row[1].name).trim() : "";
}

function streetOf(item) {
  if (!item) {
    return "";
  }
  if (item.street && item.street[0] && typeof item.street[0].name === "string") {
    return item.street[0].name;
  }
  return textOf(item.full);
}

function stripEmptyMap(card, key, valueKey) {
  if (!card[key] || typeof card[key] !== "object") {
    return;
  }
  for (const [id, item] of Object.entries(card[key])) {
    if (!item || typeof item !== "object" || textOf(item[valueKey]).trim() === "") {
      delete card[key][id];
    }
  }
  if (Object.keys(card[key]).length === 0) {
    delete card[key];
  }
}

function stripCard(card) {
  stripEmptyMap(card, "emails", "address");
  stripEmptyMap(card, "phones", "number");
  if (card.organizations && typeof card.organizations === "object") {
    for (const [id, item] of Object.entries(card.organizations)) {
      if (!item || textOf(item.name).trim() === "") {
        delete card.organizations[id];
      }
    }
    if (Object.keys(card.organizations).length === 0) {
      delete card.organizations;
    }
  }
  if (card.titles && typeof card.titles === "object") {
    for (const [id, item] of Object.entries(card.titles)) {
      if (!item || textOf(item.name).trim() === "") {
        delete card.titles[id];
      }
    }
    if (Object.keys(card.titles).length === 0) {
      delete card.titles;
    }
  }
  if (card.nicknames && typeof card.nicknames === "object") {
    for (const [id, item] of Object.entries(card.nicknames)) {
      if (!item || textOf(item.name).trim() === "") {
        delete card.nicknames[id];
      }
    }
    if (Object.keys(card.nicknames).length === 0) {
      delete card.nicknames;
    }
  }
  if (card.onlineServices && typeof card.onlineServices === "object") {
    for (const [id, item] of Object.entries(card.onlineServices)) {
      if (!item || (textOf(item.uri).trim() === "" && textOf(item.user).trim() === "")) {
        delete card.onlineServices[id];
      }
    }
    if (Object.keys(card.onlineServices).length === 0) {
      delete card.onlineServices;
    }
  }
  if (card.addresses && typeof card.addresses === "object") {
    for (const [id, item] of Object.entries(card.addresses)) {
      const empty = !item
        || (streetOf(item).trim() === ""
          && textOf(item.locality).trim() === ""
          && textOf(item.region).trim() === ""
          && textOf(item.postcode).trim() === ""
          && textOf(item.country).trim() === "");
      if (empty) {
        delete card.addresses[id];
      }
    }
    if (Object.keys(card.addresses).length === 0) {
      delete card.addresses;
    }
  }
  if (card.notes && typeof card.notes === "object") {
    for (const [id, item] of Object.entries(card.notes)) {
      if (!item || textOf(item.note).trim() === "") {
        delete card.notes[id];
      }
    }
    if (Object.keys(card.notes).length === 0) {
      delete card.notes;
    }
  }
}

function fileDataUrl(file) {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(typeof reader.result === "string" ? reader.result : "");
    reader.onerror = () => reject(new Error("Could not read that picture."));
    reader.readAsDataURL(file);
  });
}

async function cropPng(file) {
  const url = await fileDataUrl(file);
  if (url === "") {
    throw new Error("Could not read that picture.");
  }
  const image = await new Promise((resolve, reject) => {
    const img = new Image();
    img.onload = () => resolve(img);
    img.onerror = () => reject(new Error("Could not read that picture."));
    img.src = url;
  });
  const side = Math.min(image.naturalWidth || image.width, image.naturalHeight || image.height);
  const sx = Math.max(0, ((image.naturalWidth || image.width) - side) / 2);
  const sy = Math.max(0, ((image.naturalHeight || image.height) - side) / 2);
  const canvas = document.createElement("canvas");
  canvas.width = 512;
  canvas.height = 512;
  const ctx = canvas.getContext("2d");
  if (!ctx) {
    throw new Error("Could not crop that picture.");
  }
  ctx.drawImage(image, sx, sy, side, side, 0, 0, 512, 512);
  const blob = await new Promise((resolve) => canvas.toBlob(resolve, "image/png"));
  if (!blob) {
    throw new Error("Could not crop that picture.");
  }
  const bytes = new Uint8Array(await blob.arrayBuffer());
  let binary = "";
  for (const byte of bytes) {
    binary += String.fromCharCode(byte);
  }
  return btoa(binary);
}

export function createContactsPane(api, host, options = {}) {
  const doc = host.ownerDocument || globalThis.document;
  let htmlPane = null;
  let htmlHost = null;
  let generation = 0;
  let contactId = "";
  let bookId = "";
  let raId = "";
  let savedCard = {};
  let card = {};
  let allowRemote = false;
  let savedAllow = false;
  let photoPng = "";
  let photoUrl = "";
  let dirty = false;
  let creating = false;
  let activeTab = "timeline";

  function notify() {
    if (typeof options.onDraftChange === "function") {
      options.onDraftChange();
    }
  }

  function markDirty() {
    dirty = true;
    notify();
    refreshHeader();
  }

  function clear() {
    host.replaceChildren();
    htmlPane = null;
    htmlHost = null;
  }

  function faIcon(cls) {
    const node = doc.createElement("i");
    node.className = `icon ${cls}`;
    node.setAttribute("aria-hidden", "true");
    node.setAttribute("draggable", "false");
    return node;
  }

  function keyedIcon(key) {
    const node = iconNode(key, { documentRef: doc, icons: appliedIcons() });
    return node || faIcon("fa-solid fa-circle");
  }

  function field(label, value, onInput, extra) {
    const wrap = doc.createElement("label");
    wrap.className = extra === "wide" || extra === "textarea" ? "contacts-field contacts-field-wide" : "contacts-field";
    const span = doc.createElement("span");
    span.textContent = label;
    const input = extra === "textarea" ? doc.createElement("textarea") : doc.createElement("input");
    if (extra !== "textarea") {
      input.type = extra === "date" ? "date" : "text";
    }
    input.value = value;
    input.addEventListener("input", () => {
      onInput(input.value);
      markDirty();
    });
    wrap.append(span, input);
    return wrap;
  }

  function refreshHeader() {
    const nameEl = host.querySelector(".contacts-card-name");
    const roleEl = host.querySelector(".contacts-card-role");
    const emailBtn = host.querySelector(".contacts-action-email");
    const phoneBtn = host.querySelector(".contacts-action-phone");
    if (nameEl) {
      nameEl.textContent = displayName(card) || "New contact";
    }
    if (roleEl) {
      const title = titleName(card);
      const org = orgName(card);
      roleEl.textContent = [title, org].filter((part) => part !== "").join(" · ");
      roleEl.hidden = roleEl.textContent === "";
    }
    if (emailBtn) {
      emailBtn.disabled = firstFilled(card.emails, "address", EMAIL_SLOTS) === "";
    }
    if (phoneBtn) {
      phoneBtn.disabled = firstFilled(card.phones, "number", PHONE_SLOTS) === "";
    }
  }

  function slotField(label, value, onInput) {
    return field(label, value, onInput);
  }

  function primaryButton(id, item) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "contacts-quiet contacts-primary";
    button.textContent = item && item.pref === 1 ? "Primary" : "Make primary";
    button.disabled = !item || textOf(item.address).trim() === "";
    button.addEventListener("click", () => {
      if (!id) {
        return;
      }
      setPrimaryEmail(card, id);
      markDirty();
      paint();
    });
    return button;
  }

  function bindSlot(mapKey, valueKey, slot, assigned) {
    const current = assigned[slot.id];
    const row = slotField(slot.label, current ? textOf(current.item[valueKey]) : "", (value) => {
      const map = typedMap(card, mapKey);
      if (value.trim() === "") {
        if (current) {
          delete map[current.id];
        }
        return;
      }
      if (current) {
        current.item[valueKey] = value;
        return;
      }
      map[slot.id] = { [valueKey]: value, contexts: { [slot.kinds[0]]: true } };
    });
    if (mapKey === "emails") {
      row.classList.add("contacts-email-row");
      row.append(primaryButton(current ? current.id : "", current ? current.item : null));
    }
    return row;
  }

  function extraRow(mapKey, valueKey, id, item, typeLabel) {
    const row = doc.createElement("div");
    row.className = "contacts-typed contacts-field-wide";
    const type = doc.createElement("input");
    type.type = "text";
    type.value = textOf(item.type) || textOf(Object.keys(item.contexts || {})[0]);
    type.setAttribute("aria-label", typeLabel);
    type.addEventListener("input", () => {
      item.type = type.value;
      markDirty();
    });
    const value = doc.createElement("input");
    value.type = "text";
    value.value = textOf(item[valueKey]);
    value.setAttribute("aria-label", valueKey === "address" ? "Email" : "Phone");
    value.addEventListener("input", () => {
      item[valueKey] = value.value;
      markDirty();
    });
    const remove = doc.createElement("button");
    remove.type = "button";
    remove.className = "contacts-quiet";
    remove.textContent = "Remove";
    remove.addEventListener("click", () => {
      delete typedMap(card, mapKey)[id];
      markDirty();
      paint();
    });
    row.append(type, value);
    if (mapKey === "emails") {
      row.append(primaryButton(id, item));
    }
    row.append(remove);
    return row;
  }

  function addMore(label, onClick) {
    const add = doc.createElement("button");
    add.type = "button";
    add.className = "contacts-quiet contacts-more";
    add.textContent = label;
    add.addEventListener("click", onClick);
    return add;
  }

  function paint() {
    clear();
    const wrap = doc.createElement("div");
    wrap.className = "contacts-card contacts-editor";

    const head = doc.createElement("div");
    head.className = "contacts-card-head";
    const photoBtn = doc.createElement("button");
    photoBtn.type = "button";
    photoBtn.className = "contacts-photo-btn";
    photoBtn.setAttribute("aria-label", "Choose photo");
    const photo = photoUrl || firstPhoto(card, raId);
    if (photo !== "") {
      const img = doc.createElement("img");
      img.className = "contacts-photo";
      img.alt = "";
      img.src = photo;
      photoBtn.append(img);
    } else {
      const mark = faIcon("fa-solid fa-user");
      mark.classList.add("contacts-photo-empty");
      photoBtn.append(mark);
    }
    const pick = doc.createElement("input");
    pick.type = "file";
    pick.accept = "image/png,image/jpeg,image/webp";
    pick.hidden = true;
    photoBtn.addEventListener("click", () => pick.click());
    pick.addEventListener("change", () => {
      const file = pick.files && pick.files[0];
      if (!file) {
        return;
      }
      void cropPng(file).then((b64) => {
        photoPng = b64;
        photoUrl = `data:image/png;base64,${b64}`;
        markDirty();
        paint();
      }).catch((err) => {
        if (typeof options.onError === "function") {
          options.onError(err instanceof Error ? err.message : String(err ?? ""));
        }
      });
    });

    const identity = doc.createElement("div");
    identity.className = "contacts-card-identity";
    const nameEl = doc.createElement("h2");
    nameEl.className = "contacts-card-name";
    nameEl.textContent = displayName(card) || "New contact";
    const roleEl = doc.createElement("p");
    roleEl.className = "contacts-card-role";
    const title = titleName(card);
    const org = orgName(card);
    roleEl.textContent = [title, org].filter((part) => part !== "").join(" · ");
    roleEl.hidden = roleEl.textContent === "";
    const actions = doc.createElement("div");
    actions.className = "contacts-card-actions";
    const emailBtn = doc.createElement("button");
    emailBtn.type = "button";
    emailBtn.className = "contacts-action contacts-action-email";
    emailBtn.append(keyedIcon("ui.envelope"), doc.createTextNode("Email"));
    emailBtn.disabled = firstFilled(card.emails, "address", EMAIL_SLOTS) === "";
    emailBtn.addEventListener("click", () => {
      const address = firstFilled(card.emails, "address", EMAIL_SLOTS);
      if (address !== "" && typeof options.onCompose === "function") {
        void options.onCompose(address, displayName(card));
      }
    });
    const phoneBtn = doc.createElement("button");
    phoneBtn.type = "button";
    phoneBtn.className = "contacts-action contacts-action-phone";
    phoneBtn.append(faIcon("fa-solid fa-phone"), doc.createTextNode("Copy phone"));
    phoneBtn.disabled = firstFilled(card.phones, "number", PHONE_SLOTS) === "";
    phoneBtn.addEventListener("click", () => {
      const number = firstFilled(card.phones, "number", PHONE_SLOTS);
      if (number !== "" && typeof options.onCopy === "function") {
        void options.onCopy(number);
      }
    });
    actions.append(emailBtn, phoneBtn);
    identity.append(nameEl, roleEl, actions);
    head.append(photoBtn, identity, pick);
    wrap.append(head);

    const form = doc.createElement("div");
    form.className = "contacts-form";
    form.append(field("Given name", namePart(card, "given"), (value) => setNamePart(card, "given", value)));
    form.append(field("Surname", namePart(card, "surname"), (value) => setNamePart(card, "surname", value)));
    form.append(field("Full name", textOf(card.name && card.name.full), (value) => {
      if (!card.name || typeof card.name !== "object") {
        card.name = {};
      }
      card.name.full = value;
    }, "wide"));
    const titleRow = firstMapItem(card, "titles");
    form.append(field("Title", titleRow ? textOf(titleRow[1].name) : "", (value) => {
      const map = typedMap(card, "titles");
      const id = titleRow ? titleRow[0] : "t1";
      if (value.trim() === "") {
        delete map[id];
        return;
      }
      if (!map[id]) {
        map[id] = { name: value };
        return;
      }
      map[id].name = value;
    }));
    const orgRow = firstMapItem(card, "organizations");
    form.append(field("Organization", orgRow ? textOf(orgRow[1].name) : "", (value) => {
      const map = typedMap(card, "organizations");
      const id = orgRow ? orgRow[0] : "o1";
      if (value.trim() === "") {
        delete map[id];
        return;
      }
      if (!map[id]) {
        map[id] = { name: value };
        return;
      }
      map[id].name = value;
    }));
    const nickRow = firstMapItem(card, "nicknames");
    form.append(field("Nickname", nickRow ? textOf(nickRow[1].name) : "", (value) => {
      const map = typedMap(card, "nicknames");
      const id = nickRow ? nickRow[0] : "n1";
      if (value.trim() === "") {
        delete map[id];
        return;
      }
      if (!map[id]) {
        map[id] = { name: value };
        return;
      }
      map[id].name = value;
    }, "wide"));

    const emails = assignSlots(card.emails, EMAIL_SLOTS, "address");
    for (const slot of EMAIL_SLOTS) {
      form.append(bindSlot("emails", "address", slot, emails.assigned));
    }
    for (const [id, item] of emails.extras) {
      form.append(extraRow("emails", "address", id, item, "Email type"));
    }
    form.append(addMore("Add another email", () => {
      const map = typedMap(card, "emails");
      map[nextKey(map, "e")] = { address: "" };
      markDirty();
      paint();
    }));

    const phones = assignSlots(card.phones, PHONE_SLOTS, "number");
    for (const slot of PHONE_SLOTS) {
      form.append(bindSlot("phones", "number", slot, phones.assigned));
    }
    for (const [id, item] of phones.extras) {
      form.append(extraRow("phones", "number", id, item, "Phone type"));
    }
    form.append(addMore("Add another phone", () => {
      const map = typedMap(card, "phones");
      map[nextKey(map, "p")] = { number: "" };
      markDirty();
      paint();
    }));

    const siteRow = firstMapItem(card, "onlineServices");
    form.append(field("Website", siteRow ? (textOf(siteRow[1].uri) || textOf(siteRow[1].user)) : "", (value) => {
      const map = typedMap(card, "onlineServices");
      const id = siteRow ? siteRow[0] : "s1";
      if (value.trim() === "") {
        delete map[id];
        return;
      }
      if (!map[id]) {
        map[id] = { uri: value };
        return;
      }
      map[id].uri = value;
    }, "wide"));
    form.append(field("Birthday", birthdayValue(card), (value) => {
      if (value === "") {
        delete card.anniversaries;
        return;
      }
      const map = typedMap(card, "anniversaries");
      const [year, month, day] = value.split("-").map((part) => Number(part));
      map.b1 = { kind: "birth", date: { year, month, day } };
    }, "date"));

    const addrRow = firstMapItem(card, "addresses");
    const addr = addrRow ? addrRow[1] : null;
    const addrId = addrRow ? addrRow[0] : "a1";
    function ensureAddr() {
      const map = typedMap(card, "addresses");
      if (!map[addrId]) {
        map[addrId] = {};
      }
      return map[addrId];
    }
    form.append(field("Address", streetOf(addr), (value) => {
      ensureAddr().street = [{ name: value }];
    }, "wide"));
    form.append(field("City", addr ? textOf(addr.locality) : "", (value) => {
      ensureAddr().locality = value;
    }));
    form.append(field("Region", addr ? textOf(addr.region) : "", (value) => {
      ensureAddr().region = value;
    }));
    form.append(field("Postcode", addr ? textOf(addr.postcode) : "", (value) => {
      ensureAddr().postcode = value;
    }));
    form.append(field("Country", addr ? textOf(addr.country) : "", (value) => {
      ensureAddr().country = value;
    }));

    const note = noteValue(card);
    if (looksHtml(note) && !dirty) {
      htmlHost = doc.createElement("div");
      htmlHost.className = "contacts-notes contacts-field-wide";
      form.append(htmlHost);
      htmlPane = createHtmlPane(htmlHost);
      htmlPane.show(note);
    }
    form.append(field("Notes", note, (value) => {
      if (value.trim() === "") {
        delete card.notes;
        return;
      }
      typedMap(card, "notes").n1 = { note: value };
    }, "textarea"));
    wrap.append(form);

    if (!creating) {
      const remote = doc.createElement("label");
      remote.className = "contacts-remote";
      const box = doc.createElement("input");
      box.type = "checkbox";
      box.checked = allowRemote;
      box.addEventListener("change", () => {
        allowRemote = box.checked;
        if (contactId !== "" && api.contact && typeof api.contact.allowRemote === "function") {
          void api.contact.allowRemote({ id: contactId, allow: allowRemote }).then(() => {
            savedAllow = allowRemote;
          }).catch((err) => {
            allowRemote = savedAllow;
            box.checked = savedAllow;
            if (typeof options.onError === "function") {
              options.onError(err instanceof Error ? err.message : String(err ?? ""));
            }
          });
        }
      });
      remote.append(box, doc.createTextNode(" Allow remote images"));
      wrap.append(remote);
    }

    const tabs = doc.createElement("div");
    tabs.className = "contacts-tabs";
    tabs.setAttribute("role", "tablist");
    tabs.setAttribute("aria-label", "Contact");
    for (const tab of TABS) {
      const btn = doc.createElement("button");
      btn.type = "button";
      btn.className = "contacts-tab";
      btn.setAttribute("role", "tab");
      btn.setAttribute("aria-selected", tab.id === activeTab ? "true" : "false");
      btn.append(keyedIcon(tab.icon), doc.createTextNode(tab.label));
      btn.addEventListener("click", () => {
        activeTab = tab.id;
        paint();
      });
      tabs.append(btn);
    }
    wrap.append(tabs);
    const panel = doc.createElement("div");
    panel.className = "contacts-tab-panel";
    panel.setAttribute("role", "tabpanel");
    const chosen = TABS.find((tab) => tab.id === activeTab) || TABS[0];
    panel.textContent = chosen.empty;
    wrap.append(panel);

    host.append(wrap);
  }

  async function open(id) {
    const mine = ++generation;
    if (typeof id !== "string" || id === "") {
      contactId = "";
      creating = false;
      dirty = false;
      clear();
      notify();
      return;
    }
    try {
      const reply = await api.contact.get({ id });
      if (mine !== generation) {
        return;
      }
      contactId = id;
      raId = typeof reply.raId === "string" ? reply.raId : "";
      bookId = "";
      savedCard = cloneCard(reply.card);
      card = cloneCard(reply.card);
      allowRemote = reply.allowRemote === true;
      savedAllow = allowRemote;
      photoPng = "";
      photoUrl = "";
      creating = false;
      dirty = false;
      activeTab = "timeline";
      paint();
      notify();
    } catch (err) {
      if (mine === generation && typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    }
  }

  function startNew(nextBook, seed) {
    generation += 1;
    contactId = "";
    bookId = typeof nextBook === "string" ? nextBook : "";
    raId = bookId.includes("/") ? bookId.slice(0, bookId.lastIndexOf("/")) : "";
    savedCard = {};
    card = cloneCard(seed);
    if (card.id) {
      delete card.id;
    }
    allowRemote = false;
    savedAllow = false;
    photoPng = "";
    photoUrl = "";
    creating = true;
    dirty = true;
    activeTab = "timeline";
    paint();
    notify();
  }

  async function save() {
    if (!dirty && !creating) {
      return null;
    }
    stripCard(card);
    const args = { card };
    if (creating) {
      if (bookId === "") {
        throw new Error("Choose an address book.");
      }
      args.bookId = bookId;
    } else {
      args.id = contactId;
    }
    if (photoPng !== "") {
      args.photoPng = photoPng;
    }
    const reply = await api.contact.save(args);
    if (allowRemote && reply && typeof reply.id === "string" && api.contact.allowRemote) {
      await api.contact.allowRemote({ id: reply.id, allow: true });
    }
    dirty = false;
    creating = false;
    photoPng = "";
    if (reply && typeof reply.id === "string") {
      await open(reply.id);
    }
    notify();
    return reply;
  }

  function cancel() {
    if (creating) {
      contactId = "";
      creating = false;
      dirty = false;
      clear();
      notify();
      return;
    }
    card = cloneCard(savedCard);
    allowRemote = savedAllow;
    photoPng = "";
    photoUrl = "";
    dirty = false;
    if (contactId !== "") {
      paint();
    } else {
      clear();
    }
    notify();
  }

  return {
    open,
    clear() {
      generation += 1;
      contactId = "";
      creating = false;
      dirty = false;
      clear();
      notify();
    },
    startNew,
    cloneCard() {
      return cloneCard(card);
    },
    currentId() {
      return contactId;
    },
    draftState() {
      return {
        save: dirty || creating,
        cancel: dirty || creating,
        saveTip: "Save",
      };
    },
    save,
    cancel,
    stop() {
      generation += 1;
      clear();
    },
  };
}
