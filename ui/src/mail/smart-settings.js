/* Smart folder settings (N-6a). Name, badge, query, icon, and a Tabulator of
   mailboxes grouped by account. Outside data is textContent. The window uses
   the app theme. */

import { paintIcon } from "../common/iconsan.js";
import { appliedIcons, iconNode, resolveIcon } from "../common/icons/registry.js";
import { createTable } from "../common/table.js";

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
      const names = new Map();
      for (const account of (accounts && accounts.accounts) || []) {
        if (account && typeof account.id === "string") {
          names.set(account.id, textOf(account.name) || account.id);
        }
      }
      const checked = new Set(Array.isArray(folder.members) ? folder.members : []);
      const rows = [];
      for (const node of (boxes && boxes.nodes) || []) {
        if (!node || node.kind !== "mailbox" || typeof node.id !== "string") {
          continue;
        }
        const accountId = typeof node.parentId === "string" ? node.parentId.split("/")[0] : "";
        let walk = node.parentId;
        const byId = new Map(((boxes && boxes.nodes) || []).map((item) => [item.id, item]));
        while (typeof walk === "string" && walk !== "") {
          const parent = byId.get(walk);
          if (!parent) {
            break;
          }
          if (parent.kind === "account") {
            break;
          }
          walk = parent.parentId;
        }
        const owner = typeof walk === "string" && walk !== "" ? walk : accountId;
        rows.push({
          id: node.id,
          name: textOf(node.label) || node.id,
          account: names.get(owner) || owner || "Account",
          on: checked.has(node.id),
        });
      }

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

      const tableHost = doc.createElement("div");
      tableHost.className = "pav-smart-table";
      dialog.append(tableHost);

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

      let table = null;
      try {
        table = await createTable(tableHost, {
          id: "smart",
          rowId: "id",
          groupBy: "account",
          columns: [
            {
              title: "",
              field: "on",
              width: 36,
              headerSort: false,
              formatter(cell) {
                const box = doc.createElement("input");
                box.type = "checkbox";
                box.checked = cell.getValue() === true;
                box.setAttribute("aria-label", "Include folder");
                box.addEventListener("click", (event) => event.stopPropagation());
                box.addEventListener("change", () => {
                  const data = cell.getRow().getData();
                  data.on = box.checked;
                });
                return box;
              },
            },
            {
              title: "Folder",
              field: "name",
              widthGrow: 1,
              headerSort: false,
              formatter(cell) {
                const span = doc.createElement("span");
                span.textContent = textOf(cell.getValue());
                return span;
              },
            },
          ],
          data: rows,
        });
      } catch {
        table = null;
      }

      let settled = false;
      function finish(value) {
        if (settled) {
          return;
        }
        settled = true;
        if (table && typeof table.destroy === "function") {
          table.destroy();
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

      cancel.addEventListener("click", () => finish(false));
      dialog.addEventListener("cancel", (event) => {
        event.preventDefault();
        finish(false);
      });
      form.addEventListener("submit", (event) => {
        event.preventDefault();
        const name = nameInput.value.trim();
        if (name === "") {
          return;
        }
        const members = rows.filter((row) => row.on).map((row) => row.id);
        const args = {
          id: folderId,
          name,
          badge: badge.value,
          members,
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
