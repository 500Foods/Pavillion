import { sanitizeIconHtml } from "../common/iconsan.js";
import { assetId } from "../common/icons/snippet.js";
import { marksOf } from "../common/marks.js";

// Only editable settings travel. Never serialize a profile row or a live form:
// neither local identity nor a previous server's verification is portable.
const TEXT = [
  "name", "email", "displayName", "groupName", "organization", "replyAddress",
  "username", "kind", "auth", "color", "icon", "fetchBodies", "mailVia",
  "sessionUrl", "apiUrl", "apiUrlDetected", "caFile",
  "imapHost", "imapSecurity", "smtpHost", "smtpSecurity",
];
const FLAGS = [
  "enabled", "syncMail", "syncContacts", "syncCalendars", "syncFiles",
  "sessionOn", "apiOn", "imapOn", "smtpOn", "caOn",
];
const MAX_ICON = 1024 * 1024;

function settings(row) {
  const copy = {};
  for (const field of TEXT) {
    if (typeof row?.[field] === "string") copy[field] = row[field];
  }
  for (const field of FLAGS) {
    if (typeof row?.[field] === "boolean") copy[field] = row[field];
  }
  for (const field of ["imapPort", "smtpPort"]) {
    if (Number.isInteger(row?.[field])) copy[field] = row[field];
  }
  copy.marks = [...new Set(marksOf(row))];
  return copy;
}

export async function accountDocument(api, row) {
  const account = settings(row);
  const pack = { kind: "pavillion.account", version: 1, account };
  const id = assetId(account.icon);
  if (id) {
    const { mime, base64 } = await api.asset.read({ id, offset: 0, len: MAX_ICON });
    if (!base64 || (atob(base64).length === MAX_ICON &&
        (await api.asset.read({ id, offset: MAX_ICON, len: 1 })).base64)) {
      throw new Error("The account icon is empty or larger than 1 MiB.");
    }
    pack.asset = { mime, base64 };
  }
  const text = JSON.stringify(pack, null, 2);
  if (new TextEncoder().encode(text).length > 1536 * 1024) throw new Error("Account file is too large.");
  return text;
}

export async function accountFromText(api, text) {
  const invalid = new Error("Not a valid Pavillion account file.");
  let pack;
  try {
    pack = JSON.parse(text);
  } catch {
    throw invalid;
  }
  if (pack?.kind !== "pavillion.account" || pack.version !== 1) throw invalid;
  const account = settings(pack.account);
  if (!account.name?.trim() || !account.username?.trim() || !["jmap", "imap"].includes(account.kind) ||
      (account.auth && account.auth !== "basic") ||
      (account.fetchBodies && !["none", "recent", "all"].includes(account.fetchBodies)) ||
      (account.icon && !sanitizeIconHtml(account.icon).ok)) throw invalid;
  for (const url of [account.sessionUrl, account.apiUrl, account.apiUrlDetected]) {
    if (url && !url.startsWith("https://")) throw invalid;
  }
  const id = assetId(account.icon);
  if (id) {
    const { mime, base64 } = pack.asset || {};
    if (!["image/png", "image/svg+xml"].includes(mime) || typeof base64 !== "string" || !base64) throw invalid;
    const result = await api.asset.put({ mime, base64, kind: mime === "image/png" ? "png-render" : "svg" });
    if (result.id !== id) throw new Error("The embedded icon does not match the account.");
  }
  return account;
}
