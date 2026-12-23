/* The six row marks. The strip reads them. The radial menu writes them. */

export const MARKS = ["heart", "star", "bookmark", "tag", "clock", "briefcase"];

export const MARK_LABELS = {
  heart: "Heart",
  star: "Star",
  bookmark: "Bookmark",
  tag: "Tag",
  clock: "Clock",
  briefcase: "Briefcase",
};

export function marksOf(row) {
  if (!row || !Array.isArray(row.marks)) {
    return [];
  }
  return row.marks.filter((name) => MARKS.includes(name));
}

export function hasMarks(row, pressed) {
  const have = new Set(marksOf(row));
  return pressed.every((name) => have.has(name));
}

export function marksMapOf(raw) {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    return {};
  }
  const out = {};
  for (const [key, value] of Object.entries(raw)) {
    if (typeof key !== "string" || key === "" || key.length > 80) {
      continue;
    }
    const marks = [...new Set(marksOf({ marks: Array.isArray(value) ? value : [] }))];
    if (marks.length > 0) {
      out[key] = marks;
    }
  }
  return out;
}

export function toggleMark(marks, name) {
  const next = marksOf({ marks });
  if (!MARKS.includes(name)) {
    return next;
  }
  if (next.includes(name)) {
    return next.filter((item) => item !== name);
  }
  return [...next, name];
}
