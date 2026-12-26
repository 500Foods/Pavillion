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
});

test("schema accepts zoom and command and rejects a zero zoom", () => {
  expect(parseComposeMessage({ type: "zoom", delta: -1 }, frame, frame, true)).toEqual({ type: "zoom", delta: -1 });
  expect(parseComposeMessage({ type: "zoom", delta: 0 }, frame, frame, true)).toBeNull();
  expect(parseComposeMessage({ type: "command", name: "save" }, frame, frame, true)).toEqual({
    type: "command",
    name: "save",
  });
  expect(parseComposeMessage({ type: "command", name: "print" }, frame, frame, true)).toBeNull();
});
