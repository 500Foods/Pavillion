/* Smart folder settings (N-6a). Name, badge, query, icon, and the same
   account-and-folder tree as Move. A check on a mailbox includes it.
   The row is a button, so the check is a span. Outside data is textContent.
   The window uses the app theme. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconNode, resolveIcon } from "../common/icons/registry.js";
import { createTreeController } from "../tree/tree.js";
import { destinationNodes, expandIds } from "./folder-picker.js";

function textOf(value) {
  return typeof value === "string" ? value : "";
}

function show(dialog) {
  if (typeof dialog.showModal === "function") {
    try {
      dialog.showModal();
      return;
    } catch {
      /* jsdom lands here. The open attribute still displays it. */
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

/* Accounts are open. A checked folder also opens the folders above it. */
function openIds(nodes, memberIds) {
  const ids = new Set(expandIds(nodes, ""));
  for (const id of memberIds) {
    for (const ancestor of expandIds(nodes, id)) {
      ids.add(ancestor);
    }
  }
  return [...ids];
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

export function openSmartSettings(api, folderId, options = {}) {
  const doc = options.document || globalThis.document;
  const root = options.root || doc.querySelector(".pav-root") || doc.body;
  return new Promise((resolve) => {
    void (async () => {
      let folder;
      let boxes;
      let accounts;
      try {
        folder = await api.smartfolder.get({ id: folderId });
        boxes = await api.mailbox.list();
        accounts = await api.account.list();
      } catch {
        resolve(false);
        return;
      }
      const checked = new Set(Array.isArray(folder.members) ? folder.members : []);
      const nodes = destinationNodes((boxes && boxes.nodes) || [], {
        mode: "tree",
        accounts: (accounts && accounts.accounts) || [],
      });

      const dialog = doc.createElement("dialog");
      dialog.className = "pav-dialog pav-smart-dialog";
      const heading = doc.createElement("h2");
      heading.className = "pav-dialog-title";
      heading.textContent = "Smart folder";
      dialog.append(heading);

      const nameLabel = doc.createElement("label");
      nameLabel.className = "pav-smart-label";
      nameLabel.textContent = "Name";
      const nameInput = doc.createElement("input");
      nameInput.type = "text";
      nameInput.className = "pav-dialog-input";
      nameInput.value = textOf(folder.name);
      nameInput.setAttribute("aria-label", "Name");
      dialog.append(nameLabel, nameInput);

      const badgeLabel = doc.createElement("label");
      badgeLabel.className = "pav-smart-label";
      badgeLabel.textContent = "Badge";
      const badge = doc.createElement("select");
      badge.className = "pav-dialog-input pav-dialog-choice";
      badge.setAttribute("aria-label", "Badge");
      for (const [id, label] of [["unread", "Unread"], ["total", "Total"], ["size", "Size"]]) {
        const option = doc.createElement("option");
        option.value = id;
        option.textContent = label;
        if (folder.badge === id) {
          option.selected = true;
        }
        badge.append(option);
      }
      dialog.append(badgeLabel, badge);

      let queryInput = null;
      if (typeof folder.query === "string" && folder.query !== "") {
        const queryLabel = doc.createElement("label");
        queryLabel.className = "pav-smart-label";
        queryLabel.textContent = "Query";
        queryInput = doc.createElement("input");
        queryInput.type = "text";
        queryInput.className = "pav-dialog-input";
        queryInput.value = folder.query;
        queryInput.setAttribute("aria-label", "Query");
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
          void options.openIconWizard(root, {
            title: "Smart folder icon",
            section: "Mail",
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

      const treeHost = doc.createElement("div");
      treeHost.className = "pav-smart-tree";
      dialog.append(treeHost);

      const form = doc.createElement("form");
      form.className = "pav-dialog-actions";
      const cancel = doc.createElement("button");
      cancel.type = "button";
      cancel.className = "pav-dialog-cancel";
      cancel.textContent = "Cancel";
      const ok = doc.createElement("button");
      ok.type = "submit";
      ok.className = "pav-dialog-ok";
      ok.textContent = "Save";
      form.append(cancel, ok);
      dialog.append(form);
      root.append(dialog);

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
          if (row.dataset.nodeKind !== "mailbox") {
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

      function syncTab() {
        if (!tree) {
          return;
        }
        const selected = tree.viewState.selected;
        for (const row of tree.container.querySelectorAll('[role="treeitem"]')) {
          row.tabIndex = row.dataset.nodeId === selected ? 0 : -1;
        }
      }

      tree = createTreeController(treeHost, {
        id: "smart-folders",
        label: "Folders",
        nodes,
        state: { expanded: openIds(nodes, checked) },
        regions: ["leading", "label", "trailing"],
        onRender() {
          paintChecks();
          syncTab();
        },
      });
      paintChecks();
      syncTab();

      let settled = false;
      function finish(value) {
        if (settled) {
          return;
        }
        settled = true;
        dialog.removeEventListener("cancel", onCancel);
        dialog.removeEventListener("keydown", onKey);
        treeHost.removeEventListener("click", onClick);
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
        resolve(value);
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
        const target = event.target;
        if (!(target instanceof Element) || !target.closest('[role="treeitem"]') || !tree) {
          return;
        }
        if (event.key === "ArrowDown" || event.key === "ArrowUp") {
          event.preventDefault();
          moveBy(event.key === "ArrowDown" ? 1 : -1);
          return;
        }
        if (event.key !== "ArrowRight" && event.key !== "ArrowLeft") {
          return;
        }
        const id = tree.viewState.selected;
        if (!id) {
          return;
        }
        event.preventDefault();
        const node = tree.getNode(id);
        if (event.key === "ArrowRight") {
          if (node && node.hasChildren && !tree.isExpanded(id)) {
            tree.expand(id);
          } else if (node && node.hasChildren) {
            const child = tree.model.children(id)[0];
            if (child) {
              tree.select(child.id);
              const row = tree.getRow(child.id);
              if (row) {
                row.focus();
              }
            }
          }
          return;
        }
        if (node && node.hasChildren && tree.isExpanded(id)) {
          tree.collapse(id);
          return;
        }
        const parentId = node && node.parentId;
        if (parentId) {
          tree.select(parentId);
          const row = tree.getRow(parentId);
          if (row) {
            row.focus();
          }
        }
      }

      function onClick(event) {
        const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
        if (!button || !tree || !treeHost.contains(button)) {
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
        button.focus();
        if (button.dataset.nodeKind !== "mailbox") {
          return;
        }
        if (checked.has(nodeId)) {
          checked.delete(nodeId);
        } else {
          checked.add(nodeId);
        }
        paintChecks();
      }

      function onCancel(event) {
        event.preventDefault();
        finish(false);
      }

      function memberIds() {
        const members = [];
        for (const node of (boxes && boxes.nodes) || []) {
          if (!node || node.kind !== "mailbox" || typeof node.id !== "string") {
            continue;
          }
          if (checked.has(node.id)) {
            members.push(node.id);
          }
        }
        return members;
      }

      cancel.addEventListener("click", () => finish(false));
      treeHost.addEventListener("click", onClick);
      dialog.addEventListener("cancel", onCancel);
      dialog.addEventListener("keydown", onKey);
      tree.onSelect(() => syncTab());
      form.addEventListener("submit", (event) => {
        event.preventDefault();
        const name = nameInput.value.trim();
        if (name === "") {
          return;
        }
        const args = {
          id: folderId,
          name,
          badge: badge.value,
          members: memberIds(),
        };
        if (queryInput) {
          const query = queryInput.value.trim();
          if (query === "") {
            return;
          }
          args.query = query;
        }
        if (folder.starter !== true) {
          args.icon = iconHtml === "" ? null : iconHtml;
        }
        void api.smartfolder.set(args).then(() => finish(true)).catch(() => finish(false));
      });
      show(dialog);
      nameInput.focus();
    })();
  });
}
