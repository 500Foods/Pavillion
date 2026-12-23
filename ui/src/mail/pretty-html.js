/* Pretty-print stored HTML for the Source tab. The stored file is not rewritten. */

const VOID = new Set([
  "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr",
]);
const RAW = new Set(["pre", "script", "style", "textarea"]);

function tagName(token) {
  const match = /^<\/?([A-Za-z][\w:-]*)/.exec(token);
  return match ? match[1].toLowerCase() : "";
}

export function prettyHtml(html) {
  const src = typeof html === "string" ? html : "";
  if (src === "") {
    return "";
  }
  const tokens = src.match(/<!--[\s\S]*?-->|<!DOCTYPE[^>]*>|<\/?[A-Za-z][^>]*>|[^<]+/gi) || [src];
  const lines = [];
  let indent = 0;
  let raw = "";
  const pad = () => "  ".repeat(Math.max(0, indent));

  for (const token of tokens) {
    if (raw !== "") {
      if (new RegExp(`^</${raw}\\b`, "i").test(token)) {
        if (lines.length > 0 && !lines[lines.length - 1].endsWith("\n")) {
          lines[lines.length - 1] += token;
        } else {
          lines.push(pad() + token);
        }
        raw = "";
        indent = Math.max(0, indent - 1);
        continue;
      }
      if (lines.length === 0) {
        lines.push(token);
      } else {
        lines[lines.length - 1] += token;
      }
      continue;
    }
    if (/^<\//.test(token)) {
      indent = Math.max(0, indent - 1);
      lines.push(pad() + token);
      continue;
    }
    if (/^</.test(token)) {
      const name = tagName(token);
      const self = /\/>$/.test(token) || VOID.has(name) || /^<!/.test(token);
      lines.push(pad() + token);
      if (!self && RAW.has(name)) {
        raw = name;
        indent += 1;
      } else if (!self) {
        indent += 1;
      }
      continue;
    }
    const text = token.replace(/\s+/g, " ").trim();
    if (text !== "") {
      lines.push(pad() + text);
    }
  }
  return lines.join("\n");
}
