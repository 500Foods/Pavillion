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
            { id: "foods", parentId: null, kind: "account", label: "Foods" },
            { id: "mbx:foods/a1:in", parentId: "foods", kind: "mailbox", label: "Inbox" },
            { id: "mbx:foods/a1:later", parentId: "foods", kind: "mailbox", label: "Later" },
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
  expect(dialog.querySelector("[aria-label='Name']").value).toBe("Inbox");
  expect(dialog.querySelector("h2").textContent).toBe("Smart folder");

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
