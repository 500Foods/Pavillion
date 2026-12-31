/* Collection settings: name, membership, query, and an Icon Wizard snippet. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconNode, resolveIcon } from "../common/icons/registry.js";

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function show(dialog) {
  if (typeof dialog.showModal === "function") {
    try {
      dialog.showModal();
      return;
    } catch {
      /* jsdom lands here. */
    }
  }
  dialog.setAttribute("open", "");
}

function paintPreview(host, html, doc) {
  host.replaceChildren();
  const snippet = textOf(html);
  if (snippet !== "") {
    const painted = paintIcon(snippet, doc);
    const node = painted.ok ? painted.fragment.firstElementChild : null;
    if (node) {
      host.append(node);
      return;
    }
  }
  const fallback = doc.createElement("i");
  fallback.className = "icon fa-solid fa-folder";
  fallback.setAttribute("aria-hidden", "true");
  host.append(fallback);
}

export async function openContactSettings(parent, api, id, options = {}) {
  const doc = parent.ownerDocument || globalThis.document;
  const folder = await api.contactsmart.get({ id });
  const booksReply = await api.addressbook.list();
  const books = Array.isArray(booksReply && booksReply.books) ? booksReply.books : [];
  const dialog = doc.createElement("dialog");
  dialog.className = "pav-dialog pav-smart-settings";
  const heading = doc.createElement("h2");
  heading.className = "pav-dialog-title";
  heading.textContent = "Collection settings";
  const nameLabel = doc.createElement("label");
  nameLabel.textContent = "Name";
  const name = doc.createElement("input");
  name.type = "text";
  name.value = textOf(folder.name);
  nameLabel.append(name);
  dialog.append(heading, nameLabel);

  const members = new Set(Array.isArray(folder.members) ? folder.members : []);
  if (folder.starter !== true) {
    const legend = doc.createElement("p");
    legend.textContent = "Address books";
    dialog.append(legend);
    for (const book of books) {
      const row = doc.createElement("label");
      const box = doc.createElement("input");
      box.type = "checkbox";
      box.checked = members.has(book.id);
      box.addEventListener("change", () => {
        if (box.checked) {
          members.add(book.id);
        } else {
          members.delete(book.id);
        }
      });
      const text = doc.createElement("span");
      text.textContent = textOf(book.name) || book.id;
      row.append(box, text);
      dialog.append(row);
    }
  }

  let queryValue = textOf(folder.query);
  if (queryValue !== "" || folder.starter !== true) {
    const queryLabel = doc.createElement("label");
    queryLabel.textContent = "Query";
    const query = doc.createElement("input");
    query.type = "text";
    query.value = queryValue;
    query.addEventListener("input", () => {
      queryValue = query.value;
    });
    queryLabel.append(query);
    dialog.append(queryLabel);
  }

  let iconHtml = textOf(folder.icon);
  if (folder.starter !== true) {
    const iconRow = doc.createElement("div");
    iconRow.className = "pav-smart-icon";
    const preview = doc.createElement("span");
    preview.className = "pav-smart-icon-preview";
    paintPreview(preview, iconHtml, doc);
    const pick = doc.createElement("button");
    pick.type = "button";
    pick.setAttribute("aria-label", "Icon");
    const mark = iconNode("ui.search.icon", { icons: appliedIcons(), documentRef: doc });
    if (mark) {
      pick.append(mark);
    }
    pick.addEventListener("click", () => {
      if (typeof options.openIconWizard !== "function") {
        return;
      }
      const defaultHtml = resolveIcon("mail.role.folder", { icons: appliedIcons() }).html;
      void options.openIconWizard(parent, {
        title: "Collection icon",
        section: "Contacts",
        current: iconHtml || defaultHtml,
        defaultHtml,
        maxBytes: 4096,
        libraries: typeof options.iconLibraries === "function" ? options.iconLibraries() : [],
        recent: typeof options.iconRecent === "function" ? options.iconRecent() : [],
        swatches: typeof options.swatches === "function" ? options.swatches() : [],
        confirm: options.iconConfirm,
        storeSvg: options.storeSvg,
        storePng: options.storePng,
        pickFile: options.pickFile,
      }).then((result) => {
        if (!result || typeof result.html !== "string") {
          return;
        }
        iconHtml = result.html;
        paintPreview(preview, iconHtml, doc);
      });
    });
    iconRow.append(preview, pick);
    dialog.append(iconRow);
  }

  const actions = doc.createElement("div");
  actions.className = "pav-dialog-actions";
  const cancel = doc.createElement("button");
  cancel.type = "button";
  cancel.textContent = "Cancel";
  const save = doc.createElement("button");
  save.type = "button";
  save.textContent = "Save";
  actions.append(cancel, save);
  dialog.append(actions);
  parent.append(dialog);
  show(dialog);

  return new Promise((resolve) => {
    const finish = (ok) => {
      dialog.remove();
      resolve(ok);
    };
    cancel.addEventListener("click", () => finish(false));
    save.addEventListener("click", () => {
      const patch = { id, name: name.value.trim() };
      if (folder.starter !== true) {
        patch.members = [...members];
        patch.icon = iconHtml === "" ? null : iconHtml;
        patch.query = queryValue.trim() === "" ? null : queryValue.trim();
      }
      void api.contactsmart.set(patch).then(() => finish(true)).catch((err) => {
        if (typeof options.onError === "function") {
          options.onError(err instanceof Error ? err.message : String(err ?? ""));
        }
      });
    });
  });
}
