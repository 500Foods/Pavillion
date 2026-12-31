import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test } from "vitest";

const styles = join(dirname(fileURLToPath(import.meta.url)), "../public/styles");

function variableNames(file) {
  const css = readFileSync(join(styles, file), "utf8");
  const found = new Set();
  for (const match of css.matchAll(/(--pav-[a-z0-9-]+)\s*:/g)) {
    found.add(match[1]);
  }
  return [...found].sort();
}

test("dark.css and light.css define the same variables", () => {
  const dark = variableNames("dark.css");
  const light = variableNames("light.css");
  expect(dark.length).toBeGreaterThan(0);
  expect(light).toEqual(dark);
  expect(readFileSync(join(styles, "dark.css"), "utf8")).toMatch(/--pav-table-header-pad-y:\s*calc\(0\.2em - 1\.5px\)/);
  expect(readFileSync(join(styles, "light.css"), "utf8")).toMatch(/--pav-table-header-pad-y:\s*calc\(0\.2em - 1\.5px\)/);
});

test("widgets.css only references variables", () => {
  const css = readFileSync(join(styles, "widgets.css"), "utf8");
  expect(css).not.toMatch(/#[0-9a-fA-F]{3,8}\b/);
  expect(css).not.toMatch(/rgba?\(/);
  expect(css).toMatch(/var\(--pav-tooltip-bg\)/);
  expect(css).toMatch(/var\(--pav-tooltip-border\)/);
  expect(css).toMatch(/filter:\s*var\(--pav-tooltip-shadow\)/);
  expect(css).toMatch(/data-side="left"/);
  expect(css).toMatch(/data-side="right"/);
  expect(css).toMatch(/var\(--pav-dialog-bg\)/);
  expect(css).toMatch(/var\(--pav-dialog-border\)/);
  expect(css).toMatch(/box-shadow:\s*var\(--pav-dialog-shadow\)/);
  expect(css).toMatch(/var\(--pav-dialog-radius\)/);
  expect(css).toMatch(/var\(--pav-dialog-button-radius\)/);
  expect(css).toMatch(/\.pav-icon-hit \{[^}]*gap:\s*8px/);
  expect(css).toMatch(/\.pav-icon-hit \{[^}]*margin:\s*10px/);
  expect(css).toMatch(/\.pav-icon-hit \{[^}]*padding:\s*20px/);
  expect(css).toMatch(/\.pav-icon-grid \{[^}]*gap:\s*0;/);
  expect(css).toMatch(/\.pav-icon-flag-menu \{[^}]*resize:\s*both/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*border-left:/);
  expect(css).toMatch(/\.pav-icon-crumb \{[\s\S]*?align-items:\s*center;/);
  expect(css).toMatch(/\.pav-icon-label-field \{[\s\S]*?align-self:\s*center;[\s\S]*?width:\s*18\.2rem;[\s\S]*?padding:\s*0\.3rem 0\.45rem;[\s\S]*?line-height:\s*1\.2;/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*padding:\s*0/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*box-sizing:\s*border-box/);
  expect(css).toMatch(/\.pav-icon-bar > \.pav-search \{[^}]*flex:\s*0 0 16rem/);
  expect(css).toMatch(/\.pav-icon-bar button:not\(\.pav-scroll-arrow\):where\(:not\(\.pav-search-glass\):not\(\.pav-search-clear\).*?:not\(\.help-jump\)\)/);
  expect(css).toMatch(/\.pav-icon-bar button\.help-jump \{[^}]*width:\s*var\(--pav-bar-cell\);/);
  expect(css).toMatch(/\.pav-icon-wizard \.button-bar \{[^}]*zoom:\s*calc\(var\(--pav-bar-zoom, 1\) \/ var\(--pav-wizard-zoom, 1\)\)/);
  expect(css).toMatch(/\.pav-icon-bench-tools \{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-icon-bench-tools \{[^}]*zoom:\s*calc\(var\(--pav-icon-bench-zoom, 1\) \/ var\(--pav-wizard-zoom, 1\)\)/);
  expect(css).toMatch(/\.pav-icon-canvas \{[^}]*zoom:\s*calc\(var\(--pav-icon-editor-zoom, 1\) \/ var\(--pav-wizard-zoom, 1\)\)/);
  expect(css).toMatch(/\.pav-icon-canvas \{[^}]*align-self:\s*flex-start/);
  expect(css).toMatch(/\.pav-icon-canvas \{[^}]*margin-top:\s*calc\(0\.75rem \* var\(--pav-wizard-zoom, 1\) \/ var\(--pav-icon-editor-zoom, 1\)\)/);
  expect(css).toMatch(/\.pav-icon-bench-tools \.pav-icon-field:has\(\.pav-icon-pair\) \{[^}]*width:\s*100%/);
  expect(css).toMatch(/\.pav-icon-bench-tools \.pav-icon-field \.clr-field \{[^}]*width:\s*auto/);
  expect(css).toMatch(/\.pav-icon-page\.pav-icon-bench \{[^}]*justify-content:\s*flex-start/);
  expect(css).toMatch(/\.pav-icon-bench-section \+ \.pav-icon-bench-section \{[^}]*border-top:/);
  expect(css).toMatch(/\.pav-icon-bench-section \{[^}]*padding:\s*0\.45rem/);
  expect(css).toMatch(/\.pav-icon-bench-actions > button \{[^}]*flex:\s*1 1 0/);
  expect(css).toMatch(/\.pav-icon-bench-tools \.pav-icon-pair \{[^}]*width:\s*100%/);
  expect(css).toMatch(/\.pav-icon-canvas\.is-pen \{[^}]*cursor:\s*none/);
  expect(css).toMatch(/\.pav-icon-pen-cursor \{[^}]*border-radius:\s*50%/);
  expect(css).toMatch(/\.pav-icon-pen-cursor \{[^}]*pointer-events:\s*none/);
  expect(css).toMatch(/\.pav-icon-pen-cursor \{[^}]*zoom:\s*calc\(1 \/ var\(--pav-wizard-zoom, 1\)\)/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \{[^}]*resize:\s*both/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \{[^}]*background:\s*var\(--pav-surface-workspace\)/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \{[^}]*color:\s*var\(--pav-text\)/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \{[^}]*color-scheme:\s*inherit/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \{[^}]*padding:\s*0/);
  expect(css).toMatch(/dialog\.pav-icon-wizard \.pav-icon-work \{[^}]*max-height:\s*none/);
  expect(css).toMatch(/\.pav-icon-close \{[^}]*color:\s*var\(--pav-text\)/);
  expect(css).toMatch(/\.pav-icon-wizard\.is-embedded \{[^}]*margin:\s*0;/);
  expect(css).toMatch(/\.pav-icon-square \{[^}]*font-size:\s*96px/);
  const preview = css.match(/\.pav-icon-square > \*,[\s\S]*?\n\}/);
  expect(preview[0]).toContain("height: 1em");
  expect(preview[0]).not.toContain("font-size");
  expect(css).toMatch(/\.pav-icon-pop \{[^}]*background:\s*var\(--pav-surface-canvas\)/);
  expect(css).toMatch(/\.pav-icon-pop \{[^}]*color:\s*var\(--pav-text\)/);
  expect(css).toMatch(/\.pav-icon-bar button\.pav-icon-menu \{[^}]*border-left:/);
  expect(css).toMatch(/\.pav-icon-flag:hover,\n\.pav-root \.pav-icon-flag:focus-visible \{[^}]*background:/);
  expect(css).not.toMatch(/\.pav-icon-flag\[aria-pressed="true"\] \{[^}]*background:/);
});

test("theme.css only references variables", () => {
  const css = readFileSync(join(styles, "theme.css"), "utf8");
  expect(css).not.toMatch(/#[0-9a-fA-F]{3,8}\b/);
  expect(css).not.toMatch(/rgba?\(/);
  expect(css).not.toMatch(/hsla?\(/);
  expect(css).not.toMatch(/--pav-bg\b/);
  expect(css).not.toMatch(/--pav-fg\b/);
  expect(css).not.toMatch(/--pav-muted\b/);
  expect(css).toMatch(/var\(--pav-text\)/);
  expect(css).not.toMatch(/#icons-search \{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-module-toolbar > button\.pav-labeled-action:has\(> :is\(\.icon, svg, i\)\),/);
  expect(css).toMatch(/\.pav-module-footer button\.pav-labeled-action:has\(> :is\(\.icon, svg, i\)\) \{\s*font-size: var\(--pav-bar-font-size\);\s*border-left:/);
  expect(css).toMatch(/#shortcuts-footer \.pav-module-nav button\.pav-labeled-action \{\s*border-left: 0;\s*border-right: 0;/);
  expect(css).toMatch(/\.pav-module-footer button\.pav-labeled-action :is\(\.icon, svg, i\) \{\s*position: static;/);
  expect(css).toMatch(/\.pav-module-footer button\.pav-labeled-action:has\(> :is\(\.icon, svg, i\)\)::after \{\s*content: none;/);
  expect(css).toMatch(/var\(--pav-surface-canvas\)/);
  expect(css).toMatch(/var\(--pav-status-error\)/);
  expect(css).toMatch(/var\(--pav-surface-scrim\)/);
  expect(css).toMatch(/var\(--pav-help-index-bg\)/);
  expect(css).toMatch(/var\(--pav-help-index-current\)/);
  expect(css).toMatch(/var\(--pav-help-content-bg\)/);
  expect(css).toMatch(/var\(--pav-help-content-heading\)/);
  expect(css).toMatch(/var\(--pav-help-code-bg\)/);
  expect(css).toMatch(/\.pav-color-host \.clr-picker \{[^}]*width: calc\(200px \* var\(--pav-color-zoom\)\)/);
  expect(css).toMatch(/\.nav-buttons button::after \{[^}]*height:\s*1em/);
  expect(css).toMatch(/\.tabs-nav-toggle \{[^}]*background:\s*transparent/);
  expect(css).toMatch(/\.nav-buttons button\.nav-rail-toggle \{[^}]*flex:\s*none/);
  expect(css).toMatch(/\.nav-buttons button\.nav-rail-toggle \{[^}]*width:\s*var\(--pav-nav-cell/);
  expect(css).toMatch(/\.pav-filter-chip::after \{\s*content: "";\s*width: 1em;\s*height: 1em;/);
  expect(css).toMatch(/--pav-radial-radius:\s*calc\(3\.864rem \* var\(--pav-radial-zoom\)\)/);
  expect(css).toMatch(/--pav-motion:\s*600ms/);
  expect(css).toMatch(/\.pav-filter-chip \{[\s\S]*?font-size:\s*calc\(\(var\(--pav-bar-icon-size\) - 4px\) \* var\(--pav-bar-zoom, 1\)\)/);
  expect(css).toMatch(/\.pav-filter-strip \{[\s\S]*?gap:\s*0;[\s\S]*?padding:\s*0;/);
  expect(css).toMatch(/\.pav-filter-chip \{[\s\S]*?padding:\s*8px 0;/);
  expect(css).toMatch(/\.pav-filter-chevron \{[\s\S]*?font-size:\s*calc\(\(var\(--pav-bar-icon-size\) - 4px\) \* var\(--pav-bar-zoom\)\)/);
  expect(css).toMatch(/\.pav-filter-panel\[aria-hidden="false"\] \{[\s\S]*?width:\s*calc\(var\(--pav-filter-width\) \+ \(1px \/ var\(--pav-bar-zoom, 1\)\)\);/);
  expect(css).toMatch(/\.help-filter-panel\[aria-hidden="false"\] \{[\s\S]*?width:\s*calc\(var\(--pav-help-filter-width\) \+ \(1px \/ var\(--pav-filter-zoom, 1\)\)\);/);
  expect(css).toMatch(/\.mail-filter-panel\[aria-hidden="false"\] \{[\s\S]*?width:\s*calc\(var\(--pav-help-filter-width\) \+ \(1px \/ var\(--pav-filter-zoom, 1\)\)\);/);
  expect(css).toMatch(/\.pav-module-toolbar > button\.pav-filter-chevron[\s\S]*?font-size:\s*calc\(\(var\(--pav-bar-icon-size\) - 4px\) \* var\(--pav-bar-zoom\)\)/);
  expect(css).toMatch(/\.pav-filter-line \{[\s\S]*?margin:\s*4px 0;/);
  expect(css).toMatch(/\.pav-root \.button-bar \{[\s\S]*?--pav-bar-cell:\s*calc\(var\(--pav-bar-icon-size\) \* var\(--pav-bar-zoom, 1\) \+ var\(--pav-bar-pad-y\) \* 2\);/);
  expect(css).toMatch(/\.pav-root \.button-bar \{[\s\S]*?height:\s*var\(--pav-bar-cell\);/);
  expect(css).toMatch(/\.pav-root \.tabs-history \{[\s\S]*?width:\s*var\(--pav-bar-cell\);/);
  expect(css).toMatch(/\.pav-root \.tabs-history\[aria-disabled="true"\] > \.icon \{\s*opacity:\s*0\.25;\s*filter:\s*grayscale\(1\);/);
  expect(css).toMatch(/\.pav-root \.tab-close \{[\s\S]*?width:\s*calc\(1rem \* var\(--pav-bar-zoom\)\);[\s\S]*?opacity:\s*0\.25;/);
  expect(css).toMatch(/\.pav-root \.tab-close:hover,[\s\S]*?\.pav-root \.tab-close:focus-visible \{[\s\S]*?opacity:\s*1;/);
  expect(css).not.toMatch(/\.pav-root \.tab-close \{[^}]*1\.9rem/);
  expect(css).not.toMatch(/\.pav-root \.tabs-history\[aria-disabled="true"\] \{\s*opacity:/);
  expect(css).toMatch(/\.pav-root \.help-jump \{[\s\S]*?width:\s*var\(--pav-bar-cell\);/);
  expect(css).toMatch(/\.pav-root \.pav-search-history-toggle,[\s\S]*?width:\s*var\(--pav-bar-cell\);/);
  expect(css).not.toMatch(/\.pav-root \.help-jump \{[^}]*2\.5rem/);
  expect(css).not.toMatch(/\.pav-root \.log-topbar input\[type="search"\] \{[^}]*border-right:/);
  expect(css).toMatch(/\.pav-module-toolbar \.pav-search \{[\s\S]*?border-left:\s*calc\(1px \/ var\(--pav-bar-zoom\)\) solid var\(--pav-border\);/);
  expect(css).toMatch(/\.pav-root \.log-topbar \.pav-search \{[\s\S]*?border-left:\s*calc\(1px \/ var\(--pav-bar-zoom\)\) solid var\(--pav-border\);/);
  expect(css).toMatch(/\.pav-search-glass,\n\.pav-root \.pav-search-clear \{[\s\S]*?font-size:\s*var\(--pav-bar-font-size\);/);
  expect(css).toMatch(/\.pav-module-toolbar \.pav-module-search \{[\s\S]*?height:\s*auto;/);
  expect(css).toMatch(/\.button-bar input:not\(\[type="checkbox"\]\)[\s\S]*?:not\(\.pav-icon-label-field\)[\s\S]*?height:\s*auto;/);
  expect(css).toMatch(/\.button-bar input\.pav-icon-label-field \{[\s\S]*?align-self:\s*center;/);
  expect(css).toMatch(/\.button-bar select \{[\s\S]*?height:\s*auto;/);
  expect(css).toMatch(/\.pav-root \.pav-radial-item:not\(:disabled\):hover,[\s\S]*?scale\(1\.25\)/);
  expect(css).not.toMatch(/\.pav-root \.pav-radial-item:hover,/);
  expect(css).toMatch(/\.pav-root \.pav-radial \{[\s\S]*?transform:\s*rotate\(-90deg\) scale\(0\.1\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial\.is-open \{[\s\S]*?transform:\s*rotate\(0deg\) scale\(1\);/);
  expect(css).toMatch(/transition:\s*opacity var\(--pav-motion\) ease, transform var\(--pav-motion\) ease/);
  expect(css).toMatch(/\.pav-root \.pav-radial-item\[aria-checked="true"\] \{[\s\S]*?box-shadow:\s*inset 0 0 0 2px var\(--pav-filter-text\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial-hint \{[\s\S]*?font-size:\s*calc\(\(1rem - 2px\) \* var\(--pav-radial-zoom\)\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial-hint \{[\s\S]*?white-space:\s*normal;/);
  expect(css).toMatch(/\.pav-root \.pav-radial-hint \{[\s\S]*?text-align:\s*center;/);
  expect(css).toMatch(/\.pav-root \.pav-radial-hint \{[\s\S]*?overflow-wrap:\s*break-word;/);
  expect(css).toMatch(/\.pav-root \.pav-radial-item \{[\s\S]*?font-size:\s*calc\(1rem \* var\(--pav-radial-zoom\)\);/);
  expect(css).toMatch(/\.nav-body:has\(> \[data-nav="mail"\]:not\(\[hidden\]\)\),[\s\S]*?\.nav-body:has\(> \[data-nav="contacts"\]:not\(\[hidden\]\)\) \{\s*padding:\s*0;/);
  expect(css).toMatch(/#mail-tree-filter-panel,[\s\S]*?#contacts-tree-filter-panel \{\s*zoom:\s*calc\(var\(--pav-bar-zoom, 1\) \/ var\(--pav-nav-body-zoom, 1\)\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial-hint \{[\s\S]*?pointer-events:\s*none;/);
  expect(css).toMatch(/\.pav-root \.pav-radial-disc \{[\s\S]*?width:\s*calc\(var\(--pav-radial-radius\) \* 2\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial-disc \{[\s\S]*?background:\s*var\(--pav-radial-bg\);/);
  expect(css).toMatch(/\.pav-root \.pav-radial-item:disabled :is\(\.icon, svg, img\) \{\s*opacity:\s*0\.45;/);
  const slot = css.match(/\.nav-buttons :is\(\.icon, svg, img\):not\(\.nav-mark\),[\s\S]*?\n\}/);
  expect(slot[0]).toContain("height: 1em");
  expect(slot[0]).toContain(".pav-filter-chip :is(.icon, svg)");
  expect(slot[0]).not.toContain("font-size");
});

test("the list toolbar path uses bar sizes and does not ellipsize names", () => {
  const css = readFileSync(join(styles, "theme.css"), "utf8");
  const path = css.match(/\.pav-root \.mail-toolbar-path \{[^}]*\}/)[0];
  const icon = css.match(/\.pav-root \.mail-toolbar-path-bit :is\(\.icon, svg, i\) \{[^}]*\}/)[0];
  const label = css.match(/\.pav-root \.mail-toolbar-path-label \{[^}]*\}/)[0];
  expect(path).toContain("font-size: var(--pav-bar-font-size);");
  expect(path).not.toContain("max-width: 18rem;");
  expect(icon).toContain("var(--pav-bar-icon-size)");
  expect(label).not.toContain("text-overflow: ellipsis;");
});

test("a pressed Contacts letter inverts", () => {
  const css = readFileSync(join(styles, "theme.css"), "utf8");
  const pressed = css.match(/\.pav-root \.letters\.contacts-letters button\[aria-pressed="true"\] \{[^}]*\}/)[0];
  expect(pressed).toContain("background: var(--pav-text);");
  expect(pressed).toContain("color: var(--pav-surface-canvas);");
});

test("a prompt dialog is wide enough for a long name", () => {
  const css = readFileSync(join(styles, "widgets.css"), "utf8");
  expect(css).toMatch(/\.pav-root \.pav-dialog-prompt \{\n  width: min\(36rem, calc\(100vw - 2rem\)\);/);
});

test("a tree label keeps descenders without growing the 32px row", () => {
  const css = readFileSync(join(styles, "tree.css"), "utf8");
  const text = css.match(/\.pav-root \.tree-row-text \{[^}]*\}/)[0];
  expect(text).toContain("padding-bottom: 0.2em;");
  expect(text).toContain("margin-bottom: -0.2em;");
  expect(text).toContain("text-overflow: ellipsis;");
});

test("K-Q14: the table never wraps its calc row, hides the horizontal bar, and pads the header by variable", () => {
  const css = readFileSync(join(styles, "theme.css"), "utf8");
  expect(css).toMatch(/\.tabulator-calcs-holder \{\n  overflow: hidden;\n  white-space: nowrap;/);
  expect(css).toMatch(/\.tabulator-tableholder \{[^}]*overflow-x: hidden;/);
  expect(css).toMatch(/\.tabulator-col \{[^}]*padding: var\(--pav-table-header-pad-y\) var\(--pav-table-header-pad-x\);/);
  expect(css).toMatch(/#icons-tree \{[^}]*--pav-icons-row:\s*48;/);
  expect(css).toMatch(/#icons-tree \.tabulator-tableholder \.tabulator-row:not\(\.tabulator-group\) \{[^}]*height:\s*calc\(var\(--pav-icons-row\) \* 1px\);/);
});

test("resize handles sit after their cell like Tabulator expects, and arrows pin right", () => {
  const css = readFileSync(join(styles, "theme.css"), "utf8");
  const handle = css.match(/\.pav-table \.tabulator-col-resize-handle \{[^}]*\}/)[0];
  expect(handle).toContain("position: relative;");
  expect(handle).toContain("display: inline-block;");
  expect(handle).not.toContain("absolute");
  expect(css).toMatch(/\.tabulator-col-sorter \{[^}]*margin-left: auto;/);
  expect(css).toMatch(/\.pav-root \.pav-table \.tabulator-col-title-holder \{\n  display: flex;\n  align-items: center;\n  gap: 2px;\n  flex: 1;\n  width: 100%;/);
  expect(css).toMatch(/\.tabulator-cell\.pav-col-center,\n\.pav-root \.pav-table \.tabulator-cell\.pav-col-check \{\n  justify-content: center;/);
  expect(css).not.toMatch(/\.tabulator-cell \{[^}]*padding: [0-9.]+rem/);
});
