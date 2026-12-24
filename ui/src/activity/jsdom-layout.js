/* jsdom has no layout. Tabulator's virtual renderer needs a box. */

import { vi } from "vitest";

export function stubTableLayout() {
  const width = vi.spyOn(HTMLElement.prototype, "offsetWidth", "get").mockReturnValue(800);
  const height = vi.spyOn(HTMLElement.prototype, "offsetHeight", "get").mockImplementation(function () {
    const cls = this.classList;
    if (!cls) {
      return 24;
    }
    if (
      cls.contains("tabulator-tableholder")
      || cls.contains("activity-table-host")
      || cls.contains("pav-table")
      || cls.contains("shortcuts-table")
      || cls.contains("log-pane")
      || cls.contains("activity-view")
      || cls.contains("activity-body")
    ) {
      return 400;
    }
    return 24;
  });
  const clientH = vi.spyOn(HTMLElement.prototype, "clientHeight", "get").mockImplementation(function () {
    return this.offsetHeight;
  });
  const clientW = vi.spyOn(HTMLElement.prototype, "clientWidth", "get").mockImplementation(function () {
    return this.offsetWidth;
  });
  const rect = vi.spyOn(HTMLElement.prototype, "getBoundingClientRect").mockImplementation(function () {
    const h = this.offsetHeight;
    const w = this.offsetWidth;
    return { x: 0, y: 0, top: 0, left: 0, bottom: h, right: w, width: w, height: h, toJSON() { return this; } };
  });
  return () => {
    width.mockRestore();
    height.mockRestore();
    clientH.mockRestore();
    clientW.mockRestore();
    rect.mockRestore();
  };
}
