/* Store an SVG asset without loading the Icons panel or the Wizard. */
export function utf8Base64(text) {
  const bytes = new TextEncoder().encode(text);
  let bin = "";
  for (const byte of bytes) {
    bin += String.fromCharCode(byte);
  }
  return btoa(bin);
}

export async function storeSvgText(api, svg) {
  return api.asset.put({ mime: "image/svg+xml", kind: "svg", base64: utf8Base64(svg) });
}
