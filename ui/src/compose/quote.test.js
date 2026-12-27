// @vitest-environment jsdom
import { expect, test } from "vitest";
import { paintQuotePane, paintQuoteZoom, quotePaneSrcdoc } from "./quote.js";

test("quotePaneSrcdoc keeps a full letter document and adds the quote CSP", () => {
  const src = quotePaneSrcdoc("<html><head><style>.keep{color:red}</style></head><body><p>Hi</p></body></html>");
  expect(src).toContain("img-src pav-blob: data:");
  expect(src).toContain("<style>.keep{color:red}</style>");
  expect(src).toContain("<p>Hi</p>");
  expect(src.indexOf("Content-Security-Policy")).toBeLessThan(src.indexOf("<style>"));
});

test("quotePaneSrcdoc paints the light message defaults before the letter styles", () => {
  const src = quotePaneSrcdoc("<html><head><style>.keep{color:red}</style></head><body><p>Hi</p></body></html>");
  expect(src).toContain("color-scheme:light");
  expect(src).toContain("html,body{color:#000;background:#fff}");
  expect(src.indexOf("data-pav-quote-light")).toBeLessThan(src.indexOf(".keep{color:red}"));
});

test("paintQuotePane shows a sandboxed frame for HTML and hides when empty", () => {
  const host = document.createElement("div");
  paintQuotePane(host, "<p>Quoted</p>", "Quoted", "html");
  const frame = host.querySelector("iframe.compose-quote-frame");
  expect(host.hidden).toBe(false);
  expect(frame).not.toBeNull();
  expect(frame.getAttribute("sandbox")).toBe("");
  expect(frame.srcdoc).toContain("<p>Quoted</p>");
  paintQuotePane(host, "", "", "html");
  expect(host.hidden).toBe(true);
  expect(host.querySelector("iframe")).toBeNull();
});

test("paintQuoteZoom scales the quote iframe and keeps it filling the host", () => {
  const host = document.createElement("div");
  paintQuotePane(host, "<table width=\"100%\"><tr><td align=\"center\"><table width=\"600\"></table></td></tr></table>", "", "html");
  paintQuoteZoom(host, 1.6);
  const frame = host.querySelector("iframe.compose-quote-frame");
  expect(frame.style.flexGrow).toBe("0");
  expect(frame.style.flexShrink).toBe("0");
  expect(frame.style.transformOrigin).toBe("left top");
  expect(frame.style.transform).toBe("scale(1.6)");
  expect(frame.style.width).toBe("62.5%");
  expect(frame.style.height).toBe("62.5%");
  expect(frame.srcdoc).toContain("align=\"center\"");
});
