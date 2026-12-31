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
  expect(mailboxPath(tree, "mbx:foods:later").map((part) => part.label)).toEqual(["Foods", "Work", "Later"]);
  expect(mailboxPath(tree, "")).toEqual([]);
});

test("the mail toolbar opens the shared filter strip and paints the path", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  document.body.append(bar, panel);
  const toolbar = createMailToolbar(bar, panel);
  expect(bar.querySelector("#mail-filter-toggle")).not.toBeNull();
  expect(bar.querySelector("#mail-filter-toggle").dataset.pavTipSide).toBe("left");
  expect(panel.querySelector('[data-filter="collapse"]').nextElementSibling.dataset.filter).toBe("expand");
  const ids = [...panel.querySelectorAll(".pav-filter-chip")].map((button) => button.dataset.filter);
  const briefcase = ids.indexOf("briefcase");
  expect(ids.slice(briefcase + 1, briefcase + 5)).toEqual(["unthreaded", "threaded", "date", "domain"]);
  expect(panel.querySelector('[data-filter="briefcase"]').nextElementSibling.classList.contains("pav-filter-line")).toBe(true);
  expect(panel.querySelectorAll(".pav-filter-line")).toHaveLength(3);
  expect(panel.querySelector('[data-filter="unthreaded"]').getAttribute("aria-pressed")).toBe("true");
  expect(panel.querySelector('[data-filter="threaded"]').getAttribute("aria-pressed")).toBe("false");
  expect(panel.querySelector('[data-filter="date"]').getAttribute("aria-pressed")).toBe("false");
  expect(panel.querySelector('[data-filter="domain"]').getAttribute("aria-pressed")).toBe("false");
  expect(bar.querySelector("#mail-new")).not.toBeNull();
  expect(bar.querySelector("#mail-reply")).not.toBeNull();
  expect(bar.querySelector("#mail-reply-all")).not.toBeNull();
  expect(bar.querySelector("#mail-forward")).not.toBeNull();
  expect(bar.querySelector("#mail-forward-attach")).not.toBeNull();
  expect(bar.querySelector(".mail-toolbar-compose").firstElementChild.id).toBe("mail-new");
  expect(bar.querySelector("#mail-new").textContent).toBe("New");
  expect(bar.querySelector("#mail-reply").textContent).toBe("Reply");
  expect(bar.querySelector("#mail-reply-all").textContent).toBe("Reply all");
  expect(bar.querySelector("#mail-forward").textContent).toBe("Forward");
  expect(bar.querySelector("#mail-forward-attach").textContent).toBe("Forward as attachment");
  expect(bar.querySelector("#mail-new .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.new");
  expect(bar.querySelector("#mail-reply .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.reply");
  expect(bar.querySelector("#mail-reply-all .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.replyAll");
  expect(bar.querySelector("#mail-forward .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.forward");
  expect(bar.querySelector("#mail-forward-attach .tab-icon [data-icon-key]").getAttribute("data-icon-key")).toBe("mail.toolbar.forwardAttach");
  expect(bar.querySelector("#mail-new").disabled).toBe(false);
  expect(bar.querySelector("#mail-reply").disabled).toBe(true);
  expect(bar.querySelector("#mail-mark")).toBeNull();
  expect(bar.querySelector("#mail-actions")).toBeNull();
  expect(bar.querySelector("#mail-toolbar-search")).toBe(toolbar.searchHost);
  expect(bar.lastElementChild.classList.contains("help-jump")).toBe(true);
  expect(bar.lastElementChild.dataset.helpPage).toBe("mail");
  expect(bar.lastElementChild.dataset.helpSection).toBe("layout");
  expect(toolbar.searchHost.nextElementSibling).toBe(bar.lastElementChild);
  expect(bar.querySelector(".mail-toolbar-compose").nextElementSibling).toBe(toolbar.searchHost);
  toolbar.setCompose(true);
  expect(bar.querySelector("#mail-new").disabled).toBe(false);
  expect(bar.querySelector("#mail-reply").disabled).toBe(false);
  expect(panel.getAttribute("aria-hidden")).toBe("true");
  bar.querySelector("#mail-filter-toggle").click();
  expect(panel.getAttribute("aria-hidden")).toBe("false");
  expect(bar.querySelector("#mail-filter-toggle").getAttribute("aria-pressed")).toBe("true");
  const heart = panel.querySelector('[data-mark="heart"]');
  heart.click();
  expect(heart.getAttribute("aria-pressed")).toBe("true");
  expect(panel.querySelector('[data-filter="all"]').getAttribute("aria-pressed")).toBe("false");
  toolbar.setPath(["Foods", "Inbox"]);
  expect(bar.querySelector("#mail-toolbar-path").textContent).toBe("Foods>Inbox");
  toolbar.setPath([
    { label: "Foods", iconOnSwatch: true, swatch: "#355e3b", iconHtml: "" },
    { label: "Inbox", iconKey: "mail.role.inbox" },
  ]);
  expect(bar.querySelector("#mail-toolbar-path").textContent).toBe("Foods>Inbox");
  expect(bar.querySelector("#mail-toolbar-path .account-swatch")).not.toBeNull();
  expect(bar.querySelector("#mail-toolbar-path [data-icon-key='mail.role.inbox']")).not.toBeNull();
  toolbar.stop();
  bar.remove();
  panel.remove();
});

test("New on the mail toolbar starts a blank draft and stays on", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  const modes = [];
  const toolbar = createMailToolbar(bar, panel, {
    onCompose(mode) {
      modes.push(mode);
    },
  });
  expect(bar.querySelector("#mail-new").disabled).toBe(false);
  bar.querySelector("#mail-new").click();
  expect(modes).toEqual(["new"]);
  toolbar.stop();
});

test("a pressed mark calls the list filter", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  const filter = vi.fn();
  const toolbar = createMailToolbar(bar, panel, { onFilter: filter });
  panel.querySelector('[data-mark="star"]').click();
  expect(filter).toHaveBeenCalledWith(["star"]);
  toolbar.stop();
});

test("Threaded on the mail strip calls onMode and All leaves it", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  const modes = [];
  const toolbar = createMailToolbar(bar, panel, {
    onMode(mode) {
      modes.push(mode);
    },
  });
  panel.querySelector('[data-filter="threaded"]').click();
  expect(modes).toEqual(["threaded"]);
  expect(panel.querySelector('[data-filter="threaded"]').getAttribute("aria-pressed")).toBe("true");
  expect(panel.querySelector('[data-filter="unthreaded"]').getAttribute("aria-pressed")).toBe("false");
  panel.querySelector('[data-filter="date"]').click();
  expect(modes).toEqual(["threaded", "date"]);
  expect(panel.querySelector('[data-filter="date"]').getAttribute("aria-pressed")).toBe("true");
  expect(panel.querySelector('[data-filter="threaded"]').getAttribute("aria-pressed")).toBe("false");
  expect(panel.querySelector('[data-filter="domain"]').getAttribute("aria-pressed")).toBe("false");
  panel.querySelector('[data-filter="date"]').click();
  expect(modes).toEqual(["threaded", "date"]);
  panel.querySelector('[data-filter="all"]').click();
  expect(panel.querySelector('[data-filter="date"]').getAttribute("aria-pressed")).toBe("true");
  toolbar.setMode(false);
  expect(panel.querySelector('[data-filter="unthreaded"]').getAttribute("aria-pressed")).toBe("true");
  toolbar.stop();
});

test("All on the mail strip asks the view to clear the search", () => {
  const bar = document.createElement("div");
  const panel = document.createElement("div");
  const cleared = vi.fn();
  const toolbar = createMailToolbar(bar, panel, { onAll: cleared });
  panel.querySelector('[data-filter="all"]').click();
  expect(cleared).toHaveBeenCalledTimes(1);
  toolbar.stop();
});
