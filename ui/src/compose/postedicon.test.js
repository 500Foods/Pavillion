/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { nodeFromPostedIcon } from "./postedicon.js";

test("a posted SVG without xmlns stays in the SVG namespace", () => {
  const node = nodeFromPostedIcon(
    '<svg viewBox="0 0 512 512" class="svg-inline--fa fa-palette"><path fill="currentColor" d="M0 0h24v24H0z"></path></svg>',
  );
  expect(node).toBeTruthy();
  expect(node.localName).toBe("svg");
  expect(node.namespaceURI).toBe("http://www.w3.org/2000/svg");
  expect(node.querySelector("path")).toBeTruthy();
  expect(node.querySelector("path").namespaceURI).toBe("http://www.w3.org/2000/svg");
});

test("a posted Classic Solid i is kept", () => {
  const node = nodeFromPostedIcon('<i class="fa-solid fa-bold icon"></i>');
  expect(node.localName).toBe("i");
  expect(node.getAttribute("class")).toContain("fa-bold");
});

test("a posted icon refuses script and a remote image", () => {
  expect(nodeFromPostedIcon("<script src='https://example.test/x.js'></script>")).toBeNull();
  expect(nodeFromPostedIcon('<img src="https://example.test/x.png">')).toBeNull();
});
