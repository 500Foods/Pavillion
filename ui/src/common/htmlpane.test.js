/**
 * @vitest-environment jsdom
 */
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test, vi } from "vitest";
import { centerScrollLeft, createHtmlPane, fitContentExtent, fitCssWidth, fitFrameBox, htmlPaneAfterLoad, htmlPaneInjectFit, htmlPaneSrcdoc, mailViewMessage, setMailViewScales } from "./htmlpane.js";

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
  expect(frame).toBe("frame-src 'self' pav-link: pav-html: pav-compose:");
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

test("an open overflow reads the document box and does not walk every descendant", () => {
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
  let walked = 0;
  body.getElementsByTagName = () => {
    walked += 1;
    return [tall];
  };
  const doc = {
    documentElement: root,
    body,
    defaultView: {
      scrollX: 0,
      scrollY: 0,
      getComputedStyle(el) {
        return { marginBottom: String(el.marginBottom || 0), overflow: "visible", overflowY: "visible" };
      },
    },
  };
  expect(fitContentExtent(doc)).toEqual({ h: 400, w: 300 });
  expect(walked).toBe(0);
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
  expect(fitted).toContain("leftAlign()");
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

function viewMessage(frame, data, origin = "null") {
  window.dispatchEvent(new MessageEvent("message", {
    data,
    origin,
    source: frame.contentWindow,
  }));
}

test("the view post carries zoom, shell, scrollbars, theme, and arrow markup", () => {
  setMailViewScales({ zoom: 0.6, shell: 1.2, scrollbars: 1.5 });
  const view = mailViewMessage();
  expect(view).toMatchObject({
    pav: "view",
    kind: "view",
    zoom: 0.6,
    shell: 1.2,
    scrollbars: 1.5,
  });
  expect(view.up).toContain("<svg");
  expect(view.down).toContain("<svg");
  expect(view.left).toContain("<svg");
  expect(view.right).toContain("<svg");
  expect(view.track.length).toBeGreaterThan(0);
  expect(view.fg).toBe("#ffffff");
  expect(view.bg).toBe("#000000");
  setMailViewScales({ zoom: 1, shell: 1, scrollbars: 1 });
});

test("a mail frame fills the host and waits for ready", async () => {
  const el = document.createElement("div");
  Object.defineProperty(el, "clientHeight", { configurable: true, get: () => 100 });
  Object.defineProperty(el, "clientWidth", { configurable: true, get: () => 300 });
  document.body.append(el);
  const pane = createHtmlPane(el);
  const fetchMock = vi.fn(async () => ({ ok: true, text: async () => SERVED }));
  vi.stubGlobal("fetch", fetchMock);
  let zoomed = false;
  const onZoom = (event) => {
    if (event.type === "pav-zoom-wheel" && event.detail && event.detail.deltaY === -1) {
      zoomed = true;
    }
  };
  el.addEventListener("pav-zoom-wheel", onZoom);
  try {
    pane.openUrl("pav-html://mail/4");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(frame.style.height).toBe("100%");
    expect(frame.style.width).toBe("100%");
    expect(frame.style.transform).toBe("scale(1)");
    expect(frame.style.transformOrigin).toBe("left top");
    expect(frame.classList.contains("is-measuring")).toBe(false);
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/4\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    expect(fetchMock).not.toHaveBeenCalled();
    expect(el.querySelector("#secret")).toBeNull();
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loading message");
    viewMessage(frame, { pav: "view", kind: "ready" }, "https://evil.test");
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loading message");
    const posted = [];
    frame.contentWindow.postMessage = (data, target) => {
      posted.push({ data, target });
    };
    viewMessage(frame, { pav: "view", kind: "ready", code: "alert(1)" });
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loaded message");
    expect(posted.at(-1).target).toBe("*");
    expect(posted.at(-1).data).toMatchObject({ pav: "view", kind: "view" });
    viewMessage(frame, { pav: "view", kind: "zoom", steps: -1 });
    expect(zoomed).toBe(true);
    viewMessage(frame, { pav: "fit", kind: "size", h: 800, w: 300, n: 1 });
    expect(frame.style.height).toBe("100%");
    pane.show("<p>fixture</p>");
    const shown = el.querySelector("iframe.html-pane");
    expect(shown.getAttribute("sandbox")).toBe("");
    expect(shown.getAttribute("srcdoc")).toContain("fixture");
    expect(shown.getAttribute("srcdoc")).not.toContain("script-src");
  } finally {
    el.removeEventListener("pav-zoom-wheel", onZoom);
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("switching messages mounts a new frame and a late load cannot restore the previous one", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/1");
    pane.openUrl("pav-html://mail/2");
    await Promise.resolve();
    await Promise.resolve();
    await new Promise((resolve) => setTimeout(resolve, 0));
    const frames = [...el.querySelectorAll("iframe.html-pane")];
    expect(frames.length).toBe(2);
    const frame = frames.find((node) => (node.getAttribute("src") || "").startsWith("pav-html://mail/2"));
    expect(frame).toBeTruthy();
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/2\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    viewMessage(frame, { pav: "view", kind: "ready" });
    expect(el.querySelectorAll("iframe.html-pane").length).toBe(1);
    expect(frame.style.visibility).not.toBe("hidden");
    frame.dispatchEvent(new Event("load"));
    frame.dispatchEvent(new Event("load"));
    const current = [...el.querySelectorAll("iframe.html-pane")].find((node) =>
      (node.getAttribute("src") || "").startsWith("pav-html://mail/2"),
    );
    expect(current).toBeTruthy();
    expect(current.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/2\?s=[0-9a-f]{32}$/);
    expect(current.getAttribute("srcdoc")).toBeNull();
    expect(current.getAttribute("sandbox")).toBe("allow-scripts");
    expect([...el.querySelectorAll("iframe.html-pane")].some((node) =>
      (node.getAttribute("src") || "").startsWith("pav-html://mail/1"),
    )).toBe(false);
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a mail letter stays on src and does not fetch the document", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  const fetchMock = vi.fn(async () => {
    throw new Error("blocked");
  });
  vi.stubGlobal("fetch", fetchMock);
  try {
    pane.openUrl("pav-html://mail/11");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    expect(frame.getAttribute("sandbox")).toBe("allow-scripts");
    expect(frame.getAttribute("sandbox")).not.toContain("allow-same-origin");
    expect(frame.getAttribute("src")).toMatch(/pav-html:\/\/mail\/11\?s=[0-9a-f]{32}$/);
    expect(frame.getAttribute("srcdoc")).toBeNull();
    expect(fetchMock).not.toHaveBeenCalled();
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a mail frame load after ready does not post the view again", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/18");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    const posted = [];
    frame.contentWindow.postMessage = (data) => {
      posted.push(data);
    };
    viewMessage(frame, { pav: "view", kind: "ready" });
    expect(posted).toHaveLength(1);
    expect(posted[0]).toMatchObject({ pav: "view", kind: "view" });
    frame.dispatchEvent(new Event("load"));
    expect(posted).toHaveLength(1);
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a zoom post does not load the letter again", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/13");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    const src = frame.getAttribute("src");
    viewMessage(frame, { pav: "view", kind: "ready" });
    const posted = [];
    frame.contentWindow.postMessage = (data) => {
      posted.push(data);
    };
    setMailViewScales({ zoom: 0.6, shell: 1.2, scrollbars: 1 });
    pane.repaintZoom();
    const scale = 0.6 * 1.2;
    expect(el.querySelectorAll("iframe.html-pane")).toHaveLength(1);
    expect(frame.getAttribute("src")).toBe(src);
    expect(posted.at(-1)).toMatchObject({ pav: "view", kind: "view", zoom: 0.6, shell: 1.2 });
    expect(frame.style.transform).toBe(`scale(${scale})`);
    expect(frame.style.transformOrigin).toBe("left top");
    expect(Number.parseFloat(frame.style.width)).toBeCloseTo(100 / scale, 3);
    expect(Number.parseFloat(frame.style.height)).toBeCloseTo(100 / scale, 3);
  } finally {
    setMailViewScales({ zoom: 1, shell: 1, scrollbars: 1 });
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("a frame that never posts ready still shows the letter", async () => {
  vi.useFakeTimers();
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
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
    expect(fallen.style.height).toBe("100%");
    expect(fallen.style.pointerEvents).not.toBe("none");
    expect(fallen.classList.contains("is-measuring")).toBe(false);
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

test("prepare keeps the loading panel on the visible host", async () => {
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
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/15");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    viewMessage(frame, { pav: "view", kind: "ready" });
    pane.prepare();
    const cover = el.querySelector(".mail-reader-load");
    expect(cover.style.left).toBe("40px");
    expect(cover.style.top).toBe("12px");
    expect(cover.style.width).toBe("320px");
    expect(cover.style.height).toBe("180px");
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("the loading panel fades in 0.15s ease-in-out", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../../public/styles/theme.css"), "utf8");
  expect(css).toMatch(/\.pav-root \.mail-reader-load \{[^}]*transition:\s*opacity 0\.15s ease-in-out;/);
  expect(css).toMatch(/\.pav-root \.mail-reader-load\.is-on \{\s*opacity:\s*1;/);
  expect(css).toMatch(/@media \(prefers-reduced-motion: reduce\) \{\s*\.pav-root \.mail-reader-load \{\s*transition:\s*none;/);
  expect(css).toMatch(/\.pav-root \.mail-reader-frame-host \{[^}]*overflow:\s*hidden;/);
});

test("switching messages keeps the one on screen until the next letter is ready", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/a");
    await Promise.resolve();
    await Promise.resolve();
    const first = el.querySelector("iframe.html-pane");
    viewMessage(first, { pav: "view", kind: "ready" });
    expect(first.style.height).toBe("100%");
    pane.openUrl("pav-html://mail/b");
    expect(el.querySelector(".mail-reader-load").textContent).toBe("Loading message");
    await Promise.resolve();
    await Promise.resolve();
    await new Promise((resolve) => setTimeout(resolve, 0));
    const frames = [...el.querySelectorAll("iframe.html-pane")];
    expect(frames.length).toBe(2);
    expect(frames[0].getAttribute("src")).toMatch(/^pav-html:\/\/mail\/a\?s=[0-9a-f]{32}$/);
    const next = frames.find((node) => (node.getAttribute("src") || "").startsWith("pav-html://mail/b"));
    expect(next).toBeTruthy();
    expect(next.style.visibility).toBe("hidden");
    viewMessage(next, { pav: "view", kind: "ready" });
    const shown = [...el.querySelectorAll("iframe.html-pane")];
    expect(shown.length).toBe(1);
    expect(shown[0].getAttribute("src")).toMatch(/^pav-html:\/\/mail\/b\?s=[0-9a-f]{32}$/);
    expect(shown[0].style.pointerEvents).not.toBe("none");
    expect(shown[0].style.visibility).not.toBe("hidden");
    expect(shown[0].classList.contains("is-measuring")).toBe(false);
    const loaded = el.querySelector(".mail-reader-load");
    expect(loaded).not.toBeNull();
    expect(loaded.textContent).toBe("Loaded message");
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("print uses the viewing pav-html url with print=1", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const pane = createHtmlPane(el);
  vi.stubGlobal("fetch", vi.fn(async () => ({ ok: true, text: async () => SERVED })));
  try {
    pane.openUrl("pav-html://mail/17");
    await Promise.resolve();
    await Promise.resolve();
    const frame = el.querySelector("iframe.html-pane");
    viewMessage(frame, { pav: "view", kind: "ready" });
    const viewing = [];
    frame.contentWindow.postMessage = (data) => {
      viewing.push(data);
    };
    const printed = pane.printUrl();
    expect(printed).toMatch(/^pav-html:\/\/mail\/17\?s=[0-9a-f]{32}&print=1$/);
    expect(frame.getAttribute("src")).toMatch(/^pav-html:\/\/mail\/17\?s=[0-9a-f]{32}$/);
    expect(document.body.querySelector("iframe.mail-print-frame")).toBeNull();
    expect(viewing.some((item) => item && item.kind === "print")).toBe(false);
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});

test("every mail letter loads src and does not fetch the document", async () => {
  const el = document.createElement("div");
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
    expect(frame.style.height).toBe("100%");
  } finally {
    vi.unstubAllGlobals();
    pane.clear();
    el.remove();
  }
});
