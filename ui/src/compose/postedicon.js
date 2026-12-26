/* Posted composer icons are HTML snippets. Parse them as HTML so an SVG
   without xmlns still lands in the SVG namespace. An XML parse leaves that
   SVG in no namespace, and the toolbar glyph does not draw. */

const ASSET_SRC = /^pav-asset:\/\/[0-9a-f]{64}$/;
const SYSTEM_SRC = "pav-system://mark";

export function nodeFromPostedIcon(html, documentRef = globalThis.document) {
  if (typeof html !== "string" || html === "" || !documentRef) {
    return null;
  }
  const parsed = new DOMParser().parseFromString(html, "text/html");
  const node = parsed.body && parsed.body.firstElementChild;
  if (!node) {
    return null;
  }
  const tag = (node.localName || "").toLowerCase();
  if (tag !== "i" && tag !== "svg" && tag !== "img") {
    return null;
  }
  if (tag === "img") {
    const src = node.getAttribute("src") || "";
    if (!ASSET_SRC.test(src) && src !== SYSTEM_SRC) {
      return null;
    }
  }
  return documentRef.importNode(node, true);
}
