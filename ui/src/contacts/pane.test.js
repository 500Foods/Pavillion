/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { createContactsPane } from "./pane.js";

function fakeApi(card) {
  const calls = [];
  return {
    calls,
    contact: {
      get(body) {
        calls.push({ get: body });
        return Promise.resolve({
          id: body.id,
          raId: "mock/a1",
          card: structuredClone(card),
          allowRemote: false,
        });
      },
      save(body) {
        calls.push({ save: body });
        return Promise.resolve({ id: body.id || "mock/a1/c9", opId: 4 });
      },
      allowRemote(body) {
        calls.push({ allowRemote: body });
        return Promise.resolve({});
      },
    },
  };
}

function fieldByLabel(host, label) {
  return [...host.querySelectorAll(".contacts-field")].find((row) => row.querySelector("span") && row.querySelector("span").textContent === label);
}

test("open paints an editable card and save writes contact.save", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({
    name: { full: "Ada Lovelace", components: [{ kind: "given", value: "Ada" }, { kind: "surname", value: "Lovelace" }] },
    emails: { e1: { address: "ada@example.test" } },
    "x-pavillion-unknown": "keep-me",
  });
  const pane = createContactsPane(api, host);
  await pane.open("mock/a1/c1");
  const given = fieldByLabel(host, "Given name");
  expect(given.querySelector("input").value).toBe("Ada");
  expect(fieldByLabel(host, "Personal email").querySelector("input").value).toBe("");
  expect(fieldByLabel(host, "Work email").querySelector("input").value).toBe("ada@example.test");
  given.querySelector("input").value = "Augusta";
  given.querySelector("input").dispatchEvent(new Event("input"));
  expect(pane.draftState().save).toBe(true);
  const reply = await pane.save();
  expect(reply).toEqual({ id: "mock/a1/c1", opId: 4 });
  expect(api.calls.at(-2).save.card.name.components.some((item) => item.kind === "given" && item.value === "Augusta")).toBe(true);
  expect(api.calls.at(-2).save.card["x-pavillion-unknown"]).toBe("keep-me");
  pane.stop();
  host.remove();
});

test("cancel drops an unsaved edit", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({ name: { full: "Ada Lovelace", components: [{ kind: "given", value: "Ada" }] } });
  const pane = createContactsPane(api, host);
  await pane.open("mock/a1/c1");
  const given = fieldByLabel(host, "Given name");
  given.querySelector("input").value = "Other";
  given.querySelector("input").dispatchEvent(new Event("input"));
  pane.cancel();
  const again = fieldByLabel(host, "Given name");
  expect(again.querySelector("input").value).toBe("Ada");
  expect(pane.draftState().save).toBe(false);
  pane.stop();
  host.remove();
});

test("startNew and cloneCard open an unsaved card", () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({ name: { full: "Ada Lovelace" } });
  const pane = createContactsPane(api, host);
  pane.startNew("mock/a1/b1", { name: { full: "Clone" } });
  expect(pane.draftState().save).toBe(true);
  expect(pane.cloneCard().name.full).toBe("Clone");
  expect(fieldByLabel(host, "Work email").querySelector("input").value).toBe("");
  pane.cancel();
  expect(pane.draftState().save).toBe(false);
  pane.stop();
  host.remove();
});

test("header Email and Copy phone use the first filled values", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const composed = [];
  const copied = [];
  const api = fakeApi({
    name: { full: "Ada Lovelace" },
    emails: { e1: { address: "ada@example.test", contexts: { work: true } } },
    phones: { p1: { number: "604 555 0100", contexts: { mobile: true } } },
  });
  const pane = createContactsPane(api, host, {
    onCompose(address, name) {
      composed.push({ address, name });
    },
    onCopy(value) {
      copied.push(value);
    },
  });
  await pane.open("mock/a1/c1");
  host.querySelector(".contacts-action-email").click();
  host.querySelector(".contacts-action-phone").click();
  expect(composed).toEqual([{ address: "ada@example.test", name: "Ada Lovelace" }]);
  expect(copied).toEqual(["604 555 0100"]);
  expect([...host.querySelectorAll(".contacts-tab")].map((tab) => tab.textContent)).toEqual([
    "Timeline",
    "Mail",
    "Calendar",
    "Files",
  ]);
  expect(host.querySelector(".contacts-tab-panel").textContent).toBe("A timeline for this person comes later.");
  pane.stop();
  host.remove();
});

test("a third email stays as another row", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({
    emails: {
      e1: { address: "work@example.test", contexts: { work: true } },
      e2: { address: "home@example.test", contexts: { personal: true } },
      e3: { address: "other@example.test" },
    },
  });
  const pane = createContactsPane(api, host);
  await pane.open("mock/a1/c1");
  expect(fieldByLabel(host, "Work email").querySelector("input").value).toBe("work@example.test");
  expect(fieldByLabel(host, "Personal email").querySelector("input").value).toBe("home@example.test");
  const extra = host.querySelector(".contacts-typed input[aria-label='Email']");
  expect(extra.value).toBe("other@example.test");
  pane.stop();
  host.remove();
});

test("Add another email keeps a new row when Work and Personal are filled", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({
    emails: {
      e1: { address: "work@example.test", contexts: { work: true } },
      e2: { address: "home@example.test", contexts: { personal: true } },
    },
  });
  const pane = createContactsPane(api, host);
  await pane.open("mock/a1/c1");
  [...host.querySelectorAll("button")].find((button) => button.textContent === "Add another email").click();
  expect(host.querySelectorAll(".contacts-typed input[aria-label='Email']")).toHaveLength(1);
  pane.stop();
  host.remove();
});

test("Make primary writes pref 1 and Save keeps it", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const api = fakeApi({
    emails: {
      e1: { address: "work@example.test", contexts: { work: true } },
      e2: { address: "home@example.test", contexts: { personal: true } },
    },
  });
  const pane = createContactsPane(api, host);
  await pane.open("mock/a1/c1");
  const work = fieldByLabel(host, "Work email");
  [...work.querySelectorAll("button")].find((button) => button.textContent === "Make primary").click();
  const reply = await pane.save();
  expect(reply.id).toBe("mock/a1/c1");
  expect(api.calls.at(-2).save.card.emails.e1.pref).toBe(1);
  expect(api.calls.at(-2).save.card.emails.e2.pref).toBeUndefined();
  pane.stop();
  host.remove();
});
