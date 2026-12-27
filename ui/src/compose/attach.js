/* O-4 composer attachments. Stored HTML uses cid:. The editor previews
   pav-blob URLs. Chips list non-inline files. */

export function blobUrl(raId, hash) {
  const ra = typeof raId === "string" ? raId : "";
  const id = typeof hash === "string" ? hash : "";
  return `pav-blob://localhost/${ra}/${id}`;
}

export function previewHtml(html, attachments, raId) {
  let out = typeof html === "string" ? html : "";
  const rows = Array.isArray(attachments) ? attachments : [];
  for (const row of rows) {
    if (!row || typeof row.hash !== "string" || row.hash === "" || typeof row.cid !== "string" || row.cid === "") {
      continue;
    }
    const blob = blobUrl(raId, row.hash);
    out = out.split(`cid:${row.cid}`).join(blob);
    out = out.split(`cid:<${row.cid}>`).join(blob);
  }
  return out;
}

export function fileAttachments(attachments) {
  return (Array.isArray(attachments) ? attachments : []).filter((row) => row && row.inline !== true);
}

export function fileCount(attachments) {
  return fileAttachments(attachments).length;
}

export function pathsOf(picked) {
  if (typeof picked === "string" && picked !== "") {
    return [picked];
  }
  if (!Array.isArray(picked)) {
    return [];
  }
  return picked.filter((path) => typeof path === "string" && path !== "");
}

export function baseName(path) {
  const text = typeof path === "string" ? path : "";
  const slash = Math.max(text.lastIndexOf("/"), text.lastIndexOf("\\"));
  return slash >= 0 && slash + 1 < text.length ? text.slice(slash + 1) : text;
}

export function wrapSignature(html) {
  const body = typeof html === "string" ? html : "";
  return `<div class="pav-signature">${body}</div>`;
}
