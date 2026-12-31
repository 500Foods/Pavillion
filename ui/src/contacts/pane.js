/* Contact pane. Empty fields stay hidden. Email starts a draft. Phone copies. */

import { createHtmlPane } from "../common/htmlpane.js";

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function looksHtml(value) {
  return typeof value === "string" && /<\/?[a-z][\s\S]*>/i.test(value);
}

function mapValues(map, key) {
  const out = [];
  if (!map || typeof map !== "object" || Array.isArray(map)) {
    return out;
  }
  for (const item of Object.values(map)) {
    if (!item || typeof item !== "object") {
      continue;
    }
    const value = textOf(item[key]);
    if (value !== "") {
      out.push({ value, type: textOf(item.type) || textOf(Object.keys(item.contexts || {})[0]) });
    }
  }
  return out;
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

function noteText(card) {
  const notes = card && card.notes;
  if (!notes || typeof notes !== "object") {
    return "";
  }
  for (const item of Object.values(notes)) {
    if (item && typeof item.note === "string" && item.note !== "") {
      return item.note;
    }
  }
  return "";
}

function addRow(list, label, value, doc, onClick) {
  if (value === "") {
    return;
  }
  const dt = doc.createElement("dt");
  dt.textContent = label;
  const dd = doc.createElement("dd");
  if (typeof onClick === "function") {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "contacts-link";
    button.textContent = value;
    button.addEventListener("click", onClick);
    dd.append(button);
  } else {
    dd.textContent = value;
  }
  list.append(dt, dd);
}

export function createContactsPane(api, host, options = {}) {
  const doc = host.ownerDocument || globalThis.document;
  let htmlPane = null;
  let htmlHost = null;
  let generation = 0;

  function clear() {
    host.replaceChildren();
    htmlPane = null;
    htmlHost = null;
  }

  async function open(id) {
    const mine = ++generation;
    clear();
    if (typeof id !== "string" || id === "") {
      return;
    }
    try {
      const reply = await api.contact.get({ id });
      if (mine !== generation) {
        return;
      }
      const card = reply && reply.card && typeof reply.card === "object" ? reply.card : {};
      const wrap = doc.createElement("div");
      wrap.className = "contacts-card";
      const photo = firstPhoto(card, reply.raId);
      if (photo !== "") {
        const img = doc.createElement("img");
        img.className = "contacts-photo";
        img.alt = "";
        img.src = photo;
        wrap.append(img);
      }
      const name = textOf(card.name && card.name.full) || textOf(reply.fullName);
      if (name !== "") {
        const heading = doc.createElement("h2");
        heading.textContent = name;
        wrap.append(heading);
      }
      const list = doc.createElement("dl");
      for (const item of mapValues(card.emails, "address")) {
        addRow(list, item.type !== "" ? item.type : "Email", item.value, doc, () => {
          if (typeof options.onCompose === "function") {
            void options.onCompose(item.value, name);
          }
        });
      }
      for (const item of mapValues(card.phones, "number")) {
        addRow(list, item.type !== "" ? item.type : "Phone", item.value, doc, () => {
          if (typeof options.onCopy === "function") {
            void options.onCopy(item.value);
          }
        });
      }
      const orgs = card.organizations;
      if (orgs && typeof orgs === "object") {
        for (const item of Object.values(orgs)) {
          addRow(list, "Organization", textOf(item && item.name), doc);
        }
      }
      const titles = card.titles;
      if (titles && typeof titles === "object") {
        for (const item of Object.values(titles)) {
          addRow(list, "Title", textOf(item && item.name), doc);
        }
      }
      const nicks = card.nicknames;
      if (nicks && typeof nicks === "object") {
        for (const item of Object.values(nicks)) {
          addRow(list, "Nickname", textOf(item && item.name), doc);
        }
      }
      wrap.append(list);
      const note = noteText(card);
      if (note !== "") {
        if (looksHtml(note)) {
          htmlHost = doc.createElement("div");
          htmlHost.className = "contacts-notes";
          wrap.append(htmlHost);
          htmlPane = createHtmlPane(htmlHost);
          let safe = note;
          if (api.html && typeof api.html.sanitize === "function") {
            const cleaned = await api.html.sanitize({ html: note });
            if (mine !== generation) {
              return;
            }
            safe = cleaned && typeof cleaned.html === "string" ? cleaned.html : "";
          }
          htmlPane.show(safe);
        } else {
          const p = doc.createElement("p");
          p.textContent = note;
          wrap.append(p);
        }
      }
      host.append(wrap);
    } catch (err) {
      if (mine === generation && typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    }
  }

  return {
    open,
    clear,
    stop() {
      generation += 1;
      clear();
    },
  };
}
