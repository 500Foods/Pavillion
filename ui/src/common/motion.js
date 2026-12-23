/* Shared open/close duration (D Lock, Settings → Limits). 0 is instant.
   prefers-reduced-motion still wins. */

export const MOTION_DEFAULT = 600;
export const MOTION_MIN = 0;
export const MOTION_MAX = 2500;

let current = MOTION_DEFAULT;

export function motionMsOf(raw) {
  const number = typeof raw === "number" ? raw : Number.parseInt(raw, 10);
  if (!Number.isFinite(number)) {
    return MOTION_DEFAULT;
  }
  return Math.min(MOTION_MAX, Math.max(MOTION_MIN, Math.round(number)));
}

export function reducedMotion(doc = globalThis.document) {
  try {
    const view = (doc && doc.defaultView) || globalThis;
    return Boolean(view.matchMedia && view.matchMedia("(prefers-reduced-motion: reduce)").matches);
  } catch {
    return false;
  }
}

export function applyMotion(ms, root) {
  current = motionMsOf(ms);
  const host = root || (globalThis.document && globalThis.document.querySelector(".pav-root"));
  if (host && host.style) {
    host.style.setProperty("--pav-motion", `${current}ms`);
  }
  return current;
}

export function motionMs() {
  return current;
}

export function motionDuration(doc) {
  if (reducedMotion(doc) || current <= 0) {
    return 0;
  }
  return current;
}
