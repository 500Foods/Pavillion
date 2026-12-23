import { bytesToBase64 } from "./icons/bytes.js";
import { listCsv } from "./list-csv.js";
import { postStatus } from "./status.js";

const WRITE_MAX = 8 * 1024 * 1024;

function cellText(value) {
  let text = typeof value === "boolean" ? (value ? "yes" : "no") : String(value ?? "");
  if (/^\s*[=+\-@]/.test(text)) text = `'${text}`;
  return text;
}

function tableBody(rows, fields) {
  return (rows || []).map((row) => fields.map((field) => cellText(row[field])));
}

export function listXls(rows, fields, titles) {
  return import("xlsx").then((XLSX) => {
    const sheet = XLSX.utils.aoa_to_sheet([titles, ...tableBody(rows, fields)]);
    const book = XLSX.utils.book_new();
    XLSX.utils.book_append_sheet(book, sheet, "Sheet1");
    const out = XLSX.write(book, { type: "array", bookType: "xlsx" });
    return out instanceof Uint8Array ? out : new Uint8Array(out);
  });
}

export function listPdf(rows, fields, titles) {
  return Promise.all([import("jspdf"), import("jspdf-autotable")]).then(([jspdf, auto]) => {
    const doc = new jspdf.jsPDF({ orientation: "landscape", unit: "pt", format: "letter" });
    auto.default(doc, {
      head: [titles],
      body: tableBody(rows, fields),
      styles: { fontSize: 8, cellPadding: 3 },
    });
    return new Uint8Array(doc.output("arraybuffer"));
  });
}

async function pickPath(host, name, format) {
  if (!host?.dialog?.save) throw new Error("Export is not available");
  const ext = format === "xls" ? "xlsx" : format;
  const label = format === "xls" ? "XLS" : format.toUpperCase();
  return host.dialog.save({
    title: `Export ${name}`,
    defaultPath: `pavillion-${name}.${ext}`,
    filters: [{ name: label, extensions: [ext] }],
  });
}

export async function saveListExport(api, host, name, format, rows, fields, titles) {
  const kind = format === "xls" || format === "pdf" ? format : "csv";
  if (kind === "csv") {
    const text = listCsv(rows, fields, titles);
    if (new TextEncoder().encode(JSON.stringify({ text })).length > 2000000) {
      throw new Error("The list is too large to export. Filter the list and try again.");
    }
    const path = await pickPath(host, name, "csv");
    if (!path) return false;
    await api.exports.writeText({ path, text });
    postStatus("Exported");
    return true;
  }
  const bytes = kind === "xls" ? await listXls(rows, fields, titles) : await listPdf(rows, fields, titles);
  if (bytes.length > WRITE_MAX) {
    throw new Error("The list is too large to export. Filter the list and try again.");
  }
  const path = await pickPath(host, name, kind);
  if (!path) return false;
  await api.exports.writeBytes({ path, base64: bytesToBase64(bytes) });
  postStatus("Exported");
  return true;
}

export function exportMenuItems(onPick) {
  return [
    { label: "CSV", onSelect: () => onPick("csv") },
    { label: "XLS", onSelect: () => onPick("xls") },
    { label: "PDF", onSelect: () => onPick("pdf") },
  ];
}

export function settingsMenuItems() {
  return [
    { label: "Summary: table totals", current: true, disabled: true },
    { label: "Filters", disabled: true },
    { label: "Groups", disabled: true },
  ];
}
