/* Every icon the page paints. Account icons and profile photos are callers, not rows.
   An entry with alias is hidden. It paints as that other icon.
   An alias may keep its own label, and a hint uses that name. */
import { paintIcon, warnIconOnce } from "../iconsan.js";
import { SUNEDITOR_DEFAULTS } from "./suneditor-defaults.js";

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

function alias(key, target, label, extra = {}) {
  const entry = { key, alias: target };
  if (typeof label === "string" && label !== "") {
    entry.label = label;
  }
  if (extra.cssVar) {
    entry.cssVar = extra.cssVar;
  }
  return entry;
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
  alias("mail.role.trash", "ui.trash", "Trash"),
  row("mail.role.account", "Mail", "Account", `${SOLID} fa-user`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.role.folder", "ui.folder", "Folder"),
  alias("mail.tree.settings", "nav.settings", "Smart folder settings"),
  row("mail.tree.rename", "Mail", "Rename folder", `${SOLID} fa-pen`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tree.subscribe", "Mail", "Subscribe", `${SOLID} fa-square-check`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tree.unsubscribe", "Mail", "Unsubscribe", `${SOLID} fa-xmark`, { smallChrome: true, sizeHint: 16 }),
  row("mail.nav.newSmart", "Mail", "New smart folder", `${SOLID} fa-plus`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.nav.newFolder", "ui.folder", "New folder"),
  alias("mail.nav.newSearch", "ui.search.glass", "New search smart folder"),
  alias("mail.nav.compose", "mail.toolbar.new", "Compose"),
  row("mail.compose.from", "Mail", "From", `${SOLID} fa-user`, { smallChrome: true, sizeHint: 16 }),
  row("mail.compose.replyTo", "Mail", "Reply-To", `${SOLID} fa-reply`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.compose.to", "ui.envelope", "To"),
  row("mail.compose.cc", "Mail", "Cc", `${SOLID} fa-copy`, { smallChrome: true, sizeHint: 16 }),
  row("mail.compose.bcc", "Mail", "Bcc", `${SOLID} fa-user-secret`, { smallChrome: true, sizeHint: 16 }),
  row("mail.compose.subject", "Mail", "Subject", `${SOLID} fa-heading`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.compose.discard", "ui.trash", "Discard"),
  alias("mail.compose.save", "ui.save", "Save"),
  alias("mail.compose.saveClose", "ui.save", "Save and Close"),
  row("mail.compose.send", "Mail", "Send", `${SOLID} fa-paper-plane`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.compose.attach", "ui.attach", "Attach"),
  row("mail.role.error", "Mail", "Error", `${SOLID} fa-circle-exclamation`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.flag", "Mail list", "Flag", `${SOLID} fa-flag`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.unread", "Mail list", "Unread", `${SOLID} fa-eye`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.list.reply", "mail.toolbar.reply", "Reply"),
  row("mail.toolbar.new", "Mail", "New", `${SOLID} fa-pen-to-square`, { smallChrome: true, sizeHint: 16 }),
  row("mail.toolbar.reply", "Mail", "Reply", `${SOLID} fa-reply`, { smallChrome: true, sizeHint: 16 }),
  row("mail.toolbar.replyAll", "Mail", "Reply all", `${SOLID} fa-reply-all`, { smallChrome: true, sizeHint: 16 }),
  row("mail.toolbar.forward", "Mail", "Forward", `${SOLID} fa-share`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.toolbar.forwardAttach", "ui.attach", "Forward as attachment"),
  row("mail.toolbar.mark", "Mail", "Mark", `${SOLID} fa-flag`, { smallChrome: true, sizeHint: 16 }),
  row("mail.toolbar.actions", "Mail", "Actions", `${SOLID} fa-ellipsis`, { smallChrome: true, sizeHint: 16 }),
  row("mail.toolbar.more", "Mail", "Search options", `${SOLID} fa-ellipsis-vertical`, { smallChrome: true, sizeHint: 16 }),
  row("mail.list.share", "Mail list", "Share", `${SOLID} fa-share`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.list.file", "ui.attach", "Attachment"),
  row("mail.reveal", "Mail", "Cc, Bcc, and Reply-To", `${SOLID} fa-chevron-right`, { smallChrome: true, sizeHint: 16 }),
  row("mail.ownTab", "Mail", "Open in a tab", `${SOLID} fa-arrow-up-right-from-square`, { smallChrome: true, sizeHint: 16 }),
  row("mail.palette", "Mail", "Actions", `${SOLID} fa-palette`, { smallChrome: true, sizeHint: 16 }),
  row("mail.trust", "Mail", "Trust this message", `${SOLID} fa-shield-halved`, { smallChrome: true, sizeHint: 16 }),
  row("mail.theme.sun", "Mail", "Light message", `${SOLID} fa-sun`, { smallChrome: true, sizeHint: 16 }),
  row("mail.theme.moon", "Mail", "Dark message", `${SOLID} fa-moon`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.print", "ui.print", "Print"),
  alias("mail.tab.message", "ui.envelope", "Message"),
  row("mail.tab.plain", "Mail", "Plain", `${SOLID} fa-align-left`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tab.translate", "Mail", "Translate", `${SOLID} fa-language`, { smallChrome: true, sizeHint: 16 }),
  alias("mail.tab.attachments", "ui.attach", "Attachments"),
  row("mail.tab.header", "Mail", "Header", `${SOLID} fa-list`, { smallChrome: true, sizeHint: 16 }),
  row("mail.tab.source", "Mail", "Source", `${SOLID} fa-code`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.image", "Mail", "Image attachment", `${SOLID} fa-file-image`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.pdf", "Mail", "PDF attachment", `${SOLID} fa-file-pdf`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.sheet", "Mail", "Spreadsheet attachment", `${SOLID} fa-file-excel`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.archive", "Mail", "Archive attachment", `${SOLID} fa-file-zipper`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.audio", "Mail", "Audio attachment", `${SOLID} fa-file-audio`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.video", "Mail", "Video attachment", `${SOLID} fa-file-video`, { smallChrome: true, sizeHint: 16 }),
  row("mail.attach.text", "Mail", "Text attachment", `${SOLID} fa-file-lines`, { smallChrome: true, sizeHint: 16 }),

  row("tree.account", "Tree", "Account", `${SOLID} fa-user`, { smallChrome: true, sizeHint: 16 }),
  alias("tree.mailbox", "ui.envelope", "Mailbox"),
  alias("tree.folder", "ui.folder", "Folder"),
  alias("tree.calendar", "nav.calendars", "Calendar"),
  alias("tree.addressbook", "nav.contacts", "Address book"),
  row("tree.group", "Tree", "Group", `${SOLID} fa-users`, { smallChrome: true, sizeHint: 16 }),
  row("tree.error", "Tree", "Error", `${SOLID} fa-circle-exclamation`, { smallChrome: true, sizeHint: 16 }),

  row("table.sort", "Tables", "Sort", `${SOLID} fa-sort`, { smallChrome: true, sizeHint: 14 }),
  row("table.sort.asc", "Tables", "Sort ascending", `${SOLID} fa-sort-up`, { smallChrome: true, sizeHint: 14 }),
  row("table.sort.desc", "Tables", "Sort descending", `${SOLID} fa-sort-down`, { smallChrome: true, sizeHint: 14 }),
  row("table.current", "Tables", "Current row", `${SOLID} fa-caret-right`, { smallChrome: true, sizeHint: 14 }),
  row("table.editing", "Tables", "Editing", `${SOLID} fa-pen`, { smallChrome: true, sizeHint: 14 }),
  row("table.menu", "Tables", "Columns", `${SOLID} fa-ellipsis-vertical`, { smallChrome: true, sizeHint: 14 }),
  row("table.options", "Tables", "Table options", `${SOLID} fa-sliders`),

  alias("tab.message", "ui.envelope", "Message"),
  row("tab.contact", "Tabs", "Contact", `${SOLID} fa-address-card`, { smallChrome: true, sizeHint: 16 }),
  row("tab.event", "Tabs", "Event", `${SOLID} fa-calendar-day`, { smallChrome: true, sizeHint: 16 }),
  row("tab.file", "Tabs", "File", `${SOLID} fa-file`, { smallChrome: true, sizeHint: 16 }),
  alias("tab.draft", "mail.toolbar.new", "Draft"),
  row("tab.browse", "Tabs", "Browse", `${SOLID} fa-globe`, { smallChrome: true, sizeHint: 16 }),

  row("features.grip", "Features", "Drag", `${SOLID} fa-bars`, { smallChrome: true, sizeHint: 16 }),
  row("features.check", "Features", "Shown", `${SOLID} fa-square-check`, { smallChrome: true, sizeHint: 16 }),
  row("features.check.off", "Features", "Hidden", `${SOLID} fa-square`, { smallChrome: true, sizeHint: 16 }),

  row("help.back", "Help", "Back", `${SOLID} fa-arrow-left`),
  row("help.copy", "Help", "Copy", `${SOLID} fa-copy`),
  row("help.save", "Help", "Save", `${SOLID} fa-save`),
  alias("help.print", "ui.print", "Print"),
  row("help.filter.all", "Help", "All", `${SOLID} fa-heart`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.pages", "Help", "Pages", `${SOLID} fa-star`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.dev", "Help", "Dev", `${SOLID} fa-flag`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.settings", "Help", "Settings", `${SOLID} fa-bookmark`, { smallChrome: true, sizeHint: 16 }),
  row("help.filter.mail", "Help", "Mail", `${SOLID} fa-tag`, { smallChrome: true, sizeHint: 16 }),
  row("filter.all", "Filters", "All", `${SOLID} fa-asterisk`, { smallChrome: true, sizeHint: 16 }),
  row("filter.expand", "Filters", "Expand all", `${SOLID} fa-angles-down`, { smallChrome: true, sizeHint: 16 }),
  row("filter.collapse", "Filters", "Collapse all", `${SOLID} fa-angles-up`, { smallChrome: true, sizeHint: 16 }),
  row("mail.filter.unthreaded", "Mail list", "Unthreaded", `${SOLID} fa-bars`, { smallChrome: true, sizeHint: 16 }),
  row("mail.filter.threaded", "Mail list", "Threaded", `${SOLID} fa-bars-staggered`, { smallChrome: true, sizeHint: 16 }),
  row("mail.filter.date", "Mail list", "Date", `${SOLID} fa-calendar-days`, { smallChrome: true, sizeHint: 16 }),
  row("mail.filter.domain", "Mail list", "Domain", `${SOLID} fa-toolbox`, { smallChrome: true, sizeHint: 16 }),
  row("filter.heart", "Filters", "Heart", `${SOLID} fa-heart`, { smallChrome: true, sizeHint: 16 }),
  row("filter.star", "Filters", "Star", `${SOLID} fa-star`, { smallChrome: true, sizeHint: 16 }),
  row("filter.bookmark", "Filters", "Bookmark", `${SOLID} fa-bookmark`, { smallChrome: true, sizeHint: 16 }),
  row("filter.tag", "Filters", "Tag", `${SOLID} fa-tag`, { smallChrome: true, sizeHint: 16 }),
  row("filter.clock", "Filters", "Clock", `${SOLID} fa-clock`, { smallChrome: true, sizeHint: 16 }),
  row("filter.briefcase", "Filters", "Briefcase", `${SOLID} fa-briefcase`, { smallChrome: true, sizeHint: 16 }),
  row("row.menu", "Rows", "Row menu", `${SOLID} fa-ellipsis`, { smallChrome: true, sizeHint: 16 }),
  alias("row.move", "ui.folder", "Move"),
  row("row.copy", "Rows", "Copy", `${SOLID} fa-copy`, { smallChrome: true, sizeHint: 16 }),
  alias("row.reply", "mail.toolbar.reply", "Reply"),
  row("row.forward", "Rows", "Forward", `${SOLID} fa-share`, { smallChrome: true, sizeHint: 16 }),
  alias("row.delete", "ui.trash", "Delete"),
  row("row.reload", "Rows", "Reload", `${SOLID} fa-rotate`, { smallChrome: true, sizeHint: 16 }),
  row("row.cancel", "Rows", "Cancel", `${SOLID} fa-xmark`, { smallChrome: true, sizeHint: 16 }),
  row("row.dismiss", "Rows", "Dismiss", `${SOLID} fa-eye-slash`, { smallChrome: true, sizeHint: 16 }),
  alias("row.save", "ui.save", "Save"),
  alias("row.print", "ui.print", "Print"),

  row("module.refresh", "Module bars", "Reload", `${SOLID} fa-arrows-rotate`),
  row("module.first", "Module bars", "First record", `${SOLID} fa-backward-step`),
  row("module.prev", "Module bars", "Previous record", `${SOLID} fa-chevron-left`),
  row("module.pagePrev", "Module bars", "Previous page", `${SOLID} fa-angles-left`),
  row("module.add", "Module bars", "Add", `${SOLID} fa-plus`),
  row("module.clone", "Module bars", "Clone", `${SOLID} fa-clone`),
  alias("module.delete", "ui.trash", "Delete"),
  row("module.export", "Module bars", "Export", `${SOLID} fa-file-export`),
  row("module.settings", "Module bars", "Settings", `${SOLID} fa-sliders`),
  alias("module.save", "ui.save", "Save"),
  row("module.open", "Module bars", "Open", `${SOLID} fa-arrow-up-right-from-square`),
  row("module.saveAll", "Module bars", "Save all", `${SOLID} fa-download`),
  row("module.pageNext", "Module bars", "Next page", `${SOLID} fa-angles-right`),
  row("module.next", "Module bars", "Next record", `${SOLID} fa-chevron-right`),
  row("module.last", "Module bars", "Last record", `${SOLID} fa-forward-step`),

  { key: "accounts.add", alias: "module.add" },
  { key: "accounts.clone", alias: "module.clone" },
  alias("accounts.delete", "ui.trash", "Delete"),
  row("accounts.import", "Accounts", "Import", `${SOLID} fa-file-import`),
  alias("accounts.export", "module.export", "Export"),
  alias("accounts.print", "ui.print", "Print"),
  alias("accounts.default", "ui.envelope", "Default account icon"),
  row("accounts.test", "Accounts", "Test", `${SOLID} fa-flask`),
  { key: "accounts.save", alias: "ui.save" },
  row("accounts.detect", "Accounts", "Autodetect", `${SOLID} fa-wand-magic-sparkles`),
  row("accounts.section.account", "Accounts", "Account", `${SOLID} fa-mailbox-flag-up`),
  row("accounts.section.identity", "Accounts", "Identity", `${SOLID} fa-id-card`),
  row("accounts.section.server", "Accounts", "Server", `${SOLID} fa-server`),
  row("accounts.section.credentials", "Accounts", "Credentials", `${SOLID} fa-key`),
  row("accounts.section.services", "Accounts", "Services", `${SOLID} fa-layer-group`),
  row("accounts.column.mail", "Accounts", "Mail column", `${SOLID} fa-paper-plane fa-rotate-270`, { smallChrome: true, sizeHint: 16 }),

  row("settings.nav.accounts", "Settings", "Accounts", `${SOLID} fa-users`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.assets", "Settings", "Assets", `${SOLID} fa-image`, { smallChrome: true, sizeHint: 16 }),
  alias("settings.nav.composer", "mail.toolbar.new", "Composer"),
  row("settings.nav.features", "Settings", "Features", `${SOLID} fa-sliders`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.fonts", "Settings", "Fonts", `${SOLID} fa-font`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.formats", "Settings", "Formats", `${SOLID} fa-calendar-day`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.icons", "Settings", "Icons", `${SOLID} fa-icons`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.libraries", "Settings", "Libraries", `${SOLID} fa-book`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.limits", "Settings", "Limits", `${SOLID} fa-gauge-high`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.log", "Settings", "Logs", `${SOLID} fa-scroll`, { smallChrome: true, sizeHint: 16 }),
  alias("settings.nav.mail", "ui.envelope", "Mail"),
  row("settings.nav.shortcuts", "Settings", "Shortcuts", `${SOLID} fa-keyboard`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.signatures", "Settings", "Signatures", `${SOLID} fa-signature`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.tabs", "Settings", "Tabs", `${SOLID} fa-window-restore`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.theme", "Settings", "Themes", `${SOLID} fa-palette`, { smallChrome: true, sizeHint: 16 }),
  row("settings.nav.zoom", "Settings", "Zooms", `${SOLID} fa-magnifying-glass`, { smallChrome: true, sizeHint: 16 }),
  row("settings.help", "Settings", "Help", `${SOLID} fa-circle-question`, { smallChrome: true, sizeHint: 16 }),
  row("settings.apply", "Settings", "Apply", `${SOLID} fa-check`),
  row("ui.disclosure", "UI", "Disclosure", `${SOLID} fa-chevron-right`, { smallChrome: true, sizeHint: 16 }),
  row("ui.menu", "UI", "Menu", `${SOLID} fa-bars`, { smallChrome: true, sizeHint: 16 }),
  row("ui.folder", "UI", "Folder", `${SOLID} fa-folder`, { smallChrome: true, sizeHint: 16 }),
  row("ui.attach", "UI", "Attachment", `${SOLID} fa-paperclip`, { smallChrome: true, sizeHint: 16 }),
  row("ui.trash", "UI", "Trash", `${SOLID} fa-trash`, { smallChrome: true, sizeHint: 16 }),
  row("ui.print", "UI", "Print", `${SOLID} fa-print`, { smallChrome: true, sizeHint: 16 }),
  row("ui.envelope", "UI", "Envelope", `${SOLID} fa-envelope`, { smallChrome: true, sizeHint: 16 }),
  row("ui.page", "UI", "Page", `${SOLID} fa-file-lines`, { smallChrome: true, sizeHint: 16 }),
  row("ui.checkbox", "UI", "Checkbox", "fa-regular fa-square"),
  row("ui.check", "UI", "Check", `${SOLID} fa-check`),
  row("ui.cancel", "UI", "Cancel", `${SOLID} fa-xmark`),
  row("ui.save", "UI", "Save", `${SOLID} fa-floppy-disk`),
  row("ui.color.add", "UI", "Add color", `${SOLID} fa-plus`),
  row("ui.color.remove", "UI", "Remove color", `${SOLID} fa-minus`),
  row("ui.export", "UI", "Export", `${SOLID} fa-download`),
  row("ui.import", "UI", "Import", `${SOLID} fa-upload`),
  row("ui.revert", "UI", "Revert", `${SOLID} fa-rotate-left`),
  row("ui.undo", "UI", "Undo", `${SOLID} fa-rotate-left`, { smallChrome: true, sizeHint: 16 }),
  row("ui.redo", "UI", "Redo", `${SOLID} fa-rotate-right`, { smallChrome: true, sizeHint: 16 }),
  row("ui.scroll.up", "UI", "Scroll up", `${SOLID} fa-chevron-up`, { smallChrome: true, sizeHint: 16 }),
  row("ui.scroll.down", "UI", "Scroll down", `${SOLID} fa-chevron-down`, { smallChrome: true, sizeHint: 16 }),
  row("ui.scroll.left", "UI", "Scroll left", `${SOLID} fa-chevron-left`, { smallChrome: true, sizeHint: 16 }),
  row("ui.scroll.right", "UI", "Scroll right", `${SOLID} fa-chevron-right`, { smallChrome: true, sizeHint: 16 }),
  row("ui.search.glass", "UI", "Search", `${SOLID} fa-magnifying-glass`, { smallChrome: true, sizeHint: 16 }),
  row("ui.search.clear", "UI", "Clear search", `${SOLID} fa-delete-left`, { smallChrome: true, sizeHint: 16 }),
  row("ui.search.history", "UI", "Search history", `${SOLID} fa-angle-down`, { smallChrome: true, sizeHint: 16 }),
  row("ui.search.options", "UI", "Search options", `${SOLID} fa-sliders`, { smallChrome: true, sizeHint: 16 }),
  row("ui.search.pin", "UI", "Pin search", `${SOLID} fa-thumbtack`, { smallChrome: true, sizeHint: 16 }),
  alias("ui.search.save", "ui.save", "Save search"),
  row("ui.search.icon", "UI", "Search icon", `${SOLID} fa-icons`, { smallChrome: true, sizeHint: 16 }),
  alias("log.settings", "nav.settings", "Log settings"),

  row("activity.mail", "Activity", "Mail", `${SOLID} fa-paper-plane fa-rotate-270`, { smallChrome: true, sizeHint: 16 }),
  row("activity.account", "Activity", "Account", `${SOLID} fa-circle`, { smallChrome: true, sizeHint: 16 }),
  alias("activity.sync.mail", "ui.envelope", "Mail sync"),
  alias("activity.sync.contacts", "nav.contacts", "Contacts sync"),
  alias("activity.sync.calendar", "nav.calendars", "Calendar sync"),
  alias("activity.sync.files", "ui.folder", "Files sync"),
  row("activity.body.fetch", "Activity", "Fetch body", `${SOLID} fa-file-lines`),
  alias("activity.attachment", "ui.attach", "Attachment"),
  row("activity.files.upload", "Activity", "Upload", `${SOLID} fa-arrow-up-from-bracket`),
  row("activity.files.download", "Activity", "Download", `${SOLID} fa-download`),
  row("activity.send", "Activity", "Send", `${SOLID} fa-paper-plane`),
  alias("activity.index", "ui.search.glass", "Index"),
  row("activity.rules", "Activity", "Rules", `${SOLID} fa-filter`),
  row("activity.import", "Activity", "Import", `${SOLID} fa-file-import`),
  alias("activity.export", "module.export", "Export"),
  row("activity.retention", "Activity", "Retention", `${SOLID} fa-broom`),
  row("activity.cache", "Activity", "Evict cache", `${SOLID} fa-box-archive`),
  alias("activity.search", "ui.search.glass", "Server search"),
  row("activity.queue", "Activity", "Flush queue", `${SOLID} fa-list-check`),
  row("activity.discover", "Activity", "Configure account", `${SOLID} fa-wand-magic-sparkles`),
  row("activity.test", "Activity", "Test account", `${SOLID} fa-plug`),
  /* One Disclosure icon. These names keep painting it, including a saved
     override that was stored under the old key. */
  { key: "tree.disclosure", alias: "ui.disclosure" },
  { key: "tree.group.chevron", alias: "ui.disclosure" },
  { key: "tree.expand", alias: "ui.disclosure" },
  { key: "tree.collapse", alias: "ui.disclosure" },
  { key: "help.chevron", alias: "ui.disclosure" },
  { key: "help.chevron.left", alias: "ui.disclosure" },
  { key: "mail.filter.chevron", alias: "ui.disclosure" },
  ...SUNEDITOR_DEFAULTS,
];

const BY_KEY = new Map(REGISTRY.map((entry) => [entry.key, entry]));

const ALIAS_KEYS = new Map();
for (const entry of REGISTRY) {
  if (!entry.alias) {
    continue;
  }
  const list = ALIAS_KEYS.get(entry.alias) || [];
  list.push(entry.key);
  ALIAS_KEYS.set(entry.alias, list);
}

/* The override map the page is painting. The shell publishes it. Callers
   that paint outside Settings read it so a saved icon survives a reload. */
let applied = {};

export function setAppliedIcons(icons) {
  applied = icons && typeof icons === "object" ? icons : {};
}

export function appliedIcons() {
  return applied;
}

/* The row Settings edits. An alias key resolves to that row. */
export function registryEntry(key) {
  const direct = BY_KEY.get(key);
  if (!direct) {
    return null;
  }
  if (!direct.alias) {
    return direct;
  }
  const target = BY_KEY.get(direct.alias);
  return target && !target.alias ? target : null;
}

/* Rail buttons, including a nav key that paints as another icon. */
export function navEntries() {
  return REGISTRY.filter((entry) => entry.section === "Nav" || (entry.alias && entry.key.startsWith("nav.")));
}

export function registryRecord(key) {
  return BY_KEY.get(key) || null;
}

/* Class string from a shipped <i>. Empty when the default is not an <i>. */
export function iconClass(key) {
  const entry = registryEntry(key);
  if (!entry || typeof entry.default !== "string") {
    return "";
  }
  const match = /^<i class="([^"]+)"><\/i>$/.exec(entry.default);
  return match ? match[1] : "";
}

/* Canonical override first, then one still stored under an older key. */
function storedOverride(icons, canonicalKey) {
  const direct = typeof icons[canonicalKey] === "string" ? icons[canonicalKey].trim() : "";
  if (direct) {
    return direct;
  }
  for (const aliasKey of ALIAS_KEYS.get(canonicalKey) || []) {
    const older = typeof icons[aliasKey] === "string" ? icons[aliasKey].trim() : "";
    if (older) {
      return older;
    }
  }
  return "";
}

export function resolveIcon(key, options = {}) {
  const entry = registryEntry(key);
  if (!entry) {
    return { html: "", source: "missing" };
  }
  const icons = options.icons && typeof options.icons === "object" ? options.icons : {};
  const override = storedOverride(icons, entry.key);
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
  for (const cls of ["icon", "fa-fw"]) {
    try {
      node.classList.add(cls);
    } catch {
      const prev = node.getAttribute("class") || "";
      if (!prev.split(/\s+/).includes(cls)) {
        node.setAttribute("class", `${prev} ${cls}`.trim());
      }
    }
  }
}

// The optional Font Awesome kit can drop data attributes when it replaces
// an <i> with an <svg>. It keeps non-FA classes on the replacement.
const KEY_PREFIX = "pav-key-";
export function paintedKey(node) {
  return node.getAttribute("data-icon-key") ||
    [...node.classList].find((name) => name.startsWith(KEY_PREFIX))?.slice(KEY_PREFIX.length);
}

/* One painted node. A failed override falls back to the shipped default.
   The node keeps the caller's key. An alias paints the shared picture. */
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
  if (node.localName === "i") node.classList.add(`${KEY_PREFIX}${key}`);
  node.setAttribute("aria-hidden", "true");
  if (node.dataset) {
    node.dataset.iconKey = key;
    node.dataset.iconSource = source;
  }
  return node;
}

export const SYSTEM_ICONS = [{ id: "mark", label: "Roof mark", html: `<img src="pav-system:mark" alt="">` }];
