import { expect, test } from "vitest";
import { defaultLibraries } from "../iconhosts.js";
import { librariesFromKit, librariesWithThemeKit, loadIconLibraries } from "./libraries.js";

const PRO = "https://kit.fontawesome.com/abcdef1234.js";
const THEME = "https://kit.fontawesome.com/fedcba4321.js";

test("a theme kit leaves a disabled Font Awesome row off and keeps the other rows", () => {
  const saved = defaultLibraries();
  saved[0] = { ...saved[0], url: PRO };
  saved[2] = { ...saved[2], enabled: true };
  const next = librariesWithThemeKit(saved, "fedcba4321");
  expect(next).toBe(saved);
  expect(next[0].enabled).toBe(false);
  expect(next[0].url).toBe(PRO);
  expect(next[2].enabled).toBe(true);
});

test("a theme kit updates only an enabled Font Awesome row", () => {
  const saved = [
    { id: "fontawesome", url: PRO, enabled: true, type: "script" },
    { id: "iconify", group: "iconify", url: "https://code.iconify.design/iconify-icon/3.0.0/iconify-icon.min.js", enabled: true, type: "script" },
  ];
  const next = librariesWithThemeKit(saved, "fedcba4321");
  expect(next).not.toBe(saved);
  expect(next[0].url).toBe(THEME);
  expect(next[0].enabled).toBe(true);
  expect(next[1]).toBe(saved[1]);
  expect(librariesWithThemeKit(next, "fedcba4321")).toBe(next);
});

test("a library script resolves when it loads and remembers that", async () => {
  const handlers = {};
  const script = {
    src: "",
    dataset: {},
    attrs: {},
    crossOrigin: "",
    setAttribute(name, value) {
      this.attrs[name] = value;
    },
    addEventListener(name, fn) {
      handlers[name] = fn;
    },
  };
  const head = {
    querySelector() {
      return script.dataset.pavLibraryState ? script : null;
    },
    appendChild() {},
  };
  const documentRef = {
    head,
    createElement() {
      return script;
    },
  };
  const url = "https://kit.fontawesome.com/abcdef1234.js";
  const pending = loadIconLibraries([
    { id: "fontawesome", enabled: true, type: "script", url },
  ], documentRef);
  expect(script.src).toBe(url);
  expect(script.dataset.pavLibrary).toBe("fontawesome");
  expect(script.attrs["data-auto-replace-svg"]).toBe("svg");
  expect(script.attrs["data-mutate-approach"]).toBeUndefined();
  handlers.load();
  await expect(pending).resolves.toEqual(["load"]);
  const again = loadIconLibraries([
    { id: "fontawesome", enabled: true, type: "script", url },
  ], documentRef);
  await expect(again).resolves.toEqual(["load"]);
});

test("a library script that fails is an error and does not hang", async () => {
  const handlers = {};
  const script = {
    src: "",
    dataset: {},
    attrs: {},
    crossOrigin: "",
    setAttribute(name, value) {
      this.attrs[name] = value;
    },
    addEventListener(name, fn) {
      handlers[name] = fn;
    },
  };
  const documentRef = {
    head: {
      querySelector() {
        return null;
      },
      appendChild() {},
    },
    createElement() {
      return script;
    },
  };
  const pending = loadIconLibraries([
    { id: "fontawesome", enabled: true, type: "script", url: "https://kit.fontawesome.com/abcdef1234.js" },
  ], documentRef);
  handlers.error();
  await expect(pending).resolves.toEqual(["error"]);
  expect(script.dataset.pavLibraryError).toBe("load");
});

test("a kit id with no saved library list stays off", () => {
  const list = librariesFromKit("4a6b47ce22", defaultLibraries());
  expect(list[0].enabled).toBe(false);
  expect(list[0].url).toBe("https://kit.fontawesome.com/4a6b47ce22.js");
  expect(list.filter((entry) => entry.enabled)).toEqual([]);
});
