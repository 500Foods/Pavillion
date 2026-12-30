/* Threaded list order: oldest thread first, oldest to newest inside.
   The newest conversation is at the bottom. */

export function viewKeyOf(mailboxId, searching) {
  if (searching) {
    return "search";
  }
  return typeof mailboxId === "string" ? mailboxId : "";
}

/* A stored true is Threaded. Date and Domain share this map. */
export function listModeOn(map, viewKey) {
  if (!map || typeof viewKey !== "string" || viewKey === "") {
    return "unthreaded";
  }
  const value = map[viewKey];
  if (value === true || value === "threaded") {
    return "threaded";
  }
  if (value === "date" || value === "domain") {
    return value;
  }
  return "unthreaded";
}

export function threadedOn(map, viewKey) {
  return listModeOn(map, viewKey) === "threaded";
}

export function groupThreaded(rows) {
  const list = Array.isArray(rows) ? rows.filter((row) => row && typeof row === "object") : [];
  const groups = new Map();
  list.forEach((row, index) => {
    const threadId = typeof row.threadId === "string" && row.threadId !== "" ? row.threadId : `solo:${row.id || index}`;
    if (!groups.has(threadId)) {
      groups.set(threadId, []);
    }
    groups.get(threadId).push(row);
  });
  const ordered = [...groups.values()].map((members) => {
    const sorted = members.slice().sort((a, b) => {
      const at = Number(a.receivedAt) || 0;
      const bt = Number(b.receivedAt) || 0;
      if (at !== bt) {
        return at - bt;
      }
      return String(a.id || "").localeCompare(String(b.id || ""));
    });
    const newest = sorted.reduce((best, row) => {
      const at = Number(row.receivedAt) || 0;
      return at > best ? at : best;
    }, 0);
    const newestId = sorted.reduce((best, row) => {
      const at = Number(row.receivedAt) || 0;
      return at >= newest ? String(row.id || "") : best;
    }, "");
    return { newest, newestId, rows: sorted };
  });
  ordered.sort((a, b) => {
    if (a.newest !== b.newest) {
      return a.newest - b.newest;
    }
    return String(a.newestId).localeCompare(String(b.newestId));
  });
  const out = [];
  for (const group of ordered) {
    group.rows.forEach((row, index) => {
      out.push({ ...row, threadIndent: index });
    });
  }
  return out;
}
