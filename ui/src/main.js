import "@fortawesome/fontawesome-free/css/all.min.css";
import { createApi } from "./api.js";
import { mount } from "./index.js";
import { tauriHost, tauriTransport } from "./transport/tauri.js";
import { clampUi } from "./prefs.js";
import { installLogHooks } from "./log.js";
import { defaultLibraries, mergeShippedLibraries } from "./common/iconhosts.js";
import { librariesFromKit, librariesWithThemeKit, loadIconLibraries } from "./common/icons/libraries.js";
import { warmPaintedIcons } from "./compose/host.js";

const api = createApi(tauriTransport());
const hostServices = tauriHost();
hostServices.onTheme = (resolved) => {
  document.documentElement.dataset.pavTheme = resolved === "light" ? "light" : "dark";
};
/* Enabled libraries start as soon as the saved list is known, so the download
   overlaps painting the local store. The splash stays up until they settle.
   The free set is already in the page. */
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

let libraryNoted = false;

function noteLibrary(how) {
  if (libraryNoted) {
    return;
  }
  libraryNoted = true;
  const which = kitScriptOn ? "icon library" : "bundled icons";
  markKit(`wait stop: ${which} (${how})`);
}

function releaseLibraries() {
  librariesLive = true;
  if (librariesQueued === null) {
    return;
  }
  const list = librariesQueued;
  librariesQueued = null;
  markKit(kitScriptOn ? "wait start: icon library" : "wait start: bundled icons");
  librariesReady = loadIconLibraries(list).then(
    () => {
      noteLibrary(kitFailed() ? "failed" : "loaded");
    },
    () => {
      noteLibrary("failed");
    },
  );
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

/* The shell keeps the native splash up until this event, then fades it out
   (D-UI.md Native splash). Sent after the shell has mounted and the icon
   swap has finished, so the cover is what waits for the kit. The swap stays
   off the synchronous path: that walk blocks the main thread and the page
   never says ready. The 12 s cap is the give-up. The shell gives up after
   20 s only when this event never arrives. Rust ignores a second send. The
   shell emits pav-splash-closed when the fade finishes. The first sync
   waits for that, then five seconds, so it does not run while the swap
   still owns the main thread. */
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
   it. The loader's own load event still comes before any icon is drawn.
   While the bundle converts, Font Awesome puts fontawesome-i2svg-pending
   on <html> and then swaps it for fontawesome-i2svg-complete. The class
   can arrive on an empty document and go pending again once mount adds
   icons. The window is already shown under the splash, so a frame can
   run. It is quiet only when complete is set and pending is not. */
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

/* The splash is still up. The library wait stops when the script settles,
   which may already have happened while the shell was painting. A swap that
   never settles is logged as given up, and the page still says ready. */
async function settleIcons() {
  const deadline = Date.now() + KIT_WAIT_MS;
  const remaining = () => Math.max(0, deadline - Date.now());
  const loaded = await Promise.race([
    librariesReady.then(() => "loaded", () => "failed"),
    sleep(remaining()).then(() => "gave up"),
  ]);
  if (loaded === "gave up") {
    noteLibrary(kitFailed() ? "failed" : "gave up");
  }
  markKit("wait start: icon fonts");
  const fonts = await Promise.race([
    libraryFonts().then(() => "ready"),
    sleep(remaining()).then(() => "gave up"),
  ]);
  markKit(`wait stop: icon fonts (${fonts})`);
  if (!kitScriptOn || kitFailed()) {
    return;
  }
  markKit("wait start: icon swap");
  await iconsSwapped(remaining);
  markKit(`wait stop: icon swap (${iconsQuiet() ? "ready" : kitFailed() ? "failed" : "gave up"})`);
}

function appReady() {
  hostServices.appReady();
}

/* One call, five seconds after the cover is gone. The cover does not start
   fading until the icon swap above has finished or given up. */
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
  markKit("wait start: icon list");
  await initIcons();
  markKit("wait stop: icon list (ready)");
  releaseLibraries();
  markKit("wait start: shell");
  await mount(document.querySelector("#app"), api, { hostServices });
  markKit("wait stop: shell (ready)");
} catch (err) {
  markKit(`wait stop: shell (failed)`);
  log("ui", "error", `startup failed: ${err instanceof Error ? err.message : String(err)}`);
} finally {
  await settleIcons();
  appReady();
  scheduleLaunchSync();
  void warmPaintedIcons(document);
}
