/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { openSmartSettings } from "./smart-settings.js";

test("smart folder settings save the name, badge, and checked folders", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const calls = [];
  const api = {
    smartfolder: {
      async get() {
        return {
          id: "sf:inbox",
          name: "Inbox",
          badge: "unread",
          starter: true,
          members: ["mbx:foods/a1:in"],
        };
      },
      async set(args) {
        calls.push(args);
        return {};
      },
    },
    mailbox: {
      async list() {
        return {
          nodes: [
            { id: "foods", parentId: null, kind: "account", label: "Foods", swatch: "#2a7" },
            { id: "willard", parentId: null, kind: "account", label: "Willard", swatch: "#48a" },
            { id: "mbx:foods/a1:in", parentId: "foods", kind: "mailbox", label: "Inbox", role: "inbox" },
            { id: "mbx:foods/a1:later", parentId: "foods", kind: "mailbox", label: "Later" },
            { id: "mbx:foods/a1:deep", parentId: "mbx:foods/a1:later", kind: "mailbox", label: "Deep" },
            { id: "mbx:willard/a2:in", parentId: "willard", kind: "mailbox", label: "Inbox", role: "inbox" },
          ],
        };
      },
    },
    account: {
      async list() {
        return {
          accounts: [
            { id: "foods", name: "Foods", number: "005" },
            { id: "willard", name: "Willard", number: "008" },
          ],
        };
      },
    },
  };

  const done = openSmartSettings(api, "sf:inbox", { root });
  await vi.waitFor(() => expect(root.querySelector(".pav-smart-dialog")).not.toBeNull());
  const dialog = root.querySelector(".pav-smart-dialog");
  const treeRow = (id) => dialog.querySelector(`[role="treeitem"][data-node-id="${id}"]`);
  expect(dialog.querySelector("[aria-label='Name']").value).toBe("Inbox");
  expect(dialog.querySelector("h2").textContent).toBe("Smart folder");
  expect(dialog.querySelector(".pav-smart-table")).toBeNull();
  expect(dialog.querySelector(".pav-smart-tree")).not.toBeNull();
  expect(treeRow("foods").querySelector(".tree-account-mark")).not.toBeNull();
  expect(treeRow("foods").textContent).toContain("005 Foods");
  expect(treeRow("foods").hasAttribute("aria-checked")).toBe(false);
  expect(treeRow("willard")).not.toBeNull();
  expect(treeRow("mbx:foods/a1:in").getAttribute("aria-checked")).toBe("true");
  expect(treeRow("mbx:foods/a1:later").getAttribute("aria-checked")).toBe("false");
  expect(treeRow("mbx:willard/a2:in").getAttribute("aria-checked")).toBe("false");
  const later = dialog.querySelector('li[data-node-id="mbx:foods/a1:later"]');
  expect(later.querySelector('li[data-node-id="mbx:foods/a1:deep"]')).not.toBeNull();
  expect(treeRow("mbx:foods/a1:deep").closest(".tree-group-collapsed")).toBeTruthy();

  dialog.querySelector("[aria-label='Name']").value = "All mail";
  dialog.querySelector("[aria-label='Badge']").value = "total";
  dialog.querySelector("form").dispatchEvent(new Event("submit", { bubbles: true, cancelable: true }));
  await expect(done).resolves.toBe(true);
  expect(calls).toEqual([{
    id: "sf:inbox",
    name: "All mail",
    badge: "total",
    members: ["mbx:foods/a1:in"],
  }]);
  expect(root.querySelector(".pav-smart-dialog")).toBeNull();
  root.remove();
});

test("checking a folder in the tree changes that folder alone", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const calls = [];
  const api = {
    smartfolder: {
      async get() {
        return {
          id: "sf:inbox",
          name: "Inbox",
          badge: "unread",
          starter: true,
          members: ["mbx:foods/a1:in"],
        };
      },
      async set(args) {
        calls.push(args);
        return {};
      },
    },
    mailbox: {
      async list() {
        return {
          nodes: [
            { id: "foods", parentId: null, kind: "account", label: "Foods" },
            { id: "mbx:foods/a1:in", parentId: "foods", kind: "mailbox", label: "Inbox" },
            { id: "mbx:foods/a1:later", parentId: "foods", kind: "mailbox", label: "Later" },
            { id: "mbx:foods/a1:deep", parentId: "mbx:foods/a1:later", kind: "mailbox", label: "Deep" },
          ],
        };
      },
    },
    account: {
      async list() {
        return { accounts: [{ id: "foods", name: "Foods" }] };
      },
    },
  };

  const done = openSmartSettings(api, "sf:inbox", { root });
  await vi.waitFor(() => expect(root.querySelector(".pav-smart-dialog")).not.toBeNull());
  const dialog = root.querySelector(".pav-smart-dialog");
  const treeRow = (id) => dialog.querySelector(`[role="treeitem"][data-node-id="${id}"]`);
  treeRow("mbx:foods/a1:later").click();
  expect(treeRow("mbx:foods/a1:later").getAttribute("aria-checked")).toBe("true");
  expect(treeRow("mbx:foods/a1:deep").getAttribute("aria-checked")).toBe("false");
  treeRow("mbx:foods/a1:later").dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowRight", bubbles: true }));
  expect(treeRow("mbx:foods/a1:later").getAttribute("aria-expanded")).toBe("true");
  expect(treeRow("mbx:foods/a1:later").getAttribute("aria-checked")).toBe("true");
  treeRow("mbx:foods/a1:in").click();
  expect(treeRow("mbx:foods/a1:in").getAttribute("aria-checked")).toBe("false");
  treeRow("foods").click();
  expect(treeRow("foods").hasAttribute("aria-checked")).toBe(false);
  expect(dialog.isConnected).toBe(true);
  dialog.querySelector("form").dispatchEvent(new Event("submit", { bubbles: true, cancelable: true }));
  await expect(done).resolves.toBe(true);
  expect(calls[0].members).toEqual(["mbx:foods/a1:later"]);
  root.remove();
});

test("a custom smart folder can take an icon and a query", async () => {
  const root = document.createElement("div");
  root.className = "pav-root";
  document.body.append(root);
  const calls = [];
  const api = {
    smartfolder: {
      async get() {
        return {
          id: "sf:u1",
          name: "Unread",
          badge: "unread",
          starter: false,
          query: "is:unread",
          icon: null,
          members: [],
        };
      },
      async set(args) {
        calls.push(args);
        return {};
      },
    },
    mailbox: {
      async list() {
        return { nodes: [] };
      },
    },
    account: {
      async list() {
        return { accounts: [] };
      },
    },
  };

  const done = openSmartSettings(api, "sf:u1", {
    root,
    async openIconWizard() {
      return { html: "<i class=\"fa-solid fa-star\"></i>" };
    },
  });
  await vi.waitFor(() => expect(root.querySelector(".pav-smart-dialog")).not.toBeNull());
  const dialog = root.querySelector(".pav-smart-dialog");
  expect(dialog.querySelector("[aria-label='Query']").value).toBe("is:unread");
  expect(dialog.querySelector("[aria-label='Icon'] [data-icon-key='ui.search.icon']")).not.toBeNull();
  dialog.querySelector("[aria-label='Icon']").click();
  await vi.waitFor(() => expect(dialog.querySelector(".pav-smart-icon-preview i.fa-star")).not.toBeNull());
  dialog.querySelector("form").dispatchEvent(new Event("submit", { bubbles: true, cancelable: true }));
  await expect(done).resolves.toBe(true);
  expect(calls).toEqual([{
    id: "sf:u1",
    name: "Unread",
    badge: "unread",
    members: [],
    query: "is:unread",
    icon: "<i class=\"fa-solid fa-star\"></i>",
  }]);
  root.remove();
});
