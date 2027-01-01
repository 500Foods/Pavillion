const LEVEL_NAMES = ["error", "warn", "info", "debug", "trace"];

function levelName(level) {
  if (typeof level === "number") {
    return LEVEL_NAMES[level] || "info";
  }
  return level;
}

/* A transport is { call(cmd, args) -> Promise, on(handler) -> unsubscribe }.
   Screens use the methods below and api.on(name, fn). They never see the transport. */
export function createApi(transport) {
  function call(cmd, args) {
    return transport.call(cmd, args ?? {});
  }

  return {
    system: {
      status() {
        return call("system.status", {});
      },
      version() {
        return call("system.version", {});
      },
    },
    cache: {
      usage(args) {
        return call("cache.usage", args ?? {});
      },
    },
    prefs: {
      get() {
        return call("prefs.get", {});
      },
      set(patch) {
        return call("prefs.set", patch);
      },
      ui: {
        get() {
          return call("prefs.ui.get", {});
        },
        set(blob) {
          return call("prefs.ui.set", blob);
        },
      },
    },
    themes: {
      list() {
        return call("themes.list", {});
      },
      ensure(body) {
        return call("themes.ensure", body ?? {});
      },
      folder: {
        set(folder) {
          return call("themes.folder.set", { folder });
        },
      },
    },
    activity: {
      list(query) {
        return call("activity.list", query ?? {});
      },
      cancel(id) {
        return call("activity.cancel", { id });
      },
       dismiss(id) {
         return call("activity.dismiss", { id });
       },
     },
     account: {
       list() {
         return call("account.list", {});
       },
       print(id) {
         return call("account.print", { id });
       },
       add(body) {
         return call("account.add", body ?? {});
       },
       update(id, patch) {
         return call("account.update", { id, patch });
       },
       remove(id, purgeLocal) {
         return call("account.remove", { id, purgeLocal });
       },
       test(body) {
         return call("account.test", body ?? {});
       },
      discover(body) {
        return call("account.discover", body ?? {});
      },
      setSecret(id, secret) {
        return call("account.set_secret", { id, secret });
      },
     },
    sync: {
      now(body) {
        return call("sync.now", body ?? {});
      },
    },
    smartfolder: {
      list() {
        return call("smartfolder.list", {});
      },
      get(body) {
        return call("smartfolder.get", body ?? {});
      },
      create(body) {
        return call("smartfolder.create", body ?? {});
      },
      rename(body) {
        return call("smartfolder.rename", body ?? {});
      },
      delete(body) {
        return call("smartfolder.delete", body ?? {});
      },
      set(body) {
        return call("smartfolder.set", body ?? {});
      },
    },
    mailbox: {
      list(body) {
        const args = {};
        if (body && typeof body.accountId === "string" && body.accountId !== "") {
          args.accountId = body.accountId;
        }
        return call("mailbox.list", args);
      },
      create(body) {
        return call("mailbox.create", body ?? {});
      },
      rename(body) {
        return call("mailbox.rename", body ?? {});
      },
      delete(body) {
        return call("mailbox.delete", body ?? {});
      },
      move(body) {
        return call("mailbox.move", body ?? {});
      },
      subscribe(body) {
        return call("mailbox.subscribe", body ?? {});
      },
    },
    search: {
      run(body) {
        const args = {};
        if (body && typeof body.query === "string") {
          args.query = body.query;
        }
        if (body && body.scope && typeof body.scope === "object") {
          args.scope = body.scope;
        }
        args.server = body && body.server === true;
        if (body && Number.isInteger(body.limit)) {
          args.limit = body.limit;
        }
        return call("search.run", args);
      },
    },
    index: {
      rebuild() {
        return call("index.rebuild", {});
      },
    },
    message: {
      list(body) {
        const view = body && body.view;
        return call("message.list", { view });
      },
      get(body) {
        const args = {};
        if (body && typeof body.id === "string") {
          args.id = body.id;
        }
        if (body && typeof body.allowRemote === "boolean") {
          args.allowRemote = body.allowRemote;
        }
        if (body && typeof body.trusted === "boolean") {
          args.trusted = body.trusted;
        }
        return call("message.get", args);
      },
      thread(body) {
        const args = {};
        if (body && typeof body.id === "string") {
          args.id = body.id;
        }
        if (body && typeof body.mailboxId === "string" && body.mailboxId !== "") {
          args.mailboxId = body.mailboxId;
        }
        return call("thread.get", args);
      },
      print(body) {
        const args = {};
        if (body && typeof body.id === "string") {
          args.id = body.id;
        }
        if (body && typeof body.tab === "string") {
          args.tab = body.tab;
        }
        return call("message.print", args);
      },
      raw(body) {
        const args = {};
        if (body && typeof body.id === "string") {
          args.id = body.id;
        }
        if (body && typeof body.destPath === "string" && body.destPath !== "") {
          args.destPath = body.destPath;
        }
        return call("message.raw", args);
      },
      setFlags(body) {
        return call("message.set_flags", body ?? {});
      },
      move(body) {
        return call("message.move", body ?? {});
      },
      archive(body) {
        return call("message.archive", body ?? {});
      },
      delete(body) {
        return call("message.delete", body ?? {});
      },
    },
    contact: {
      autocomplete(body) {
        return call("contact.autocomplete", body ?? {});
      },
      list(body) {
        return call("contact.list", body ?? {});
      },
      get(body) {
        return call("contact.get", body ?? {});
      },
      save(body) {
        return call("contact.save", body ?? {});
      },
      move(body) {
        return call("contact.move", body ?? {});
      },
      delete(body) {
        return call("contact.delete", body ?? {});
      },
      allowRemote(body) {
        return call("contact.allow_remote", body ?? {});
      },
    },
    addressbook: {
      list(body) {
        const args = {};
        if (body && typeof body.accountId === "string" && body.accountId !== "") {
          args.accountId = body.accountId;
        }
        return call("addressbook.list", args);
      },
      create(body) {
        return call("addressbook.create", body ?? {});
      },
      rename(body) {
        return call("addressbook.rename", body ?? {});
      },
      delete(body) {
        return call("addressbook.delete", body ?? {});
      },
    },
    contactsmart: {
      list() {
        return call("contactsmart.list", {});
      },
      get(body) {
        return call("contactsmart.get", body ?? {});
      },
      create(body) {
        return call("contactsmart.create", body ?? {});
      },
      rename(body) {
        return call("contactsmart.rename", body ?? {});
      },
      delete(body) {
        return call("contactsmart.delete", body ?? {});
      },
      set(body) {
        return call("contactsmart.set", body ?? {});
      },
    },
    identity: {
      list(body) {
        const args = {};
        if (body && typeof body.accountId === "string" && body.accountId !== "") {
          args.accountId = body.accountId;
        }
        return call("identity.list", args);
      },
    },
    draft: {
      new(body) {
        return call("draft.new", body ?? {});
      },
      get(body) {
        return call("draft.get", body ?? {});
      },
      save(body) {
        return call("draft.save", body ?? {});
      },
      discard(body) {
        return call("draft.discard", body ?? {});
      },
      attach(body) {
        return call("draft.attach", body ?? {});
      },
      detach(body) {
        return call("draft.detach", body ?? {});
      },
      mime(body) {
        return call("draft.mime", body ?? {});
      },
    },
    signature: {
      list(body) {
        return call("signature.list", body ?? {});
      },
      set(body) {
        return call("signature.set", body ?? {});
      },
      delete(body) {
        return call("signature.delete", body ?? {});
      },
    },
    html: {
      sanitize(body) {
        return call("html.sanitize", body ?? {});
      },
    },
    attachment: {
      open(body) {
        const args = {};
        if (body && typeof body.messageId === "string") {
          args.messageId = body.messageId;
        }
        if (body && typeof body.partId === "string") {
          args.partId = body.partId;
        }
        return call("attachment.open", args);
      },
      save(body) {
        const args = {};
        if (body && typeof body.messageId === "string") {
          args.messageId = body.messageId;
        }
        if (body && typeof body.partId === "string") {
          args.partId = body.partId;
        }
        if (body && typeof body.destPath === "string") {
          args.destPath = body.destPath;
        }
        return call("attachment.save", args);
      },
      saveAll(body) {
        const args = {};
        if (body && typeof body.messageId === "string") {
          args.messageId = body.messageId;
        }
        if (body && typeof body.destDir === "string") {
          args.destDir = body.destDir;
        }
        return call("attachment.save_all", args);
      },
    },
    link: {
      open(body) {
        return call("link.open", { url: body && typeof body.url === "string" ? body.url : "" });
      },
    },
    debug: {
      activityDemo(body) {
        return call("debug.activity_demo", body ?? {});
      },
    },
    exports: {
      /* D-9: read a dialog-picked text file (API.md). */
      readText({ path }) {
        return call("export.read_text", { path });
      },
      /* D-10: write page-built text to a dialog-picked path (API.md). */
      writeText({ path, text }) {
        return call("export.write_text", { path, text });
      },
      /* D-9: write a dialog-picked binary file, such as the edited PNG (API.md). */
      writeBytes({ path, base64 }) {
        return call("export.write_bytes", { path, base64 });
      },
    },
    watchdog: {
      beat(body) {
        return call("watchdog.beat", body ?? {});
      },
      list(query) {
        return call("watchdog.list", query ?? {});
      },
      status() {
        return call("watchdog.status", {});
      },
    },
    log: {
      client({ subsystem, level, message }) {
        return call("log.client", { subsystem, level: levelName(level), message });
      },
      tail(query) {
        return call("log.tail", query ?? {});
      },
      export(body) {
        return call("log.export", body ?? {});
      },
      live(body) {
        return call("log.live", body ?? {});
      },
      query(query) {
        return call("log.query", query ?? {});
      },
      stats() {
        return call("log.stats", {});
      },
      trimPreview(mb) {
        return call("log.trim_preview", { mb });
      },
      trim(mb) {
        return call("log.trim", mb === undefined ? {} : { mb });
      },
    },
    asset: {
      put(body) {
        return call("asset.put", body ?? {});
      },
      import(body) {
        return call("asset.import", body ?? {});
      },
      fetch(body) {
        return call("asset.fetch", body ?? {});
      },
      read(body) {
        return call("asset.read", body ?? {});
      },
      list() {
        return call("asset.list", {});
      },
      delete(body) {
        return call("asset.delete", body ?? {});
      },
    },
    mark: {
      list() {
        return call("mark.list", {});
      },
      set(body) {
        return call("mark.set", body ?? {});
      },
    },
    undo: {
      put(body) {
        return call("undo.put", body ?? {});
      },
      get(body) {
        return call("undo.get", body ?? {});
      },
      drop(body) {
        return call("undo.drop", body ?? {});
      },
      run(body) {
        return call("undo.run", body ?? {});
      },
    },
    iconlib: {
      refresh(body) {
        return call("iconlib.refresh", body ?? {});
      },
      search(body) {
        return call("iconlib.search", body ?? {});
      },
    },
    on(name, fn) {
      return transport.on((eventName, payload) => {
        if (eventName === name) {
          fn(payload);
        }
      });
    },
    /* Releases the transport's event listener (shell stop). */
    stop() {
      if (typeof transport.stop === "function") {
        transport.stop();
      }
    },
  };
}
