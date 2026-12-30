/* Mail workspace toolbar (Q-2). Filter chevron, folder path, New, Reply,
   Reply all, Forward, and Forward as attachment against search, a host
   for the query field, and the Help jump. */

import { appliedIcons, iconNode } from "../common/icons/registry.js";
import { createFilterStrip, wrapFilterCaret } from "../common/filter-strip.js";

function paintIcon(button, key, documentRef) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    if (button.classList.contains("pav-filter-chevron")) {
      wrapFilterCaret(button, icon);
    } else {
      button.append(icon);
    }
  }
}

function composeButton(doc, id, label, iconKey, tips, disabled) {
  const button = doc.createElement("button");
  button.type = "button";
  button.id = id;
  button.className = "mail-toolbar-compose-btn";
  button.setAttribute("aria-label", label);
  button.disabled = disabled !== false;
  const icon = iconNode(iconKey, { icons: appliedIcons(), documentRef: doc });
  if (icon) {
    icon.draggable = false;
    icon.setAttribute("draggable", "false");
    const slot = doc.createElement("span");
    slot.className = "tab-icon";
    slot.setAttribute("aria-hidden", "true");
    slot.append(icon);
    button.append(slot);
  }
  const text = doc.createElement("span");
  text.textContent = label;
  button.append(text);
  if (tips && typeof tips.bind === "function") {
    tips.bind(button, label);
  }
  return button;
}

export function mailboxPath(tree, mailboxId) {
  const parts = [];
  let node = tree && typeof mailboxId === "string" && mailboxId !== "" && typeof tree.getNode === "function"
    ? tree.getNode(mailboxId)
    : null;
  while (node) {
    const label = typeof node.label === "string" && node.label !== "" ? node.label : node.id;
    parts.unshift(label);
    const parentId = typeof node.parentId === "string" ? node.parentId : "";
    node = parentId !== "" ? tree.getNode(parentId) : null;
  }
  return parts;
}

export function createMailToolbar(bar, panel, options = {}) {
  const doc = bar.ownerDocument || globalThis.document;
  const tips = options.tooltips || null;

  bar.replaceChildren();
  bar.classList.add("button-bar", "pav-module-toolbar", "mail-workspace-toolbar");
  bar.setAttribute("role", "toolbar");
  bar.setAttribute("aria-label", "Mail");

  const chevron = doc.createElement("button");
  chevron.type = "button";
  chevron.id = "mail-filter-toggle";
  chevron.className = "mail-filter-chevron pav-filter-chevron";
  chevron.setAttribute("aria-label", "Toggle filter panel");
  chevron.setAttribute("aria-pressed", "false");
  chevron.dataset.pavTip = "Toggle filter panel";
  chevron.dataset.pavTipSide = "left";
  paintIcon(chevron, "mail.filter.chevron", doc);
  if (tips && typeof tips.bind === "function") {
    tips.bind(chevron, "Toggle filter panel");
  }

  const separator = doc.createElement("div");
  separator.className = "mail-filter-separator";
  separator.setAttribute("aria-hidden", "true");

  const path = doc.createElement("span");
  path.className = "mail-toolbar-path";
  path.id = "mail-toolbar-path";

  const compose = doc.createElement("div");
  compose.className = "mail-toolbar-compose";
  const newbie = composeButton(doc, "mail-new", "New", "mail.toolbar.new", tips, false);
  const reply = composeButton(doc, "mail-reply", "Reply", "mail.toolbar.reply", tips);
  const replyAll = composeButton(doc, "mail-reply-all", "Reply all", "mail.toolbar.replyAll", tips);
  const forward = composeButton(doc, "mail-forward", "Forward", "mail.toolbar.forward", tips);
  const forwardAttach = composeButton(doc, "mail-forward-attach", "Forward as attachment", "mail.toolbar.forwardAttach", tips);
  compose.append(newbie, reply, replyAll, forward, forwardAttach);

  const searchHost = doc.createElement("div");
  searchHost.className = "mail-toolbar-search";
  searchHost.id = "mail-toolbar-search";

  const help = doc.createElement("button");
  help.type = "button";
  help.className = "help-jump";
  help.dataset.helpPage = "mail";
  help.dataset.helpSection = "layout";
  help.setAttribute("aria-label", "Help for Mail");
  help.dataset.pavTip = "Help for Mail";
  const helpIcon = doc.createElement("i");
  helpIcon.className = "icon fa-solid fa-circle-question fa-fw";
  helpIcon.setAttribute("aria-hidden", "true");
  helpIcon.draggable = false;
  help.append(helpIcon);

  bar.append(chevron, separator, path, compose, searchHost, help);

  function onCompose(mode) {
    return () => {
      if (typeof options.onCompose === "function") {
        options.onCompose(mode);
      }
    };
  }
  const newClick = onCompose("new");
  const replyClick = onCompose("reply");
  const replyAllClick = onCompose("reply_all");
  const forwardClick = onCompose("forward");
  const forwardAttachClick = onCompose("forward_attach");
  newbie.addEventListener("click", newClick);
  reply.addEventListener("click", replyClick);
  replyAll.addEventListener("click", replyAllClick);
  forward.addEventListener("click", forwardClick);
  forwardAttach.addEventListener("click", forwardAttachClick);

  let strip = null;
  if (panel) {
    panel.id = "mail-filter-panel";
    panel.className = "mail-filter-panel pav-filter-panel";
    panel.setAttribute("aria-hidden", "true");
    strip = createFilterStrip(panel, {
      tooltips: tips,
      modes: [
        { id: "unthreaded", label: "Unthreaded", icon: "mail.filter.unthreaded" },
        { id: "threaded", label: "Threaded", icon: "mail.filter.threaded" },
        { id: "date", label: "Date", icon: "mail.filter.date" },
        { id: "domain", label: "Domain", icon: "mail.filter.domain" },
      ],
      mode: "unthreaded",
      modesAfterMarks: true,
      onChange(pressed) {
        if (typeof options.onFilter === "function") {
          options.onFilter(pressed);
        }
      },
      onMode(next) {
        if (typeof options.onMode === "function") {
          options.onMode(next);
        }
      },
      onExpand() {
        if (typeof options.onExpand === "function") {
          options.onExpand();
        }
      },
      onCollapse() {
        if (typeof options.onCollapse === "function") {
          options.onCollapse();
        }
      },
      onAll() {
        if (typeof options.onAll === "function") {
          options.onAll();
        }
      },
    });
  }

  function setOpen(open) {
    chevron.setAttribute("aria-pressed", open ? "true" : "false");
    if (panel) {
      panel.setAttribute("aria-hidden", open ? "false" : "true");
    }
  }

  function onToggle() {
    setOpen(chevron.getAttribute("aria-pressed") !== "true");
  }

  chevron.addEventListener("click", onToggle);

  return {
    searchHost,
    setPath(parts) {
      path.replaceChildren();
      const list = Array.isArray(parts) ? parts : [];
      list.forEach((part, index) => {
        if (index > 0) {
          const sep = doc.createElement("span");
          sep.className = "mail-toolbar-path-sep";
          sep.textContent = ">";
          path.append(sep);
        }
        const bit = doc.createElement("span");
        bit.className = "mail-toolbar-path-bit";
        bit.textContent = typeof part === "string" ? part : "";
        path.append(bit);
      });
    },
    setCompose(enabled) {
      const on = enabled === true;
      reply.disabled = !on;
      replyAll.disabled = !on;
      forward.disabled = !on;
      forwardAttach.disabled = !on;
    },
    setMode(mode) {
      if (strip && typeof strip.setMode === "function") {
        const id = mode === true ? "threaded" : mode === false ? "unthreaded" : mode;
        strip.setMode(id);
      }
    },
    stop() {
      chevron.removeEventListener("click", onToggle);
      newbie.removeEventListener("click", newClick);
      reply.removeEventListener("click", replyClick);
      replyAll.removeEventListener("click", replyAllClick);
      forward.removeEventListener("click", forwardClick);
      forwardAttach.removeEventListener("click", forwardAttachClick);
      if (strip) {
        strip.stop();
      }
    },
  };
}
