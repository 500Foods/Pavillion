import { describe, expect, test } from "vitest";
import { createApi } from "./api.js";
import { mockTransport } from "./transport/mock.js";

function apiWith(transport) {
  return { api: createApi(transport), transport };
}

describe("createApi over the mock transport", () => {
  test("system.status returns the ready profile", async () => {
    const { api } = apiWith(mockTransport());
    const status = await api.system.status();
    expect(status.profileName).toBe("Default");
    expect(status.profileId).toBe("default");
    expect(status.state).toBe("ready");
    expect(status.error).toBe("");
    expect(status.debug).toBe(false);
    expect(status.selftest).toBe(false);
  });

  test("system.version returns the shown version and the build facts", async () => {
    const { api } = apiWith(mockTransport());
    const version = await api.system.version();
    expect(version.apiVersion).toBe(3);
    expect(version.version).toBe("0.74.1");
    expect(version.releaseDate).toBe("2026-12-21");
    expect(version.os).toBe("linux");
    expect(version.arch).toBe("x86_64");
  });

  test("prefs.set keeps keys it does not send", async () => {
    const { api } = apiWith(mockTransport());
    const saved = await api.prefs.set({ theme: "light", windowWidth: 900 });
    expect(saved.theme).toBe("light");
    expect(saved.windowWidth).toBe(900);
    expect(saved.timezone).toBe("America/Vancouver");
    expect((await api.prefs.get()).chrome).toBe("system");
  });

  test("prefs.set of an empty object is bad_args", async () => {
    const { api } = apiWith(mockTransport());
    await expect(api.prefs.set({})).rejects.toMatchObject({
      code: "bad_args",
      message: "nothing to save",
    });
  });

  test("prefs.ui.set replaces the blob", async () => {
    const { api } = apiWith(mockTransport());
    expect((await api.prefs.ui.get()).nav.width).toBe(320);
    const stored = await api.prefs.ui.set({ zoom: { shell: 1.5 } });
    expect(stored.zoom.shell).toBe(1.5);
    expect(stored.nav).toBeUndefined();
    expect((await api.prefs.ui.get()).nav).toBeUndefined();
  });

  test("log.tail sends the query object", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.log.tail({ limit: 5 })).resolves.toEqual({ lines: [] });
    expect(transport.seen.at(-1)).toEqual({ cmd: "log.tail", args: { limit: 5 } });
    await api.log.tail();
    expect(transport.seen.at(-1).args).toEqual({});
  });

  test("log.export sends the path and the filter", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    const filter = { levels: ["WARN"], subsystems: ["config"], text: "saved" };
    await expect(api.log.export({ path: "/tmp/pav.log", filter })).resolves.toEqual({ lines: 0 });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "log.export",
      args: { path: "/tmp/pav.log", filter },
    });
  });

  test("log.live sends on", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.log.live({ on: false })).resolves.toEqual({});
    expect(transport.seen.at(-1)).toEqual({ cmd: "log.live", args: { on: false } });
  });

  test("prefs.set accepts logLevel", async () => {
    const { api } = apiWith(mockTransport());
    const saved = await api.prefs.set({ logLevel: "debug" });
    expect(saved.logLevel).toBe("debug");
    expect(saved.theme).toBe("system");
  });

  test("log.client maps the old numeric levels and returns an empty object", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.log.client({ subsystem: "ui", level: 0, message: "line" })).resolves.toEqual({});
    const sent = transport.seen.at(-1);
    expect(sent.cmd).toBe("log.client");
    expect(sent.args.level).toBe("error");
  });

  test("message.get and link.open send the reading-pane arguments", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.message.get({ id: "msg:foods/a1:e1", allowRemote: false })).resolves.toMatchObject({
      id: "msg:foods/a1:e1",
      htmlUrl: null,
      links: [],
      hasRemote: false,
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "message.get",
      args: { id: "msg:foods/a1:e1", allowRemote: false },
    });
    await expect(api.message.thread({ id: "msg:foods/a1:e1", mailboxId: "mbx:foods/a1:in" })).resolves.toEqual({
      threadId: "",
      messages: [],
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "thread.get",
      args: { id: "msg:foods/a1:e1", mailboxId: "mbx:foods/a1:in" },
    });
    await expect(api.message.print({ id: "msg:foods/a1:e1", tab: "plain" })).resolves.toEqual({
      url: "pav-html://print/1",
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "message.print",
      args: { id: "msg:foods/a1:e1", tab: "plain" },
    });
    await expect(api.message.raw({ id: "msg:foods/a1:e1" })).resolves.toEqual({
      path: "/tmp/pavillion-cache/raw/1.eml",
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "message.raw",
      args: { id: "msg:foods/a1:e1" },
    });
    await expect(api.attachment.open({ messageId: "msg:foods/a1:e1", partId: "2" })).resolves.toEqual({});
    expect(transport.seen.at(-1)).toEqual({
      cmd: "attachment.open",
      args: { messageId: "msg:foods/a1:e1", partId: "2" },
    });
    await expect(api.attachment.save({
      messageId: "msg:foods/a1:e1",
      partId: "2",
      destPath: "/tmp/note.pdf",
    })).resolves.toEqual({});
    expect(transport.seen.at(-1)).toEqual({
      cmd: "attachment.save",
      args: { messageId: "msg:foods/a1:e1", partId: "2", destPath: "/tmp/note.pdf" },
    });
    await expect(api.attachment.saveAll({
      messageId: "msg:foods/a1:e1",
      destDir: "/tmp/out",
    })).resolves.toEqual({});
    expect(transport.seen.at(-1)).toEqual({
      cmd: "attachment.save_all",
      args: { messageId: "msg:foods/a1:e1", destDir: "/tmp/out" },
    });
    await api.account.add({
      name: "Print Me",
      kind: "jmap",
      sessionUrl: "https://example.test/.well-known/jmap",
      username: "print@example.test",
      secret: "pw",
    });
    await expect(api.account.print("print-me")).resolves.toEqual({ url: "pav-html://print/1" });
    expect(transport.seen.at(-1)).toEqual({ cmd: "account.print", args: { id: "print-me" } });
    await expect(api.link.open({ url: "https://example.test/a" })).resolves.toEqual({});
    expect(transport.seen.at(-1)).toEqual({
      cmd: "link.open",
      args: { url: "https://example.test/a" },
    });
    await expect(api.link.open({ url: "mailto:a@b.test" })).rejects.toMatchObject({ code: "bad_args" });
  });

  test("search.run and index.rebuild send their commands", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.search.run({ query: "hello", server: false })).resolves.toEqual({
      accountId: null,
      total: 0,
      messages: [],
      serverPending: false,
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "search.run",
      args: { query: "hello", server: false },
    });
    await expect(api.index.rebuild()).resolves.toEqual({ activityId: "act-1" });
    expect(transport.seen.at(-1)).toEqual({ cmd: "index.rebuild", args: {} });
  });

  test("message.list sends the mailbox view", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    await expect(api.message.list({ view: { kind: "mailbox", id: "mbx:foods/a1:in" } })).resolves.toEqual({
      accountId: "default",
      messages: [],
      total: 0,
    });
    expect(transport.seen.at(-1)).toEqual({
      cmd: "message.list",
      args: { view: { kind: "mailbox", id: "mbx:foods/a1:in" } },
    });
  });

  test("mailbox.list sends the account id only when one is given", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    const listed = await api.mailbox.list();
    expect(listed.nodes.map((node) => node.id)).toEqual(["inbox", "drafts", "sent", "archive", "junk", "trash"]);
    expect(transport.seen.at(-1)).toEqual({ cmd: "mailbox.list", args: {} });
    await expect(api.mailbox.list({ accountId: "foods" })).resolves.toEqual({ nodes: [] });
    expect(transport.seen.at(-1)).toEqual({ cmd: "mailbox.list", args: { accountId: "foods" } });
  });

  test("mail mutations and undo.run go through the named commands", async () => {
    const { api, transport } = apiWith(mockTransport());
    await expect(api.message.setFlags({ ids: ["msg:foods/a1:e1"], seen: true })).resolves.toMatchObject({ opId: 1 });
    await expect(api.message.archive({ ids: ["msg:foods/a1:e1"] })).resolves.toMatchObject({ opIds: [2] });
    await expect(api.mailbox.create({ name: "Later", accountId: "foods" })).resolves.toEqual({ opId: 3 });
    await expect(api.undo.run({ opId: 1 })).resolves.toEqual({});
    expect(transport.seen.slice(-4).map((item) => item.cmd)).toEqual([
      "message.set_flags",
      "message.archive",
      "mailbox.create",
      "undo.run",
    ]);
  });

  test("draft.new and identity.list go through the named commands", async () => {
    const { api, transport } = apiWith(mockTransport());
    const listed = await api.identity.list();
    expect(listed.identities[0].email).toBe("andrew@example.com");
    const draft = await api.draft.new({ mode: "new" });
    expect(draft.mode).toBe("new");
    await expect(api.draft.save({ id: draft.id, text: "hello" })).resolves.toMatchObject({ text: "hello" });
    await expect(api.html.sanitize({ html: "<p>Hi</p>" })).resolves.toMatchObject({ html: "<p>Hi</p>", wordCount: 1 });
    await expect(api.contact.autocomplete({ prefix: "an" })).resolves.toEqual({ matches: [] });
    expect(transport.seen.slice(-5).map((item) => item.cmd)).toEqual([
      "identity.list",
      "draft.new",
      "draft.save",
      "html.sanitize",
      "contact.autocomplete",
    ]);
  });

  test("contact.save, contact.move, contact.delete, and contact.allow_remote go through the named commands", async () => {
    const { api, transport } = apiWith(mockTransport());
    const listed = await api.contact.list({ offset: 0, limit: 10 });
    const id = listed.contacts[0].id;
    await expect(api.contact.allowRemote({ id, allow: true })).resolves.toEqual({});
    await expect(api.contact.save({ id, card: { name: { full: "Ada Byron" } } })).resolves.toMatchObject({ id });
    await expect(api.contact.move({ id, bookId: "mock/a1/b2" })).resolves.toMatchObject({ id });
    await expect(api.contact.delete({ id })).resolves.toMatchObject({ opId: expect.any(Number) });
    expect(transport.seen.slice(-4).map((item) => item.cmd)).toEqual([
      "contact.allow_remote",
      "contact.save",
      "contact.move",
      "contact.delete",
    ]);
  });

  test("an unknown command is bad_args", async () => {
    const transport = mockTransport();
    await expect(transport.call("no.such", {})).rejects.toMatchObject({
      code: "bad_args",
    });
  });

  test("api.on receives one event name and unsubscribe stops it", async () => {
    const transport = mockTransport();
    const api = createApi(transport);
    const seen = [];
    const stop = api.on("core.state", (payload) => {
      seen.push(payload);
    });
    transport.emit("core.state", { state: "ready" });
    transport.emit("log.lines", { lines: [] });
    stop();
    transport.emit("core.state", { state: "error" });
    expect(seen).toEqual([{ state: "ready" }]);
  });
});
