import { defaultLibraries } from "../common/iconhosts.js";

function fail(code, message) {
  const error = new Error(message);
  error.code = code;
  error.retryable = false;
  return error;
}

function isObject(value) {
  return value !== null && typeof value === "object" && !Array.isArray(value);
}

const CAP_WORDS = ["mail", "submission", "contacts", "calendars", "sieve", "files", "websocket"];
const PREF_KEYS = [
  "timezone",
  "weekStart",
  "timeFormat",
  "theme",
  "density",
  "windowMaximized",
  "windowWidth",
  "windowHeight",
  "windowX",
  "windowY",
  "chrome",
  "logLevel",
  "cache",
  "mail",
  "sync",
  "defaultIdentity",
];

function defaultPrefs() {
  return {
    timezone: "America/Vancouver",
    weekStart: "monday",
    timeFormat: "24h",
    theme: "system",
    density: "comfortable",
    windowMaximized: false,
    windowWidth: 1200,
    windowHeight: 800,
    windowX: null,
    windowY: null,
    chrome: "system",
    logLevel: "info",
    cache: { bodiesMb: 2048, blobsMb: 4096, listRows: 10000, inlineMb: 2 },
    mail: {
      cssExtra: [],
      messageTheme: null,
      remoteImageMb: 10,
      remoteImageCount: 500,
      remoteImagesMb: 50,
      remoteImageSec: 8,
      remoteImagesSec: 20,
      readingWpm: 250,
      markReadMs: 1000,
      composeFormat: "html",
    },
    sync: { maxInFlightPerServer: 6, maxInFlightPerAccount: 2 },
    defaultIdentity: null,
  };
}

function takeSync(value, current) {
  if (!isObject(value)) {
    throw fail("bad_args", "sync must be an object");
  }
  const keys = Object.keys(value);
  if (keys.length === 0) {
    throw fail("bad_args", "sync is empty");
  }
  const base = {
    maxInFlightPerServer: current && Number.isInteger(current.maxInFlightPerServer) ? current.maxInFlightPerServer : 6,
    maxInFlightPerAccount: current && Number.isInteger(current.maxInFlightPerAccount) ? current.maxInFlightPerAccount : 2,
  };
  for (const key of keys) {
    if (key !== "maxInFlightPerServer" && key !== "maxInFlightPerAccount") {
      throw fail("bad_args", `unknown preference sync.${key}`);
    }
    const number = value[key];
    if (!Number.isInteger(number) || number < 1 || number > 32) {
      throw fail("bad_args", `${key} must be an integer from 1 to 32`);
    }
    base[key] = number;
  }
  if (base.maxInFlightPerAccount > base.maxInFlightPerServer) {
    base.maxInFlightPerAccount = base.maxInFlightPerServer;
  }
  return base;
}

const CSS_EXTRA_MAX = 32;
const CSS_EXTRA_NAME = /^[a-z][a-z0-9-]{0,39}$/;
const MAIL_LOAD = {
  remoteImageMb: { min: 1, max: 20, def: 10 },
  remoteImageCount: { min: 1, max: 1000, def: 500 },
  remoteImagesMb: { min: 1, max: 100, def: 50 },
  remoteImageSec: { min: 1, max: 16, def: 8 },
  remoteImagesSec: { min: 1, max: 40, def: 20 },
  readingWpm: { min: 50, max: 1000, def: 250 },
  markReadMs: { min: 0, max: 60000, def: 1000 },
};

function storedMailInt(current, key) {
  const spec = MAIL_LOAD[key];
  const value = current && current[key];
  return Number.isInteger(value) && value >= spec.min && value <= spec.max ? value : spec.def;
}

function takeMail(value, current) {
  if (!isObject(value)) {
    throw fail("bad_args", "mail must be an object");
  }
  const keys = Object.keys(value);
  if (keys.length === 0) {
    throw fail("bad_args", "mail is empty");
  }
  const next = {
    cssExtra: Array.isArray(current && current.cssExtra) ? current.cssExtra.slice() : [],
    messageTheme: current && (current.messageTheme === "light" || current.messageTheme === "dark")
      ? current.messageTheme
      : null,
    remoteImageMb: storedMailInt(current, "remoteImageMb"),
    remoteImageCount: storedMailInt(current, "remoteImageCount"),
    remoteImagesMb: storedMailInt(current, "remoteImagesMb"),
    remoteImageSec: storedMailInt(current, "remoteImageSec"),
    remoteImagesSec: storedMailInt(current, "remoteImagesSec"),
    readingWpm: storedMailInt(current, "readingWpm"),
    markReadMs: storedMailInt(current, "markReadMs"),
    composeFormat: current && current.composeFormat === "plain" ? "plain" : "html",
  };
  for (const key of keys) {
    if (key !== "cssExtra" && key !== "messageTheme" && key !== "composeFormat" &&
        !Object.prototype.hasOwnProperty.call(MAIL_LOAD, key)) {
      throw fail("bad_args", `unknown preference mail.${key}`);
    }
  }
  if (Object.prototype.hasOwnProperty.call(value, "cssExtra")) {
    const names = value.cssExtra;
    if (!Array.isArray(names)) {
      throw fail("bad_args", "cssExtra must be an array");
    }
    if (names.length > CSS_EXTRA_MAX) {
      throw fail("bad_args", "cssExtra has too many names");
    }
    for (const name of names) {
      if (typeof name !== "string") {
        throw fail("bad_args", "cssExtra names must be strings");
      }
      if (!CSS_EXTRA_NAME.test(name) || name === "position" || name === "behavior") {
        throw fail("bad_args", "cssExtra has a name outside the rule");
      }
    }
    next.cssExtra = names.slice();
  }
  if (Object.prototype.hasOwnProperty.call(value, "messageTheme")) {
    if (value.messageTheme !== "light" && value.messageTheme !== "dark") {
      throw fail("bad_args", "messageTheme must be light or dark");
    }
    next.messageTheme = value.messageTheme;
  }
  if (Object.prototype.hasOwnProperty.call(value, "composeFormat")) {
    if (value.composeFormat !== "html" && value.composeFormat !== "plain") {
      throw fail("bad_args", "composeFormat must be html or plain");
    }
    next.composeFormat = value.composeFormat;
  }
  for (const key of Object.keys(MAIL_LOAD)) {
    if (!Object.prototype.hasOwnProperty.call(value, key)) {
      continue;
    }
    const spec = MAIL_LOAD[key];
    const number = value[key];
    if (!Number.isInteger(number)) {
      throw fail("bad_args", `${key} must be an integer`);
    }
    if (number < spec.min || number > spec.max) {
      throw fail("bad_args", `${key} is out of range`);
    }
    next[key] = number;
  }
  return next;
}

function defaultUi() {
  return {
    nav: { width: 320 },
    zoom: { shell: 1 },
    fontawesome_kit: "4a6b47ce22",
    icons: {},
    iconsResetD9: true,
    iconLibraries: defaultLibraries(),
  };
}

/* Shell tests open these four mailboxes by id. A real profile has none of
   them; mailbox.list on the mock is this stand-in, and a scoped account id
   matches nothing here. */
const SAMPLE_MAILBOXES = [
  { id: "inbox", parentId: null, kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 3, total: 3, hasChildren: false, swatch: null, marks: [], subscribed: true },
  { id: "drafts", parentId: null, kind: "mailbox", label: "Drafts", role: "drafts", order: 1, unread: 0, total: 0, hasChildren: false, swatch: null, marks: [], subscribed: true },
  { id: "sent", parentId: null, kind: "mailbox", label: "Sent", role: "sent", order: 2, unread: 0, total: 0, hasChildren: false, swatch: null, marks: [], subscribed: true },
  { id: "archive", parentId: null, kind: "mailbox", label: "Archive", role: "archive", order: 3, unread: 12, total: 12, hasChildren: false, swatch: null, marks: [], subscribed: true },
  { id: "junk", parentId: null, kind: "mailbox", label: "Junk", role: "junk", order: 4, unread: 0, total: 0, hasChildren: false, swatch: null, marks: [], subscribed: true },
  { id: "trash", parentId: null, kind: "mailbox", label: "Trash", role: "trash", order: 5, unread: 0, total: 0, hasChildren: false, swatch: null, marks: [], subscribed: true },
];

/* In-memory stand-in for the real commands. emit() is for Vitest and the
   G-4 harness. It is not part of the transport the screens call. */
export function mockTransport() {
  const prefs = defaultPrefs();
  let ui = defaultUi();
  const helpMarks = new Map();
  const MARK_NAMES = ["heart", "star", "bookmark", "tag", "clock", "briefcase"];
  const listeners = new Set();
  const seen = [];
  const themeFiles = new Map();
  const themeFallback = "/pavillion";
  let themeFolder = "";
  let accounts = [];
  let nextNumber = 1;
  let accountTestState = "idle";
  const savedSecrets = new Map();
  /* log.db stand-in (H-4): every line ever logged, oldest first, each
     {seq, ts, level, subsystem, text, session}. The ring is the last 10,000. */
  let logHistory = [];
  let logCapMb = 10;
  const LOG_ROW_BYTES = 200;
  const exportFiles = new Map();
  let mockOp = 0;
  const mockContactMarks = new Map();
  const mockBookMarks = new Map();
  const mockSmartMarks = new Map();
  let mockSmartSeq = 1;
  const mockSmart = [
    { id: "cs:all", parentId: null, kind: "smart", label: "All Contacts", order: 0, total: 2, hasChildren: false, members: [], badge: "total", starter: true, icon: null, query: null, marks: [] },
    { id: "cs:recent-added", parentId: null, kind: "smart", label: "Recently added", order: 1, total: 2, hasChildren: false, members: [], badge: "total", starter: true, icon: null, query: null, marks: [] },
    { id: "cs:recent-modified", parentId: null, kind: "smart", label: "Recently modified", order: 2, total: 2, hasChildren: false, members: [], badge: "total", starter: true, icon: null, query: null, marks: [] },
    { id: "cs:trusted", parentId: null, kind: "smart", label: "Trusted Senders", order: 3, total: 0, hasChildren: false, members: [], badge: "total", starter: true, icon: null, query: null, marks: [] },
  ];
  const mockBooks = [];
  const mockContacts = [
    {
      id: "mock/a1/c1",
      raId: "mock/a1",
      accountId: "default",
      fullName: "Ada Lovelace",
      sortName: "Lovelace Ada",
      emails: ["ada@example.test"],
      bookIds: ["mock/a1/b1"],
      organization: "Analytical Engine",
      phone: "555-0100",
      allowRemote: false,
      created: Date.now(),
      updated: Date.now(),
      marks: [],
      card: {
        name: { full: "Ada Lovelace" },
        emails: { e1: { address: "ada@example.test" } },
        phones: { p1: { number: "555-0100" } },
        organizations: { o1: { name: "Analytical Engine" } },
        notes: { n1: { note: "First programmer." } },
      },
    },
    {
      id: "mock/a1/c2",
      raId: "mock/a1",
      accountId: "default",
      fullName: "Alan Turing",
      sortName: "Turing Alan",
      emails: ["alan@example.test"],
      bookIds: ["mock/a1/b1"],
      organization: "NPL",
      phone: "555-0101",
      allowRemote: false,
      created: Date.now(),
      updated: Date.now(),
      marks: [],
      card: {
        name: { full: "Alan Turing" },
        emails: { e1: { address: "alan@example.test" } },
        phones: { p1: { number: "555-0101" } },
        organizations: { o1: { name: "NPL" } },
      },
    },
  ];
  const mockDrafts = new Map();
  const mockSignatures = new Map();
  const mockSigDefaults = [];

  async function call(cmd, args) {
    const input = args ?? {};
    seen.push({ cmd, args: input });
    if (!isObject(input)) {
      throw fail("bad_args", "arguments are not an object");
    }
    if (cmd === "system.status") {
      return {
        profileName: "Default",
        profileId: "default",
        state: "ready",
        error: "",
        debug: false,
        selftest: false,
      };
    }
    if (cmd === "system.version") {
      return {
        apiVersion: 3,
        version: "0.74.1",
        releaseDate: "2026-12-21",
        os: "linux",
        arch: "x86_64",
      };
    }
    if (cmd === "cache.usage") {
      if (input.measure !== undefined && typeof input.measure !== "boolean") {
        throw fail("bad_args", "measure is not a boolean");
      }
      if (input.cancel !== undefined && typeof input.cancel !== "boolean") {
        throw fail("bad_args", "cancel is not a boolean");
      }
      if (input.cancel === true && input.measure !== undefined) {
        throw fail("bad_args", "cancel cannot be combined with measure");
      }
      const extra = Object.keys(input).filter((key) => key !== "measure" && key !== "cancel");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (input.cancel === true) {
        return { cancelled: true };
      }
      return { bodiesBytes: 0, blobsBytes: 0, sizesCheckedAt: null, accounts: [] };
    }
    if (cmd === "prefs.get") {
      return structuredClone(prefs);
    }
    if (cmd === "prefs.set") {
      const keys = Object.keys(input);
      if (keys.length === 0) {
        throw fail("bad_args", "nothing to save");
      }
      const next = {};
      for (const key of keys) {
        if (key === "mail") {
          next.mail = takeMail(input.mail, prefs.mail);
          continue;
        }
        if (key === "sync") {
          next.sync = takeSync(input.sync, prefs.sync);
          continue;
        }
        if (!PREF_KEYS.includes(key)) {
          throw fail("bad_args", `unknown preference ${key}`);
        }
        next[key] = input[key];
      }
      Object.assign(prefs, structuredClone(next));
      return structuredClone(prefs);
    }
    if (cmd === "prefs.ui.get") {
      return structuredClone(ui);
    }
    if (cmd === "prefs.ui.set") {
      ui = structuredClone(input);
      return structuredClone(ui);
    }
    if (cmd === "themes.list") {
      const themes = [...themeFiles.entries()]
        .sort((a, b) => a[0].localeCompare(b[0]))
        .map(([name, text]) => ({ name, text }));
      if (themeFolder === "missing") {
        return { folder: themeFolder, chosen: "", fallback: themeFallback, themes: [], missing: true };
      }
      const chosen = themeFolder;
      return {
        folder: chosen === "" ? themeFallback : chosen,
        chosen,
        fallback: themeFallback,
        themes,
      };
    }
    if (cmd === "themes.ensure") {
      if (!Array.isArray(input.files)) {
        throw fail("bad_args", "files is required");
      }
      const wrote = [];
      for (const file of input.files) {
        if (!file || typeof file.name !== "string" || typeof file.text !== "string" || !file.name.endsWith(".theme") || file.name.includes("/") || file.name.includes("\\") || file.name.includes("..")) {
          throw fail("bad_args", "bad theme name");
        }
        if (!themeFiles.has(file.name)) {
          themeFiles.set(file.name, file.text);
          wrote.push(file.name);
        }
      }
      return { wrote };
    }
    if (cmd === "themes.folder.set") {
      if (typeof input.folder !== "string") {
        throw fail("bad_args", "folder is required");
      }
      themeFolder = input.folder;
      return { folder: input.folder };
    }
    if (cmd === "activity.list") {
      if (input.includeHistory !== undefined && typeof input.includeHistory !== "boolean") {
        throw fail("bad_args", "includeHistory must be a boolean");
      }
      return { activities: [] };
    }
    if (cmd === "activity.cancel" || cmd === "activity.dismiss") {
      if (typeof input.id !== "string" || input.id === "") {
        throw fail("bad_args", "id is required");
      }
      throw fail("not_found", "unknown activity");
    }
    if (cmd === "mark.list") {
      return {
        help: [...helpMarks.entries()].map(([id, marks]) => ({ id, marks: [...marks] })),
      };
    }
    if (cmd === "mark.set") {
      if (!MARK_NAMES.includes(input.mark) || typeof input.on !== "boolean" || typeof input.id !== "string") {
        throw fail("bad_args", "mark.set needs kind, id, mark, and on");
      }
      const write = (have) => {
        const next = new Set(Array.isArray(have) ? have : []);
        if (input.on) {
          next.add(input.mark);
        } else {
          next.delete(input.mark);
        }
        return [...next];
      };
      if (input.kind === "help") {
        const marks = write(helpMarks.get(input.id) || []);
        helpMarks.set(input.id, marks);
        return { kind: "help", id: input.id, marks };
      }
      if (input.kind === "mailbox") {
        const node = SAMPLE_MAILBOXES.find((item) => item.id === input.id);
        if (node) {
          node.marks = write(node.marks);
          return { kind: "mailbox", id: input.id, marks: [...node.marks] };
        }
      }
      if (input.kind === "account") {
        const account = accounts.find((item) => item && item.id === input.id);
        if (account) {
          account.marks = write(account.marks);
          return { kind: "account", id: input.id, marks: [...account.marks] };
        }
      }
      if (input.kind === "contact") {
        const row = mockContacts.find((item) => item.id === input.id);
        const marks = write(row ? row.marks : mockContactMarks.get(input.id));
        if (row) {
          row.marks = marks;
        }
        mockContactMarks.set(input.id, marks);
        return { kind: "contact", id: input.id, marks };
      }
      if (input.kind === "addressbook") {
        const row = mockBooks.find((item) => item.id === input.id);
        const marks = write(row ? row.marks : mockBookMarks.get(input.id));
        if (row) {
          row.marks = marks;
        }
        mockBookMarks.set(input.id, marks);
        return { kind: "addressbook", id: input.id, marks };
      }
      if (input.kind === "contactsmart") {
        const row = mockSmart.find((item) => item.id === input.id);
        const marks = write(row ? row.marks : mockSmartMarks.get(input.id));
        if (row) {
          row.marks = marks;
        }
        mockSmartMarks.set(input.id, marks);
        return { kind: "contactsmart", id: input.id, marks };
      }
      return { kind: input.kind, id: input.id, marks: input.on ? [input.mark] : [] };
    }
    if (cmd === "smartfolder.list") {
      return {
        nodes: [
          { id: "sf:inbox", parentId: null, kind: "smart", label: "Inbox", role: "inbox", order: 0, unread: 3, total: 3, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:drafts", parentId: null, kind: "smart", label: "Drafts", role: "drafts", order: 1, unread: 0, total: 0, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:sent", parentId: null, kind: "smart", label: "Sent", role: "sent", order: 2, unread: 0, total: 0, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:archive", parentId: null, kind: "smart", label: "Archive", role: "archive", order: 3, unread: 12, total: 12, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:junk", parentId: null, kind: "smart", label: "Junk", role: "junk", order: 4, unread: 0, total: 0, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:trash", parentId: null, kind: "smart", label: "Trash", role: "trash", order: 5, unread: 0, total: 0, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
          { id: "sf:templates", parentId: null, kind: "smart", label: "Templates", role: null, order: 6, unread: 0, total: 0, sizeBytes: 0, hasChildren: false, badge: "unread", starter: true },
        ],
      };
    }
    if (cmd === "smartfolder.get") {
      if (typeof input.id !== "string" || !input.id.startsWith("sf:")) {
        throw fail("bad_args", "id must be a smart folder id");
      }
      return { id: input.id, parentId: null, name: "Inbox", badge: "unread", matchRole: "inbox", matchName: null, starter: true, members: [], icon: null, query: null };
    }
    if (cmd === "smartfolder.create") {
      if (typeof input.name !== "string" || input.name.trim() === "") {
        throw fail("bad_args", "name must be a string");
      }
      return { id: "sf:u1" };
    }
    if (cmd === "smartfolder.rename" || cmd === "smartfolder.delete" || cmd === "smartfolder.set") {
      if (typeof input.id !== "string" || !input.id.startsWith("sf:")) {
        throw fail("bad_args", "id must be a smart folder id");
      }
      return {};
    }
    if (cmd === "mailbox.list") {
      if (input.accountId !== undefined && (typeof input.accountId !== "string" || input.accountId === "")) {
        throw fail("bad_args", "accountId must be a non-empty string");
      }
      if (typeof input.accountId === "string") {
        return { nodes: [] };
      }
      return { nodes: structuredClone(SAMPLE_MAILBOXES) };
    }
    if (cmd === "message.set_flags" || cmd === "message.move" || cmd === "message.archive" || cmd === "message.delete") {
      mockOp += 1;
      return { opId: mockOp, opIds: [mockOp] };
    }
    if (cmd === "mailbox.create" || cmd === "mailbox.rename" || cmd === "mailbox.delete" || cmd === "mailbox.move" || cmd === "mailbox.subscribe") {
      mockOp += 1;
      return { opId: mockOp };
    }
    if (cmd === "identity.list") {
      return {
        identities: [{
          accountId: "default",
          raId: "default/a1",
          id: "idn1",
          name: "Default",
          email: "andrew@example.com",
          replyTo: null,
          bcc: null,
          mayDelete: false,
          number: "001",
        }],
      };
    }
    if (cmd === "contact.autocomplete") {
      return { matches: [] };
    }
    if (cmd === "contactsmart.list") {
      return { nodes: structuredClone(mockSmart) };
    }
    if (cmd === "contactsmart.get") {
      const row = mockSmart.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "collection not found");
      }
      return {
        id: row.id,
        parentId: row.parentId,
        name: row.label,
        badge: row.badge,
        starter: row.starter === true,
        members: [...row.members],
        icon: row.icon,
        query: row.query,
        marks: [...row.marks],
      };
    }
    if (cmd === "contactsmart.create") {
      if (typeof input.name !== "string" || input.name.trim() === "") {
        throw fail("bad_args", "name is required");
      }
      mockSmartSeq += 1;
      const id = `cs:u${mockSmartSeq}`;
      mockSmart.push({
        id,
        parentId: typeof input.parentId === "string" ? input.parentId : null,
        kind: "smart",
        label: input.name.trim(),
        order: mockSmart.length,
        total: 0,
        hasChildren: false,
        members: [],
        badge: "total",
        starter: false,
        icon: null,
        query: typeof input.query === "string" ? input.query : null,
        marks: [],
      });
      return { id };
    }
    if (cmd === "contactsmart.rename") {
      const row = mockSmart.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "collection not found");
      }
      if (typeof input.name !== "string" || input.name.trim() === "") {
        throw fail("bad_args", "name is required");
      }
      row.label = input.name.trim();
      return {};
    }
    if (cmd === "contactsmart.delete") {
      const at = mockSmart.findIndex((item) => item.id === input.id);
      if (at < 0) {
        throw fail("not_found", "collection not found");
      }
      mockSmart.splice(at, 1);
      return {};
    }
    if (cmd === "contactsmart.set") {
      const row = mockSmart.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "collection not found");
      }
      if (typeof input.name === "string" && input.name.trim() !== "") {
        row.label = input.name.trim();
      }
      if (Array.isArray(input.members)) {
        row.members = input.members.filter((id) => typeof id === "string");
      }
      if (input.icon !== undefined) {
        row.icon = input.icon;
      }
      if (input.query !== undefined) {
        row.query = input.query;
      }
      return {};
    }
    if (cmd === "addressbook.list") {
      const books = mockBooks.filter((book) => !input.accountId || book.accountId === input.accountId);
      if (books.length === 0 && accounts.length > 0) {
        for (const account of accounts) {
          if (input.accountId && account.id !== input.accountId) {
            continue;
          }
          books.push({
            id: `${account.id}/a1/b1`,
            raId: `${account.id}/a1`,
            accountId: account.id,
            name: "Personal",
            isDefault: true,
            myRights: null,
            marks: [],
          });
        }
      }
      return { books: structuredClone(books.length > 0 ? books : mockBooks) };
    }
    if (cmd === "addressbook.create") {
      if (typeof input.name !== "string" || input.name.trim() === "") {
        throw fail("bad_args", "name is required");
      }
      mockOp += 1;
      const accountId = typeof input.accountId === "string" ? input.accountId : (accounts[0] && accounts[0].id) || "default";
      mockBooks.push({
        id: `${accountId}/a1/c${mockOp}`,
        raId: `${accountId}/a1`,
        accountId,
        name: input.name.trim(),
        isDefault: false,
        myRights: null,
        marks: [],
      });
      return { opId: mockOp };
    }
    if (cmd === "addressbook.rename") {
      const row = mockBooks.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "address book not found");
      }
      row.name = typeof input.name === "string" ? input.name.trim() : row.name;
      return { opId: ++mockOp };
    }
    if (cmd === "addressbook.delete") {
      const at = mockBooks.findIndex((item) => item.id === input.id);
      if (at < 0) {
        throw fail("not_found", "address book not found");
      }
      mockBooks.splice(at, 1);
      return { opId: ++mockOp };
    }
    if (cmd === "contact.list") {
      if (!Number.isInteger(input.offset) || input.offset < 0 || !Number.isInteger(input.limit) || input.limit < 1) {
        throw fail("bad_args", "offset and limit are required");
      }
      let rows = mockContacts.slice();
      if (typeof input.letter === "string" && input.letter !== "") {
        rows = rows.filter((row) => {
          const first = (row.sortName || row.fullName || "").charAt(0).toUpperCase();
          if (input.letter === "0-9") {
            return first < "A" || first > "Z";
          }
          return first === input.letter;
        });
      }
      if (typeof input.query === "string" && input.query.trim() !== "") {
        const q = input.query.trim().toLowerCase();
        rows = rows.filter((row) => `${row.fullName} ${row.emails.join(" ")} ${row.organization} ${row.phone}`.toLowerCase().includes(q));
      }
      if (typeof input.bookId === "string" && input.bookId !== "") {
        rows = rows.filter((row) => Array.isArray(row.bookIds) && row.bookIds.includes(input.bookId));
      }
      const total = rows.length;
      rows = rows.slice(input.offset, input.offset + input.limit).map((row) => ({
        id: row.id,
        raId: row.raId,
        accountId: row.accountId,
        fullName: row.fullName,
        sortName: row.sortName,
        emails: [...row.emails],
        bookIds: [...row.bookIds],
        organization: row.organization,
        phone: row.phone,
        allowRemote: row.allowRemote,
        created: row.created,
        updated: row.updated,
        marks: [...row.marks],
        primaryEmail: typeof row.primaryEmail === "string" && row.primaryEmail !== "" ? row.primaryEmail : (row.emails[0] || ""),
      }));
      return { contacts: rows, total };
    }
    if (cmd === "contact.save") {
      if (!input.card || typeof input.card !== "object") {
        throw fail("bad_args", "card is required");
      }
      mockOp += 1;
      if (typeof input.id === "string" && input.id !== "") {
        const row = mockContacts.find((item) => item.id === input.id);
        if (!row) {
          throw fail("not_found", "contact not found");
        }
        row.card = { ...structuredClone(row.card), ...structuredClone(input.card) };
        row.fullName = (row.card.name && row.card.name.full) || row.fullName;
        row.updated = Date.now();
        return { id: row.id, opId: mockOp };
      }
      if (typeof input.bookId !== "string" || input.bookId === "") {
        throw fail("bad_args", "create needs bookId as <raId>/<bookId>");
      }
      const id = `mock/a1/c${mockOp}`;
      const card = structuredClone(input.card);
      mockContacts.push({
        id,
        raId: "mock/a1",
        accountId: "default",
        fullName: (card.name && card.name.full) || "",
        sortName: (card.name && card.name.full) || "",
        emails: Object.values(card.emails || {}).map((item) => item && item.address).filter(Boolean),
        bookIds: [input.bookId],
        organization: "",
        phone: "",
        allowRemote: false,
        created: Date.now(),
        updated: Date.now(),
        marks: [],
        card,
      });
      return { id, opId: mockOp };
    }
    if (cmd === "contact.move") {
      if (typeof input.id !== "string" || input.id === "" || typeof input.bookId !== "string" || input.bookId === "") {
        throw fail("bad_args", "id and bookId are required");
      }
      const row = mockContacts.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "contact not found");
      }
      let book = mockBooks.find((item) => item.id === input.bookId);
      if (!book) {
        const cut = input.bookId.lastIndexOf("/");
        if (cut <= 0) {
          throw fail("not_found", "address book not found");
        }
        book = { id: input.bookId, raId: input.bookId.slice(0, cut), accountId: "default" };
      }
      if (Array.isArray(row.bookIds) && row.bookIds.length === 1 && row.bookIds[0] === input.bookId) {
        return { id: row.id };
      }
      mockOp += 1;
      if (row.raId === book.raId) {
        row.bookIds = [input.bookId];
        if (row.card && typeof row.card === "object") {
          const server = input.bookId.slice(input.bookId.lastIndexOf("/") + 1);
          row.card.addressBookIds = { [server]: true };
        }
        return { id: row.id, opId: mockOp, opIds: [mockOp] };
      }
      const nextId = `${book.raId}/c${mockOp}`;
      mockContacts.push({
        ...structuredClone(row),
        id: nextId,
        raId: book.raId,
        accountId: book.accountId,
        bookIds: [input.bookId],
      });
      mockContacts.splice(mockContacts.findIndex((item) => item.id === input.id), 1);
      mockOp += 1;
      return { id: nextId, opId: mockOp - 1, opIds: [mockOp - 1, mockOp] };
    }
    if (cmd === "contact.delete") {
      const at = mockContacts.findIndex((item) => item.id === input.id);
      if (at < 0) {
        throw fail("not_found", "contact not found");
      }
      mockContacts.splice(at, 1);
      return { opId: ++mockOp };
    }
    if (cmd === "contact.allow_remote") {
      const row = mockContacts.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "contact not found");
      }
      row.allowRemote = input.allow === true;
      return {};
    }
    if (cmd === "contact.get") {
      const row = mockContacts.find((item) => item.id === input.id);
      if (!row) {
        throw fail("not_found", "contact not found");
      }
      return {
        id: row.id,
        raId: row.raId,
        accountId: row.accountId,
        card: structuredClone(row.card),
        allowRemote: row.allowRemote,
        created: row.created,
        updated: row.updated,
        marks: [...row.marks],
      };
    }
    if (cmd === "draft.new") {
      mockOp += 1;
      const id = `dr-mock-${mockOp}`;
      const draft = {
        id,
        accountId: "default",
        identityId: "idn1",
        mode: typeof input.mode === "string" ? input.mode : "new",
        to: [],
        cc: [],
        bcc: [],
        replyTo: [],
        subject: "",
        text: "",
        html: "",
        quoteHtml: "",
        quoteText: "",
        format: prefs.mail && prefs.mail.composeFormat === "plain" ? "plain" : "html",
        attachments: [],
        references: [],
        updatedMs: Date.now(),
        serverEmailId: null,
        raId: "default/a1",
      };
      if (draft.mode === "reply" || draft.mode === "reply_all" || draft.mode === "forward") {
        const quote = draft.mode === "forward"
          ? "<p>---------- Forwarded message ----------</p><p>Quoted letter</p>"
          : "<p>On 2026-12-26 12:00, Ann &lt;ann@example.com&gt; wrote:</p><blockquote><p>Quoted letter</p></blockquote>";
        draft.html = `<p><br></p>${quote}`;
        draft.text = "Quoted letter";
      }
      mockDrafts.set(id, draft);
      return structuredClone(draft);
    }
    if (cmd === "draft.get") {
      const id = typeof input.id === "string" ? input.id : "";
      if (id !== "" && mockDrafts.has(id)) {
        return structuredClone(mockDrafts.get(id));
      }
      if (typeof input.messageId === "string" && input.messageId.startsWith("msg:")) {
        for (const draft of mockDrafts.values()) {
          if (draft.messageId === input.messageId) {
            return structuredClone(draft);
          }
        }
      }
      throw fail("not_found", "draft is missing");
    }
    if (cmd === "draft.save") {
      if (typeof input.id !== "string" || !mockDrafts.has(input.id)) {
        throw fail("not_found", "draft is missing");
      }
      const draft = mockDrafts.get(input.id);
      for (const key of ["to", "cc", "bcc", "replyTo", "subject", "text", "html", "identityId"]) {
        if (input[key] !== undefined) {
          draft[key] = structuredClone(input[key]);
        }
      }
      if (typeof input.html === "string") {
        draft.html = input.html.replace(/<script[\s\S]*?<\/script>/gi, "");
        if (input.text === undefined) {
          draft.text = draft.html.replace(/<[^>]+>/g, "");
        }
      }
      draft.updatedMs = Date.now();
      if (input.server === true) {
        draft.serverEmailId = draft.serverEmailId || `c${mockOp}`;
        draft.messageId = `msg:default/a1:${draft.serverEmailId}`;
      }
      return structuredClone(draft);
    }
    if (cmd === "html.sanitize") {
      if (typeof input.html !== "string" && typeof input.text !== "string") {
        throw fail("bad_args", "html is required");
      }
      const html = typeof input.html === "string" ? input.html.replace(/<script[\s\S]*?<\/script>/gi, "") : "";
      const text = typeof input.html === "string" ? html.replace(/<[^>]+>/g, "") : input.text;
      const words = String(text || "").trim() === "" ? 0 : String(text).trim().split(/\s+/).length;
      return { html, text, wordCount: words, readingGrade: null };
    }
    if (cmd === "draft.attach") {
      if (typeof input.draftId !== "string" || !mockDrafts.has(input.draftId)) {
        throw fail("not_found", "draft is missing");
      }
      if (typeof input.path !== "string" || input.path === "" || typeof input.inline !== "boolean") {
        throw fail("bad_args", "draftId, path, and inline are required");
      }
      const draft = mockDrafts.get(input.draftId);
      mockOp += 1;
      const name = input.path.split(/[/\\]/).pop() || "attachment";
      const hash = `${"a".repeat(56)}${String(mockOp).padStart(8, "0")}`.slice(0, 64);
      const row = {
        id: `att-mock-${mockOp}`,
        name,
        mime: name.endsWith(".png") ? "image/png" : "application/octet-stream",
        size: 12,
        hash,
        inline: input.inline === true,
      };
      if (row.inline) {
        row.cid = `pav-${hash}@pavillion`;
      }
      draft.attachments = Array.isArray(draft.attachments) ? draft.attachments : [];
      draft.attachments.push(row);
      return structuredClone(draft);
    }
    if (cmd === "draft.detach") {
      if (typeof input.draftId !== "string" || !mockDrafts.has(input.draftId)) {
        throw fail("not_found", "draft is missing");
      }
      const draft = mockDrafts.get(input.draftId);
      const before = Array.isArray(draft.attachments) ? draft.attachments.length : 0;
      draft.attachments = (draft.attachments || []).filter((row) => row.id !== input.id);
      if (draft.attachments.length === before) {
        throw fail("not_found", "attachment is missing");
      }
      return structuredClone(draft);
    }
    if (cmd === "draft.mime") {
      if (typeof input.id !== "string" || !mockDrafts.has(input.id)) {
        throw fail("not_found", "draft is missing");
      }
      return { path: `/tmp/${input.id}.eml` };
    }
    if (cmd === "signature.list") {
      return {
        signatures: [...mockSignatures.values()].map((row) => structuredClone(row)),
        defaults: structuredClone(mockSigDefaults),
      };
    }
    if (cmd === "signature.set") {
      if (input.name === undefined && typeof input.raId === "string") {
        const next = mockSigDefaults.filter((row) => {
          if (row.raId !== input.raId) {
            return true;
          }
          return typeof input.identityId === "string" ? row.identityId !== input.identityId : false;
        });
        mockSigDefaults.length = 0;
        mockSigDefaults.push(...next);
        if (typeof input.signatureId === "string" && input.signatureId !== "") {
          const idents = [{
            accountId: "default",
            raId: "default/a1",
            id: "idn1",
          }].filter((row) => row.raId === input.raId);
          const targets = typeof input.identityId === "string"
            ? idents.filter((row) => row.id === input.identityId)
            : idents;
          for (const ident of targets) {
            mockSigDefaults.push({
              accountId: input.accountId || ident.accountId || "default",
              raId: input.raId,
              identityId: ident.id,
              signatureId: input.signatureId,
            });
          }
        }
        return { ok: true };
      }
      if (typeof input.name !== "string" || input.name === "") {
        throw fail("bad_args", "name is required");
      }
      mockOp += 1;
      const id = typeof input.id === "string" && input.id !== "" ? input.id : `sg-mock-${mockOp}`;
      const parts = Array.isArray(input.parts) ? structuredClone(input.parts) : [];
      if (typeof input.attachPath === "string" && input.attachPath !== "") {
        const hash = `${"b".repeat(56)}${String(mockOp).padStart(8, "0")}`.slice(0, 64);
        parts.push({
          cid: `pav-${hash}@pavillion`,
          hash,
          name: input.attachPath.split(/[/\\]/).pop() || "image",
          mime: "image/png",
          size: 12,
          inline: input.attachInline !== false,
        });
      }
      const prev = mockSignatures.get(id);
      const row = {
        id,
        name: input.name,
        group: typeof input.group === "string" ? input.group.trim() : (prev && typeof prev.group === "string" ? prev.group : ""),
        html: typeof input.html === "string" ? input.html : "",
        text: typeof input.text === "string" ? input.text : "",
        updatedMs: Date.now(),
        parts,
      };
      mockSignatures.set(id, row);
      return structuredClone(row);
    }
    if (cmd === "signature.delete") {
      if (typeof input.id !== "string" || !mockSignatures.has(input.id)) {
        throw fail("not_found", "signature is missing");
      }
      mockSignatures.delete(input.id);
      return {};
    }
    if (cmd === "draft.discard") {
      if (typeof input.id !== "string" || !mockDrafts.has(input.id)) {
        throw fail("not_found", "draft is missing");
      }
      mockDrafts.delete(input.id);
      mockOp += 1;
      return { opId: mockOp };
    }
    if (cmd === "undo.run") {
      if (!Number.isInteger(input.opId) || input.opId <= 0) {
        throw fail("bad_args", "opId must be a positive integer");
      }
      return {};
    }
    if (cmd === "message.get") {
      const extra = Object.keys(input).filter((key) => key !== "id" && key !== "allowRemote" && key !== "trusted" && key !== "headers");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.id !== "string" || !input.id.startsWith("msg:")) {
        throw fail("bad_args", "id is required");
      }
      if (input.allowRemote !== undefined && typeof input.allowRemote !== "boolean") {
        throw fail("bad_args", "allowRemote must be a boolean");
      }
      if (input.trusted !== undefined && typeof input.trusted !== "boolean") {
        throw fail("bad_args", "trusted must be a boolean");
      }
      if (input.headers !== undefined && typeof input.headers !== "boolean") {
        throw fail("bad_args", "headers must be a boolean");
      }
      return {
        id: input.id,
        from: [],
        to: [],
        cc: [],
        bcc: [],
        replyTo: [],
        subject: "",
        date: null,
        messageId: [],
        listId: "",
        authenticationResults: "",
        text: "",
        textOmitted: false,
        htmlUrl: null,
        htmlBytes: 0,
        headerUrl: null,
        sourceUrl: null,
        links: [],
        hasRemote: false,
        attachments: [],
        isDraft: false,
        identityHint: null,
        size: 0,
        wordCount: 0,
        readingGrade: null,
      };
    }
    if (cmd === "thread.get") {
      const extra = Object.keys(input).filter((key) => key !== "id" && key !== "mailboxId");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.id !== "string" || !input.id.startsWith("msg:")) {
        throw fail("bad_args", "id is required");
      }
      if (input.mailboxId !== undefined && typeof input.mailboxId !== "string") {
        throw fail("bad_args", "mailboxId must be a string");
      }
      return { threadId: "", messages: [] };
    }
    if (cmd === "attachment.open") {
      const extra = Object.keys(input).filter((key) => key !== "messageId" && key !== "partId");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.messageId !== "string" || !input.messageId.startsWith("msg:")) {
        throw fail("bad_args", "messageId is required");
      }
      if (typeof input.partId !== "string" || input.partId === "") {
        throw fail("bad_args", "partId is required");
      }
      return {};
    }
    if (cmd === "attachment.save") {
      const extra = Object.keys(input).filter((key) => key !== "messageId" && key !== "partId" && key !== "destPath");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.messageId !== "string" || !input.messageId.startsWith("msg:")) {
        throw fail("bad_args", "messageId is required");
      }
      if (typeof input.partId !== "string" || input.partId === "") {
        throw fail("bad_args", "partId is required");
      }
      if (typeof input.destPath !== "string" || input.destPath === "") {
        throw fail("bad_args", "destPath is required");
      }
      return {};
    }
    if (cmd === "attachment.save_all") {
      const extra = Object.keys(input).filter((key) => key !== "messageId" && key !== "destDir");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.messageId !== "string" || !input.messageId.startsWith("msg:")) {
        throw fail("bad_args", "messageId is required");
      }
      if (typeof input.destDir !== "string" || input.destDir === "") {
        throw fail("bad_args", "destDir is required");
      }
      return {};
    }
    if (cmd === "message.raw") {
      const extra = Object.keys(input).filter((key) => key !== "id" && key !== "destPath");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.id !== "string" || !input.id.startsWith("msg:")) {
        throw fail("bad_args", "id is required");
      }
      if (input.destPath !== undefined && (typeof input.destPath !== "string" || input.destPath === "")) {
        throw fail("bad_args", "destPath must be an absolute path");
      }
      return { path: "/tmp/pavillion-cache/raw/1.eml" };
    }
    if (cmd === "message.print") {
      const extra = Object.keys(input).filter((key) => key !== "id" && key !== "tab");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.id !== "string" || !input.id.startsWith("msg:")) {
        throw fail("bad_args", "id is required");
      }
      if (input.tab !== "plain" && input.tab !== "attachments" && input.tab !== "header" && input.tab !== "source") {
        throw fail("bad_args", "tab is required");
      }
      return { url: "pav-html://print/1" };
    }
    if (cmd === "link.open") {
      const extra = Object.keys(input).filter((key) => key !== "url");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (typeof input.url !== "string" || (!input.url.startsWith("https://") && !input.url.startsWith("http://"))) {
        throw fail("bad_args", "url must be http or https");
      }
      return {};
    }
    if (cmd === "message.list") {
      const view = input.view;
      const extra = Object.keys(input).filter((key) => key !== "view");
      if (extra.length > 0) {
        throw fail("bad_args", `unknown argument ${extra[0]}`);
      }
      if (!isObject(view) || (view.kind !== "mailbox" && view.kind !== "search" && view.kind !== "smart")) {
        throw fail("bad_args", "view.kind must be mailbox");
      }
      if (view.kind === "smart" && (typeof view.id !== "string" || view.id === "")) {
        throw fail("bad_args", "view.id must be a string");
      }
      if (view.kind === "mailbox" && (typeof view.id !== "string" || view.id === "")) {
        throw fail("bad_args", "view.kind must be mailbox");
      }
      if (view.kind === "search" && (typeof view.query !== "string" || view.query === "")) {
        throw fail("bad_args", "query is empty");
      }
      const draftsView = (view.kind === "mailbox" && view.id === "drafts")
        || (view.kind === "smart" && view.id === "sf:drafts");
      if (draftsView) {
        const messages = [...mockDrafts.values()]
          .filter((draft) => typeof draft.serverEmailId === "string" && draft.serverEmailId !== "")
          .map((draft) => ({
            id: draft.serverEmailId,
            raId: "default/a1",
            from: "andrew@example.com",
            to: Array.isArray(draft.to) && draft.to[0] && draft.to[0].email ? draft.to[0].email : "",
            subject: typeof draft.subject === "string" ? draft.subject : "",
            preview: typeof draft.text === "string" ? draft.text : "",
            receivedAt: new Date(draft.updatedMs || Date.now()).toISOString(),
            seen: true,
            flagged: false,
            answered: false,
            forwarded: false,
            hasAttachment: false,
            accountId: "default",
            threadId: draft.serverEmailId,
            draft: true,
            folders: ["Drafts"],
          }));
        return { accountId: view.kind === "smart" ? null : "default", messages, total: messages.length };
      }
      return { accountId: view.kind === "search" || view.kind === "smart" ? null : "default", messages: [], total: 0 };
    }
    if (cmd === "search.run") {
      if (typeof input.query !== "string" || input.query === "") {
        throw fail("bad_args", "query is empty");
      }
      if (typeof input.server !== "boolean") {
        throw fail("bad_args", "server is required");
      }
      return {
        accountId: null,
        total: 0,
        messages: [],
        serverPending: false,
      };
    }
    if (cmd === "index.rebuild") {
      const keys = Object.keys(input);
      if (keys.length > 0) {
        throw fail("bad_args", `unknown argument ${keys[0]}`);
      }
      return { activityId: "act-1" };
    }
     if (cmd === "sync.now") {
       if (input.accountId !== undefined && (typeof input.accountId !== "string" || input.accountId === "")) {
         throw fail("bad_args", "accountId must be a non-empty string");
       }
       return {};
     }
     if (cmd === "account.list") {
       return {
         accounts: structuredClone(accounts).map((account) => ({
           ...account,
           marks: Array.isArray(account.marks) ? account.marks : [],
         })),
       };
     }
     if (cmd === "account.print") {
       if (!accounts.some((a) => a.id === input.id)) throw fail("not_found", "account not found");
       return { url: "pav-html://print/1" };
     }
     if (cmd === "account.add") {
       if (typeof input.name !== "string" || input.name.trim() === "") {
         throw fail("bad_args", "name is required");
       }
       if (input.kind !== "jmap" && input.kind !== "imap") {
         throw fail("bad_args", "kind must be jmap or imap");
       }
       const hasSession = typeof input.sessionUrl === "string" && input.sessionUrl.startsWith("https://");
       if (input.kind === "jmap" && !hasSession) {
         throw fail("bad_args", "sessionUrl must be https://");
       }
       if (input.kind === "imap" && (input.mailVia !== "imap" || hasSession)) {
         throw fail("bad_args", "sessionUrl is required");
       }
       if (typeof input.username !== "string" || input.username.trim() === "") {
         throw fail("bad_args", "username is required");
       }
       if (typeof input.secret !== "string" || input.secret === "") {
         throw fail("bad_args", "secret is required");
       }
       const base = input.id || input.name.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "");
       let id = base;
       for (let n = 2; accounts.some((a) => a.id === id); n++) id = `${base}-${n}`;
       const number = String(nextNumber).padStart(3, "0");
       nextNumber += 1;
       const endpoint = (prefix) => {
         const host = input[`${prefix}Host`];
         const port = input[`${prefix}Port`];
         const security = input[`${prefix}Security`];
         if (host === undefined && port === undefined && security === undefined) return {};
         if (typeof host !== "string" || host === "" || !Number.isInteger(port) || port < 1 || port > 65535 ||
             (security !== "ssl" && security !== "starttls")) {
           throw fail("bad_args", `${prefix} server, port, and security must be set together`);
         }
         return { [`${prefix}Host`]: host, [`${prefix}Port`]: port, [`${prefix}Security`]: security };
       };
       const account = {
         id,
         number,
         name: input.name,
         kind: input.kind,
         ...(hasSession ? { sessionUrl: input.sessionUrl } : {}),
         ...(input.mailVia === "imap" || input.mailVia === "jmap" ? { mailVia: input.mailVia } : {}),
         ...endpoint("imap"),
         ...endpoint("smtp"),
         username: input.username,
         email: typeof input.email === "string" ? input.email : (/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(input.username) ? input.username : ""),
         auth: "basic",
         color: input.color || "#2a7",
         enabled: input.enabled !== false,
         syncMail: input.syncMail !== false,
         syncContacts: input.syncContacts !== false,
         syncCalendars: input.syncCalendars !== false,
         syncFiles: input.syncFiles !== false,
         fetchBodies: input.fetchBodies || "recent",
         icon: typeof input.icon === "string" ? input.icon : "",
         capabilities: Array.isArray(input.capabilities) ? input.capabilities.filter((c) => CAP_WORDS.includes(c)) : [],
         capabilitiesChecked: typeof input.capabilitiesChecked === "string" ? input.capabilitiesChecked : null,
         ...(typeof input.caFile === "string" && input.caFile !== "" ? { caFile: input.caFile } : {}),
         ...(typeof input.apiUrl === "string" && input.apiUrl.startsWith("https://") ? { apiUrl: input.apiUrl } : {}),
         ...(typeof input.apiUrlDetected === "string" && input.apiUrlDetected.startsWith("https://") ? { apiUrlDetected: input.apiUrlDetected } : {}),
         ...(typeof input.displayName === "string" && input.displayName !== "" ? { displayName: input.displayName } : {}),
         ...(typeof input.groupName === "string" && input.groupName !== "" ? { groupName: input.groupName } : {}),
         ...(typeof input.organization === "string" && input.organization !== "" ? { organization: input.organization } : {}),
         ...(typeof input.replyAddress === "string" && input.replyAddress !== "" ? { replyAddress: input.replyAddress } : {}),
         ...(typeof input.sessionOn === "boolean" ? { sessionOn: input.sessionOn } : {}),
         ...(typeof input.apiOn === "boolean" ? { apiOn: input.apiOn } : {}),
         ...(typeof input.imapOn === "boolean" ? { imapOn: input.imapOn } : {}),
         ...(typeof input.smtpOn === "boolean" ? { smtpOn: input.smtpOn } : {}),
         ...(typeof input.caOn === "boolean" ? { caOn: input.caOn } : {}),
         modified: Date.now(),
       };
       accounts = [...accounts, account];
       savedSecrets.set(id, input.secret);
       accountTestState = { accountId: id, capabilities: ["mail", "submission", "contacts", "calendars", "files"] };
       return structuredClone(account);
     }
     if (cmd === "account.update") {
       const account = accounts.find((a) => a.id === input.id);
       if (!account) {
         throw fail("not_found", "account not found");
       }
       const updated = { ...account };
       if (input.patch.name !== undefined) {
         updated.name = input.patch.name;
       }
       if (input.patch.sessionUrl !== undefined && !input.patch.sessionUrl.startsWith("https://")) {
         throw fail("bad_args", "sessionUrl must be https://");
       }
       if (input.patch.sessionUrl !== undefined) {
         updated.sessionUrl = input.patch.sessionUrl;
       }
       if (input.patch.username !== undefined) {
         updated.username = input.patch.username;
       }
       if (input.patch.email !== undefined) {
         updated.email = input.patch.email;
       }
       if (input.patch.icon !== undefined) {
         updated.icon = input.patch.icon;
       }
       if (input.patch.color !== undefined) {
         updated.color = input.patch.color;
       }
       if (input.patch.enabled !== undefined) {
         updated.enabled = input.patch.enabled;
       }
       if (input.patch.syncMail !== undefined) {
         updated.syncMail = input.patch.syncMail;
       }
       if (input.patch.syncContacts !== undefined) {
         updated.syncContacts = input.patch.syncContacts;
       }
       if (input.patch.syncCalendars !== undefined) {
         updated.syncCalendars = input.patch.syncCalendars;
       }
       if (input.patch.syncFiles !== undefined) {
         updated.syncFiles = input.patch.syncFiles;
       }
       if (input.patch.fetchBodies !== undefined) {
         updated.fetchBodies = input.patch.fetchBodies;
       }
       if (input.patch.caFile !== undefined) {
         if (input.patch.caFile === "") {
           delete updated.caFile;
         } else {
           updated.caFile = input.patch.caFile;
         }
       }
       if (input.patch.apiUrl !== undefined) {
         if (input.patch.apiUrl === "") {
           delete updated.apiUrl;
         } else if (typeof input.patch.apiUrl !== "string" || !input.patch.apiUrl.startsWith("https://")) {
           throw fail("bad_args", "apiUrl must be an https URL");
         } else {
           updated.apiUrl = input.patch.apiUrl;
         }
       }
       if (input.patch.apiUrlDetected !== undefined) {
         if (input.patch.apiUrlDetected === "") {
           delete updated.apiUrlDetected;
         } else if (typeof input.patch.apiUrlDetected !== "string" || !input.patch.apiUrlDetected.startsWith("https://")) {
           throw fail("bad_args", "apiUrlDetected must be an https URL");
         } else {
           updated.apiUrlDetected = input.patch.apiUrlDetected;
         }
       }
       if (input.patch.mailVia !== undefined) {
         if (input.patch.mailVia !== "jmap" && input.patch.mailVia !== "imap") {
           throw fail("bad_args", "mailVia must be jmap or imap");
         }
         updated.mailVia = input.patch.mailVia;
       }
       for (const label of ["displayName", "groupName", "organization", "replyAddress"]) {
         if (input.patch[label] === undefined) continue;
         if (input.patch[label] === "") delete updated[label];
         else updated[label] = input.patch[label];
       }
       for (const flag of ["sessionOn", "apiOn", "imapOn", "smtpOn", "caOn"]) {
         if (typeof input.patch[flag] === "boolean") updated[flag] = input.patch[flag];
       }
       updated.modified = Date.now();
       if (input.patch.kind !== undefined) {
         if (input.patch.kind !== "jmap" && input.patch.kind !== "imap") {
           throw fail("bad_args", "kind must be jmap or imap");
         }
         updated.kind = input.patch.kind;
       }
       const applyServer = (prefix) => {
         const hostKey = `${prefix}Host`;
         if (input.patch[hostKey] === undefined && input.patch[`${prefix}Port`] === undefined &&
             input.patch[`${prefix}Security`] === undefined) {
           return;
         }
         if (input.patch[hostKey] === "") {
           delete updated[hostKey];
           delete updated[`${prefix}Port`];
           delete updated[`${prefix}Security`];
           return;
         }
         const host = input.patch[hostKey] !== undefined ? input.patch[hostKey] : updated[hostKey];
         const port = input.patch[`${prefix}Port`] !== undefined ? input.patch[`${prefix}Port`] : updated[`${prefix}Port`];
         const security = input.patch[`${prefix}Security`] !== undefined ? input.patch[`${prefix}Security`] : updated[`${prefix}Security`];
         if (typeof host !== "string" || host === "" || !Number.isInteger(port) || port < 1 || port > 65535 ||
             (security !== "ssl" && security !== "starttls")) {
           throw fail("bad_args", `${prefix} server, port, and security must be set together`);
         }
         updated[hostKey] = host;
         updated[`${prefix}Port`] = port;
         updated[`${prefix}Security`] = security;
       };
       applyServer("imap");
       applyServer("smtp");
       accounts = accounts.map((a) => (a.id === input.id ? updated : a));
       return structuredClone(updated);
     }
     if (cmd === "account.remove") {
       const before = accounts.length;
       accounts = accounts.filter((a) => a.id !== input.id);
       if (accounts.length === before) {
         throw fail("not_found", "account not found");
       }
       return { id: input.id };
     }
     if (cmd === "account.set_secret") {
       if (typeof input.id !== "string" || input.id === "") {
         throw fail("bad_args", "id is required");
       }
       if (!accounts.find((a) => a.id === input.id)) {
         throw fail("not_found", "account not found");
       }
       if (typeof input.secret !== "string" || input.secret === "") {
         throw fail("bad_args", "secret is required");
       }
       savedSecrets.set(input.id, input.secret);
       return { id: input.id };
     }
     if (cmd === "account.discover") {
       const m = typeof input.email === "string" ? /^[^@\s]+@([a-z0-9.-]+)$/i.exec(input.email) : null;
       if (!m) {
         throw fail("bad_args", "email must look like name@domain");
       }
       const domain = m[1].toLowerCase();
       if (domain === "missing.example") {
         throw fail("not_found", `no JMAP session found for ${domain} (server returned 404)`);
       }
       if (domain === "imap.example") {
         return {
           via: "autoconfig",
           username: input.email,
           imap: { host: "imap.imap.example", port: 993, security: "ssl" },
           smtp: { host: "smtp.imap.example", port: 587, security: "starttls" },
         };
       }
       const found = {
         sessionUrl: `https://mail.${domain}/jmap/session`,
         apiUrl: `https://mail.${domain}/jmap/`,
         via: "srv",
         username: input.email,
       };
       if (domain === "both.example") {
         found.via = "autoconfig";
         found.imap = { host: "imap.both.example", port: 993, security: "ssl" };
         found.smtp = { host: "smtp.both.example", port: 465, security: "ssl" };
       }
       return found;
     }
     if (cmd === "account.test") {
       let secret = typeof input.secret === "string" ? input.secret : "";
       if (secret === "" && typeof input.id === "string" && input.id !== "") {
         if (!accounts.find((a) => a.id === input.id)) {
           throw fail("not_found", "account not found");
         }
         secret = savedSecrets.get(input.id) || "";
         if (secret === "") {
           throw fail("bad_args", "no saved password for this account");
         }
       }
       if (secret === "") {
         throw fail("bad_args", "secret is required");
       }
       if (typeof input.username !== "string" || input.username.trim() === "") {
         throw fail("bad_args", "username is required");
       }
       if (typeof input.sessionUrl !== "string" || !input.sessionUrl.startsWith("https://")) {
         throw fail("bad_args", "sessionUrl must be https://");
       }
       if (secret === "wrong") {
         throw fail("auth", "The credentials were rejected by the server.");
       }
       /* K-Q7: https://redirect.<host>/... answers from https://mail.<host>/jmap/session,
          a cross-host redirect, so Authorization was dropped. */
       const hop = /^https:\/\/redirect\.([^/]+)\//.exec(input.sessionUrl);
       const sessionUrl = hop ? `https://mail.${hop[1]}/jmap/session` : input.sessionUrl;
       const host = /^https:\/\/([^/]+)/.exec(sessionUrl);
       const apiUrl = host ? `https://${host[1]}/jmap/` : "";
       const caps = ["mail", "submission", "contacts", "calendars", "files"];
       /* K-Q10: a verified test of a saved account is stored. */
       const saved = typeof input.id === "string" ? accounts.find((a) => a.id === input.id) : null;
       if (saved && !hop) {
         saved.capabilities = [...caps];
         saved.capabilitiesChecked = new Date().toISOString();
       }
       return {
         ok: true,
         capabilities: caps,
         accounts: hop ? [] : [{ id: "test-account", name: "Test Account" }],
         sessionUrl,
         apiUrl,
         authSent: !hop,
       };
     }
     if (cmd === "debug.activity_demo") {
      if (!Number.isInteger(input.steps) || !Number.isInteger(input.ms)) {
        throw fail("bad_args", "steps and ms are required");
      }
      return { id: "act-1" };
    }
    if (cmd === "log.client") {
      if (typeof input.subsystem !== "string" || typeof input.level !== "string" || typeof input.message !== "string") {
        throw fail("bad_args", "log.client requires subsystem, level, and message");
      }
      return {};
    }
    if (cmd === "log.tail") {
      return { lines: logHistory.slice(-10000).map(({ session, ...line }) => ({ ...line, marks: Array.isArray(line.marks) ? line.marks : [] })) };
    }
    if (cmd === "log.query") {
      if (!Number.isInteger(input.limit) || input.limit < 1 || input.limit > 10000) {
        throw fail("bad_args", "limit must be an integer from 1 to 10000");
      }
      const current = logHistory.reduce((max, line) => Math.max(max, line.session || 1), 1);
      const wanted = input.session === "current" ? current : input.session === "previous" ? current - 1 : null;
      const kept = logHistory.filter((line) => {
        const ms = Date.parse(line.ts);
        return (input.beforeSeq === undefined || line.seq < input.beforeSeq)
          && (input.since === undefined || ms >= input.since)
          && (input.until === undefined || ms < input.until)
          && (wanted === null || (line.session || 1) === wanted)
          && (!Array.isArray(input.levels) || input.levels.includes(line.level));
      });
      const page = kept.slice(-input.limit).map((line) => ({ ...line, session: line.session || 1, marks: Array.isArray(line.marks) ? line.marks : [] }));
      const sessions = {};
      for (const line of page) {
        const first = logHistory.find((row) => (row.session || 1) === line.session);
        sessions[String(line.session)] = first ? Date.parse(first.ts) : 0;
      }
      return { lines: page, sessions, currentSession: current };
    }
    if (cmd === "watchdog.beat") {
      if (input.op !== undefined && typeof input.op !== "string") {
        throw fail("bad_args", "op is not a string");
      }
      return {};
    }
    if (cmd === "watchdog.list") {
      return { rows: [] };
    }
    if (cmd === "watchdog.status") {
      return {
        jsAgeMs: 0,
        hostAgeMs: 0,
        jsArmed: true,
        hostArmed: true,
        uiVisible: true,
        webkitResponsive: 1,
        threads: [],
      };
    }
    if (cmd === "log.stats" || cmd === "log.trim") {
      if (cmd === "log.trim") {
        if (input.mb !== undefined) {
          if (!Number.isInteger(input.mb) || input.mb < 1 || input.mb > 100) {
            throw fail("bad_args", "mb must be an integer from 1 to 100");
          }
          logCapMb = input.mb;
        }
        const keep = Math.floor((logCapMb * 1024 * 1024) / LOG_ROW_BYTES);
        logHistory = logHistory.slice(-keep);
      }
      const oldest = logHistory[0];
      return {
        bytes: logHistory.length * LOG_ROW_BYTES,
        records: logHistory.length,
        oldestSeq: oldest ? oldest.seq : null,
        oldestTs: oldest ? Date.parse(oldest.ts) : null,
        capMb: logCapMb,
      };
    }
    if (cmd === "log.trim_preview") {
      if (!Number.isInteger(input.mb) || input.mb < 1 || input.mb > 100) {
        throw fail("bad_args", "mb must be an integer from 1 to 100");
      }
      const kept = logHistory.slice(-Math.floor((input.mb * 1024 * 1024) / LOG_ROW_BYTES));
      return {
        bytes: kept.length * LOG_ROW_BYTES,
        records: kept.length,
        oldestTs: kept.length > 0 ? Date.parse(kept[0].ts) : null,
      };
    }
    if (cmd === "export.write_bytes") {
      if (typeof input.path !== "string" || typeof input.base64 !== "string" || input.base64 === "") {
        throw fail("bad_args", "export.write_bytes requires path and base64");
      }
      let bin;
      try {
        bin = atob(input.base64);
      } catch {
        throw fail("bad_args", "base64 is not valid");
      }
      if (bin.length === 0) {
        throw fail("bad_args", "base64 is not valid");
      }
      exportFiles.set(input.path, bin);
      return { bytes: bin.length };
    }
    if (cmd === "export.write_text") {
      if (typeof input.path !== "string" || typeof input.text !== "string") {
        throw fail("bad_args", "export.write_text requires path and text");
      }
      exportFiles.set(input.path, input.text);
      return { bytes: new TextEncoder().encode(input.text).length };
    }
    if (cmd === "export.read_text") {
      if (typeof input.path !== "string" || input.path === "") {
        throw fail("bad_args", "export.read_text requires path");
      }
      if (!exportFiles.has(input.path)) {
        throw fail("bad_args", "file does not exist");
      }
      return { text: exportFiles.get(input.path) };
    }
    if (cmd === "log.export") {
      if (typeof input.path !== "string" || !isObject(input.filter)) {
        throw fail("bad_args", "log.export requires path and filter");
      }
      return { lines: 0 };
    }
    if (cmd === "log.live") {
      if (typeof input.on !== "boolean") {
        throw fail("bad_args", "log.live requires on");
      }
      return {};
    }
    throw fail("bad_args", `unknown command ${cmd}`);
  }

  return {
    seen,
    setLogHistory(lines) {
      logHistory = Array.isArray(lines) ? lines.slice() : [];
    },
    call,
    on(handler) {
      listeners.add(handler);
      return () => listeners.delete(handler);
    },
    emit(name, payload) {
      for (const handler of listeners) {
        handler(name, payload);
      }
    },
  };
}
