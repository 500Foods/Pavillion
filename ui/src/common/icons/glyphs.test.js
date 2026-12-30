/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { CHECK_GLYPH, dropGlyphs, glyphClone, warmGlyphs } from "./glyphs.js";

test("glyphs are cached once and cloned, and the hold is not left in the document", async () => {
  dropGlyphs();
  const html = '<i class="fa-solid fa-star"></i>';
  await warmGlyphs([html, html, CHECK_GLYPH], document);
  const a = glyphClone(html, document);
  const b = glyphClone(html, document);
  expect(a).not.toBe(b);
  expect(a.classList.contains("fa-star")).toBe(true);
  expect(a.classList.contains("icon")).toBe(true);
  expect(a.getAttribute("aria-hidden")).toBe("true");
  expect(glyphClone(CHECK_GLYPH, document).classList.contains("fa-check")).toBe(true);
  expect(document.body.querySelector(".fa-star, .fa-check")).toBeNull();
  dropGlyphs();
});

test("a kit swap is stored as the svg and is not run again", async () => {
  dropGlyphs();
  const html = '<i class="fa-solid fa-star"></i>';
  const other = '<i class="fa-solid fa-folder"></i>';
  let calls = 0;
  document.defaultView.FontAwesome = {
    dom: {
      async i2svg({ node }) {
        calls += 1;
        for (const child of [...node.querySelectorAll("i")]) {
          const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
          svg.setAttribute("class", child.getAttribute("class"));
          child.replaceWith(svg);
        }
      },
    },
  };
  try {
    await warmGlyphs([html, other], document);
    await warmGlyphs([html], document);
    expect(calls).toBe(1);
    const star = glyphClone(html, document);
    const folder = glyphClone(other, document);
    expect(star.localName).toBe("svg");
    expect(star.classList.contains("fa-star")).toBe(true);
    expect(folder.classList.contains("fa-folder")).toBe(true);
    expect(document.querySelector("svg")).toBeNull();
    dropGlyphs(html);
    expect(glyphClone(html, document)).toBeNull();
    expect(glyphClone(other, document)).not.toBeNull();
  } finally {
    delete document.defaultView.FontAwesome;
    dropGlyphs();
  }
});
