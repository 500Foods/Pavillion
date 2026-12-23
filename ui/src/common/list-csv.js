import { postStatus } from "./status.js";

function cell(value) {
  let text = typeof value === "boolean" ? (value ? "yes" : "no") : String(value ?? "");
  // Spreadsheet readers can treat leading whitespace followed by a formula as executable.
  if (/^\s*[=+\-@]/.test(text)) text = `'${text}`;
  return /[",\r\n]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
}

export function listCsv(rows, fields, titles) {
  const lines = [titles.map(cell).join(",")];
  for (const row of rows) lines.push(fields.map((field) => cell(row[field])).join(","));
  return `${lines.join("\r\n")}\r\n`;
}

export async function saveListCsv(api, host, name, text) {
  if (!host?.dialog?.save) throw new Error("Export is not available");
  if (new TextEncoder().encode(JSON.stringify({ text })).length > 2000000) {
    throw new Error("The list is too large to export. Filter the list and try again.");
  }
  const path = await host.dialog.save({
    title: `Export ${name}`,
    defaultPath: `pavillion-${name}.csv`,
    filters: [{ name: "CSV", extensions: ["csv"] }],
  });
  if (!path) return false;
  await api.exports.writeText({ path, text });
  postStatus("Exported");
  return true;
}
