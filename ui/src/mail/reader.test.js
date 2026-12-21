/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { formatInstant } from "../formats.js";
import { setAppliedIcons } from "../common/icons/registry.js";
import { createMailReader, paneIdFromHtmlUrl } from "./reader.js";

function fakeApi(messages) {
  const calls = [];
  const opened = [];
  const listeners = new Set();
  const gates = new Map();
  return {
    calls,
    opened,
    message: {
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
  links: ["https://example.test/a", "mailto:ann@example.test"],
  hasRemote: true,
  attachments: [
    { name: "note.txt", mime: "text/plain", size: 12, disposition: "inline" },
    { name: "page.html", mime: "text/html", size: 40, disposition: "" },
    { name: "saved.txt", mime: "text/plain", size: 4, disposition: "attachment" },
    { name: "pic.png", mime: "image/png", size: 68, disposition: "inline" },
    { name: "wrap", mime: "multipart/mixed", size: 0, disposition: "" },
  ],
};

test("paneIdFromHtmlUrl reads the host and rejects a bad URL", () => {
  expect(paneIdFromHtmlUrl("pav-html://mail/3")).toBe("mail");
  expect(paneIdFromHtmlUrl("pav-html://isolation/1")).toBe("isolation");
  expect(paneIdFromHtmlUrl("pav-link://mail/0")).toBe("");
  expect(paneIdFromHtmlUrl("pav-html://mail")).toBe("");
});

test("a selected message is text plus the sandboxed html url", async () => {
  const pane = document.createElement("div");
  document.body.append(pane);
  const confirms = [];
  const api = fakeApi({ "msg:foods/a1:e1": htmlMessage });
  const reader = createMailReader(pane, {
    api,
    confirm(spec) {
      confirms.push(spec);
      return Promise.resolve(spec.okLabel === "Open");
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
  expect(pane.querySelector(".mail-reader-remote").textContent).toBe("Remote images are blocked.");
  expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
  const zoom = pane.querySelector(".mail-reader-zoom");
  expect(zoom.dataset.zoom).toBe("mailDetail");
  const zoomInput = zoom.querySelector("input");
  expect(zoomInput.type).toBe("range");
  expect(zoomInput.min).toBe("0.05");
  expect(zoomInput.max).toBe("5");
  expect(zoomInput.step).toBe("0.05");
  expect(zoomInput.getAttribute("aria-label")).toBe("Mail detail zoom");
  expect(zoom.querySelector(".zoom-value").textContent).toBe("100%");
  zoomInput.click();
  expect(pane.querySelector(".mail-reader-tab[data-view='message']").getAttribute("aria-selected")).toBe("true");
  expect(pane.querySelector(".mail-reader-tab[data-view='message'] [data-icon-key]").getAttribute("data-icon-key")).toBe(
    "mail.tab.message",
  );
  expect(pane.querySelector(".mail-reader-tab[data-view='source'] [data-icon-key]").getAttribute("data-icon-key")).toBe(
    "mail.tab.source",
  );
  expect(pane.querySelector(".mail-reader-own-tab").getAttribute("aria-label")).toBe("Open in a tab");
  expect(pane.querySelector(".mail-reader-palette").getAttribute("aria-label")).toBe("Palette");
  const trust = pane.querySelector(".mail-reader-trust");
  expect(trust.getAttribute("aria-label")).toBe("Trust this message");
  expect(trust.getAttribute("aria-pressed")).toBe("false");
  expect(trust.querySelector("[data-icon-key]").getAttribute("data-icon-key")).toBe("mail.trust");
  expect(trust.nextElementSibling).toBe(zoom);
  const frame = [...pane.querySelectorAll("iframe.html-pane")].find((node) =>
    (node.getAttribute("src") || "").startsWith("pav-html://mail/3"),
  );
  expect(frame).toBeTruthy();
  expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
  expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
  expect(frame.getAttribute("src")).toMatch(/pav-html:\/\/mail\/3\?s=[0-9a-f]{32}$/);
  expect(frame.getAttribute("srcdoc")).toBeNull();
  const names = [...pane.querySelectorAll(".mail-reader-files li")].map((item) => item.textContent);
  expect(names).toEqual(["saved.txt · text/plain · 4 B", "pic.png · image/png · 68 B"]);
  expect(pane.querySelector(".mail-reader-files").hidden).toBe(true);

  pane.querySelector(".mail-reader-reveal").click();
  expect(pane.querySelector(".mail-reader-reveal").getAttribute("aria-expanded")).toBe("true");
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("bea@example.test");
  expect(pane.querySelector(".mail-reader-more").textContent).toContain("Bcc");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("list.example");
  expect(pane.querySelector(".mail-reader-more").textContent).not.toContain("To");

  pane.querySelector(".mail-reader-tab[data-view='plain']").click();
  expect(pane.querySelector(".mail-reader-text").textContent).toBe("Plain hello");
  expect(pane.querySelector(".mail-reader-text").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-tab[data-view='plain']").getAttribute("aria-selected")).toBe("true");
  expect(pane.querySelector(".mail-reader-remote").hidden).toBe(true);

  pane.querySelector(".mail-reader-tab[data-view='message']").click();
  pane.querySelector(".mail-reader-load-remote").click();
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
  expect(pane.querySelector(".mail-reader-shell").textContent).toBe("This view is not built yet.");
  expect(pane.querySelector(".mail-reader-shell").hidden).toBe(false);
  expect(pane.querySelector(".mail-reader-body").hidden).toBe(true);

  pane.querySelector(".mail-reader-tab[data-view='attachments']").click();
  expect(pane.querySelector(".mail-reader-files").hidden).toBe(false);
  pane.querySelector(".mail-reader-tab[data-view='message']").click();

  api.emit("link.clicked", { paneId: "isolation", n: 0 });
  expect(confirms).toEqual([]);
  expect(api.opened).toEqual([]);
  api.emit("link.clicked", { paneId: "mail", n: 1 });
  await vi.waitFor(() => expect(confirms.at(-1) && confirms.at(-1).text).toBe("mailto:ann@example.test"));
  expect(confirms.at(-1).okLabel).toBe("Close");
  expect(api.opened).toEqual([]);
  api.emit("link.clicked", { paneId: "mail", n: 0 });
  await vi.waitFor(() => expect(api.opened).toEqual([{ url: "https://example.test/a" }]));

  await reader.open("");
  expect(pane.querySelector(".mail-reader-empty").textContent).toBe("Select a message.");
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
