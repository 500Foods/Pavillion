/* Parent host for the sandboxed composer frame. Checks event.source and
   the message schema. Paints SunEditor icons after the kit swap and posts
   that HTML into the frame. */

import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { SUNEDITOR_ICON_NAMES } from "../common/icons/suneditor.js";
import { parseComposeMessage } from "./schema.js";

function paintedIcons(doc) {
  const icons = {};
  for (const name of SUNEDITOR_ICON_NAMES) {
    const node = iconNode(`mail.compose.se.${name}`, { icons: appliedIcons(), documentRef: doc });
    icons[name] = node && node.outerHTML ? node.outerHTML : "";
  }
  return icons;
}

export function createComposeHost(wrap, options = {}) {
  const doc = wrap.ownerDocument;
  const iframe = doc.createElement("iframe");
  iframe.className = "compose-frame";
  iframe.setAttribute("sandbox", "allow-scripts");
  iframe.setAttribute("referrerpolicy", "no-referrer");
  iframe.setAttribute("title", "Body");
  iframe.setAttribute("aria-label", "Body");
  iframe.src = "compose.html";
  wrap.replaceChildren(iframe);

  let html = "";
  let text = "";
  let format = "html";
  let ready = false;
  let pending = null;
  const waiters = [];

  function source() {
    return iframe.contentWindow;
  }

  function post(message) {
    const win = source();
    if (win) {
      win.postMessage(message, "*");
    }
  }

  function sendInit() {
    post({
      type: "init",
      html,
      text,
      format,
      icons: paintedIcons(doc),
      zoom: 1,
    });
  }

  async function sanitize(nextHtml) {
    if (!options.api || !options.api.html || typeof options.api.html.sanitize !== "function") {
      return { html: nextHtml, text };
    }
    const reply = await options.api.html.sanitize({ html: nextHtml });
    return {
      html: reply && typeof reply.html === "string" ? reply.html : "",
      text: reply && typeof reply.text === "string" ? reply.text : "",
    };
  }

  async function takeContent(nextHtml, nextText) {
    html = typeof nextHtml === "string" ? nextHtml : "";
    text = typeof nextText === "string" ? nextText : "";
    if (format === "html") {
      try {
        const safe = await sanitize(html);
        html = safe.html;
        text = safe.text;
      } catch (err) {
        if (typeof options.onError === "function") {
          options.onError(err);
        }
      }
    }
    const value = { html, text };
    if (pending) {
      pending(value);
      pending = null;
    }
    while (waiters.length > 0) {
      waiters.shift()(value);
    }
  }

  function onMessage(event) {
    const message = parseComposeMessage(event.data, event.source, source(), true);
    if (!message) {
      return;
    }
    if (message.type === "ready") {
      ready = true;
      sendInit();
      return;
    }
    if (message.type === "dirty") {
      if (typeof options.onDirty === "function") {
        options.onDirty();
      }
      return;
    }
    if (message.type === "zoom") {
      if (typeof options.onZoom === "function") {
        options.onZoom(message.delta);
      }
      return;
    }
    if (message.type === "command") {
      if (typeof options.onCommand === "function") {
        options.onCommand(message.name);
      }
      return;
    }
    if (message.type === "content") {
      void takeContent(message.html, message.text);
    }
  }

  window.addEventListener("message", onMessage);

  return {
    iframe,
    async set(next) {
      format = next && next.format === "plain" ? "plain" : "html";
      text = next && typeof next.text === "string" ? next.text : "";
      const raw = next && typeof next.html === "string" ? next.html : "";
      if (format === "html" && raw !== "") {
        try {
          const safe = await sanitize(raw);
          html = safe.html;
          text = safe.text;
        } catch (err) {
          if (typeof options.onError === "function") {
            options.onError(err);
          }
          html = "";
        }
      } else {
        html = raw;
      }
      if (ready) {
        sendInit();
      }
    },
    get() {
      if (!ready || !source()) {
        return Promise.resolve({ html, text });
      }
      return new Promise((resolve) => {
        const timer = setTimeout(() => {
          pending = null;
          resolve({ html, text });
        }, 1500);
        pending = (value) => {
          clearTimeout(timer);
          resolve(value);
        };
        post({ type: "command", name: "get" });
      });
    },
    destroy() {
      window.removeEventListener("message", onMessage);
      wrap.replaceChildren();
    },
  };
}
