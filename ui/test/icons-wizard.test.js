/**
 * @vitest-environment jsdom
 */
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test } from "vitest";
import {
  defaultLibraries,
  importedLibraries,
  libraryUrl,
  libraryUrlError,
  librariesError,
  MATERIAL_URL,
  mergeShippedLibraries,
  phosphorUrl,
  singleFontAwesome,
} from "../src/common/iconhosts.js";
import { REGISTRY, iconClass, iconNode, navEntries, registryEntry, resolveIcon } from "../src/common/icons/registry.js";
import { createIconSearch } from "../src/common/icons/search.js";
import { sanitizeIconHtml } from "../src/common/iconsan.js";
import { PNG_RENDER, assetId, bakeSvg, dragOffset, faCatalog, faChoiceFromHtml, faFamilyList, faIconKnown, faIconPlace, faKitNames, floodClear, floodFill, iconFormat, iconFormatLabel, iconOverrideDocument, iconOverridesFromText, iconPackFromText, paintRender, scaleFromNotches, sourcePixel, stampDisc, stampSegment, toleranceFromPercent } from "../src/common/icons/snippet.js";
import { bytesToBase64, saveIconFile } from "../src/common/icons/bytes.js";
import { applyIconWizardZoom, openIconWizard } from "../src/common/icons/wizard.js";
import { createUndo } from "../src/common/undo.js";

const src = join(dirname(fileURLToPath(import.meta.url)), "../src");

function walk(dir) {
  const found = [];
  for (const entry of readdirSync(dir, { withFileTypes: true })) {
    const path = join(dir, entry.name);
    if (entry.isDirectory()) {
      found.push(...walk(path));
    } else if (entry.name.endsWith(".js") && !entry.name.endsWith(".test.js")) {
      found.push(path);
    }
  }
  return found;
}

function buttonNamed(root, text) {
  return [...root.querySelectorAll("button")].find((node) => node.textContent === text || node.getAttribute("aria-label") === text);
}

function visibleButton(root, text) {
  return [...root.querySelectorAll("button")].find((node) =>
    (node.textContent === text || node.getAttribute("aria-label") === text) && !node.closest("[hidden]"));
}

async function flush() {
  for (let i = 0; i < 6; i += 1) {
    await new Promise((resolve) => setTimeout(resolve, 0));
  }
}

function waitSearch() {
  return new Promise((resolve) => setTimeout(resolve, 600));
}

test("a host outside the shipped list is refused", () => {
  expect(libraryUrlError("script", "https://kit.fontawesome.com/4a6b47ce22.js")).toBe("");
  expect(libraryUrlError("stylesheet", "https://fonts.googleapis.com/css2?family=Material+Symbols+Sharp")).toBe("");
  expect(libraryUrlError("stylesheet", MATERIAL_URL)).toBe("");
  expect(libraryUrlError("script", "https://code.iconify.design/iconify-icon/3.0.0/iconify-icon.min.js")).toBe("");
  expect(libraryUrlError("stylesheet", "https://cdn.jsdelivr.net/npm/bootstrap-icons@1.13.1/font/bootstrap-icons.min.css")).toBe("");
  expect(libraryUrlError("stylesheet", phosphorUrl("regular"))).toBe("");
  expect(librariesError(defaultLibraries())).toBe("");
  expect(defaultLibraries().filter((entry) => entry.enabled).map((entry) => entry.id)).toEqual([]);
  expect(libraryUrlError("stylesheet", "https://user:pass@fonts.googleapis.com/css2?family=x")).toMatch(/credentials/);
  expect(libraryUrlError("script", "https://api.iconify.design/all.js")).toMatch(/not shipped/);
  expect(libraryUrlError("script", "http://kit.fontawesome.com/a.js")).toMatch(/https/);
  expect(librariesError([{ ...defaultLibraries()[0], group: "nope" }])).toMatch(/group/);
  expect(librariesError([{ ...defaultLibraries()[0], style: "nope" }])).toMatch(/style/);
  const withIconify = defaultLibraries().map((entry) => (
    entry.id === "iconify" ? { ...entry, enabled: true } : entry
  ));
  expect(librariesError(withIconify)).toBe("");
  const secondKit = {
    ...defaultLibraries()[0],
    id: "font-awesome-2",
    url: libraryUrl("fontawesome", "classic-solid", "abc"),
    style: "classic-solid",
    enabled: true,
  };
  const twoKits = [{ ...defaultLibraries()[0], enabled: true }, secondKit];
  expect(librariesError(twoKits)).toMatch(/only one Font Awesome/);
  const firstKept = singleFontAwesome(twoKits);
  expect(firstKept.find((entry) => entry.id === "fontawesome").enabled).toBe(true);
  expect(firstKept.find((entry) => entry.id === "font-awesome-2").enabled).toBe(false);
  const savedKept = singleFontAwesome(twoKits, "font-awesome-2");
  expect(savedKept.find((entry) => entry.id === "fontawesome").enabled).toBe(false);
  expect(savedKept.find((entry) => entry.id === "font-awesome-2").enabled).toBe(true);
  expect(importedLibraries(twoKits).find((entry) => entry.enabled && entry.group === "fontawesome").id).toBe("fontawesome");
  const legacy = [{ id: "fontawesome", name: "Font Awesome", type: "script", url: "https://kit.fontawesome.com/4a6b47ce22.js", enabled: true }];
  expect(mergeShippedLibraries(legacy).map((entry) => entry.id)).toEqual(["fontawesome", "material", "iconify", "bootstrap", "phosphor", "tabler", "remix"]);
  expect(mergeShippedLibraries([{ ...legacy[0], group: "fontawesome" }])).toHaveLength(1);
});

test("the family menu lists every Pro+ family when a kit object exists", () => {
  expect(faFamilyList(null).map((item) => item.id)).toEqual(["classic", "sharp", "duotone", "sharp-duotone", "brands"]);
  const loaded = faFamilyList({});
  expect(loaded.map((item) => item.id)).toContain("graphite");
  expect(loaded).toHaveLength(22);
});

test("an icon export is the saved overrides", () => {
  const text = iconOverrideDocument({
    "nav.contacts": '<i class="fa-solid fa-star"></i>',
    "no.such": '<i class="fa-solid fa-star"></i>',
    "nav.help": "   ",
  });
  const parsed = JSON.parse(text);
  expect(parsed.kind).toBe("pavillion.icons");
  expect(Object.keys(parsed.icons)).toEqual(["nav.contacts"]);
  expect(parsed.labels).toEqual({});
  expect(text.endsWith("\n")).toBe(true);
  expect(iconOverridesFromText(text)["nav.contacts"]).toContain("fa-star");
  expect(iconOverridesFromText('{"kind":"other","icons":{}}')).toBeNull();
  expect(iconOverridesFromText('{"kind":"pavillion.icons","icons":[]}')).toBeNull();
  expect(iconOverridesFromText('{"kind":"pavillion.icons","icons":null}')).toBeNull();
  expect(iconOverridesFromText("not json")).toBeNull();
  const mixed = iconOverridesFromText(JSON.stringify({
    kind: "pavillion.icons",
    icons: {
      "nav.contacts": '  <i class="fa-solid fa-star"></i>  ',
      "missing.key": '<i class="fa-solid fa-star"></i>',
      "nav.help": "<img src=x onerror=alert(1)>",
      "nav.mail": 12,
    },
  }));
  expect(Object.keys(mixed)).toEqual(["nav.contacts"]);
  expect(mixed["nav.contacts"]).toBe('<i class="fa-solid fa-star"></i>');
  expect(iconOverridesFromText('{"kind":"pavillion.icons","icons":{}}')).toEqual({});
  const shared = defaultLibraries().map((entry) => (
    entry.id === "iconify" ? { ...entry, enabled: true } : entry
  ));
  const withLibraries = iconOverrideDocument({
    "nav.contacts": '<i class="fa-solid fa-star"></i>',
  }, shared);
  const packed = iconPackFromText(withLibraries);
  expect(packed.libraries.find((entry) => entry.id === "iconify").enabled).toBe(true);
  expect(packed.libraries.find((entry) => entry.id === "fontawesome").enabled).toBe(false);
  expect(packed.icons["nav.contacts"]).toContain("fa-star");
  const older = iconPackFromText(iconOverrideDocument({
    "nav.contacts": '<i class="fa-solid fa-star"></i>',
  }));
  expect(older.libraries).toBeNull();
  expect(older.labels).toEqual({});
  const unlabeled = iconPackFromText(JSON.stringify({
    kind: "pavillion.icons",
    icons: { "nav.contacts": '<i class="fa-solid fa-star"></i>' },
  }));
  expect(unlabeled.labels).toBeNull();
  const two = iconPackFromText(JSON.stringify({
    kind: "pavillion.icons",
    icons: {},
    libraries: twoFontAwesome(),
  }));
  expect(two.error).toBe("");
  expect(two.libraries.filter((entry) => entry.enabled && entry.group === "fontawesome")).toHaveLength(1);
  expect(two.libraries.find((entry) => entry.id === "fontawesome").enabled).toBe(true);
  const refused = iconPackFromText(JSON.stringify({
    kind: "pavillion.icons",
    icons: { "nav.contacts": '<i class="fa-solid fa-star"></i>' },
    libraries: [{ id: "extra", name: "Extra", type: "script", url: "https://evil.example/a.js", enabled: true }],
  }));
  expect(refused.error).toMatch(/not shipped/);
  expect(iconOverridesFromText(JSON.stringify({
    kind: "pavillion.icons",
    icons: { "nav.contacts": '<i class="fa-solid fa-star"></i>' },
    libraries: [{ id: "extra", name: "Extra", type: "script", url: "https://evil.example/a.js", enabled: true }],
  }))).toBeNull();
});

function twoFontAwesome() {
  const first = { ...defaultLibraries()[0], enabled: true };
  return [
    first,
    {
      ...first,
      id: "font-awesome-2",
      url: libraryUrl("fontawesome", "classic-solid", "abc"),
      style: "classic-solid",
      enabled: true,
    },
  ];
}

test("a PNG render is 128 by 128", () => {
  const canvas = { width: 0, height: 0 };
  const ctx = {
    canvas,
    clearRect() {},
    save() {},
    restore() {},
    translate() {},
    rotate() {},
    scale() {},
    drawImage() {},
  };
  paintRender(ctx, { width: 8, height: 8 }, { scale: 1 });
  expect(canvas.width).toBe(128);
  expect(canvas.height).toBe(PNG_RENDER);
});

test("a PNG render fits the square and a round mask clips", () => {
  const calls = [];
  const canvas = { width: 0, height: 0 };
  const ctx = {
    canvas,
    clearRect() {},
    save() {},
    restore() {},
    translate() {},
    rotate() {},
    scale(x, y) {
      calls.push(["scale", x, y]);
    },
    drawImage() {},
    beginPath() {},
    arc() {},
    clip() {
      calls.push(["clip"]);
    },
    fillRect() {},
  };
  paintRender(ctx, { width: 8, height: 8 }, { scale: 1, mask: "round", background: "#abc" });
  expect(calls).toContainEqual(["scale", 16, 16]);
  expect(calls).toContainEqual(["clip"]);
  expect(ctx.fillStyle).toBe("#aabbcc");
});

test("an SVG view bakes the move, the mask, and the color", () => {
  const baked = bakeSvg(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M0 0h24v24H0z"/></svg>',
    { scale: 1, tx: 10, ty: 0, rotate: 0, mask: "round", background: "#112233", color: "#abcdef", crop: true },
  );
  expect(baked.ok).toBe(true);
  expect(baked.svg).toContain('viewBox="0 0 128 128"');
  expect(baked.svg).toContain('clip-path="url(#pav-icon-mask)"');
  expect(baked.svg).toContain("#112233");
  expect(baked.svg).toContain("#abcdef");
  expect(baked.svg).toContain("currentColor");
  expect(sanitizeIconHtml(baked.svg).ok).toBe(true);
  expect(bakeSvg("<svg><script>bad</script></svg>", {}).ok).toBe(false);
  expect(dragOffset({ tx: 0, ty: 0 }, 64, 0, 128, 128)).toEqual({ tx: 64, ty: 0 });
  expect(scaleFromNotches(1, 1)).toBe(0.9);
  expect(scaleFromNotches(0.2, 1)).toBe(0.2);
  expect(scaleFromNotches(4, -1)).toBe(4);
  const id = "ab".repeat(32);
  const stored = `<img src="pav-asset:${id}" alt="">`;
  expect(assetId(stored)).toBe(id);
  expect(iconFormat(stored)).toBe("svg");
  expect(iconFormat(stored, "png-render")).toBe("png");
  expect(iconFormat(stored, "png-original")).toBe("png");
  expect(sourcePixel({ scale: 1 }, 128, 128, 64, 64)).toEqual({ x: 64, y: 64 });
  const pixels = new Uint8ClampedArray([
    255, 0, 0, 255, 255, 0, 0, 255,
    255, 0, 0, 255, 0, 0, 255, 255,
  ]);
  expect(floodClear(pixels, 2, 2, 0, 0, 0)).toBe(3);
  expect(pixels[3]).toBe(0);
  expect(pixels[7]).toBe(0);
  expect(pixels[11]).toBe(0);
  expect(pixels[15]).toBe(255);
  const fillPixels = new Uint8ClampedArray([
    255, 0, 0, 255, 255, 0, 0, 255,
    255, 0, 0, 255, 0, 0, 255, 255,
  ]);
  expect(floodFill(fillPixels, 2, 2, 0, 0, 0, 0, 0, 255)).toBe(3);
  expect(fillPixels[0]).toBe(0);
  expect(fillPixels[2]).toBe(255);
  expect(fillPixels[3]).toBe(255);
  expect(fillPixels[12]).toBe(0);
  expect(floodFill(fillPixels, 2, 2, 0, 0, 0, 0, 0, 255)).toBe(0);
  const exact = new Uint8ClampedArray([
    255, 0, 0, 255, 250, 0, 0, 255,
    0, 0, 255, 255, 0, 0, 0, 0,
  ]);
  expect(floodFill(exact, 2, 2, 0, 0, 0, 0, 128, 0)).toBe(1);
  expect(exact[4]).toBe(250);
  const loose = new Uint8ClampedArray([
    255, 0, 0, 255, 250, 0, 0, 255,
    0, 0, 255, 255, 0, 0, 0, 0,
  ]);
  expect(floodFill(loose, 2, 2, 0, 0, 10, 0, 128, 0)).toBe(2);
  expect(loose[0]).toBe(0);
  expect(loose[4]).toBe(0);
  expect(loose[5]).toBe(128);
  expect(loose[8]).toBe(0);
  expect(toleranceFromPercent(0)).toBe(0);
  expect(toleranceFromPercent(100)).toBe(255);
  expect(toleranceFromPercent(50)).toBe(128);
  expect(toleranceFromPercent("nope")).toBe(0);
  expect(toleranceFromPercent(150)).toBe(255);
  const dot = new Uint8ClampedArray(4);
  expect(stampDisc(dot, 1, 1, 0, 0, 1, 0, 128, 255)).toBe(1);
  expect([...dot]).toEqual([0, 128, 255, 255]);
  expect(stampDisc(dot, 1, 1, 0, 0, 1, 0, 128, 255)).toBe(0);
  const row = new Uint8ClampedArray(3 * 4);
  expect(stampSegment(row, 3, 1, 0, 0, 2, 0, 1, 255, 0, 0)).toBe(3);
  expect(row[0]).toBe(255);
  expect(row[4]).toBe(255);
  expect(row[8]).toBe(255);
});

test("every painted icon key is in the registry", () => {
  const keys = new Set();
  const call = /(?:iconClass|iconNode|registryIcon)\(\s*["']([^"']+)["']/g;
  const attr = /data-icon-key="([^"]+)"/g;
  for (const path of walk(src)) {
    const text = readFileSync(path, "utf8");
    for (const match of text.matchAll(call)) {
      keys.add(match[1]);
    }
    for (const match of text.matchAll(attr)) {
      keys.add(match[1]);
    }
  }
  expect(keys.size).toBeGreaterThan(20);
  for (const key of keys) {
    expect(registryEntry(key), key).not.toBeNull();
  }
  expect(registryEntry("no.such.key")).toBeNull();
});

test("UI lists one Disclosure icon, and the older chevron keys follow it", () => {
  const ui = REGISTRY.filter((entry) => !entry.alias && entry.section === "UI").map((entry) => entry.label);
  expect(ui).toContain("Disclosure");
  expect(ui).toContain("Folder");
  expect(ui).toContain("Page");
  const tree = REGISTRY.filter((entry) => !entry.alias && entry.section === "Tree").map((entry) => entry.label);
  expect(tree).not.toContain("Expand");
  expect(tree).not.toContain("Collapse");
  expect(tree).not.toContain("Disclosure");
  expect(iconClass("ui.disclosure")).toContain("fa-chevron-right");
  for (const key of ["tree.disclosure", "tree.group.chevron", "tree.expand", "tree.collapse", "help.chevron", "help.chevron.left"]) {
    expect(iconClass(key), key).toBe(iconClass("ui.disclosure"));
    expect(registryEntry(key).key, key).toBe("ui.disclosure");
  }
  const fromOld = resolveIcon("ui.disclosure", { icons: { "tree.expand": '<i class="fa-solid fa-plus"></i>' } });
  expect(fromOld.source).toBe("override");
  expect(fromOld.html).toContain("fa-plus");
  const canonicalWins = resolveIcon("tree.disclosure", {
    icons: {
      "ui.disclosure": '<i class="fa-solid fa-minus"></i>',
      "tree.expand": '<i class="fa-solid fa-plus"></i>',
    },
  });
  expect(canonicalWins.html).toContain("fa-minus");
  expect(registryEntry("nav.mail").default).toContain("pav-system:mark");
  expect(registryEntry("help.topic.app")).toBeNull();
  const settings = REGISTRY.filter((entry) => !entry.alias && entry.key.startsWith("settings.nav.")).map((entry) => entry.label);
  expect(settings).toEqual([
    "Accounts", "Assets", "Features", "Fonts", "Formats", "Icons", "Libraries",
    "Limits", "Logs", "Shortcuts", "Signatures", "Tabs", "Themes", "Zooms",
  ]);
});

test("shared pictures hide the copies and keep the caller's key", () => {
  const ui = REGISTRY.filter((entry) => !entry.alias && entry.section === "UI").map((entry) => entry.label);
  for (const label of ["Attachment", "Trash", "Print", "Envelope"]) {
    expect(ui, label).toContain(label);
  }
  const follow = {
    "mail.compose.attach": "ui.attach",
    "mail.toolbar.forwardAttach": "ui.attach",
    "mail.list.file": "ui.attach",
    "mail.tab.attachments": "ui.attach",
    "activity.attachment": "ui.attach",
    "mail.role.folder": "ui.folder",
    "mail.nav.newFolder": "ui.folder",
    "tree.folder": "ui.folder",
    "row.move": "ui.folder",
    "activity.sync.files": "ui.folder",
    "mail.compose.save": "ui.save",
    "mail.compose.saveClose": "ui.save",
    "row.save": "ui.save",
    "module.save": "ui.save",
    "ui.search.save": "ui.save",
    "mail.role.trash": "ui.trash",
    "mail.compose.discard": "ui.trash",
    "row.delete": "ui.trash",
    "module.delete": "ui.trash",
    "accounts.delete": "ui.trash",
    "mail.print": "ui.print",
    "help.print": "ui.print",
    "row.print": "ui.print",
    "accounts.print": "ui.print",
    "mail.compose.to": "ui.envelope",
    "mail.tab.message": "ui.envelope",
    "tree.mailbox": "ui.envelope",
    "tab.message": "ui.envelope",
    "accounts.default": "ui.envelope",
    "settings.nav.mail": "ui.envelope",
    "activity.sync.mail": "ui.envelope",
    "mail.nav.newSearch": "ui.search.glass",
    "activity.index": "ui.search.glass",
    "activity.search": "ui.search.glass",
    "tree.addressbook": "nav.contacts",
    "activity.sync.contacts": "nav.contacts",
    "tree.calendar": "nav.calendars",
    "activity.sync.calendar": "nav.calendars",
    "mail.tree.settings": "nav.settings",
    "log.settings": "nav.settings",
    "mail.list.reply": "mail.toolbar.reply",
    "row.reply": "mail.toolbar.reply",
    "mail.nav.compose": "mail.toolbar.new",
    "tab.draft": "mail.toolbar.new",
    "settings.nav.composer": "mail.toolbar.new",
    "accounts.export": "module.export",
    "activity.export": "module.export",
  };
  for (const [key, canonical] of Object.entries(follow)) {
    expect(registryEntry(key).key, key).toBe(canonical);
    expect(iconClass(key), key).toBe(iconClass(canonical));
    expect(REGISTRY.some((entry) => entry.key === key && entry.alias), key).toBe(true);
  }
  expect(registryEntry("settings.nav.zoom").key).toBe("settings.nav.zoom");
  expect(registryEntry("mail.compose.replyTo").key).toBe("mail.compose.replyTo");
  expect(registryEntry("mail.filter.date").key).toBe("mail.filter.date");
  expect(registryEntry("mail.toolbar.replyAll").key).toBe("mail.toolbar.replyAll");
  const files = navEntries().find((entry) => entry.key === "nav.files");
  expect(files.section).toBe("Nav");
  expect(files.label).toBe("Files");
  expect(files.alias).toBeUndefined();
  expect(files.cssVar).toBe("--pav-icon-files");
  expect(registryEntry("nav.files").key).toBe("nav.files");
  const filesOwn = resolveIcon("nav.files", { icons: { "ui.folder": '<i class="fa-solid fa-star"></i>' } });
  expect(filesOwn.html).toContain("fa-folder");
  expect(filesOwn.html).not.toContain("fa-star");
  const saved = resolveIcon("mail.list.file", { icons: { "ui.attach": '<i class="fa-solid fa-star"></i>' } });
  expect(saved.html).toContain("fa-star");
  const older = resolveIcon("ui.attach", { icons: { "mail.compose.attach": '<i class="fa-solid fa-star"></i>' } });
  expect(older.source).toBe("override");
  const node = iconNode("mail.toolbar.forwardAttach", { documentRef: document });
  expect(node.dataset.iconKey).toBe("mail.toolbar.forwardAttach");
  expect(node.className).toContain("fa-paperclip");
});

test("a Material library pick stores a ligature span", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, {
    title: "Account icon",
    libraries: [
      { id: "fontawesome", name: "Font Awesome", enabled: true },
      { id: "material", name: "Material Symbols", enabled: true },
    ],
    search: async () => [{ name: "inbox", label: "Inbox" }],
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "Other Library").click();
  const librarySelect = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Library").querySelector("select");
  librarySelect.value = "material";
  librarySelect.dispatchEvent(new Event("change"));
  const face = [...dialog.querySelectorAll("label")].find((node) => node.textContent.startsWith("Material style")).querySelector("select");
  face.value = "outlined";
  face.dispatchEvent(new Event("change"));
  const search = dialog.querySelector(".pav-module-search");
  expect(search.placeholder).toBe("Search Material Symbols");
  search.dispatchEvent(new Event("input"));
  await waitSearch();
  const hit = dialog.querySelector('.pav-icon-hit[aria-label="Inbox"]');
  expect(hit.querySelector("span").textContent).toBe("inbox");
  hit.click();
  buttonNamed(dialog, "Accept").click();
  await expect(pending).resolves.toEqual({ html: '<span class="material-symbols-outlined">inbox</span>' });
  parent.remove();
});

test("the preview stack is the theme, then dark and light", async () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../public/styles/widgets.css"), "utf8");
  expect(css).toMatch(/\.pav-icon-square\s*\{[^}]*width:\s*128px/);
  expect(css).toMatch(/\.pav-icon-chip\s*\{[^}]*width:\s*128px/);
  expect(css).toMatch(/\.pav-icon-preview-col\s*\{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-icon-preview-col\s*\{[^}]*width:\s*calc\(128px \+ 1\.3rem\)/);
  expect(css).toMatch(/\.pav-icon-preview-col\s*\{[^}]*padding:\s*0\.65rem 0/);
  const acceptEdge = css.match(/\.pav-icon-bar button\.pav-dialog-ok,[\s\S]*?\n\}/);
  expect(acceptEdge[0]).toContain("border-left:");
  expect(acceptEdge[0]).not.toContain("border-right");
  expect(css).toMatch(/\.pav-icon-bar button\.pav-dialog-ok,[\s\S]*?width:\s*var\(--pav-bar-cell\);/);
  expect(css).not.toMatch(/\.pav-icon-bar button\.pav-icon-close \{\s*border-right:/);
  expect(css).toMatch(/\.pav-icon-flags \{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-icon-flags > button\.pav-icon-menu \{[^}]*border-right:\s*0/);
  expect(css).toMatch(/\.pav-icon-theme-label\s*\{[^}]*border-top:/);
  expect(css).toMatch(/\.pav-icon-theme-label\s*\{[^}]*border-bottom:/);
  expect(css).toMatch(/\.pav-icon-label\s*\{[^}]*color:\s*var\(--pav-accent\)/);
  expect(css).toMatch(/\.pav-icon-bar button\.pav-icon-menu\s*\{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*width:\s*var\(--pav-bar-cell\);/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*border-left:/);
  expect(css).toMatch(/\.pav-icon-bar button:not\(\.pav-scroll-arrow\):where\(:not\(\.pav-search-glass\).*?:not\(\.help-jump\)\)/);
  expect(css).toMatch(/\.pav-icon-toolsbar > \.pav-icon-toolset\s*\{[^}]*min-width:\s*max-content/);
  expect(css).not.toMatch(/background:\s*(?:white|black)\b/);
  const parent = document.createElement("div");
  document.body.append(parent);
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "Sent",
    section: "Mail",
    current: '<i class="fa-solid fa-star"></i>',
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  const dialog = parent.querySelector("dialog");
  const square = dialog.querySelector(".pav-icon-square");
  const dark = dialog.querySelector(".pav-icon-chip.is-dark");
  const light = dialog.querySelector(".pav-icon-chip.is-light");
  expect(square.classList.contains("is-dark")).toBe(false);
  expect(square.classList.contains("is-light")).toBe(false);
  expect([...dialog.querySelectorAll(".pav-icon-theme-label")].map((node) => node.textContent)).toEqual(["Theme", "Dark", "Light"]);
  expect(dialog.querySelector(".pav-icon-ground")).toBeNull();
  expect(dark.tagName).toBe("DIV");
  expect(light.tagName).toBe("DIV");
  expect(square.querySelector("i").className).toContain("fa-star");
  expect(dark.querySelector("i").className).toContain("fa-star");
  expect(light.querySelector("i").className).toContain("fa-star");
  const bars = dialog.querySelectorAll(".pav-icon-bar");
  expect(bars).toHaveLength(4);
  expect(bars[0].classList.contains("pav-module-toolbar")).toBe(true);
  expect(bars[0].getAttribute("aria-label")).toBe("Icon");
  expect(bars[0].querySelector(".pav-icon-crumb")).not.toBeNull();
  expect(bars[0].querySelector(".pav-icon-close")).not.toBeNull();
  expect(bars[1].getAttribute("aria-label")).toBe("Icon presets");
  expect(bars[1].firstElementChild.classList.contains("pav-icon-preset-pin")).toBe(true);
  expect(bars[1].firstElementChild.textContent).toBe("Default");
  expect(bars[1].querySelector(".pav-icon-preset-scroll").textContent).not.toContain("Default");
  expect(bars[2].getAttribute("aria-label")).toBe("Icon Format");
  expect(bars[2].querySelector(".pav-module-title").textContent).toBe("Icon Format");
  expect(bars[2].querySelector(".pav-icon-label")).not.toBeNull();
  expect(bars[3].getAttribute("aria-label")).toBe("Icon tools");
  expect(bars[1].querySelector(".pav-module-spacer")).not.toBeNull();
  const accept = dialog.querySelector(".pav-dialog-ok");
  const cancel = dialog.querySelector(".pav-dialog-cancel");
  expect(accept.getAttribute("aria-label")).toBe("Accept");
  expect(accept.querySelector("[data-icon-key]").dataset.iconKey).toBe("ui.check");
  expect(cancel.getAttribute("aria-label")).toBe("Cancel");
  expect(cancel.querySelector("[data-icon-key]").dataset.iconKey).toBe("ui.cancel");
  expect([...bars[2].querySelectorAll("button.pav-icon-mode")].map((node) => node.textContent)).toEqual([
    "Font Awesome", "Other Library", "PNG", "SVG", "Custom",
  ]);
  expect(bars[2].querySelector('[aria-pressed="true"]').textContent).toBe("Font Awesome");
  expect(dialog.querySelector(".pav-icon-work .pav-module-search")).toBeNull();
  expect(bars[3].querySelector(".pav-module-search")).toBeNull();
  const iconSearch = bars[2].querySelector(".pav-module-search");
  const iconSearchHost = bars[2].querySelector(".pav-search");
  expect(iconSearch).not.toBeNull();
  expect(iconSearch.placeholder).toBe("Search Font Awesome");
  expect(iconSearchHost.previousElementSibling.classList.contains("pav-module-spacer")).toBe(true);
  expect(iconSearchHost.nextElementSibling.classList.contains("help-jump")).toBe(true);
  expect(iconSearchHost.nextElementSibling.getAttribute("data-help-section")).toBe("fontawesome");
  expect(iconSearchHost.querySelector(".pav-search-glass").getAttribute("aria-label")).toBe("Search");
  expect(iconSearchHost.querySelector(".pav-search-glass .icon").classList.contains("fa-fw")).toBe(true);
  expect(iconSearchHost.querySelector(".pav-search-clear")).not.toBeNull();
  expect(iconSearchHost.querySelector(".pav-search-history-toggle")).toBeNull();
  expect(iconSearchHost.querySelector(".pav-search-options-toggle")).toBeNull();
  expect([...dialog.querySelectorAll("button")].some((node) => node.textContent === "Search")).toBe(false);
  expect([...dialog.querySelectorAll("label")].some((node) => !node.closest("[hidden]") && node.childNodes[0].textContent === "Size")).toBe(false);
  expect(dialog.querySelector('[aria-label="Result size"]')).toBeNull();
  const flags = buttonNamed(dialog, "Flags");
  expect(flags.getAttribute("aria-expanded")).toBe("false");
  flags.click();
  const menu = dialog.querySelector(".pav-icon-flag-menu");
  expect(menu.hidden).toBe(false);
  expect([...menu.querySelectorAll(".pav-icon-flag-heading")].map((node) => node.textContent)).toEqual(["Size", "Rotate", "Flip", "Styling", "Width", "Animate"]);
  expect(menu.querySelector('[data-flag="fa-swap-opacity"]').dataset.exclusive).toBe("false");
  expect(menu.querySelectorAll(".pav-icon-flag-check").length).toBe(menu.querySelectorAll(".pav-icon-flag").length);
  expect(menu.querySelector('[data-flag="fa-2x"]').dataset.exclusive).toBe("true");
  expect(menu.querySelector('[data-flag="fa-spin"]').dataset.exclusive).toBe("false");
  expect(dialog.querySelectorAll(".pav-icon-row")).toHaveLength(0);
  expect(dialog.querySelector(".pav-icon-grid")).not.toBeNull();
  buttonNamed(dialog, "PNG").click();
  expect(dialog.querySelector(".pav-module-search").closest("[hidden]")).not.toBeNull();
  expect(dialog.querySelector(".help-jump").hidden).toBe(true);
  expect([...dialog.querySelectorAll("button")].some((node) => node.textContent === "Load" && !node.closest("[hidden]"))).toBe(true);
  expect([...dialog.querySelectorAll("button")].some((node) => node.textContent === "Save" && !node.closest("[hidden]"))).toBe(true);
  const canvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
  expect(canvas).not.toBeNull();
  expect(canvas.querySelector("canvas")).not.toBeNull();
  const mask = [...dialog.querySelectorAll('[aria-label="Mask"]')].find((node) => !node.closest("[hidden]"));
  mask.value = "round";
  mask.dispatchEvent(new Event("change"));
  expect(canvas.classList.contains("is-round")).toBe(true);
  buttonNamed(dialog, "SVG").click();
  const svgCanvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
  expect(svgCanvas.querySelector(".pav-icon-vector")).not.toBeNull();
  expect([...dialog.querySelectorAll('[aria-label="Icon color"]')].some((node) => !node.closest("[hidden]"))).toBe(true);
  buttonNamed(dialog, "PNG").click();
  const erase = buttonNamed(dialog, "Erase");
  expect(erase.closest("[hidden]")).toBeNull();
  expect(visibleButton(dialog, "Undo")).toBeUndefined();
  expect(visibleButton(dialog, "Redo")).toBeUndefined();
  erase.click();
  expect(erase.getAttribute("aria-pressed")).toBe("true");
  const pngCanvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
  expect(pngCanvas.classList.contains("is-erase")).toBe(true);
  const fill = buttonNamed(dialog, "Fill");
  expect(fill.closest("[hidden]")).toBeNull();
  expect([...dialog.querySelectorAll('[aria-label="Fill color"]')].some((node) => !node.closest("[hidden]"))).toBe(false);
  const tolerance = [...dialog.querySelectorAll('[aria-label="Tolerance"]')].find((node) => !node.closest("[hidden]"));
  expect(tolerance).toBeTruthy();
  expect(tolerance.max).toBe("100");
  expect(tolerance.closest(".pav-icon-bench-section").textContent).toContain("%");
  fill.click();
  expect(fill.getAttribute("aria-pressed")).toBe("true");
  expect(erase.getAttribute("aria-pressed")).toBe("false");
  expect(pngCanvas.classList.contains("is-fill")).toBe(true);
  expect(pngCanvas.classList.contains("is-erase")).toBe(false);
  expect([...dialog.querySelectorAll('[aria-label="Fill color"]')].some((node) => !node.closest("[hidden]") && node.value === "#000000")).toBe(true);
  fill.click();
  expect(fill.getAttribute("aria-pressed")).toBe("false");
  expect(pngCanvas.classList.contains("is-fill")).toBe(false);
  expect([...dialog.querySelectorAll('[aria-label="Tolerance"]')].some((node) => !node.closest("[hidden]"))).toBe(false);
  const pen = buttonNamed(dialog, "Pen");
  pen.click();
  expect(pen.getAttribute("aria-pressed")).toBe("true");
  expect(pngCanvas.classList.contains("is-pen")).toBe(true);
  expect([...dialog.querySelectorAll('[aria-label="Pen color"]')].some((node) => !node.closest("[hidden]") && node.value === "#000000")).toBe(true);
  expect([...dialog.querySelectorAll('[aria-label="Point size"]')].some((node) => !node.closest("[hidden]") && node.value === "8")).toBe(true);
  const line = buttonNamed(dialog, "Line");
  line.click();
  expect(line.getAttribute("aria-pressed")).toBe("true");
  expect(pen.getAttribute("aria-pressed")).toBe("false");
  expect(pngCanvas.classList.contains("is-line")).toBe(true);
  expect(pngCanvas.classList.contains("is-pen")).toBe(false);
  expect([...dialog.querySelectorAll('[aria-label="Line width"]')].some((node) => !node.closest("[hidden]") && node.value === "8")).toBe(true);
  line.click();
  expect(line.getAttribute("aria-pressed")).toBe("false");
  expect(pngCanvas.classList.contains("is-line")).toBe(false);
  const bench = [...dialog.querySelectorAll(".pav-icon-bench")].find((node) => !node.closest("[hidden]"));
  expect(bench.firstElementChild.classList.contains("pav-icon-bench-tools")).toBe(true);
  expect(bench.lastElementChild).toBe(pngCanvas);
  const fileRow = visibleButton(dialog, "Load").closest(".pav-icon-bench-actions");
  expect(fileRow.contains(visibleButton(dialog, "Save"))).toBe(true);
  expect([...fileRow.querySelectorAll("button")].map((node) => node.textContent)).toEqual(["Load", "Save"]);
  expect(fileRow.parentElement.classList.contains("pav-icon-bench-section")).toBe(true);
  expect(dialog.querySelector(".pav-icon-toolsbar").hidden).toBe(true);
  const scale = [...dialog.querySelectorAll('[aria-label="Scale"]')].find((node) => !node.closest("[hidden]"));
  const scaleValue = [...dialog.querySelectorAll('[aria-label="Scale value"]')].find((node) => !node.closest("[hidden]"));
  expect(scale.type).toBe("range");
  expect(scale.step).toBe("0.01");
  expect(scaleValue.type).toBe("number");
  expect(scaleValue.step).toBe("0.01");
  const rotate = [...dialog.querySelectorAll('[aria-label="Rotate"]')].find((node) => !node.closest("[hidden]"));
  const rotateValue = [...dialog.querySelectorAll('[aria-label="Rotate degrees"]')].find((node) => !node.closest("[hidden]"));
  expect(rotate.type).toBe("range");
  expect(rotate.step).toBe("0.1");
  expect(rotateValue.type).toBe("number");
  expect(rotateValue.step).toBe("0.1");
  buttonNamed(dialog, "Font Awesome").click();
  expect(dialog.querySelector(".pav-module-search").closest("[hidden]")).toBeNull();
  expect(dialog.querySelector(".help-jump").hidden).toBe(false);
  dialog.querySelector(".pav-icon-close").click();
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(asked).toBe(0);
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("a recent PNG loads onto the canvas", async () => {
  const id = "ab".repeat(32);
  const html = `<img src="pav-asset:${id}" alt="">`;
  const parent = document.createElement("div");
  document.body.append(parent);
  const calls = [];
  const scaled = [];
  const drawn = [];
  const png = new Uint8Array([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  const origBitmap = globalThis.createImageBitmap;
  const origGetContext = HTMLCanvasElement.prototype.getContext;
  globalThis.createImageBitmap = async () => ({ width: 128, height: 64, close() {} });
  HTMLCanvasElement.prototype.getContext = function getContext() {
    return {
      canvas: this,
      clearRect() {},
      save() {},
      restore() {},
      translate() {},
      rotate() {},
      scale(...args) {
        scaled.push(args);
      },
      drawImage(...args) {
        drawn.push(args);
      },
      beginPath() {},
      clip() {},
      fillRect() {},
      set fillStyle(_value) {},
    };
  };
  const pending = openIconWizard(parent, {
    title: "Mail",
    current: '<i class="fa-solid fa-star"></i>',
    recent: [html],
    kindFor: () => "",
    readAsset: async (got) => {
      calls.push(got);
      return png;
    },
    confirm: async () => true,
  });
  try {
    const dialog = parent.querySelector("dialog");
    dialog.querySelector(".pav-icon-recent").click();
    await new Promise((resolve) => setTimeout(resolve, 0));
    expect(calls).toEqual([id]);
    expect(dialog.querySelector(".pav-icon-crumb-format").textContent).toBe("PNG");
    expect(dialog.querySelector(".pav-icon-square canvas.pav-icon-live")).not.toBeNull();
    expect(scaled.some((args) => args[0] === args[1] && args[0] !== 0)).toBe(true);
    expect(drawn.some((args) => args[3] === 128 && args[4] === 64)).toBe(true);
    dialog.querySelector(".pav-icon-close").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    globalThis.createImageBitmap = origBitmap;
    HTMLCanvasElement.prototype.getContext = origGetContext;
    parent.remove();
  }
});

test("Save writes the edited SVG and leaves the profile asset alone", async () => {
  const svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M0 0h24v24H0z"/></svg>';
  const parent = document.createElement("div");
  document.body.append(parent);
  const saved = [];
  const stored = [];
  let cancel = true;
  const pending = openIconWizard(parent, {
    title: "Mail",
    key: "nav.mail",
    current: '<i class="fa-solid fa-star"></i>',
    pickFile: async () => ({ text: svg }),
    saveFile: async (spec) => {
      saved.push(spec);
      if (cancel) {
        return null;
      }
      return "/tmp/nav.mail.svg";
    },
    storeSvg: async (text) => {
      stored.push(text);
      return { id: "ab".repeat(32) };
    },
    confirm: async () => true,
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "SVG").click();
  visibleButton(dialog, "Load").click();
  await flush();
  visibleButton(dialog, "Save").click();
  await flush();
  expect(saved).toHaveLength(1);
  expect(saved[0].kind).toBe("svg");
  expect(saved[0].name).toBe("nav.mail");
  expect(saved[0].text).toContain("<svg");
  expect(saved[0].text).toContain('viewBox="0 0 128 128"');
  expect(dialog.querySelector(".pav-icon-note").textContent).not.toBe("Saved.");
  expect(stored).toEqual([]);
  cancel = false;
  visibleButton(dialog, "Save").click();
  await flush();
  expect(dialog.querySelector(".pav-icon-note").textContent).toBe("Saved.");
  expect(stored).toEqual([]);
  dialog.querySelector(".pav-icon-close").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("Save writes the edited PNG and an empty canvas writes nothing", async () => {
  const png = new Uint8Array([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  const parent = document.createElement("div");
  document.body.append(parent);
  const saved = [];
  const stored = [];
  let asked = 0;
  const origBitmap = globalThis.createImageBitmap;
  const origGetContext = HTMLCanvasElement.prototype.getContext;
  const origToBlob = HTMLCanvasElement.prototype.toBlob;
  globalThis.createImageBitmap = async () => ({ width: 8, height: 8, close() {} });
  HTMLCanvasElement.prototype.getContext = function getContext() {
    return {
      canvas: this,
      clearRect() {},
      save() {},
      restore() {},
      translate() {},
      rotate() {},
      scale() {},
      drawImage() {},
      beginPath() {},
      arc() {},
      clip() {},
      fillRect() {},
      set fillStyle(_value) {},
    };
  };
  HTMLCanvasElement.prototype.toBlob = function toBlob(callback) {
    callback(new Blob([png], { type: "image/png" }));
  };
  const pending = openIconWizard(parent, {
    title: "Mail",
    key: "nav/mail",
    current: '<i class="fa-solid fa-star"></i>',
    pickFile: async () => ({ bytes: png, id: "cd".repeat(32) }),
    saveFile: async (spec) => {
      saved.push(spec);
      return "/tmp/nav-mail.png";
    },
    storePng: async (bytes) => {
      stored.push(bytes);
      return { id: "cd".repeat(32) };
    },
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  try {
    const dialog = parent.querySelector("dialog");
    buttonNamed(dialog, "PNG").click();
    visibleButton(dialog, "Save").click();
    await flush();
    expect(dialog.querySelector(".pav-icon-note").textContent).toBe("Load a PNG.");
    expect(saved).toEqual([]);
    visibleButton(dialog, "Load").click();
    await flush();
    visibleButton(dialog, "Save").click();
    await flush();
    await flush();
    expect(saved).toHaveLength(1);
    expect(saved[0].kind).toBe("png");
    expect(saved[0].name).toBe("nav/mail");
    expect(saved[0].bytes).toEqual(png);
    expect(dialog.querySelector(".pav-icon-note").textContent).toBe("Saved.");
    expect(stored).toEqual([]);
    dialog.querySelector(".pav-icon-close").click();
    await expect(pending).resolves.toBeNull();
    expect(asked).toBe(1);
  } finally {
    globalThis.createImageBitmap = origBitmap;
    HTMLCanvasElement.prototype.getContext = origGetContext;
    HTMLCanvasElement.prototype.toBlob = origToBlob;
    parent.remove();
  }
});

test("saveIconFile asks for a path and writes through the export commands", async () => {
  const calls = [];
  const png = new Uint8Array([1, 2, 3, 0]);
  const host = {
    dialog: {
      save: async (opts) => {
        calls.push(opts);
        return "/home/me/nav.mail.png";
      },
    },
  };
  const api = {
    exports: {
      writeBytes: async (body) => {
        calls.push(body);
        return { bytes: body.base64.length };
      },
      writeText: async (body) => {
        calls.push(body);
        return { bytes: body.text.length };
      },
    },
  };
  const path = await saveIconFile(host, api, { kind: "png", bytes: png, name: "nav.mail" });
  expect(path).toBe("/home/me/nav.mail.png");
  expect(calls[0]).toMatchObject({
    title: "Save PNG",
    defaultPath: "nav.mail.png",
    filters: [{ name: "PNG", extensions: ["png"] }],
  });
  expect(calls[1]).toEqual({ path: "/home/me/nav.mail.png", base64: bytesToBase64(png) });
  calls.length = 0;
  host.dialog.save = async () => null;
  expect(await saveIconFile(host, api, { kind: "svg", text: "<svg></svg>", name: "x" })).toBeNull();
  expect(calls).toEqual([]);
  host.dialog.save = async () => ["/tmp/a.svg"];
  expect(await saveIconFile(host, api, { kind: "svg", text: "<svg></svg>", name: "!!!" })).toBeNull();
  host.dialog.save = async (opts) => {
    calls.push(opts);
    return "/tmp/icon.svg";
  };
  expect(await saveIconFile(host, api, { kind: "svg", text: "<svg></svg>", name: "!!!" })).toBe("/tmp/icon.svg");
  expect(calls[0].defaultPath).toBe("icon.svg");
  expect(calls[1]).toEqual({ path: "/tmp/icon.svg", text: "<svg></svg>" });
  await expect(saveIconFile({}, api, { kind: "png", bytes: png, name: "a" })).rejects.toThrow("Save is not available.");
});

test("a PNG in a bar stays in a square", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "../public/styles/theme.css"), "utf8");
  const rule = css.match(/\.nav-buttons img\.icon\.fa-fw:not\(\.nav-mark\)[\s\S]*?\n\}/);
  expect(rule).not.toBeNull();
  expect(rule[0]).toContain("width: 1em");
  expect(rule[0]).toContain("height: 1em");
  expect(rule[0]).toContain("object-fit: contain");
  expect(rule[0]).not.toContain("1.25em");
});

test("icon format follows the snippet, and the roof mark stays on PNG", async () => {
  expect(iconFormat('<img src="pav-system:mark" alt="">')).toBe("png");
  expect(iconFormat('<i class="fa-solid fa-star"></i>')).toBe("fa");
  expect(iconFormat('<span class="material-symbols-outlined">inbox</span>')).toBe("other");
  expect(iconFormat('<span class="fa-layers"><i class="fa-solid fa-star"></i></span>')).toBe("custom");
  expect(iconFormat("")).toBe("fa");
  expect(iconFormatLabel("other")).toBe("Other Library");
  const parent = document.createElement("div");
  document.body.append(parent);
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "Mail",
    current: '<img src="pav-system:mark" alt="">',
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  const dialog = parent.querySelector("dialog");
  expect(dialog.querySelector('.pav-icon-mode[aria-pressed="true"]').textContent).toBe("PNG");
  expect(dialog.querySelector(".pav-icon-crumb-format").textContent).toBe("PNG");
  expect(dialog.querySelector(".pav-icon-square img").getAttribute("src")).toContain("mark");
  buttonNamed(dialog, "Font Awesome").click();
  expect(dialog.querySelector(".pav-icon-crumb-format").textContent).toBe("Font Awesome");
  expect(dialog.querySelector(".pav-icon-square img")).toBeNull();
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-star");
  buttonNamed(dialog, "PNG").click();
  expect(dialog.querySelector(".pav-icon-square img").getAttribute("src")).toContain("mark");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(0);
  parent.remove();
});

test("a Font Awesome search paints hits with the third toolbar", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const seen = [];
  const pending = openIconWizard(parent, {
    title: "Clock",
    current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
    search: async (body) => {
      seen.push(body.query);
      return { icons: [{ name: "clock", label: "Clock" }, { name: "alarm-clock", label: "Alarm Clock" }] };
    },
  });
  const dialog = parent.querySelector("dialog");
  const search = dialog.querySelector(".pav-module-search");
  search.value = "clock";
  search.dispatchEvent(new Event("input"));
  await waitSearch();
  expect(seen).toEqual(["clock"]);
  const hits = [...dialog.querySelectorAll(".pav-icon-hit")];
  expect(hits.map((node) => node.getAttribute("aria-label"))).toEqual(["Clock", "Alarm Clock"]);
  expect(hits.map((node) => node.querySelector(".pav-icon-hit-name").textContent)).toEqual(["Clock", "Alarm Clock"]);
  const grid = dialog.querySelector(".pav-icon-grid");
  expect(grid.style.getPropertyValue("--pav-icon-hit-size")).toBe("40px");
  grid.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(grid.style.getPropertyValue("--pav-icon-hit-size")).toBe("42px");
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1");
  expect(hits[0].querySelector("i").className).toContain("fa-clock");
  expect(hits[0].querySelector("i").className).toContain("fa-sharp-duotone");
  const style = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Style").querySelector("select");
  style.value = "thin";
  style.dispatchEvent(new Event("change"));
  const again = dialog.querySelector('.pav-icon-hit[aria-label="Clock"] i');
  expect(again.className).toContain("fa-thin");
  expect(again.className).toContain("fa-clock");
  expect(dialog.querySelector(".pav-icon-note").textContent).toBe("");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("a kit that cannot draw an icon leaves that hit out", async () => {
  const lookup = {
    library: {
      definitions: {
        fasds: { book: { iconName: "book" } },
      },
    },
    findIconDefinition({ prefix, iconName }) {
      return prefix === "fasds" && iconName === "book" ? { iconName } : null;
    },
  };
  expect(faIconKnown("sharp-duotone", "solid", "book")).toBe(true);
  expect(faIconKnown("sharp-duotone", "solid", "book", lookup)).toBe(true);
  expect(faIconKnown("sharp-duotone", "solid", "not-a-book", lookup)).toBe(false);
  expect(faIconKnown("sharp-duotone", "semibold", "book", lookup)).toBe(false);
  const previous = globalThis.FontAwesome;
  globalThis.FontAwesome = lookup;
  const parent = document.createElement("div");
  document.body.append(parent);
  try {
    const pending = openIconWizard(parent, {
      title: "Contacts",
      section: "Nav",
      key: "nav.contacts",
      current: '<i class="fa-sharp-duotone fa-solid fa-address-book"></i>',
      search: async () => ({
        icons: [
          { name: "book", label: "Book" },
          { name: "not-a-book", label: "Not a book" },
        ],
      }),
    });
    const dialog = parent.querySelector("dialog");
    expect(dialog.querySelector(".pav-icon-crumb-group").textContent).toBe("Nav");
    expect(dialog.querySelector(".pav-icon-crumb-name").value).toBe("Contacts");
    expect(dialog.querySelector(".pav-icon-crumb-key").textContent).toBe("nav.contacts");
    expect(dialog.querySelector(".pav-icon-crumb-format").textContent).toBe("Font Awesome");
    dialog.querySelector(".pav-module-search").dispatchEvent(new Event("input"));
    await waitSearch();
    expect([...dialog.querySelectorAll(".pav-icon-hit-name")].map((node) => node.textContent)).toEqual(["Book"]);
    buttonNamed(dialog, "Cancel").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    if (previous === undefined) {
      delete globalThis.FontAwesome;
    } else {
      globalThis.FontAwesome = previous;
    }
    parent.remove();
  }
});

test("a search shows an icon the kit draws in another family", async () => {
  const defs = {
    fas: { clock: { iconName: "clock" }, user: { iconName: "user" } },
    fasds: { star: { iconName: "star" } },
  };
  const fa = {
    library: { definitions: defs },
    findIconDefinition({ prefix, iconName }) {
      const bucket = defs[prefix];
      return bucket && bucket[iconName] ? bucket[iconName] : null;
    },
  };
  expect(faIconPlace("sharp-duotone", "solid", "clock", fa)).toEqual({ family: "classic", style: "solid" });
  expect(faIconPlace("sharp-duotone", "solid", "star", fa)).toEqual({ family: "sharp-duotone", style: "solid" });
  expect(faIconPlace("sharp-duotone", "solid", "missing", fa)).toBeNull();
  expect(faKitNames("user", fa)).toEqual(["user"]);
  expect(faKitNames("", {
    library: { definitions: new Map([["fab", new Map([["github", {}], ["git", {}]])]]) },
  })).toEqual(["github", "git"]);
  expect(faIconPlace("classic", "thin", "nope", { findIconDefinition() { return null; } })).toEqual({
    family: "classic",
    style: "thin",
  });
  const previous = globalThis.FontAwesome;
  globalThis.FontAwesome = fa;
  const parent = document.createElement("div");
  document.body.append(parent);
  const seen = [];
  let helped = 0;
  try {
    const pending = openIconWizard(parent, {
      title: "Star",
      current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
      onHelp() {
        helped += 1;
      },
      search: async (body) => {
        seen.push(body);
        if (body.query === "user") {
          return { icons: [] };
        }
        return { icons: [{ name: "clock", label: "Clock" }] };
      },
    });
    const dialog = parent.querySelector("dialog");
    const family = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Family").querySelector("select");
    expect(family.value).toBe("sharp-duotone");
    dialog.querySelector(".help-jump").click();
    expect(helped).toBe(1);
    const search = dialog.querySelector(".pav-module-search");
    search.value = "clock";
    search.dispatchEvent(new Event("input"));
    await waitSearch();
    expect(seen[0]).toMatchObject({ id: "fontawesome", query: "clock", limit: 200 });
    const clock = dialog.querySelector('.pav-icon-hit[aria-label="Clock"]');
    expect(clock.querySelector("i").className).toBe("fa-solid fa-clock");
    clock.click();
    expect(family.value).toBe("classic");
    expect(dialog.querySelector(".pav-icon-square i").className).toBe("fa-solid fa-clock");
    search.value = "user";
    search.dispatchEvent(new Event("input"));
    await waitSearch();
    const user = dialog.querySelector('.pav-icon-hit[aria-label="user"]');
    expect(user.querySelector("i").className).toBe("fa-solid fa-user");
    user.click();
    search.value = "clock";
    search.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true, cancelable: true }));
    expect(search.value).toBe("");
    expect(parent.querySelector("dialog")).not.toBeNull();
    buttonNamed(dialog, "Accept").click();
    await expect(pending).resolves.toEqual({ html: '<i class="fa-solid fa-user"></i>' });
  } finally {
    if (previous === undefined) {
      delete globalThis.FontAwesome;
    } else {
      globalThis.FontAwesome = previous;
    }
    parent.remove();
  }
});

test("a brand icon is drawn with fa-brands", async () => {
  const defs = {
    fasds: { star: { iconName: "star" } },
    fab: { github: { iconName: "github", prefix: "fab" } },
    fas: { clock: { iconName: "clock", prefix: "fas" } },
  };
  const fa = {
    library: { definitions: defs },
    findIconDefinition() {
      return { iconName: "loose" };
    },
  };
  expect(faIconPlace("sharp-duotone", "solid", "github", fa)).toEqual({ family: "brands", style: "" });
  expect(faIconPlace("sharp-duotone", "solid", "clock", fa)).toEqual({ family: "classic", style: "solid" });
  expect(faIconPlace("sharp-duotone", "solid", "star", fa)).toEqual({ family: "sharp-duotone", style: "solid" });
  const previous = globalThis.FontAwesome;
  globalThis.FontAwesome = fa;
  const parent = document.createElement("div");
  document.body.append(parent);
  try {
    const pending = openIconWizard(parent, {
      title: "Star",
      current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
      search: async () => ({
        icons: [
          { name: "github", label: "GitHub" },
          { name: "clock", label: "Clock" },
        ],
      }),
    });
    const dialog = parent.querySelector("dialog");
    const search = dialog.querySelector(".pav-module-search");
    search.value = "git";
    search.dispatchEvent(new Event("input"));
    await waitSearch();
    const github = dialog.querySelector('.pav-icon-hit[aria-label="GitHub"]');
    const clock = dialog.querySelector('.pav-icon-hit[aria-label="Clock"]');
    expect(github.querySelector("i").className).toBe("fa-brands fa-github");
    expect(clock.querySelector("i").className).toBe("fa-solid fa-clock");
    github.click();
    const family = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Family").querySelector("select");
    expect(family.value).toBe("brands");
    const style = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Style");
    expect(style.hidden).toBe(true);
    expect(dialog.querySelector(".pav-icon-square i").className).toBe("fa-brands fa-github");
    buttonNamed(dialog, "Accept").click();
    await expect(pending).resolves.toEqual({ html: '<i class="fa-brands fa-github"></i>' });
  } finally {
    if (previous === undefined) {
      delete globalThis.FontAwesome;
    } else {
      globalThis.FontAwesome = previous;
    }
    parent.remove();
  }
});

test("a catalog row marked brands is drawn with fa-brands", async () => {
  const fa = {
    library: { definitions: { fasds: { star: { iconName: "star" } } } },
    findIconDefinition() {
      return { iconName: "loose" };
    },
  };
  const previous = globalThis.FontAwesome;
  globalThis.FontAwesome = fa;
  const parent = document.createElement("div");
  document.body.append(parent);
  try {
    const pending = openIconWizard(parent, {
      title: "Star",
      current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
      search: async () => ({
        icons: [{ name: "facebook", label: "Facebook", family: "brands" }],
      }),
    });
    const dialog = parent.querySelector("dialog");
    const search = dialog.querySelector(".pav-module-search");
    search.value = "facebook";
    search.dispatchEvent(new Event("input"));
    await waitSearch();
    const hit = dialog.querySelector('.pav-icon-hit[aria-label="Facebook"]');
    expect(hit.querySelector("i").className).toBe("fa-brands fa-facebook");
    hit.click();
    const family = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Family").querySelector("select");
    expect(family.value).toBe("brands");
    buttonNamed(dialog, "Cancel").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    if (previous === undefined) {
      delete globalThis.FontAwesome;
    } else {
      globalThis.FontAwesome = previous;
    }
    parent.remove();
  }
});

test("a search waits half a second and does not overlap", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const seen = [];
  let release = () => {};
  const pending = openIconWizard(parent, {
    title: "Book",
    current: '<i class="fa-solid fa-star"></i>',
    search: async (body) => {
      seen.push(body.query);
      if (body.query === "book") {
        await new Promise((resolve) => {
          release = resolve;
        });
      }
      return { icons: [] };
    },
  });
  const dialog = parent.querySelector("dialog");
  const search = dialog.querySelector(".pav-module-search");
  search.value = "bo";
  search.dispatchEvent(new Event("input"));
  await new Promise((resolve) => setTimeout(resolve, 200));
  expect(seen).toEqual([]);
  search.value = "book";
  search.dispatchEvent(new Event("input"));
  await waitSearch();
  expect(seen).toEqual(["book"]);
  search.value = "books";
  search.dispatchEvent(new Event("input"));
  await waitSearch();
  expect(seen).toEqual(["book"]);
  release();
  await new Promise((resolve) => setTimeout(resolve, 200));
  expect(seen).toEqual(["book"]);
  await new Promise((resolve) => setTimeout(resolve, 450));
  expect(seen).toEqual(["book", "books"]);
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("family and style open the same list as flags", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  openIconWizard(parent, {
    title: "Star",
    current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
  });
  const dialog = parent.querySelector("dialog");
  const familyLabel = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Family");
  const family = familyLabel.querySelector("select");
  const trigger = familyLabel.querySelector("button.pav-icon-menu");
  expect(family.hidden).toBe(true);
  expect(trigger.querySelector(".pav-icon-caret")).not.toBeNull();
  expect(trigger.textContent).toBe([...family.options].find((option) => option.value === family.value).textContent);
  trigger.click();
  const open = [...dialog.querySelectorAll(".pav-icon-choice-menu")].filter((menu) => !menu.hidden);
  expect(open).toHaveLength(1);
  const row = [...open[0].querySelectorAll(".pav-icon-flag")].find((item) => item.dataset.value !== family.value);
  row.click();
  expect(family.value).toBe(row.dataset.value);
  expect(open[0].hidden).toBe(true);
  expect(trigger.textContent).toBe(row.querySelector(".pav-icon-flag-label").textContent);
  const flags = buttonNamed(dialog, "Flags");
  expect(flags.classList.contains("pav-icon-menu")).toBe(true);
  expect(flags.querySelector(".pav-icon-caret")).not.toBeNull();
  flags.click();
  expect(dialog.querySelector(".pav-icon-flag-menu").hidden).toBe(false);
  expect([...dialog.querySelectorAll(".pav-icon-choice-menu")].every((menu) => menu.hidden)).toBe(true);
  trigger.click();
  expect(dialog.querySelector(".pav-icon-flag-menu").hidden).toBe(true);
  expect([...dialog.querySelectorAll(".pav-icon-choice-menu")].filter((menu) => !menu.hidden)).toHaveLength(1);
  parent.remove();
});

test("flags keep fa-2x and fa-rotate-90 on the icon", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "Star",
    current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "Flags").click();
  const menu = dialog.querySelector(".pav-icon-flag-menu");
  menu.querySelector('[data-flag="fa-2x"]').click();
  menu.querySelector('[data-flag="fa-rotate-90"]').click();
  const icon = dialog.querySelector(".pav-icon-square i");
  expect(icon.className).toContain("fa-2x");
  expect(icon.className).toContain("fa-rotate-90");
  expect(icon.className).toContain("fa-sharp-duotone");
  const custom = [...dialog.querySelectorAll("button")].find((node) => node.textContent === "Open in Custom");
  expect(custom.hidden).toBe(true);
  menu.querySelector('[data-flag="fa-flip-horizontal"]').click();
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-flip-horizontal");
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-2x");
  expect(custom.hidden).toBe(false);
  custom.click();
  expect(dialog.querySelector(".pav-icon-square span").className).toContain("fa-rotate-90");
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-flip-horizontal");
  expect(dialog.querySelector(".pav-icon-square i").className).not.toContain("fa-rotate-90");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(1);
  parent.remove();
});

test("a flag keeps the open icon", async () => {
  expect(faChoiceFromHtml('<i class="fa-solid fa-clock"></i>')).toEqual({
    name: "clock",
    family: "classic",
    style: "solid",
    flags: [],
  });
  expect(faChoiceFromHtml('<i class="fa-solid fa-clock fa-2x fa-3x"></i>').flags).toEqual(["fa-3x"]);
  expect(faChoiceFromHtml('<i class="fa-sharp-duotone fa-solid fa-book fa-swap-opacity fa-border"></i>').flags).toEqual(["fa-swap-opacity", "fa-border"]);
  expect(faChoiceFromHtml('<i class="fa-brands fa-github"></i>')).toEqual({
    name: "github",
    family: "brands",
    flags: [],
  });
  expect(faChoiceFromHtml('<img src="pav-system:mark" alt="">')).toBeNull();
  expect(faChoiceFromHtml('<span class="fa-layers"><i class="fa-solid fa-star"></i></span>')).toBeNull();
  const parent = document.createElement("div");
  document.body.append(parent);
  let asked = 0;
  const boxes = [];
  const pending = openIconWizard(parent, {
    title: "Clock",
    current: '<i class="fa-sharp-duotone fa-solid fa-clock fa-lg" style="color: #800000"></i>',
    flagBox: { width: 240, height: 300 },
    onFlagBox(next) {
      boxes.push(next);
    },
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  const dialog = parent.querySelector("dialog");
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-clock");
  buttonNamed(dialog, "Flags").click();
  const menu = dialog.querySelector(".pav-icon-flag-menu");
  expect(menu.style.width).toBe("240px");
  expect(menu.style.height).toBe("300px");
  expect(menu.querySelector('[data-flag="fa-lg"]').getAttribute("aria-pressed")).toBe("true");
  expect(boxes).toEqual([]);
  menu.querySelector('[data-flag="fa-2x"]').click();
  menu.querySelector('[data-flag="fa-swap-opacity"]').click();
  const icon = dialog.querySelector(".pav-icon-square i");
  expect(icon.className).toContain("fa-clock");
  expect(icon.className).toContain("fa-swap-opacity");
  expect(icon.className).toContain("fa-sharp-duotone");
  expect(icon.className).toContain("fa-2x");
  expect(icon.className).not.toContain("fa-star");
  expect(icon.className).not.toContain("fa-lg");
  expect(icon.getAttribute("style") || "").toContain("#800000");
  expect(menu.querySelector('[data-flag="fa-lg"]').getAttribute("aria-pressed")).toBe("false");
  expect(menu.querySelector('[data-flag="fa-2x"]').getAttribute("aria-pressed")).toBe("true");
  const flagsBtn = buttonNamed(dialog, "Flags");
  expect(flagsBtn.querySelector(".pav-icon-menu-label").textContent).toBe("Flags (2)");
  menu.querySelector('[data-flag="fa-2x"]').click();
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-clock");
  expect(dialog.querySelector(".pav-icon-square i").className).toContain("fa-swap-opacity");
  expect(dialog.querySelector(".pav-icon-square i").className).not.toContain("fa-2x");
  expect(dialog.querySelector(".pav-icon-square i").className).not.toContain("fa-star");
  expect(flagsBtn.querySelector(".pav-icon-menu-label").textContent).toBe("Flags (1)");
  const clear = dialog.querySelector(".pav-icon-flag-clear");
  expect(clear.hidden).toBe(false);
  expect(clear.parentElement.classList.contains("pav-icon-flags")).toBe(true);
  expect(flagsBtn.nextElementSibling).toBe(clear);
  clear.click();
  expect(flagsBtn.querySelector(".pav-icon-menu-label").textContent).toBe("Flags");
  expect(dialog.querySelector(".pav-icon-flag-clear").hidden).toBe(true);
  expect(dialog.querySelector(".pav-icon-square i").className).not.toContain("fa-swap-opacity");
  expect(dialog.querySelector(".pav-icon-square i").className).not.toContain("fa-2x");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(1);
  parent.remove();
});

test("the wizard help icon is the nav Help icon", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, {
    title: "Help",
    icons: { "nav.help": '<i class="fa-sharp-duotone fa-solid fa-book"></i>' },
    confirm: async () => false,
  });
  const mark = parent.querySelector(".help-jump .icon");
  expect(mark).not.toBeNull();
  expect(mark.className).toContain("fa-book");
  expect(mark.dataset.iconKey).toBe("nav.help");
  parent.querySelector(".pav-icon-close").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("the result grid zoom does not edit the icon", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  let asked = 0;
  let seen = 0;
  const pending = openIconWizard(parent, {
    title: "Star",
    current: '<i class="fa-sharp-duotone fa-solid fa-star"></i>',
    resultZoom: 2,
    onResultZoom(next) {
      seen = next;
    },
    confirm: async () => {
      asked += 1;
      return false;
    },
  });
  const dialog = parent.querySelector("dialog");
  const grid = dialog.querySelector(".pav-icon-grid");
  expect(grid.style.getPropertyValue("--pav-icon-hit-size")).toBe("80px");
  grid.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, bubbles: true, cancelable: true }));
  expect(grid.style.getPropertyValue("--pav-icon-hit-size")).toBe("80px");
  grid.dispatchEvent(new WheelEvent("wheel", { deltaY: 120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(grid.style.getPropertyValue("--pav-icon-hit-size")).toBe("78px");
  expect(seen).toBe(1.95);
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(0);
  parent.remove();
});

test("family and style follow the loaded kit and the fallback is not cached as one", async () => {
  const previous = globalThis.FontAwesome;
  const kit = {
    library: {
      definitions: {
        fasds: { star: { iconName: "star" } },
        fajr: { star: { iconName: "star" } },
      },
    },
  };
  globalThis.FontAwesome = kit;
  const parent = document.createElement("div");
  document.body.append(parent);
  try {
    const first = faCatalog();
    expect(first.source).toBe("kit");
    expect(first.families.map((item) => item.id)).toEqual(["sharp-duotone", "jelly"]);
    expect(first.families[1].styles.map((item) => item.label)).toEqual(["Regular"]);
    kit.library.definitions.fas = { star: { iconName: "star" } };
    expect(faCatalog()).toBe(first);
    const pending = openIconWizard(parent, { title: "Star", current: '<i class="fa-solid fa-star"></i>' });
    const dialog = parent.querySelector("dialog");
    const family = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Family").querySelector("select");
    expect([...family.options].map((option) => option.textContent)).toEqual(faFamilyList(kit).map((item) => item.label));
    expect(family.value).toBe("classic");
    family.value = "jelly";
    family.dispatchEvent(new Event("change"));
    const style = [...dialog.querySelectorAll("label")].find((node) => node.firstChild && node.firstChild.textContent === "Style");
    expect(style.hidden).toBe(false);
    expect([...style.querySelector("select").options].map((option) => option.textContent)).toEqual(["Regular"]);
    family.value = "sharp-duotone";
    family.dispatchEvent(new Event("change"));
    const brands = faCatalog({ library: { definitions: new Map([["fab", new Map([["github", {}]])]]) } });
    expect(brands.families.map((item) => item.id)).toEqual(["brands"]);
    expect(faCatalog()).toBe(first);
    buttonNamed(dialog, "Cancel").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    if (previous === undefined) {
      delete globalThis.FontAwesome;
    } else {
      globalThis.FontAwesome = previous;
    }
    parent.remove();
  }
  const fallback = faCatalog();
  expect(fallback.source).toBe("fontawesome");
  expect(fallback.families.map((item) => item.id)).toEqual(["classic", "sharp", "duotone", "sharp-duotone", "brands"]);
  expect(fallback.families[0].styles.map((item) => item.id)).toEqual(["solid", "regular", "light", "thin"]);
});

test("icon search refreshes an empty catalog once", async () => {
  const calls = [];
  const search = createIconSearch({
    iconlib: {
      async search(body) {
        calls.push(["search", body.id, body.query, body.limit]);
        if (body.query === "facebook") {
          return { icons: [{ name: "facebook", label: "Facebook", family: "" }] };
        }
        if (body.query === "") {
          return { icons: [] };
        }
        return { icons: [{ name: "clock", label: "Clock" }] };
      },
      async refresh(body) {
        calls.push(["refresh", body.id]);
        return {};
      },
    },
  });
  const first = await search({ id: "fontawesome", query: "clock", limit: 80 });
  expect(first.icons[0].name).toBe("clock");
  expect(calls).toEqual([
    ["search", "fontawesome", "facebook", 5],
    ["refresh", "fontawesome"],
    ["search", "fontawesome", "clock", 80],
  ]);
  calls.length = 0;
  await search({ id: "fontawesome", query: "alarm", limit: 80 });
  expect(calls).toEqual([["search", "fontawesome", "alarm", 80]]);

  const cached = [];
  const ready = createIconSearch({
    iconlib: {
      async search(body) {
        cached.push(body.query);
        if (body.query === "facebook") {
          return { icons: [{ name: "facebook", label: "Facebook", family: "brands" }] };
        }
        return { icons: [{ name: "house", label: "House" }] };
      },
      async refresh() {
        throw new Error("should not refresh");
      },
    },
  });
  await ready({ id: "fontawesome", query: "house", limit: 80 });
  await ready({ id: "material", query: "home", limit: 80 });
  expect(cached).toEqual(["facebook", "house", "", "home"]);

  const skipped = [];
  const generic = createIconSearch({
    iconlib: {
      async search(body) {
        skipped.push(body.id);
        return { icons: [] };
      },
      async refresh() {
        throw new Error("should not refresh");
      },
    },
  });
  await generic({ id: "iconify", query: "clock", limit: 80 });
  expect(skipped).toEqual(["iconify"]);
});

test("Foundry does not preview on a keystroke", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, {
    title: "Mail",
    section: "Nav",
    key: "nav.mail",
    current: '<i class="fa-solid fa-star"></i>',
    defaultHtml: '<i class="fa-solid fa-star"></i>',
    smallChrome: true,
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "Custom").click();
  await Promise.resolve();
  const square = dialog.querySelector(".pav-icon-square");
  const before = square.innerHTML;
  const area = dialog.querySelector("textarea");
  area.value = '<i class="fa-solid fa-gear"></i>';
  area.dispatchEvent(new Event("input", { bubbles: true }));
  expect(square.innerHTML).toBe(before);
  buttonNamed(dialog, "Preview").click();
  expect(square.querySelector("i").className).toContain("fa-gear");
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("the wizard zooms on ctrl wheel and asks only after an edit", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const zooms = [];
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "Update",
    current: '<img src="pav-system:mark" alt="">',
    defaultHtml: '<i class="fa-solid fa-star"></i>',
    zoom: 1,
    onZoom(next) {
      zooms.push(next);
    },
    confirm: async () => {
      asked += 1;
      return false;
    },
  });
  const dialog = parent.querySelector("dialog");
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1");
  dialog.querySelector(".pav-icon-crumb-bar").dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1");
  expect(zooms).toEqual([]);
  dialog.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1.05");
  expect(zooms).toEqual([1.05]);
  applyIconWizardZoom(1.4);
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1.4");
  dialog.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1.45");
  expect(zooms).toEqual([1.05, 1.45]);
  dialog.querySelector(".pav-icon-close").click();
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(asked).toBe(0);
  expect(parent.querySelector("dialog")).toBeNull();
  await expect(pending).resolves.toBeNull();

  const again = openIconWizard(parent, {
    title: "Update",
    current: '<img src="pav-system:mark" alt="">',
    defaultHtml: '<i class="fa-solid fa-star"></i>',
    confirm: async () => {
      asked += 1;
      return asked >= 3;
    },
  });
  const second = parent.querySelector("dialog");
  buttonNamed(second, "Default").click();
  second.querySelector(".pav-icon-close").click();
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(asked).toBe(1);
  expect(parent.querySelector("dialog")).not.toBeNull();
  second.dispatchEvent(new MouseEvent("click", { bubbles: true, clientX: -1, clientY: -1 }));
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(asked).toBe(2);
  buttonNamed(second, "Cancel").click();
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(asked).toBe(3);
  await expect(again).resolves.toBeNull();
  parent.remove();
});

test("the tool column and the picture zoom apart from the Wizard", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const wizardZooms = [];
  const benchZooms = [];
  const editorZooms = [];
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "Mail",
    current: '<i class="fa-solid fa-star"></i>',
    defaultHtml: '<i class="fa-solid fa-star"></i>',
    zoom: 1,
    benchZoom: 1,
    editorZoom: 1,
    onZoom(next) {
      wizardZooms.push(next);
    },
    onBenchZoom(next) {
      benchZooms.push(next);
    },
    onEditorZoom(next) {
      editorZooms.push(next);
    },
    confirm: async () => {
      asked += 1;
      return true;
    },
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "PNG").click();
  const tools = [...dialog.querySelectorAll(".pav-icon-bench-tools")].find((node) => !node.closest("[hidden]"));
  const canvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
  const sections = [...tools.querySelectorAll(".pav-icon-bench-section")].filter((node) => !node.hidden);
  expect(sections.length).toBeGreaterThan(5);
  expect(tools.style.getPropertyValue("--pav-icon-bench-zoom")).toBe("1");
  expect(canvas.style.getPropertyValue("--pav-icon-editor-zoom")).toBe("1");
  tools.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(benchZooms).toEqual([1.05]);
  expect(wizardZooms).toEqual([]);
  expect(dialog.style.getPropertyValue("--pav-wizard-zoom")).toBe("1");
  expect(tools.style.getPropertyValue("--pav-icon-bench-zoom")).toBe("1.05");
  canvas.dispatchEvent(new WheelEvent("wheel", { deltaY: -120, ctrlKey: true, bubbles: true, cancelable: true }));
  expect(editorZooms).toEqual([1.05]);
  expect(wizardZooms).toEqual([]);
  expect(canvas.style.getPropertyValue("--pav-icon-editor-zoom")).toBe("1.05");
  const zoom = [...dialog.querySelectorAll("[data-editor-zoom]")].find((node) => node.getAttribute("aria-label") === "Zoom" && !node.closest("[hidden]"));
  expect(zoom.value).toBe("105");
  zoom.value = "150";
  zoom.dispatchEvent(new Event("input", { bubbles: true }));
  zoom.dispatchEvent(new Event("change", { bubbles: true }));
  expect(editorZooms).toEqual([1.05, 1.5, 1.5]);
  expect(canvas.style.getPropertyValue("--pav-icon-editor-zoom")).toBe("1.5");
  dialog.querySelector(".pav-icon-close").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(0);
  parent.remove();
});

test("pen, undo, and redo step through PNG pixels", async () => {
  const png = new Uint8Array([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  const parent = document.createElement("div");
  document.body.append(parent);
  const origBitmap = globalThis.createImageBitmap;
  const origGetContext = HTMLCanvasElement.prototype.getContext;
  const origToBlob = HTMLCanvasElement.prototype.toBlob;
  let pixels = new Uint8ClampedArray(128 * 128 * 4);
  globalThis.createImageBitmap = async () => ({ width: 128, height: 128, close() {} });
  HTMLCanvasElement.prototype.getContext = function getContext() {
    return {
      canvas: this,
      clearRect() {},
      save() {},
      restore() {},
      translate() {},
      rotate() {},
      scale() {},
      drawImage() {},
      beginPath() {},
      arc() {},
      clip() {},
      fillRect() {},
      set fillStyle(_value) {},
      getImageData() {
        return { data: pixels, width: 128, height: 128 };
      },
      putImageData(frame) {
        pixels = frame.data;
      },
    };
  };
  HTMLCanvasElement.prototype.toBlob = function toBlob(callback) {
    callback(new Blob([png], { type: "image/png" }));
  };
  const files = new Map();
  const history = createUndo({
    async put(id, bytes) {
      files.set(id, bytes.slice());
    },
    async get(id) {
      return files.get(id).slice();
    },
    async drop(ids) {
      for (const id of ids) {
        files.delete(id);
      }
    },
    save() {},
  });
  const pending = openIconWizard(parent, {
    title: "Mail",
    key: "nav.mail",
    current: '<i class="fa-solid fa-star"></i>',
    history,
    pickFile: async () => ({ bytes: png, id: "cd".repeat(32) }),
    confirm: async () => true,
  });
  try {
    const dialog = parent.querySelector("dialog");
    buttonNamed(dialog, "PNG").click();
    visibleButton(dialog, "Load").click();
    await flush();
    expect(visibleButton(dialog, "Undo")).toBeUndefined();
    expect(visibleButton(dialog, "Redo")).toBeUndefined();
    expect(history.view().canUndo).toBe(false);
    visibleButton(dialog, "Pen").click();
    const canvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
    canvas.dispatchEvent(new PointerEvent("pointerdown", { button: 0, clientX: 64, clientY: 64, pointerId: 1, bubbles: true }));
    canvas.dispatchEvent(new PointerEvent("pointerup", { button: 0, clientX: 64, clientY: 64, pointerId: 1, bubbles: true }));
    await flush();
    expect(pixels[(64 * 128 + 64) * 4 + 3]).toBe(255);
    expect(history.view().canUndo).toBe(true);
    expect(history.view().undoLabel).toBe("Pen");
    await history.undo();
    expect(history.view().canUndo).toBe(false);
    expect(history.view().canRedo).toBe(true);
    expect(history.view().redoLabel).toBe("Pen");
    canvas.dispatchEvent(new KeyboardEvent("keydown", { key: "Z", ctrlKey: true, shiftKey: true, bubbles: true, cancelable: true }));
    await flush();
    expect(history.view().canUndo).toBe(true);
    expect(history.view().canRedo).toBe(false);
    dialog.querySelector(".pav-icon-close").click();
    await expect(pending).resolves.toBeNull();
  } finally {
    globalThis.createImageBitmap = origBitmap;
    HTMLCanvasElement.prototype.getContext = origGetContext;
    HTMLCanvasElement.prototype.toBlob = origToBlob;
    parent.remove();
  }
});

test("the pen cursor is a circle the size of the point", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, {
    title: "Mail",
    current: '<i class="fa-solid fa-star"></i>',
    confirm: async () => true,
  });
  const dialog = parent.querySelector("dialog");
  buttonNamed(dialog, "PNG").click();
  const canvas = [...dialog.querySelectorAll(".pav-icon-canvas")].find((node) => !node.closest("[hidden]"));
  function stubRect(width) {
    canvas.getBoundingClientRect = () => ({
      left: 10,
      top: 20,
      width,
      height: width,
      right: 10 + width,
      bottom: 20 + width,
      x: 10,
      y: 20,
      toJSON() {},
    });
  }
  stubRect(256);
  visibleButton(dialog, "Pen").click();
  canvas.dispatchEvent(new PointerEvent("pointermove", { clientX: 40, clientY: 70, bubbles: true }));
  const ring = dialog.querySelector(".pav-icon-pen-cursor");
  expect(ring.hidden).toBe(false);
  expect(ring.style.width).toBe("16px");
  expect(ring.style.height).toBe("16px");
  expect(ring.style.left).toBe("32px");
  expect(ring.style.top).toBe("62px");
  const point = [...dialog.querySelectorAll('[aria-label="Point size"]')].find((node) => node.type === "range" && !node.closest("[hidden]"));
  point.value = "16";
  point.dispatchEvent(new Event("input", { bubbles: true }));
  expect(ring.style.width).toBe("32px");
  expect(ring.style.left).toBe("24px");
  stubRect(512);
  const zoom = [...dialog.querySelectorAll("[data-editor-zoom]")].find((node) => node.getAttribute("aria-label") === "Zoom" && !node.closest("[hidden]"));
  zoom.value = "200";
  zoom.dispatchEvent(new Event("input", { bubbles: true }));
  expect(ring.style.width).toBe("64px");
  const scale = [...dialog.querySelectorAll('[aria-label="Scale"]')].find((node) => node.type === "range" && !node.closest("[hidden]"));
  scale.value = "2";
  scale.dispatchEvent(new Event("input", { bubbles: true }));
  expect(ring.style.width).toBe("128px");
  canvas.dispatchEvent(new PointerEvent("pointerleave", { bubbles: true }));
  expect(ring.hidden).toBe(true);
  canvas.dispatchEvent(new PointerEvent("pointermove", { clientX: 40, clientY: 70, bubbles: true }));
  expect(ring.hidden).toBe(false);
  visibleButton(dialog, "Pen").click();
  expect(ring.hidden).toBe(true);
  expect(canvas.classList.contains("is-pen")).toBe(false);
  dialog.querySelector(".pav-icon-close").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
  expect(document.querySelector(".pav-icon-pen-cursor")).toBeNull();
});

test("an open Font Awesome icon is one search result", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const seen = [];
  let asked = 0;
  const pending = openIconWizard(parent, {
    title: "GitHub",
    current: '<i class="fa-brands fa-github"></i>',
    confirm: async () => {
      asked += 1;
      return true;
    },
    search: async (body) => {
      seen.push(body.query);
      return {
        icons: [
          { name: "github", label: "GitHub", family: "brands" },
          { name: "github-alt", label: "GitHub Alt", family: "brands" },
        ],
      };
    },
  });
  const dialog = parent.querySelector("dialog");
  const search = dialog.querySelector(".pav-module-search");
  expect(search.value).toBe("");
  let hits = [...dialog.querySelectorAll(".pav-icon-hit")];
  expect(hits).toHaveLength(1);
  expect(hits[0].getAttribute("aria-pressed")).toBe("true");
  expect(hits[0].querySelector(".pav-icon-hit-name").textContent).toBe("Github");
  expect(hits[0].querySelector("i").className).toBe("fa-brands fa-github");
  await flush();
  expect(seen).toEqual(["github"]);
  hits = [...dialog.querySelectorAll(".pav-icon-hit")];
  expect(hits).toHaveLength(1);
  expect(hits[0].querySelector(".pav-icon-hit-name").textContent).toBe("GitHub");
  expect(hits[0].getAttribute("aria-pressed")).toBe("true");
  search.value = "git";
  search.dispatchEvent(new Event("input"));
  await waitSearch();
  expect(seen).toEqual(["github", "git"]);
  expect([...dialog.querySelectorAll(".pav-icon-hit-name")].map((node) => node.textContent)).toEqual(["GitHub", "GitHub Alt"]);
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  expect(asked).toBe(0);
  parent.remove();
});

test("the chosen icon name shows without a search catalog", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, {
    title: "Contacts",
    current: '<i class="fa-solid fa-address-book"></i>',
  });
  const dialog = parent.querySelector("dialog");
  const hit = dialog.querySelector(".pav-icon-hit");
  expect(hit.querySelector(".pav-icon-hit-name").textContent).toBe("Address Book");
  expect(hit.querySelector("i").className).toContain("fa-address-book");
  expect(dialog.querySelector(".pav-module-search").value).toBe("");
  await flush();
  expect(dialog.querySelectorAll(".pav-icon-hit")).toHaveLength(1);
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});

test("no Font Awesome icon leaves the results empty", async () => {
  const parent = document.createElement("div");
  document.body.append(parent);
  const pending = openIconWizard(parent, { title: "Mail", current: "" });
  const dialog = parent.querySelector("dialog");
  expect(dialog.querySelectorAll(".pav-icon-hit")).toHaveLength(0);
  buttonNamed(dialog, "Cancel").click();
  await expect(pending).resolves.toBeNull();
  parent.remove();
});
