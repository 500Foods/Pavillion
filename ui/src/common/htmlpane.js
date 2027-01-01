/* Sandboxed frame for outside HTML. The isolation fixture uses srcdoc.
   Mail uses openUrl with a pav-html URL. The parent CSP is inherited as
   well. This WebKit ignores navigate-to and blocks a meta refresh because
   the frame is sandboxed. frame-src pav-link: is what lets a link click
   through. The handler answers 204 with an empty body, and this WebKit still
   replaces the document. A load this pane did not write puts the same
   document back. allowRemote adds https to the srcdoc img-src only. The
   inherited parent img-src still blocks those loads.

   Every mail letter loads pav-html as iframe.src with ?s= and 32 hex. The
   page does not fetch that document into srcdoc. The sanitizer has already
   stripped sender scripts. pav-html serves one script of its own, with a
   nonce the letter cannot know. The sandbox for that path is exactly
   allow-scripts, and it never includes allow-same-origin. The origin is
   null. The parent does not read contentDocument. The iframe fills the
   Message panel. The document inside the frame scrolls. The parent posts
   {pav:"view", kind:"view", zoom, shell, scrollbars, track, thumb, arrow,
   radius, up, down, left, right, fg, bg} with target * when the script posts
   ready. A later load of that same frame does not post the view again.
   Print of this letter uses the viewing pav-html URL with print=1. The
   viewing frame is not printed.
   The parent scales the
   iframe by shell times the Message zoom, origin left top, and sizes it to
   100 / that scale percent so the scaled box still fills the panel. The
   script does not zoom the letter. It posts ready when the document is
   parsed, and does not wait for images. It also posts zoom steps.
   Ctrl+wheel is posted as pav-zoom-wheel. A made-up wheel event does not
   keep ctrlKey on this WebKit, so the shell would treat it as a scroll
   whenever the host can scroll.
   Opening a pav-html message fades a panel over the letter area. The reader
   can cover the footer with that same panel, and can show loading in the
   footer instead of on the panel. The old letter stays in view while the
   panel fades in. The next frame is created hidden under the panel as soon
   as it is known. When the panel is opaque and the script posts ready, the
   frames swap for one animation frame and the panel fades out. Choosing a
   message can start that panel before message.get returns. A later openUrl
   for that same open leaves the panel up.
   show() stays an empty sandbox. A missing nonce, or no ready
   within 12 seconds, leaves the src frame and the document inside it
   scrolls. A fragment load does not put the message back at the top.
   Changing sandbox on an iframe that still holds the last document reloads
   that message, and this WebKit then keeps it. The load from our write is
   the one pending expects. A later load puts the current message back and
   does not fetch again. F Lock, reading frame. */

import { ancestorZoom, cssPx, relayoutScrollbars } from "./scrollbar.js";
import { appliedIcons, iconNode } from "./icons/registry.js";

let mailScales = { zoom: 1, shell: 1, scrollbars: 1 };
let mailPaint = { fg: "#ffffff", bg: "#000000" };

export function setMailViewScales(next) {
  const src = next && typeof next === "object" ? next : {};
  mailScales = {
    zoom: Number(src.zoom) > 0 ? Number(src.zoom) : 1,
    shell: Number(src.shell) > 0 ? Number(src.shell) : 1,
    scrollbars: Number(src.scrollbars) > 0 ? Number(src.scrollbars) : 1,
  };
}

export function setMailMessagePaint(next) {
  const src = next && typeof next === "object" ? next : {};
  const fg = typeof src.fg === "string" && src.fg !== "" ? src.fg : mailPaint.fg;
  const bg = typeof src.bg === "string" && src.bg !== "" ? src.bg : mailPaint.bg;
  mailPaint = { fg, bg };
}

function themeValue(name, fallback) {
  try {
    const value = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
    return value || fallback;
  } catch {
    return fallback;
  }
}

/* The reading frame cannot load the icon kit or the Font Awesome sheet.
   Defaults are the shipped chevron paths. An override that is already SVG
   is posted as that markup. */
const SCROLL_SVG = {
  up: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 448 512" width="70%" height="70%" aria-hidden="true"><path fill="currentColor" d="M201.4 105.4c12.5-12.5 32.8-12.5 45.3 0l192 192c12.5 12.5 12.5 32.8 0 45.3s-32.8 12.5-45.3 0L224 173.3 54.6 342.6c-12.5 12.5-32.8 12.5-45.3 0s-12.5-32.8 0-45.3l192-192z"/></svg>',
  down: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 448 512" width="70%" height="70%" aria-hidden="true"><path fill="currentColor" d="M201.4 406.6c12.5 12.5 32.8 12.5 45.3 0l192-192c12.5-12.5 12.5-32.8 0-45.3s-32.8-12.5-45.3 0L224 338.7 54.6 169.4c-12.5-12.5-32.8-12.5-45.3 0s-12.5 32.8 0 45.3l192 192z"/></svg>',
  left: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 320 512" width="70%" height="70%" aria-hidden="true"><path fill="currentColor" d="M9.4 233.4c-12.5 12.5-12.5 32.8 0 45.3l192 192c12.5 12.5 32.8 12.5 45.3 0s12.5-32.8 0-45.3L77.3 256 246.6 86.6c12.5-12.5 12.5-32.8 0-45.3s-32.8-12.5-45.3 0l-192 192z"/></svg>',
  right: '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 320 512" width="70%" height="70%" aria-hidden="true"><path fill="currentColor" d="M311.1 233.4c12.5 12.5 12.5 32.8 0 45.3l-192 192c-12.5 12.5-32.8 12.5-45.3 0s-12.5-32.8 0-45.3L243.2 256 73.9 86.6c-12.5-12.5-12.5-32.8 0-45.3s32.8-12.5 45.3 0l192 192z"/></svg>',
};

function arrowMarkup(key, dir) {
  const fallback = SCROLL_SVG[dir] || "";
  try {
    const painted = document.querySelector(`.pav-scroll-arrow[data-dir="${dir}"] svg`);
    if (painted && painted.outerHTML) {
      return painted.outerHTML;
    }
    const node = iconNode(key, { icons: appliedIcons() });
    if (node && node.tagName && node.tagName.toLowerCase() === "svg" && node.outerHTML) {
      return node.outerHTML;
    }
  } catch {
    return fallback;
  }
  return fallback;
}

export function mailFrameScale() {
  const zoom = mailScales.zoom > 0 ? mailScales.zoom : 1;
  const shell = mailScales.shell > 0 ? mailScales.shell : 1;
  return zoom * shell;
}

/* The letter stays in layout pixels. The iframe element carries the zoom,
   and the enlarged box is scaled back so it still fills the host. */
export function paintMailFrameZoom(node) {
  if (!node || !node.style) {
    return;
  }
  const scale = mailFrameScale();
  node.style.transformOrigin = "left top";
  node.style.transform = `scale(${scale})`;
  const pct = `${100 / scale}%`;
  node.style.width = pct;
  node.style.height = pct;
}

export function mailViewMessage() {
  return {
    pav: "view",
    kind: "view",
    zoom: mailScales.zoom,
    shell: mailScales.shell,
    scrollbars: mailScales.scrollbars,
    track: themeValue("--pav-scroll-track", "#140a0a"),
    thumb: themeValue("--pav-scroll-thumb", "#6a3030"),
    arrow: themeValue("--pav-scroll-arrow", "#c8a0a0"),
    radius: themeValue("--pav-scroll-radius", "4px"),
    up: arrowMarkup("ui.scroll.up", "up"),
    down: arrowMarkup("ui.scroll.down", "down"),
    left: arrowMarkup("ui.scroll.left", "left"),
    right: arrowMarkup("ui.scroll.right", "right"),
    fg: mailPaint.fg,
    bg: mailPaint.bg,
  };
}

/* pending is 1 after this pane sets srcdoc. The matching load clears it.
   A later load is a navigation, and the caller writes the srcdoc again. */
export function htmlPaneAfterLoad(pending) {
  if (pending > 0) return { pending: 0, restore: false };
  return { pending: 1, restore: true };
}

const BASE_STYLE =
  ":root { color-scheme: dark; } body { margin: 0; font: 16px/1.45 system-ui, sans-serif; color: CanvasText; background: Canvas; } img { max-width: 100%; height: auto; }";

/* svg and table keep the sizes the letter set. A picture still fits the frame. */
const FIT_STYLE =
  '<style data-pav-fit="pav-fit">html,body{height:auto!important;overflow:hidden!important;max-width:100%!important;}img,video{max-width:100%;height:auto;}</style>';

/* Runs inside the frame. Its source is copied into the script, so it must
   not close over this module. WebKit reports documentElement.scrollHeight as
   the iframe height when overflow is hidden, which left the host with no
   vertical bar. The furthest element edge is the content box. */
export function fitContentExtent(doc) {
  const none = { h: 0, w: 0 };
  try {
    const root = doc && doc.documentElement;
    const body = doc && doc.body;
    if (!root) {
      return none;
    }
    const view = doc.defaultView;
    const scrollY = view && typeof view.scrollY === "number" ? view.scrollY : root.scrollTop || 0;
    const scrollX = view && typeof view.scrollX === "number" ? view.scrollX : root.scrollLeft || 0;
    let h = 0;
    let w = 0;
    let edge = null;
    const take = (el, bottom, right) => {
      if (typeof bottom === "number" && Number.isFinite(bottom) && bottom > h) {
        h = bottom;
        edge = el;
      }
      if (typeof right === "number" && Number.isFinite(right) && right > w) {
        w = right;
      }
    };
    const consider = (el) => {
      if (!el || typeof el.getBoundingClientRect !== "function") {
        return;
      }
      const rect = el.getBoundingClientRect();
      if (!rect) {
        return;
      }
      take(el, rect.bottom + scrollY, rect.right + scrollX);
      const sh = el.scrollHeight;
      const sw = el.scrollWidth;
      const ch = el.clientHeight;
      const cw = el.clientWidth;
      if (typeof sh === "number" && typeof ch === "number" && sh > ch) {
        take(el, rect.top + scrollY + sh, 0);
      }
      if (typeof sw === "number" && typeof cw === "number" && sw > cw) {
        take(el, 0, rect.left + scrollX + sw);
      }
      if (el === root || el === body) {
        if (typeof el.offsetHeight === "number") {
          take(el, el.offsetHeight, 0);
        }
        if (typeof el.offsetWidth === "number") {
          take(el, 0, el.offsetWidth);
        }
        if (typeof sh === "number") {
          take(el, sh, 0);
        }
        if (typeof sw === "number") {
          take(el, 0, sw);
        }
      }
    };
    consider(root);
    consider(body);
    const rootH = typeof root.scrollHeight === "number" ? root.scrollHeight : 0;
    const rootCH = typeof root.clientHeight === "number" ? root.clientHeight : 0;
    const bodyH = body && typeof body.scrollHeight === "number" ? body.scrollHeight : 0;
    const bodyCH = body && typeof body.clientHeight === "number" ? body.clientHeight : 0;
    const rootW = typeof root.scrollWidth === "number" ? root.scrollWidth : 0;
    const rootCW = typeof root.clientWidth === "number" ? root.clientWidth : 0;
    const bodyW = body && typeof body.scrollWidth === "number" ? body.scrollWidth : 0;
    const bodyCW = body && typeof body.clientWidth === "number" ? body.clientWidth : 0;
    const rootOverflow = view && typeof view.getComputedStyle === "function" ? view.getComputedStyle(root) : null;
    const bodyOverflow = body && view && typeof view.getComputedStyle === "function" ? view.getComputedStyle(body) : null;
    const overflowOpen =
      (rootOverflow && (rootOverflow.overflow === "visible" || rootOverflow.overflowY === "visible")) ||
      (bodyOverflow && (bodyOverflow.overflow === "visible" || bodyOverflow.overflowY === "visible"));
    const clipped = (rootH <= rootCH + 1 && bodyH <= bodyCH + 1) || (rootW <= rootCW + 1 && bodyW <= bodyCW + 1);
    if (!overflowOpen && clipped) {
      const list = body && typeof body.getElementsByTagName === "function" ? body.getElementsByTagName("*") : [];
      const count = list && typeof list.length === "number" ? list.length : 0;
      for (let i = 0; i < count; i += 1) {
        const el = list[i];
        if (!el) {
          continue;
        }
        const sh = el.scrollHeight;
        const sw = el.scrollWidth;
        const ch = el.clientHeight;
        const cw = el.clientWidth;
        if ((typeof sh === "number" && typeof ch === "number" && sh > ch) ||
            (typeof sw === "number" && typeof cw === "number" && sw > cw)) {
          consider(el);
        }
      }
    }
    if (edge && view && typeof view.getComputedStyle === "function") {
      const style = view.getComputedStyle(edge);
      const margin = style ? parseFloat(style.marginBottom) : 0;
      if (margin > 0 && margin < 1e6) {
        h += margin;
      }
    }
    if (!Number.isFinite(h) || h < 0) {
      h = 0;
    }
    if (!Number.isFinite(w) || w < 0) {
      w = 0;
    }
    if (h > 1e7) {
      h = 1e7;
    }
    if (w > 1e7) {
      w = 1e7;
    }
    return { h: Math.ceil(h), w: Math.ceil(w) };
  } catch {
    return none;
  }
}

/* Static. The nonce is concatenated only after it is checked as hex.
   The fetched message is never interpolated into this source. */
const FIT_SCRIPT =
  "(function(){" +
  "var token=0;" +
  "var lastH=-1,lastW=-1;" +
  "var pending=0;" +
  "var reading=0;" +
  "var dirty=0;" +
  "var extent=" + fitContentExtent.toString() + ";" +
  "function openBox(){" +
  "var list=[document.documentElement,document.body],saved=[];" +
  "for(var i=0;i<list.length;i++){" +
  "var el=list[i];if(!el||!el.style||!el.style.setProperty)continue;" +
  "saved.push(el);" +
  "el.style.setProperty(\"height\",\"auto\",\"important\");" +
  "el.style.setProperty(\"min-height\",\"0\",\"important\");" +
  "el.style.setProperty(\"max-height\",\"none\",\"important\");" +
  "el.style.setProperty(\"overflow\",\"visible\",\"important\");" +
  "}" +
  "return saved;" +
  "}" +
  "function closeBox(saved){" +
  "for(var i=0;i<saved.length;i++){" +
  "var el=saved[i];" +
  "el.style.removeProperty(\"height\");" +
  "el.style.removeProperty(\"min-height\");" +
  "el.style.removeProperty(\"max-height\");" +
  "el.style.removeProperty(\"overflow\");" +
  "}" +
  "}" +
  "function clearSeal(){" +
  "var old=document.getElementById(\"pav-fit-seal\");" +
  "if(old&&old.parentNode)old.parentNode.removeChild(old);" +
  "var list=[document.documentElement,document.body];" +
  "for(var i=0;i<list.length;i++){" +
  "var el=list[i];if(!el||!el.style||!el.style.removeProperty)continue;" +
  "el.style.removeProperty(\"scrollbar-width\");" +
  "}" +
  "}" +
  "function sealBox(){" +
  "var list=[document.documentElement,document.body];" +
  "for(var i=0;i<list.length;i++){" +
  "var el=list[i];if(!el||!el.style||!el.style.setProperty)continue;" +
  "el.style.setProperty(\"height\",\"auto\",\"important\");" +
  "el.style.setProperty(\"min-height\",\"0\",\"important\");" +
  "el.style.setProperty(\"max-height\",\"none\",\"important\");" +
  "el.style.setProperty(\"overflow\",\"hidden\",\"important\");" +
  "el.style.setProperty(\"scrollbar-width\",\"none\",\"important\");" +
  "}" +
  "if(document.getElementById(\"pav-fit-seal\"))return;" +
  "var style=document.createElement(\"style\");" +
  "style.id=\"pav-fit-seal\";" +
  "style.textContent=\"html,body{scrollbar-width:none!important}html::-webkit-scrollbar,body::-webkit-scrollbar{width:0!important;height:0!important;display:none!important}\";" +
  "document.documentElement.appendChild(style);" +
  "}" +
  "function leftAlign(){" +
  "var body=document.body;if(!body)return;" +
  "var bw=body.clientWidth||0;" +
  "function walk(el){" +
  "if(!el||el.nodeType!==1||!el.getBoundingClientRect)return;" +
  "var st=document.defaultView&&document.defaultView.getComputedStyle?document.defaultView.getComputedStyle(el):null;" +
  "if(!st)return;" +
  "var ml=parseFloat(st.marginLeft)||0,mr=parseFloat(st.marginRight)||0;" +
  "var r=el.getBoundingClientRect();" +
  "if(ml>1&&mr>1&&Math.abs(ml-mr)<3&&r.width+1<bw){" +
  "if(el.style&&el.style.setProperty){el.style.setProperty(\"margin-left\",\"0\",\"important\");el.style.setProperty(\"margin-right\",\"auto\",\"important\");}" +
  "return;}" +
  "var kids=el.children;if(!kids)return;" +
  "for(var i=0;i<kids.length;i++)walk(kids[i]);" +
  "}" +
  "var kids=body.children;if(kids){for(var i=0;i<kids.length;i++)walk(kids[i]);}" +
  "var centers=body.getElementsByTagName?body.getElementsByTagName(\"center\"):[];" +
  "for(var j=0;j<centers.length;j++){" +
  "if(centers[j].style&&centers[j].style.setProperty)centers[j].style.setProperty(\"text-align\",\"left\",\"important\");" +
  "}" +
  "}" +
  "function measure(force){" +
  "if(pending)cancelAnimationFrame(pending);" +
  "reading=1;" +
  "pending=requestAnimationFrame(function(){" +
  "pending=requestAnimationFrame(function(){" +
  "pending=0;" +
  "clearSeal();" +
  "var saved=openBox();" +
  "leftAlign();" +
  "var box=extent(document);" +
  "closeBox(saved);" +
  "reading=0;" +
  "if(!box)return;" +
  "var h=box.h,w=box.w;" +
  "if(!(h>0||w>0))return;" +
  "if(!force&&h===lastH&&w===lastW)return;" +
  "lastH=h;lastW=w;" +
  "parent.postMessage({pav:\"fit\",kind:\"size\",h:h,w:w,n:token,cw:document.documentElement.clientWidth||0,rw:(document.documentElement.getBoundingClientRect&&document.documentElement.getBoundingClientRect().width)||0},\"*\");" +
  "if(dirty){dirty=0;parent.postMessage({pav:\"fit\",kind:\"again\"},\"*\");}" +
  "});" +
  "});" +
  "}" +
  "document.addEventListener(\"click\",function(event){" +
  "var node=event.target;" +
  "while(node&&!(node.nodeType===1&&node.tagName&&node.tagName.toUpperCase()===\"A\"))node=node.parentNode;" +
  "if(!node||node.nodeType!==1||!node.getAttribute)return;" +
  "var href=node.getAttribute(\"href\")||\"\";" +
  "if(href.charAt(0)!==\"#\"||href.length<2)return;" +
  "event.preventDefault();" +
  "var target=document.getElementById(href.slice(1));" +
  "if(!target||!target.getBoundingClientRect)return;" +
  "var rect=target.getBoundingClientRect();" +
  "var top=rect.top+(window.scrollY||0);" +
  "if(!(top>=0))return;" +
  "parent.postMessage({pav:\"fit\",kind:\"anchor\",top:top},\"*\");" +
  "},true);" +
  "window.addEventListener(\"wheel\",function(event){" +
  "parent.postMessage({pav:\"fit\",kind:\"wheel\",x:event.deltaX,y:event.deltaY,mode:event.deltaMode,ctrl:event.ctrlKey?1:0},\"*\");" +
  "event.preventDefault();" +
  "},{capture:true,passive:false});" +
  "document.addEventListener(\"load\",function(){" +
  "if(reading){dirty=1;return;}" +
  "parent.postMessage({pav:\"fit\",kind:\"again\"},\"*\");" +
  "},true);" +
  "document.addEventListener(\"change\",function(){" +
  "if(reading){dirty=1;return;}" +
  "parent.postMessage({pav:\"fit\",kind:\"again\",live:1},\"*\");" +
  "},true);" +
  "window.addEventListener(\"message\",function(event){" +
  "var data=event.data;" +
  "if(!data||typeof data!==\"object\"||data.pav!==\"fit\")return;" +
  "if(event.source!==parent)return;" +
  "if(data.kind===\"seal\"){sealBox();return;}" +
  "if(data.kind!==\"measure\")return;" +
  "if(typeof data.n!==\"number\"||data.n<0||data.n>1e9)return;" +
  "token=data.n;measure(true);" +
  "});" +
  "})();";

const FIT_WAIT_MS = 12000;
const FIT_COLLAPSE = "1px";
const ZOOM_MS = 300;
const FIT_AGAIN_MS = 80;
const FIT_COLLAPSE_LIMIT = 2;
const FIT_AGAIN_LIMIT = 8;
const COVER_MS = 150;
const fitSizeCache = new Map();

function fitCacheKey(url, hostWidth, zoom) {
  const base = typeof url === "string" ? url.replace(/[?&]s=[0-9a-f]{32}$/, "") : "";
  return `${base}|${hostWidth}|${zoom}`;
}

/* The window waits out the fade before it swaps the frame. jsdom does not
   run that transition, and the tests only flush microtasks, so the swap is
   not delayed there. prefers-reduced-motion skips it too. */
function coverWaits(doc) {
  const view = doc && doc.defaultView;
  if (view && typeof view.matchMedia === "function" && view.matchMedia("(prefers-reduced-motion: reduce)").matches) {
    return false;
  }
  const ua = view && view.navigator && view.navigator.userAgent;
  if (typeof ua === "string" && ua.includes("jsdom")) {
    return false;
  }
  return true;
}

export function htmlPaneSrcdoc(html, options = {}) {
  const allowRemote = options.allowRemote === true;
  const img = allowRemote ? "pav-cid: data: https:" : "pav-cid: data:";
  const csp = `default-src 'none'; img-src ${img}; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:`;
  const body = typeof html === "string" ? html : "";
  return `<!DOCTYPE html><html><head><meta http-equiv="Content-Security-Policy" content="${csp}"><style>${BASE_STYLE}</style></head><body>${body}</body></html>`;
}

function fitNonceOk(nonce) {
  return typeof nonce === "string" && /^[0-9a-f]{32}$/.test(nonce);
}

function freshFitNonce() {
  const cryptoObj = globalThis.crypto;
  if (!cryptoObj || typeof cryptoObj.getRandomValues !== "function") {
    return "";
  }
  const bytes = new Uint8Array(16);
  cryptoObj.getRandomValues(bytes);
  let hex = "";
  for (let i = 0; i < bytes.length; i += 1) {
    hex += bytes[i].toString(16).padStart(2, "0");
  }
  return hex;
}

/* default-src 'none' with no script-src blocks every script, including ours.
   Rewrite each existing meta. A second meta would intersect and still block. */
function rewriteCspMetas(html, nonce) {
  const directive = `script-src 'nonce-${nonce}'`;
  return html.replace(/<meta\b[^>]*>/gi, (tag) => {
    if (!/\bhttp-equiv\s*=\s*"Content-Security-Policy"/i.test(tag)) {
      return tag;
    }
    return tag.replace(/\bcontent\s*=\s*"([^"]*)"/i, (full, content) => {
      const parts = content
        .split(";")
        .map((part) => part.trim())
        .filter((part) => part && !/^script-src\b/i.test(part));
      parts.push(directive);
      return `content="${parts.join("; ")}"`;
    });
  });
}

/* The fetched document is already a full page. Add the fit rule in the head
   so the frame hides its own overflow. The script reports the content box,
   not the frame viewport. With a nonce, also rewrite the CSP and append the
   one fit script. */
export function htmlPaneInjectFit(html, nonce) {
  let doc = typeof html === "string" ? html : "";
  if (!doc.includes('data-pav-fit="pav-fit"')) {
    const head = doc.indexOf("</head>");
    doc = head >= 0 ? doc.slice(0, head) + FIT_STYLE + doc.slice(head) : FIT_STYLE + doc;
  }
  if (!fitNonceOk(nonce)) {
    return doc || FIT_STYLE;
  }
  if (doc.includes('data-pav-fit-script="1"')) {
    return doc;
  }
  doc = rewriteCspMetas(doc, nonce);
  if (!doc.includes(`script-src 'nonce-${nonce}'`)) {
    const meta = `<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'nonce-${nonce}'">`;
    const head = doc.indexOf("</head>");
    doc = head >= 0 ? doc.slice(0, head) + meta + doc.slice(head) : meta + doc;
  }
  const tag = `<script nonce="${nonce}" data-pav-fit-script="1">${FIT_SCRIPT}</script>`;
  const body = doc.lastIndexOf("</body>");
  if (body >= 0) {
    return doc.slice(0, body) + tag + doc.slice(body);
  }
  return doc + tag;
}

/* Turn a fit width back into CSS pixels. cw is the frame's client width and
   rw is that element's rect width. A missing pair falls back to the host
   zoom: a fitting document reports the visual pane, and a wider report on
   this WebKit can carry the zoom a second time. */
export function fitCssWidth(reported, frameClient, frameRect, hostClient, zoom) {
  const width = typeof reported === "number" && Number.isFinite(reported) ? reported : 0;
  const cw = typeof frameClient === "number" && frameClient > 0 ? frameClient : 0;
  const rw = typeof frameRect === "number" && frameRect > 0 ? frameRect : 0;
  if (cw > 0 && rw > 0) {
    const scale = rw / cw;
    if (scale > 0.5 && scale < 16) {
      return width / scale;
    }
  }
  const client = typeof hostClient === "number" && hostClient > 0 ? hostClient : 0;
  const z = typeof zoom === "number" && zoom > 1.01 ? zoom : 1;
  if (!(width > 0) || !(client > 0) || z === 1) {
    return width;
  }
  const visual = client * z;
  if (width <= client + 1) {
    return width;
  }
  if (width <= visual + 1) {
    return width / z;
  }
  if (width > visual * z * 0.9) {
    return width / (z * z);
  }
  return width / z;
}

/* Height follows the content so the host scrolls. Width stays the host width
   unless contentWidth is a fresh minimum, measured while the frame was at
   100%. A stuck previous width is not a reason to grow. Both widths are CSS
   pixels. A document that fits reports the visual pane, and that report is
   turned back into CSS pixels before this comparison. */
export function fitFrameBox(contentHeight, contentWidth, hostHeight, hostWidth) {
  const height = contentHeight > hostHeight + 1 ? `${Math.ceil(contentHeight)}px` : "100%";
  const width = contentWidth > hostWidth + 1 ? `${Math.ceil(contentWidth)}px` : "100%";
  return { height, width };
}

/* The host scroll that puts a left-aligned frame's extra width in the middle
   of the clip. A frame that already fits returns null. */
export function centerScrollLeft(scrollWidth, clientWidth) {
  if (!(scrollWidth > 0) || !(clientWidth > 0)) {
    return null;
  }
  const extra = scrollWidth - clientWidth;
  if (extra <= 1) {
    return null;
  }
  return extra / 2;
}

/* Mail detail zoom is style.zoom on the pane. clientWidth stays CSS pixels.
   The fitting document's scrollWidth comes back as the visual width. */
function paneVisualWidth(host) {
  const client = host && host.clientWidth;
  const zoom = ancestorZoom(host);
  if (!(client > 0) || !(zoom > 0)) {
    return client || 0;
  }
  return client * zoom;
}

function fitLength(value) {
  if (typeof value !== "number" || !Number.isFinite(value) || value < 0 || value > 1e7) {
    return -1;
  }
  return value;
}

function fitDelta(value) {
  if (typeof value !== "number" || !Number.isFinite(value) || Math.abs(value) > 100000) {
    return null;
  }
  return value;
}

export function createHtmlPane(el, { onLoading, onLoad, onHover, coverFrom, coverTo } = {}) {
  fitSizeCache.clear();
  el.addEventListener("scroll", placeCover);
  let frame = null;
  let shownFrame = null;
  let probe = null;
  let zoomSwap = false;
  let centered = false;
  let centerGen = 0;

  let mode = "srcdoc";
  let html = "";
  let pageUrl = "";
  let options;
  let pending = 0;
  let writeId = 0;
  let fitGen = 0;
  let fitTimer = 0;
  let fitObserver = null;
  let fitListener = null;
  let skipRestore = false;
  let skipTimer = 0;
  let fitToken = 0;
  let fitting = false;
  let measuring = false;
  let fitReady = false;
  let seenW = -1;
  let seenH = -1;
  let shown = "";
  let collapsedTries = 0;
  let againCount = 0;
  let againTimer = 0;
  let cover = null;
  let loading = false;
  let coverGen = 0;
  let coverArm = 0;
  let coverTimer = 0;
  let coverFade = 0;
  let coverHold = false;
  let coverOpaque = false;
  let letterReady = false;
  let coverFinishing = false;
  let coverWatch = null;
  let held = null;
  let heldAgain = false;
  let zoomTimer = 0;
  let zoomQueued = false;
  let liveAgain = false;
  let liveRead = false;
  let wheelDX = 0;
  let wheelDY = 0;
  let wheelMode = 0;
  let wheelRaf = 0;
  let openBytes = 0;
  let lastCw = 0;
  let lastRw = 0;
  function fitMode() {
    return mode === "fit";
  }

  function viewMode() {
    return mode === "src";
  }

  function postView() {
    if (frame) {
      paintMailFrameZoom(frame);
    }
    if (!frame || !frame.contentWindow) {
      return;
    }
    try {
      frame.contentWindow.postMessage(mailViewMessage(), "*");
    } catch {
      /* The frame may already be gone. */
    }
  }

  function armView(generation) {
    clearFitWatch();
    const onMessage = (event) => onViewMessage(event, generation);
    window.addEventListener("message", onMessage);
    fitListener = onMessage;
    fitTimer = setTimeout(() => {
      if (generation !== fitGen) {
        return;
      }
      if (!frame || !frame.isConnected) {
        stopFit();
        return;
      }
      giveUp();
    }, FIT_WAIT_MS);
  }

  function onViewMessage(event, generation) {
    if (generation !== fitGen || !viewMode()) {
      return;
    }
    if (!frame || !frame.isConnected) {
      stopFit();
      return;
    }
    if (event.source !== frame.contentWindow || event.origin !== "null") {
      return;
    }
    const data = event.data;
    if (!data || typeof data !== "object" || Array.isArray(data)) {
      return;
    }
    if (data.pav === "view" && data.kind === "hover") {
      if (typeof onHover === "function") {
        onHover(typeof data.href === "string" ? data.href : "");
      }
      return;
    }
    if (data.pav !== "view") {
      return;
    }
    if (data.kind === "ready") {
      fitReady = true;
      disarmFitWait();
      postView();
      noteLetterReady();
      return;
    }
    if (data.kind !== "zoom") {
      return;
    }
    const steps = data.steps;
    if (typeof steps !== "number" || !Number.isInteger(steps) || steps === 0 || Math.abs(steps) > 20) {
      return;
    }
    const host = frame.parentElement;
    if (!host) {
      return;
    }
    host.dispatchEvent(new CustomEvent("pav-zoom-wheel", {
      bubbles: true,
      cancelable: true,
      detail: { deltaY: steps, deltaMode: 1, steps },
    }));
  }

  /* The scrollbar watches child changes, not the frame's style. A taller
     message has to ask for a layout or the host bar never appears. */
  function noteHost() {
    const host = frame && frame.parentElement;
    if (!host) {
      return;
    }
    relayoutScrollbars((candidate) => candidate === host);
  }

  /* Once for this document, after layout. The host starts at the left so the
     letter's left edge is in view. A later measure leaves the scroll where
     the user put it. Zoom passes force so a new size starts at the left again. */
  function centerHost(force) {
    const host = frame && frame.parentElement;
    if (!host || (centered && !force)) {
      return;
    }
    const gen = centerGen;
    const view = viewOfPane();
    const apply = () => {
      if (gen !== centerGen || !host.isConnected) {
        return;
      }
      if (centered && !force) {
        return;
      }
      host.scrollLeft = 0;
      centered = true;
    };
    if (typeof view.requestAnimationFrame === "function") {
      view.requestAnimationFrame(apply);
    } else {
      apply();
    }
  }

  function cachedFit() {
    const host = frame && frame.parentElement;
    if (!host || !pageUrl) {
      return null;
    }
    return fitSizeCache.get(fitCacheKey(pageUrl, host.clientWidth, ancestorZoom(host))) || null;
  }

  function dropFitCache() {
    const base = typeof pageUrl === "string" ? pageUrl.replace(/[?&]s=[0-9a-f]{32}$/, "") : "";
    if (!base) {
      return;
    }
    for (const key of [...fitSizeCache.keys()]) {
      if (key.startsWith(`${base}|`)) {
        fitSizeCache.delete(key);
      }
    }
  }

  function applyCachedSize() {
    const hit = cachedFit();
    const measured = probe || frame;
    if (!hit || !measured) {
      return false;
    }
    lastCw = typeof hit.cw === "number" ? hit.cw : 0;
    lastRw = typeof hit.rw === "number" ? hit.rw : 0;
    if (measured.style.height !== FIT_COLLAPSE) {
      return false;
    }
    return applySize(hit.height, hit.width);
  }

  function viewOfPane() {
    return (el.ownerDocument && el.ownerDocument.defaultView) || globalThis;
  }

  function disarmFitWait() {
    if (fitTimer) {
      clearTimeout(fitTimer);
      fitTimer = 0;
    }
  }

  function coverMount() {
    if (coverTo && coverTo.parentElement) {
      return coverTo.parentElement;
    }
    return el;
  }

  function coverIsFixed(host) {
    if (!host || host === el) {
      return false;
    }
    const view = host.ownerDocument && host.ownerDocument.defaultView;
    if (!view || typeof view.getComputedStyle !== "function") {
      return host === (el.ownerDocument && el.ownerDocument.body);
    }
    const position = view.getComputedStyle(host).position;
    return position === "static" || position === "";
  }

  /* The host scrolls, so an inset cover would move with the letter. Pin it
     to the visible scrollport. A mail cover also reaches the footer. */
  function placeCover() {
    if (!cover || !cover.isConnected) {
      return;
    }
    const host = cover.parentElement || el;
    if (coverFrom && coverTo && coverFrom.isConnected && coverTo.isConnected) {
      const from = coverFrom.getBoundingClientRect();
      const to = coverTo.getBoundingClientRect();
      const left = Math.min(from.left, to.left);
      const right = Math.max(from.right, to.right);
      const top = from.top;
      const bottom = Math.max(from.bottom, to.bottom);
      if (cover.style.position === "fixed") {
        cover.style.top = `${top}px`;
        cover.style.left = `${left}px`;
      } else {
        const box = host.getBoundingClientRect();
        cover.style.top = `${top - box.top + host.scrollTop}px`;
        cover.style.left = `${left - box.left + host.scrollLeft}px`;
      }
      cover.style.width = `${Math.max(0, right - left)}px`;
      cover.style.height = `${Math.max(0, bottom - top)}px`;
      cover.style.right = "auto";
      cover.style.bottom = "auto";
      return;
    }
    cover.style.position = "";
    cover.style.top = `${el.scrollTop}px`;
    cover.style.left = `${el.scrollLeft}px`;
    cover.style.width = `${el.clientWidth}px`;
    cover.style.height = `${el.clientHeight}px`;
    cover.style.right = "auto";
    cover.style.bottom = "auto";
  }

  function watchCover() {
    if (coverWatch || typeof ResizeObserver !== "function") {
      return;
    }
    if (!coverFrom && !coverTo) {
      return;
    }
    coverWatch = new ResizeObserver(() => {
      placeCover();
    });
    if (coverFrom) {
      coverWatch.observe(coverFrom);
    }
    if (coverTo) {
      coverWatch.observe(coverTo);
    }
    const host = coverMount();
    if (host && host !== coverFrom && host !== coverTo) {
      coverWatch.observe(host);
    }
  }

  function ensureCover() {
    if (cover && cover.isConnected) {
      placeCover();
      return cover;
    }
    const doc = el.ownerDocument;
    const node = doc.createElement("div");
    node.className = "mail-reader-load";
    if (onLoading) {
      node.setAttribute("aria-hidden", "true");
    } else {
      node.setAttribute("role", "status");
      node.setAttribute("aria-live", "polite");
      const label = doc.createElement("p");
      label.className = "mail-reader-load-label";
      node.append(label);
    }
    cover = node;
    const host = coverMount();
    if (coverFrom && coverTo && coverIsFixed(host)) {
      node.style.position = "fixed";
    }
    host.append(node);
    watchCover();
    placeCover();
    return node;
  }

  function setLoading(active) {
    if (loading === active) {
      return;
    }
    loading = active;
    if (typeof onLoad === "function") {
      onLoad(active);
    }
    if (onLoading) {
      onLoading(active);
    } else if (cover) {
      cover.querySelector(".mail-reader-load-label").textContent = active ? "Loading message" : "Loaded message";
    }
  }

  /* The frame on screen only. A measuring frame for this open stays. */
  function retireShown(node) {
    if (!node || !node.isConnected) {
      return;
    }
    if (node === frame && mode === "fit") {
      return;
    }
    const host = node.parentElement;
    node.removeEventListener("load", onLoad);
    node.remove();
    if (shownFrame === node) {
      shownFrame = null;
    }
    if (frame === node) {
      frame = null;
    }
    if (host) {
      host.scrollTop = 0;
      host.scrollLeft = 0;
    }
  }

  function dismissCover() {
    coverGen += 1;
    coverArm += 1;
    coverHold = false;
    coverOpaque = false;
    letterReady = false;
    coverFinishing = false;
    held = null;
    heldAgain = false;
    if (coverTimer) {
      clearTimeout(coverTimer);
      coverTimer = 0;
    }
    if (coverFade) {
      clearTimeout(coverFade);
      coverFade = 0;
    }
    if (cover && cover.isConnected) {
      cover.remove();
    }
    cover = null;
    setLoading(false);
  }

  function settleCover() {
    coverHold = false;
    held = null;
    heldAgain = false;
    if (coverTimer) {
      clearTimeout(coverTimer);
      coverTimer = 0;
    }
    coverArm += 1;
    if (!cover || !cover.isConnected || cover.classList.contains("is-out")) {
      return;
    }
    const generation = coverGen;
    setLoading(false);
    const view = viewOfPane();
    const fade = () => {
      if (generation !== coverGen || !cover || !cover.isConnected) {
        return;
      }
      cover.classList.add("is-out");
      const wait = coverWaits(el.ownerDocument) ? COVER_MS : 0;
      coverFade = setTimeout(() => {
        coverFade = 0;
        if (generation !== coverGen || !cover) {
          return;
        }
        cover.remove();
        cover = null;
        coverOpaque = false;
        letterReady = false;
        coverFinishing = false;
      }, wait);
    };
    if (coverWaits(el.ownerDocument) && typeof view.requestAnimationFrame === "function") {
      view.requestAnimationFrame(() => {
        if (generation !== coverGen) {
          return;
        }
        fade();
      });
    } else {
      coverFade = setTimeout(fade, 0);
    }
  }

  /* Swap under the opaque panel, wait one frame so the new letter is
     painted there, then fade the panel out. */
  function tryFinishCover() {
    if (!coverOpaque || !letterReady || coverFinishing) {
      return;
    }
    if (!cover || !cover.isConnected) {
      showOpenFrame();
      setLoading(false);
      return;
    }
    coverFinishing = true;
    const generation = coverGen;
    showOpenFrame();
    const view = viewOfPane();
    const finish = () => {
      if (generation !== coverGen) {
        return;
      }
      settleCover();
    };
    if (coverWaits(el.ownerDocument) && typeof view.requestAnimationFrame === "function") {
      view.requestAnimationFrame(finish);
      return;
    }
    finish();
  }

  function markCoverOpaque(generation, arm) {
    if (generation !== coverGen || arm !== coverArm) {
      return;
    }
    coverTimer = 0;
    coverOpaque = true;
    coverHold = false;
    const pendingSize = held;
    const again = heldAgain;
    held = null;
    heldAgain = false;
    if (pendingSize && fitMode()) {
      const settled = applySize(pendingSize.height, pendingSize.width);
      if (settled) {
        disarmFitWait();
      }
    }
    if (again && fitMode()) {
      scheduleMeasure();
    }
    if (zoomQueued) {
      zoomQueued = false;
      runZoom();
    }
    placeCover();
    tryFinishCover();
  }

  function noteLetterReady() {
    letterReady = true;
    if (!coverWaits(el.ownerDocument)) {
      coverOpaque = true;
    }
    tryFinishCover();
  }

  function beginCover() {
    /* A selection already started this panel. Keep that fade. */
    if (loading && cover && cover.isConnected) {
      letterReady = false;
      coverFinishing = false;
      placeCover();
      return;
    }
    const generation = ++coverGen;
    const arm = ++coverArm;
    coverHold = false;
    coverOpaque = false;
    letterReady = false;
    coverFinishing = false;
    held = null;
    heldAgain = false;
    if (coverTimer) {
      clearTimeout(coverTimer);
      coverTimer = 0;
    }
    if (coverFade) {
      clearTimeout(coverFade);
      coverFade = 0;
    }
    const node = ensureCover();
    setLoading(true);
    node.classList.remove("is-out");
    const view = viewOfPane();
    if (!coverWaits(el.ownerDocument)) {
      node.classList.add("is-on");
      coverTimer = setTimeout(() => markCoverOpaque(generation, arm), 0);
      return;
    }
    coverHold = true;
    const opaque = node.classList.contains("is-on");
    if (!opaque) {
      node.classList.remove("is-on");
    }
    const start = () => {
      if (generation !== coverGen || arm !== coverArm) {
        return;
      }
      node.classList.add("is-on");
      coverTimer = setTimeout(() => markCoverOpaque(generation, arm), COVER_MS);
    };
    if (opaque || typeof view.requestAnimationFrame !== "function") {
      start();
      return;
    }
    view.requestAnimationFrame(() => {
      if (generation !== coverGen || arm !== coverArm) {
        return;
      }
      start();
    });
  }

  /* Hidden until ready, so a switch does not flash the next letter. Mail sets
     the iframe size itself. This only takes it out of the hit path. */
  function conceal(node) {
    node.classList.add("is-measuring");
    node.style.position = "absolute";
    node.style.visibility = "hidden";
    node.style.pointerEvents = "none";
    node.setAttribute("aria-hidden", "true");
  }

  function reveal(node, keep) {
    const host = node.parentElement;
    const top = keep && host ? host.scrollTop : 0;
    const left = keep && host ? host.scrollLeft : 0;
    const replaced = shownFrame && shownFrame !== node;
    node.classList.remove("is-measuring");
    node.style.position = "";
    node.style.visibility = "";
    node.style.pointerEvents = "";
    node.removeAttribute("aria-hidden");
    if (replaced) {
      shownFrame.removeEventListener("load", onLoad);
      shownFrame.remove();
      if (host) {
        host.scrollTop = top;
        host.scrollLeft = left;
      }
    }
    shownFrame = node;
  }

  /* A switched letter is mounted hidden so the cover can retire the one on
     screen. Ready, or the 12 s give-up, has to put that frame back in the
     panel and give it the pointer again. */
  function showOpenFrame() {
    if (!frame || !frame.isConnected) {
      return;
    }
    paintMailFrameZoom(frame);
    reveal(frame);
  }

  function dropProbe() {
    if (!probe) {
      return;
    }
    probe.removeEventListener("load", onProbeLoad);
    probe.remove();
    probe = null;
  }

  function frameScroll(node, value) {
    node.setAttribute("scrolling", value);
    try {
      node.scrolling = value;
    } catch {
      /* The attribute is what WebKit reads. */
    }
  }

  function marked(doc) {
    writeId += 1;
    const mark = `<!--${writeId}-->`;
    const body = doc.lastIndexOf("</body>");
    if (body >= 0) {
      return doc.slice(0, body) + mark + doc.slice(body);
    }
    return doc + mark;
  }

  /* Attributes are set before the iframe is inserted. A measuring frame is
     added beside the one on screen. A shown frame replaces every other one. */
  function mountFrame(apply, how) {
    const next = document.createElement("iframe");
    next.className = "html-pane";
    next.setAttribute("referrerpolicy", "no-referrer");
    next.title = "Message";
    apply(next);
    next.addEventListener("load", onLoad);
    /* Assign before insertion. A synchronous load must see this iframe, or
       pending stays set and the next real navigation is swallowed. */
    const previous = frame;
    frame = next;
    if (how === "measure") {
      conceal(next);
      if (previous && previous !== shownFrame && previous.isConnected) {
        previous.removeEventListener("load", onLoad);
        previous.remove();
      }
      el.append(next);
      return next;
    }
    dropProbe();
    for (const child of [...el.querySelectorAll("iframe.html-pane")]) {
      if (child !== next) {
        child.removeEventListener("load", onLoad);
        child.remove();
      }
    }
    shownFrame = next;
    if (!next.isConnected) {
      el.append(next);
    }
    return next;
  }

  function clearFitWatch() {
    if (fitTimer) {
      clearTimeout(fitTimer);
      fitTimer = 0;
    }
    if (againTimer) {
      clearTimeout(againTimer);
      againTimer = 0;
    }
    if (fitObserver) {
      fitObserver.disconnect();
      fitObserver = null;
    }
    if (fitListener) {
      window.removeEventListener("message", fitListener);
      fitListener = null;
    }
    skipRestore = false;
    if (skipTimer) {
      clearTimeout(skipTimer);
      skipTimer = 0;
    }
  }

  function stopFit() {
    fitGen += 1;
    fitReady = false;
    zoomQueued = false;
    liveAgain = false;
    liveRead = false;
    lastCw = 0;
    lastRw = 0;
    wheelDX = 0;
    wheelDY = 0;
    if (wheelRaf) {
      const view = viewOfPane();
      if (typeof view.cancelAnimationFrame === "function") {
        view.cancelAnimationFrame(wheelRaf);
      }
      wheelRaf = 0;
    }
    if (zoomTimer) {
      clearTimeout(zoomTimer);
      zoomTimer = 0;
    }
    centered = false;
    centerGen += 1;
    clearFitWatch();
    dropProbe();
    if (frame && frame !== shownFrame) {
      frame.removeEventListener("load", onLoad);
      if (frame.isConnected) {
        frame.remove();
      }
    }
    frame = shownFrame;
    zoomSwap = false;
    seenW = -1;
    seenH = -1;
    collapsedTries = 0;
    againCount = 0;
  }

  function giveUp() {
    if (viewMode()) {
      noteLetterReady();
      return;
    }
    const url = typeof pageUrl === "string" ? pageUrl.replace(/[?&]s=[0-9a-f]{32}$/, "") : "";
    if (!fitMode() || !url.startsWith("pav-html:")) {
      return;
    }
    paintUrl(url, { skipFit: true });
  }

  /* A checkbox change remasures the frame on screen. A hidden copy starts
     unchecked, so that read would close the panel that just opened. */
  function remasureShown() {
    if (!fitReady || !frame || frame !== shownFrame) {
      beginFreshMeasure();
      return;
    }
    measuring = true;
    fitting = true;
    liveRead = true;
    try {
      const host = frame.parentElement;
      const tall = host && frame.offsetHeight > host.clientHeight + 1;
      /* A tall letter is read in place, and the letter stays visible. A
         pane-height frame still shortens, or WebKit reports the pane. */
      if (!tall) {
        frame.style.width = "100%";
        frame.style.height = FIT_COLLAPSE;
        frameScroll(frame, "auto");
      }
      if (host) {
        seenW = host.clientWidth;
        seenH = host.clientHeight;
      }
    } finally {
      fitting = false;
    }
    askMeasure();
    measuring = false;
  }

  function scheduleMeasure() {
    if (!fitMode() || againTimer) {
      return;
    }
    if (againCount >= FIT_AGAIN_LIMIT) {
      return;
    }
    againTimer = setTimeout(() => {
      againTimer = 0;
      if (!fitMode()) {
        return;
      }
      againCount += 1;
      if (liveAgain) {
        liveAgain = false;
        remasureShown();
        return;
      }
      const host = frame && frame.parentElement;
      if (fitReady && frame === shownFrame && host && frame.offsetHeight > host.clientHeight + 1) {
        remasureShown();
        return;
      }
      beginFreshMeasure();
    }, FIT_AGAIN_MS);
  }

  function postFit(node, data) {
    const win = node && node.contentWindow;
    if (!win) {
      return;
    }
    try {
      /* "null" is not a URL, so this WebKit throws and the script never
         measures. The frame origin is still "null" on the way back. */
      win.postMessage(data, "*");
    } catch {
      /* The frame may already be gone. */
    }
  }

  function askMeasure() {
    fitToken += 1;
    postFit(probe || frame, { pav: "fit", kind: "measure", n: fitToken });
  }

  /* scrolling=no does not hide the document bar. The seal does, and only
     after the frame is already the content size. A refused frame stays open. */
  function askSeal() {
    postFit(frame, { pav: "fit", kind: "seal" });
  }

  function onProbeLoad(event) {
    if (event.currentTarget !== probe) {
      return;
    }
    askMeasure();
  }

  /* The frame on screen keeps its height. A hidden copy is what gets shortened. */
  function beginProbe() {
    if (frame !== shownFrame) {
      return;
    }
    if (mode === "src") {
      if (!pageUrl) {
        return;
      }
    } else if (!shown) {
      return;
    }
    dropProbe();
    const next = document.createElement("iframe");
    next.className = "html-pane";
    next.setAttribute("referrerpolicy", "no-referrer");
    next.title = "Message";
    next.setAttribute("sandbox", "allow-scripts");
    next.style.width = "100%";
    next.style.height = FIT_COLLAPSE;
    frameScroll(next, "auto");
    conceal(next);
    next.addEventListener("load", onProbeLoad);
    probe = next;
    if (mode === "src") {
      next.src = pageUrl;
    } else {
      next.srcdoc = shown;
    }
    el.append(next);
    const host = frame.parentElement;
    if (host) {
      seenW = host.clientWidth;
      seenH = host.clientHeight;
    }
    askMeasure();
  }

  function beginFreshMeasure() {
    if (measuring || !frame) {
      return;
    }
    if (frame === shownFrame) {
      beginProbe();
      return;
    }
    measuring = true;
    fitting = true;
    try {
      frame.style.width = "100%";
      frame.style.height = FIT_COLLAPSE;
      conceal(frame);
      frameScroll(frame, "auto");
      const host = frame.parentElement;
      if (host) {
        seenW = host.clientWidth;
        seenH = host.clientHeight;
      }
    } finally {
      fitting = false;
    }
    askMeasure();
    measuring = false;
  }

  function applyBox(node, height, width, host, fresh) {
    if (!fresh) {
      const nextHeight = height > host.clientHeight + 1 ? `${Math.ceil(height)}px` : "100%";
      if (node.style.height !== nextHeight) {
        node.style.height = nextHeight;
      }
      return;
    }
    const cssWidth = fitCssWidth(width, lastCw, lastRw, host.clientWidth, ancestorZoom(host));
    const next = fitFrameBox(height, cssWidth, host.clientHeight, host.clientWidth);
    if (node.style.height !== next.height) {
      node.style.height = next.height;
    }
    if (node.style.width !== next.width) {
      node.style.width = next.width;
    }
  }

  function applySize(height, width) {
    const measured = probe || frame;
    const host = frame && frame.parentElement;
    if (!measured || !host) {
      return false;
    }
    /* The fade is still crossing the old message. Keep this read and show
       it once the panel is opaque. */
    if (coverHold) {
      held = { height, width };
      return false;
    }
    /* A read taken while the iframe is already tall is the pane height,
       unless this is a live read of the frame on screen. */
    if (measured.style.height !== FIT_COLLAPSE && !liveRead) {
      return false;
    }
    if (height <= 2) {
      collapsedTries += 1;
      const cssWidth = fitCssWidth(width, lastCw, lastRw, host.clientWidth, ancestorZoom(host));
      const wide = cssWidth > host.clientWidth + 1;
      fitting = true;
      try {
        measured.style.height = "100%";
        measured.style.width = wide ? `${Math.ceil(cssWidth)}px` : "100%";
        frameScroll(measured, "auto");
        seenW = host.clientWidth;
        seenH = host.clientHeight;
      } finally {
        fitting = false;
      }
      if (collapsedTries < FIT_COLLAPSE_LIMIT) {
        scheduleMeasure();
        return false;
      }
      /* A copy that cannot be read leaves the message on screen. */
      if (probe) {
        dropProbe();
        zoomSwap = false;
        return false;
      }
      fitReady = true;
      reveal(frame);
      noteHost();
      centerHost(false);
      settleCover();
      return true;
    }
    collapsedTries = 0;
    /* The frame on screen was painted at the old zoom. The hidden copy was
       created after the zoom changed, so it becomes the one on screen. */
    if (zoomSwap && probe) {
      const next = probe;
      const freshZoom = next.style.width === "100%" || next.style.width === "";
      fitReady = true;
      fitting = true;
      try {
        applyBox(next, height, width, host, freshZoom);
        frameScroll(next, "no");
        seenW = host.clientWidth;
        seenH = host.clientHeight;
      } finally {
        fitting = false;
      }
      next.removeEventListener("load", onProbeLoad);
      next.addEventListener("load", onLoad);
      probe = null;
      zoomSwap = false;
      frame = next;
      reveal(next, true);
      askSeal();
      noteHost();
      centerHost(true);
      return true;
    }
    const target = probe ? frame : measured;
    const fresh = measured.style.width === "100%" || measured.style.width === "";
    /* Set before the box change. A resize during that change must not ask
       again until this report is the one on screen. */
    fitReady = true;
    liveRead = false;
    fitting = true;
    try {
      applyBox(target, height, width, host, fresh);
      frameScroll(target, "no");
      seenW = host.clientWidth;
      seenH = host.clientHeight;
    } finally {
      fitting = false;
    }
    if (probe) {
      dropProbe();
    } else {
      reveal(frame);
    }
    askSeal();
    noteHost();
    centerHost(false);
    settleCover();
    fitSizeCache.set(fitCacheKey(pageUrl, host.clientWidth, ancestorZoom(host)), {
      height,
      width,
      cw: lastCw,
      rw: lastRw,
    });
    return true;
  }

  function armSkipRestore() {
    skipRestore = true;
    if (skipTimer) {
      clearTimeout(skipTimer);
    }
    skipTimer = setTimeout(() => {
      skipRestore = false;
      skipTimer = 0;
    }, 400);
  }

  /* The oversized letter is not measured. The listener still takes a # click
     and Ctrl+wheel. It does not start the fit timer. */
  function armNav() {
    clearFitWatch();
    const generation = fitGen;
    const onMessage = (event) => onFitMessage(event, generation);
    window.addEventListener("message", onMessage);
    fitListener = onMessage;
  }

  function onFitMessage(event, generation) {
    if (generation !== fitGen || (mode !== "fit" && mode !== "src" && mode !== "url")) {
      return;
    }
    if (!frame || !frame.isConnected) {
      stopFit();
      return;
    }
    const viaProbe = probe && event.source === probe.contentWindow;
    const viaFrame = event.source === frame.contentWindow;
    if ((!viaProbe && !viaFrame) || event.origin !== "null") {
      return;
    }
    const data = event.data;
    if (!data || typeof data !== "object" || Array.isArray(data) || data.pav !== "fit") {
      return;
    }
    if (data.kind === "hover") {
      if (typeof onHover === "function") {
        onHover(typeof data.href === "string" ? data.href : "");
      }
      return;
    }
    if (data.kind === "again") {
      if (!fitMode()) {
        return;
      }
      if (data.live === 1) {
        liveAgain = true;
      }
      if (coverHold) {
        heldAgain = true;
        return;
      }
      dropFitCache();
      scheduleMeasure();
      return;
    }
    if (data.kind === "size") {
      if (!fitMode()) {
        return;
      }
      /* The frame on screen is tall. Its late size is not a new read. */
      if (viaFrame && probe) {
        return;
      }
      const height = fitLength(data.h);
      const width = fitLength(data.w);
      lastCw = fitLength(data.cw);
      lastRw = fitLength(data.rw);
      if (lastCw < 0) {
        lastCw = 0;
      }
      if (lastRw < 0) {
        lastRw = 0;
      }
      if (height < 0 || width < 0 || data.n !== fitToken) {
        return;
      }
      /* A short read, or a read taken while the frame is tall, is not the
         message. Clearing the wait here left the previous message up. */
      const settled = applySize(height, width);
      if (settled) {
        disarmFitWait();
      }
      return;
    }
    if (data.kind === "anchor") {
      if (viaProbe) {
        return;
      }
      /* WebKit can still load after preventDefault. Skip that one restore.
         A measured frame, including a letter loaded from src, scrolls on the host. */
      armSkipRestore();
      if (!fitMode()) {
        return;
      }
      const top = fitLength(data.top);
      const host = frame.parentElement;
      if (top < 0 || !host) {
        return;
      }
      host.scrollTop = top;
      return;
    }
    if (data.kind !== "wheel" || viaProbe) {
      return;
    }
    const x = fitDelta(data.x);
    const y = fitDelta(data.y);
    if (x === null || y === null || (data.mode !== 0 && data.mode !== 1 && data.mode !== 2)) {
      return;
    }
    const ctrl = data.ctrl === 1 || data.ctrl === true;
    if (!ctrl && data.ctrl !== 0 && data.ctrl !== false) {
      return;
    }
    const host = frame.parentElement;
    if (!host) {
      return;
    }
    /* A WheelEvent built here does not keep ctrlKey, so a scrollable host
       treated Ctrl+wheel as a scroll. The shell listens for this event. */
    if (ctrl) {
      host.dispatchEvent(new CustomEvent("pav-zoom-wheel", {
        bubbles: true,
        cancelable: true,
        detail: { deltaX: x, deltaY: y, deltaMode: data.mode },
      }));
      return;
    }
    if (!fitMode()) {
      return;
    }
    if (wheelMode !== data.mode) {
      wheelDX = 0;
      wheelDY = 0;
    }
    wheelDX += x;
    wheelDY += y;
    wheelMode = data.mode;
    if (wheelRaf) {
      return;
    }
    const view = viewOfPane();
    const flush = () => {
      wheelRaf = 0;
      const dx = wheelDX;
      const dy = wheelDY;
      wheelDX = 0;
      wheelDY = 0;
      if (!frame || !frame.parentElement) {
        return;
      }
      frame.parentElement.scrollTop += dy;
      frame.parentElement.scrollLeft += dx;
    };
    if (typeof view.requestAnimationFrame === "function" && coverWaits(el.ownerDocument)) {
      wheelRaf = view.requestAnimationFrame(flush);
    } else {
      flush();
    }
  }

  function armFit(generation) {
    clearFitWatch();
    fitToken = 0;
    fitReady = false;
    const host = frame.parentElement;
    seenW = host ? host.clientWidth : -1;
    seenH = host ? host.clientHeight : -1;
    const onMessage = (event) => onFitMessage(event, generation);
    window.addEventListener("message", onMessage);
    fitListener = onMessage;
    fitTimer = setTimeout(() => {
      if (generation !== fitGen) {
        return;
      }
      if (!frame || !frame.isConnected) {
        stopFit();
        return;
      }
      giveUp();
    }, FIT_WAIT_MS);
    if (typeof ResizeObserver === "function" && host) {
      fitObserver = new ResizeObserver(() => {
        if (generation !== fitGen || fitting || !fitMode()) {
          return;
        }
        if (!frame || !frame.isConnected) {
          stopFit();
          return;
        }
        if (!fitReady) {
          return;
        }
        const w = host.clientWidth;
        /* Height moves when the horizontal bar appears. Width is the host
           resize that needs a fresh measure. */
        if (seenW >= 0 && Math.abs(w - seenW) <= 1) {
          return;
        }
        beginFreshMeasure();
      });
      fitObserver.observe(host);
    }
  }

  /* pending is 1 for the load this write expects. A later load is a
     navigation. Put the current message back. Do not fetch it again. */
  function onLoad(event) {
    if (!frame || event.currentTarget !== frame) {
      return;
    }
    if (skipRestore) {
      skipRestore = false;
      if (skipTimer) {
        clearTimeout(skipTimer);
        skipTimer = 0;
      }
      pending = 0;
      return;
    }
    const next = htmlPaneAfterLoad(pending);
    if (!next.restore) {
      pending = next.pending;
      if (viewMode()) {
        /* Ready already posted the view. A load post would lay the letter out again. */
        if (!fitReady) {
          postView();
        }
        return;
      }
      if (fitMode()) {
        if (!fitReady && applyCachedSize()) {
          return;
        }
        beginFreshMeasure();
      }
      return;
    }
    restoreCurrent();
  }

  function restoreCurrent() {
    if (mode === "src" && pageUrl) {
      pending = 1;
      const url = pageUrl;
      const keep = shownFrame && shownFrame.isConnected;
      mountFrame((next) => {
        next.setAttribute("sandbox", "allow-scripts");
        next.style.width = "100%";
        next.style.height = "100%";
        frameScroll(next, "auto");
        next.src = url;
      }, keep ? "measure" : undefined);
      armView(fitGen);
      return;
    }
    if (mode === "fit" && shown) {
      const width = frame && frame.style.width ? frame.style.width : "100%";
      const height = frame && frame.style.height ? frame.style.height : "100%";
      const hidden = frame && frame !== shownFrame;
      pending = 1;
      const doc = marked(shown);
      mountFrame((next) => {
        next.setAttribute("sandbox", "allow-scripts");
        next.style.width = width;
        next.style.height = height;
        if (hidden) {
          conceal(next);
        }
        next.srcdoc = doc;
      }, hidden ? "measure" : "show");
      armFit(fitGen);
      return;
    }
    if (mode === "url" && pageUrl) {
      pending = 1;
      const url = pageUrl;
      const scripted = url.includes("?s=");
      mountFrame((next) => {
        next.setAttribute("sandbox", scripted ? "allow-scripts" : "");
        next.src = url;
      });
      if (scripted) {
        armNav();
      }
      return;
    }
    pending = 1;
    const doc = marked(htmlPaneSrcdoc(html, options));
    mountFrame((next) => {
      next.setAttribute("sandbox", "");
      next.srcdoc = doc;
    });
  }

  function printUrl() {
    const shown = frame && frame.getAttribute("src") ? frame.getAttribute("src") : pageUrl;
    if (!shown || !String(shown).startsWith("pav-html:")) {
      return "";
    }
    if (shown.includes("print=1")) {
      return shown;
    }
    return shown.includes("?") ? `${shown}&print=1` : `${shown}?print=1`;
  }

  function paint(nextHtml, nextOptions) {
    stopFit();
    dismissCover();
    mode = "srcdoc";
    pageUrl = "";
    html = typeof nextHtml === "string" ? nextHtml : "";
    shown = "";
    options = nextOptions;
    pending = 1;
    /* A new iframe loads this document. The comment keeps a later write
       different, because the same srcdoc text does not load again. */
    const doc = marked(htmlPaneSrcdoc(html, options));
    mountFrame((next) => {
      next.setAttribute("sandbox", "");
      next.srcdoc = doc;
    });
  }

  function paintFitted(url, text, generation) {
    if (generation !== fitGen) {
      return;
    }
    const nonce = freshFitNonce();
    const fitted = nonce ? htmlPaneInjectFit(text, nonce) : "";
    if (!nonce || !fitted.includes(`script-src 'nonce-${nonce}'`) || !fitted.includes(`<script nonce="${nonce}"`)) {
      showOriginal(url);
      return;
    }
    mode = "fit";
    html = text;
    shown = fitted;
    pageUrl = url;
    options = undefined;
    pending = 1;
    mountFrame((next) => {
      next.setAttribute("sandbox", "allow-scripts");
      next.style.width = "100%";
      next.style.height = FIT_COLLAPSE;
      frameScroll(next, "auto");
      next.srcdoc = fitted;
    }, "measure");
    armFit(generation);
    /* srcdoc may have parsed before the load listener existed. Ask now, and
       the load asks again if this post landed before the script. */
    beginFreshMeasure();
  }

  function tryFit(url, generation) {
    startSrcFit(url, generation);
  }

  function startSrcFit(url, generation) {
    if (generation !== fitGen) {
      return;
    }
    const nonce = freshFitNonce();
    if (!fitNonceOk(nonce)) {
      showOriginal(url);
      return;
    }
    const shownUrl = `${url}${url.includes("?") ? "&" : "?"}s=${nonce}`;
    pending = 1;
    mode = "src";
    html = "";
    shown = "";
    pageUrl = shownUrl;
    fitReady = false;
    const keep = shownFrame && shownFrame.isConnected;
    mountFrame((next) => {
      next.setAttribute("sandbox", "allow-scripts");
      paintMailFrameZoom(next);
      frameScroll(next, "auto");
      next.src = shownUrl;
    }, keep ? "measure" : undefined);
    armView(generation);
  }

  function showOriginal(url) {
    const nonce = freshFitNonce();
    const scripted = fitNonceOk(nonce);
    const shownUrl = scripted ? `${url}${url.includes("?") ? "&" : "?"}s=${nonce}` : url;
    pending = 1;
    mode = "url";
    html = "";
    shown = "";
    pageUrl = shownUrl;
    mountFrame((next) => {
      next.setAttribute("sandbox", scripted ? "allow-scripts" : "");
      next.src = shownUrl;
    });
    if (scripted) {
      armNav();
    }
    noteHost();
    noteLetterReady();
  }

  function paintUrl(url, opts = {}) {
    stopFit();
    const generation = fitGen;
    mode = "url";
    html = "";
    shown = "";
    options = undefined;
    pageUrl = url;
    pending = 1;
    openBytes = typeof opts.htmlBytes === "number" && Number.isFinite(opts.htmlBytes) ? opts.htmlBytes : 0;
    /* A give-up already has the panel up. Do not fade Loading in again. */
    if (opts.skipFit) {
      showOriginal(url);
      return;
    }
    beginCover();
    tryFit(url, generation);
  }

  function repaintZoom() {
    if (viewMode()) {
      postView();
    }
  }

  return {
    show(nextHtml, nextOptions) {
      paint(nextHtml, nextOptions);
    },
    repaintZoom,
    postView,
    openUrl(url, opts) {
      if (typeof url !== "string" || !url.startsWith("pav-html:")) {
        return;
      }
      paintUrl(url, opts && typeof opts === "object" ? opts : {});
    },
    printUrl,
    prepare() {
      /* Drop the previous fit before the cover retires that frame. */
      stopFit();
      beginCover();
    },
    clear() {
      paint("", undefined);
    },
  };
}
