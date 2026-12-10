/* Every icon the page paints. Account icons and profile photos are callers, not rows. */
import { paintIcon, warnIconOnce } from "../iconsan.js";

const SOLID = "fa-solid";

function fa(cls) {
  return `<i class="${cls}"></i>`;
}

function row(key, section, label, cls, extra = {}) {
  return {
    key,
    section,
    label,
    default: fa(cls),
    presets: [],
    smallChrome: extra.smallChrome === true,
    sizeHint: extra.sizeHint || 0,
    cssVar: extra.cssVar || "",
  };
}

function nav(key, label, cls, extra = {}) {
  return row(`nav.${key}`, "Nav", label, cls, {
    smallChrome: true,
    sizeHint: 20,
    cssVar: `--pav-icon-${key}`,
    ...extra,
  });
}

export const REGISTRY = [
  {
    key: "nav.mail",
    section: "Nav",
    label: "Mail",
    default: `<img src="pav-system:mark" alt="">`,
    presets: [],
    smallChrome: true,
    sizeHint: 20,
    cssVar: "--pav-icon-mail",
  },
  nav("contacts", "Contacts", `${SOLID} fa-address-book`),
  nav("calendars", "Calendars", `${SOLID} fa-calendar-days`),
  nav("tasks", "Tasks", `${SOLID} fa-list-check`),
  nav("files", "Files", `${SOLID} fa-folder`),
  nav("notes", "Notes", `${SOLID} fa-note-sticky`),
  nav("argent", "Argent", `${SOLID} fa-coins`),
  nav("bots", "Grok Bots", `${SOLID} fa-ghost`),
  nav("github", "GitHub", "fa-brands fa-github"),
  nav("activity", "Activity", `${SOLID} fa-timeline`),
  nav("settings", "Settings", `${SOLID} fa-gear`),
  nav("update", "Update", `${SOLID} fa-up-down`),
  nav("help", "Help", `${SOLID} fa-circle-question`),

  row("mail.tree.star", "Mail", "Star", `${SOLID} fa-star`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tree.heart", "Mail", "Heart", `${SOLID} fa-heart`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tree.cloud", "Mail", "Cloud", `${SOLID} fa-cloud`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.inbox", "Mail", "Inbox", `${SOLID} fa-inbox`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.drafts", "Mail", "Drafts", `${SOLID} fa-file-pen`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.sent", "Mail", "Sent", `${SOLID} fa-paper-plane`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.archive", "Mail", "Archive", `${SOLID} fa-box-archive`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.junk", "Mail", "Junk", `${SOLID} fa-ban`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.trash", "Mail", "Trash", `${SOLID} fa-trash`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.account", "Mail", "Account", `${SOLID} fa-user`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.folder", "Mail", "Folder", `${SOLID} fa-folder`, { smallChrome: true, sizeHint: 16 }),
  row("mail.role.error", "Mail", "Error", `${SOLID} fa-circle-exclamation`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.flag", "Mail list", "Flag", `${SOLID} fa-flag`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.reply", "Mail list", "Reply", `${SOLID} fa-reply`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.share", "Mail list", "Share", `${SOLID} fa-share`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.file", "Mail list", "Attachment", `${SOLID} fa-paperclip`, { smallChrome: true, sizeHint: 16 }),

  row("tree.account", "Tree", "Account", `${SOLID} fa-user`, { smallChrome: true, sizeHint: 16 }),
  row("tree.mailbox", "Tree", "Mailbox", `${SOLID} fa-envelope`, { smallChrome: true, sizeHint: 16 }),
  row("tree.folder", "Tree", "Folder", `${SOLID} fa-folder`, { smallChrome: true, sizeHint: 16 }),
  row("tree.calendar", "Tree", "Calendar", `${SOLID} fa-calendar-days`, { smallChrome: true, sizeHint: 16 }),
  row("tree.addressbook", "Tree", "Address book", `${SOLID} fa-address-book`, { smallChrome: true, sizeHint: 16 }),
  row("tree.group", "Tree", "Group", `${SOLID} fa-users`, { smallChrome: true, sizeHint: 16 }),
  row("tree.error", "Tree", "Error", `${SOLID} fa-circle-exclamation`, { smallChrome: true, sizeHint: 16 }),
  row("tree.disclosure", "Tree", "Disclosure", `${SOLID} fa-chevron-right`, { smallChrome: true, sizeHint: 16 }),
  row("tree.group.chevron", "Tree", "Group disclosure", `${SOLID} fa-chevron-down`, { smallChrome: true, sizeHint: 16 }),

  row("table.sort", "Tables", "Sort", `${SOLID} fa-sort`, { smallChrome: true, sizeHint: 14 }),
  row("table.sort.asc", "Tables", "Sort ascending", `${SOLID} fa-sort-up`, { smallChrome: true, sizeHint: 14 }),
  row("table.sort.desc", "Tables", "Sort descending", `${SOLID} fa-sort-down`, { smallChrome: true, sizeHint: 14 }),
  row("table.current", "Tables", "Current row", `${SOLID} fa-caret-right`, { smallChrome: true, sizeHint: 14 }),
  row("table.editing", "Tables", "Editing", `${SOLID} fa-pen`, { smallChrome: true, sizeHint: 14 }),
  row("table.menu", "Tables", "Columns", `${SOLID} fa-ellipsis-vertical`, { smallChrome: true, sizeHint: 14 }),

  row("tab.message", "Tabs", "Message", `${SOLID} fa-envelope`, { smallChrome: true, sizeHint: 16 }),
  row("tab.contact", "Tabs", "Contact", `${SOLID} fa-address-card`, { smallChrome: true, sizeHint: 16 }),
  row("tab.event", "Tabs", "Event", `${SOLID} fa-calendar-day`, { smallChrome: true, sizeHint: 16 }),
  row("tab.file", "Tabs", "File", `${SOLID} fa-file`, { smallChrome: true, sizeHint: 16 }),
  row("tab.draft", "Tabs", "Draft", `${SOLID} fa-pen-to-square`, { smallChrome: true, sizeHint: 16 }),
  row("tab.browse", "Tabs", "Browse", `${SOLID} fa-globe`, { smallChrome: true, sizeHint: 16 }),

  row("features.grip", "Features", "Drag", `${SOLID} fa-bars`, { smallChrome: true, sizeHint: 16 }),
  row("features.check", "Features", "Shown", `${SOLID} fa-square-check`, { smallChrome: true, sizeHint: 16 }),
  row("features.check.off", "Features", "Hidden", `${SOLID} fa-square`, { smallChrome: true, sizeHint: 16 }),

  row("help.back", "Help", "Back", `${SOLID} fa-arrow-left`),
  row("help.copy", "Help", "Copy", `${SOLID} fa-copy`),
  row("help.save", "Help", "Save", `${SOLID} fa-save`),
  row("help.print", "Help", "Print", `${SOLID} fa-print`),
  row("help.chevron", "Help", "Expand", `${SOLID} fa-chevron-right`, { smallChrome: true, sizeHint: 16 }),
  row("help.chevron.left", "Help", "Collapse", `${SOLID} fa-chevron-left`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.all", "Help", "All", `${SOLID} fa-heart`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.pages", "Help", "Pages", `${SOLID} fa-star`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.dev", "Help", "Dev", `${SOLID} fa-flag`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.settings", "Help", "Settings", `${SOLID} fa-bookmark`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.mail", "Help", "Mail", `${SOLID} fa-tag`, { smallChrome: true, sizeHint: 16 }),

  row("module.refresh", "Module bars", "Refresh", `${SOLID} fa-arrows-rotate`),
  row("module.first", "Module bars", "First", `${SOLID} fa-backward-step`),
  row("module.prev", "Module bars", "Previous", `${SOLID} fa-chevron-left`),
  row("module.next", "Module bars", "Next", `${SOLID} fa-chevron-right`),
  row("module.last", "Module bars", "Last", `${SOLID} fa-forward-step`),

  row("accounts.add", "Accounts", "Add", `${SOLID} fa-plus`),
  row("accounts.clone", "Accounts", "Clone", `${SOLID} fa-clone`),
  row("accounts.delete", "Accounts", "Delete", `${SOLID} fa-trash`),
  row("accounts.export", "Accounts", "Export", `${SOLID} fa-file-export`),
  row("accounts.test", "Accounts", "Test", `${SOLID} fa-flask`),
  row("accounts.save", "Accounts", "Save", `${SOLID} fa-floppy-disk`),
  row("accounts.detect", "Accounts", "Autodetect", `${SOLID} fa-wand-magic-sparkles`),
  row("accounts.section.account", "Accounts", "Account", `${SOLID} fa-mailbox-flag-up`),
  row("accounts.section.identity", "Accounts", "Identity", `${SOLID} fa-id-card`),
  row("accounts.section.server", "Accounts", "Server", `${SOLID} fa-server`),
  row("accounts.section.credentials", "Accounts", "Credentials", `${SOLID} fa-key`),
  row("accounts.section.services", "Accounts", "Services", `${SOLID} fa-layer-group`),
  row("accounts.section.functions", "Accounts", "Functions", `${SOLID} fa-bolt`),
  row("accounts.column.mail", "Accounts", "Mail column", `${SOLID} fa-paper-plane fa-rotate-270`, { smallChrome: true, sizeHint: 16 }),

  row("settings.help", "Settings", "Help", `${SOLID} fa-circle-question`, { smallChrome: true, sizeHint: 16 }),
  row("settings.apply", "Settings", "Apply", `${SOLID} fa-check`),
  row("ui.checkbox", "UI", "Checkbox", "fa-regular fa-square"),
  row("ui.check", "UI", "Check", `${SOLID} fa-check`),
  row("ui.cancel", "UI", "Cancel", `${SOLID} fa-xmark`),
  row("ui.export", "UI", "Export", `${SOLID} fa-download`),
  row("ui.import", "UI", "Import", `${SOLID} fa-upload`),
  row("ui.revert", "UI", "Revert", `${SOLID} fa-rotate-left`),
  row("log.settings", "Logs", "Log settings", `${SOLID} fa-gear`, { smallChrome: true, sizeHint: 16 }),

  row("activity.mail", "Activity", "Mail", `${SOLID} fa-paper-plane fa-rotate-270`, { smallChrome: true, sizeHint: 16 }),
  row("activity.account", "Activity", "Account", `${SOLID} fa-circle`, { smallChrome: true, sizeHint: 16 }),
  row("activity.sync.mail", "Activity", "Mail sync", `${SOLID} fa-envelope`),
  row("activity.sync.contacts", "Activity", "Contacts sync", `${SOLID} fa-address-book`),
  row("activity.sync.calendar", "Activity", "Calendar sync", `${SOLID} fa-calendar-days`),
  row("activity.sync.files", "Activity", "Files sync", `${SOLID} fa-folder`),
  row("activity.body.fetch", "Activity", "Fetch body", `${SOLID} fa-file-lines`),
  row("activity.attachment", "Activity", "Attachment", `${SOLID} fa-paperclip`),
  row("activity.files.upload", "Activity", "Upload", `${SOLID} fa-arrow-up-from-bracket`),
  row("activity.files.download", "Activity", "Download", `${SOLID} fa-download`),
  row("activity.send", "Activity", "Send", `${SOLID} fa-paper-plane`),
  row("activity.index", "Activity", "Index", `${SOLID} fa-magnifying-glass`),
  row("activity.rules", "Activity", "Rules", `${SOLID} fa-filter`),
  row("activity.import", "Activity", "Import", `${SOLID} fa-file-import`),
  row("activity.export", "Activity", "Export", `${SOLID} fa-file-export`),
  row("activity.retention", "Activity", "Retention", `${SOLID} fa-broom`),
  row("activity.cache", "Activity", "Evict cache", `${SOLID} fa-box-archive`),
  row("activity.search", "Activity", "Server search", `${SOLID} fa-magnifying-glass`),
  row("activity.queue", "Activity", "Flush queue", `${SOLID} fa-list-check`),
  row("activity.discover", "Activity", "Configure account", `${SOLID} fa-wand-magic-sparkles`),
  row("activity.test", "Activity", "Test account", `${SOLID} fa-plug`),
];

const BY_KEY = new Map(REGISTRY.map((entry) => [entry.key, entry]));

/* The override map the page is painting. The shell publishes it. Callers
   that paint outside Settings read it so a saved icon survives a reload. */
let applied = {};

export function setAppliedIcons(icons) {
  applied = icons && typeof icons === "object" ? icons : {};
}

export function appliedIcons() {
  return applied;
}

export function registryEntry(key) {
  return BY_KEY.get(key) || null;
}

export function navEntries() {
  return REGISTRY.filter((entry) => entry.section === "Nav");
}

/* Class string from a shipped <i>. Empty when the default is not an <i>. */
export function iconClass(key) {
  const entry = registryEntry(key);
  if (!entry) {
    return "";
  }
  const match = /^<i class="([^"]+)"><\/i>$/.exec(entry.default);
  return match ? match[1] : "";
}

export function resolveIcon(key, options = {}) {
  const entry = registryEntry(key);
  if (!entry) {
    return { html: "", source: "missing" };
  }
  const icons = options.icons && typeof options.icons === "object" ? options.icons : {};
  const override = typeof icons[key] === "string" ? icons[key].trim() : "";
  if (override) {
    return { html: override, source: "override" };
  }
  const theme = typeof options.themeHtml === "string" ? options.themeHtml.trim() : "";
  if (theme && theme !== "none") {
    return { html: theme, source: "theme" };
  }
  return { html: entry.default, source: "shipped" };
}

function addIconClass(node) {
  try {
    node.classList.add("icon");
  } catch {
    const prev = node.getAttribute("class") || "";
    if (!prev.split(/\s+/).includes("icon")) {
      node.setAttribute("class", `${prev} icon`.trim());
    }
  }
}

/* One painted node. A failed override falls back to the shipped default. */
export function iconNode(key, options = {}) {
  const doc = options.documentRef || globalThis.document;
  const entry = registryEntry(key);
  if (!doc || !entry) {
    return null;
  }
  const resolved = resolveIcon(key, options);
  let painted = paintIcon(resolved.html, doc);
  let source = resolved.source;
  if (!painted.ok) {
    warnIconOnce(key, () => {
      if (typeof options.log === "function") {
        options.log(key);
      }
    });
    painted = paintIcon(entry.default, doc);
    source = "shipped";
  }
  const node = painted.ok && painted.fragment.firstElementChild
    ? painted.fragment.firstElementChild
    : doc.createElement("i");
  addIconClass(node);
  node.setAttribute("aria-hidden", "true");
  if (node.dataset) {
    node.dataset.iconKey = key;
    node.dataset.iconSource = source;
  }
  return node;
}

export const SYSTEM_ICONS = [{ id: "mark", label: "Roof mark", html: `<img src="pav-system:mark" alt="">` }];
