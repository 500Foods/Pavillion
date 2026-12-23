import { expect, test } from "vitest";
import { prettyHtml } from "./pretty-html.js";

test("prettyHtml puts tags on their own lines and keeps preformatted text", () => {
  expect(prettyHtml("<div><p>Hello</p></div>")).toBe("<div>\n  <p>\n    Hello\n  </p>\n</div>");
  expect(prettyHtml("<pre>a\n  b</pre>")).toBe("<pre>a\n  b</pre>");
  expect(prettyHtml("")).toBe("");
});
