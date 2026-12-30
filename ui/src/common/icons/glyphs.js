/* Settings → Icons converts each glyph once. Cells clone that node, so the
   kit does not run i2svg again as the virtual window moves. */

import { paintIcon } from "../iconsan.js";

export const CHECK_GLYPH = '<i class="fa-solid fa-check"></i>';

const cache = new Map();
let chain = Promise.resolve();

function fontAwesomeOf(doc) {
  const view = doc && doc.defaultView;
  const fa = view && view.FontAwesome;
  return fa && fa.dom && typeof fa.dom.i2svg === "function" ? fa : null;
}

export function hasGlyphKit(doc) {
  return fontAwesomeOf(doc) !== null;
}

function prepare(html, doc) {
  const painted = paintIcon(html, doc);
  const node = painted.ok && painted.fragment.firstElementChild
    ? painted.fragment.firstElementChild
    : null;
  if (!node) {
    return null;
  }
  node.classList.add("icon", "fa-fw");
  node.setAttribute("aria-hidden", "true");
  return node;
}

/* Drop one snippet, or every snippet when html is omitted. */
export function dropGlyphs(html) {
  if (html === undefined) {
    cache.clear();
    return;
  }
  if (typeof html === "string" && html !== "") {
    cache.delete(html);
  }
}

export function glyphClone(html, doc) {
  const hit = typeof html === "string" ? cache.get(html) : null;
  if (!hit) {
    return null;
  }
  const clone = hit.cloneNode(true);
  clone.draggable = false;
  return clone;
}

function remember(html, node) {
  if (!html || !node || cache.has(html)) {
    return;
  }
  node.draggable = false;
  cache.set(html, node);
}

function fillNow(list, doc) {
  for (const html of list) {
    if (cache.has(html)) {
      continue;
    }
    const node = prepare(html, doc);
    if (node) {
      remember(html, node);
    }
  }
}

async function convert(list, doc, fa) {
  const pending = list.filter((html) => !cache.has(html));
  if (!pending.length) {
    return;
  }
  const hold = doc.createElement("div");
  hold.setAttribute("aria-hidden", "true");
  hold.style.cssText = "position:absolute;left:-9999px;width:0;height:0;overflow:hidden";
  const backups = [];
  for (const html of pending) {
    const node = prepare(html, doc);
    if (!node) {
      continue;
    }
    backups.push({ html, node: node.cloneNode(true) });
    hold.append(node);
  }
  if (!backups.length) {
    return;
  }
  const parent = doc.body || doc.documentElement;
  if (!parent) {
    for (const item of backups) {
      remember(item.html, item.node);
    }
    return;
  }
  parent.append(hold);
  try {
    await fa.dom.i2svg({ node: hold });
  } catch {
    /* Keep the unconverted node when the kit swap fails. */
  }
  const children = [...hold.children];
  hold.remove();
  if (children.length === backups.length) {
    for (let i = 0; i < children.length; i += 1) {
      children[i].remove();
      remember(backups[i].html, children[i]);
    }
    return;
  }
  for (const item of backups) {
    remember(item.html, item.node);
  }
}

/* Resolve when every snippet is cached. With no kit this finishes before
   the caller continues. With a kit, one i2svg covers the new snippets. */
export function warmGlyphs(snippets, doc) {
  const list = [];
  for (const html of snippets || []) {
    if (typeof html === "string" && html !== "" && !cache.has(html) && !list.includes(html)) {
      list.push(html);
    }
  }
  if (!list.length || !doc) {
    return Promise.resolve();
  }
  const fa = fontAwesomeOf(doc);
  if (!fa) {
    fillNow(list, doc);
    return Promise.resolve();
  }
  const job = chain.then(() => convert(list, doc, fa));
  chain = job.then(() => {}, () => {});
  return job;
}
