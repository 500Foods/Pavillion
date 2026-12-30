/**
 * @vitest-environment jsdom
 */
import { DateTime } from "luxon";
import { expect, test } from "vitest";
import { configureFormats } from "../formats.js";
import { dateGroupLabel, dateGroupOrder, domainGroupOrder, senderDomain } from "./groups.js";

const zone = "America/Vancouver";

function at(year, month, day) {
  return DateTime.fromObject({ year, month, day, hour: 12 }, { zone }).toMillis();
}

test("date groups are exclusive and run oldest at the top", () => {
  configureFormats({ timezone: zone, timeFormat: "24h", formats: { locale: "en" }, systemZone: zone });
  /* Thursday, so Monday is This Week and not Yesterday. Locale en starts the week on Monday. */
  const now = at(2026, 12, 31);
  expect(dateGroupLabel(at(2026, 12, 31), now)).toBe("Today");
  expect(dateGroupLabel(at(2026, 12, 30), now)).toBe("Yesterday");
  expect(dateGroupLabel(at(2026, 12, 28), now)).toBe("This Week");
  expect(dateGroupLabel(at(2026, 12, 27), now)).toBe("Last Week");
  expect(dateGroupLabel(at(2026, 12, 21), now)).toBe("Last Week");
  expect(dateGroupLabel(at(2026, 12, 1), now)).toBe("This Month");
  expect(dateGroupLabel(at(2026, 11, 15), now)).toBe("Last Month");
  expect(dateGroupLabel(at(2026, 3, 1), now)).toBe("This Year");
  expect(dateGroupLabel(at(2025, 6, 1), now)).toBe("Last Year");
  expect(dateGroupLabel(at(2024, 6, 1), now)).toBe("2024");
  expect(dateGroupLabel("nope", now)).toBe("Unknown");
  expect(dateGroupOrder(["Today", "2024", "Last Year", "This Week", "2020", "Unknown"])).toEqual([
    "Unknown", "2020", "2024", "Last Year", "This Week", "Today",
  ]);
});

test("domain groups use the sender host and sort the name, with Unknown last", () => {
  expect(senderDomain({ fromDomain: "Example.COM" })).toBe("example.com");
  expect(senderDomain({ from: "Ann" })).toBe("Unknown");
  expect(senderDomain({ from: "a@b.co" })).toBe("b.co");
  expect(domainGroupOrder(["zoo.com", "Unknown", "ann.com"])).toEqual(["ann.com", "zoo.com", "Unknown"]);
});
