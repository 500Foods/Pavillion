/* Reading pane. Headers are text. HTML loads from htmlUrl in the sandboxed
   frame. The core stamps the pane id into that URL. */

import { createHtmlPane } from "../common/htmlpane.js";
import { formatInstant } from "../formats.js";

export function paneIdFromHtmlUrl(url) {
  if (typeof url !== "string" || !url.startsWith("pav-html://")) {
    return "";
  }
  const rest = url.slice("pav-html://".length);
  const slash = rest.indexOf("/");
  if (slash <= 0) {
    return "";
  }
  return rest.slice(0, slash);
}

function addressText(list) {
  if (!Array.isArray(list)) {
    return "";
  }
  const parts = [];
  for (const item of list) {
    if (!item || typeof item !== "object") {
      continue;
    }
    const name = typeof item.name === "string" ? item.name : "";
    const email = typeof item.email === "string" ? item.email : "";
    if (name !== "" && email !== "") {
      parts.push(`${name} <${email}>`);
    } else if (name !== "") {
      parts.push(name);
    } else if (email !== "") {
      parts.push(email);
    }
  }
  return parts.join(", ");
}

function idText(list) {
  if (!Array.isArray(list)) {
    return "";
  }
  return list.filter((item) => typeof item === "string" && item !== "").join(", ");
}

function showAttachment(part) {
  if (!part || typeof part !== "object") {
    return false;
  }
  const mime = typeof part.mime === "string" ? part.mime.toLowerCase() : "";
  const disposition = typeof part.disposition === "string" ? part.disposition.toLowerCase() : "";
  if (mime.startsWith("multipart/")) {
    return false;
  }
  if ((mime === "text/plain" || mime === "text/html") && disposition !== "attachment") {
    return false;
  }
  return true;
}

function sizeText(size) {
  if (!Number.isInteger(size) || size < 0) {
    return "";
  }
  return `${size.toLocaleString("en-US")} B`;
}

function httpUrl(url) {
  return typeof url === "string" && (url.startsWith("https://") || url.startsWith("http://"));
}

export function createMailReader(pane, options = {}) {
  const doc = pane.ownerDocument || globalThis.document;
  const api = options.api || {};
  const confirm = typeof options.confirm === "function" ? options.confirm : () => Promise.resolve(false);

  const root = doc.createElement("div");
  root.className = "mail-reader";
  const empty = doc.createElement("p");
  empty.className = "mail-reader-empty";
  empty.textContent = "Select a message.";
  const head = doc.createElement("header");
  head.className = "mail-reader-head";
  const subject = doc.createElement("h2");
  subject.className = "mail-reader-subject";
  const from = doc.createElement("p");
  from.className = "mail-reader-from";
  const date = doc.createElement("p");
  date.className = "mail-reader-date";
  const detailsBtn = doc.createElement("button");
  detailsBtn.type = "button";
  detailsBtn.className = "mail-reader-details";
  detailsBtn.textContent = "Details";
  detailsBtn.setAttribute("aria-expanded", "false");
  const details = doc.createElement("dl");
  details.className = "mail-reader-more";
  details.hidden = true;
  const banner = doc.createElement("p");
  banner.className = "mail-reader-remote";
  banner.hidden = true;
  banner.textContent = "Remote images are blocked.";
  const toggle = doc.createElement("button");
  toggle.type = "button";
  toggle.className = "mail-reader-toggle";
  toggle.hidden = true;
  const status = doc.createElement("p");
  status.className = "mail-reader-status";
  status.hidden = true;
  const files = doc.createElement("ul");
  files.className = "mail-reader-files";
  const body = doc.createElement("div");
  body.className = "mail-reader-body";
  const frameHost = doc.createElement("div");
  frameHost.className = "mail-reader-frame-host";
  const text = doc.createElement("div");
  text.className = "mail-reader-text";
  head.append(subject, from, date, detailsBtn, details);
  body.append(frameHost, text);
  root.append(empty, head, banner, toggle, files, status, body);

  const paneWidget = createHtmlPane(frameHost);
  let generation = 0;
  let current = null;
  let showHtml = true;
  let stopEvents = null;
  let plainView = null;
  let plainToken = 0;

  function dropPlain() {
    plainToken += 1;
    if (plainView) {
      plainView.destroy();
      plainView = null;
    }
  }

  /* jsdom has no layout and the reader tests read this node's text. The window
     mounts a read-only CodeMirror view of the same plain body. */
  function showPlain(value) {
    const docText = typeof value === "string" ? value : "";
    if (typeof navigator !== "undefined" && /jsdom/i.test(navigator.userAgent)) {
      dropPlain();
      text.textContent = docText;
      return;
    }
    const token = plainToken + 1;
    plainToken = token;
    if (plainView) {
      const have = plainView.state.doc.toString();
      if (have !== docText) {
        plainView.dispatch({
          changes: { from: 0, to: plainView.state.doc.length, insert: docText },
        });
      }
      return;
    }
    text.replaceChildren();
    Promise.all([
      import("@codemirror/state"),
      import("@codemirror/view"),
      import("@codemirror/lang-html"),
    ]).then(([{ EditorState }, { EditorView }, { html }]) => {
      if (token !== plainToken || text.hidden || !text.isConnected) {
        return;
      }
      plainView = new EditorView({
        parent: text,
        state: EditorState.create({
          doc: docText,
          extensions: [
            html(),
            EditorView.lineWrapping,
            EditorView.editable.of(false),
            EditorState.readOnly.of(true),
            EditorView.theme({
              "&": {
                height: "100%",
                backgroundColor: "transparent",
              },
              "&.cm-focused": {
                outline: "none",
              },
              ".cm-content": {
                caretColor: "transparent",
              },
            }),
          ],
        }),
      });
    }).catch(() => {
      if (token !== plainToken) {
        return;
      }
      text.textContent = docText;
    });
  }

  function mount() {
    if (!root.isConnected) {
      pane.replaceChildren(root);
    }
  }

  function setEmpty() {
    current = null;
    showHtml = true;
    empty.hidden = false;
    head.hidden = true;
    banner.hidden = true;
    toggle.hidden = true;
    files.replaceChildren();
    files.hidden = true;
    status.hidden = true;
    status.textContent = "";
    dropPlain();
    text.textContent = "";
    text.hidden = true;
    frameHost.hidden = true;
    details.hidden = true;
    detailsBtn.setAttribute("aria-expanded", "false");
    paneWidget.clear();
  }

  function addField(title, value) {
    if (value === "") {
      return;
    }
    const term = doc.createElement("dt");
    term.textContent = title;
    const desc = doc.createElement("dd");
    desc.textContent = value;
    details.append(term, desc);
  }

  function applyView() {
    if (!current) {
      return;
    }
    const html = showHtml && current.htmlUrl !== "";
    toggle.hidden = current.htmlUrl === "";
    toggle.textContent = html ? "Plain text" : "HTML";
    if (html) {
      text.hidden = true;
      frameHost.hidden = false;
      paneWidget.openUrl(current.htmlUrl);
      return;
    }
    frameHost.hidden = true;
    text.hidden = false;
    showPlain(current.plain);
    paneWidget.clear();
  }

  function paint(data) {
    const record = data && typeof data === "object" ? data : {};
    const htmlUrl = typeof record.htmlUrl === "string" && record.htmlUrl.startsWith("pav-html:") ? record.htmlUrl : "";
    const links = Array.isArray(record.links) ? record.links.filter((item) => typeof item === "string") : [];
    empty.hidden = true;
    head.hidden = false;
    subject.textContent = typeof record.subject === "string" && record.subject !== "" ? record.subject : "(No subject)";
    from.textContent = addressText(record.from);
    date.textContent = formatInstant(record.date, "datetime");
    details.replaceChildren();
    addField("To", addressText(record.to));
    addField("Cc", addressText(record.cc));
    addField("Bcc", addressText(record.bcc));
    addField("Reply-To", addressText(record.replyTo));
    addField("Message-ID", idText(record.messageId));
    addField("List-ID", typeof record.listId === "string" ? record.listId : "");
    addField("Authentication", typeof record.authenticationResults === "string" ? record.authenticationResults : "");
    details.hidden = true;
    detailsBtn.hidden = details.childElementCount === 0;
    detailsBtn.setAttribute("aria-expanded", "false");
    banner.hidden = record.hasRemote !== true;
    files.replaceChildren();
    const parts = Array.isArray(record.attachments) ? record.attachments : [];
    for (const part of parts) {
      if (!showAttachment(part)) {
        continue;
      }
      const item = doc.createElement("li");
      const name = typeof part.name === "string" && part.name !== "" ? part.name : "Attachment";
      const mime = typeof part.mime === "string" ? part.mime : "";
      const size = sizeText(part.size);
      item.textContent = [name, mime, size].filter((bit) => bit !== "").join(" · ");
      files.append(item);
    }
    files.hidden = files.childElementCount === 0;
    status.hidden = true;
    status.textContent = "";
    current = {
      htmlUrl,
      paneId: paneIdFromHtmlUrl(htmlUrl),
      links,
      plain: record.textOmitted === true
        ? "This message is too large to show as plain text."
        : (typeof record.text === "string" ? record.text : ""),
    };
    showHtml = htmlUrl !== "";
    applyView();
  }

  function fail(mine, error) {
    if (mine !== generation) {
      return;
    }
    setEmpty();
    empty.hidden = true;
    status.hidden = false;
    status.textContent = error && error.code === "network"
      ? "The mail server is not reachable. This message is not stored on this computer."
      : "Could not open that message.";
  }

  detailsBtn.addEventListener("click", () => {
    const openDetails = details.hidden;
    details.hidden = !openDetails;
    detailsBtn.setAttribute("aria-expanded", openDetails ? "true" : "false");
  });
  toggle.addEventListener("click", () => {
    if (!current || current.htmlUrl === "") {
      return;
    }
    showHtml = !showHtml;
    applyView();
  });

  function onLink(payload) {
    const viewed = current;
    const mine = generation;
    if (!viewed || !payload || payload.paneId !== viewed.paneId || viewed.paneId === "" || viewed.paneId === "isolation") {
      return;
    }
    const index = payload.n;
    if (!Number.isInteger(index) || index < 0 || index >= viewed.links.length) {
      return;
    }
    const captured = viewed.links[index];
    if (!httpUrl(captured)) {
      Promise.resolve(confirm({
        title: "This link is not opened",
        text: captured,
        okLabel: "Close",
      })).then(() => {}, () => {});
      return;
    }
    Promise.resolve(confirm({
      title: "Open this link?",
      text: captured,
      okLabel: "Open",
    })).then((yes) => {
      if (yes !== true || !api.link || typeof api.link.open !== "function") {
        return null;
      }
      return api.link.open({ url: captured });
    }, () => null).then((result) => result, () => {
      if (mine !== generation) {
        return;
      }
      status.hidden = false;
      status.textContent = "Could not open that link.";
    });
  }

  if (typeof api.on === "function") {
    stopEvents = api.on("link.clicked", onLink);
  }

  mount();
  setEmpty();

  return {
    noteZoom() {
      if (!current || frameHost.hidden) {
        return;
      }
      paneWidget.repaintZoom();
    },
    open(id) {
      mount();
      const mine = generation + 1;
      generation = mine;
      const next = typeof id === "string" ? id : "";
      if (next === "") {
        setEmpty();
        return Promise.resolve();
      }
      if (!api.message || typeof api.message.get !== "function") {
        fail(mine);
        return Promise.resolve();
      }
      return Promise.resolve()
        .then(() => api.message.get({ id: next, allowRemote: false }))
        .then((data) => {
          if (mine !== generation) {
            return;
          }
          paint(data);
        })
        .catch((error) => fail(mine, error));
    },
    stop() {
      generation += 1;
      if (typeof stopEvents === "function") {
        stopEvents();
      }
      stopEvents = null;
      setEmpty();
    },
  };
}
