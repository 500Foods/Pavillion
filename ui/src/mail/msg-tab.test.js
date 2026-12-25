/**
 * @vitest-environment jsdom
 */
import { afterEach, expect, test, vi } from "vitest";
import { createTabs } from "../shell/tabs.js";
import { planRestore, serializeTabs } from "../shell/session.js";
import {
  contextFromRow,
  contextFromWire,
  createMsgTabs,
  missingMessageTabs,
  parseWireId,
  tabKeyOf,
  tabTitle,
  wireFromTab,
} from "./msg-tab.js";

afterEach(() => {
  document.body.replaceChildren();
});

test("tab key, title, and wire id follow raId", () => {
  expect(parseWireId("msg:foods/a1:e1")).toEqual({ raId: "foods/a1", emailId: "e1", id: "msg:foods/a1:e1" });
  expect(tabKeyOf("foods/a1", "e1")).toBe("foods/a1/e1");
  expect(tabTitle("Hello")).toBe("Hello");
  expect(tabTitle("")).toBe("(no subject)");
  expect(tabTitle("   ")).toBe("(no subject)");
  const ctx = contextFromRow({ id: "e1", raId: "foods/a1", subject: "Hello", seen: true }, "mbx:foods/a1:in");
  expect(ctx.messageId).toBe("msg:foods/a1:e1");
  expect(wireFromTab({ key: "foods/a1/e1", context: ctx })).toBe("msg:foods/a1:e1");
  expect(wireFromTab({ key: "foods/a1/e1" })).toBe("msg:foods/a1:e1");
  expect(contextFromWire("msg:foods/a1:e:2", "Two", "").emailId).toBe("e:2");
});

test("missingMessageTabs drops not_found and keeps a network error", async () => {
  const tabs = [
    { id: "mail:msg:foods/a1/gone", kind: "msg", key: "foods/a1/gone", context: { messageId: "msg:foods/a1:gone" } },
    { id: "mail:msg:foods/a1/kept", kind: "msg", key: "foods/a1/kept", context: { messageId: "msg:foods/a1:kept" } },
    { id: "mail:msg:foods/a1/offline", kind: "msg", key: "foods/a1/offline", context: { messageId: "msg:foods/a1:offline" } },
    { id: "mail:home", kind: "home", key: "" },
  ];
  const gone = await missingMessageTabs(tabs, (args) => {
    if (args.id === "msg:foods/a1:gone") {
      const err = new Error("unknown message");
      err.code = "not_found";
      return Promise.reject(err);
    }
    if (args.id === "msg:foods/a1:offline") {
      const err = new Error("offline");
      err.code = "network";
      return Promise.reject(err);
    }
    return Promise.resolve({ id: args.id });
  });
  expect([...gone]).toEqual(["mail:msg:foods/a1/gone"]);
});

test("session restore keeps a message tab whose context still names the message", () => {
  const view = createMsgTabs({ confirm: () => Promise.resolve(false) }).view;
  expect(view.resolve({ messageId: "msg:foods/a1:e1" })).toBe(true);
  expect(view.resolve({ id: "mail:msg:foods/a1/e1" })).toBe(false);
  const saved = serializeTabs([
    {
      id: "mail:home",
      section: "mail",
      kind: "home",
      key: "",
      title: "Mail",
      icon: "",
      context: null,
      pinned: false,
      muted: false,
      order: 1,
      active: false,
    },
    {
      id: "mail:msg:foods/a1/e1",
      section: "mail",
      kind: "msg",
      key: "foods/a1/e1",
      title: "Hello",
      icon: "",
      context: contextFromRow({ id: "e1", raId: "foods/a1", subject: "Hello" }, "mbx:foods/a1:in"),
      pinned: false,
      muted: false,
      order: 2,
      active: true,
    },
  ]);
  expect(saved.map((item) => item.id)).toEqual(["mail:home", "mail:msg:foods/a1/e1"]);
  expect(saved[1].context.messageId).toBe("msg:foods/a1:e1");
  const kept = planRestore({ restore: true, shutdown: "clean", tabs: saved }, (tab) => {
    if (tab.kind === "home") {
      return true;
    }
    return view.resolve(tab.context) === true;
  });
  expect(kept.tabs.map((item) => item.id)).toEqual(["mail:home", "mail:msg:foods/a1/e1"]);
  const dropped = planRestore({ restore: true, shutdown: "clean", tabs: saved }, (tab) => tab.kind === "home");
  expect(dropped.dropped).toEqual([{ id: "mail:msg:foods/a1/e1", title: "Hello" }]);
});

test("a message tab opens its own reader and hides the left header toolbar", async () => {
  const root = document.createElement("div");
  const workspace = document.createElement("div");
  workspace.className = "workspace";
  const tablist = document.createElement("div");
  workspace.append(tablist);
  const home = document.createElement("div");
  home.id = "panel-mail";
  home.className = "panel";
  workspace.append(home);
  root.append(workspace);
  document.body.append(root);

  const gets = [];
  const api = {
    message: {
      get(body) {
        gets.push(body);
        return Promise.resolve({
          id: body.id,
          from: [],
          subject: "Hello",
          cc: [{ name: "Bea", email: "bea@example.test" }],
          date: null,
          text: "Hi",
          htmlUrl: null,
          htmlBytes: 0,
          links: [],
          attachments: [],
        });
      },
      thread() {
        return Promise.resolve({ threadId: "t1", messages: [{ id: "e1" }, { id: "e2" }] });
      },
    },
    prefs: {
      get() {
        return Promise.resolve({ mail: { markReadMs: 0 } });
      },
    },
  };
  const tabs = createTabs(tablist, {
    workspace,
    sections: { mail: { title: "Mail", nav: true } },
    homeIcon() {
      return document.createElement("i");
    },
  });
  const msg = createMsgTabs({ api, confirm: () => Promise.resolve(false) });
  tabs.register("msg", msg.view);
  tabs.openHome("mail");
  const opened = tabs.openTab({
    section: "mail",
    kind: "msg",
    key: "foods/a1/e1",
    title: "Hello",
    context: contextFromRow({ id: "e1", raId: "foods/a1", subject: "Hello" }, "mbx:foods/a1:in"),
  });
  expect(opened.id).toBe("mail:msg:foods/a1/e1");
  const again = tabs.openTab({
    section: "mail",
    kind: "msg",
    key: "foods/a1/e1",
    title: "Hello",
    context: contextFromRow({ id: "e1", raId: "foods/a1", subject: "Hello" }, "mbx:foods/a1:in"),
  });
  expect(again.id).toBe(opened.id);
  expect(tabs.list().filter((item) => item.kind === "msg")).toHaveLength(1);
  const panel = workspace.querySelector('.panel[data-tab-id="mail:msg:foods/a1/e1"]');
  expect(panel.classList.contains("mail-msg")).toBe(true);
  expect(panel.querySelector(".mail-reader")).not.toBeNull();
  expect(panel.querySelector(".mail-reader-tools").hidden).toBe(true);
  expect(panel.querySelector(".mail-reader-side").hidden).toBe(false);
  await vi.waitFor(() => expect(gets.some((item) => item.id === "msg:foods/a1:e1")).toBe(true));
  await vi.waitFor(() => expect(panel.querySelector(".mail-reader-more").hidden).toBe(false));
  expect(panel.querySelector(".mail-reader-more").textContent).toContain("bea@example.test");
  expect([...panel.querySelectorAll(".mail-thread")].every((node) => node.hidden)).toBe(true);
  await tabs.closeTab(opened.id);
  expect(workspace.querySelector('.panel[data-tab-id="mail:msg:foods/a1/e1"]')).toBeNull();
  msg.stopAll();
  tabs.destroy();
});
