/* Collection settings: name, badge, membership, query, and an Icon Wizard snippet.
   The membership tree is accounts and address books. A check on a book includes it.
   The row is a button, so the check is a span. Outside data is textContent.
   The window uses the app theme. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconNode, resolveIcon } from "../common/icons/registry.js";
import { createTreeController } from "../tree/tree.js";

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

function bookNodes(accounts, books) {
  const nodes = [];
  const rows = Array.isArray(accounts && accounts.accounts) ? accounts.accounts : [];
  const bookRows = Array.isArray(books && books.books) ? books.books : [];
  for (const account of rows) {
    if (!account || typeof account.id !== "string") {
      continue;
    }
    const kids = bookRows.filter((book) => book && book.accountId === account.id);
    const name = typeof account.name === "string" && account.name !== "" ? account.name : account.id;
    const iconHtml = typeof account.icon === "string" ? account.icon : "";
    nodes.push({
      id: `acct:${account.id}`,
      parentId: null,
      kind: "account",
      label: name,
      hasChildren: kids.length > 0,
      icon: "",
      iconKey: "",
      iconHtml,
      iconOnSwatch: true,
      swatch: typeof account.color === "string" ? account.color : "",
    });
    kids.forEach((book, index) => {
      nodes.push({
        id: book.id,
        parentId: `acct:${account.id}`,
        kind: "addressbook",
        label: typeof book.name === "string" ? book.name : book.id,
        order: index,
        hasChildren: false,
        iconKey: "tree.addressbook",
      });
    });
  }
  return nodes;
}

function onDisclosure(row, event) {
  const disclosure = row.querySelector(".tree-row-disclosure");
  if (!disclosure) {
    return false;
  }
  const box = disclosure.getBoundingClientRect();
  return box.width > 0 && box.height > 0
    && event.clientX >= box.left && event.clientX <= box.right
    && event.clientY >= box.top && event.clientY <= box.bottom;
}

export async function openContactSettings(parent, api, id, options = {}) {
  const doc = parent.ownerDocument || globalThis.document;
  const host = parent.closest(".pav-root") || parent;
  const folder = await api.contactsmart.get({ id });
  const [booksReply, accountsReply] = await Promise.all([
    api.addressbook.list(),
    api.account.list(),
  ]);
  const nodes = bookNodes(accountsReply, booksReply);
  const checked = new Set(Array.isArray(folder.members) ? folder.members : []);
  const dialog = doc.createElement("dialog");
  dialog.className = "pav-dialog pav-smart-dialog";
  const heading = doc.createElement("h2");
  heading.className = "pav-dialog-title";
  heading.textContent = "Collection settings";
  dialog.append(heading);

  const nameLabel = doc.createElement("label");
  nameLabel.className = "pav-smart-label";
  nameLabel.textContent = "Name";
  const name = doc.createElement("input");
  name.type = "text";
  name.className = "pav-dialog-input";
  name.value = textOf(folder.name);
  name.setAttribute("aria-label", "Name");
  dialog.append(nameLabel, name);

  const badgeLabel = doc.createElement("label");
  badgeLabel.className = "pav-smart-label";
  badgeLabel.textContent = "Badge";
  const badge = doc.createElement("select");
  badge.className = "pav-dialog-input pav-dialog-choice";
  badge.setAttribute("aria-label", "Badge");
  const badgeOption = doc.createElement("option");
  badgeOption.value = "total";
  badgeOption.textContent = "Total";
  badgeOption.selected = true;
  badge.append(badgeOption);
  dialog.append(badgeLabel, badge);

  let queryValue = textOf(folder.query);
  let queryInput = null;
  if (queryValue !== "") {
    const queryLabel = doc.createElement("label");
    queryLabel.className = "pav-smart-label";
    queryLabel.textContent = "Query";
    queryInput = doc.createElement("input");
    queryInput.type = "text";
    queryInput.className = "pav-dialog-input";
    queryInput.value = queryValue;
    queryInput.setAttribute("aria-label", "Query");
    queryInput.addEventListener("input", () => {
      queryValue = queryInput.value;
    });
    dialog.append(queryLabel, queryInput);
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
    pick.dataset.pavTip = "Icon";
    const mark = iconNode("ui.search.icon", { icons: appliedIcons(), documentRef: doc });
    if (mark) {
      pick.append(mark);
    }
    pick.addEventListener("click", () => {
      if (typeof options.openIconWizard !== "function") {
        return;
      }
      const defaultHtml = resolveIcon("mail.role.folder", { icons: appliedIcons() }).html;
      void options.openIconWizard(host, {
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
        iconHtml = result.html === defaultHtml ? "" : result.html;
        paintPreview(preview, iconHtml, doc);
      });
    });
    iconRow.append(preview, pick);
    dialog.append(iconRow);
  }

  const booksLabel = doc.createElement("p");
  booksLabel.className = "pav-smart-label";
  booksLabel.textContent = "Address books";
  const treeHost = doc.createElement("div");
  treeHost.className = "pav-smart-tree";
  dialog.append(booksLabel, treeHost);

  const actions = doc.createElement("form");
  actions.className = "pav-dialog-actions";
  const cancel = doc.createElement("button");
  cancel.type = "button";
  cancel.className = "pav-dialog-cancel";
  cancel.textContent = "Cancel";
  const save = doc.createElement("button");
  save.type = "submit";
  save.className = "pav-dialog-ok";
  save.textContent = "Save";
  actions.append(cancel, save);
  dialog.append(actions);
  host.append(dialog);

  let tree = null;

  function paintChecks() {
    const scope = treeHost.querySelector('[role="tree"]');
    if (!scope) {
      return;
    }
    for (const row of scope.querySelectorAll('[role="treeitem"]')) {
      const trailing = row.querySelector("[data-region='trailing']");
      if (!trailing) {
        continue;
      }
      if (row.dataset.nodeKind !== "addressbook") {
        trailing.replaceChildren();
        row.removeAttribute("aria-checked");
        continue;
      }
      let mark = trailing.querySelector(".pav-smart-check");
      if (!mark) {
        mark = doc.createElement("span");
        mark.className = "pav-smart-check";
        mark.setAttribute("aria-hidden", "true");
        trailing.replaceChildren(mark);
      }
      const on = checked.has(row.dataset.nodeId || "");
      mark.classList.toggle("is-on", on);
      row.setAttribute("aria-checked", on ? "true" : "false");
    }
  }

  tree = createTreeController(treeHost, {
    id: "contact-settings",
    label: "Address books",
    nodes,
    state: { expanded: nodes.filter((node) => node.kind === "account").map((node) => node.id) },
    regions: ["leading", "label", "trailing"],
    onRender() {
      paintChecks();
    },
  });
  paintChecks();
  show(dialog);

  return new Promise((resolve) => {
    let settled = false;
    const finish = (ok) => {
      if (settled) {
        return;
      }
      settled = true;
      tree.destroy();
      try {
        if (typeof dialog.close === "function") {
          dialog.close();
        }
      } catch {
        dialog.removeAttribute("open");
      }
      dialog.remove();
      resolve(ok);
    };
    function onClick(event) {
      const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
      if (!button || !treeHost.contains(button)) {
        return;
      }
      const nodeId = button.dataset.nodeId;
      if (!nodeId) {
        return;
      }
      if (onDisclosure(button, event)) {
        tree.toggleExpand(nodeId);
        return;
      }
      tree.select(nodeId);
      if (button.dataset.nodeKind === "account") {
        tree.toggleExpand(nodeId);
        return;
      }
      if (button.dataset.nodeKind !== "addressbook") {
        return;
      }
      if (checked.has(nodeId)) {
        checked.delete(nodeId);
      } else {
        checked.add(nodeId);
      }
      paintChecks();
    }
    cancel.addEventListener("click", () => finish(false));
    dialog.addEventListener("cancel", (event) => {
      event.preventDefault();
      finish(false);
    });
    treeHost.addEventListener("click", onClick);
    actions.addEventListener("submit", (event) => {
      event.preventDefault();
      const patch = { id, name: name.value.trim(), badge: badge.value, members: [...checked] };
      if (folder.starter !== true) {
        patch.icon = iconHtml === "" ? null : iconHtml;
      }
      if (queryInput) {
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
