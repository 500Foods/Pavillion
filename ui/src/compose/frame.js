/* O-2 composer frame. SunEditor DIV mode and KaTeX, bundled here.
   Talks to the parent only by postMessage. No Font Awesome kit. */

import SUNEDITOR from "suneditor";
import {
  align,
  blockStyle,
  font,
  fontColor,
  backgroundColor,
  fontSize,
  image,
  link,
  list,
  math,
  table,
  video,
} from "suneditor/plugins";
import katex from "katex";
import "suneditor/css/editor";
import "suneditor/css/contents";
import "katex/dist/katex.min.css";
import "@fortawesome/fontawesome-free/css/all.min.css";
import { attachScrollbar } from "../common/scrollbar.js";
import { parseComposeMessage } from "./schema.js";
import "./frame.css";

const BUTTONS = [
  ["undo", "redo"],
  ["font", "fontSize", "blockStyle"],
  ["finder"],
  ["bold", "underline", "italic", "strike"],
  ["fontColor", "backgroundColor"],
  ["indent", "outdent"],
  ["align"],
  ["list"],
  ["table"],
  ["link", "image", "video"],
  ["math"],
  ["codeView"],
];

const root = document.getElementById("compose-root");
let editor = null;
let plain = null;
let format = "html";
let lastHtml = "";
let lastText = "";

function post(message) {
  parent.postMessage(message, "*");
}

function current() {
  if (format === "plain") {
    const text = plain ? plain.value : lastText;
    return { html: lastHtml, text };
  }
  const html = editor && editor.$ && editor.$.html ? editor.$.html.get() : lastHtml;
  return { html: typeof html === "string" ? html : "", text: lastText };
}

function markDirty() {
  const now = current();
  lastHtml = now.html;
  lastText = now.text;
  post({ type: "dirty" });
}

function disableMedia() {
  for (const button of document.querySelectorAll('.se-toolbar button[data-command="image"], .se-toolbar button[data-command="video"]')) {
    button.disabled = true;
    button.setAttribute("aria-disabled", "true");
    button.tabIndex = -1;
  }
}

function bindKeys(target) {
  target.addEventListener("keydown", (event) => {
    if (!(event.ctrlKey || event.metaKey)) {
      return;
    }
    if (event.key === "s" || event.key === "S") {
      event.preventDefault();
      post({ type: "command", name: "save" });
    } else if (event.key === "Enter") {
      event.preventDefault();
      post({ type: "command", name: "send" });
    }
  });
  target.addEventListener("wheel", (event) => {
    if (!event.ctrlKey) {
      return;
    }
    event.preventDefault();
    post({ type: "zoom", delta: event.deltaY < 0 ? 1 : -1 });
  }, { passive: false });
}

function showPlain(text) {
  if (editor && typeof editor.destroy === "function") {
    editor.destroy();
    editor = null;
  }
  root.replaceChildren();
  plain = document.createElement("textarea");
  plain.className = "compose-plain";
  plain.setAttribute("aria-label", "Body");
  plain.value = text;
  plain.addEventListener("input", markDirty);
  bindKeys(plain);
  root.append(plain);
}

function showHtml(html, icons) {
  if (plain) {
    plain = null;
  }
  root.replaceChildren();
  const area = document.createElement("textarea");
  root.append(area);
  editor = SUNEDITOR.create(area, {
    plugins: {
      font,
      fontSize,
      blockStyle,
      fontColor,
      backgroundColor,
      align,
      list,
      table,
      link,
      image,
      video,
      math,
    },
    buttonList: BUTTONS,
    icons: icons && typeof icons === "object" ? icons : {},
    iframe: false,
    height: "100%",
    externalLibs: { katex: { src: katex } },
    events: {
      onChange: markDirty,
      onload() {
        if (editor && editor.$ && editor.$.html) {
          editor.$.html.set(html || "");
        }
        disableMedia();
        const scroller = document.querySelector(".sun-editor .se-wrapper .se-wrapper-inner");
        if (scroller) {
          attachScrollbar(scroller);
        }
      },
    },
  });
  bindKeys(document);
}

function applyInit(message) {
  format = message.format === "plain" ? "plain" : "html";
  lastHtml = message.html;
  lastText = message.text;
  document.documentElement.style.zoom = String(message.zoom || 1);
  if (format === "plain") {
    showPlain(message.text);
  } else {
    showHtml(message.html, message.icons);
  }
}

window.addEventListener("message", (event) => {
  const message = parseComposeMessage(event.data, event.source, parent, false);
  if (!message) {
    return;
  }
  if (message.type === "init") {
    applyInit(message);
    return;
  }
  if (message.type === "content") {
    lastHtml = message.html;
    lastText = message.text;
    if (format === "plain" && plain) {
      plain.value = message.text;
    } else if (editor && editor.$ && editor.$.html) {
      editor.$.html.set(message.html);
    }
    return;
  }
  if (message.type === "command" && message.name === "get") {
    const now = current();
    lastHtml = now.html;
    lastText = now.text;
    post({ type: "content", html: now.html, text: now.text });
  }
});

post({ type: "ready" });
