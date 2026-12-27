/* D-10 module bar convention (D-UI.md): every module has a module toolbar
   (title left, actions, search right, buttons right of search) and a
   module footer (navigator under the list; record actions under the detail).
   DOM built with textContent; look on --pav-* in theme.css. */

import { appliedIcons, iconNode } from "./icons/registry.js";
import { exportMenuItems, settingsMenuItems } from "./list-export.js";

function iconClassName(specIcon) {
  const text = typeof specIcon === "string" ? specIcon.trim() : "";
  if (text === "") {
    return "";
  }
  const full = text.split(/\s+/).some((part) => (
    part === "fa-solid" || part === "fa-regular" || part === "fa-light" || part === "fa-thin"
    || part === "fa-sharp" || part === "fa-sharp-duotone" || part === "fa-brands" || part === "fa-duotone"
  ));
  const base = full ? `icon ${text}` : `icon fa-solid ${text}`;
  return base.split(/\s+/).includes("fa-fw") ? base : `${base} fa-fw`;
}

function iconButton(spec, documentRef) {
  const button = documentRef.createElement("button");
  button.type = "button";
  if (spec.id) {
    button.id = spec.id;
  }
  if (spec.action) {
    button.dataset.moduleAction = spec.action;
  }
  button.dataset.pavTip = spec.label;
  button.setAttribute("aria-label", spec.label);
  if (spec.className) {
    button.className = spec.className;
  }
  if (spec.text) {
    button.classList.add("pav-labeled-action");
  }
  if (spec.iconKey) {
    const icon = iconNode(spec.iconKey, { icons: appliedIcons(), documentRef });
    icon.draggable = false;
    button.append(icon);
  } else if (spec.icon) {
    const icon = documentRef.createElement("i");
    icon.className = iconClassName(spec.icon);
    icon.setAttribute("aria-hidden", "true");
    button.append(icon);
  }
  if (spec.text) {
    const label = documentRef.createElement("span");
    label.className = "pav-action-label";
    label.textContent = spec.text;
    button.append(label);
  }
  if (typeof spec.onClick === "function") {
    button.addEventListener("click", (event) => spec.onClick(event));
  }
  return button;
}

export const REFRESH = { action: "refresh", iconKey: "module.refresh", label: "Refresh" };

export const NAV_BUTTONS = [
  { action: "first", iconKey: "module.first", label: "First" },
  { action: "prev", iconKey: "module.prev", label: "Previous" },
  { action: "next", iconKey: "module.next", label: "Next" },
  { action: "last", iconKey: "module.last", label: "Last" },
];

const DB_LEFT = [
  { action: "first", iconKey: "module.first", label: "First record", step: true },
  { action: "pagePrev", iconKey: "module.pagePrev", label: "Previous page", step: true },
  { action: "prev", iconKey: "module.prev", label: "Previous record", step: true },
];

const DB_MID = [
  { action: "refresh", iconKey: "module.refresh", label: "Reload" },
  { action: "add", iconKey: "module.add", label: "Add", record: true },
  { action: "clone", iconKey: "module.clone", label: "Clone", record: true },
  { action: "delete", iconKey: "module.delete", label: "Delete", record: true },
  { action: "export", iconKey: "module.export", label: "Export", record: true },
  { action: "settings", iconKey: "module.settings", label: "Settings", record: true },
];

const DB_RIGHT = [
  { action: "next", iconKey: "module.next", label: "Next record", step: true },
  { action: "pageNext", iconKey: "module.pageNext", label: "Next page", step: true },
  { action: "last", iconKey: "module.last", label: "Last record", step: true },
];

function navGap(documentRef) {
  const gap = documentRef.createElement("span");
  gap.className = "pav-nav-gap";
  gap.setAttribute("aria-hidden", "true");
  return gap;
}

function spinReload(button, documentRef, onRefresh) {
  button.addEventListener("click", (event) => {
    spinOnce(button, documentRef);
    if (typeof onRefresh === "function") {
      onRefresh(event);
    }
  });
  button.addEventListener("animationend", () => button.classList.remove("is-spinning"));
}

// Every tabview has the same slots. Missing handlers stay visibly unavailable.
export function dbNavigator({ noun, actions, menu, onExport, canAdd, hideNever, ...options }, documentRef = globalThis.document) {
  const bar = documentRef.createElement("div");
  bar.className = "button-bar pav-module-footer pav-navigator";
  bar.setAttribute("role", "toolbar");
  bar.setAttribute("aria-label", options.label || "Module actions");
  if (canAdd === true) {
    bar.dataset.canAdd = "true";
  }
  const nav = documentRef.createElement("span");
  nav.className = "pav-module-nav";
  const records = actions || {};
  const popup = menu && typeof menu.open === "function" ? menu : { open() {} };

  function addStep(spec) {
    const button = iconButton({
      ...spec,
      onClick: () => {
        if (typeof options.onNav === "function") {
          options.onNav(spec.action);
        }
      },
    }, documentRef);
    button.dataset.step = spec.action;
    nav.append(button);
  }

  for (const spec of DB_LEFT) {
    addStep(spec);
  }
  nav.append(navGap(documentRef));
  function addMid(spec) {
    if (spec.action === "refresh") {
      const button = iconButton(spec, documentRef);
      spinReload(button, documentRef, options.onRefresh);
      nav.append(button);
      return;
    }
    if (spec.action === "export") {
      const handler = records.export;
      const button = iconButton({
        ...spec,
        ...handler,
        onClick: (event) => {
          popup.open(button, exportMenuItems((format) => {
            if (typeof onExport === "function") {
              onExport(format);
            } else if (typeof handler?.onClick === "function") {
              handler.onClick(format, event);
            }
          }));
        },
      }, documentRef);
      button.setAttribute("aria-haspopup", "menu");
      if (!onExport && !handler?.onClick) {
        button.disabled = true;
        button.dataset.unavailable = "true";
      }
      nav.append(button);
      return;
    }
    if (spec.action === "settings") {
      const button = iconButton({
        ...spec,
        onClick: () => popup.open(button, settingsMenuItems()),
      }, documentRef);
      button.setAttribute("aria-haspopup", "menu");
      nav.append(button);
      return;
    }
    const handler = spec.onClick ? spec : records[spec.action];
    if (hideNever === true && !handler?.onClick && !spec.onClick) {
      return;
    }
    const button = iconButton({ ...spec, ...handler }, documentRef);
    if (!spec.onClick && !handler?.onClick) {
      button.disabled = true;
      button.dataset.unavailable = "true";
    }
    nav.append(button);
  }

  if (Array.isArray(options.middle)) {
    for (const spec of options.middle) {
      addMid(spec);
    }
  } else {
    for (const spec of DB_MID) {
      addMid(spec);
    }
  }
  nav.append(navGap(documentRef));
  for (const spec of DB_RIGHT) {
    addStep(spec);
  }
  bar.append(nav);
  if (options.end?.length) {
    bar.append(footerEnd(options.end, documentRef));
  }
  return bar;
}

/* options: { title, label, actions: [spec], tools: [spec] (right side, before search), search: { label, placeholder,
   onInput(value) }, after: [spec] }. Returns the bar element. */
export function moduleToolbar(options, documentRef = globalThis.document) {
  const bar = documentRef.createElement("div");
  bar.className = "button-bar pav-module-toolbar";
  bar.setAttribute("role", "toolbar");
  bar.setAttribute("aria-label", options.label || options.title || "");
  const title = documentRef.createElement("span");
  title.className = "pav-module-title";
  title.textContent = options.title || "";
  if (options.iconKey) {
    const icon = iconNode(options.iconKey, { icons: appliedIcons(), documentRef });
    if (icon) {
      title.prepend(icon);
    }
  }
  bar.append(title);
  for (const spec of options.actions || []) {
    bar.append(iconButton(spec, documentRef));
  }
  const spacer = documentRef.createElement("span");
  spacer.className = "pav-module-spacer";
  bar.append(spacer);
  for (const spec of options.tools || []) {
    bar.append(iconButton(spec, documentRef));
  }
  if (options.search) {
    const input = documentRef.createElement("input");
    input.type = "search";
    input.className = "pav-module-search";
    if (options.search.id) {
      input.id = options.search.id;
    }
    input.setAttribute("aria-label", options.search.label || "Search");
    input.placeholder = options.search.placeholder || options.search.label || "Search";
    input.spellcheck = false;
    input.autocomplete = "off";
    const fire = () => options.search.onInput && options.search.onInput(input.value);
    input.addEventListener("input", fire);
    input.addEventListener("keydown", (event) => {
      if (event.key === "Escape" && input.value !== "") {
        input.value = "";
        fire();
      }
    });
    bar.append(input);
  }
  for (const spec of options.after || []) {
    bar.append(iconButton(spec, documentRef));
  }
  return bar;
}

/* D-UI module footer: one 360° spin per Refresh click (class is-spinning,
   removed on animationend; a click mid-spin restarts it). No spin under
   prefers-reduced-motion. */
export function reducedMotion(documentRef = globalThis.document) {
  const view = documentRef.defaultView;
  return Boolean(view && typeof view.matchMedia === "function" && view.matchMedia("(prefers-reduced-motion: reduce)").matches);
}

export function restartButtonAnimation(button, className, documentRef = button.ownerDocument) {
  button.classList.remove(className);
  if (reducedMotion(documentRef)) {
    return false;
  }
  void button.offsetWidth; /* reflow, so a re-added class restarts the keyframes */
  button.classList.add(className);
  return true;
}

export function spinOnce(button, documentRef = globalThis.document) {
  return restartButtonAnimation(button, "is-spinning", documentRef);
}

/* options: { label, noun ("account": "First account"), onRefresh, onNav(action) (omit: no navigator),
   end: [spec] }. Refresh is always the first button. */
export function moduleFooter(options, documentRef = globalThis.document) {
  const bar = documentRef.createElement("div");
  bar.className = "button-bar pav-module-footer";
  bar.setAttribute("role", "toolbar");
  bar.setAttribute("aria-label", options.label || "Module actions");
  const nav = documentRef.createElement("span");
  nav.className = "pav-module-nav";
  const refresh = iconButton({
    ...REFRESH,
    onClick: (event) => {
      spinOnce(refresh, documentRef);
      if (typeof options.onRefresh === "function") {
        options.onRefresh(event);
      }
    },
  }, documentRef);
  refresh.addEventListener("animationend", () => refresh.classList.remove("is-spinning"));
  nav.append(refresh);
  if (typeof options.onNav === "function") {
    for (const spec of options.records ? DB_BUTTONS : NAV_BUTTONS) {
      const standalone = spec.action.startsWith("page") || spec.action === "export";
      const label = options.noun && !standalone ? `${spec.label} ${options.noun}` : spec.label;
      if (spec.record) {
        const handler = options.records[spec.action];
        const button = iconButton({ ...spec, label, ...handler }, documentRef);
        if (!handler?.onClick) {
          button.disabled = true;
          button.dataset.unavailable = "true";
        }
        nav.append(button);
        continue;
      }
      const button = iconButton({ ...spec, label, onClick: () => options.onNav(spec.action) }, documentRef);
      button.dataset.step = spec.action;
      nav.append(button);
    }
  }
  if (options.onOptions) {
    const button = iconButton({
      action: "options", iconKey: "table.options", label: "Table options",
      onClick: () => options.onOptions(button),
    }, documentRef);
    button.setAttribute("aria-haspopup", "menu");
    nav.append(button);
  }
  bar.append(nav);
  if (options.centerNav) bar.classList.add("pav-navigator");
  if (options.end?.length) bar.append(footerEnd(options.end, documentRef));
  return bar;
}

function footerEnd(actions, documentRef) {
  const end = documentRef.createElement("span");
  end.className = "pav-module-footer-end";
  for (const spec of actions) {
    end.append(iconButton(spec, documentRef));
  }
  return end;
}

export function detailFooter({ actions, end }, documentRef = globalThis.document) {
  const bar = documentRef.createElement("div");
  bar.className = "button-bar pav-module-footer pav-detail-footer";
  for (const action of actions || []) {
    bar.append(iconButton(action, documentRef));
  }
  if (end?.length) {
    bar.append(footerEnd(end, documentRef));
  }
  return bar;
}

/* Enable the navigator for ids (display order) and the current id. */
export function navState(ids, currentId) {
  const index = ids.indexOf(currentId);
  const count = ids.length;
  return {
    first: count > 0 && index !== 0,
    prev: count > 0 && index > 0,
    next: count > 0 && index < count - 1,
    last: count > 0 && index !== count - 1,
  };
}

export function paintFooterNav(bar, ids, currentId) {
  const state = navState(ids, currentId);
  state.pagePrev = state.prev;
  state.pageNext = state.next;
  for (const button of bar.querySelectorAll("button[data-step]")) {
    button.disabled = !state[button.dataset.step];
  }
  if (bar.classList.contains("pav-navigator")) {
    const canAdd = bar.dataset.canAdd === "true";
    const hasRows = ids.length > 0;
    for (const button of bar.querySelectorAll(".pav-module-nav button:not([data-unavailable])")) {
      const action = button.dataset.moduleAction;
      if (action === "export") button.disabled = !hasRows;
      if (action === "settings") button.disabled = !hasRows && !canAdd;
      if (action === "clone" || action === "delete") button.disabled = !ids.includes(currentId);
    }
  }
}

/* Title at the left. Only a filter chevron, and its separator, may sit
   before it (Andrew, 2026-12-26). */
export function placeBarTitle(bar) {
  if (!bar) {
    return bar;
  }
  const title = bar.querySelector(":scope > .pav-module-title, :scope > .settings-bar-title");
  if (!title) {
    return bar;
  }
  const chevron = bar.querySelector(":scope > .pav-filter-chevron");
  const separator = bar.querySelector(":scope > .help-filter-separator");
  bar.prepend(title);
  if (separator) {
    bar.prepend(separator);
  }
  if (chevron) {
    bar.prepend(chevron);
  }
  return bar;
}

/* Mount a built bar into a host already in the page markup. The host keeps
   its own children (a Help jump, debug buttons) after the built items, and
   stays the .button-bar element, so Button bars zoom (applied to the markup
   at mount) reaches it. Returns the host, or the bar when there is none. */
export function mountBar(host, bar) {
  if (!host) {
    return bar;
  }
  host.classList.add(...bar.classList);
  for (const name of ["role", "aria-label"]) {
    if (!host.hasAttribute(name) && bar.hasAttribute(name)) {
      host.setAttribute(name, bar.getAttribute(name));
    }
  }
  for (const attr of bar.attributes) {
    if (attr.name.startsWith("data-") && !host.hasAttribute(attr.name)) {
      host.setAttribute(attr.name, attr.value);
    }
  }
  const incomingTitle = bar.querySelector(":scope > .pav-module-title");
  const hostTitle = host.querySelector(":scope > .pav-module-title, :scope > .settings-bar-title");
  if (incomingTitle && hostTitle) {
    incomingTitle.remove();
  }
  if (hostTitle) {
    hostTitle.after(...bar.childNodes);
  } else {
    host.prepend(...bar.childNodes);
  }
  return placeBarTitle(host);
}

/* Where First, Previous, Next, Last, and a page step go from currentId.
   page is how many rows Page Up and Page Down move. */
export function navTarget(ids, currentId, action, page = 1) {
  if (ids.length === 0) {
    return null;
  }
  const index = ids.indexOf(currentId);
  const step = Number.isInteger(page) && page > 0 ? page : 1;
  if (action === "first") {
    return ids[0];
  }
  if (action === "last") {
    return ids[ids.length - 1];
  }
  if (index < 0) {
    return action === "prev" || action === "pagePrev" ? ids[ids.length - 1] : ids[0];
  }
  if (action === "prev") {
    return ids[Math.max(0, index - 1)];
  }
  if (action === "next") {
    return ids[Math.min(ids.length - 1, index + 1)];
  }
  if (action === "pagePrev") {
    return ids[Math.max(0, index - step)];
  }
  if (action === "pageNext") {
    return ids[Math.min(ids.length - 1, index + step)];
  }
  return currentId;
}

/* List keys. Empty when the key is not one of these, or a modifier is held. */
export function tableNavAction(event) {
  if (!event || event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) {
    return "";
  }
  if (event.key === "ArrowUp") {
    return "prev";
  }
  if (event.key === "ArrowDown") {
    return "next";
  }
  if (event.key === "PageUp") {
    return "pagePrev";
  }
  if (event.key === "PageDown") {
    return "pageNext";
  }
  if (event.key === "Home") {
    return "first";
  }
  if (event.key === "End") {
    return "last";
  }
  return "";
}
