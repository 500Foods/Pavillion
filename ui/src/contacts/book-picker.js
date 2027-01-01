/* Move destination. Every account and its address books.
   Outside data is textContent. The window uses the app theme. */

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

function shownRows(tree) {
  return [...tree.container.querySelectorAll('[role="treeitem"]')].filter((row) => !row.closest(".tree-group-collapsed"));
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

export function bookPickerNodes(accounts, books, blockedId) {
  const nodes = [];
  const rows = Array.isArray(accounts && accounts.accounts) ? accounts.accounts : Array.isArray(accounts) ? accounts : [];
  const bookRows = Array.isArray(books && books.books) ? books.books : Array.isArray(books) ? books : [];
  for (const account of rows) {
    if (!account || typeof account.id !== "string") {
      continue;
    }
    const kids = bookRows.filter((book) => book && book.accountId === account.id);
    const name = typeof account.name === "string" && account.name !== "" ? account.name : account.id;
    nodes.push({
      id: `acct:${account.id}`,
      parentId: null,
      kind: "account",
      label: name,
      hasChildren: kids.length > 0,
      icon: "",
      iconKey: "",
      iconHtml: typeof account.icon === "string" ? account.icon : "",
      iconOnSwatch: true,
      swatch: typeof account.color === "string" ? account.color : "",
      disabled: true,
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
        disabled: blockedId !== "" && book.id === blockedId,
      });
    });
  }
  return nodes;
}

export function onlyBookId(row) {
  const ids = Array.isArray(row && row.bookIds) ? row.bookIds.filter((item) => typeof item === "string" && item !== "") : [];
  if (ids.length !== 1) {
    return "";
  }
  if (ids[0].includes("/")) {
    return ids[0];
  }
  return typeof row.raId === "string" && row.raId !== "" ? `${row.raId}/${ids[0]}` : ids[0];
}

export function openBookPicker(options = {}) {
  const doc = options.document || globalThis.document;
  const root = options.root || doc.querySelector(".pav-root") || doc.body;
  const title = textOf(options.title) || "Move";
  const nodes = bookPickerNodes(options.accounts, options.books, textOf(options.blockedId));
  return new Promise((resolve) => {
    const dialog = doc.createElement("dialog");
    dialog.className = "pav-dialog pav-folder-picker pav-book-picker";
    const heading = doc.createElement("h2");
    heading.className = "pav-dialog-title";
    heading.id = "pav-book-picker-title";
    heading.textContent = title;
    dialog.append(heading);
    dialog.setAttribute("aria-labelledby", heading.id);

    const host = doc.createElement("div");
    host.className = "pav-folder-picker-tree";
    dialog.append(host);

    const form = doc.createElement("form");
    form.className = "pav-dialog-actions";
    const cancel = doc.createElement("button");
    cancel.type = "button";
    cancel.className = "pav-dialog-cancel";
    cancel.textContent = "Cancel";
    const ok = doc.createElement("button");
    ok.type = "submit";
    ok.className = "pav-dialog-ok";
    ok.textContent = "Move";
    ok.disabled = true;
    form.append(cancel, ok);
    dialog.append(form);
    root.append(dialog);

    let tree = null;
    let settled = false;

    function selectedNode() {
      if (!tree) {
        return null;
      }
      const id = tree.viewState.selected;
      return typeof id === "string" && id !== "" ? tree.getNode(id) : null;
    }

    function choosable(node) {
      return Boolean(node && node.kind === "addressbook" && node.disabled !== true);
    }

    function syncMove() {
      ok.disabled = !choosable(selectedNode());
    }

    function finish(id) {
      if (settled) {
        return;
      }
      settled = true;
      dialog.removeEventListener("cancel", onCancel);
      dialog.removeEventListener("keydown", onKey);
      if (tree) {
        tree.destroy();
        tree = null;
      }
      try {
        if (typeof dialog.close === "function") {
          dialog.close();
        }
      } catch {
        dialog.removeAttribute("open");
      }
      dialog.remove();
      resolve(id);
    }

    function onCancel(event) {
      event.preventDefault();
      finish(null);
    }

    function moveBy(delta) {
      const rows = shownRows(tree);
      if (rows.length === 0) {
        return;
      }
      const current = tree.viewState.selected;
      let index = rows.findIndex((row) => row.dataset.nodeId === current);
      if (index < 0) {
        index = delta > 0 ? -1 : 0;
      }
      const next = rows[index + delta];
      if (!next || !next.dataset.nodeId) {
        return;
      }
      tree.select(next.dataset.nodeId);
      next.focus();
    }

    function onKey(event) {
      if (event.key === "Escape") {
        event.preventDefault();
        finish(null);
        return;
      }
      if (event.key === "ArrowDown") {
        event.preventDefault();
        moveBy(1);
        return;
      }
      if (event.key === "ArrowUp") {
        event.preventDefault();
        moveBy(-1);
        return;
      }
      if (event.key !== "Enter") {
        return;
      }
      const target = event.target;
      if (target instanceof Element && (target.classList.contains("pav-dialog-cancel") || target.classList.contains("pav-dialog-ok"))) {
        return;
      }
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    }

    function onClick(event) {
      const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
      if (!button || !tree || !tree.container.contains(button)) {
        return;
      }
      const nodeId = button.dataset.nodeId;
      if (!nodeId) {
        return;
      }
      if (event.detail > 1) {
        const node = tree.getNode(nodeId);
        if (choosable(node)) {
          event.preventDefault();
          finish(nodeId);
        }
        return;
      }
      if (onDisclosure(button, event)) {
        tree.toggleExpand(nodeId);
        return;
      }
      tree.select(nodeId);
      button.focus();
    }

    tree = createTreeController(host, {
      id: "book-picker",
      label: title,
      nodes,
      state: { expanded: nodes.filter((node) => node.kind === "account").map((node) => node.id) },
      regions: ["leading", "label"],
    });
    tree.onSelect(() => {
      syncMove();
    });
    syncMove();

    host.addEventListener("click", onClick);
    dialog.addEventListener("cancel", onCancel);
    dialog.addEventListener("keydown", onKey);
    cancel.addEventListener("click", () => finish(null));
    ok.addEventListener("click", (event) => {
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    });
    form.addEventListener("submit", (event) => {
      event.preventDefault();
      const node = selectedNode();
      if (choosable(node)) {
        finish(node.id);
      }
    });
    show(dialog);
    cancel.focus();
  });
}
