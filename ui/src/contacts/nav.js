/* Contacts nav: smart collections, then accounts and their address books. */

import { iconClass } from "../common/icons/registry.js";
import { createTreeController } from "../tree/tree.js";

const FOLDER_ICON = iconClass("mail.role.folder");
const SEARCH_ICON = iconClass("ui.search.glass");
const BOOK_ICON = iconClass("tree.addressbook");

function parentKey(node) {
  if (!node || node.parentId === null || node.parentId === undefined || node.parentId === "") {
    return null;
  }
  return node.parentId;
}

function decorateSmart(node) {
  const next = { ...node };
  next.parentId = parentKey(next);
  next.hasChildren = Boolean(next.hasChildren);
  next.kind = "smart";
  next.label = typeof next.label === "string" ? next.label : next.id;
  next.unread = typeof next.total === "number" ? next.total : 0;
  delete next.total;
  const html = typeof next.icon === "string" && next.icon.startsWith("<") ? next.icon : "";
  next.iconHtml = html;
  if (html !== "") {
    next.iconKey = "";
    next.icon = "";
  } else if (typeof next.query === "string" && next.query !== "") {
    next.icon = SEARCH_ICON;
    next.iconKey = "ui.search.glass";
  } else {
    next.icon = FOLDER_ICON;
    next.iconKey = "mail.role.folder";
  }
  return next;
}

export function createContactsNav(api, container, options = {}) {
  const tree = createTreeController(container, {
    id: options.id || "contacts",
    label: options.label || "Contacts",
    nodes: [],
    state: options.state || {},
    regions: options.regions || ["leading", "label", "count", "hover"],
    onPersist: options.onPersist || null,
  });

  let stopped = false;
  let armed = options.defer !== true;
  if (armed) {
    void reload();
  }
  let generation = 0;
  const stops = [];
  let readySettled = false;
  let resolveReady = () => {};
  const ready = new Promise((resolve) => {
    resolveReady = resolve;
  });

  function settleReady() {
    if (readySettled) {
      return;
    }
    readySettled = true;
    resolveReady();
  }

  async function reload() {
    if (stopped || !armed) {
      return;
    }
    const mine = ++generation;
    try {
      const [smart, accounts, books, cards] = await Promise.all([
        api.contactsmart.list(),
        api.account.list(),
        api.addressbook.list(),
        api.contact.list({ offset: 0, limit: 10000 }),
      ]);
      if (stopped || mine !== generation) {
        return;
      }
      const nodes = [];
      const collections = Array.isArray(smart && smart.nodes) ? smart.nodes : [];
      for (const node of collections) {
        nodes.push(decorateSmart(node));
      }
      const accountRows = Array.isArray(accounts && accounts.accounts) ? accounts.accounts : [];
      const bookRows = Array.isArray(books && books.books) ? books.books : [];
      const cardRows = Array.isArray(cards && cards.contacts) ? cards.contacts : [];
      const accountCounts = new Map();
      const bookCounts = new Map();
      for (const card of cardRows) {
        if (!card || typeof card.accountId !== "string" || card.accountId === "") {
          continue;
        }
        accountCounts.set(card.accountId, (accountCounts.get(card.accountId) || 0) + 1);
        const raId = typeof card.raId === "string" ? card.raId : "";
        const bookIds = Array.isArray(card.bookIds) ? card.bookIds : [];
        for (const bookId of bookIds) {
          if (typeof bookId !== "string" || bookId === "") {
            continue;
          }
          const key = bookId.includes("/") || raId === "" ? bookId : `${raId}/${bookId}`;
          bookCounts.set(key, (bookCounts.get(key) || 0) + 1);
        }
      }
      let firstAccount = true;
      for (const account of accountRows) {
        if (!account || typeof account.id !== "string") {
          continue;
        }
        const kids = bookRows.filter((book) => book && book.accountId === account.id);
        const name = typeof account.name === "string" && account.name !== "" ? account.name : account.id;
        const number = typeof account.number === "string" ? account.number : "";
        const iconHtml = typeof account.icon === "string" ? account.icon : "";
        const swatch = typeof account.color === "string" ? account.color : "";
        nodes.push({
          id: `acct:${account.id}`,
          parentId: null,
          kind: "account",
          label: number !== "" ? `${number} ${name}` : name,
          order: 1000 + nodes.length,
          hasChildren: kids.length > 0,
          icon: "",
          iconKey: "",
          iconHtml,
          iconOnSwatch: true,
          swatch,
          unread: accountCounts.get(account.id) || 0,
          accountId: account.id,
          marks: Array.isArray(account.marks) ? account.marks : [],
          ruleBefore: firstAccount && collections.length > 0,
        });
        firstAccount = false;
        kids.forEach((book, index) => {
          nodes.push({
            id: book.id,
            parentId: `acct:${account.id}`,
            kind: "addressbook",
            label: typeof book.name === "string" ? book.name : book.id,
            order: index,
            hasChildren: false,
            icon: BOOK_ICON,
            iconKey: "tree.addressbook",
            unread: bookCounts.get(book.id) || 0,
            marks: Array.isArray(book.marks) ? book.marks : [],
            accountId: account.id,
            raId: book.raId,
          });
        });
      }
      tree.setNodes(nodes);
      if (!tree.viewState.selected && nodes.length > 0) {
        const first = nodes.find((node) => node.parentId === null);
        if (first) {
          tree.select(first.id);
        }
      }
    } catch (err) {
      if (typeof options.onError === "function") {
        options.onError(err instanceof Error ? err.message : String(err ?? ""));
      }
    } finally {
      settleReady();
    }
  }

  if (typeof api.on === "function") {
    stops.push(api.on("contacts.changed", () => {
      if (armed) {
        void reload();
      }
    }));
    stops.push(api.on("accounts.changed", () => {
      if (armed) {
        void reload();
      }
    }));
  }

  return {
    tree,
    reload,
    start() {
      if (!armed) {
        armed = true;
        void reload();
      }
      return ready;
    },
    ready,
    selected() {
      const id = tree.viewState.selected;
      return id ? tree.getNode(id) : null;
    },
    stop() {
      stopped = true;
      generation += 1;
      settleReady();
      while (stops.length > 0) {
        const stop = stops.pop();
        stop();
      }
      tree.destroy();
    },
  };
}
