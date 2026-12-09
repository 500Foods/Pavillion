/* Build script and link elements from validated library URLs. Never parse HTML. */
import { fontAwesomeUrlFromKit, libraryUrlError } from "../iconhosts.js";

const libraryLoads = new WeakMap();

/* Resolves "load" or "error". A node that already finished resolves at once.
   The listener is attached before the node is inserted, so a cached load
   cannot finish first. */
function trackLibrary(node) {
  const state = node.dataset && node.dataset.pavLibraryState;
  if (state === "load" || state === "error") {
    return Promise.resolve(state);
  }
  const pending = libraryLoads.get(node);
  if (pending) {
    return pending;
  }
  const promise = new Promise((resolve) => {
    const finish = (next) => {
      if (node.dataset) {
        node.dataset.pavLibraryState = next;
        if (next === "error") {
          node.dataset.pavLibraryError = "load";
        }
      }
      resolve(next);
    };
    node.addEventListener("load", () => finish("load"), { once: true });
    node.addEventListener("error", () => finish("error"), { once: true });
  });
  libraryLoads.set(node, promise);
  return promise;
}

/* Resolves when every enabled library has loaded or failed. A caller that
   does not await still inserts the same elements. */
export function loadIconLibraries(list, documentRef = globalThis.document) {
  const head = documentRef && (documentRef.head || documentRef);
  const waits = [];
  if (!head || typeof head.appendChild !== "function") {
    return Promise.resolve(waits);
  }
  for (const entry of list || []) {
    if (!entry || entry.enabled !== true) {
      continue;
    }
    if (libraryUrlError(entry.type, entry.url)) {
      continue;
    }
    const selector = `[data-pav-library="${entry.id}"]`;
    if (entry.type === "script") {
      const existing = head.querySelector(`script${selector}`);
      if (existing && existing.src === entry.url) {
        waits.push(trackLibrary(existing));
        continue;
      }
      if (existing) {
        existing.remove();
      }
      const script = documentRef.createElement("script");
      script.src = entry.url;
      script.dataset.pavLibrary = entry.id;
      script.crossOrigin = "anonymous";
      /* The bundle's default replacement waits on requestAnimationFrame.
         The splash covers the webview, and a covered view may not be given
         a frame, so the completion class would never be set. sync runs the
         swap in the turn that finds the icons. The attribute is on this
         loader tag: the injected bundle reads script[data-mutate-approach]. */
      if (entry.url.includes("kit.fontawesome.com")) {
        script.setAttribute("data-auto-replace-svg", "svg");
        script.setAttribute("data-mutate-approach", "sync");
      }
      waits.push(trackLibrary(script));
      head.appendChild(script);
      continue;
    }
    const existing = head.querySelector(`link${selector}`);
    if (existing && existing.href === entry.url) {
      waits.push(trackLibrary(existing));
      continue;
    }
    if (existing) {
      existing.remove();
    }
    const link = documentRef.createElement("link");
    link.rel = "stylesheet";
    link.href = entry.url;
    link.dataset.pavLibrary = entry.id;
    waits.push(trackLibrary(link));
    head.appendChild(link);
  }
  return Promise.all(waits);
}

export function librariesFromKit(kit, defaults) {
  const list = (defaults || []).map((entry) => ({ ...entry }));
  if (list[0]) {
    list[0].url = fontAwesomeUrlFromKit(kit);
  }
  return list;
}

function isFontAwesomeRow(entry) {
  if (!entry) {
    return false;
  }
  if (entry.group === "fontawesome" || entry.id === "fontawesome") {
    return true;
  }
  return typeof entry.url === "string" && entry.url.includes("kit.fontawesome.com");
}

/* A file theme names a kit id. That id updates an already-enabled Font Awesome
   row. It does not turn a row on, and it does not replace the saved list. */
export function librariesWithThemeKit(list, kit) {
  if (!Array.isArray(list)) {
    return list;
  }
  const url = fontAwesomeUrlFromKit(kit);
  let changed = false;
  const next = list.map((entry) => {
    if (!isFontAwesomeRow(entry) || entry.enabled !== true || entry.url === url) {
      return entry;
    }
    changed = true;
    return { ...entry, url };
  });
  return changed ? next : list;
}
