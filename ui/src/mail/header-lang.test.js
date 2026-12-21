/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { headerParser, jsonLanguage } from "./header-lang.js";

function tokens(text) {
  const parser = headerParser();
  const state = parser.startState();
  const lines = text.split("\n");
  const out = [];
  for (const line of lines) {
    if (line === "") {
      parser.blankLine(state);
      out.push({ line, token: "blank" });
      continue;
    }
    const stream = {
      pos: 0,
      string: line,
      sol() {
        return this.pos === 0;
      },
      eol() {
        return this.pos >= this.string.length;
      },
      peek() {
        return this.string.charAt(this.pos);
      },
      next() {
        return this.string.charAt(this.pos++);
      },
      eat(match) {
        const ch = this.peek();
        if (!ch) {
          return undefined;
        }
        if (typeof match === "string" ? ch === match : match.test ? match.test(ch) : match(ch)) {
          this.pos += 1;
          return ch;
        }
        return undefined;
      },
      eatSpace() {
        const start = this.pos;
        while (this.pos < this.string.length && /[ \t]/.test(this.string.charAt(this.pos))) {
          this.pos += 1;
        }
        return this.pos > start;
      },
      match(pattern) {
        const slice = this.string.slice(this.pos);
        const found = typeof pattern === "string" ? (slice.startsWith(pattern) ? pattern : null) : slice.match(pattern);
        if (!found) {
          return null;
        }
        const value = Array.isArray(found) ? found[0] : found;
        this.pos += value.length;
        return found;
      },
      skipToEnd() {
        this.pos = this.string.length;
      },
    };
    const lineTokens = [];
    while (!stream.eol()) {
      const before = stream.pos;
      lineTokens.push(parser.token(stream, state));
      if (stream.pos === before) {
        break;
      }
    }
    out.push({ line, tokens: lineTokens, json: state.json });
  }
  return out;
}

test("header parser uses mbox before the blank line and JSON after", () => {
  const painted = tokens('From: Ann <ann@example.test>\nSubject: Hello\n\n{\n  "part": "1"\n}');
  expect(painted[0].tokens[0]).toBe("atom");
  expect(painted[1].tokens[0]).toBe("atom");
  expect(painted[2].token).toBe("blank");
  expect(painted[3].json).toBe(true);
  expect(painted[3].tokens).toContain("punctuation");
  expect(painted[4].tokens).toContain("string");
  const tree = jsonLanguage.parser.parse('{\n  "part": "1"\n}');
  expect(tree.length).toBeGreaterThan(0);
});
