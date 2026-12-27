import { expect, test } from "vitest";
import { parseComposeMessage } from "./schema.js";

const frame = { id: "frame" };
const other = { id: "other" };

test("schema accepts ready from the frame and drops another source", () => {
  expect(parseComposeMessage({ type: "ready" }, frame, frame, true)).toEqual({ type: "ready" });
  expect(parseComposeMessage({ type: "ready" }, other, frame, true)).toBeNull();
});

test("schema rejects unknown types and parent-only types from the frame", () => {
  expect(parseComposeMessage({ type: "explode" }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "init", html: "", text: "" }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "dirty" }, frame, frame, false)).toBeNull();
});

test("schema accepts init from the parent and rejects a bad format", () => {
  expect(parseComposeMessage({
    type: "init",
    html: "<p>Hi</p>",
    text: "Hi",
    format: "html",
    icons: { bold: "<i></i>" },
    zoom: 1,
  }, frame, frame, false)).toMatchObject({ type: "init", format: "html" });
  expect(parseComposeMessage({ type: "init", format: "markdown" }, frame, frame, false)).toBeNull();
  expect(parseComposeMessage({
    type: "init",
    html: "<p>Hi</p>",
    text: "Hi",
    quoteHtml: "<p>Quoted</p>",
    quoteText: "Quoted",
  }, frame, frame, false)).toMatchObject({ type: "init", quoteHtml: "<p>Quoted</p>" });
  expect(parseComposeMessage({ type: "init", html: "", text: "", quoteHtml: 1 }, frame, frame, false)).toBeNull();
});

test("schema accepts SunEditor icon names that are not lowercase", () => {
  expect(parseComposeMessage({
    type: "init",
    html: "",
    text: "",
    format: "html",
    icons: {
      dragHandle: "<i></i>",
      PDF: "<i></i>",
      replaceText: "<i></i>",
      relaceTextAll: "<i></i>",
    },
    zoom: 1,
  }, frame, frame, false)).toMatchObject({ type: "init" });
  expect(parseComposeMessage({
    type: "init",
    html: "",
    text: "",
    icons: { "bad-name": "<i></i>" },
  }, frame, frame, false)).toBeNull();
});

test("schema accepts zoom and command and rejects a zero zoom", () => {
  expect(parseComposeMessage({ type: "zoom", delta: -1 }, frame, frame, true)).toEqual({ type: "zoom", delta: -1, bar: false });
  expect(parseComposeMessage({ type: "zoom", delta: 1, bar: true }, frame, frame, true)).toEqual({ type: "zoom", delta: 1, bar: true });
  expect(parseComposeMessage({ type: "zoom", delta: 1, bar: "yes" }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "zoom", delta: 0 }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "zoom", zoom: 1.05 }, frame, frame, false)).toEqual({ type: "zoom", zoom: 1.05 });
  expect(parseComposeMessage({ type: "zoom", zoom: 1.05 }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "command", name: "save" }, frame, frame, true)).toEqual({
    type: "command",
    name: "save",
  });
  expect(parseComposeMessage({ type: "command", name: "print" }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "command", name: "undo" }, frame, frame, false)).toEqual({
    type: "command",
    name: "undo",
  });
  expect(parseComposeMessage({ type: "command", name: "close" }, frame, frame, true)).toEqual({
    type: "command",
    name: "close",
  });
  expect(parseComposeMessage({ type: "history", undo: true, redo: false }, frame, frame, true)).toEqual({
    type: "history",
    undo: true,
    redo: false,
  });
  expect(parseComposeMessage({ type: "history", undo: true, redo: false }, frame, frame, false)).toBeNull();
});

test("schema accepts color and stats and drops a bad kind", () => {
  expect(parseComposeMessage({
    type: "color",
    kind: "font",
    value: "#cc3333",
    x: 12,
    y: 40,
  }, frame, frame, true)).toEqual({
    type: "color",
    kind: "font",
    value: "#cc3333",
    x: 12,
    y: 40,
  });
  expect(parseComposeMessage({ type: "color", kind: "font", value: "#cc3333" }, frame, frame, false)).toEqual({
    type: "color",
    kind: "font",
    value: "#cc3333",
  });
  expect(parseComposeMessage({ type: "color", kind: "link", value: "#fff", x: 1, y: 1 }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({
    type: "color",
    kind: "back",
    value: "rgba(255, 255, 255, 0.5)",
    x: 8,
    y: 24,
  }, frame, frame, true)).toMatchObject({ type: "color", kind: "back" });
  expect(parseComposeMessage({ type: "stats", text: "4 words · 1m" }, frame, frame, false)).toEqual({
    type: "stats",
    text: "4 words · 1m",
  });
  expect(parseComposeMessage({ type: "stats", text: "4 words" }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({
    type: "theme",
    theme: {
      height: 36,
      icon: 18,
      font: 14,
      padX: 12,
      padY: 8,
      background: "rgb(0, 0, 0)",
      color: "rgb(232, 232, 232)",
      border: "#333",
      muted: "#b0b0b0",
    },
  }, frame, frame, false)).toMatchObject({ type: "theme", theme: { height: 36 } });
  expect(parseComposeMessage({ type: "theme", theme: { height: 0 } }, frame, frame, false)).toBeNull();
  expect(parseComposeMessage({
    type: "icons",
    icons: { bold: "<i></i>" },
  }, frame, frame, false)).toEqual({ type: "icons", icons: { bold: "<i></i>" } });
  expect(parseComposeMessage({ type: "icons", icons: { bold: "<i></i>" } }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "icons" }, frame, frame, false)).toBeNull();
});

test("schema accepts media and signature messages", () => {
  expect(parseComposeMessage({ type: "media", kind: "image" }, frame, frame, true)).toEqual({
    type: "media",
    kind: "image",
  });
  expect(parseComposeMessage({
    type: "media",
    kind: "video",
    url: "pav-blob://localhost/default/a1/abc",
    mime: "video/mp4",
  }, frame, frame, false)).toMatchObject({ type: "media", kind: "video" });
  expect(parseComposeMessage({
    type: "media",
    kind: "image",
    url: "https://example.com/x.png",
  }, frame, frame, false)).toBeNull();
  expect(parseComposeMessage({ type: "signature", id: "sg-1" }, frame, frame, true)).toEqual({
    type: "signature",
    id: "sg-1",
  });
  expect(parseComposeMessage({
    type: "signature",
    signatures: [{ id: "sg-1", name: "Work" }],
    html: "<p>Hi</p>",
    text: "Hi",
  }, frame, frame, false)).toMatchObject({ type: "signature", html: "<p>Hi</p>" });
});
