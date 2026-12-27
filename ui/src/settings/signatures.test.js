/**
 * @vitest-environment jsdom
 */
import { expect, test, vi } from "vitest";
import { createSignaturesSettings } from "./signatures.js";

vi.mock("../common/table.js", async (importOriginal) => {
  const actual = await importOriginal();
  return {
    ...actual,
    createTable(el, options) {
      el.dataset.groupBy = options.groupBy || "";
      const draw = (rows) => {
        el.replaceChildren();
        for (const row of rows) {
          const button = document.createElement("button");
          button.type = "button";
          button.dataset.signatureId = row.id;
          button.dataset.group = row.group || "";
          button.textContent = row.name;
          button.addEventListener("click", () => options.onRowClick(row));
          el.append(button);
        }
      };
      draw(options.data || []);
      return {
        setData(rows) {
          draw(rows);
        },
        select() {},
        ids() {
          return [...el.querySelectorAll("[data-signature-id]")].map((node) => node.dataset.signatureId);
        },
        destroy() {},
        redraw() {},
        setScale() {},
      };
    },
  };
});

test("Signatures hides the editor until a row is selected", async () => {
  document.body.innerHTML = `<div class="pav-root"><div data-settings="signatures"></div></div>`; // html-ok: test fixture
  const root = document.querySelector(".pav-root");
  const api = {
    signature: {
      list: async () => ({
        signatures: [{ id: "sg-1", name: "Work", group: "Office", html: "<p>Hi</p>", text: "Hi", updatedMs: 1, parts: [] }],
        defaults: [],
      }),
      set: async () => ({}),
      delete: async () => ({}),
    },
    identity: {
      list: async () => ({ identities: [{ raId: "default/a1", accountId: "default", id: "idn1" }] }),
    },
  };
  const panel = createSignaturesSettings(api, root, {});
  expect(root.querySelector("#signatures-tree")).not.toBeNull();
  expect(root.querySelector("#signatures-toolbar .pav-module-title").textContent).toBe("Signatures");
  expect(root.querySelector("#signatures-toolbar").firstElementChild.classList.contains("pav-module-title")).toBe(true);
  expect(root.querySelector("#signatures-form").hidden).toBe(true);
  await panel.refresh();
  expect(root.querySelector("#signatures-form").hidden).toBe(true);
  expect(root.querySelector("#signatures-tree").dataset.groupBy).toBe("group");
  expect(root.querySelector("[data-signature-id='sg-1']").dataset.group).toBe("Office");
  root.querySelector("[data-signature-id='sg-1']").click();
  await vi.waitFor(() => expect(root.querySelector("#signatures-form").hidden).toBe(false));
  expect(root.querySelector("#signatures-name").value).toBe("Work");
  expect(root.querySelector("#signatures-group").value).toBe("Office");
  expect(root.querySelector(".signatures-fields")).not.toBeNull();
  expect(root.querySelector(".compose-signature")).toBeNull();
  panel.destroy();
});
