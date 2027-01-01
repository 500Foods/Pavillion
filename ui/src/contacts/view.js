/* Contacts home: nav, list, letter bar, pane, search, and strips. */

import { createSearch, mountSearchOnBar } from "../common/search.js";
import { clampSavedSearches, paintSavedSearchOptions, promptSavedName, putSavedSearch } from "../common/saved-searches.js";
import { createFilterStrip, wrapFilterCaret } from "../common/filter-strip.js";
import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { bindRowMenu } from "../common/radial-menu.js";
import { marksOf } from "../common/marks.js";
import { moduleToolbar, mountBar, placeBarTitle } from "../common/module-bar.js";
import { paintToolbarPath } from "../common/toolbar-path.js";
import { createContactsNav } from "./nav.js";
import { createContactsList } from "./list.js";
import { createContactsPane } from "./pane.js";
import { openContactSettings } from "./settings.js";
import { onlyBookId, openBookPicker } from "./book-picker.js";

function textOf(value) {
  return typeof value === "string" ? value.trim() : "";
}

export function createContactsView(api, root, options = {}) {
  const navHost = root.querySelector("#contacts-tree");
  const listHost = root.querySelector("#contacts-list");
  const paneHost = root.querySelector("#contacts-detail");
  const letters = root.querySelector("#letters-main");
  const toolbarHost = root.querySelector("#contacts-workspace-toolbar");
  const listFooter = root.querySelector("#contacts-list-footer");
  const navStripHost = root.querySelector("#contacts-tree-filter-panel");
  const listStripHost = root.querySelector("#contacts-filter-panel");
  const navToggle = root.querySelector("#contacts-tree-filter-toggle");
  const dialogs = options.dialogs;
  let nav = null;
  let list = null;
  let pane = null;
  let search = null;
  let navStrip = null;
  let listStrip = null;
  let pathEl = null;
  let viewKey = "cs:all";
  let saved = clampSavedSearches(options.saved);
  let started = false;
  const stops = [];

  function onError(message) {
    if (typeof options.onError === "function") {
      options.onError(message);
    }
  }

  async function prompt(spec) {
    if (dialogs && typeof dialogs.prompt === "function") {
      return dialogs.prompt(spec);
    }
    return "";
  }

  async function confirm(spec) {
    if (dialogs && typeof dialogs.confirm === "function") {
      return dialogs.confirm(spec);
    }
    return false;
  }

  function persistSaved(next) {
    saved = clampSavedSearches(next);
    if (typeof options.onSaved === "function") {
      options.onSaved(saved);
    }
    if (navStrip && typeof navStrip.setSaved === "function") {
      navStrip.setSaved(saved);
    }
    if (listStrip && typeof listStrip.setSaved === "function") {
      listStrip.setSaved(saved);
    }
  }

  function keyOf(node) {
    if (!node) {
      return "cs:all";
    }
    if (node.kind === "addressbook" || node.kind === "smart") {
      return typeof node.id === "string" && node.id !== "" ? node.id : "cs:all";
    }
    if (node.kind === "account") {
      const accountId = typeof node.accountId === "string" && node.accountId !== ""
        ? node.accountId
        : String(node.id || "").replace(/^acct:/, "");
      return accountId !== "" ? `acct:${accountId}` : "cs:all";
    }
    return "cs:all";
  }

  function domainOn(key) {
    const map = typeof options.domainMap === "function" ? options.domainMap() : {};
    return !!(map && map[key] === true);
  }

  function pathPart(node) {
    return {
      label: typeof node.label === "string" && node.label !== "" ? node.label : node.id,
      iconKey: typeof node.iconKey === "string" ? node.iconKey : "",
      iconHtml: typeof node.iconHtml === "string" ? node.iconHtml : "",
      iconOnSwatch: node.iconOnSwatch === true,
      swatch: typeof node.swatch === "string" ? node.swatch : "",
    };
  }

  function paintPath(node) {
    if (!pathEl) {
      return;
    }
    const parts = [];
    let current = node;
    while (current) {
      parts.unshift(pathPart(current));
      const parentId = typeof current.parentId === "string" ? current.parentId : "";
      current = parentId !== "" && nav && nav.tree ? nav.tree.getNode(parentId) : null;
    }
    if (parts.length === 0) {
      parts.push({ label: "Contacts", iconKey: "nav.contacts" });
    }
    paintToolbarPath(pathEl, parts, root.ownerDocument);
  }

  function openView(node) {
    if (!list || !node) {
      return Promise.resolve();
    }
    viewKey = keyOf(node);
    paintPath(node);
    const on = domainOn(viewKey);
    if (listStrip && typeof listStrip.setMode === "function") {
      listStrip.setMode(on ? "domain" : "");
    }
    if (typeof list.setDomain === "function") {
      list.setDomain(on);
    }
    if (node.kind === "addressbook") {
      return list.open({ bookId: node.id });
    }
    if (node.kind === "smart") {
      return list.open({ smartId: node.id });
    }
    if (node.kind === "account") {
      const accountId = typeof node.accountId === "string" && node.accountId !== ""
        ? node.accountId
        : String(node.id || "").replace(/^acct:/, "");
      return list.open({ accountId });
    }
    return list.open({ smartId: "cs:all" });
  }

  async function newSmart(parentId) {
    const name = textOf(await prompt({ title: "New smart collection", text: "Name", value: "" }));
    if (name === "") {
      return;
    }
    const args = { name };
    if (typeof parentId === "string" && parentId.startsWith("cs:")) {
      args.parentId = parentId;
    }
    try {
      await api.contactsmart.create(args);
      if (nav) {
        await nav.reload();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function newSearch(parentId) {
    const name = textOf(await prompt({ title: "New search collection", text: "Name", value: "" }));
    if (name === "") {
      return;
    }
    const query = textOf(await prompt({ title: "New search collection", text: "Query", value: "" }));
    if (query === "") {
      return;
    }
    const args = { name, query };
    if (typeof parentId === "string" && parentId.startsWith("cs:")) {
      args.parentId = parentId;
    }
    try {
      await api.contactsmart.create(args);
      if (nav) {
        await nav.reload();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function newBook(accountId) {
    let chosen = typeof accountId === "string" ? accountId : "";
    if (chosen === "") {
      try {
        const reply = await api.account.list();
        const accounts = Array.isArray(reply && reply.accounts) ? reply.accounts : [];
        if (accounts.length === 1) {
          chosen = accounts[0].id;
        } else if (accounts.length > 1 && dialogs && typeof dialogs.choose === "function") {
          chosen = await dialogs.choose({
            title: "New address book",
            text: "Account",
            items: accounts.map((account) => ({ id: account.id, label: account.name || account.id })),
          });
        } else if (accounts.length > 0) {
          chosen = accounts[0].id;
        }
      } catch (err) {
        onError(err instanceof Error ? err.message : String(err ?? ""));
        return;
      }
    }
    if (typeof chosen !== "string" || chosen === "") {
      return;
    }
    const name = textOf(await prompt({ title: "New address book", text: "Name", value: "" }));
    if (name === "") {
      return;
    }
    try {
      await api.addressbook.create({ name, accountId: chosen });
      if (nav) {
        await nav.reload();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function renameSelected() {
    const node = nav && nav.selected();
    if (!node) {
      return;
    }
    const name = textOf(await prompt({ title: "Rename", text: "Name", value: node.label || "" }));
    if (name === "") {
      return;
    }
    try {
      if (node.kind === "smart") {
        await api.contactsmart.rename({ id: node.id, name });
      } else if (node.kind === "addressbook") {
        await api.addressbook.rename({ id: node.id, name });
      }
      if (nav) {
        await nav.reload();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function deleteSelected() {
    const node = nav && nav.selected();
    if (!node || (node.kind !== "smart" && node.kind !== "addressbook")) {
      return;
    }
    const ok = await confirm({
      title: "Delete",
      text: node.kind === "smart" ? "Delete this collection?" : "Delete this address book?",
      okLabel: "Delete",
      danger: true,
    });
    if (!ok) {
      return;
    }
    try {
      if (node.kind === "smart") {
        await api.contactsmart.delete({ id: node.id });
      } else {
        await api.addressbook.delete({ id: node.id });
      }
      if (nav) {
        await nav.reload();
      }
      if (list) {
        await list.open({ smartId: "cs:all" });
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function settingsSelected() {
    const node = nav && nav.selected();
    if (!node || node.kind !== "smart") {
      return;
    }
    try {
      const savedOk = await openContactSettings(root, api, node.id, options);
      if (savedOk && nav) {
        await nav.reload();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  function navActions(data) {
    const kind = data && data.kind;
    const smart = kind === "smart";
    const book = kind === "addressbook";
    const account = kind === "account";
    const accountId = account ? String(data.id || "").replace(/^acct:/, "") : textOf(data && data.accountId);
    return [
      { id: "new-smart", label: "New smart collection", icon: "mail.nav.newSmart", enabled: smart || !data, onClick: () => void newSmart(smart ? data.id : "") },
      { id: "new-book", label: "New address book", icon: "tree.addressbook", enabled: account || book || true, onClick: () => void newBook(accountId) },
      { id: "rename", label: "Rename", icon: "mail.tree.rename", enabled: smart || book, onClick: () => void renameSelected() },
      { id: "new-search", label: "New search collection", icon: "mail.nav.newSearch", enabled: smart || !data, onClick: () => void newSearch(smart ? data.id : "") },
      { id: "delete", label: "Delete", icon: "row.delete", enabled: smart || book, onClick: () => void deleteSelected() },
      { id: "settings", label: "Settings", icon: "mail.tree.settings", enabled: smart, onClick: () => void settingsSelected() },
    ];
  }

  async function composeTo(email, name) {
    if (typeof options.onCompose === "function") {
      await options.onCompose(email, name);
    }
  }

  async function copyText(value) {
    if (typeof value !== "string" || value === "") {
      return;
    }
    if (navigator.clipboard && typeof navigator.clipboard.writeText === "function") {
      try {
        await navigator.clipboard.writeText(value);
      } catch {
        /* The window can refuse clipboard access. */
      }
    }
  }

  async function pickBook() {
    const node = nav && typeof nav.selected === "function" ? nav.selected() : null;
    if (node && node.kind === "addressbook" && typeof node.id === "string" && node.id !== "") {
      return node.id;
    }
    try {
      let accountId = "";
      if (node && node.kind === "account") {
        accountId = String(node.accountId || node.id || "").replace(/^acct:/, "");
      } else if (node && typeof node.accountId === "string") {
        accountId = node.accountId;
      }
      if (accountId === "") {
        const listed = await api.account.list();
        const accounts = Array.isArray(listed && listed.accounts) ? listed.accounts : [];
        if (accounts.length === 1) {
          accountId = accounts[0].id;
        } else if (accounts.length > 1 && dialogs && typeof dialogs.choose === "function") {
          accountId = await dialogs.choose({
            title: "New contact",
            text: "Account",
            items: accounts.map((account) => ({ id: account.id, label: account.name || account.email || account.id })),
          });
        } else if (accounts.length > 0) {
          accountId = accounts[0].id;
        }
      }
      if (typeof accountId !== "string" || accountId === "") {
        return "";
      }
      const reply = await api.addressbook.list({ accountId });
      const books = Array.isArray(reply && reply.books) ? reply.books : [];
      if (books.length === 1) {
        return books[0].id;
      }
      if (books.length > 1 && dialogs && typeof dialogs.choose === "function") {
        return dialogs.choose({
          title: "New contact",
          text: "Address book",
          items: books.map((book) => ({ id: book.id, label: book.name || book.id })),
        });
      }
      if (books.length > 0) {
        return books[0].id;
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
    return "";
  }

  async function rememberOp(reply, label) {
    const history = typeof options.history === "function" ? options.history() : null;
    const opIds = Array.isArray(reply && reply.opIds)
      ? reply.opIds.filter((id) => Number.isInteger(id) && id > 0)
      : reply && Number.isInteger(reply.opId) && reply.opId > 0
        ? [reply.opId]
        : [];
    if (!history || typeof history.push !== "function" || opIds.length === 0) {
      return;
    }
    await history.push({
      kind: "mail",
      label,
      iconKey: "nav.contacts",
      target: "Contacts",
      bytes: new TextEncoder().encode(JSON.stringify({ opIds, command: "contact.save", args: {}, label })),
    });
  }

  async function newContact(seed) {
    const bookId = await pickBook();
    if (typeof bookId !== "string" || bookId === "") {
      return;
    }
    if (pane) {
      pane.startNew(bookId, seed || {});
    }
  }

  async function moveContact(row) {
    const id = row && typeof row.id === "string" ? row.id : "";
    if (id === "" || !api.contact || typeof api.contact.move !== "function") {
      return;
    }
    try {
      const [accounts, books] = await Promise.all([api.account.list(), api.addressbook.list()]);
      const bookId = await openBookPicker({
        title: "Move",
        accounts,
        books,
        blockedId: onlyBookId(row),
        root: root.closest(".pav-root") || root,
      });
      if (typeof bookId !== "string" || bookId === "") {
        return;
      }
      const reply = await api.contact.move({ id, bookId });
      await rememberOp(reply, "Move contact");
      if (list) {
        await list.refresh();
      }
      if (pane && reply && typeof reply.id === "string" && reply.id !== "") {
        await pane.open(reply.id);
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  async function deleteContact(row) {
    const fromRow = row && typeof row.id === "string" ? row.id : "";
    const id = fromRow || (pane && pane.currentId && pane.currentId()) || (list && list.selectedId && list.selectedId()) || "";
    if (id === "") {
      return;
    }
    const ok = await confirm({ title: "Delete this contact?", text: "The card is removed from the address book.", okLabel: "Delete", danger: true });
    if (!ok) {
      return;
    }
    try {
      const reply = await api.contact.delete({ id });
      await rememberOp(reply, "Delete contact");
      if (pane) {
        pane.clear();
      }
      if (list) {
        await list.refresh();
      }
    } catch (err) {
      onError(err instanceof Error ? err.message : String(err ?? ""));
    }
  }

  function bindHeader() {
    const newBtn = root.querySelector("#contacts-nav-new");
    const smartBtn = root.querySelector("#contacts-nav-new-smart");
    const bookBtn = root.querySelector("#contacts-nav-new-book");
    const searchBtn = root.querySelector("#contacts-nav-new-search");
    if (newBtn) {
      newBtn.disabled = false;
      newBtn.addEventListener("click", () => void newContact());
    }
    if (smartBtn) {
      smartBtn.addEventListener("click", () => void newSmart(""));
    }
    if (bookBtn) {
      bookBtn.addEventListener("click", () => void newBook(""));
    }
    if (searchBtn) {
      searchBtn.addEventListener("click", () => void newSearch(""));
    }
    if (navToggle && navStripHost) {
      navToggle.addEventListener("click", () => {
        const open = navToggle.getAttribute("aria-pressed") !== "true";
        navToggle.setAttribute("aria-pressed", open ? "true" : "false");
        navStripHost.setAttribute("aria-hidden", open ? "false" : "true");
      });
    }
  }

  function bindToolbar() {
    if (!toolbarHost) {
      return;
    }
    const bar = moduleToolbar({
      title: "Contacts",
      iconKey: "nav.contacts",
      label: "Contacts",
    }, root.ownerDocument);
    const title = bar.querySelector(".pav-module-title");
    pathEl = root.ownerDocument.createElement("span");
    pathEl.className = "mail-toolbar-path";
    pathEl.id = "contacts-toolbar-path";
    if (title) {
      title.replaceWith(pathEl);
    } else {
      bar.prepend(pathEl);
    }
    paintToolbarPath(pathEl, [{ label: "Contacts", iconKey: "nav.contacts" }], root.ownerDocument);
    const chevron = root.ownerDocument.createElement("button");
    chevron.type = "button";
    chevron.id = "contacts-list-filter-toggle";
    chevron.className = "pav-filter-chevron help-filter-chevron";
    chevron.setAttribute("aria-label", "Toggle filter panel");
    chevron.setAttribute("aria-pressed", "false");
    chevron.dataset.pavTip = "Toggle filter panel";
    chevron.dataset.pavTipSide = "left";
    const caretIcon = iconNode("ui.disclosure", { icons: appliedIcons(), documentRef: root.ownerDocument });
    if (caretIcon) {
      caretIcon.setAttribute("aria-hidden", "true");
      caretIcon.draggable = false;
    }
    wrapFilterCaret(chevron, caretIcon);
    bar.prepend(chevron);
    const separator = root.ownerDocument.createElement("div");
    separator.className = "help-filter-separator";
    separator.setAttribute("aria-hidden", "true");
    chevron.after(separator);
    const jump = root.ownerDocument.createElement("button");
    jump.type = "button";
    jump.className = "help-jump";
    jump.dataset.helpPage = "contacts";
    jump.dataset.helpSection = "list";
    jump.setAttribute("aria-label", "Help for Contacts");
    const jumpIcon = iconNode("nav.help", { icons: appliedIcons(), documentRef: root.ownerDocument });
    if (jumpIcon) {
      jumpIcon.setAttribute("aria-hidden", "true");
      jumpIcon.draggable = false;
      jump.append(jumpIcon);
    }
    bar.append(jump);
    mountBar(toolbarHost, bar);
    placeBarTitle(toolbarHost);
    search = createSearch({
      id: "contacts-query",
      label: "Search contacts",
      placeholder: "Search contacts",
      history: true,
      entries: options.history,
      live: true,
      debounce: 200,
      onHistory(rows) {
        if (typeof options.onHistory === "function") {
          options.onHistory(rows);
        }
      },
      onRun(value) {
        if (list) {
          void list.setQuery(value);
        }
        if (search && textOf(value) !== "") {
          search.remember(value);
        }
      },
      paintOptions(menu, close) {
        paintSavedSearchOptions(menu, close, {
          saved: () => saved,
          query: () => (search ? search.value() : ""),
          onSave: async () => {
            const query = search ? textOf(search.value()) : "";
            const name = await promptSavedName(prompt, query);
            if (name !== "") {
              persistSaved(putSavedSearch(saved, query, name));
            }
          },
          onPick(item) {
            if (search) {
              search.setValue(item.query);
            }
            if (list) {
              void list.setQuery(item.query);
            }
          },
        });
      },
    }, root.ownerDocument);
    mountSearchOnBar(toolbarHost, search);
    chevron.addEventListener("click", () => {
      const open = chevron.getAttribute("aria-pressed") !== "true";
      chevron.setAttribute("aria-pressed", open ? "true" : "false");
      if (listStripHost) {
        listStripHost.setAttribute("aria-hidden", open ? "false" : "true");
      }
    });
  }

  function bindStrips() {
    if (navStripHost) {
      navStrip = createFilterStrip(navStripHost, {
        tooltips: options.tooltips,
        tipSide: "right",
        savedSearches: () => saved,
        onSaved(item) {
          if (search) {
            search.setValue(item.query);
          }
          if (list) {
            void list.setQuery(item.query);
          }
        },
        onChange(pressed) {
          if (nav && nav.tree && typeof nav.tree.setMarkFilter === "function") {
            nav.tree.setMarkFilter(pressed);
          }
        },
        onExpand() {
          if (nav && nav.tree) {
            nav.tree.expandAll();
          }
        },
        onCollapse() {
          if (nav && nav.tree) {
            nav.tree.collapseAllReset();
          }
        },
        onAll() {
          if (search) {
            search.setValue("");
          }
          if (list) {
            void list.setQuery("");
          }
        },
      });
    }
    if (listStripHost) {
      listStrip = createFilterStrip(listStripHost, {
        tooltips: options.tooltips,
        savedSearches: () => saved,
        onSaved(item) {
          if (search) {
            search.setValue(item.query);
          }
          if (list) {
            void list.setQuery(item.query);
          }
        },
        onChange(pressed) {
          if (list) {
            list.setMarkFilter(pressed);
          }
        },
        onAll() {
          if (search) {
            search.setValue("");
          }
          if (list) {
            void list.clearBrowse();
          }
        },
        modes: [{ id: "domain", label: "Domain", icon: "mail.filter.domain" }],
        modesAfterMarks: true,
        toggleModes: true,
        mode: "",
        onMode(next) {
          const on = next === "domain";
          if (typeof options.saveDomain === "function") {
            options.saveDomain(viewKey, on);
          }
          if (list && typeof list.setDomain === "function") {
            list.setDomain(on);
          }
        },
        onExpand() {
          if (list && typeof list.expandGroups === "function") {
            list.expandGroups();
          }
        },
        onCollapse() {
          if (list && typeof list.collapseGroups === "function") {
            list.collapseGroups();
          }
        },
      });
    }
  }

  function start() {
    if (started) {
      return nav ? nav.start() : Promise.resolve();
    }
    started = true;
    bindHeader();
    bindToolbar();
    bindStrips();
    if (navHost) {
      nav = createContactsNav(api, navHost, {
        defer: true,
        state: options.treeState || {},
        onPersist: options.onPersist,
        onError,
      });
      nav.tree.onSelect((id) => {
        const node = nav.tree.getNode(id);
        void openView(node);
      });
      nav.tree.container.addEventListener("click", (event) => {
        const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
        if (!button || !nav.tree.container.contains(button)) {
          return;
        }
        const nodeId = button.dataset.nodeId;
        if (!nodeId) {
          return;
        }
        const disclosure = button.querySelector(".tree-row-disclosure");
        if (disclosure) {
          const box = disclosure.getBoundingClientRect();
          const onArrow = event.clientX >= box.left && event.clientX <= box.right
            && event.clientY >= box.top && event.clientY <= box.bottom;
          if (onArrow) {
            if (nav.tree.isExpanded(nodeId)) {
              nav.tree.collapse(nodeId);
            } else {
              nav.tree.expand(nodeId);
            }
            return;
          }
        }
        const node = nav.tree.getNode(nodeId);
        nav.tree.select(nodeId);
        if (node && node.kind === "account") {
          if (nav.tree.isExpanded(nodeId)) {
            nav.tree.collapse(nodeId);
          } else {
            nav.tree.expand(nodeId);
          }
        }
        if (typeof options.onRevealHome === "function") {
          options.onRevealHome();
        }
      });
      bindRowMenu(nav.tree.container, {
        rowData(row) {
          const node = nav.tree.getNode(row.dataset.nodeId || "");
          if (!node) {
            return null;
          }
          return { id: node.id, kind: node.kind, accountId: node.accountId, marks: marksOf(node) };
        },
        onSelect(row) {
          const nodeId = row.dataset.nodeId || "";
          if (nodeId) {
            nav.tree.select(nodeId);
          }
        },
        selectedRow() {
          const id = nav.tree.viewState.selected;
          return id ? nav.tree.getRow(id) : null;
        },
        onMark(data, name, on) {
          const kind = data.kind === "smart" ? "contactsmart" : data.kind === "addressbook" ? "addressbook" : "account";
          const id = data.kind === "account" ? String(data.id || "").replace(/^acct:/, "") : data.id;
          void api.mark.set({ kind, id, mark: name, on }).then(() => nav.reload()).catch((err) => {
            onError(err instanceof Error ? err.message : String(err ?? ""));
          });
        },
        actions(data) {
          return navActions(data);
        },
      });
    }
    pane = createContactsPane(api, paneHost, {
      onCompose: composeTo,
      onCopy: copyText,
      onError,
      onDraftChange: options.onDraftChange,
    });
    if (listHost) {
      list = createContactsList(api, listHost, {
        letters,
        footer: listFooter,
        menu: options.menu,
        onError,
        onCompose: composeTo,
        onCopy: copyText,
        onMove(row) {
          void moveContact(row);
        },
        onAdd() {
          void newContact();
        },
        onClone() {
          if (pane && typeof pane.cloneCard === "function") {
            void newContact(pane.cloneCard());
          }
        },
        onDelete(row) {
          void deleteContact(row);
        },
        onSelect(id) {
          if (pane) {
            void pane.open(id);
          }
        },
        tableHidden: options.tableHidden,
        saveTableHidden: options.saveTableHidden,
        tableOrder: options.tableOrder,
        saveTableOrder: options.saveTableOrder,
        tableSelected: options.tableSelected,
        saveTableSelected: options.saveTableSelected,
      });
    }
    return Promise.resolve(nav ? nav.start() : null).then(() => {
      const node = nav && nav.selected();
      return openView(node || { kind: "smart", id: "cs:all" });
    });
  }

  return {
    start,
    async openContact(id) {
      await start();
      if (typeof id !== "string" || id === "") {
        return;
      }
      if (list && typeof list.select === "function") {
        list.select(id);
      }
      if (pane) {
        await pane.open(id);
      }
    },
    draftState() {
      return pane && typeof pane.draftState === "function" ? pane.draftState() : { save: false, cancel: false, saveTip: "Save" };
    },
    async save() {
      if (!pane) {
        return;
      }
      try {
        const reply = await pane.save();
        await rememberOp(reply, "Save contact");
        if (list) {
          await list.refresh();
        }
      } catch (err) {
        onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    },
    cancel() {
      if (pane && typeof pane.cancel === "function") {
        pane.cancel();
      }
    },
    setZoom(width, font) {
      if (list && typeof list.setZoom === "function") {
        list.setZoom(width, font);
      }
    },
    refreshIcons() {
      if (nav && nav.tree && typeof nav.tree.render === "function") {
        nav.tree.render();
      }
      paintPath(nav && nav.selected ? nav.selected() : null);
    },
    stop() {
      while (stops.length > 0) {
        const stop = stops.pop();
        stop();
      }
      if (search && typeof search.stop === "function") {
        search.stop();
      }
      if (navStrip && typeof navStrip.stop === "function") {
        navStrip.stop();
      }
      if (listStrip && typeof listStrip.stop === "function") {
        listStrip.stop();
      }
      if (list) {
        list.stop();
      }
      if (pane) {
        pane.stop();
      }
      if (nav) {
        nav.stop();
      }
    },
  };
}
