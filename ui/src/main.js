import "@fortawesome/fontawesome-free/css/all.min.css";
import { createApi } from "./api.js";
import { mount } from "./index.js";
import { tauriHost, tauriTransport } from "./transport/tauri.js";
import { clampUi } from "./prefs.js";
import { installLogHooks } from "./log.js";
import { defaultLibraries, mergeShippedLibraries } from "./common/iconhosts.js";
import { librariesFromKit, librariesWithThemeKit, loadIconLibraries } from "./common/icons/libraries.js";

const api = createApi(tauriTransport());
const hostServices = tauriHost();
hostServices.onTheme = (resolved) => {
  document.documentElement.dataset.pavTheme = resolved === "light" ? "light" : "dark";
};
/* Enabled libraries start as soon as the saved list is known, so the download
   overlaps painting the local store. The splash stays up until every one of
   them has settled. The free set is already in the page. */
let librariesQueued = null;
let librariesHeld = null;
let librariesLive = false;
let librariesReady = Promise.resolve();
let kitScriptOn = false;
let launchSyncSent = false;

function listUsesKit(list) {
  return Array.isArray(list) && list.some((entry) => (
    entry
    && entry.enabled === true
    && typeof entry.url === "string"
    && entry.url.includes("kit.fontawesome.com")
  ));
}

function requestLibraries(list) {
  librariesHeld = list;
  kitScriptOn = listUsesKit(list);
  if (librariesLive) {
    librariesReady = loadIconLibraries(list);
    return;
  }
  librariesQueued = list;
}

function releaseLibraries() {
  librariesLive = true;
  if (librariesQueued === null) {
    return;
  }
  const list = librariesQueued;
  librariesQueued = null;
  librariesReady = loadIconLibraries(list);
  markKit(kitScriptOn ? "icon libraries: kit loading" : "icon libraries: bundled");
}

/* A file theme may name a kit. That does not replace a saved library list,
   and it does not turn a disabled Font Awesome row on. */
hostServices.loadKit = (kit) => {
  if (!Array.isArray(librariesHeld)) {
    return;
  }
  const next = librariesWithThemeKit(librariesHeld, kit);
  if (next === librariesHeld) {
    return;
  }
  requestLibraries(next);
};
hostServices.loadLibraries = requestLibraries;
installLogHooks(api);
if (import.meta.env.DEV) {
  window.pav = api;
}

function log(subsystem, level, message) {
  return api.log.client({ subsystem, level, message });
}

function markKit(message) {
  void Promise.resolve(log("ui", "debug", message)).catch(() => {});
}

export function reloadIcons() {
  window.location.reload();
}

async function initIcons() {
  try {
    const stored = clampUi(await api.prefs.ui.get());
    const list = Array.isArray(stored.iconLibraries)
      ? mergeShippedLibraries(stored.iconLibraries)
      : librariesFromKit(stored.fontawesome_kit, defaultLibraries());
    requestLibraries(list);
  } catch (err) {
    requestLibraries(defaultLibraries());
    log("ui", "error", `icon libraries failed: ${err instanceof Error ? err.message : String(err)}`);
  }
}

function afterFirstPaint() {
  return new Promise((resolve) => {
    requestAnimationFrame(() => requestAnimationFrame(resolve));
  });
}

hostServices.reload = () => reloadIcons();

/* The shell keeps the window hidden behind its native splash until this
   event, then shows the window and fades the splash out (D-UI.md Native
   splash). Sent after the mounted shell has laid out and every enabled
   icon library has settled, so the first frame is the set the profile
   asked for. The shell gives up after 20 s. Or on failure. A hidden WebKit
   view may not run animation frames, so a short timer stands in for the
   first paint. Rust ignores a second send. The shell emits
   pav-splash-closed when that fade finishes. */
/* Longest the splash waits for the enabled libraries, from the moment the
   local store has painted. The shell fallback is 20 s, so a slow library
   still finishes behind the splash. */
const KIT_WAIT_MS = 12000;
/* Five seconds after the cover is gone, then the first sync. */
const LAUNCH_SYNC_DELAY_MS = 5000;
/* If pav-splash-closed never arrives. The cover's own minimum is 3.2 s. */
const SPLASH_GONE_CAP_MS = 4000;

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function paintFrame() {
  return Promise.race([afterFirstPaint(), sleep(32)]);
}

function kitFailed() {
  return [...document.querySelectorAll("script[data-pav-library]")].some((node) => (
    node.dataset.pavLibraryState === "error"
    && typeof node.src === "string"
    && node.src.includes("kit.fontawesome.com")
  ));
}

/* The kit script only loads a loader: it then fetches the bundle and runs
   it. data-mutate-approach="sync" on that tag makes the swap happen in the
   turn that finds the icons, not on a later animation frame. The loader's
   own load event still comes before any icon is drawn. While the bundle
   converts, Font Awesome puts fontawesome-i2svg-pending on <html> and then
   swaps it for fontawesome-i2svg-complete. The class can arrive on an empty
   document and go pending again once mount adds icons, so the wait is after
   the local DOM exists, and it is quiet only when complete is set and
   pending is not. */
function iconsQuiet() {
  const html = document.documentElement;
  return html.classList.contains("fontawesome-i2svg-complete")
    && !html.classList.contains("fontawesome-i2svg-pending");
}

function iconsQuietOrFailed(ms) {
  const html = document.documentElement;
  if (iconsQuiet() || kitFailed()) {
    return Promise.resolve();
  }
  return new Promise((resolve) => {
    let observer = null;
    const timer = setTimeout(() => {
      if (observer) {
        observer.disconnect();
      }
      resolve();
    }, ms);
    observer = new MutationObserver(() => {
      if (iconsQuiet() || kitFailed()) {
        clearTimeout(timer);
        observer.disconnect();
        resolve();
      }
    });
    observer.observe(html, { attributes: true, attributeFilter: ["class"] });
  });
}

async function iconsSwapped(remaining) {
  while (remaining() > 0) {
    if (kitFailed()) {
      return;
    }
    await iconsQuietOrFailed(remaining());
    if (kitFailed() || remaining() <= 0) {
      return;
    }
    await Promise.race([paintFrame(), sleep(remaining())]);
    if (iconsQuiet()) {
      return;
    }
  }
}

/* Stylesheet load is not font load. Wait for the built-in faces and for
   whatever the enabled libraries queued. A face that fails still resolves. */
function libraryFonts() {
  const fonts = document.fonts;
  if (!fonts) {
    return Promise.resolve();
  }
  const pending = [];
  if (typeof fonts.load === "function") {
    pending.push(fonts.load("900 16px \"Font Awesome 7 Free\""));
    pending.push(fonts.load("400 16px \"Font Awesome 7 Brands\""));
  }
  if (fonts.ready && typeof fonts.ready.then === "function") {
    pending.push(fonts.ready);
  }
  if (pending.length === 0) {
    return Promise.resolve();
  }
  return Promise.all(pending).then(() => {}, () => {});
}

/* Local rows are already in the DOM. Hold the splash until every enabled
   library, its font faces, and a kit's icon swap have finished, then one
   paint. */
async function settleIcons() {
  const deadline = Date.now() + KIT_WAIT_MS;
  const remaining = () => Math.max(0, deadline - Date.now());
  await paintFrame();
  await Promise.race([librariesReady.catch(() => {}), sleep(remaining())]);
  await Promise.race([libraryFonts(), sleep(remaining())]);
  if (kitScriptOn && !kitFailed()) {
    await iconsSwapped(remaining);
  }
  await paintFrame();
  if (kitScriptOn && !iconsQuiet()) {
    markKit(kitFailed() ? "icon libraries: kit failed" : "icon libraries: splash wait elapsed");
    return;
  }
  markKit("icon libraries: ready");
}

function appReady() {
  hostServices.appReady();
}

/* One call, five seconds after the cover is gone. appReady is sent first,
   from the finally below, so a throw still reveals the window. */
function scheduleLaunchSync() {
  if (launchSyncSent) {
    return;
  }
  launchSyncSent = true;
  const closed = typeof hostServices.splashClosed === "function"
    ? hostServices.splashClosed()
    : Promise.resolve();
  Promise.race([closed, sleep(SPLASH_GONE_CAP_MS)])
    .then(() => sleep(LAUNCH_SYNC_DELAY_MS))
    .then(() => api.sync.now({}))
    .catch((err) => {
      log("ui", "error", `launch sync failed: ${err instanceof Error ? err.message : String(err)}`);
    });
}

try {
  await initIcons();
  releaseLibraries();
  await mount(document.querySelector("#app"), api, { hostServices });
  await settleIcons();
} finally {
  appReady();
  scheduleLaunchSync();
}
