/**
 * @vitest-environment jsdom
 */
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test, vi } from "vitest";
import { formatInstant } from "../formats.js";
import { setAppliedIcons } from "../common/icons/registry.js";
import { createMailReader, fitFooterUrl, formatAttachSize, paneIdFromHtmlUrl } from "./reader.js";

function fakeApi(messages) {
  const calls = [];
  const opened = [];
  const listeners = new Set();
  const gates = new Map();
  return {
    calls,
    opened,
    attachment: {
      open(body) {
        calls.push({ open: body });
        return Promise.resolve({});
      },
      save(body) {
        calls.push({ save: body });
        return Promise.resolve({});
      },
      saveAll(body) {
        calls.push({ saveAll: body });
        return Promise.resolve({});
      },
    },
    message: {
      thread(body) {
        calls.push({ thread: body });
        return Promise.resolve({ threadId: "", messages: [] });
      },
      raw(body) {
        calls.push({ raw: body });
        return Promise.resolve({ path: "/tmp/pavillion-cache/raw/1.eml" });
      },
      get(body) {
        calls.push(body);
        const id = body && body.id;
        if (gates.has(id)) {
          return gates.get(id).promise.then(() => messages[id]);
        }
        const found = messages[id];
        if (found instanceof Error) {
          return Promise.reject(found);
        }
        if (body && body.allowRemote === true && found && typeof found === "object") {
          return Promise.resolve({ ...found, remoteLoaded: true });
        }
        return Promise.resolve(found);
      },
    },
    link: {
      open(body) {
        opened.push(body);
        if (body && body.url === "https://fail.test/") {
          return Promise.reject(new Error("no"));
        }
        return Promise.resolve({});
      },
    },
    on(name, fn) {
      listeners.add({ name, fn });
      return () => listeners.delete({ name, fn });
    },
    emit(name, payload) {
      for (const item of [...listeners]) {
        if (item.name === name) {
          item.fn(payload);
        }
      }
    },
    hold(id) {
      let release;
      const promise = new Promise((resolve) => {
        release = resolve;
      });
      gates.set(id, { promise, release });
    },
    release(id) {
      gates.get(id).release();
    },
  };
}

const htmlMessage = {
  id: "msg:foods/a1:e1",
  from: [{ name: "Ann <script>", email: "ann@example.test" }],
  to: [{ email: "andrew@example.test" }],
  cc: [{ name: "Bea", email: "bea@example.test" }],
  bcc: [],
  replyTo: [],
  subject: "<img src=x onerror=alert(1)>",
  date: 1700000000000,
  messageId: ["<id@host>"],
  listId: "list.example",
  authenticationResults: "",
  text: "Plain hello",
  textOmitted: false,
  htmlUrl: "pav-html://mail/3",
  headerUrl: "pav-html://header/3",
  sourceUrl: "pav-html://source/3",
  links: ["https://example.test/a", "mailto:ann@example.test"],
  linkText: ["https://other.test/login", "Ann"],
  hasRemote: true,
  attachments: [
    { name: "note.txt", mime: "text/plain", size: 12, disposition: "inline" },
    { name: "page.html", mime: "text/html", size: 40, disposition: "" },
    { name: "saved.txt", mime: "text/plain", size: 4, disposition: "attachment" },
    { partId: "4", name: "pic.png", mime: "image/png", size: 68, cid: "logo@pavillion.test", disposition: "inline" },
    { name: "wrap", mime: "multipart/mixed", size: 0, disposition: "" },
  ],
};

test("formatAttachSize uses b, kb, and mb with thousands separators", () => {
  expect(formatAttachSize(4)).toBe("4 b");
  expect(formatAttachSize(1023)).toBe("1,023 b");
  expect(formatAttachSize(1024)).toBe("1 kb");
  expect(formatAttachSize(1536)).toBe("1.5 kb");
  expect(formatAttachSize(1024 * 1024)).toBe("1 mb");
  expect(formatAttachSize(1024 * 1024 * 12 + 512 * 1024)).toBe("12.50 mb");
});

test("paneIdFromHtmlUrl reads the host and rejects a bad URL", () => {
  expect(paneIdFromHtmlUrl("pav-html://mail/3")).toBe("mail");
  expect(paneIdFromHtmlUrl("pav-html://isolation/1")).toBe("isolation");
  expect(paneIdFromHtmlUrl("pav-link://mail/0")).toBe("");
  expect(paneIdFromHtmlUrl("pav-html://mail")).toBe("");
});

test("Threaded shows compact headers and a click makes that message current", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const picks = [];
  const api = fakeApi({
    "msg:foods/a1:e1": htmlMessage,
    "msg:foods/a1:e2": { ...htmlMessage, id: "msg:foods/a1:e2", subject: "Reply" },
  });
  api.message.thread = (body) => {
    api.calls.push({ thread: body });
    return Promise.resolve({
      threadId: "t1",
      messages: [
        { id: "e1", raId: "foods/a1", from: "Ann", subject: "<b>Hi</b>", receivedAt: 10 },
        { id: "e2", raId: "foods/a1", from: "Bea", subject: "Reply", receivedAt: 20 },
      ],
    });
  };
  const reader = createMailReader(pane, {
    api,
    confirm: () => Promise.resolve(false),
    threaded: () => true,
    mailboxId: () => "mbx:foods/a1:in",
    onThreadPick(wire, stored) {
      picks.push([wire, stored]);
    },
  });
  reader.setThreaded(true);
  await reader.open("msg:foods/a1:e1");
  await vi.waitFor(() => expect(pane.querySelectorAll(".mail-thread-item")).toHaveLength(1));
  const compact = pane.querySelector(".mail-thread-item");
  expect(compact.querySelector(".mail-thread-subject").textContent).toBe("Reply");
  expect(compact.querySelector(".mail-thread-subject").innerHTML).not.toContain("<b>");
  expect(pane.querySelector(".mail-reader-subject").textContent).toBe("<img src=x onerror=alert(1)>");
  compact.click();
  expect(picks).toEqual([["msg:foods/a1:e2", "e2"]]);
  reader.stop();
  pane.remove();
});

test("a selected message is text plus the sandboxed html url", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const confirms = [];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const openedActions = [];
  const reader = createMailReader(pane, {
    api,
    confirm(spec) {
      confirms.push(spec);
      return Promise.resolve(spec.okLabel === "Open");
    },
    onActions(button) {
      openedActions.push(button.getAttribute("aria-label"));
    },
  });
  await reader.open("msg:foods/a1:e1");
  /* This environment cannot read pav-html, so the original frame is what shows. */
  await Promise.resolve();
  await Promise.resolve();
  await Promise.resolve();
  expect(api.calls).toEqual([{ id: "msg:foods/a1:e1", allowRemote: false }]);
  const subject = pane.querySelector(".mail-reader-subject");
  expect(subject.textContent).toBe("<img src=x onerror=alert(1)>");
  expect(subject.innerHTML).not.toContain("<img");
  expect(pane.querySelector(".mail-reader-from").textContent).toBe("Ann <script> <ann@example.test>");
  expect(pane.querySelector(".mail-reader-date").textContent).toBe(formatInstant(1700000000000, "datetime"));
  expect(pane.querySelector(".mail-reader-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-remote").textContent).toBe(
    "Remote content blocked for your protection. Loading it may reveal your IP address and confirm that you've opened this message.",
  );
  expect(pane.querySelector(".mail-reader-remote-row").classList.contains("is-unknown")).toBe(true);
  expect(pane.querySelector(".mail-reader-cancel-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-accept-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-always-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-load-remote").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
  const zoom = pane.querySelector(".mail-reader-zoom");
  expect(zoom.dataset.zoom).toBe("mailDetail");
  const zoomInput = zoom.querySelector("input");
  expect(zoomInput.type).toBe("range");
  expect(zoomInput.min).toBe("0.05");
  expect(zoomInput.max).toBe("5");
  expect(zoomInput.step).toBe("0.05");
  expect(zoomInput.getAttribute("aria-label")).toBe("Message zoom");
  expect(zoom.querySelector(".zoom-value").textContent).toBe("100%");
  zoomInput.click();
  expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
  expect(pane.querySelector(".mail-reader-tabs").classList.contains("button-bar")).toBe(true);
  expect(pane.querySelector(".mail-reader-tab[data-view='message'] .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe(
    "mail.tab.message",
  );
  expect(pane.querySelector(".mail-reader-tab[data-view='source'] [data-icon-key]").getAttribute("data-icon-key")).toBe(
    "mail.tab.source",
  );
  expect(pane.querySelector(".mail-reader-own-tab").getAttribute("aria-label")).toBe("Open in a tab");
  expect(pane.querySelector(".mail-reader-own-tab").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-palette").getAttribute("aria-label")).toBe("Actions");
  pane.querySelector(".mail-reader-palette").click();
  expect(openedActions).toEqual(["Actions"]);
  const side = pane.querySelector(".mail-reader-side");
  expect([...side.children].map((node) => node.className)).toEqual([
    "mail-reader-theme",
    "mail-reader-trust",
    "mail-reader-print",
  ]);
  expect(pane.querySelector(".mail-reader-theme").getAttribute("aria-label")).toBe("Light message");
  expect(pane.querySelector(".mail-reader-theme [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.theme.sun");
  expect(pane.querySelector(".mail-reader-print").getAttribute("aria-label")).toBe("Print");
  expect(pane.querySelector(".mail-reader-print [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.print");
  const trust = pane.querySelector(".mail-reader-trust");
  expect(trust.getAttribute("aria-label")).toBe("Trust this message");
  expect(trust.getAttribute("aria-pressed")).toBe("false");
  expect(trust.querySelector("[data-icon-key]").getAttribute("data-icon-key")).toBe("mail.trust");
  expect(zoom.previousElementSibling.classList.contains("mail-reader-tab")).toBe(true);
  const frame = [...pane.querySelectorAll("iframe.html-pane")].find((node) =>
    (node.getAttribute("src") || "").startsWith("pav-html://mail/3"),
  );
  expect(frame).toBeTruthy();
  expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
  expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
  expect(frame.getAttribute("src")).toMatch(/pav-html:\/\/mail\/3\?s=[0-9a-f]{32}$/);
  expect(frame.getAttribute("srcdoc")).toBeNull();
  expect(pane.querySelector(".mail-reader-files").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-files table")).toBeNull();
  expect(pane.querySelector(".mail-reader-text").textContent).toBe("");
  expect(pane.querySelector(".mail-reader-header").textContent).toBe("");
  expect(pane.querySelector(".mail-reader-source").textContent).toBe("");

  pane.querySelector(".mail-reader-reveal").click();
  expect(pane.querySelector(".mail-reader-reveal").getAttribute("aria-expanded")).toBe("true");
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("bea@example.test");
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("Cc");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("Bcc");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("Reply-To");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("list.example");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("To");

  pane.querySelector(".mail-reader-tab[data-view='plain']").click();
  expect(pane.querySelector(".mail-reader-text").textContent).toBe("Plain hello");
  expect(pane.querySelector(".mail-reader-text").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-tab[data-view='plain']").getAttribute("aria-selected")).toBe("true");
  expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);

  pane.querySelector(".mail-reader-tab[data-view='message']").click();
  pane.querySelector(".mail-reader-accept-remote").click();
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
    expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);
  });

  pane.querySelector(".mail-reader-trust").click();
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true, trusted: true });
    expect(pane.querySelector(".mail-reader-trust").getAttribute("aria-pressed")).toBe("true");
  });

  pane.querySelector(".mail-reader-tab[data-view='translate']").click();
  expect(pane.querySelector(".mail-reader-frame-host").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-body").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);
  const translated = [...pane.querySelectorAll("iframe.html-pane")].find((node) =>
    (node.getAttribute("src") || "").startsWith("pav-html://mail/3"),
  );
  expect(translated).toBeTruthy();

  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect(pane.querySelector(".mail-reader-files").hidden).toBe(false);
  const attachRows = [...pane.querySelectorAll(".mail-reader-files tr")].slice(1).map((row) =>
    [...row.querySelectorAll("td")].map((cell) => cell.textContent),
  );
  expect(attachRows).toEqual([
    ["Attachments1"],
    ["icon", "4 b", "saved.txt", "text/plain"],
    ["Embedded Content1"],
  ]);
  expect([...pane.querySelectorAll(".mail-reader-files .pav-group-count")].map((node) => node.textContent)).toEqual(["1", "1"]);
  pane.querySelector(".mail-reader-files tr[data-attach-group='Embedded Content']").click();
  expect([...pane.querySelectorAll(".mail-reader-files tr")].some((row) => row.textContent.includes("pic.png"))).toBe(true);
  expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailAttachments");
  pane.querySelector(".mail-reader-tab[data-view='plain']").click();
  expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailPlain");
  pane.querySelector(".mail-reader-tab[data-view='translate']").click();
  expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailDetail");
  pane.querySelector(".mail-reader-tab[data-view='message']").click();
  expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailDetail");

  api.emit("link.clicked", { paneId: "isolation", n: 0 });
  expect(confirms).toEqual([]);
  expect(api.opened).toEqual([]);
  api.emit("link.clicked", { paneId: "mail", n: 1 });
  await vi.waitFor(() => expect(confirms.at(-1) && confirms.at(-1).text).toBe("mailto:ann@example.test"));
  expect(confirms.at(-1).okLabel).toBe("Close");
  expect(api.opened).toEqual([]);
  api.emit("link.clicked", { paneId: "mail", n: 0 });
  await vi.waitFor(() => expect(confirms.at(-1) && confirms.at(-1).text).toContain("This link says it goes to https://other.test/login"));
  await vi.waitFor(() => expect(api.opened).toEqual([{ url: "https://example.test/a" }]));

  await reader.open("");
  expect(pane.querySelector(".mail-reader-empty").textContent).toBe("Select a message.");
  reader.stop();
  pane.remove();
});

test("Open in a tab calls onOwnTab, and a message tab hides the left header toolbar", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const opened = [];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, {
    api,
    confirm: () => Promise.resolve(false),
    onOwnTab() {
      opened.push(reader.current());
    },
  });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-own-tab").click();
  expect(opened).toEqual([{ messageId: "msg:foods/a1:e1", subject: htmlMessage.subject, isDraft: false }]);
  reader.stop();
  pane.remove();

  const tabPane = document.createElement("div");
  document.body.append(tabPane);
  const tabReader = createMailReader(tabPane, {
    api,
    ownTab: false,
    headerTools: false,
    composeTools: true,
    revealMore: true,
    confirm: () => Promise.resolve(false),
  });
  expect(tabPane.querySelector(".mail-reader-tools").hidden).toBe(true);
  expect(tabPane.querySelector(".mail-reader-compose").hidden).toBe(false);
  expect(tabPane.querySelector(".mail-reader-new")).not.toBeNull();
  expect(tabPane.querySelector(".mail-reader-compose").firstElementChild.classList.contains("mail-reader-new")).toBe(true);
  expect(tabPane.querySelector(".mail-reader-new").textContent).toBe("New");
  expect(tabPane.querySelector(".mail-reader-new").disabled).toBe(false);
  expect(tabPane.querySelector(".mail-reader-new .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.new");
  expect(tabPane.querySelector(".mail-reader-reply")).not.toBeNull();
  expect(tabPane.querySelector(".mail-reader-reply").textContent).toBe("Reply");
  expect(tabPane.querySelector(".mail-reader-reply-all").textContent).toBe("Reply all");
  expect(tabPane.querySelector(".mail-reader-forward").textContent).toBe("Forward");
  expect(tabPane.querySelector(".mail-reader-forward-attach").textContent).toBe("Forward as attachment");
  expect(tabPane.querySelector(".mail-reader-reply .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.reply");
  expect(tabPane.querySelector(".mail-reader-side").hidden).toBe(false);
  await tabReader.open("msg:foods/a1:e1");
  expect(tabPane.querySelector(".mail-reader-more").hidden).toBe(false);
  expect(tabPane.querySelector(".mail-reader-more").textContent).toContain("Cc");
  expect(tabPane.querySelector(".mail-reader-more").textContent).toContain("bea@example.test");
  tabReader.stop();
  tabPane.remove();
});

test("choosing another message covers the letter before the remote-image line moves", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:e1": htmlMessage,
    "msg:foods/a1:e2": { ...htmlMessage, id: "msg:foods/a1:e2", subject: "Next", hasRemote: false, htmlUrl: "pav-html://mail/4" },
  });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(false);
  api.hold("msg:foods/a1:e2");
  const pending = reader.open("msg:foods/a1:e2");
  expect(pane.querySelector(".mail-reader-load")).not.toBeNull();
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-remote-row").classList.contains("is-switching")).toBe(true);
  expect(pane.querySelector(".mail-reader-load-remote").disabled).toBe(true);
  api.release("msg:foods/a1:e2");
  await pending;
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-remote-row").classList.contains("is-switching")).toBe(false);
  expect(pane.querySelector(".mail-reader-load-remote").disabled).toBe(false);
  api.hold("msg:foods/a1:e1");
  const again = reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-load")).not.toBeNull();
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(true);
  api.release("msg:foods/a1:e1");
  await again;
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-remote-row").classList.contains("is-switching")).toBe(false);
  reader.stop();
  pane.remove();
});

test("choosing a message shows the loading panel before message.get returns", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.hold("msg:foods/a1:e1");
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  const pending = reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-load").textContent).toBe("Loading message");
  expect(pane.querySelector(".mail-reader-body").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-frame-host").hidden).toBe(false);
  await Promise.resolve();
  expect(api.calls).toEqual([{ id: "msg:foods/a1:e1", allowRemote: false }]);
  expect(pane.querySelector(".mail-reader-load").textContent).toBe("Loading message");
  api.release("msg:foods/a1:e1");
  await pending;
  reader.stop();
  pane.remove();
});

test("a slow reply does not replace a newer message", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:old": { ...htmlMessage, subject: "Old", htmlUrl: null, links: [], hasRemote: false, text: "old" },
    "msg:foods/a1:new": { ...htmlMessage, subject: "New", htmlUrl: null, links: [], hasRemote: false, text: "new" },
  });
  api.hold("msg:foods/a1:old");
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  const first = reader.open("msg:foods/a1:old");
  const second = reader.open("msg:foods/a1:new");
  await second;
  api.release("msg:foods/a1:old");
  await first;
  expect(pane.querySelector(".mail-reader-subject").textContent).toBe("New");
  expect(pane.querySelector(".mail-reader-text").textContent).toBe("new");
  reader.stop();
  pane.remove();
});

test("a network failure says the server is not reachable", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const err = new Error("request failed");
  err.code = "network";
  const api = fakeApi({ "msg:foods/a1:down": err });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:down");
  expect(pane.querySelector(".mail-reader-status").textContent).toBe(
    "The mail server is not reachable. This message is not stored on this computer.");
  reader.stop();
  pane.remove();
});

test("a failed open and a refused link stay on the pane", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:e1": new Error("no"),
    "msg:foods/a1:ok": {
      subject: "",
      text: "",
      textOmitted: true,
      htmlUrl: "pav-html://mail/4",
      links: ["https://fail.test/"],
      hasRemote: false,
      from: [],
      attachments: [],
    },
  });
  let allow = false;
  const reader = createMailReader(pane, {
    api,
    confirm() {
      return Promise.resolve(allow);
    },
  });
  await reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-status").textContent).toBe("Could not open that message.");
  await reader.open("msg:foods/a1:ok");
  expect(pane.querySelector(".mail-reader-subject").textContent).toBe("(No subject)");
  expect(pane.querySelector(".mail-reader-text").hidden).toBe(true);
  allow = true;
  api.emit("link.clicked", { paneId: "mail", n: 0 });
  await vi.waitFor(() => expect(pane.querySelector(".mail-reader-status").textContent).toBe("Could not open that link."));
  allow = false;
  api.opened.length = 0;
  api.emit("link.clicked", { paneId: "mail", n: 0 });
  await Promise.resolve();
  await Promise.resolve();
  expect(api.opened).toEqual([]);
  reader.stop();
  pane.remove();
});

test("header and source fill only after those tabs open", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const fetched = [];
  const previous = globalThis.fetch;
  globalThis.fetch = (url) => {
    fetched.push(String(url));
    if (String(url).includes("/header/")) {
      return Promise.resolve({ ok: true, text: () => Promise.resolve("Subject: Html\n\n[]") });
    }
    if (String(url).includes("/source/")) {
      return Promise.resolve({ ok: true, text: () => Promise.resolve("<p>Visible hello</p>") });
    }
    return Promise.resolve({ ok: false, text: () => Promise.resolve("") });
  };
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  try {
    await reader.open("msg:foods/a1:e1");
    expect(fetched).toEqual([]);
    pane.querySelector(".mail-reader-tab[data-view='header']").click();
    await vi.waitFor(() => {
      expect(pane.querySelector(".mail-reader-header").textContent).toBe("Subject: Html\n\n[]");
    });
    expect(fetched).toEqual(["pav-html://header/3"]);
    expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailHeader");
    pane.querySelector(".mail-reader-tab[data-view='source']").click();
    await vi.waitFor(() => {
      expect(pane.querySelector(".mail-reader-source").textContent).toBe("<p>\n  Visible hello\n</p>");
    });
    expect(fetched).toEqual(["pav-html://header/3", "pav-html://source/3"]);
    expect(pane.querySelector(".mail-reader-zoom").dataset.zoom).toBe("mailSource");
    expect(pane.querySelector(".mail-reader-source").textContent).not.toContain("javascript");
  } finally {
    globalThis.fetch = previous;
    reader.stop();
    pane.remove();
  }
});

test("the message theme toggle stores light or dark", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const sets = [];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.prefs = {
    get: () => Promise.resolve({ mail: { cssExtra: [], messageTheme: null } }),
    set(body) {
      sets.push(body);
      return Promise.resolve({ mail: { cssExtra: [], messageTheme: body.mail.messageTheme } });
    },
  };
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  await Promise.resolve();
  pane.querySelector(".mail-reader-theme").click();
  await vi.waitFor(() => {
    expect(sets).toEqual([{ mail: { messageTheme: "light" } }]);
    expect(pane.querySelector(".mail-reader-theme").getAttribute("aria-label")).toBe("Dark message");
    expect(pane.querySelector(".mail-reader-theme [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.theme.moon");
  });
  reader.stop();
  pane.remove();
});

test("print uses the tab on screen and a print webview url", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const previous = globalThis.fetch;
  globalThis.fetch = (url) => {
    if (String(url).includes("/header/")) {
      return Promise.resolve({ ok: true, text: () => Promise.resolve("Subject: Html\n\n[]") });
    }
    return Promise.resolve({ ok: false, text: () => Promise.resolve("") });
  };
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const printed = [];
  api.message.print = (body) => {
    api.calls.push(body);
    return Promise.resolve({ url: "pav-html://print/1" });
  };
  const reader = createMailReader(pane, {
    api,
    confirm: () => Promise.resolve(false),
    hostServices: {
      printUrl(url) {
        printed.push(url);
      },
    },
  });
  try {
    await reader.open("msg:foods/a1:e1");
    const viewing = [...pane.querySelectorAll("iframe.html-pane")].find((node) =>
      (node.getAttribute("src") || "").startsWith("pav-html://mail/3"),
    );
    const posted = [];
    viewing.contentWindow.postMessage = (data) => {
      posted.push(data);
    };
    pane.querySelector(".mail-reader-print").click();
    expect(printed[0]).toMatch(/^pav-html:\/\/mail\/3\?s=[0-9a-f]{32}&print=1$/);
    expect(posted.some((item) => item && item.kind === "print")).toBe(false);
    expect(document.body.querySelector("iframe.mail-print-frame")).toBeNull();
    pane.querySelector(".mail-reader-tab[data-view='plain']").click();
    pane.querySelector(".mail-reader-print").click();
    await vi.waitFor(() => {
      expect(printed.at(-1)).toBe("pav-html://print/1");
    });
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", tab: "plain" });
    pane.querySelector(".mail-reader-tab[data-view='header']").click();
    await vi.waitFor(() => {
      expect(pane.querySelector(".mail-reader-header").textContent).toBe("Subject: Html\n\n[]");
    });
    pane.querySelector(".mail-reader-print").click();
    await vi.waitFor(() => {
      expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", tab: "header" });
      expect(printed.at(-1)).toBe("pav-html://print/1");
    });
  } finally {
    globalThis.fetch = previous;
    reader.stop();
    pane.remove();
  }
});

test("a saved icon override paints on the reader tabs", () => {
  setAppliedIcons({ "mail.tab.message": '<i class="fa-solid fa-star"></i>' });
  const pane = document.createElement("div");
  document.body.append(pane);
  try {
    createMailReader(pane, { api: { message: { get: () => Promise.resolve(null) } } });
    const icon = pane.querySelector(".mail-reader-tab[data-view='message'] [data-icon-key]");
    expect(icon.getAttribute("data-icon-key")).toBe("mail.tab.message");
    expect(icon.getAttribute("data-icon-source")).toBe("override");
    expect(icon.className).toContain("fa-star");
    expect(icon.getAttribute("draggable")).toBe("false");
    const source = pane.querySelector(".mail-reader-tab[data-view='source'] [data-icon-key]");
    expect(source.getAttribute("data-icon-source")).toBe("shipped");
  } finally {
    setAppliedIcons({});
    pane.remove();
  }
});

test("choosing another message opens Message when it has HTML, and Plain when it does not", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const previous = globalThis.fetch;
  globalThis.fetch = (url) => {
    if (String(url).includes("/header/")) {
      return Promise.resolve({ ok: true, text: () => Promise.resolve("Subject: Next\n\n[]") });
    }
    return Promise.resolve({ ok: false, text: () => Promise.resolve("") });
  };
  const api = fakeApi({
    "msg:foods/a1:e1": htmlMessage,
    "msg:foods/a1:e2": { ...htmlMessage, id: "msg:foods/a1:e2", subject: "Next", htmlUrl: "pav-html://mail/4", headerUrl: "pav-html://header/4", sourceUrl: "pav-html://source/4" },
    "msg:foods/a1:plain": { ...htmlMessage, id: "msg:foods/a1:plain", subject: "Plain only", htmlUrl: null, headerUrl: "pav-html://header/5", sourceUrl: null, hasRemote: false, text: "plain only" },
  });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  try {
    await reader.open("msg:foods/a1:e1");
    expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
    pane.querySelector(".mail-reader-tab[data-view='header']").click();
    await vi.waitFor(() => {
      expect(pane.querySelector(".mail-reader-tab[data-view='header']").getAttribute("aria-selected")).toBe("true");
    });
    await reader.open("msg:foods/a1:e2");
    expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
    expect(pane.querySelector(".mail-reader-header").hidden).toBe(true);
    await reader.open("msg:foods/a1:plain");
    expect(pane.querySelector(".mail-reader-tab[data-view='plain']").getAttribute("aria-selected")).toBe("true");
    expect(pane.querySelector(".mail-reader-text").textContent).toBe("plain only");
    pane.querySelector(".mail-reader-tab[data-view='plain']").click();
    await reader.open("msg:foods/a1:e2");
    expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
    pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
    await reader.open("msg:foods/a1:plain");
    expect(pane.querySelector(".mail-reader-tab[data-view='plain']").getAttribute("aria-selected")).toBe("true");
  } finally {
    globalThis.fetch = previous;
    reader.stop();
    pane.remove();
  }
});

test("opening the message already shown does not load it again", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  expect(api.calls).toHaveLength(1);
  await reader.open("msg:foods/a1:e1");
  expect(api.calls).toHaveLength(1);
  reader.stop();
  pane.remove();
});

test("emptying the reader lets the same message open again", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  expect(api.calls).toHaveLength(1);
  await reader.open("");
  expect(pane.querySelector(".mail-reader-body").hidden).toBe(true);
  await reader.open("msg:foods/a1:e1");
  expect(api.calls).toHaveLength(2);
  reader.stop();
  pane.remove();
});

test("the first message with no HTML still opens on Plain", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:plain": { ...htmlMessage, id: "msg:foods/a1:plain", htmlUrl: null, headerUrl: "pav-html://header/5", sourceUrl: null, hasRemote: false, text: "plain only" },
  });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:plain");
  expect(pane.querySelector(".mail-reader-tab[data-view='plain']").getAttribute("aria-selected")).toBe("true");
  reader.stop();
  pane.remove();
});

test("the reader footer shows loading and message statistics", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  document.body.append(pane, footer);
  const api = fakeApi({
    "msg:foods/a1:e1": {
      ...htmlMessage,
      size: 4096,
      wordCount: 14,
      readingGrade: 6,
      htmlUrl: null,
      headerUrl: "pav-html://header/5",
      sourceUrl: null,
      hasRemote: false,
      text: "The quick brown fox jumps over the lazy dog. Another sentence follows here.",
    },
  });
  api.hold("msg:foods/a1:e1");
  const reader = createMailReader(pane, { api, footer, confirm: () => Promise.resolve(false) });
  const pending = reader.open("msg:foods/a1:e1");
  expect(footer.querySelector(".mail-footer-info").textContent).toBe("Select a message.");
  expect(pane.querySelector(".mail-reader-load-label")).toBeNull();
  api.release("msg:foods/a1:e1");
  await pending;
  expect(footer.querySelector(".mail-footer-info").textContent).toMatch(/^Message loaded in \d+(\.\d)?s$/);
  expect(footer.querySelector(".mail-footer-stats").textContent).toBe("4 kb · 14 words · 2 files · Grade 6 · 1m");
  reader.stop();
  pane.remove();
  footer.remove();
});

test("the loading cover reaches the reader footer", async () => {
  const stack = document.createElement("div");
  stack.className = "mail-detail-stack";
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  stack.append(pane, footer);
  document.body.append(stack);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.hold("msg:foods/a1:e1");
  const reader = createMailReader(pane, { api, footer, confirm: () => Promise.resolve(false) });
  const pending = reader.open("msg:foods/a1:e1");
  const body = pane.querySelector(".mail-reader-body");
  body.getBoundingClientRect = () => ({ top: 80, left: 12, right: 212, bottom: 280, width: 200, height: 200 });
  footer.getBoundingClientRect = () => ({ top: 280, left: 12, right: 212, bottom: 312, width: 200, height: 32 });
  stack.getBoundingClientRect = () => ({ top: 0, left: 0, right: 220, bottom: 312, width: 220, height: 312 });
  const cover = stack.querySelector(".mail-reader-load");
  expect(cover).not.toBeNull();
  expect(pane.querySelector(".mail-reader-load")).toBeNull();
  pane.querySelector(".mail-reader-frame-host").dispatchEvent(new Event("scroll"));
  expect(cover.style.top).toBe("80px");
  expect(cover.style.height).toBe("232px");
  expect(footer.querySelector(".mail-footer-info").textContent).toBe("Select a message.");
  expect(footer.querySelector(".mail-footer-stats").textContent).toBe("");
  api.release("msg:foods/a1:e1");
  await pending;
  reader.stop();
  stack.remove();
});

test("choosing another message leaves the footer text and stats until the cover lifts", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  document.body.append(pane, footer);
  const first = {
    ...htmlMessage,
    size: 4096,
    wordCount: 14,
    readingGrade: 6,
    htmlUrl: null,
    headerUrl: "pav-html://header/5",
    sourceUrl: null,
    hasRemote: false,
    text: "The quick brown fox jumps over the lazy dog. Another sentence follows here.",
  };
  const api = fakeApi({
    "msg:foods/a1:e1": first,
    "msg:foods/a1:e2": { ...first, id: "msg:foods/a1:e2", subject: "Next", size: 2048, wordCount: 7 },
  });
  const reader = createMailReader(pane, { api, footer, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  const left = footer.querySelector(".mail-footer-info").textContent;
  const right = footer.querySelector(".mail-footer-stats").textContent;
  expect(left).toMatch(/^Message loaded in \d+(\.\d)?s$/);
  expect(right).toBe("4 kb · 14 words · 2 files · Grade 6 · 1m");
  api.hold("msg:foods/a1:e2");
  const pending = reader.open("msg:foods/a1:e2");
  expect(footer.querySelector(".mail-footer-info").textContent).toBe(left);
  expect(footer.querySelector(".mail-footer-stats").textContent).toBe(right);
  api.release("msg:foods/a1:e2");
  await pending;
  expect(footer.querySelector(".mail-footer-info").textContent).toMatch(/^Message loaded in \d+(\.\d)?s$/);
  expect(footer.querySelector(".mail-footer-stats").textContent).toBe("2 kb · 7 words · 2 files · Grade 6 · 1m");
  reader.stop();
  pane.remove();
  footer.remove();
});

test("fitFooterUrl shortens a long address in the middle", () => {
  const measure = (text) => text.length;
  expect(fitFooterUrl("https://example.test/a", 40, measure)).toBe("https://example.test/a");
  const fitted = fitFooterUrl("https://example.com/somereallylongtext/somemoretext/index.html", 32, measure);
  expect(fitted.length).toBeLessThanOrEqual(32);
  expect(fitted.startsWith("https://")).toBe(true);
  expect(fitted.endsWith("index.html")).toBe(true);
  expect(fitted).toContain("...");
  expect(fitFooterUrl("https://example.test/a", 0, measure)).toBe("https://example.test/a");
});

test("hovering a letter link shows the address on the footer", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  document.body.append(pane, footer);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, { api, footer, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  const frame = [...pane.querySelectorAll("iframe.html-pane")].find((node) =>
    (node.getAttribute("src") || "").startsWith("pav-html://mail/3"),
  );
  expect(frame).toBeTruthy();
  window.dispatchEvent(new MessageEvent("message", {
    data: { pav: "view", kind: "ready" },
    origin: "null",
    source: frame.contentWindow,
  }));
  await vi.waitFor(() => {
    expect(footer.querySelector(".mail-footer-info").textContent).toMatch(/^Message loaded in \d+(\.\d)?s$/);
  });
  const loaded = footer.querySelector(".mail-footer-info").textContent;
  window.dispatchEvent(new MessageEvent("message", {
    data: { pav: "view", kind: "hover", href: "pav-link://mail/0" },
    origin: "null",
    source: frame.contentWindow,
  }));
  expect(footer.querySelector(".mail-footer-info").textContent).toBe("https://example.test/a");
  window.dispatchEvent(new MessageEvent("message", {
    data: { pav: "view", kind: "hover", href: "" },
    origin: "null",
    source: frame.contentWindow,
  }));
  expect(footer.querySelector(".mail-footer-info").textContent).toBe(loaded);
  reader.stop();
  pane.remove();
  footer.remove();
});

test("the expanded header shows Reply-To when that list is present", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:e1": {
      ...htmlMessage,
      replyTo: [{ name: "Desk", email: "desk@example.test" }],
    },
  });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-reveal").click();
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("Reply-To");
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("desk@example.test");
  reader.stop();
  pane.remove();
});

test("Load refreshes Embedded Content from the reply", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const blocked = { ...htmlMessage, attachments: [] };
  const api = fakeApi({ "msg:foods/a1:e1": blocked });
  const inner = api.message.get.bind(api);
  api.message.get = (body) => inner(body).then((found) => {
    if (body && body.allowRemote === true) {
      return {
        ...found,
        remoteLoaded: true,
        attachments: [{
          partId: "remote:1",
          name: "sale.png",
          mime: "image/png",
          size: 12,
          disposition: "inline",
          blobId: "abc",
        }],
      };
    }
    return found;
  });
  const reader = createMailReader(pane, { api, confirm: () => Promise.resolve(false) });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect(pane.querySelector(".mail-reader-files").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-nofiles").textContent).toBe("No attachments.");
  pane.querySelector(".mail-reader-tab[data-view='message']").click();
  pane.querySelector(".mail-reader-accept-remote").click();
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
    expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);
  });
  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  pane.querySelector(".mail-reader-files tr[data-attach-group='Embedded Content']").click();
  expect([...pane.querySelectorAll(".mail-reader-files tr")].some((row) => row.textContent.includes("sale.png"))).toBe(true);
  reader.stop();
  pane.remove();
});

test("the attachments tab uses the shared navigator", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  footer.className = "button-bar";
  document.body.append(pane, footer);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, {
    api,
    footer,
    menu: { open() {} },
    confirm: () => Promise.resolve(false),
  });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect([...footer.querySelectorAll(".pav-module-nav button")].map((b) => b.dataset.moduleAction || b.dataset.step).filter(Boolean)).toEqual([
    "first", "pagePrev", "prev", "refresh", "save", "open", "saveAll", "export", "settings", "next", "pageNext", "last",
  ]);
  expect(footer.querySelectorAll(".pav-nav-gap")).toHaveLength(2);
  expect(footer.querySelector('[data-module-action="add"]')).toBeNull();
  expect(footer.querySelector('[data-module-action="export"]').disabled).toBe(false);
  expect(footer.querySelector(".mail-footer-info")).toBeNull();
  expect(footer.querySelector('[data-attach-action="save"]')).not.toBeNull();
  expect(footer.querySelector('[data-attach-action="open"]')).not.toBeNull();
  expect(footer.querySelector('[data-attach-action="saveAll"]')).not.toBeNull();
  pane.querySelector(".mail-reader-tab[data-view='plain']").click();
  expect(footer.querySelector(".mail-footer-stats")).not.toBeNull();
  reader.stop();
  pane.remove();
  footer.remove();
});

const HASH = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

test("attachment click selects, double-click previews an image, and Open asks before an executable", async () => {
  const pane = document.createElement("div");
  const footer = document.createElement("div");
  footer.className = "button-bar";
  document.body.append(pane, footer);
  const confirms = [];
  const saved = [];
  const api = fakeApi({
    "msg:foods/a1:e1": {
      ...htmlMessage,
      attachments: [
        { partId: "2", name: "pic.png", mime: "image/png", size: 68, blobId: HASH, disposition: "attachment" },
        { partId: "3", name: "setup.exe", mime: "application/x-msdownload", size: 12, blobId: HASH, disposition: "attachment" },
      ],
    },
  });
  const reader = createMailReader(pane, {
    api,
    footer,
    menu: { open() {} },
    confirm(spec) {
      confirms.push(spec);
      return Promise.resolve(false);
    },
    hostServices: {
      dialog: {
        save: async (spec) => {
          saved.push(spec);
          return "/tmp/out.bin";
        },
        open: async (spec) => {
          saved.push(spec);
          return "/tmp/all";
        },
      },
    },
  });
  await reader.open("msg:foods/a1:e1");
  const strip = pane.querySelector(".mail-reader-images");
  expect(strip.hidden).toBe(false);
  expect(strip.querySelector("figcaption").textContent).toBe("pic.png");
  expect(strip.querySelector("img").getAttribute("src")).toBe(`pav-blob://localhost/foods%2Fa1/${HASH}`);
  strip.querySelector(".mail-reader-image").click();
  const dialog = document.querySelector(".mail-reader-preview-dialog");
  expect(dialog.hidden).toBe(false);
  expect(dialog.querySelector("p").textContent).toBe("pic.png");
  expect(dialog.querySelector(".mail-reader-preview-close").getAttribute("aria-label")).toBe("Close");
  dialog.querySelector(".mail-reader-preview-close").click();
  expect(dialog.hidden).toBe(true);
  strip.querySelector(".mail-reader-image").click();
  expect(dialog.hidden).toBe(false);
  dialog.click();
  expect(dialog.hidden).toBe(true);

  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  const rows = [...pane.querySelectorAll(".mail-reader-files tr[data-attach-id]")];
  rows[0].click();
  expect(api.calls.filter((item) => item.open)).toEqual([]);
  rows[0].dispatchEvent(new MouseEvent("dblclick", { bubbles: true }));
  expect(dialog.hidden).toBe(false);
  dialog.querySelector(".mail-reader-preview-close").click();

  rows[1].click();
  footer.querySelector('[data-attach-action="open"]').click();
  await vi.waitFor(() => expect(confirms.at(-1) && confirms.at(-1).okLabel).toBe("Open"));
  expect(api.calls.filter((item) => item.open)).toEqual([]);

  footer.querySelector('[data-attach-action="save"]').click();
  await vi.waitFor(() => expect(api.calls.at(-1)).toEqual({
    save: { messageId: "msg:foods/a1:e1", partId: "3", destPath: "/tmp/out.bin" },
  }));
  expect(saved).toHaveLength(1);

  footer.querySelector('[data-attach-action="saveAll"]').click();
  await vi.waitFor(() => expect(api.calls.at(-1)).toEqual({
    saveAll: { messageId: "msg:foods/a1:e1", destDir: "/tmp/all" },
  }));
  expect(saved.at(-1)).toEqual({ directory: true, title: "Save all attachments" });

  pane.querySelector(".mail-reader-tab[data-view='source']").click();
  pane.querySelector(".mail-reader-save-eml").click();
  await vi.waitFor(() => expect(api.calls.filter((item) => item.raw).length).toBe(2));
  expect(api.calls.filter((item) => item.raw)).toEqual([
    { raw: { id: "msg:foods/a1:e1" } },
    { raw: { id: "msg:foods/a1:e1", destPath: "/tmp/out.bin" } },
  ]);
  reader.stop();
  pane.remove();
  footer.remove();
});

test("the Embedded Content group count uses thousands separators", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const attachments = Array.from({ length: 1158 }, (_, i) => ({
    partId: `html:img:${i + 1}`,
    name: `pic-${i + 1}.png`,
    mime: "image/png",
    size: 68,
    blobId: HASH,
    disposition: "inline",
  }));
  const api = fakeApi({
    "msg:foods/a1:e1": { ...htmlMessage, attachments },
  });
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect(pane.querySelector(".mail-reader-files .pav-group-count").textContent).toBe("1,158");
  reader.stop();
  pane.remove();
});

test("an SVG picture sits on white in the table, the strip, and the viewer", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:e1": {
      ...htmlMessage,
      attachments: [
        { partId: "html:svg:1", name: "chart.svg", mime: "image/svg+xml", size: 120, blobId: HASH, disposition: "attachment" },
      ],
    },
  });
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  const stripImg = pane.querySelector(".mail-reader-images img");
  expect(stripImg.classList.contains("mail-reader-svg")).toBe(true);
  stripImg.closest(".mail-reader-image").click();
  expect(document.querySelector(".mail-reader-preview-dialog img").classList.contains("mail-reader-svg")).toBe(true);
  document.querySelector(".mail-reader-preview-close").click();
  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect([...pane.querySelectorAll(".mail-reader-files th")].map((node) => node.textContent)).toEqual([
    "Preview", "Size", "Filename", "Type",
  ]);
  reader.stop();
  pane.remove();
});

test("image attachments sit below a full-height letter and the Message tab scrolls", async () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../../public/styles/theme.css"), "utf8");
  expect(css).toMatch(/\.pav-root \.mail-reader-body \{[^}]*overflow:\s*auto;/);
  expect(css).toMatch(/\.pav-root \.mail-reader-frame-host \{[^}]*min-height:\s*100%;/);
  expect(css).toMatch(/\.pav-root \.mail-reader-images \{[^}]*max-width:\s*100%;/);
  expect(css).not.toMatch(/\.pav-root \.mail-reader-images \{[^}]*max-height:\s*50%;/);

  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({
    "msg:foods/a1:e1": {
      ...htmlMessage,
      attachments: [
        { partId: "2", name: "hero.jpg", mime: "image/jpeg", size: 297048, blobId: HASH, disposition: "attachment" },
        { partId: "3", name: "square.jpg", mime: "image/jpeg", size: 157124, blobId: HASH, disposition: "attachment" },
      ],
    },
  });
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-frame-host").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-images").hidden).toBe(false);
  expect(pane.querySelectorAll(".mail-reader-images figure")).toHaveLength(2);
  reader.stop();
  pane.remove();
});

test("Remember shows for a matching contact and later letters load without Load", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const contacts = [{ id: "mock/a1/c1", emails: ["ann@example.test"], allowRemote: false }];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage, "msg:foods/a1:e2": { ...htmlMessage, id: "msg:foods/a1:e2" } });
  api.contact = {
    list() {
      return Promise.resolve({ contacts: structuredClone(contacts), total: contacts.length });
    },
    allowRemote(body) {
      const row = contacts.find((item) => item.id === body.id);
      if (row) {
        row.allowRemote = body.allow === true;
      }
      return Promise.resolve({});
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  await vi.waitFor(() => {
    expect(pane.querySelector(".mail-reader-remember-remote").hidden).toBe(false);
  });
  pane.querySelector(".mail-reader-remember-remote").click();
  await vi.waitFor(() => {
    expect(contacts[0].allowRemote).toBe(true);
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
  });
  await reader.open("msg:foods/a1:e2");
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e2", allowRemote: true });
    expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);
  });
  reader.stop();
  pane.remove();
});

test("a stored mailbox line matches the From address", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const contacts = [{ id: "mock/a1/c1", emails: ["Workada <ann@example.test>"], allowRemote: true }];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({ contacts: structuredClone(contacts), total: contacts.length });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
    expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);
  });
  reader.stop();
  pane.remove();
});

test("Remember stays hidden when the sender is not a contact", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({ contacts: [], total: 0 });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  await Promise.resolve();
  await Promise.resolve();
  expect(pane.querySelector(".mail-reader-remember-remote").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-load-remote").hidden).toBe(true);
  expect(pane.querySelector(".mail-reader-accept-remote").hidden).toBe(false);
  reader.stop();
  pane.remove();
});

test("Cancel hides the unknown-sender bar and leaves remote content blocked", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({ contacts: [], total: 0 });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-cancel-remote").click();
  expect(pane.querySelector(".mail-reader-remote-row").hidden).toBe(true);
  expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: false });
  reader.stop();
  pane.remove();
});

test("Always saves an unknown sender on the receiving account and loads remote content", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const saves = [];
  const allows = [];
  api.contact = {
    list() {
      return Promise.resolve({ contacts: [], total: 0 });
    },
    save(body) {
      saves.push(body);
      return Promise.resolve({ id: "foods/a1/c9", opId: 3 });
    },
    allowRemote(body) {
      allows.push(body);
      return Promise.resolve({});
    },
  };
  api.addressbook = {
    list() {
      return Promise.resolve({
        books: [{ id: "foods/a1/b1", raId: "foods/a1", name: "Contacts" }],
      });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-always-remote").click();
  await vi.waitFor(() => {
    expect(saves).toHaveLength(1);
    expect(saves[0].bookId).toBe("foods/a1/b1");
    expect(saves[0].card.name.full).toBe("Ann <script>");
    expect(saves[0].card.emails["e-work"].address).toBe("ann@example.test");
    expect(allows).toEqual([{ id: "foods/a1/c9", allow: true }]);
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
  });
  reader.stop();
  pane.remove();
});

test("Always asks which book when the receiving account has more than one", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const saves = [];
  api.contact = {
    list() {
      return Promise.resolve({ contacts: [], total: 0 });
    },
    save(body) {
      saves.push(body);
      return Promise.resolve({ id: "foods/a1/c9", opId: 3 });
    },
    allowRemote() {
      return Promise.resolve({});
    },
  };
  api.addressbook = {
    list() {
      return Promise.resolve({
        books: [
          { id: "foods/a1/b1", raId: "foods/a1", name: "Contacts" },
          { id: "foods/a1/b2", raId: "foods/a1", name: "Work" },
        ],
      });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  pane.querySelector(".mail-reader-always-remote").click();
  await vi.waitFor(() => {
    expect(pane.querySelector(".mail-reader-remote-book").hidden).toBe(false);
  });
  expect(saves).toHaveLength(0);
  const pick = pane.querySelector(".mail-reader-remote-book");
  pick.value = "foods/a1/b2";
  pick.dispatchEvent(new Event("change"));
  await vi.waitFor(() => {
    expect(saves).toHaveLength(1);
    expect(saves[0].bookId).toBe("foods/a1/b2");
  });
  reader.stop();
  pane.remove();
});

test("a matching contact with the flag off keeps Load and Remember", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({
        contacts: [{ id: "foods/a1/c1", emails: ["ann@example.test"], allowRemote: false }],
        total: 1,
      });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  expect(pane.querySelector(".mail-reader-remote").textContent).toBe("Remote images are blocked.");
  expect(pane.querySelector(".mail-reader-remote-row").classList.contains("is-unknown")).toBe(false);
  expect(pane.querySelector(".mail-reader-load-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-remember-remote").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-accept-remote").hidden).toBe(true);
  reader.stop();
  pane.remove();
});

test("a later email on an allowed contact loads remote pictures", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({
        contacts: [{ id: "mock/a1/c1", emails: ["other@example.test", "ann@example.test"], allowRemote: true }],
        total: 1,
      });
    },
  };
  const reader = createMailReader(pane, { api });
  await reader.open("msg:foods/a1:e1");
  await vi.waitFor(() => {
    expect(api.calls.at(-1)).toEqual({ id: "msg:foods/a1:e1", allowRemote: true });
  });
  reader.stop();
  pane.remove();
});

test("the reader header keeps a contact photo slot", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const opened = [];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  api.contact = {
    list() {
      return Promise.resolve({
        contacts: [{ id: "mock/a1/c1", raId: "mock/a1", emails: ["ann@example.test"], allowRemote: false }],
        total: 1,
      });
    },
    get() {
      return Promise.resolve({
        id: "mock/a1/c1",
        raId: "mock/a1",
        card: { photos: { p1: { blobId: "ph1" } } },
      });
    },
  };
  const reader = createMailReader(pane, {
    api,
    onOpenContact(id) {
      opened.push(id);
    },
  });
  await reader.open("msg:foods/a1:e1");
  await vi.waitFor(() => {
    expect(pane.querySelector(".mail-reader-photo-img").hidden).toBe(false);
  });
  expect(pane.querySelector(".mail-reader-photo-img").getAttribute("src")).toContain("ph1");
  pane.querySelector(".mail-reader-photo").click();
  expect(opened).toEqual(["mock/a1/c1"]);
  reader.stop();
  pane.remove();
});
