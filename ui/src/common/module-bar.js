/* D-10 module bar convention (D-UI.md): every module has a module toolbar
   (title left, actions, search right, buttons right of search) and a
   module footer (navigator bottom left, Refresh always first; list actions
   on the right). DOM built with textContent; look on --pav-* in theme.css. */

import { appliedIcons, iconClass, iconNode } from "./icons/registry.js";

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
  if (spec.icon) {
    const icon = documentRef.createElement("i");
    icon.className = iconClassName(spec.icon);
    icon.setAttribute("aria-hidden", "true");
    button.append(icon);
  }
  if (spec.text) {
    button.append(spec.icon ? ` ${spec.text}` : spec.text);
  }
  if (typeof spec.onClick === "function") {
    button.addEventListener("click", () => spec.onClick());
  }
  return button;
}

export const REFRESH = { action: "refresh", icon: iconClass("module.refresh"), label: "Refresh" };

export const NAV_BUTTONS = [
  { action: "first", icon: iconClass("module.first"), label: "First" },
  { action: "prev", icon: iconClass("module.prev"), label: "Previous" },
  { action: "next", icon: iconClass("module.next"), label: "Next" },
  { action: "last", icon: iconClass("module.last"), label: "Last" },
];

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

export function spinOnce(button, documentRef = globalThis.document) {
  button.classList.remove("is-spinning");
  if (reducedMotion(documentRef)) {
    return false;
  }
  void button.offsetWidth; /* reflow, so a re-added class restarts the keyframes */
  button.classList.add("is-spinning");
  return true;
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
    for (const spec of NAV_BUTTONS) {
      const label = options.noun ? `${spec.label} ${options.noun}` : spec.label;
      const button = iconButton({ ...spec, label, onClick: () => options.onNav(spec.action) }, documentRef);
      button.dataset.step = spec.action;
      nav.append(button);
    }
  }
  const end = documentRef.createElement("span");
  end.className = "pav-module-footer-end";
  for (const spec of options.end || []) {
    end.append(iconButton(spec, documentRef));
  }
  bar.append(nav, end);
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
  for (const button of bar.querySelectorAll("button[data-step]")) {
    button.disabled = !state[button.dataset.step];
  }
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
  host.prepend(...bar.childNodes);
  return host;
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
