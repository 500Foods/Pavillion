/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createApi } from "../api.js";
import { setAppliedIcons } from "../common/icons/registry.js";
import { createMailNav, mailOpenId } from "./nav.js";

function transport() {
  const listeners = new Set();
  const calls = [];
  let waiter = null;
  let boxWaiter = null;
  let accounts = [{ id: "foods", number: "001", name: "Foods" }, { id: "courses", number: "002", name: "Courses" }];
  let smart = [];
  let nodes = [
    { id: "foods", parentId: null, kind: "account", label: "Foods", role: null, order: 0, unread: 4, total: 10, hasChildren: true, swatch: "#2a6" },
    { id: "mbx:foods:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 3, total: 8, hasChildren: false, swatch: null },
    { id: "mbx:foods:later", parentId: "foods", kind: "mailbox", label: "Later", role: null, order: 1, unread: 1, total: 2, hasChildren: false, swatch: null },
    { id: "courses", parentId: null, kind: "account", label: "Courses", role: null, order: 1, unread: 0, total: 1, hasChildren: true, swatch: "#48c" },
    { id: "mbx:courses:in", parentId: "courses", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 0, total: 1, hasChildren: false, swatch: null },
  ];
  return {
    calls,
    setNodes(next) {
      nodes = next;
    },
    setSmart(next) {
      smart = next;
    },
    setAccounts(next) {
      accounts = next;
    },
    holdAccountList() {
      let release;
      const gate = new Promise((resolve) => {
        release = resolve;
      });
      waiter = gate;
      return release;
    },
    holdMailboxList() {
      let release;
      const gate = new Promise((resolve) => {
        release = resolve;
      });
      boxWaiter = gate;
      return release;
    },
    call(cmd, args) {
      calls.push({ cmd, args });
      if (cmd === "account.list") {
        const gate = waiter;
        waiter = null;
        const answer = { accounts };
        return gate ? gate.then(() => answer) : Promise.resolve(answer);
      }
      if (cmd === "mailbox.list") {
        const accountId = args && args.accountId;
        const list = accountId ? nodes.filter((node) => node.id === accountId || node.parentId === accountId || (typeof node.parentId === "string" && node.parentId.startsWith(accountId))) : nodes;
        const gate = boxWaiter;
        boxWaiter = null;
        const answer = { nodes: list };
        return gate ? gate.then(() => answer) : Promise.resolve(answer);
      }
      if (cmd === "smartfolder.list") {
        return Promise.resolve({ nodes: smart });
      }
      if (cmd === "log.client") {
        return Promise.resolve({});
      }
      return Promise.reject({ code: "bad_args" });
    },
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

async function settled() {
  for (let i = 0; i < 8; i += 1) {
    await Promise.resolve();
  }
}

function row(container, id) {
  return container.querySelector(`[data-node-id="${id}"][role="treeitem"]`);
}

test("smart folders sit above the accounts", async () => {
  const el = document.createElement("div");
  const raw = transport();
  raw.setSmart([
    { id: "sf:inbox", parentId: null, kind: "smart", label: "Inbox", role: "inbox", order: 0, unread: 4, total: 9, sizeBytes: 100, hasChildren: false, badge: "unread", starter: true },
  ]);
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const roots = [...el.querySelectorAll("[role='treeitem']")].filter((item) => item.getAttribute("aria-level") === "1");
  expect(roots[0].dataset.nodeId).toBe("sf:inbox");
  const children = [...el.querySelector(".tree").children];
  const smartAt = children.findIndex((item) => item.getAttribute("data-node-id") === "sf:inbox");
  const ruleAt = children.findIndex((item) => item.classList.contains("tree-rule"));
  const foodsAt = children.findIndex((item) => item.getAttribute("data-node-id") === "foods");
  const coursesAt = children.findIndex((item) => item.getAttribute("data-node-id") === "courses");
  expect(ruleAt).toBeGreaterThan(smartAt);
  expect(foodsAt).toBeGreaterThan(ruleAt);
  expect(children[coursesAt + 1].classList.contains("tree-rule")).toBe(true);
  expect(children[coursesAt - 1].classList.contains("tree-rule")).toBe(false);
  expect(children.filter((item) => item.classList.contains("tree-rule"))).toHaveLength(2);
  expect(row(el, "sf:inbox").querySelector(".tree-row-text").textContent).toBe("Inbox");
  expect(row(el, "foods")).not.toBeNull();

  raw.setSmart([
    { id: "sf:u1", parentId: null, kind: "smart", label: "Starred", role: null, order: 7, unread: 1, total: 1, sizeBytes: 10, hasChildren: false, badge: "unread", starter: false, icon: "<i class=\"fa-solid fa-star\"></i>", query: null },
  ]);
  raw.emit("mail.mailboxes_changed", { accountId: "" });
  await vi.waitFor(() => expect(row(el, "sf:u1")).not.toBeNull());
  expect(row(el, "sf:u1").querySelector(".tree-row-leading i.fa-star")).not.toBeNull();
  expect(row(el, "sf:u1").querySelector(".tree-row-leading i.fa-star").getAttribute("data-icon-key")).toBeNull();

  nav.stop();
});

test("a smart folder opens onto each member folder and its own counts", async () => {
  const el = document.createElement("div");
  const raw = transport();
  raw.setSmart([
    {
      id: "sf:inbox",
      parentId: null,
      kind: "smart",
      label: "Inbox",
      role: "inbox",
      order: 0,
      unread: 4,
      total: 9,
      sizeBytes: 100,
      hasChildren: true,
      badge: "unread",
      starter: true,
      members: ["mbx:courses:in", "mbx:foods:later", "mbx:foods:in"],
    },
    {
      id: "sf:u2",
      parentId: null,
      kind: "smart",
      label: "Unread",
      role: null,
      order: 8,
      unread: 1,
      total: 1,
      sizeBytes: 10,
      hasChildren: false,
      badge: "unread",
      starter: false,
      icon: null,
      query: "is:unread",
      members: [],
    },
  ]);
  raw.setAccounts([
    { id: "foods", number: "001", name: "Foods", icon: "<i class=\"fa-solid fa-leaf\"></i>" },
    { id: "courses", number: "002", name: "Courses" },
  ]);
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const inbox = row(el, "sf:inbox");
  expect(inbox.getAttribute("aria-expanded")).toBe("false");
  expect(row(el, "sf:u2").hasAttribute("aria-expanded")).toBe(false);
  expect(row(el, "mbx:foods:in").closest("li").parentElement.parentElement.getAttribute("data-node-id")).toBe("foods");

  nav.tree.expand("sf:inbox");
  const foodsIn = row(el, "sfl:sf:inbox:mbx:foods:in");
  const foodsLater = row(el, "sfl:sf:inbox:mbx:foods:later");
  const coursesIn = row(el, "sfl:sf:inbox:mbx:courses:in");
  expect(foodsIn.closest("li").parentElement.parentElement.getAttribute("data-node-id")).toBe("sf:inbox");
  expect(foodsIn.querySelector(".tree-row-text").textContent).toBe("Inbox");
  expect(foodsIn.querySelector(".tree-account-mark .fa-leaf")).not.toBeNull();
  expect(foodsIn.querySelector("[data-icon-key='mail.role.inbox']")).toBeNull();
  expect(foodsIn.querySelector(".tree-row-count-total").textContent).toBe("8");
  expect(foodsIn.querySelector(".tree-row-badge-unread").textContent).toBe("3");
  expect(foodsLater.querySelector(".tree-row-text").textContent).toBe("Later");
  expect(foodsLater.querySelector(".tree-account-mark")).not.toBeNull();
  expect(foodsLater.querySelector(".tree-row-badge-unread").textContent).toBe("1");
  expect(coursesIn.querySelector(".tree-row-text").textContent).toBe("Inbox");
  expect(coursesIn.querySelector(".tree-account-mark [data-icon-key='accounts.default']")).not.toBeNull();
  expect(mailOpenId(nav.tree.getNode("sfl:sf:inbox:mbx:foods:in"))).toBe("mbx:foods:in");
  expect(mailOpenId(nav.tree.getNode("sf:inbox"))).toBe("sf:inbox");
  const memberRows = [...inbox.closest("li").querySelectorAll("ul > li > [role='treeitem']")];
  const memberAt = (id) => memberRows.findIndex((item) => item.dataset.nodeId === id);
  expect(memberAt("sfl:sf:inbox:mbx:foods:in")).toBeLessThan(memberAt("sfl:sf:inbox:mbx:foods:later"));
  expect(memberAt("sfl:sf:inbox:mbx:foods:later")).toBeLessThan(memberAt("sfl:sf:inbox:mbx:courses:in"));

  const lists = () => raw.calls.filter((call) => call.cmd === "mailbox.list");
  const before = lists().length;
  raw.emit("mail.mailboxes_changed", { accountId: "courses" });
  await vi.waitFor(() => expect(lists().length).toBeGreaterThan(before));
  await settled();
  expect(row(el, "sfl:sf:inbox:mbx:foods:in").querySelector(".tree-row-badge-unread").textContent).toBe("3");
  expect(row(el, "sfl:sf:inbox:mbx:courses:in").querySelector(".tree-row-text").textContent).toBe("Inbox");

  nav.stop();
});

test("a refresh of the last account keeps the closing line after it", async () => {
  const el = document.createElement("div");
  const raw = transport();
  raw.setSmart([
    { id: "sf:inbox", parentId: null, kind: "smart", label: "Inbox", role: "inbox", order: 0, unread: 4, total: 9, sizeBytes: 100, hasChildren: false, badge: "unread", starter: true },
  ]);
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  function ruleSlots() {
    const children = [...el.querySelector(".tree").children];
    return children.map((item) => (item.classList.contains("tree-rule") ? "rule" : item.getAttribute("data-node-id")));
  }

  expect(ruleSlots()).toEqual(["sf:inbox", "rule", "foods", "courses", "rule"]);

  const lists = () => raw.calls.filter((call) => call.cmd === "mailbox.list");
  const before = lists().length;
  raw.emit("mail.mailboxes_changed", { accountId: "courses" });
  await vi.waitFor(() => {
    expect(lists().length).toBeGreaterThan(before);
    expect(lists()[lists().length - 1].args.accountId).toBe("courses");
  });
  await settled();
  expect(ruleSlots()).toEqual(["sf:inbox", "rule", "foods", "courses", "rule"]);

  nav.stop();
});

test("Settings → Icons redraws a mailbox default, and a search folder uses Search", async () => {
  setAppliedIcons({ "mail.role.inbox": "<i class=\"fa-solid fa-star\"></i>" });
  const el = document.createElement("div");
  const raw = transport();
  raw.setSmart([
    { id: "sf:inbox", parentId: null, kind: "smart", label: "Inbox", role: "inbox", order: 0, unread: 4, total: 9, sizeBytes: 100, hasChildren: false, badge: "unread", starter: true },
    { id: "sf:u2", parentId: null, kind: "smart", label: "Unread", role: null, order: 8, unread: 1, total: 1, sizeBytes: 10, hasChildren: false, badge: "unread", starter: false, icon: null, query: "is:unread" },
  ]);
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  expect(row(el, "mbx:foods:in").querySelector(".tree-row-leading .fa-star")).not.toBeNull();
  expect(row(el, "sf:inbox").querySelector("[data-icon-key='mail.role.inbox']")).not.toBeNull();
  expect(row(el, "sf:u2").querySelector("[data-icon-key='ui.search.glass']")).not.toBeNull();

  nav.stop();
  setAppliedIcons({});
});

test("loads account roots with numbers and role icons", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const foods = row(el, "foods");
  const inbox = row(el, "mbx:foods:in");
  const later = row(el, "mbx:foods:later");
  expect(foods.querySelector(".tree-row-text").textContent).toBe("001 Foods");
  expect(foods.querySelector(".tree-row-badge-unread").textContent).toBe("4");
  expect(foods.querySelector(".tree-row-swatch-color")).toBeNull();
  const mark = foods.querySelector(".tree-account-mark");
  expect(mark).not.toBeNull();
  expect(mark.style.backgroundColor).not.toBe("");
  expect(mark.querySelector("[data-icon-key='accounts.default']")).not.toBeNull();
  expect(foods.querySelector("[data-icon-key='mail.role.account']")).toBeNull();
  expect(inbox.querySelector("i:not(.tree-row-disclosure)").className).toContain("fa-inbox");
  expect(inbox.querySelector("[data-icon-key='mail.role.inbox']")).not.toBeNull();
  expect(later.querySelector("i:not(.tree-row-disclosure)").className).toContain("fa-folder");
  expect(later.querySelector("[data-icon-key='mail.role.folder']")).not.toBeNull();
  expect(inbox.closest("li").parentElement.parentElement.getAttribute("data-node-id")).toBe("foods");
  expect(raw.calls.some((call) => call.cmd === "mailbox.list" && Object.keys(call.args).length === 0)).toBe(true);
  expect(el.querySelector(".tree-rule")).toBeNull();

  nav.stop();
});

test("an account icon sits on its color, and marks sit left of the count", async () => {
  const el = document.createElement("div");
  const raw = transport();
  raw.setAccounts([
    { id: "foods", number: "001", name: "Foods", icon: "<i class=\"fa-solid fa-rocket\"></i>" },
    { id: "courses", number: "002", name: "Courses" },
  ]);
  raw.setNodes([
    { id: "foods", parentId: null, kind: "account", label: "Foods", role: null, order: 0, unread: 4, total: 10, hasChildren: true, swatch: "#2a6", marks: ["heart"] },
    { id: "mbx:foods:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 3, total: 8, hasChildren: false, swatch: null, marks: ["star", "bookmark"] },
    { id: "courses", parentId: null, kind: "account", label: "Courses", role: null, order: 1, unread: 0, total: 0, hasChildren: false, swatch: "#48c" },
  ]);
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const foods = row(el, "foods");
  const mark = foods.querySelector(".tree-account-mark");
  expect(mark.querySelector(".fa-rocket")).not.toBeNull();
  expect(mark.style.backgroundColor).not.toBe("");
  expect(foods.querySelector(".tree-row-swatch-color")).toBeNull();
  const count = row(el, "mbx:foods:in").querySelector("[data-region='count']");
  const marks = count.querySelector(":scope > .pav-row-marks");
  const total = count.querySelector(":scope > .tree-row-count-total");
  expect(marks.querySelectorAll(".pav-row-mark")).toHaveLength(2);
  expect(marks.compareDocumentPosition(total) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
  expect(row(el, "courses").querySelector("[data-icon-key='accounts.default']")).not.toBeNull();

  nav.stop();
});

test("a count change patches the row in place and leaves the other account", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const inbox = row(el, "mbx:foods:in");
  const courses = row(el, "courses");
  raw.setNodes([
    { id: "foods", parentId: null, kind: "account", label: "Foods", role: null, order: 0, unread: 1, total: 10, hasChildren: true, swatch: "#2a6" },
    { id: "mbx:foods:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 0, total: 8, hasChildren: false, swatch: null },
    { id: "mbx:foods:later", parentId: "foods", kind: "mailbox", label: "Later", role: null, order: 1, unread: 1, total: 2, hasChildren: false, swatch: null },
  ]);
  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();

  expect(row(el, "mbx:foods:in")).toBe(inbox);
  expect(inbox.querySelector(".tree-row-badge-unread").textContent).toBe("");
  expect(inbox.querySelector(".tree-row-badge-unread").classList.contains("tree-row-badge-unread-empty")).toBe(true);
  expect(inbox.querySelector(".tree-row-count-total").textContent).toBe("8");
  expect(inbox.classList.contains("tree-row-unread")).toBe(false);
  expect(row(el, "courses")).toBe(courses);
  expect(courses.querySelector(".tree-row-text").textContent).toBe("002 Courses");

  nav.stop();
});

test("a new mailbox is inserted and a removed one goes away", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  raw.setNodes([
    { id: "foods", parentId: null, kind: "account", label: "Foods", role: null, order: 0, unread: 3, total: 9, hasChildren: true, swatch: "#2a6" },
    { id: "mbx:foods:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 3, total: 8, hasChildren: false, swatch: null },
    { id: "mbx:foods:sent", parentId: "foods", kind: "mailbox", label: "Sent", role: "sent", order: 1, unread: 0, total: 1, hasChildren: false, swatch: null },
    { id: "courses", parentId: null, kind: "account", label: "Courses", role: null, order: 1, unread: 0, total: 1, hasChildren: true, swatch: "#48c" },
    { id: "mbx:courses:in", parentId: "courses", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 0, total: 1, hasChildren: false, swatch: null },
  ]);
  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();

  expect(row(el, "mbx:foods:later")).toBeNull();
  expect(row(el, "mbx:foods:sent").querySelector("i:not(.tree-row-disclosure)").className).toContain("fa-paper-plane");
  expect(row(el, "courses")).not.toBeNull();

  nav.stop();
});

test("sync.state marks the account root and keeps the mark across a later list", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  const foods = row(el, "foods");
  raw.emit("sync.state", { accountId: "foods", state: "error:auth", detail: "" });
  await settled();

  expect(row(el, "foods")).toBe(foods);
  expect(foods.classList.contains("tree-row-error")).toBe(true);
  expect(foods.querySelector("[data-region='status'] i").getAttribute("data-pav-tip")).toBe("error:auth");
  expect(row(el, "mbx:foods:in").querySelector("[data-region='status']")).toBeNull();

  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();
  expect(row(el, "foods").classList.contains("tree-row-error")).toBe(true);

  raw.emit("sync.state", { accountId: "foods", state: "idle", detail: "" });
  await settled();
  expect(row(el, "foods").querySelector("[data-region='status']")).toBeNull();
  expect(row(el, "foods").classList.contains("tree-row-error")).toBe(false);

  nav.stop();
});

test("a list failure is a warning and leaves the tree", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();
  const foods = row(el, "foods");

  const previous = raw.call.bind(raw);
  raw.call = (cmd, args) => {
    if (cmd === "mailbox.list") {
      return Promise.reject({ code: "internal" });
    }
    return previous(cmd, args);
  };
  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();

  expect(row(el, "foods")).toBe(foods);
  const messages = raw.calls.filter((call) => call.cmd === "log.client").map((call) => call.args.message);
  expect(messages).toContain("mailbox tree failed: internal");

  nav.stop();
});

test("activity progress fills the pie and updates the tooltip on a period", async () => {
  const now = vi.spyOn(Date, "now");
  now.mockReturnValue(1_000_000);
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  raw.emit("sync.state", { accountId: "foods", state: "syncing" });
  await settled();
  const pie = row(el, "foods").querySelector(".tree-sync-pie");
  expect(pie.getAttribute("data-pav-tip")).toBe("Syncing");
  expect(pie.style.getPropertyValue("--pav-sync-turn")).toBe("0%");

  raw.emit("activity.changed", {
    activity: { id: "1", kind: "sync.mail", accountId: "foods", state: "running", progress: { done: 0, total: null, unit: "messages" } },
  });
  await settled();
  expect(pie.getAttribute("data-pav-tip")).toBe("Syncing");

  now.mockReturnValue(1_000_200);
  raw.emit("activity.changed", {
    activity: { id: "1", kind: "sync.mail", accountId: "foods", state: "running", progress: { done: 2, total: 8, unit: "messages" } },
  });
  await settled();
  expect(pie.style.getPropertyValue("--pav-sync-turn")).toBe("25%");
  expect(pie.getAttribute("data-pav-tip")).toBe("25%");

  now.mockReturnValue(1_000_400);
  raw.emit("activity.changed", {
    activity: { id: "1", kind: "sync.mail", accountId: "foods", state: "running", progress: { done: 4, total: 8, unit: "messages" } },
  });
  await settled();
  expect(pie.style.getPropertyValue("--pav-sync-turn")).toBe("50%");
  expect(pie.getAttribute("data-pav-tip")).toBe("25%");

  now.mockReturnValue(1_001_500);
  raw.emit("activity.changed", {
    activity: { id: "1", kind: "sync.mail", accountId: "foods", state: "running", progress: { done: 6, total: 8, unit: "messages" } },
  });
  await settled();
  expect(pie.style.getPropertyValue("--pav-sync-turn")).toBe("75%");
  expect(pie.getAttribute("data-pav-tip")).toBe("75%");

  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();
  const kept = row(el, "foods").querySelector(".tree-sync-pie");
  expect(kept.getAttribute("data-pav-tip")).toBe("75%");
  expect(kept.style.getPropertyValue("--pav-sync-turn")).toBe("75%");

  raw.emit("sync.state", { accountId: "foods", state: "idle" });
  await settled();
  expect(row(el, "foods").querySelector(".tree-sync-pie")).toBeNull();
  expect(row(el, "foods").getAttribute("aria-busy")).toBeNull();

  nav.stop();
  now.mockRestore();
});

function debugMarks(raw) {
  return raw.calls
    .filter((call) => call.cmd === "log.client" && call.args.level === "debug")
    .map((call) => call.args.message);
}

test("a reload marks the lists, the render, and a mailbox change", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();

  expect(debugMarks(raw)).toEqual([
    "reload 1 account.list sent all",
    "reload 1 account.list returned all",
    "reload 1 mailbox.list sent all",
    "reload 1 mailbox.list returned all",
    "reload 1 smartfolder.list sent",
    "reload 1 smartfolder.list returned",
    "reload 1 render started 5",
    "reload 1 render finished 5",
    "reload 1 ready",
  ]);

  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  await settled();

  expect(debugMarks(raw).slice(9)).toEqual([
    "mailboxes changed foods",
    "reload 2 account.list sent foods",
    "reload 2 account.list returned foods",
    "reload 2 mailbox.list sent foods",
    "reload 2 mailbox.list returned foods",
    "reload 2 smartfolder.list sent",
    "reload 2 smartfolder.list returned",
    "reload 2 render started 3",
    "reload 2 render finished 3",
    "reload 2 ready",
  ]);

  nav.stop();
});

test("a mailbox change during the first account.list keeps every account", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const release = raw.holdAccountList();
  const api = createApi(raw);
  const nav = createMailNav(api, el);

  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  release();
  await nav.ready;

  expect(row(el, "courses")).not.toBeNull();
  expect(row(el, "mbx:courses:in")).not.toBeNull();
  expect(row(el, "foods")).not.toBeNull();
  const lists = raw.calls.filter((call) => call.cmd === "mailbox.list");
  expect(lists).toHaveLength(1);
  expect(lists[0].args.accountId).toBeUndefined();
  expect(debugMarks(raw)).toEqual([
    "reload 1 account.list sent all",
    "mailboxes changed foods",
    "reload 1 account.list returned all",
    "reload 1 mailbox.list sent all",
    "reload 1 mailbox.list returned all",
    "reload 1 smartfolder.list sent",
    "reload 1 smartfolder.list returned",
    "reload 1 render started 5",
    "reload 1 render finished 5",
    "reload 1 ready",
  ]);

  nav.stop();
});

test("a mailbox change after mailbox.list was sent still paints the other account", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const release = raw.holdMailboxList();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await Promise.resolve();
  await Promise.resolve();

  raw.setNodes([
    { id: "foods", parentId: null, kind: "account", label: "Foods", role: null, order: 0, unread: 1, total: 10, hasChildren: true, swatch: "#2a6" },
    { id: "mbx:foods:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox", order: 0, unread: 1, total: 8, hasChildren: false, swatch: null },
  ]);
  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  release();
  await nav.ready;

  expect(row(el, "courses")).not.toBeNull();
  expect(row(el, "mbx:courses:in")).not.toBeNull();
  expect(row(el, "mbx:foods:in").querySelector(".tree-row-badge-unread").textContent).toBe("1");
  const lists = raw.calls.filter((call) => call.cmd === "mailbox.list");
  expect(lists).toHaveLength(2);
  expect(lists[0].args.accountId).toBeUndefined();
  expect(lists[1].args.accountId).toBe("foods");

  nav.stop();
});

test("a deferred nav lists mailboxes on start and keeps earlier sync state", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el, { defer: true });
  await settled();

  expect(raw.calls.some((call) => call.cmd === "mailbox.list")).toBe(false);
  expect(row(el, "foods")).toBeNull();

  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  raw.emit("accounts.changed", {});
  raw.emit("sync.state", { accountId: "foods", state: "syncing" });
  await settled();
  expect(raw.calls.some((call) => call.cmd === "mailbox.list")).toBe(false);

  await nav.start();
  await settled();
  expect(raw.calls.filter((call) => call.cmd === "mailbox.list")).toHaveLength(1);
  const pie = row(el, "foods").querySelector(".tree-sync-pie");
  expect(pie).not.toBeNull();
  expect(pie.getAttribute("data-pav-tip")).toBe("Syncing");
  expect(row(el, "foods").querySelector("i.fa-spinner")).toBeNull();

  await nav.start();
  await settled();
  expect(raw.calls.filter((call) => call.cmd === "mailbox.list")).toHaveLength(1);

  nav.stop();
});

test("tree refresh waits until every account is idle, then 200 ms", async () => {
  const el = document.createElement("div");
  const raw = transport();
  const api = createApi(raw);
  const nav = createMailNav(api, el);
  await settled();
  const before = raw.calls.filter((call) => call.cmd === "mailbox.list").length;

  raw.emit("sync.state", { accountId: "foods", state: "syncing" });
  raw.emit("sync.state", { accountId: "courses", state: "syncing" });
  raw.emit("mail.mailboxes_changed", { accountId: "foods" });
  raw.emit("mail.messages_changed", { accountId: "courses", created: ["x"], updated: [], destroyed: [] });
  await settled();
  expect(raw.calls.filter((call) => call.cmd === "mailbox.list")).toHaveLength(before);

  raw.emit("sync.state", { accountId: "foods", state: "idle" });
  await settled();
  expect(raw.calls.filter((call) => call.cmd === "mailbox.list")).toHaveLength(before);

  raw.emit("sync.state", { accountId: "courses", state: "idle" });
  await settled();
  expect(raw.calls.filter((call) => call.cmd === "mailbox.list")).toHaveLength(before);

  await vi.waitFor(() => expect(raw.calls.filter((call) => call.cmd === "mailbox.list").length).toBeGreaterThan(before));
  nav.stop();
});
