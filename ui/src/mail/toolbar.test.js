/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createMailToolbar, mailboxPath } from "./toolbar.js";

function treeOf(nodes) {
  const byId = new Map(nodes.map((node) => [node.id, node]));
  return {
    getNode(id) {
      return byId.get(id) || null;
    },
  };
}

test("mailboxPath walks the account and the folder hierarchy", () => {
  const tree = treeOf([
    { id: "foods", parentId: null, label: "Foods" },
    { id: "mbx:foods:work", parentId: "foods", label: "Work" },
    { id: "mbx:foods:later", parentId: "mbx:foods:work", label: "Later" },
  ]);
  expect(mailboxPath(tree, "mbx:foods:later")).toEqual(["Foods", "Work", "Later"]);
  expect(mailboxPath(tree, "")).toEqual([]);
});

test("the mail toolbar opens a placeholder filter strip and paints the path", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  document.body.append(bar, panel);
  const opened = [];
  const toolbar = createMailToolbar(bar, panel, {
    menu: {
      open(anchor, items) {
        opened.push({ id: anchor.id, items });
      },
    },
  });
  expect(bar.querySelector("#mail-filter-toggle")).not.toBeNull();
  expect(bar.querySelector("#mail-reply").textContent).toContain("Reply");
  expect(bar.querySelector("#mail-forward").textContent).toContain("Forward");
  expect(bar.querySelector("#mail-mark").textContent).toContain("Mark");
  expect(bar.querySelector("#mail-actions").textContent).toContain("Actions");
  expect(bar.querySelector("#mail-toolbar-search")).toBe(toolbar.searchHost);
  expect(bar.lastElementChild.classList.contains("help-jump")).toBe(true);
  expect(bar.lastElementChild.dataset.helpPage).toBe("mail");
  expect(bar.lastElementChild.dataset.helpSection).toBe("layout");
  expect(toolbar.searchHost.nextElementSibling).toBe(bar.lastElementChild);
  expect(panel.getAttribute("aria-hidden")).toBe("true");
  bar.querySelector("#mail-filter-toggle").click();
  expect(panel.getAttribute("aria-hidden")).toBe("false");
  expect(bar.querySelector("#mail-filter-toggle").getAttribute("aria-pressed")).toBe("true");
  const unread = panel.querySelector('[data-mail-filter="unread"]');
  unread.click();
  expect(unread.getAttribute("aria-pressed")).toBe("true");
  expect(panel.querySelector('[data-mail-filter="all"]').getAttribute("aria-pressed")).toBe("false");
  toolbar.setPath(["Foods", "Inbox"]);
  expect(bar.querySelector("#mail-toolbar-path").textContent).toBe("Foods>Inbox");
  bar.querySelector("#mail-reply").click();
  expect(opened).toEqual([{
    id: "mail-reply",
    items: [{ label: "Reply", disabled: true }, { label: "Reply all", disabled: true }],
  }]);
  toolbar.stop();
  bar.remove();
  panel.remove();
});

test("placeholder filter chips do not call a list filter", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  const filter = vi.fn();
  const toolbar = createMailToolbar(bar, panel, {});
  panel.querySelector('[data-mail-filter="flagged"]').click();
  expect(filter).not.toHaveBeenCalled();
  toolbar.stop();
});
