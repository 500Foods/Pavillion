/**
 * @vitest-environment jsdom
 */
import { afterEach, beforeEach, expect, test, vi } from "vitest";
import { stubTableLayout } from "../activity/jsdom-layout.js";
import { createApi } from "../api.js";
import { mount, unmount } from "../index.js";
import { mockTransport } from "../transport/mock.js";

let restoreLayout = null;
beforeEach(() => {
  restoreLayout = stubTableLayout();
});
afterEach(() => {
  unmount();
  if (restoreLayout) restoreLayout();
  document.body.replaceChildren();
});

test("Watchdog lists stall rows and not heartbeat ticks", async () => {
  const transport = mockTransport();
  const inner = transport.call.bind(transport);
  transport.call = async (cmd, args) => {
    if (cmd === "watchdog.list") {
      return {
        rows: [{
          id: 1,
          session: 1,
          started: Date.parse("2026-12-23T16:42:17.000Z"),
          ended: Date.parse("2026-12-23T16:42:27.000Z"),
          durationMs: 10427,
          side: "js",
          name: "js",
          jsOp: "Tabulator.replaceData",
          jsAgeMs: 10427,
          hostAgeMs: 38,
          webkitResponsive: 0,
          coreRssKb: 287000,
          childrenRssKb: 942000,
          childCount: 3,
          marks: [],
        }],
      };
    }
    return inner(cmd, args);
  };
  const el = document.createElement("div");
  document.body.append(el);
  await mount(el, createApi(transport), { hostServices: { setRootFontSize() {} } });
  const root = el.querySelector(".pav-root");
  root.querySelector('[data-section="activity"]').click();
  root.querySelector('[data-activity-view="watchdog"]').click();
  const pane = root.querySelector('[data-activity-pane="watchdog"]');
  expect(pane.hidden).toBe(false);
  await vi.waitFor(() => {
    expect(pane.textContent).toContain("Tabulator.replaceData");
  }, { timeout: 4000 });
  expect(pane.textContent).toContain("js");
  expect(pane.querySelectorAll(".tabulator-row:not(.tabulator-calcs)")).toHaveLength(1);
  expect(pane.querySelector(".pav-table-indicator")).not.toBeNull();
  expect([...pane.querySelectorAll(".tabulator-col-title")].map((cell) => cell.textContent)).toEqual(expect.arrayContaining(["Started", "Duration", "Core RSS", "Child RSS"]));
  expect(pane.querySelector('[data-module-action="add"]')).toBeNull();
});
