/**
 * @vitest-environment jsdom
 */
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test, vi } from "vitest";
import { centerScrollLeft, createHtmlPane, fitContentExtent, fitCssWidth, fitFrameBox, htmlPaneAfterLoad, htmlPaneInjectFit, htmlPaneSrcdoc } from "./htmlpane.js";

const BLOCKED =
  "default-src 'none'; img-src pav-cid: data:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:";
const REMOTE =
  "default-src 'none'; img-src pav-cid: data: https:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:";

test("the srcdoc carries the locked sandbox policy and the base style", () => {
  const doc = htmlPaneSrcdoc("<p>Hello</p><script>alert(1)</script>", {});
  expect(doc).toContain(`content="${BLOCKED}"`);
  expect(doc).not.toContain("https:");
  expect(doc).toContain("color-scheme: dark");
  expect(doc).toContain("max-width: 100%");
  expect(doc).toContain("<p>Hello</p><script>alert(1)</script>");
  expect(doc).not.toContain("allow-scripts");
  expect(doc).not.toContain("fontawesome");
});

test("allowRemote adds https to img-src only", () => {
  const doc = htmlPaneSrcdoc("<p>x</p>", { allowRemote: true });
  expect(doc).toContain(`content="${REMOTE}"`);
  expect(doc).toContain("frame-src pav-link:");
  expect(doc).not.toContain("navigate-to");
  expect(doc).not.toContain("script-src");
});

test("a load this pane did not write asks for the same srcdoc again", () => {
  const own = htmlPaneAfterLoad(1);
  expect(own).toEqual({ pending: 0, restore: false });
  const navigated = htmlPaneAfterLoad(own.pending);
  expect(navigated).toEqual({ pending: 1, restore: true });
  expect(htmlPaneAfterLoad(navigated.pending)).toEqual({ pending: 0, restore: false });
});

test("the release frame-src allows pav-link and pav-html and no remote host", () => {
  const file = join(dirname(fileURLToPath(import.meta.url)), "../../../src-tauri/tauri.conf.json");
  const csp = JSON.parse(readFileSync(file, "utf8")).app.security.csp;
  const frame = csp.split(";").map((part) => part.trim()).find((part) => part.startsWith("frame-src "));
  expect(frame).toBe("frame-src 'self' pav-link: pav-html:");
  const connect = csp.split(";").map((part) => part.trim()).find((part) => part.startsWith("connect-src "));
  expect(connect).toContain("pav-html:");
});

test("fit style lays the document out in the host and sizes the frame from that", () => {
  const fitted = htmlPaneInjectFit(htmlPaneSrcdoc("<p id='secret'>Hello</p>", {}));
  expect(fitted).toContain('data-pav-fit="pav-fit"');
  expect(fitted).toContain("overflow:hidden");
  expect(fitted).toContain("max-width:100%");
  expect(fitted).toContain("img,video{max-width:100%;height:auto;}");
  expect(fitted).not.toContain("svg,video,table");
  expect(fitted.indexOf("data-pav-fit")).toBeLessThan(fitted.indexOf("</head>"));
  expect(htmlPaneInjectFit(fitted)).toBe(fitted);
  expect(fitFrameBox(400, 200, 100, 300)).toEqual({ height: "400px", width: "100%" });
  /* 900 is a minimum read while the frame width is already 100%, not a width
     left over from the previous pass. */
  expect(fitFrameBox(80, 900, 100, 300)).toEqual({ height: "100%", width: "900px" });
  expect(fitFrameBox(100, 301, 100, 300)).toEqual({ height: "100%", width: "100%" });
  expect(fitFrameBox(100, 300, 100, 300)).toEqual({ height: "100%", width: "100%" });
  /* hostWidth here is the visual pane, clientWidth times zoom. */
  expect(fitFrameBox(1000, 800, 200, 800)).toEqual({ height: "1000px", width: "100%" });
  expect(fitFrameBox(1000, 1000, 200, 800)).toEqual({ height: "1000px", width: "1000px" });
  /* Zoom 1.6: a fitting visual width comes back as the CSS pane. A width
     that carried the zoom twice comes back as the letter's CSS width. */
  expect(fitCssWidth(640, 400, 640, 400, 1.6)).toBe(400);
  expect(fitCssWidth(1920, 0, 0, 1200, 1.6)).toBe(1200);
  expect(fitCssWidth(3072, 0, 0, 1200, 1.6)).toBeCloseTo(1200);
  /* A wide frame is left-aligned. The host scroll starts at half the extra. */
  expect(centerScrollLeft(1200, 400)).toBe(400);
  expect(centerScrollLeft(800, 800)).toBeNull();
  expect(centerScrollLeft(401, 400)).toBeNull();
  expect(centerScrollLeft(0, 400)).toBeNull();
  expect(centerScrollLeft(800, 0)).toBeNull();
});

const SERVED =
  "<!DOCTYPE html><html><head><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src pav-cid: data:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:\"><meta http-equiv=\"Content-Security-Policy\" content=\"script-src 'none'\"></head><body><p id='secret'>Hello</p><script>alert(1)</script></body></html>";

function laid(rect, extra = {}) {
  return {
    rect,
    marginBottom: extra.marginBottom || 0,
    scrollHeight: extra.scrollHeight ?? rect.bottom - rect.top,
    clientHeight: extra.clientHeight ?? rect.bottom - rect.top,
    scrollWidth: extra.scrollWidth ?? rect.right - rect.left,
    clientWidth: extra.clientWidth ?? rect.right - rect.left,
    offsetHeight: extra.offsetHeight,
    offsetWidth: extra.offsetWidth,
    getBoundingClientRect() {
      return this.rect;
    },
  };
}

function extentDoc(root, body, nodes) {
  body.getElementsByTagName = () => nodes;
  return {
    documentElement: root,
    body,
    defaultView: {
      scrollX: 0,
      scrollY: 0,
      getComputedStyle(el) {
        return { marginBottom: String(el.marginBottom || 0) };
      },
    },
  };
}

test("the content box is the element edge when the frame scroll height is the viewport", () => {
  const root = laid({ top: 0, left: 0, bottom: 400, right: 300 }, {
    scrollHeight: 400,
    clientHeight: 400,
    scrollWidth: 300,
    clientWidth: 300,
    offsetHeight: 400,
    offsetWidth: 300,
  });
  const body = laid({ top: 0, left: 0, bottom: 400, right: 300 }, {
    scrollHeight: 400,
    clientHeight: 400,
    scrollWidth: 300,
    clientWidth: 300,
    offsetHeight: 400,
    offsetWidth: 300,
  });
  const tall = laid({ top: 0, left: 0, bottom: 2400, right: 280 }, {
    scrollHeight: 2400,
    clientHeight: 400,
    scrollWidth: 280,
    clientWidth: 280,
  });
  expect(fitContentExtent(extentDoc(root, body, [tall]))).toEqual({ h: 2400, w: 300 });
  const wide = laid({ top: 0, left: 0, bottom: 80, right: 1800 }, {
    scrollHeight: 80,
    clientHeight: 80,
    scrollWidth: 1800,
    clientWidth: 300,
  });
  const shortRoot = laid({ top: 0, left: 0, bottom: 100, right: 300 }, {
    scrollHeight: 100,
    clientHeight: 100,
    scrollWidth: 300,
    clientWidth: 300,
    offsetHeight: 100,
    offsetWidth: 300,
  });
  expect(fitContentExtent(extentDoc(shortRoot, shortRoot, [wide]))).toEqual({ h: 100, w: 1800 });
  const nested = laid({ top: 40, left: 0, bottom: 140, right: 200 }, {
    scrollHeight: 900,
    clientHeight: 100,
  });
  expect(fitContentExtent(extentDoc(shortRoot, shortRoot, [nested])).h).toBe(940);
  const margined = laid({ top: 0, left: 0, bottom: 500, right: 200 }, {
    marginBottom: 16,
    scrollHeight: 500,
    clientHeight: 400,
  });
  expect(fitContentExtent(extentDoc(shortRoot, shortRoot, [margined]))).toEqual({ h: 516, w: 300 });
  expect(fitContentExtent(null)).toEqual({ h: 0, w: 0 });
  expect(fitContentExtent({})).toEqual({ h: 0, w: 0 });
});

test("the fit script rewrites every CSP meta and leaves sender script without the nonce", () => {
  const nonce = "ab".repeat(16);
  const fitted = htmlPaneInjectFit(SERVED, nonce);
  expect(fitted).toContain("overflow:hidden");
  expect(fitted).toContain(`script-src 'nonce-${nonce}'`);
  expect(fitted).not.toContain("script-src 'none'");
  expect(fitted).toContain(`<script nonce="${nonce}" data-pav-fit-script="1">`);
  expect(fitted).toContain(fitContentExtent.toString());
  expect(fitted).toContain("extent(document)");
  expect(fitted).toContain("requestAnimationFrame");
  expect(fitted).toContain('kind:"again"');
  expect(fitted).toContain('kind:"again",live:1');
  expect(fitted).toContain('setProperty("overflow","visible","important")');
  expect(fitted).toContain('kind==="seal"');
  expect(fitted).toContain('setProperty("overflow","hidden","important")');
  expect(fitted).toContain('setProperty("scrollbar-width","none","important")');
  expect(fitted).toContain("::-webkit-scrollbar");
  expect(fitted).toContain("pav-fit-seal");
  expect(fitted).toContain("clearSeal()");
  expect(fitted).not.toContain('addEventListener("resize"');
  const clickAt = fitted.indexOf('addEventListener("click"');
  const preventAt = fitted.indexOf("event.preventDefault()", clickAt);
  const lookupAt = fitted.indexOf("getElementById", clickAt);
  expect(preventAt).toBeGreaterThan(clickAt);
  expect(lookupAt).toBeGreaterThan(preventAt);
  const scriptAt = fitted.indexOf('data-pav-fit-script="1">');
  const script = fitted.slice(scriptAt + 'data-pav-fit-script="1">'.length, fitted.indexOf("</script>", scriptAt));
  expect(() => new Function(script)).not.toThrow();
  expect(fitted).toContain("<script>alert(1)</script>");
  expect(fitted).not.toContain("eval");
  expect(htmlPaneInjectFit(fitted, nonce)).toBe(fitted);
  expect(htmlPaneInjectFit(SERVED, "not-a-nonce")).not.toContain("data-pav-fit-script");
  expect(htmlPaneInjectFit(SERVED, "'nonce-x")).not.toContain("script-src 'nonce-");
  const poisoned = SERVED.replace("</body>", "<i data-pav-fit-script=\"1\"></i></body>");
  expect(htmlPaneInjectFit(poisoned, nonce)).not.toContain(`nonce="${nonce}"`);
});

function fitMessage(frame, data, origin = "null") {
  window.dispatchEvent(new MessageEvent("message", {
    data,
    origin,
    source: frame.contentWindow,
  }));
}

test("a fitted frame sizes from a null-origin fit message and a stale width does not stick", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  let top = 0;
  Object.defineProperty(el, "scrollTop", {
    configurable: true,
    get: () => top,
    set: (value) => {
      top = value;
    },
  });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const fetchMock = vi.fn(async () => ({ ok: true, text: async () => SERVED }));
  vi.stubGlobal("fetch", fetchMock);
  const layoutCalls = [];
  const bars = await import("./scrollbar.js");
  const layoutSpy = vi.spyOn(bars, "relayoutScrollbars").mockImplementation((match) => {
    layoutCalls.push(match);
  });
  let zoomed = false;
  const onZoom = (event) => {
    if (event.type === "pav-zoom-wheel" && event.detail && event.detail.deltaY === -120) {
      zoomed = true;
    }
  };
  el.addEventListener("pav-zoom-wheel", onZoom);
  try {
    pane.openUrl("pav-html://mail/4");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    Object.defineProperty(frame, "clientWidth", {
      configurable: true,
      get: () => (frame.style.width === "900px" ? 900 : 300),
    });
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(frame.style.height).toBe("1px");
    expect(frame.classList.contains("is-measuring")).toBe(true);
    expect(frame.style.visibility).toBe("hidden");
    expect(frame.style.position).toBe("absolute");
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/4\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    expect(fetchMock).not.toHaveBeenCalled();
    expect(el.querySelector("#secret")).toBeNull();
    fitMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 }, "https://evil.test");
    expect(frame.style.height).toBe("1px");
    fitMessage(frame, { pav: "fit", kind: "size", h: "800", w: 300, n: 1 });
    expect(frame.style.height).toBe("1px");
    const sealed = [];
    frame.contentWindow.postMessage = (data, target) => {
      sealed.push({ data, target });
    };
    fitMessage(frame, { pav: "fit", kind: "size", h: 80, w: 900, n: 1, code: "alert(1)" });
    expect(frame.style.width).toBe("900px");
    expect(frame.style.height).toBe("100%");
    expect(frame.getAttribute("scrolling")).toBe("no");
    expect(frame.classList.contains("is-measuring")).toBe(false);
    expect(frame.style.visibility).toBe("");
    expect(sealed).toEqual([{ data: { pav: "fit", kind: "seal" }, target: "*" }]);
    expect(el.querySelector("script")).toBeNull();
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
    /* A report taken after the frame has grown is the pane, so it is ignored.
       Asking again from that width never settles. */
    const posted = [];
    frame.contentWindow.postMessage = (data) => {
      posted.push(data);
    };
    fitMessage(frame, { pav: "fit", kind: "size", h: 260, w: 5000, n: 1 });
    expect(frame.style.height).toBe("100%");
    expect(frame.style.width).toBe("900px");
    expect(posted).toEqual([]);
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
    frame.style.height = "1px";
    frame.style.width = "100%";
    fitMessage(frame, { pav: "fit", kind: "size", h: 80, w: 300, n: 1 });
    expect(frame.style.width).toBe("100%");
    expect(frame.style.height).toBe("100%");
    fitMessage(frame, { pav: "fit", kind: "wheel", x: 0, y: 40, mode: 0, ctrl: 0 });
    expect(top).toBe(40);
    fitMessage(frame, { pav: "fit", kind: "anchor", top: 240 });
    expect(top).toBe(240);
    fitMessage(frame, { pav: "fit", kind: "wheel", x: 0, y: -120, mode: 0, ctrl: 1 });
    expect(zoomed).toBe(true);
    expect(top).toBe(240);
    fitMessage(frame, { pav: "fit", kind: "run", source: "alert(1)" });
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(layoutCalls.length).toBeGreaterThan(0);
    pane.show("<p>fixture</p>");
    const shown = el.querySelector("iframe.html-pane");
    expect(shown.getAttribute("sandbox")).toBe("");
    expect(shown.getAttribute("srcdoc")).toContain("fixture");
    expect(shown.getAttribute("srcdoc")).not.toContain("script-src");
    expect(shown.getAttribute("srcdoc")).not.toContain("allow-scripts");
  } finally {
    layoutSpy.mockRestore();
    el.removeEventListener("pav-zoom-wheel", onZoom);
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("mail detail zoom does not widen a message that already fits", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 200 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 400 });
  el.style.zoom = "2";
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  const bars = await import("./scrollbar.js");
  const layoutSpy = vi.spyOn(bars, "relayoutScrollbars").mockImplementation(() => {});
  try {
    pane.openUrl("pav-html://mail/4");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    /* Zoom 2 makes a fitting document report twice the CSS pane. That visual
       width is the pane the user sees, so the frame stays at the host width.
       The height is already CSS pixels. */
    fitMessage(frame, { pav: "fit", kind: "size", h: 1000, w: 800, n: 1 });
    expect(frame.style.width).toBe("100%");
    expect(frame.style.height).toBe("1000px");
    frame.style.height = "1px";
    frame.style.width = "100%";
    /* Wider than the visual pane. The frame grows to that edge in CSS pixels. */
    fitMessage(frame, { pav: "fit", kind: "size", h: 200, w: 1000, n: 1 });
    expect(frame.style.width).toBe("500px");
    expect(frame.style.height).toBe("100%");
  } finally {
    layoutSpy.mockRestore();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("switching messages mounts a new frame and a late load cannot restore the previous one", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const docs = {
    "pav-html://mail/1": SERVED.replace("id='secret'", "id='one'"),
    "pav-html://mail/2": SERVED.replace("id='secret'", "id='two'"),
  };
  let releaseFirst;
  const firstGate = new Promise((resolve) => {
    releaseFirst = resolve;
  });
  const fetchMock = vi.fn((url) => {
    const body = docs[url];
    if (url === "pav-html://mail/1") {
      return firstGate.then(() => ({ ok: true, text: async () => body }));
    }
    return Promise.resolve({ ok: true, text: async () => body });
  });
  vi.stubGlobal("fetch", fetchMock);
  try {
    pane.openUrl("pav-html://mail/1");
    pane.openUrl("pav-html://mail/2");
    await Promise.resolve();
    await Promise.resolve();
    releaseFirst();
    await Promise.resolve();
    await Promise.resolve();
    await Promise.resolve();
    const frames = el.querySelectorAll("iframe.html-pane");
    expect(frames.length).toBe(1);
    const frame = frames[0];
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/2\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    frame.dispatchEvent(new Event("load"));
    frame.dispatchEvent(new Event("load"));
    const current = el.querySelector("iframe.html-pane");
    expect(current.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/2\?s=[0-9a-f]{32}$/);
    expect(current.getAttribute("srcdoc")).toBeNull();
    expect(current.getAttribute("sandbox")).toBe("allow-scripts");
    expect(fetchMock).not.toHaveBeenCalled();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a failed pav-html read leaves the original frame and says so", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => {
    throw new Error("blocked");
  }));
  try {
    pane.openUrl("pav-html://mail/11");
    await Promise.resolve();
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(frame.getAttribute("src")).toMatch(/pav-html:\/\/mail\/11\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a letter past the fit limit is measured from src and does not copy the body", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const text = vi.fn(async () => "should-not-read");
  vi.stubGlobal("fetch", vi.fn(async () => ({
    ok: true,
    headers: { get: () => String(1024 * 1024 + 1) },
    body: { cancel: () => Promise.resolve() },
    text,
  })));
  try {
    pane.openUrl("pav-html://mail/13");
    await Promise.resolve();
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/13\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    expect(text).not.toHaveBeenCalled();
    fitMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 });
    expect(frame.style.height).toBe("800px");
    const host = frame.parentElement;
    host.scrollTop = 80;
    fitMessage(frame, { pav: "fit", kind: "anchor", top: 24 });
    expect(host.scrollTop).toBe(24);
    frame.dispatchEvent(new Event("load"));
    expect(el.querySelector("iframe.html-pane")).toBe(frame);
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/13\?s=[0-9a-f]{32}$/);
    let zoomed = false;
    el.addEventListener("pav-zoom-wheel", () => {
      zoomed = true;
    });
    fitMessage(frame, { pav: "fit", kind: "wheel", x: 0, y: -40, mode: 0, ctrl: 1 });
    expect(zoomed).toBe(true);
    pane.repaintZoom();
    const hidden = [...el.querySelectorAll("iframe.html-pane")].find((node) => node !== frame);
    expect(hidden).toBeTruthy();
    expect(hidden.getAttribute("src")).toBe(frame.getAttribute("src"));
    expect(hidden.getAttribute("srcdoc")).toBeNull();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a fitted frame that never reports a size keeps one navigation script", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  const fetchMock = vi.fn(async () => ({ ok: true, text: async () => SERVED }));
  vi.stubGlobal("fetch", fetchMock);
  try {
    pane.openUrl("pav-html://mail/8");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    await vi.advanceTimersByTimeAsync(12000);
    const fallen = el.querySelector("iframe.html-pane");
    expect(fallen.getAttribute("sandbox")).toBe("allow-scripts");
    expect(fallen.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(fallen.getAttribute("src")).toMatch(/pav-html:\/\/mail\/8\?s=[0-9a-f]{32}$/);
    expect(fallen.getAttribute("srcdoc")).toBeNull();
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
  } finally {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a report of the shortened frame is refused and asked once more", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/9");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    const posted = [];
    frame.contentWindow.postMessage = (data, target) => {
      posted.push({ data, target });
    };
    fitMessage(frame, { pav: "fit", kind: "size", h: 1, w: 300, n: 1 });
    expect(frame.style.height).toBe("100%");
    expect(frame.getAttribute("scrolling")).toBe("auto");
    expect(frame.classList.contains("is-measuring")).toBe(true);
    expect(frame.style.visibility).toBe("hidden");
    expect(posted.filter((item) => item.data.kind === "seal")).toEqual([]);
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
    await vi.advanceTimersByTimeAsync(80);
    expect(frame.style.height).toBe("1px");
    expect(frame.style.width).toBe("100%");
    expect(frame.classList.contains("is-measuring")).toBe(true);
    expect(posted.at(-1).data).toMatchObject({ pav: "fit", kind: "measure" });
    expect(posted.at(-1).target).toBe("*");
    fitMessage(frame, { pav: "fit", kind: "size", h: 1, w: 420, n: posted.at(-1).data.n });
    expect(frame.style.height).toBe("100%");
    expect(frame.style.width).toBe("420px");
    expect(frame.classList.contains("is-measuring")).toBe(false);
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
    posted.length = 0;
    await vi.advanceTimersByTimeAsync(200);
    expect(posted).toEqual([]);
  } finally {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a refused read keeps the wait, and no later size shows the original frame", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/12");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    fitMessage(frame, { pav: "fit", kind: "size", h: 1, w: 300, n: 1 });
    expect(frame.classList.contains("is-measuring")).toBe(true);
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loading message");
    await vi.advanceTimersByTimeAsync(12000);
    const fallen = el.querySelector("iframe.html-pane");
    expect(fallen.getAttribute("sandbox")).toBe("allow-scripts");
    expect(fallen.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(fallen.getAttribute("src")).toMatch(/pav-html:\/\/mail\/12\?s=[0-9a-f]{32}$/);
    expect(fallen.getAttribute("srcdoc")).toBeNull();
  } finally {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("prepare shows the loading panel and openUrl leaves that fade in place", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.prepare();
    const first = el.querySelector(".mail-reader-load");
    expect(first).not.toBeNull();
    expect(first.textContent).toBe("Loading message");
    pane.openUrl("pav-html://mail/14");
    expect(el.querySelector(".mail-reader-load")).toBe(first);
    expect(first.textContent).toBe("Loading message");
    await Promise.resolve();
    await Promise.resolve();
    expect(el.querySelector("iframe.html-pane")).not.toBeNull();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("prepare keeps the loading panel on the visible host and a later fit resize does not throw", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 180 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 320 });
  let left = 40;
  let top = 12;
  Object.defineProperty(el, "scrollLeft", {
    configurable: true,
    get: () => left,
    set: (value) => {
      left = value;
    },
  });
  Object.defineProperty(el, "scrollTop", {
    configurable: true,
    get: () => top,
    set: (value) => {
      top = value;
    },
  });
  document.body.append(el);
  const observers = [];
  const Original = globalThis.ResizeObserver;
  globalThis.ResizeObserver = class {
    constructor(fn) {
      this.fn = fn;
      observers.push(this);
    }
    observe() {}
    disconnect() {}
  };
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/15");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    fitMessage(frame, { pav: "fit", kind: "size", h: 400, w: 320, n: 1 });
    pane.prepare();
    const cover = el.querySelector(".mail-reader-load");
    expect(cover.style.left).toBe("40px");
    expect(cover.style.top).toBe("12px");
    expect(cover.style.width).toBe("320px");
    expect(cover.style.height).toBe("180px");
    frame.remove();
    expect(() => {
      for (const observer of observers) {
        observer.fn();
      }
    }).not.toThrow();
  } finally {
    globalThis.ResizeObserver = Original;
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("the loading panel fades in an eighth of a second", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../../public/styles/theme.css"), "utf8");
  expect(css).toMatch(/\.pav-root \.mail-reader-load \{[^}]*transition:\s*opacity 0\.125s linear;/);
  expect(css).toMatch(/\.pav-root \.mail-reader-load\.is-on \{\s*opacity:\s*1;/);
  expect(css).toMatch(/@media \(prefers-reduced-motion: reduce\) \{\s*\.pav-root \.mail-reader-load \{\s*transition:\s*none;/);
});

test("a picture measures a hidden copy and the frame on screen keeps its height", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const posted = [];
  const origAppend = el.append.bind(el);
  el.append = (node) => {
    const result = origAppend(node);
    if (node && node.tagName === "IFRAME" && node.contentWindow) {
      node.contentWindow.postMessage = (data, target) => {
        posted.push({ node, data, target });
      };
    }
    return result;
  };
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/10");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    fitMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 });
    expect(frame.style.height).toBe("800px");
    posted.length = 0;
    fitMessage(frame, { pav: "fit", kind: "again" });
    expect(frame.style.height).toBe("800px");
    await vi.advanceTimersByTimeAsync(80);
    const hidden = [...el.querySelectorAll("iframe.html-pane")].find((node) => node !== frame);
    expect(hidden).toBeTruthy();
    expect(hidden.classList.contains("is-measuring")).toBe(true);
    expect(hidden.style.visibility).toBe("hidden");
    expect(hidden.style.position).toBe("absolute");
    expect(hidden.style.height).toBe("1px");
    expect(hidden.style.width).toBe("100%");
    expect(frame.style.height).toBe("800px");
    expect(frame.classList.contains("is-measuring")).toBe(false);
    const measure = posted.at(-1);
    expect(measure.node).toBe(hidden);
    expect(measure.data).toMatchObject({ pav: "fit", kind: "measure" });
    expect(measure.target).toBe("*");
    fitMessage(hidden, { pav: "fit", kind: "size", h: 900, w: 300, n: measure.data.n });
    expect(frame.style.height).toBe("900px");
    expect(el.querySelectorAll("iframe.html-pane").length).toBe(1);
    expect(posted.at(-1)).toMatchObject({
      node: frame,
      data: { pav: "fit", kind: "seal" },
      target: "*",
    });
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
  } finally {
    el.append = origAppend;
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a checkbox change remasures the frame on screen", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/10");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    fitMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 });
    expect(frame.style.height).toBe("800px");
    fitMessage(frame, { pav: "fit", kind: "again", live: 1 });
    await vi.advanceTimersByTimeAsync(80);
    expect(el.querySelectorAll("iframe.html-pane").length).toBe(1);
    expect(frame.style.visibility).not.toBe("hidden");
    expect(frame.classList.contains("is-measuring")).toBe(false);
    fitMessage(frame, { pav: "fit", kind: "size", h: 920, w: 300, n: 2 });
    expect(frame.style.height).toBe("920px");
  } finally {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a zoom repaint shows a new frame and leaves the old one up until the size arrives", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  let top = 40;
  Object.defineProperty(el, "scrollTop", {
    configurable: true,
    get: () => top,
    set: (value) => {
      top = value;
    },
  });
  document.body.append(el);
  const posted = [];
  const origAppend = el.append.bind(el);
  el.append = (node) => {
    const result = origAppend(node);
    if (node && node.tagName === "IFRAME" && node.contentWindow) {
      node.contentWindow.postMessage = (data, target) => {
        posted.push({ node, data, target });
      };
    }
    return result;
  };
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/11");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    fitMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 });
    expect(frame.style.height).toBe("800px");
    posted.length = 0;
    pane.repaintZoom();
    const hidden = [...el.querySelectorAll("iframe.html-pane")].find((node) => node !== frame);
    expect(hidden).toBeTruthy();
    expect(hidden.classList.contains("is-measuring")).toBe(true);
    expect(frame.isConnected).toBe(true);
    expect(frame.style.height).toBe("800px");
    const measure = posted.at(-1);
    expect(measure.node).toBe(hidden);
    expect(measure.data).toMatchObject({ pav: "fit", kind: "measure" });
    fitMessage(hidden, { pav: "fit", kind: "size", h: 860, w: 300, n: measure.data.n });
    expect(frame.isConnected).toBe(false);
    expect(hidden.isConnected).toBe(true);
    expect(hidden.classList.contains("is-measuring")).toBe(false);
    expect(hidden.style.visibility).toBe("");
    expect(hidden.style.height).toBe("860px");
    expect(top).toBe(40);
    expect(posted.at(-1)).toMatchObject({
      node: hidden,
      data: { pav: "fit", kind: "seal" },
      target: "*",
    });
    expect(el.querySelectorAll("iframe.html-pane")).toHaveLength(1);
  } finally {
    el.append = origAppend;
    vi.useRealTimers();
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("switching messages keeps the one on screen until the next height arrives", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  let top = 12;
  Object.defineProperty(el, "scrollTop", {
    configurable: true,
    get: () => top,
    set: (value) => {
      top = value;
    },
  });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const docs = {
    "pav-html://mail/a": SERVED.replace("id='secret'", "id='one'"),
    "pav-html://mail/b": SERVED.replace("id='secret'", "id='two'"),
  };
  let releaseNext;
  const gate = new Promise((resolve) => {
    releaseNext = resolve;
  });
  vi.stubGlobal("fetch", vi.fn((url) => {
    const body = docs[url];
    if (url === "pav-html://mail/b") {
      return gate.then(() => ({ ok: true, text: async () => body }));
    }
    return Promise.resolve({ ok: true, text: async () => body });
  }));
  try {
    pane.openUrl("pav-html://mail/a");
    await Promise.resolve();
    await Promise.resolve();
    const first = el.querySelector("iframe.html-pane");
    fitMessage(first, { pav: "fit", kind: "size", h: 400, w: 300, n: 1 });
    expect(first.style.height).toBe("400px");
    expect(first.classList.contains("is-measuring")).toBe(false);
    pane.openUrl("pav-html://mail/b");
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loading message");
    const frames = [...el.querySelectorAll("iframe.html-pane")];
    expect(frames.length).toBe(2);
    expect(frames[0]).toBe(first);
    expect(first.isConnected).toBe(true);
    expect(first.style.height).toBe("400px");
    expect(first.classList.contains("is-measuring")).toBe(false);
    expect(first.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/a\?s=[0-9a-f]{32}$/);
    const next = frames[1];
    expect(next.classList.contains("is-measuring")).toBe(true);
    expect(next.style.visibility).toBe("hidden");
    expect(next.style.position).toBe("absolute");
    expect(next.style.height).toBe("1px");
    expect(next.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/b\?s=[0-9a-f]{32}$/);
    expect(next.getAttribute("srcdoc")).toBeNull();
    fitMessage(first, { pav: "fit", kind: "size", h: 50, w: 300, n: 1 });
    expect(first.style.height).toBe("400px");
    expect(next.style.height).toBe("1px");
    fitMessage(next, { pav: "fit", kind: "size", h: 400, w: 300, n: 1 });
    const left = [...el.querySelectorAll("iframe.html-pane")];
    expect(left).toEqual([next]);
    expect(next.style.height).toBe("400px");
    expect(next.classList.contains("is-measuring")).toBe(false);
    expect(next.style.visibility).toBe("");
    expect(top).toBe(0);
    expect(el.querySelector(".mail-reader-fit-log")).toBeNull();
    const loaded = el.querySelector(".mail-reader-load");
    expect(loaded).not.toBeNull();
    expect(loaded.textContent).toBe("Loaded message");
    docs["pav-html://mail/c"] = SERVED.replace("id='secret'", "id='three'");
    pane.openUrl("pav-html://mail/c");
    const loading = el.querySelector(".mail-reader-load");
    expect(loading).not.toBeNull();
    expect(loading.textContent).toBe("Loading message");
    await new Promise((resolve) => setTimeout(resolve, 0));
    await new Promise((resolve) => setTimeout(resolve, 0));
    const stayed = el.querySelector(".mail-reader-load");
    expect(stayed).not.toBeNull();
    expect(stayed.textContent).toBe("Loading message");
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("every mail letter loads src and does not fetch the document", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const fetchMock = vi.fn(async () => ({ ok: true, text: async () => SERVED }));
  vi.stubGlobal("fetch", fetchMock);
  try {
    pane.openUrl("pav-html://mail/16", { htmlBytes: 1024 });
    await Promise.resolve();
    expect(fetchMock).not.toHaveBeenCalled();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame).not.toBeNull();
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/16\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});
