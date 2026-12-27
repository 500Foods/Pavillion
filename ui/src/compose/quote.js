/* O-4 read-only quote pane. The quoted letter is its own srcdoc document. */

const QUOTE_CSP =
  "default-src 'none'; img-src pav-blob: data:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:";
const QUOTE_LIGHT =
  '<style data-pav-quote-light="1">:root{color-scheme:light}html,body{color:#000;background:#fff}</style>';

export function quotePaneSrcdoc(html) {
  const raw = typeof html === "string" ? html : "";
  const meta = `<meta http-equiv="Content-Security-Policy" content="${QUOTE_CSP}">`;
  const bits = `${meta}${QUOTE_LIGHT}`;
  if (/<head[\s>]/i.test(raw)) {
    return raw.replace(/<head([^>]*)>/i, `<head$1>${bits}`);
  }
  if (/<html[\s>]/i.test(raw)) {
    return raw.replace(/<html([^>]*)>/i, `<html$1><head>${bits}</head>`);
  }
  return `<!DOCTYPE html><html><head>${bits}</head><body>${raw}</body></html>`;
}

export function paintQuotePane(host, html, text, format) {
  if (!host) {
    return;
  }
  const quoteHtml = typeof html === "string" ? html : "";
  const quoteText = typeof text === "string" ? text : "";
  if (quoteHtml === "" && quoteText === "") {
    host.hidden = true;
    host.replaceChildren();
    return;
  }
  host.hidden = false;
  if (format === "plain") {
    const pre = host.ownerDocument.createElement("pre");
    pre.className = "compose-quote-text";
    pre.textContent = quoteText;
    host.replaceChildren(pre);
    return;
  }
  const frame = host.ownerDocument.createElement("iframe");
  frame.className = "compose-quote-frame";
  frame.setAttribute("sandbox", "");
  frame.setAttribute("referrerpolicy", "no-referrer");
  frame.setAttribute("title", "Quoted message");
  frame.srcdoc = quotePaneSrcdoc(quoteHtml);
  host.replaceChildren(frame);
}

/* The letter stays in layout pixels. The iframe carries the zoom, and the
   enlarged box is scaled back so it still fills the host. */
export function paintQuoteZoom(host, scale) {
  const frame = host && host.querySelector ? host.querySelector("iframe.compose-quote-frame") : null;
  if (!frame || !frame.style) {
    return;
  }
  const zoom = Number(scale) > 0 ? Number(scale) : 1;
  frame.style.flex = "none";
  frame.style.transformOrigin = "left top";
  frame.style.transform = `scale(${zoom})`;
  const pct = `${100 / zoom}%`;
  frame.style.width = pct;
  frame.style.height = pct;
}
