/* Reading pane. The basic header is the subject, the sender, and the date.
   HTML loads from htmlUrl in the sandboxed frame. The core stamps the pane
   id into that URL. Tabs switch the view. Their contents other than Message,
   Plain, and Attachments are filled later. */

import { createHtmlPane } from "../common/htmlpane.js";
import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { formatInstant } from "../formats.js";

const VIEWS = [
  ["message", "Message", "mail.tab.message"],
  ["plain", "Plain", "mail.tab.plain"],
  ["translate", "Translate", "mail.tab.translate"],
  ["attachments", "Attachments", "mail.tab.attachments"],
  ["header", "Header", "mail.tab.header"],
  ["source", "Source", "mail.tab.source"],
];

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

function toolButton(doc, className, label, iconKey) {
  const button = doc.createElement("button");
  button.type = "button";
  button.className = className;
  button.setAttribute("aria-label", label);
  const icon = iconNode(iconKey, { documentRef: doc, icons: appliedIcons() });
  if (icon) {
    icon.draggable = false;
    icon.setAttribute("draggable", "false");
    button.append(icon);
  }
  return button;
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

  const top = doc.createElement("div");
  top.className = "mail-reader-top";
  const tools = doc.createElement("div");
  tools.className = "mail-reader-tools";
  const revealBtn = toolButton(doc, "mail-reader-reveal", "Cc and Bcc", "mail.reveal");
  revealBtn.setAttribute("aria-expanded", "false");
  const ownTab = toolButton(doc, "mail-reader-own-tab", "Open in a tab", "mail.ownTab");
  const palette = toolButton(doc, "mail-reader-palette", "Palette", "mail.palette");
  tools.append(revealBtn, ownTab, palette);

  const head = doc.createElement("header");
  head.className = "mail-reader-head";
  const subject = doc.createElement("h2");
  subject.className = "mail-reader-subject";
  const from = doc.createElement("p");
  from.className = "mail-reader-from";
  const date = doc.createElement("p");
  date.className = "mail-reader-date";
  const more = doc.createElement("dl");
  more.className = "mail-reader-more";
  more.hidden = true;
  head.append(subject, from, date, more);
  top.append(tools, head);

  const tabs = doc.createElement("div");
  tabs.className = "mail-reader-tabs";
  tabs.setAttribute("role", "tablist");
  const tabButtons = {};
  for (const [id, label, iconKey] of VIEWS) {
    const button = doc.createElement("button");
    button.type = "button";
    button.className = "mail-reader-tab";
    button.dataset.view = id;
    const icon = iconNode(iconKey, { documentRef: doc, icons: appliedIcons() });
    if (icon) {
      icon.draggable = false;
      icon.setAttribute("draggable", "false");
      button.append(icon);
    }
    const text = doc.createElement("span");
    text.textContent = label;
    button.append(text);
    button.setAttribute("role", "tab");
    button.setAttribute("aria-selected", "false");
    tabs.append(button);
    tabButtons[id] = button;
  }
  const trustBtn = toolButton(doc, "mail-reader-trust", "Trust this message", "mail.trust");
  trustBtn.setAttribute("aria-pressed", "false");
  const zoom = doc.createElement("label");
  zoom.className = "mail-reader-zoom";
  zoom.dataset.zoom = "mailDetail";
  const zoomInput = doc.createElement("input");
  zoomInput.type = "range";
  zoomInput.min = "0.05";
  zoomInput.max = "5";
  zoomInput.step = "0.05";
  zoomInput.value = "1";
  zoomInput.setAttribute("aria-label", "Mail detail zoom");
  const zoomValue = doc.createElement("span");
  zoomValue.className = "zoom-value";
  zoomValue.textContent = "100%";
  zoom.append(zoomInput, zoomValue);
  tabs.append(trustBtn, zoom);

  const remoteRow = doc.createElement("div");
  remoteRow.className = "mail-reader-remote-row";
  remoteRow.hidden = true;
  const banner = doc.createElement("p");
  banner.className = "mail-reader-remote";
  banner.hidden = true;
  banner.textContent = "Remote images are blocked.";
  const loadBtn = doc.createElement("button");
  loadBtn.type = "button";
  loadBtn.className = "mail-reader-load-remote";
  loadBtn.textContent = "Load";
  remoteRow.append(banner, loadBtn);

  const files = doc.createElement("ul");
  files.className = "mail-reader-files";
  files.setAttribute("role", "tabpanel");
  const noHtml = doc.createElement("p");
  noHtml.className = "mail-reader-nohtml";
  noHtml.setAttribute("role", "tabpanel");
  noHtml.hidden = true;
  noHtml.textContent = "This message has no HTML.";
  const shell = doc.createElement("p");
  shell.className = "mail-reader-shell";
  shell.setAttribute("role", "tabpanel");
  shell.hidden = true;
  shell.textContent = "This view is not built yet.";
  const noFiles = doc.createElement("p");
  noFiles.className = "mail-reader-nofiles";
  noFiles.hidden = true;
  noFiles.textContent = "No attachments.";

  const status = doc.createElement("p");
  status.className = "mail-reader-status";
  status.hidden = true;
  const body = doc.createElement("div");
  body.className = "mail-reader-body";
  const frameHost = doc.createElement("div");
  frameHost.className = "mail-reader-frame-host";
  frameHost.setAttribute("role", "tabpanel");
  const text = doc.createElement("div");
  text.className = "mail-reader-text";
  text.setAttribute("role", "tabpanel");
  body.append(frameHost, text);
  root.append(empty, top, tabs, remoteRow, noHtml, files, noFiles, shell, status, body);

  const paneWidget = createHtmlPane(frameHost);
  let generation = 0;
  let current = null;
  let view = "message";
  let messageId = "";
  let loadingRemote = false;
  let trusted = false;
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

  function selectTab(name) {
    for (const [id, button] of Object.entries(tabButtons)) {
      const on = id === name;
      button.setAttribute("aria-selected", on ? "true" : "false");
      button.tabIndex = on ? 0 : -1;
    }
  }

  function paintTrust() {
    trustBtn.setAttribute("aria-pressed", trusted ? "true" : "false");
  }

  function getArgs(allowRemote) {
    const args = { id: messageId, allowRemote: allowRemote === true };
    if (trusted) {
      args.trusted = true;
    }
    return args;
  }

  function setEmpty() {
    current = null;
    view = "message";
    messageId = "";
    loadingRemote = false;
    trusted = false;
    paintTrust();
    empty.hidden = false;
    top.hidden = true;
    tabs.hidden = true;
    remoteRow.hidden = true;
    banner.hidden = true;
    files.replaceChildren();
    files.hidden = true;
    noHtml.hidden = true;
    noFiles.hidden = true;
    shell.hidden = true;
    status.hidden = true;
    status.textContent = "";
    dropPlain();
    text.textContent = "";
    text.hidden = true;
    frameHost.hidden = true;
    body.hidden = true;
    more.hidden = true;
    revealBtn.setAttribute("aria-expanded", "false");
    loadBtn.disabled = false;
    selectTab("message");
    paneWidget.clear();
  }

  function addField(title, value) {
    const term = doc.createElement("dt");
    term.textContent = title;
    const desc = doc.createElement("dd");
    desc.textContent = value;
    more.append(term, desc);
  }

  function applyView() {
    if (!current) {
      return;
    }
    const html = view === "message" && current.htmlUrl !== "";
    const plain = view === "plain";
    const attachments = view === "attachments";
    const later = view === "translate" || view === "header" || view === "source";
    selectTab(view);
    frameHost.hidden = !html;
    text.hidden = !plain;
    body.hidden = !(html || plain);
    noHtml.hidden = !(view === "message" && current.htmlUrl === "");
    const fileCount = files.childElementCount;
    files.hidden = !attachments || fileCount === 0;
    noFiles.hidden = !(attachments && fileCount === 0);
    shell.hidden = !later;
    const showRemote = view === "message" && current.hasRemote === true && current.remoteLoaded !== true;
    remoteRow.hidden = !showRemote;
    banner.hidden = !showRemote;
    if (html) {
      paneWidget.openUrl(current.htmlUrl, { htmlBytes: current.htmlBytes });
      return;
    }
    paneWidget.clear();
    if (plain) {
      showPlain(current.plain);
    }
  }

  function paint(data) {
    const record = data && typeof data === "object" ? data : {};
    const htmlUrl = typeof record.htmlUrl === "string" && record.htmlUrl.startsWith("pav-html:") ? record.htmlUrl : "";
    const links = Array.isArray(record.links) ? record.links.filter((item) => typeof item === "string") : [];
    empty.hidden = true;
    top.hidden = false;
    tabs.hidden = false;
    head.hidden = false;
    subject.textContent = typeof record.subject === "string" && record.subject !== "" ? record.subject : "(No subject)";
    from.textContent = addressText(record.from);
    date.textContent = formatInstant(record.date, "datetime");
    more.replaceChildren();
    addField("Cc", addressText(record.cc));
    addField("Bcc", addressText(record.bcc));
    more.hidden = true;
    revealBtn.setAttribute("aria-expanded", "false");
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
    status.hidden = true;
    status.textContent = "";
    loadingRemote = false;
    loadBtn.disabled = false;
    const plain = record.textOmitted === true
      ? "This message is too large to show as plain text."
      : (typeof record.text === "string" ? record.text : "");
    dropPlain();
    current = {
      htmlUrl,
      htmlBytes: typeof record.htmlBytes === "number" && Number.isFinite(record.htmlBytes) ? record.htmlBytes : 0,
      paneId: paneIdFromHtmlUrl(htmlUrl),
      links,
      plain,
      hasRemote: record.hasRemote === true,
      remoteLoaded: record.remoteLoaded === true,
    };
    if (typeof record.id === "string" && record.id !== "") {
      messageId = record.id;
    }
    /* A new message starts on Message when HTML exists. No HTML opens on
       Plain, and the plain body is already on the node for that view. */
    view = htmlUrl !== "" ? "message" : "plain";
    text.textContent = plain;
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

  revealBtn.addEventListener("click", () => {
    const openMore = more.hidden;
    more.hidden = !openMore;
    revealBtn.setAttribute("aria-expanded", openMore ? "true" : "false");
  });

  tabs.addEventListener("click", (event) => {
    const button = event.target.closest("button.mail-reader-tab");
    if (!button || !current) {
      return;
    }
    const next = button.dataset.view;
    if (!next || next === view || !tabButtons[next]) {
      return;
    }
    view = next;
    applyView();
  });

  trustBtn.addEventListener("click", () => {
    const mine = generation;
    if (!current || messageId === "") {
      return;
    }
    if (!api.message || typeof api.message.get !== "function") {
      return;
    }
    trusted = !trusted;
    paintTrust();
    const keepRemote = current.remoteLoaded === true;
    Promise.resolve()
      .then(() => api.message.get(getArgs(keepRemote)))
      .then((data) => {
        if (mine !== generation || !current) {
          return;
        }
        if (typeof data.htmlUrl === "string" && data.htmlUrl.startsWith("pav-html:")) {
          current.htmlUrl = data.htmlUrl;
          current.paneId = paneIdFromHtmlUrl(data.htmlUrl);
        }
        if (typeof data.htmlBytes === "number" && Number.isFinite(data.htmlBytes)) {
          current.htmlBytes = data.htmlBytes;
        }
        if (Array.isArray(data.links)) {
          current.links = data.links.filter((item) => typeof item === "string");
        }
        current.hasRemote = data.hasRemote === true;
        current.remoteLoaded = data.remoteLoaded === true;
        applyView();
      })
      .catch(() => {
        if (mine !== generation) {
          return;
        }
        trusted = !trusted;
        paintTrust();
        status.hidden = false;
        status.textContent = "Could not open that message.";
      });
  });

  loadBtn.addEventListener("click", () => {
    const mine = generation;
    const id = messageId;
    if (!current || id === "" || loadingRemote || current.remoteLoaded === true) {
      return;
    }
    if (!api.message || typeof api.message.get !== "function") {
      return;
    }
    loadingRemote = true;
    loadBtn.disabled = true;
    Promise.resolve()
      .then(() => api.message.get(getArgs(true)))
      .then((data) => {
        if (mine !== generation || !current) {
          return;
        }
        loadingRemote = false;
        loadBtn.disabled = false;
        if (!data || data.remoteLoaded !== true) {
          status.hidden = false;
          status.textContent = "Could not load remote images.";
          return;
        }
        current.remoteLoaded = true;
        if (typeof data.htmlUrl === "string" && data.htmlUrl.startsWith("pav-html:")) {
          current.htmlUrl = data.htmlUrl;
          current.paneId = paneIdFromHtmlUrl(data.htmlUrl);
        }
        if (typeof data.htmlBytes === "number" && Number.isFinite(data.htmlBytes)) {
          current.htmlBytes = data.htmlBytes;
        }
        if (Array.isArray(data.links)) {
          current.links = data.links.filter((item) => typeof item === "string");
        }
        applyView();
      })
      .catch(() => {
        if (mine !== generation) {
          return;
        }
        loadingRemote = false;
        loadBtn.disabled = false;
        status.hidden = false;
        status.textContent = "Could not load remote images.";
      });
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
      messageId = next;
      trusted = false;
      paintTrust();
      if (next === "") {
        setEmpty();
        return Promise.resolve();
      }
      if (!api.message || typeof api.message.get !== "function") {
        fail(mine);
        return Promise.resolve();
      }
      /* The cover is the first thing the pane shows. The letter waits on get. */
      empty.hidden = true;
      status.hidden = true;
      status.textContent = "";
      body.hidden = false;
      text.hidden = true;
      frameHost.hidden = false;
      paneWidget.prepare();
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
