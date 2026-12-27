/* Composer status-bar stats. Same parts as the reader footer.
   The core supplies wordCount and readingGrade. files is the non-inline
   attachment count. */

function groupDigits(text) {
  const [whole, frac] = String(text).split(".");
  const grouped = whole.replace(/\B(?=(\d{3})+(?!\d))/g, ",");
  return frac != null ? `${grouped}.${frac}` : grouped;
}

export function formatAttachSize(size) {
  if (!Number.isInteger(size) || size < 0) {
    return "";
  }
  if (size < 1024) {
    return `${groupDigits(size)} b`;
  }
  if (size < 1024 * 1024) {
    const kb = size / 1024;
    const shown = Number.isInteger(kb) ? String(kb) : kb.toFixed(1);
    return `${groupDigits(shown)} kb`;
  }
  const mb = size / (1024 * 1024);
  const shown = Number.isInteger(mb) ? String(mb) : mb.toFixed(2);
  return `${groupDigits(shown)} mb`;
}

function readingWpmOf(value) {
  return Number.isInteger(value) && value >= 50 && value <= 1000 ? value : 250;
}

export function utf8Size(text) {
  return new TextEncoder().encode(typeof text === "string" ? text : "").length;
}

export function composeStatsText(record, wpm) {
  const parts = [];
  const words = Number.isSafeInteger(record.wordCount) && record.wordCount > 0 ? record.wordCount : 0;
  const files = Number.isInteger(record.files) && record.files > 0 ? record.files : 0;
  const rate = readingWpmOf(wpm);
  if (Number.isSafeInteger(record.size) && record.size > 0) {
    parts.push(formatAttachSize(record.size));
  }
  if (words === 1) {
    parts.push("1 word");
  } else if (words > 1) {
    parts.push(`${groupDigits(words)} words`);
  }
  if (files === 1) {
    parts.push("1 file");
  } else if (files > 1) {
    parts.push(`${groupDigits(files)} files`);
  }
  if (Number.isInteger(record.readingGrade) && record.readingGrade > 0) {
    parts.push(`Grade ${record.readingGrade}`);
  }
  if (words > 0) {
    parts.push(`${Math.max(1, Math.ceil(words / rate))}m`);
  }
  return parts.join(" · ");
}
