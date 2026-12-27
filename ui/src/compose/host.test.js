/**
 * @vitest-environment jsdom
 */
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { expect, test } from "vitest";
import { appliedIcons, setAppliedIcons } from "../common/icons/registry.js";
import {
  composeChrome,
  composeFrameSrc,
  createComposeHost,
  dropPaintedIcons,
  paintedIcons,
  startComposeWarm,
  stopComposeWarm,
} from "./host.js";

test("dev loads compose.html from the page origin", () => {
  expect(composeFrameSrc()).toBe("compose.html");
});

test("composeChrome posts the composer footer on-screen height and icon", () => {
  // html-ok: static test fixture, not outside data.
  document.body.innerHTML = `
    <div class="pav-root" style="font-size:16px">
      <div class="mail-compose">
        <form>
          <div class="compose-body"></div>
          <div class="compose-actions button-bar pav-module-footer" style="zoom:1.25;font-size:14px;color:rgb(232,232,232);background-image:linear-gradient(160deg, rgb(22, 8, 8) 0%, rgb(0, 0, 0) 70%)">
            <button class="pav-labeled-action" style="padding-left:18px">
              <i class="icon" style="font-size:23px"></i>
              <span>Discard</span>
            </button>
          </div>
        </form>
      </div>
    </div>`;
  const root = document.querySelector(".pav-root");
  root.style.setProperty("--pav-border", "#333");
  root.style.setProperty("--pav-text-muted", "#9a9a9a");
  root.style.setProperty("--pav-bar-icon-size", "1.15rem");
  root.style.setProperty("--pav-bar-pad-x", "0.9rem");
  root.style.setProperty("--pav-bar-pad-y", "0.55rem");
  const wrap = document.querySelector(".compose-body");
  const bar = document.querySelector(".compose-actions");
  const icon = bar.querySelector(".icon");
  bar.getBoundingClientRect = () => ({ height: 50.75, width: 400, top: 0, left: 0, bottom: 50.75, right: 400, x: 0, y: 0 });
  Object.defineProperty(bar, "offsetHeight", { configurable: true, value: 41 });
  icon.getBoundingClientRect = () => ({ height: 28.75, width: 28.75, top: 0, left: 0, bottom: 28.75, right: 28.75, x: 0, y: 0 });
  const theme = composeChrome(document, wrap);
  expect(theme.height).toBe(50.75);
  expect(theme.icon).toBe(28.75);
  expect(theme.font).toBe(17.5);
  expect(theme.padX).toBe(22.5);
});

test("composeChrome scales a footer rect that missed the bar zoom", () => {
  // html-ok: static test fixture, not outside data.
  document.body.innerHTML = `
    <div class="pav-root" style="font-size:16px">
      <div class="mail-compose">
        <form>
          <div class="compose-body"></div>
          <div class="compose-actions button-bar pav-module-footer" style="zoom:1.25;font-size:14px;color:rgb(232,232,232);background-image:linear-gradient(160deg, rgb(22, 8, 8) 0%, rgb(0, 0, 0) 70%)">
            <button class="pav-labeled-action" style="padding-left:18px">
              <i class="icon" style="font-size:23px"></i>
              <span>Discard</span>
            </button>
          </div>
        </form>
      </div>
    </div>`;
  const root = document.querySelector(".pav-root");
  root.style.setProperty("--pav-border", "#333");
  root.style.setProperty("--pav-text-muted", "#9a9a9a");
  root.style.setProperty("--pav-bar-icon-size", "1.15rem");
  root.style.setProperty("--pav-bar-pad-x", "0.9rem");
  root.style.setProperty("--pav-bar-pad-y", "0.55rem");
  const wrap = document.querySelector(".compose-body");
  const bar = document.querySelector(".compose-actions");
  const icon = bar.querySelector(".icon");
  bar.getBoundingClientRect = () => ({ height: 41, width: 400, top: 0, left: 0, bottom: 41, right: 400, x: 0, y: 0 });
  Object.defineProperty(bar, "offsetHeight", { configurable: true, value: 41 });
  icon.getBoundingClientRect = () => ({ height: 23, width: 23, top: 0, left: 0, bottom: 23, right: 23, x: 0, y: 0 });
  Object.defineProperty(icon, "offsetHeight", { configurable: true, value: 23 });
  const theme = composeChrome(document, wrap);
  expect(theme.height).toBe(51.25);
  expect(theme.icon).toBe(28.75);
});

test("composeChrome sizes a hidden footer from Button bars CSS", () => {
  // html-ok: static test fixture, not outside data.
  document.body.innerHTML = `
    <div class="pav-root" style="font-size:16px">
      <div class="mail-compose" hidden>
        <form>
          <div class="compose-body"></div>
          <div class="compose-actions button-bar pav-module-footer" style="zoom:1.2;--pav-bar-zoom:1.2;font-size:14px;color:rgb(232,232,232);background-color:rgb(22, 8, 8)">
            <button class="pav-labeled-action" style="padding-left:18px">
              <i class="icon" style="font-size:22.08px"></i>
              <span>Discard</span>
            </button>
          </div>
        </form>
      </div>
    </div>`;
  const root = document.querySelector(".pav-root");
  root.style.setProperty("--pav-border", "#333");
  root.style.setProperty("--pav-text-muted", "#9a9a9a");
  root.style.setProperty("--pav-bar-icon-size", "1.15rem");
  root.style.setProperty("--pav-bar-zoom", "1.2");
  root.style.setProperty("--pav-bar-pad-x", "0.9rem");
  root.style.setProperty("--pav-bar-pad-y", "0.55rem");
  const wrap = document.querySelector(".compose-body");
  const bar = document.querySelector(".compose-actions");
  const icon = bar.querySelector(".icon");
  bar.getBoundingClientRect = () => ({ height: 0, width: 0, top: 0, left: 0, bottom: 0, right: 0, x: 0, y: 0 });
  Object.defineProperty(bar, "offsetHeight", { configurable: true, value: 0 });
  icon.getBoundingClientRect = () => ({ height: 0, width: 0, top: 0, left: 0, bottom: 0, right: 0, x: 0, y: 0 });
  Object.defineProperty(icon, "offsetHeight", { configurable: true, value: 0 });
  const theme = composeChrome(document, wrap);
  expect(theme.height).toBeCloseTo((22.08 + 8.8 * 2) * 1.2);
  expect(theme.icon).toBeCloseTo(22.08 * 1.2);
});

test("composeChrome reads the Signatures detail footer", () => {
  // html-ok: static test fixture, not outside data.
  document.body.innerHTML = `
    <div class="pav-root" style="font-size:16px">
      <div class="button-bar" id="other-bar" style="font-size:11px"></div>
      <div class="settings-detail">
        <div class="compose-body"></div>
        <div class="button-bar pav-module-footer pav-detail-footer" id="signatures-detail-footer" style="font-size:14px;color:rgb(232,232,232);background-color:rgb(22, 8, 8)">
          <button class="pav-labeled-action" style="padding-left:18px">
            <i class="icon" style="font-size:23px"></i>
            <span>Save</span>
          </button>
        </div>
      </div>
    </div>`;
  const root = document.querySelector(".pav-root");
  root.style.setProperty("--pav-border", "#333");
  root.style.setProperty("--pav-text-muted", "#9a9a9a");
  const wrap = document.querySelector(".compose-body");
  const bar = document.querySelector("#signatures-detail-footer");
  const icon = bar.querySelector(".icon");
  bar.getBoundingClientRect = () => ({ height: 36, width: 400, top: 0, left: 0, bottom: 36, right: 400, x: 0, y: 0 });
  Object.defineProperty(bar, "offsetHeight", { configurable: true, value: 36 });
  icon.getBoundingClientRect = () => ({ height: 18, width: 18, top: 0, left: 0, bottom: 18, right: 18, x: 0, y: 0 });
  Object.defineProperty(icon, "offsetHeight", { configurable: true, value: 18 });
  const theme = composeChrome(document, wrap);
  expect(theme.font).toBe(14);
  expect(theme.height).toBe(36);
});

test("paintedIcons posts a Classic Solid i when the kit is off", async () => {
  document.body.replaceChildren();
  dropPaintedIcons();
  const previous = window.FontAwesome;
  delete window.FontAwesome;
  try {
    const icons = await paintedIcons(document);
    expect(icons.bold).toMatch(/^<i\b/);
    expect(icons.bold).toContain("fa-bold");
    expect(icons.bold).not.toContain("data-icon-key");
  } finally {
    if (previous !== undefined) {
      window.FontAwesome = previous;
    }
  }
});

test("paintedIcons posts the kit SVG after the swap", async () => {
  document.body.replaceChildren();
  dropPaintedIcons();
  const previous = window.FontAwesome;
  window.FontAwesome = {
    dom: {
      async i2svg({ node }) {
        for (const child of [...node.children]) {
          const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
          svg.setAttribute("class", child.getAttribute("class") || "");
          svg.setAttribute("viewBox", "0 0 512 512");
          svg.setAttribute("data-prefix", "fas");
          svg.setAttribute("data-icon", "bold");
          svg.setAttribute("aria-hidden", "true");
          const path = document.createElementNS("http://www.w3.org/2000/svg", "path");
          path.setAttribute("d", "M0 0h24v24H0z");
          svg.append(path);
          child.replaceWith(svg);
        }
      },
    },
  };
  try {
    const icons = await paintedIcons(document);
    expect(icons.bold).toMatch(/^<svg\b/);
    expect(icons.bold).toContain("pav-key-mail.compose.se.bold");
    expect(icons.bold).not.toContain("data-prefix");
  } finally {
    if (previous === undefined) {
      delete window.FontAwesome;
    } else {
      window.FontAwesome = previous;
    }
  }
});

test("paintedIcons posts a Settings override", async () => {
  document.body.replaceChildren();
  dropPaintedIcons();
  const previousIcons = appliedIcons();
  const previousFa = window.FontAwesome;
  delete window.FontAwesome;
  setAppliedIcons({ "mail.compose.se.bold": '<i class="fa-solid fa-star"></i>' });
  try {
    const icons = await paintedIcons(document);
    expect(icons.bold).toContain("fa-star");
    expect(icons.bold).not.toContain("fa-bold");
  } finally {
    setAppliedIcons(previousIcons);
    if (previousFa !== undefined) {
      window.FontAwesome = previousFa;
    }
  }
});

test("paintedIcons keeps the painted set until the icons change", async () => {
  document.body.replaceChildren();
  dropPaintedIcons();
  const previous = window.FontAwesome;
  let swaps = 0;
  window.FontAwesome = {
    dom: {
      async i2svg({ node }) {
        swaps += 1;
        for (const child of [...node.children]) {
          const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
          svg.setAttribute("class", child.getAttribute("class") || "");
          svg.setAttribute("viewBox", "0 0 512 512");
          const path = document.createElementNS("http://www.w3.org/2000/svg", "path");
          path.setAttribute("d", "M0 0h24v24H0z");
          svg.append(path);
          child.replaceWith(svg);
        }
      },
    },
  };
  try {
    const first = await paintedIcons(document);
    const second = await paintedIcons(document);
    expect(second).toBe(first);
    expect(swaps).toBe(1);
    dropPaintedIcons();
    await paintedIcons(document);
    expect(swaps).toBe(2);
  } finally {
    dropPaintedIcons();
    if (previous === undefined) {
      delete window.FontAwesome;
    } else {
      window.FontAwesome = previous;
    }
  }
});

test("opening a composer yields when the body has no layout box", async () => {
  document.body.replaceChildren();
  stopComposeWarm();
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const wrap = document.createElement("div");
  wrap.className = "compose-body";
  root.append(wrap);
  const host = createComposeHost(wrap);
  root.hidden = true;
  root.hidden = false;
  await new Promise((resolve) => setTimeout(resolve, 0));
  expect(host.iframe.getAttribute("sandbox")).toBe("allow-scripts");
  host.destroy();
  stopComposeWarm();
});

test("a warm composer frame is adopted without a new iframe", () => {
  document.body.replaceChildren();
  stopComposeWarm();
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  startComposeWarm(document);
  const warm = root.querySelector("iframe.compose-frame");
  expect(warm).not.toBeNull();
  expect(root.querySelector(".compose-frame-hold").hidden).toBe(true);
  const wrap = document.createElement("div");
  wrap.className = "compose-body";
  root.append(wrap);
  const host = createComposeHost(wrap);
  expect(host.iframe).toBe(warm);
  expect(host.iframe.getAttribute("sandbox")).toBe("allow-scripts");
  expect(host.iframe.getAttribute("aria-label")).toBe("Body");
  host.destroy();
  stopComposeWarm();
});

test("the composer frame paints duotone layers", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "frame.css"), "utf8");
  expect(css).toMatch(/\.svg-inline--fa \.fa-secondary\s*\{[^}]*opacity:\s*var\(--fa-secondary-opacity,\s*0\.4\)/);
  expect(css).toMatch(/\.svg-inline--fa \.fa-primary\s*\{[^}]*opacity:\s*var\(--fa-primary-opacity,\s*1\)/);
});

test("the Signature list is not clipped by the editor toolbar", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "frame.css"), "utf8");
  expect(css).toMatch(/#compose-root \.sun-editor \.se-toolbar \{[^}]*overflow:\s*visible;/);
  expect(css).toMatch(/#compose-root \.compose-signature-list \{[^}]*z-index:\s*20;/);
});

test("the pinned status bar keeps the Button bars size", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "frame.css"), "utf8");
  expect(css).toMatch(/#compose-root > \.se-status-bar \{[^}]*height:\s*var\(--compose-bar-height/);
  expect(css).toMatch(/#compose-root > \.se-status-bar \{[^}]*white-space:\s*nowrap;/);
  expect(css).toMatch(/#compose-root > \.se-status-bar \.se-navigation \{[^}]*white-space:\s*nowrap;/);
});

test("the pictured quote host is not CSS-zoomed", () => {
  const css = readFileSync(join(dirname(fileURLToPath(import.meta.url)), "frame.css"), "utf8");
  expect(css).toMatch(/\.compose-quote-text \{[^}]*zoom:\s*var\(--compose-body-zoom/);
  expect(css).not.toMatch(/\.compose-quote \{[^}]*zoom:\s*var\(--compose-body-zoom/);
  expect(css).toMatch(/#compose-root > \.compose-quote \{[^}]*overflow:\s*hidden;/);
});
