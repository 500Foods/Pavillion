import { afterEach, expect, test } from "vitest";
import { helpPages } from "./help/pages.js";
import {
  DATE_TOKEN_ROWS,
  DURATION_TOKEN_ROWS,
  SAMPLE_DURATION_MS,
  SAMPLE_INSTANT,
  configureFormats,
  currentZone,
  defaultPattern,
  formatInstant,
  formatTokenTables,
  localeError,
  patternError,
  zoneFallback,
} from "./formats.js";

const OCT = "2026-10-14T17:04:01.123Z";
const SAMPLE = "2026-10-14T22:04:05.006Z";

afterEach(() => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "24h", formats: {}, systemZone: "" });
});

test("defaults are 24 h in America/Vancouver and in UTC", () => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "24h", systemZone: "UTC" });
  expect(formatInstant(OCT, "timeSeconds")).toBe("10:04:01.123");
  expect(formatInstant(OCT, "time")).toBe("10:04");
  expect(formatInstant(OCT, "date")).toBe("2026-10-14");
  expect(formatInstant(OCT, "datetime")).toBe("2026-10-14 10:04");
  expect(formatInstant(SAMPLE, "weekday")).toBe("Wednesday");
  expect(formatInstant(SAMPLE_DURATION_MS, "duration")).toBe("3:04:05");
  configureFormats({ timezone: "UTC", timeFormat: "24h", systemZone: "America/Vancouver" });
  expect(formatInstant(OCT, "timeSeconds")).toBe("17:04:01.123");
  expect(formatInstant(OCT, "datetime")).toBe("2026-10-14 17:04");
});

test("a Vancouver spring-forward skips the missing hour", () => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "24h", systemZone: "" });
  const clock = (iso) => formatInstant(iso, "time", { patterns: { time: "HH:mm ZZZZ" } });
  expect(clock("2026-03-08T09:30:00.000Z")).toBe("01:30 PST");
  expect(clock("2026-03-08T10:30:00.000Z")).toBe("03:30 PDT");
  expect(clock("2026-11-01T08:30:00.000Z")).toBe("01:30 PDT");
  /* 09:30Z on 2026-11-01. tzdata before 2026b falls back to 01:30 PST.
     tzdata 2026b keeps British Columbia on -07: 02:30 MST there, and
     02:30 PDT where ICU has the offset and still says PDT. */
  expect(["01:30 PST", "02:30 PDT", "02:30 MST"]).toContain(clock("2026-11-01T09:30:00.000Z"));
});

test("12 h is the default until a saved time string differs from it", () => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "12h", systemZone: "" });
  expect(defaultPattern("time", "12h")).toBe("h:mm a");
  expect(formatInstant(OCT, "time")).toBe("10:04 AM");
  expect(formatInstant(OCT, "timeSeconds")).toBe("10:04:01.123 AM");
  expect(formatInstant(OCT, "datetime")).toBe("2026-10-14 10:04 AM");
  configureFormats({
    timezone: "America/Vancouver",
    timeFormat: "12h",
    formats: { time: "HH:mm" },
    systemZone: "",
  });
  expect(formatInstant(OCT, "time")).toBe("10:04");
  expect(formatInstant(OCT, "datetime")).toBe("2026-10-14 10:04 AM");
});

test("dateShort uses the time today, the short date this year, and the date after that", () => {
  configureFormats({ timezone: "America/Vancouver", timeFormat: "24h", systemZone: "" });
  expect(formatInstant(SAMPLE, "dateShort", { now: SAMPLE_INSTANT })).toBe("15:04");
  expect(formatInstant(SAMPLE, "dateShort", { now: Date.parse("2026-01-02T20:00:00.000Z") })).toBe("Oct 14");
  expect(formatInstant(SAMPLE, "dateShort", { now: Date.parse("2027-06-01T19:00:00.000Z") })).toBe("2026-10-14");
});

test("an invalid format string is refused, and a locale or zone falls back", () => {
  expect(patternError("time", "nope")).toBe("Unknown token n");
  expect(patternError("date", "")).toBe("Enter a format");
  expect(patternError("date", "'yyyy")).toBe("A quote is not closed");
  expect(patternError("relative", "soon")).toBe("Relative is long, short, or narrow");
  expect(patternError("duration", "h:mm:ss")).toBe("");
  expect(localeError("not a locale !!!")).not.toBe("");
  expect(zoneFallback("Not/AZone", "UTC")).toBe("UTC");
  expect(zoneFallback("Not/AZone", "Also/Bad")).toBe("America/Vancouver");
  expect(zoneFallback("America/Vancouver", "UTC")).toBe("America/Vancouver");
  configureFormats({ timezone: "Not/AZone", systemZone: "UTC", timeFormat: "24h" });
  expect(currentZone()).toBe("UTC");
  configureFormats({ timezone: "Missing/Zone", systemZone: "Missing/Zone", timeFormat: "24h" });
  expect(currentZone()).toBe("America/Vancouver");
});

test("relative and a French month follow the locale", () => {
  configureFormats({
    timezone: "America/Vancouver",
    timeFormat: "24h",
    formats: { locale: "fr", date: "MMMM", relative: "long" },
    systemZone: "",
  });
  expect(formatInstant(SAMPLE, "date")).toMatch(/octobre/i);
  expect(formatInstant(SAMPLE, "relative", { now: Date.parse("2026-10-23T22:04:05.006Z") })).toMatch(/jour/);
});

test("Help lists the format tokens and the export split", () => {
  const formats = helpPages.find((page) => page.id === "settings.formats");
  const linkText = (formats.links || []).map((link) => `${link.before || ""}${link.label || ""}${link.after || ""}`).join("\n");
  expect(`${formats.paragraphs.join("\n")}\n${linkText}`).toContain("Tokens");
  expect(formats.links.some((link) => link.id === "settings.formats.tokens")).toBe(true);
  const tokens = helpPages.find((page) => page.id === "settings.formats.tokens");
  const text = tokens.paragraphs.join("\n");
  expect(text).toContain("yyyy-MMM-dd (EEE) HH:mm");
  expect(text).toContain("2026-Oct-14 (Wed) 15:04");
  expect(text).toContain("https://moment.github.io/luxon/#/formatting?id=table-of-tokens");
  const tables = formatTokenTables();
  const flat = tables.flatMap((table) => table.rows.flat()).join("\n");
  for (const token of ["yyyy", "yy", "MM", "M", "MMM", "MMMM", "dd", "d", "EEE", "EEEE", "HH", "H", "hh", "h", "mm", "ss", "SSS", "a", "ZZ", "ZZZZ", "z"]) {
    expect(flat).toContain(token);
  }
  expect(flat).toContain("Wednesday");
  expect(tables[0].rows.find((row) => row[0] === "EEE")[2]).toBe("Wed");
  expect(tables[1].rows.find((row) => row[0] === "m")[2]).toBe("184");
  for (const row of DATE_TOKEN_ROWS) {
    expect(patternError("date", row.token)).toBe("");
  }
  for (const row of DURATION_TOKEN_ROWS) {
    expect(patternError("duration", row.token)).toBe("");
  }
  expect(patternError("date", "EE")).toBe("Unknown token EE");
  expect(patternError("date", "SS")).toBe("Unknown token SS");
  expect(patternError("duration", "EEE")).toBe("Unknown token EEE");
  const activity = helpPages.find((page) => page.id === "activity.log").paragraphs.join("\n");
  expect(activity).toContain("display lines");
  const logging = helpPages.find((page) => page.id === "developer.logging").paragraphs.join("\n");
  expect(logging).toContain("export.write_text");
  expect(logging).toContain("log.export still writes UTC lines");
});
