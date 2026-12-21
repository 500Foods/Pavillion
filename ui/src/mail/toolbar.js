/* Mail workspace toolbar (Q-2). Filter chevron, folder path, placeholder
   actions, a host for the query field, and the Help jump. */

import { appliedIcons, iconClass, iconNode } from "../common/icons/registry.js";

const ACTIONS = [
  {
    id: "mail-reply",
    label: "Reply",
    icon: "mail.toolbar.reply",
    items: ["Reply", "Reply all"],
  },
  {
    id: "mail-forward",
    label: "Forward",
    icon: "mail.toolbar.forward",
    items: ["Forward"],
  },
  {
    id: "mail-mark",
    label: "Mark",
    icon: "mail.toolbar.mark",
    items: ["Mark read", "Mark unread", "Flag"],
  },
  {
    id: "mail-actions",
    label: "Actions",
    icon: "mail.toolbar.actions",
    items: ["Move", "Archive", "Delete"],
  },
];

const FILTERS = [
  { id: "all", label: "All", icon: "mail.tree.heart" },
  { id: "unread", label: "Unread", icon: "mail.role.inbox" },
  { id: "flagged", label: "Flagged", icon: "mail.list.flag" },
];

function paintIcon(button, key, documentRef) {
  const icon = iconNode(key, { icons: appliedIcons(), documentRef });
  if (icon) {
    icon.setAttribute("aria-hidden", "true");
    icon.draggable = false;
    button.append(icon);
  }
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
  const menu = options.menu || null;
  const tips = options.tooltips || null;

  bar.replaceChildren();
  bar.classList.add("button-bar", "pav-module-toolbar", "mail-workspace-toolbar");
  bar.setAttribute("role", "toolbar");
  bar.setAttribute("aria-label", "Mail");

  const chevron = doc.createElement("button");
  chevron.type = "button";
  chevron.id = "mail-filter-toggle";
  chevron.className = "mail-filter-chevron";
  chevron.setAttribute("aria-label", "Toggle filter panel");
  chevron.setAttribute("aria-pressed", "false");
  chevron.dataset.pavTip = "Toggle filter panel";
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

  const actions = doc.createElement("div");
  actions.className = "mail-toolbar-actions";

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
  helpIcon.className = "icon fa-solid fa-circle-question";
  helpIcon.setAttribute("aria-hidden", "true");
  helpIcon.draggable = false;
  help.append(helpIcon);

  for (const spec of ACTIONS) {
    const button = doc.createElement("button");
    button.type = "button";
    button.id = spec.id;
    button.className = "pav-labeled-action";
    button.dataset.pavTip = spec.label;
    button.setAttribute("aria-label", spec.label);
    button.setAttribute("aria-haspopup", "menu");
    paintIcon(button, spec.icon, doc);
    button.append(` ${spec.label}`);
    button.addEventListener("click", () => {
      if (!menu || typeof menu.open !== "function") {
        return;
      }
      menu.open(button, spec.items.map((label) => ({ label, disabled: true })));
    });
    if (tips && typeof tips.bind === "function") {
      tips.bind(button, spec.label);
    }
    actions.append(button);
  }

  bar.append(chevron, separator, path, actions, searchHost, help);

  if (panel) {
    panel.replaceChildren();
    panel.id = "mail-filter-panel";
    panel.className = "mail-filter-panel";
    panel.setAttribute("aria-hidden", "true");
    const strip = doc.createElement("div");
    strip.className = "mail-filter-icon-strip";
    for (const chip of FILTERS) {
      const button = doc.createElement("button");
      button.type = "button";
      button.className = "mail-filter-chip";
      button.dataset.mailFilter = chip.id;
      button.setAttribute("aria-pressed", chip.id === "all" ? "true" : "false");
      button.setAttribute("aria-label", chip.label);
      button.dataset.pavTip = chip.label;
      const icon = doc.createElement("i");
      icon.className = `icon ${iconClass(chip.icon)}`;
      icon.setAttribute("aria-hidden", "true");
      icon.draggable = false;
      button.append(icon);
      button.addEventListener("click", () => {
        for (const other of strip.querySelectorAll(".mail-filter-chip")) {
          other.setAttribute("aria-pressed", other === button ? "true" : "false");
        }
      });
      if (tips && typeof tips.bind === "function") {
        tips.bind(button, chip.label);
      }
      strip.append(button);
    }
    panel.append(strip);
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
    stop() {
      chevron.removeEventListener("click", onToggle);
    },
  };
}

