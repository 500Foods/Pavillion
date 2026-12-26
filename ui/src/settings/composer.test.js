// @vitest-environment jsdom
import { afterEach, expect, test } from "vitest";
import { createApi } from "../api.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";

afterEach(() => {
  unmount();
  document.body.replaceChildren();
});

function tick() {
  return new Promise((resolve) => setTimeout(resolve, 0));
}

async function flush() {
  for (let i = 0; i < 12; i += 1) {
    await tick();
  }
}

test("Settings → Composer lists identities by email and saves the choice", async () => {
  const el = document.createElement("div");
  document.body.append(el);
  const transport = mockTransport();
  const api = createApi(transport);
  await mount(el, api, { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector('[data-section="settings"]').click();
  root.querySelector('[data-heading="composer"]').click();
  await flush();
  const pane = root.querySelector('[data-settings="composer"]');
  expect(pane.hidden).toBe(false);
  const select = pane.querySelector("#composer-identity");
  expect([...select.options].map((option) => option.textContent)).toEqual([
    "First identity",
    "andrew@example.com",
  ]);
  select.value = "default\tdefault/a1\tidn1";
  select.dispatchEvent(new Event("change"));
  await flush();
  expect((await api.prefs.get()).defaultIdentity).toEqual({
    accountId: "default",
    raId: "default/a1",
    id: "idn1",
  });
  const format = pane.querySelector("#composer-format");
  expect(format).not.toBeNull();
  expect(format.value).toBe("html");
  format.value = "plain";
  format.dispatchEvent(new Event("change"));
  await flush();
  expect((await api.prefs.get()).mail.composeFormat).toBe("plain");
});
