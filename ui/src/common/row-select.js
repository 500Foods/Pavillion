/* A view that shows rows keeps one selected. When the current id is gone,
   the next shown id is used, or the previous one when the missing row was last. */

export function shownIds(ids) {
  if (!Array.isArray(ids)) {
    return [];
  }
  return ids.filter((id) => typeof id === "string" && id !== "");
}

export function keepSelected(shown, current, previous) {
  const ids = shownIds(shown);
  if (ids.length === 0) {
    return "";
  }
  if (typeof current === "string" && current !== "" && ids.includes(current)) {
    return current;
  }
  const prev = shownIds(previous);
  const at = typeof current === "string" && current !== "" ? prev.indexOf(current) : -1;
  if (at >= 0) {
    for (let i = at + 1; i < prev.length; i += 1) {
      if (ids.includes(prev[i])) {
        return prev[i];
      }
    }
    for (let i = at - 1; i >= 0; i -= 1) {
      if (ids.includes(prev[i])) {
        return prev[i];
      }
    }
  }
  return ids[0];
}
