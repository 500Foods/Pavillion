/* Nav width, hamburger rails, and the tab-bar caret that hides the nav.
   The J Lock owns the bounds and the compact rule. */

import { wrapFilterCaret } from "../common/filter-strip.js";

export const NAV_MAX = 1000;
export const NAV_CELL_FALLBACK = 36;

export function barZoomOf(ui) {
  const zoom = ui && ui.zoom ? ui.zoom : {};
  const shell = Number(zoom.shell);
  const bars = Number(zoom.navButtons);
  const scale = (Number.isFinite(shell) ? shell : 1) * (Number.isFinite(bars) ? bars : 1);
  return scale > 0 ? scale : 1;
}

export function barCellPx(nav, zoom) {
  const bar = nav && nav.querySelector(":scope > .nav-buttons");
  const height = bar ? bar.getBoundingClientRect().height : 0;
  if (height > 0) {
    return height;
  }
  const scale = Number.isFinite(zoom) && zoom > 0 ? zoom : 1;
  return Math.max(16, Math.round(NAV_CELL_FALLBACK * scale));
}

export function railFits(width, count, cell) {
  if (!(count > 0)) {
    return true;
  }
  if (!(width > 0) || !(cell > 0)) {
    return true;
  }
  return width + 0.5 >= count * cell;
}

export function railsNeedCompact(width, topCount, bottomCount, cell) {
  return !railFits(width, topCount, cell) || !railFits(width, bottomCount, cell);
}

export function visibleRailCount(root, keys) {
  if (!root || !Array.isArray(keys)) {
    return 0;
  }
  let count = 0;
  for (const key of keys) {
    const button = root.querySelector(`[data-rail="${key}"]`);
    if (button && !button.hidden) {
      count += 1;
    }
  }
  return count;
}

function barsOf(nav) {
  const nodes = nav.querySelectorAll(":scope > .nav-buttons");
  return { top: nodes[0] || null, bottom: nodes[1] || null };
}

function ensureChrome(bar, side) {
  if (!bar) {
    return { toggle: null, menu: null };
  }
  const doc = bar.ownerDocument;
  let toggle = bar.querySelector(":scope > .nav-rail-toggle");
  if (!toggle) {
    toggle = doc.createElement("button");
    toggle.type = "button";
    toggle.className = "nav-rail-toggle";
    toggle.hidden = true;
    toggle.setAttribute("aria-expanded", "false");
    toggle.setAttribute("aria-haspopup", "true");
    toggle.setAttribute("aria-label", side === "bottom" ? "Tools" : "Sections");
    const icon = doc.createElement("i");
    icon.className = "icon fa-solid fa-bars";
    icon.setAttribute("data-icon-key", "ui.menu");
    icon.setAttribute("data-icon-definition", "fa-solid fa-bars");
    icon.setAttribute("aria-hidden", "true");
    toggle.append(icon);
    bar.append(toggle);
  }
  let menu = bar.querySelector(":scope > .nav-rail-menu");
  if (!menu) {
    menu = doc.createElement("div");
    menu.className = "nav-rail-menu";
    menu.hidden = true;
    menu.setAttribute("role", "menu");
    menu.setAttribute("aria-label", side === "bottom" ? "Tools" : "Sections");
    bar.append(menu);
  }
  return { toggle, menu };
}

function parkButtons(bar, menu, compact) {
  if (!bar || !menu) {
    return;
  }
  const buttons = [...bar.querySelectorAll("button[data-rail]")];
  if (compact) {
    for (const button of buttons) {
      button.dataset.pavTipSide = "right";
      menu.append(button);
    }
    return;
  }
  const toggle = bar.querySelector(":scope > .nav-rail-toggle");
  for (const button of buttons) {
    delete button.dataset.pavTipSide;
    if (toggle) {
      bar.insertBefore(button, toggle);
    } else {
      bar.append(button);
    }
  }
}

export function createNavRail(root, handlers) {
  const nav = root.querySelector("#nav");
  const caret = root.querySelector("#nav-toggle");
  const handle = root.querySelector("#nav-resize");
  if (!nav) {
    return {
      paint() {},
      closeMenus() {},
      liveMin() {
        return NAV_CELL_FALLBACK;
      },
      destroy() {},
    };
  }

  const found = barsOf(nav);
  const topChrome = ensureChrome(found.top, "top");
  const bottomChrome = ensureChrome(found.bottom, "bottom");
  let openMenu = null;

  function zoom() {
    return typeof handlers.zoom === "function" ? handlers.zoom() : 1;
  }

  function liveMin() {
    return barCellPx(nav, zoom());
  }

  function closeMenus() {
    for (const chrome of [topChrome, bottomChrome]) {
      if (!chrome.menu || !chrome.toggle) {
        continue;
      }
      chrome.menu.hidden = true;
      chrome.toggle.setAttribute("aria-expanded", "false");
    }
    openMenu = null;
  }

  function openOne(chrome) {
    closeMenus();
    if (!chrome.menu || !chrome.toggle) {
      return;
    }
    chrome.menu.hidden = false;
    chrome.toggle.setAttribute("aria-expanded", "true");
    openMenu = chrome;
    const first = chrome.menu.querySelector("button[data-rail]:not([hidden])");
    if (first) {
      first.focus();
    }
  }

  function paintCaret(hidden) {
    if (!caret) {
      return;
    }
    wrapFilterCaret(caret, caret.querySelector(".pav-filter-caret > :is(.icon, svg, i, img)"));
    caret.setAttribute("aria-pressed", hidden ? "false" : "true");
    const label = hidden ? "Show navigation" : "Hide navigation";
    caret.setAttribute("aria-label", label);
    caret.dataset.pavTip = label;
    if (typeof handlers.bindTip === "function") {
      handlers.bindTip(caret, label);
    }
  }

  function paintHidden(hidden, instant) {
    nav.classList.toggle("is-instant", instant === true);
    nav.classList.toggle("is-hidden", hidden === true);
    if (handle) {
      handle.hidden = hidden === true;
    }
    paintCaret(hidden === true);
    if (hidden) {
      closeMenus();
      nav.style.width = "0px";
    } else if (typeof handlers.width === "function") {
      nav.style.width = `${handlers.width()}px`;
    }
    if (instant === true) {
      const view = nav.ownerDocument.defaultView;
      if (view && typeof view.requestAnimationFrame === "function") {
        view.requestAnimationFrame(() => {
          nav.classList.remove("is-instant");
        });
      } else {
        nav.classList.remove("is-instant");
      }
    }
  }

  function paint(instant) {
    const hidden = typeof handlers.hidden === "function" ? handlers.hidden() === true : false;
    const width = typeof handlers.width === "function" ? handlers.width() : nav.getBoundingClientRect().width;
    const cell = liveMin();
    nav.style.setProperty("--pav-nav-cell", `${cell}px`);
    const rail = typeof handlers.rail === "function" ? handlers.rail() : { top: [], bottom: [] };
    const topCount = visibleRailCount(root, rail.top);
    const bottomCount = visibleRailCount(root, rail.bottom);
    const compact = !hidden && railsNeedCompact(width, topCount, bottomCount, cell);
    nav.classList.toggle("is-rail-compact", compact);
    if (!compact) {
      closeMenus();
    }
    for (const [bar, chrome, keys] of [
      [found.top, topChrome, rail.top],
      [found.bottom, bottomChrome, rail.bottom],
    ]) {
      if (!bar || !chrome.toggle || !chrome.menu) {
        continue;
      }
      parkButtons(bar, chrome.menu, compact);
      chrome.toggle.hidden = !compact;
      if (!compact) {
        chrome.menu.hidden = true;
      }
      for (const key of keys) {
        const button = root.querySelector(`[data-rail="${key}"]`);
        if (!button) {
          continue;
        }
        if (compact) {
          button.dataset.pavTipSide = "right";
          chrome.menu.append(button);
        } else {
          delete button.dataset.pavTipSide;
        }
      }
    }
    paintHidden(hidden, instant === true);
    if (typeof handlers.bindTip === "function") {
      for (const chrome of [topChrome, bottomChrome]) {
        if (chrome.toggle) {
          handlers.bindTip(chrome.toggle, chrome.toggle.getAttribute("aria-label") || "");
        }
      }
    }
  }

  function onToggleClick(event) {
    const toggle = event.currentTarget;
    const chrome = toggle === topChrome.toggle ? topChrome : bottomChrome;
    if (chrome.menu && chrome.menu.hidden === false) {
      closeMenus();
      toggle.focus();
      return;
    }
    openOne(chrome);
  }

  function onMenuClick(event) {
    const button = event.target instanceof Element ? event.target.closest("button[data-rail]") : null;
    if (button && !button.hidden) {
      closeMenus();
    }
  }

  function onDocPointer(event) {
    if (!openMenu || !openMenu.menu) {
      return;
    }
    const target = event.target;
    if (!(target instanceof Node)) {
      return;
    }
    if (openMenu.menu.contains(target) || (openMenu.toggle && openMenu.toggle.contains(target))) {
      return;
    }
    closeMenus();
  }

  function onDocKey(event) {
    if (event.key === "Escape" && openMenu) {
      event.preventDefault();
      const toggle = openMenu.toggle;
      closeMenus();
      if (toggle) {
        toggle.focus();
      }
    }
  }

  function onFocusOut(event) {
    if (!openMenu || !openMenu.menu) {
      return;
    }
    const next = event.relatedTarget;
    if (next instanceof Node && (openMenu.menu.contains(next) || (openMenu.toggle && openMenu.toggle.contains(next)))) {
      return;
    }
    closeMenus();
  }

  function onCaretClick() {
    if (typeof handlers.toggleHidden === "function") {
      handlers.toggleHidden();
    }
  }

  for (const chrome of [topChrome, bottomChrome]) {
    if (chrome.toggle) {
      chrome.toggle.addEventListener("click", onToggleClick);
    }
    if (chrome.menu) {
      chrome.menu.addEventListener("click", onMenuClick);
      chrome.menu.addEventListener("focusout", onFocusOut);
    }
  }
  if (caret) {
    caret.addEventListener("click", onCaretClick);
  }
  const doc = root.ownerDocument;
  doc.addEventListener("pointerdown", onDocPointer, true);
  doc.addEventListener("keydown", onDocKey);

  paint(true);

  return {
    paint,
    closeMenus,
    liveMin,
    destroy() {
      for (const chrome of [topChrome, bottomChrome]) {
        if (chrome.toggle) {
          chrome.toggle.removeEventListener("click", onToggleClick);
        }
        if (chrome.menu) {
          chrome.menu.removeEventListener("click", onMenuClick);
          chrome.menu.removeEventListener("focusout", onFocusOut);
        }
      }
      if (caret) {
        caret.removeEventListener("click", onCaretClick);
      }
      doc.removeEventListener("pointerdown", onDocPointer, true);
      doc.removeEventListener("keydown", onDocKey);
    },
  };
}
