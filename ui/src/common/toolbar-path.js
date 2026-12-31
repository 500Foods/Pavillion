/* List toolbar path: icon and name, `>` between parts. An account bit
   draws its icon on the account color. A missing custom icon uses the
   shipped default. Labels are textContent. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { paintIcon } from "./iconsan.js";
import { accountSwatch } from "../settings/account-icon.js";

const HEX_COLOR = /^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/;

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function partOf(part) {
  if (typeof part === "string") {
    return { label: part };
  }
  return part && typeof part === "object" ? part : { label: "" };
}

function paintPartIcon(host, part, doc) {
  if (part.iconOnSwatch === true) {
    const color = typeof part.swatch === "string" && HEX_COLOR.test(part.swatch) ? part.swatch : "";
    host.append(accountSwatch({
      icon: textOf(part.iconHtml),
      color,
    }, doc));
    return;
  }
  const html = textOf(part.iconHtml);
  if (html !== "") {
    const painted = paintIcon(html, doc);
    const node = painted.ok ? painted.fragment.firstElementChild : null;
    if (node) {
      node.classList.add("icon", "fa-fw");
      node.setAttribute("aria-hidden", "true");
      node.draggable = false;
      host.append(node);
      return;
    }
  }
  const key = textOf(part.iconKey);
  if (key !== "") {
    const icon = iconNode(key, { icons: appliedIcons(), documentRef: doc });
    if (icon) {
      icon.setAttribute("aria-hidden", "true");
      icon.draggable = false;
      host.append(icon);
    }
  }
}

export function paintToolbarPath(path, parts, documentRef = globalThis.document) {
  path.replaceChildren();
  const list = Array.isArray(parts) ? parts : [];
  list.forEach((raw, index) => {
    const part = partOf(raw);
    if (index > 0) {
      const sep = documentRef.createElement("span");
      sep.className = "mail-toolbar-path-sep";
      sep.textContent = ">";
      path.append(sep);
    }
    const bit = documentRef.createElement("span");
    bit.className = "mail-toolbar-path-bit";
    paintPartIcon(bit, part, documentRef);
    const label = documentRef.createElement("span");
    label.className = "mail-toolbar-path-label";
    label.textContent = textOf(part.label);
    bit.append(label);
    path.append(bit);
  });
}
