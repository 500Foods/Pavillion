import { createForwarder, forwardEvents } from "./log/forward.js";
import { createDialogs } from "./common/dialog.js";
import { installIsolationTest } from "./common/isolation.js";
import { createKeys } from "./common/keys.js";
import { createMenu } from "./common/menu.js";
import { createToaster } from "./common/toast.js";
import { createTooltip } from "./common/tooltip.js";
import { clampMaxTabs, planRestore, serializeTabs, SESSION_MS } from "./shell/session.js";
import { createTabs, KIND_ICONS } from "./shell/tabs.js";
import { createFeatureEditor } from "./shell/features.js";
import { createRailDrag } from "./shell/rail-drag.js";
import { NAV_MAX, barZoomOf, createNavRail } from "./shell/nav-rail.js";
import { createActivityView } from "./activity/view.js";
import { createActivityChrome } from "./activity/chrome.js";
import { noteWatchdogOp, startWatchdogBeat, stopWatchdogBeat } from "./watchdog/beat.js";
import { bindTableTrace, unbindTableTrace } from "./common/table-trace.js";
import { createWatchdogView } from "./watchdog/view.js";
import { createUpdatePie } from "./activity/update-pie.js";
import { createLogSettings } from "./settings/log.js";
import { createLimitsSettings } from "./settings/limits.js";
import { createFormatsSettings } from "./settings/formats.js";
import { createMailSettings } from "./settings/mail.js";
import { createComposerSettings } from "./settings/composer.js";
import { createSignaturesSettings } from "./settings/signatures.js";
import { placeBarTitle } from "./common/module-bar.js";
import { createShortcutsSettings } from "./settings/shortcuts.js";
import { chordsToStored, clampKeyOverrides } from "./common/keys.js";
import { collisionOf } from "./common/shortcut-catalog.js";
import { configureFormats, currentZone, subscribeFormats } from "./formats.js";
import { createBackTracker } from "./help/back.js";
import { createLogView } from "./log/view.js";
import { createMailList } from "./mail/list.js";
import { createMailReader } from "./mail/reader.js";
import {
  contextFromRow,
  contextFromWire,
  createMsgTabs,
  missingMessageTabs,
  rowFromContext,
  tabKeyOf,
  tabTitle,
} from "./mail/msg-tab.js";
import { createDraftTabs, draftTitle } from "./mail/compose.js";
import { dropPaintedIcons, startComposeWarm, stopComposeWarm } from "./compose/host.js";
import { createMailNav, mailOpenId } from "./mail/nav.js";
import { createContactsView } from "./contacts/view.js";
import { createMailSearch } from "./mail/search.js";
import { createMailToolbar, mailboxPath } from "./mail/toolbar.js";
import { createMailActions } from "./mail/actions.js";
import { createFilterStrip, refreshFilterLabels } from "./common/filter-strip.js";
import { marksOf, toggleMark } from "./common/marks.js";
import { bindRowMenu } from "./common/radial-menu.js";
import { renderRow } from "./tree/render.js";
import { defaultLibraries, mergeShippedLibraries } from "./common/iconhosts.js";
import { iconNode, navEntries, paintedKey, registryEntry, setAppliedIcons } from "./common/icons/registry.js";
import { refreshIconLabels, setAppliedLabels } from "./common/icons/labels.js";
import { refreshTableMenuIcons } from "./common/table.js";
import { librariesFromKit } from "./common/icons/libraries.js";
import { readAssetBytes, saveIconFile, storeRenderedPng } from "./common/icons/bytes.js";
import { storeSvgText as putSvgText } from "./common/icons/store-svg.js";
import { createIconSearch } from "./common/icons/search.js";
import { bindColorPicker, colorZoomOf } from "./common/coloris.js";
import { applyMotion } from "./common/motion.js";
import { postStatus, setStatusPoster, shortDuration, STATUS_FADE_MS, STATUS_HOLD_MS, zoomStatus } from "./common/status.js";
import { base64ToBytes, bytesToBase64, createUndo } from "./common/undo.js";
import { DEFAULT_UI, FEATURE_KEYS, RAIL_ITEMS, RAIL_KEYS, chordsOf, clampUi, radialZoomOf, railOf, snapZoom } from "./prefs.js";
import { installScrollbars, refreshScrollbarIcons, relayoutScrollbars, scrollbarZoomTarget, setScrollbarScale } from "./common/scrollbar.js";
import { setMailViewScales } from "./common/htmlpane.js";
import { cleanPlace, cleanScroll, cleanSelected } from "./common/table-place.js";
import {
  THEME_TEMPLATES,
  buildCatalog,
  effectiveChoice,
  liveThemeCss,
  safeAssetUrl,
  schemeOf,
  themeMap,
  unquote,
} from "./theme-catalog.js";
import { normalizeTheme, schemeQuery } from "./theme.js";

let api = null;
let host = null;
let mountRoot = null;
let session = null;
let widgets = null;
let forwarder = null;
let unforward = null;

function log(subsystem, level, message) {
  return api.log.client({ subsystem, level, message });
}

function waitLog(what, how) {
  try {
    void Promise.resolve(log("ui", "debug", `wait ${how}: ${what}`)).catch(() => {});
  } catch {
    /* A mark must not stop the shell. */
  }
}

let ui = clampUi({});
let historyCtl = null;
let scrollbars = null;
let iconPaintStamp = 0;
let lastIconPaintSig = "";

/* shell is the master scale on the root; each pane multiplies on top of it.
   Tables and the mail list use setScale. Color picker, Icon Wizard, Icon results,
   Icon tools, and Icon editor do not. */
const SPLIT_SETTINGS = new Set(["accounts", "icons", "libraries", "assets", "signatures"]);
const zoomPanes = {
  navButtons: ".button-bar",
  navBody: ".nav-body",
  helpIndex: "#help-index",
  helpContent: "#help-article",
  details: ".accounts-form-pane, #libraries-form, #assets-form, #panel-contacts .pane-detail",
};

const MAIL_ZOOM_KEYS = new Set(["mailDetail", "mailPlain", "mailAttachments", "mailHeader", "mailSource"]);
const MAIL_READER_ZOOM_KEYS = new Set([...MAIL_ZOOM_KEYS, "mailWrapper"]);

function zoomClamp(key, value) {
  return snapZoom(value, key);
}

function zoomLabel(scale) {
  return `${Math.round(scale * 100)}%`;
}

function zoomReading(key) {
  if (key === "colorPickerZoom") {
    return ui.colorPickerZoom;
  }
  if (key === "iconWizardZoom") {
    return ui.iconWizardZoom;
  }
  if (key === "iconResultZoom") {
    return ui.iconResultZoom;
  }
  if (key === "iconBenchZoom") {
    return ui.iconBenchZoom;
  }
  if (key === "iconEditorZoom") {
    return ui.iconEditorZoom;
  }
  if (key === "radialZoom") {
    return ui.radialZoom;
  }
  if (key in ui.zoom) {
    return ui.zoom[key];
  }
  return null;
}

function paintZoomSliders() {
  if (!mountRoot) {
    return;
  }
  for (const label of mountRoot.querySelectorAll("[data-zoom]")) {
    const value = zoomReading(label.dataset.zoom);
    if (value === null) {
      continue;
    }
    const input = label.querySelector("input");
    const reading = label.querySelector(".zoom-value");
    if (input) {
      input.value = String(value);
    }
    if (reading) {
      reading.textContent = zoomLabel(value);
    }
  }
  paintWheelSwitch();
}

function applyFonts() {
  if (!mountRoot) {
    return;
  }
  if (ui.fontSource === "override") {
    mountRoot.style.setProperty("--pav-font", ui.fonts.body);
    mountRoot.style.setProperty("--pav-font-mono", ui.fonts.mono);
  } else {
    mountRoot.style.removeProperty("--pav-font");
    mountRoot.style.removeProperty("--pav-font-mono");
  }
  paintFontFields();
}

function paintFontFields() {
  if (!mountRoot) {
    return;
  }
  const themeMode = ui.fontSource !== "override";
  const source = mountRoot.querySelector("#font-source");
  if (source) {
    source.value = themeMode ? "theme" : "override";
  }
  const computed = getComputedStyle(mountRoot);
  for (const [id, key, prop] of [
    ["#body-font", "body", "--pav-font"],
    ["#mono-font", "mono", "--pav-font-mono"],
  ]) {
    const select = mountRoot.querySelector(id);
    if (!select) {
      continue;
    }
    select.disabled = themeMode;
    const value = themeMode ? unquote(computed.getPropertyValue(prop)).trim() || ui.fonts[key] : ui.fonts[key];
    showFont(select, value);
  }
}

function showFont(select, value) {
  if (!select) {
    return;
  }
  if (![...select.options].some((option) => option.value === value)) {
    const option = document.createElement("option");
    option.value = value;
    option.textContent = value;
    select.append(option);
  }
  select.value = value;
}

/* WebKit zoom scales a label and leaves a rem-sized svg at its unzoomed size.
   Tree glyphs use --pav-tree-zoom instead of one inline size per icon: a
   mailbox can hold hundreds of them, and an inline width fought the column. */
function paintCssZoom(element, scale) {
  element.style.zoom = String(scale);
  element.style.setProperty("--pav-tree-zoom", String(scale));
  if (element.classList.contains("nav-body")) {
    element.style.setProperty("--pav-nav-body-zoom", String(scale));
  }
  for (const svg of element.querySelectorAll("svg")) {
    if (svg.closest(".tree, .pav-scroll, .mail-nav-head, .pav-filter-panel")) {
      svg.style.removeProperty("width");
      svg.style.removeProperty("height");
      continue;
    }
    svg.style.width = `${1.15 * scale}em`;
    svg.style.height = `${1.15 * scale}em`;
  }
}

function refreshScrollbars() {
  const zoom = ui.zoom.scrollbars == null ? 1 : ui.zoom.scrollbars;
  setScrollbarScale(ui.zoom.shell, zoom);
}

function mailZoomKey() {
  const slider = mountRoot && mountRoot.querySelector(".panel:not([hidden]) .mail-reader-zoom");
  const key = slider && slider.dataset.zoom;
  return MAIL_ZOOM_KEYS.has(key) ? key : "mailDetail";
}

/* Message zoom scales the iframe. The other viewer tabs keep CSS zoom
   on their own view. Message Wrapper scales the header block. The
   remote-image line stays at the shell size. The tab strip follows
   Button bars. */
function paintMailPath(mailboxId) {
  if (!mailToolbar) {
    return;
  }
  mailToolbar.setPath(mailboxPath(mailTree, mailboxId));
}

function paintThreadedMode() {
  const mode = mailList && typeof mailList.listMode === "function"
    ? mailList.listMode()
    : (mailList && typeof mailList.threaded === "function" && mailList.threaded() ? "threaded" : "unthreaded");
  if (mailToolbar && typeof mailToolbar.setMode === "function") {
    mailToolbar.setMode(mode);
  }
  if (mailReader && typeof mailReader.setThreaded === "function") {
    mailReader.setThreaded(mode === "threaded");
  }
}

function paintActiveMailPath() {
  if (!tabCtl) {
    return;
  }
  const active = tabCtl.list().find((item) => item.active);
  if (!active || active.section !== "mail") {
    return;
  }
  const mailboxId = active.context && typeof active.context.mailboxId === "string" ? active.context.mailboxId : "";
  paintMailPath(mailboxId);
}

function mailPanelShowing() {
  const panel = mountRoot && mountRoot.querySelector("#panel-mail");
  return !!(panel && panel.hidden !== true);
}

function mailMsgShowing() {
  const panel = mountRoot && mountRoot.querySelector(".mail-msg:not([hidden])");
  return !!panel;
}

function mailReaderShowing() {
  return mailPanelShowing() || mailMsgShowing();
}

function eachMailReader(fn) {
  if (mailReader && typeof fn === "function") {
    fn(mailReader);
  }
  if (msgTabs && typeof msgTabs.readers === "function") {
    for (const reader of msgTabs.readers()) {
      fn(reader);
    }
  }
}

function activityPanelShowing() {
  const panel = mountRoot && mountRoot.querySelector("#panel-activity");
  return !!(panel && panel.hidden !== true);
}

function syncActivityLive() {
  if (activityView && typeof activityView.setLive === "function") {
    activityView.setLive(activityPanelShowing());
  }
}

function paintMailDetailZoom(reason) {
  if (!mountRoot) {
    return;
  }
  setMailViewScales({
    zoom: ui.zoom.mailDetail,
    shell: ui.zoom.shell,
    scrollbars: ui.zoom.scrollbars,
  });
  if (!mailReaderShowing()) {
    return;
  }
  if (reason === "shell") {
    noteWatchdogOp("zoom shell");
  } else if (typeof reason === "string" && reason !== "") {
    noteWatchdogOp(`zoom ${reason}`);
  }
  for (const pane of mountRoot.querySelectorAll("#panel-mail .pane-detail, #panel-mail .mail-reader-body, .mail-msg .pane-detail, .mail-msg .mail-reader-body")) {
    pane.style.removeProperty("zoom");
  }
  const plain = ui.zoom.shell * ui.zoom.mailPlain;
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-text, #panel-mail .mail-reader-noplain, .mail-msg .mail-reader-text, .mail-msg .mail-reader-noplain")) {
    paintCssZoom(element, plain);
  }
  const files = ui.zoom.shell * ui.zoom.mailAttachments;
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-files, .mail-msg .mail-reader-files")) {
    element.style.removeProperty("zoom");
  }
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-nofiles, .mail-msg .mail-reader-nofiles")) {
    paintCssZoom(element, files);
  }
  eachMailReader((reader) => {
    if (typeof reader.setAttachZoom === "function") {
      reader.setAttachZoom(files, ui.zoom.mailAttachments);
    }
  });
  const header = ui.zoom.shell * ui.zoom.mailHeader;
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-header, .mail-msg .mail-reader-header")) {
    paintCssZoom(element, header);
  }
  const source = ui.zoom.shell * ui.zoom.mailSource;
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-source, .mail-msg .mail-reader-source")) {
    paintCssZoom(element, source);
  }
  const wrapper = ui.zoom.shell * ui.zoom.mailWrapper;
  for (const element of mountRoot.querySelectorAll("#panel-mail .mail-reader-top, .mail-msg .mail-reader-top")) {
    paintCssZoom(element, wrapper);
  }
  eachMailReader((reader) => {
    if (typeof reader.noteZoom === "function") {
      reader.noteZoom();
    }
  });
}

function paintFilterStrips(scale) {
  if (!mountRoot) {
    return;
  }
  for (const panel of mountRoot.querySelectorAll(".help-filter-panel, .mail-filter-panel, .pav-filter-panel")) {
    panel.style.setProperty("--pav-bar-zoom", String(scale));
    /* The mailbox strip sits in the zoomed nav body. CSS cancels that zoom
       and applies Button bars, so an inline zoom here would stack. */
    if (panel.id === "mail-tree-filter-panel") {
      panel.style.removeProperty("zoom");
      continue;
    }
    panel.style.zoom = String(scale);
  }
}

function paintComposeZoom() {
  if (!mountRoot) {
    return;
  }
  const header = ui.zoom.shell * ui.zoom.composeHeader;
  const body = ui.zoom.shell * ui.zoom.composeBody;
  for (const element of mountRoot.querySelectorAll(".compose-header")) {
    paintCssZoom(element, header);
  }
  for (const element of mountRoot.querySelectorAll(".compose-body")) {
    element.style.removeProperty("zoom");
  }
  if (draftTabs && typeof draftTabs.setBodyZoom === "function") {
    draftTabs.setBodyZoom(body);
  }
  if (signaturesSettings && typeof signaturesSettings.setBodyZoom === "function") {
    signaturesSettings.setBodyZoom(body);
  }
}

function applyZoomKey(key) {
  if (!mountRoot || !(key in ui.zoom)) {
    return;
  }
  const scale = ui.zoom.shell * ui.zoom[key];
  if (key === "composeHeader" || key === "composeBody") {
    paintComposeZoom();
    refreshScrollbars();
    return;
  }
  if (MAIL_READER_ZOOM_KEYS.has(key) || key === "shell") {
    if (key === "shell") {
      applyZoom();
      return;
    }
    paintMailDetailZoom(key);
    refreshScrollbars();
    return;
  }
  if (key === "navButtons") {
    mountRoot.style.setProperty("--pav-bar-zoom", String(scale));
  }
  const selector = zoomPanes[key];
  if (selector) {
    for (const element of mountRoot.querySelectorAll(selector)) {
      if (key === "navButtons") {
        if (element.closest(".pav-icon-wizard") || element.closest(".nav-body")) {
          element.style.removeProperty("zoom");
          element.style.setProperty("--pav-bar-zoom", String(scale));
          continue;
        }
        element.style.zoom = String(scale);
        element.style.setProperty("--pav-bar-zoom", String(scale));
        continue;
      }
      paintCssZoom(element, scale);
    }
    /* The bar scale did not change the scrollbar row. Measure the bars that
       zoomed so their thickness stays put, and leave every other scroller. */
    if (key === "navButtons") {
      paintFilterStrips(scale);
      relayoutScrollbars((element) => !!element.closest(".button-bar"));
      paintNavChrome();
      if (draftTabs && typeof draftTabs.refreshChrome === "function") {
        draftTabs.refreshChrome();
      }
      if (signaturesSettings && typeof signaturesSettings.refreshChrome === "function") {
        signaturesSettings.refreshChrome();
      }
    } else {
      refreshScrollbars();
    }
    return;
  }
  if (key === "settings") {
    for (const element of settingsZoomElements()) {
      paintCssZoom(element, scale);
    }
    refreshScrollbars();
    return;
  }
  if (key === "tables") {
    scaleTables();
    refreshScrollbars();
    return;
  }
  if (key === "mailList") {
    scaleMailList();
    refreshScrollbars();
    return;
  }
  if (key === "contactsList") {
    scaleContactsList();
    refreshScrollbars();
    return;
  }
  if (key === "log") {
    if (logView) {
      logView.setZoom(ui.zoom.log);
    }
    refreshScrollbars();
    return;
  }
  if (key === "filters") {
    return;
  }
  refreshScrollbars();
  if (key === "scrollbars") {
    paintMailDetailZoom("mailDetail");
  }
}

function settingsZoomElements() {
  const out = [];
  for (const body of mountRoot.querySelectorAll(".settings-body")) {
    const page = body.closest("[data-settings]");
    const id = page ? page.dataset.settings : "";
    if (SPLIT_SETTINGS.has(id)) {
      body.style.zoom = "";
      continue;
    }
    out.push(body);
  }
  for (const el of mountRoot.querySelectorAll("[data-settings='theme'] > :not(.button-bar)")) {
    out.push(el);
  }
  return out;
}

function scaleTables() {
  const width = ui.zoom.shell * ui.zoom.tables;
  const font = ui.zoom.tables;
  if (accountsView && typeof accountsView.setZoom === "function") {
    accountsView.setZoom(width, font);
  }
  for (const panel of [iconsPanel, librariesPanel, assetsPanel, signaturesSettings]) {
    if (panel && typeof panel.setZoom === "function") {
      panel.setZoom(width, font);
    }
  }
  if (activityView && typeof activityView.setZoom === "function") {
    activityView.setZoom(width, font);
  }
  if (watchdogView && typeof watchdogView.setZoom === "function") {
    watchdogView.setZoom(width, font);
  }
}

function scaleMailList() {
  if (mailList && typeof mailList.setZoom === "function") {
    mailList.setZoom(ui.zoom.shell * ui.zoom.mailList, ui.zoom.mailList);
  }
}

function scaleContactsList() {
  if (contactsView && typeof contactsView.setZoom === "function") {
    contactsView.setZoom(ui.zoom.shell * ui.zoom.contactsList, ui.zoom.contactsList);
  }
}

function applyRadialZoom(scale) {
  if (mountRoot) {
    mountRoot.style.setProperty("--pav-radial-zoom", String(scale));
  }
}

function applyZoom() {
  if (!mountRoot) {
    return;
  }
  if (host && typeof host.setRootFontSize === "function") {
    host.setRootFontSize(ui.zoom.shell);
  }
  /* A bar built later, including the Icon Wizard, inherits this scale. */
  mountRoot.style.setProperty("--pav-bar-zoom", String(ui.zoom.shell * ui.zoom.navButtons));
  for (const [key, selector] of Object.entries(zoomPanes)) {
    const scale = ui.zoom.shell * ui.zoom[key];
    for (const element of mountRoot.querySelectorAll(selector)) {
      if (key === "navButtons") {
        /* Wizard bars cancel the Wizard zoom in CSS and use this same scale,
           so the search field matches the other toolbars. */
        if (element.closest(".pav-icon-wizard") || element.closest(".nav-body")) {
          element.style.removeProperty("zoom");
          element.style.setProperty("--pav-bar-zoom", String(scale));
          continue;
        }
        element.style.zoom = String(scale);
        /* The variable grows the icon with the label and divides bar rules back to 1px. */
        element.style.setProperty("--pav-bar-zoom", String(scale));
        continue;
      }
      paintCssZoom(element, scale);
    }
  }
  const settingsScale = ui.zoom.shell * ui.zoom.settings;
  for (const element of settingsZoomElements()) {
    paintCssZoom(element, settingsScale);
  }
  for (const element of mountRoot.querySelectorAll("#panel-mail .pane-list, #panel-contacts .pane-list")) {
    element.style.zoom = "";
  }
  paintFilterStrips(ui.zoom.shell * ui.zoom.navButtons);
  paintNavChrome();
  if (logView) {
    logView.setZoom(ui.zoom.log);
  }
  scaleTables();
  scaleMailList();
  scaleContactsList();
  paintMailDetailZoom("shell");
  paintComposeZoom();
  refreshScrollbars();
}

/* A mouse notch is about 100px. Smaller pixel deltas add up until then, so a trackpad flick is not one step per event.
   A line or a page is one step from its sign. deltaY > 0 rolls toward you. "away" increases zoom when deltaY is negative. */
const WHEEL_NOTCH_PX = 100;
let wheelRemainder = 0;
let onZoomWheel = null;

function paintWheelSwitch() {
  if (!mountRoot) {
    return;
  }
  const button = mountRoot.querySelector("#zoom-wheel");
  if (!button) {
    return;
  }
  const toward = ui.zoom.wheel === "toward";
  button.setAttribute("aria-checked", toward ? "true" : "false");
  button.textContent = toward ? "Toward zooms in" : "Away zooms in";
}

function zoomKeyAt(target) {
  if (!(target instanceof Element)) {
    return "";
  }
  /* A bar has its own row, even when it sits on a zoomed pane. */
  if (scrollbarZoomTarget(target)) {
    return "scrollbars";
  }
  if (target.closest(".pav-radial")) {
    return "radialZoom";
  }
  /* The four Wizard toolbars are button bars. The rest of the Wizard, its
     result grid, and the color picker zoom themselves. */
  if (target.closest(".pav-icon-bar")) {
    return "navButtons";
  }
  if (target.closest(".pav-icon-wizard") || target.closest("#clr-picker")) {
    return "";
  }
  if (target.closest(".button-bar")) {
    return "navButtons";
  }
  if (target.closest("#help-filter-panel") || target.closest("#mail-filter-panel") || target.closest(".pav-filter-panel")) {
    return "navButtons";
  }
  if (target.closest(".nav-body") || target.closest("#month")) {
    return "navBody";
  }
  if (target.closest(".compose-header")) {
    return "composeHeader";
  }
  if (target.closest(".compose-body") || target.closest(".compose-quote")) {
    return "composeBody";
  }
  if (target.closest("#panel-mail .pane-list")) {
    return "mailList";
  }
  if (target.closest("#panel-contacts .pane-list")) {
    return "contactsList";
  }
  if (target.closest("#panel-mail .mail-reader-top, .mail-msg .mail-reader-top")) {
    return "mailWrapper";
  }
  if (target.closest("#panel-mail .pane-detail, .mail-msg .pane-detail")) {
    return mailZoomKey();
  }
  if (target.closest("[data-activity-pane='log']")) {
    return "log";
  }
  if (target.closest("#help-index")) {
    return "helpIndex";
  }
  if (target.closest("#help-article")) {
    return "helpContent";
  }
  if (target.closest("#accounts-tree, #icons-tree, #libraries-tree, #assets-tree, .accounts-tree-pane, .settings-tree-pane")) {
    return "tables";
  }
  if (target.closest(".accounts-form-pane, #libraries-form, #assets-form")) {
    return "details";
  }
  if (target.closest("#icons-form")) {
    return "";
  }
  const page = target.closest("[data-settings]");
  if (page && SPLIT_SETTINGS.has(page.dataset.settings)) {
    return "";
  }
  if (target.closest(".settings-body") || (page && page.dataset.settings === "theme")) {
    return "settings";
  }
  return "";
}

function wheelSteps(event) {
  const delta = event.deltaY;
  if (!Number.isFinite(delta) || delta === 0) {
    return 0;
  }
  if (event.deltaMode !== 0) {
    wheelRemainder = 0;
    return delta > 0 ? 1 : -1;
  }
  if (Math.abs(delta) >= WHEEL_NOTCH_PX) {
    wheelRemainder = 0;
    return delta > 0 ? 1 : -1;
  }
  wheelRemainder += delta;
  if (Math.abs(wheelRemainder) < WHEEL_NOTCH_PX) {
    return 0;
  }
  const steps = wheelRemainder > 0 ? 1 : -1;
  wheelRemainder -= steps * WHEEL_NOTCH_PX;
  return steps;
}

let statusTimer = 0;
let statusFadeTimer = 0;

function statusFadeMs() {
  return reducedMotion() ? 0 : STATUS_FADE_MS;
}

function showStatus(text) {
  if (!mountRoot) {
    return;
  }
  const node = mountRoot.querySelector("#tabs-message");
  if (!node) {
    return;
  }
  node.textContent = text;
  const shown = node.classList.contains("is-shown");
  node.hidden = false;
  if (statusFadeTimer) {
    window.clearTimeout(statusFadeTimer);
    statusFadeTimer = 0;
  }
  if (!shown) {
    node.classList.remove("is-shown");
    void node.offsetWidth;
    node.classList.add("is-shown");
  }
  if (statusTimer) {
    window.clearTimeout(statusTimer);
  }
  statusTimer = window.setTimeout(() => {
    statusTimer = 0;
    if (!node.isConnected) {
      return;
    }
    node.classList.remove("is-shown");
    const wait = statusFadeMs();
    if (wait === 0) {
      node.hidden = true;
      node.textContent = "";
      return;
    }
    statusFadeTimer = window.setTimeout(() => {
      statusFadeTimer = 0;
      if (!node.isConnected || node.classList.contains("is-shown")) {
        return;
      }
      node.hidden = true;
      node.textContent = "";
    }, wait);
  }, STATUS_HOLD_MS);
}

function clearStatusTimer() {
  if (statusTimer) {
    window.clearTimeout(statusTimer);
    statusTimer = 0;
  }
  if (statusFadeTimer) {
    window.clearTimeout(statusFadeTimer);
    statusFadeTimer = 0;
  }
}

function showZoomStatus(key, scale) {
  if (!mountRoot) {
    return;
  }
  const label = mountRoot.querySelector(`[data-zoom="${key}"] .zoom-label`);
  zoomStatus(label ? label.textContent : "", scale);
}

/* The frame posts pav-zoom-wheel, and a real Ctrl+wheel on the same host
   can arrive as well. The same delta a moment later is the duplicate. */
let mailWheelKey = "";
let mailWheelAt = 0;

function stepMailFromWheel(deltaY, deltaMode) {
  const key = `${deltaMode}:${deltaY}`;
  const now = Date.now();
  if (key === mailWheelKey && now - mailWheelAt < 40) {
    return;
  }
  mailWheelKey = key;
  mailWheelAt = now;
  stepZoom(mailZoomKey(), wheelSteps({ deltaY, deltaMode }));
}

function onMailZoomWheel(event) {
  const detail = event && event.detail;
  if (!detail || typeof detail.deltaY !== "number" || typeof detail.deltaMode !== "number") {
    return;
  }
  event.preventDefault();
  stepMailFromWheel(detail.deltaY, detail.deltaMode);
}

function stepRadialZoom(steps) {
  if (!steps) {
    return;
  }
  const direction = ui.zoom.wheel === "toward" ? 1 : -1;
  const next = radialZoomOf(ui.radialZoom + direction * steps * 0.05);
  if (next !== ui.radialZoom) {
    ui.radialZoom = next;
    paintZoomSliders();
    applyRadialZoom(next);
    persistLayout();
  }
  showZoomStatus("radialZoom", ui.radialZoom);
}

function stepZoom(key, steps) {
  if (!steps || key === "shell" || !(key in ui.zoom)) {
    return;
  }
  const direction = ui.zoom.wheel === "toward" ? 1 : -1;
  const next = zoomClamp(key, ui.zoom[key] + direction * steps * 0.05);
  if (next !== ui.zoom[key]) {
    ui.zoom[key] = next;
    paintZoomSliders();
    applyZoomKey(key);
    persistLayout();
  }
  showZoomStatus(key, ui.zoom[key]);
}

function onWheelZoom(event) {
  if (!event.ctrlKey || !mountRoot) {
    return;
  }
  event.preventDefault();
  const key = zoomKeyAt(event.target);
  if (!key) {
    return;
  }
  if (MAIL_ZOOM_KEYS.has(key)) {
    stepMailFromWheel(event.deltaY, event.deltaMode);
    return;
  }
  if (key === "radialZoom") {
    stepRadialZoom(wheelSteps(event));
    return;
  }
  stepZoom(key, wheelSteps(event));
}

function iconElement(key) {
  return mountRoot.querySelector(`.nav [data-rail="${key}"] .icon`);
}

function activeFile() {
  const shown = effectiveChoice(themeChoice, catalog.themes);
  if (typeof shown !== "string" || !shown.startsWith("file:")) {
    return null;
  }
  return catalog.themes.find((item) => `file:${item.name}` === shown) || null;
}

function fileDecl(name) {
  const theme = activeFile();
  if (!theme) {
    return "";
  }
  return unquote(themeMap(theme.text).get(name) || "").trim();
}

/* Classes the markup adds around the glyph: toggle layers, the table menu. */
function keepIconClasses(from, to) {
  const extras = (from.getAttribute("class") || "").split(/\s+/).filter((cls) =>
    cls && cls !== "icon" && cls !== "svg-inline--fa" && !cls.startsWith("fa-") && !cls.startsWith("pav-key-"));
  for (const cls of extras) {
    try {
      to.classList.add(cls);
    } catch {
      const prev = to.getAttribute("class") || "";
      if (!prev.split(/\s+/).includes(cls)) {
        to.setAttribute("class", `${prev} ${cls}`.trim());
      }
    }
  }
  if (from.getAttribute("draggable") === "false") {
    try {
      to.draggable = false;
    } catch {
      to.setAttribute("draggable", "false");
    }
  }
  if ((to.localName || "").toLowerCase() !== "i") {
    return;
  }
  const def = (to.getAttribute("class") || "").split(/\s+/).filter((cls) => cls.startsWith("fa-")).join(" ");
  if (def) {
    to.setAttribute("data-icon-definition", def);
  }
}

/* Every data-icon-key outside the nav. The rail icons are painted by
   data-rail, because Font Awesome can swap <i> for <svg> and drop the key.
   A saved override was reaching the nav and the Icons table, and stopping there. */
function iconPaintSig() {
  const file = activeFile();
  return JSON.stringify({
    icons: ui.icons,
    labels: ui.iconLabels,
    source: ui.iconSource,
    theme: ui.themeChoice,
    file: file ? file.name : "",
    text: file ? file.text : "",
  });
}

function noteIconPaint() {
  const sig = iconPaintSig();
  if (sig !== lastIconPaintSig) {
    iconPaintStamp += 1;
    lastIconPaintSig = sig;
  }
}

function alreadyPainted(el, key) {
  return Boolean(el && el.dataset && el.dataset.pavIconPaint === String(iconPaintStamp) && paintedKey(el) === key);
}

function markPainted(node) {
  if (node && node.dataset) {
    node.dataset.pavIconPaint = String(iconPaintStamp);
  }
}

function paintKeyedIcons() {
  const file = activeFile();
  const nodes = [...mountRoot.querySelectorAll("[data-icon-key], svg.icon")];
  for (const el of nodes) {
    const key = paintedKey(el);
    if (!key || (key.startsWith("nav.") && !el.closest(".pav-table"))) {
      continue;
    }
    /* Scroll arrows are painted from the button. The kit drops the key, and
       replacing the node here would rebuild every bar on a later apply. */
    if (el.closest(".pav-scroll-arrow")) {
      continue;
    }
    if (alreadyPainted(el, key)) {
      continue;
    }
    const entry = registryEntry(key);
    if (!entry || !el.parentNode) {
      continue;
    }
    const themeHtml = file && entry.cssVar ? fileDecl(entry.cssVar) : "";
    const node = iconNode(key, {
      icons: ui.icons,
      themeHtml,
      documentRef: document,
      log: (failed) => log("ui", "warn", `icon ${failed} failed the sanitizer`),
    });
    if (!node) {
      continue;
    }
    keepIconClasses(el, node);
    if (el.closest(".mail-reader")) {
      node.draggable = false;
      node.setAttribute("draggable", "false");
    }
    markPainted(node);
    el.replaceWith(node);
  }
}

/* Help marks follow the nav Help button, including a saved override.
   The module title is not a rail button, so paintKeyedIcons does not own it. */
function paintHelpMarks() {
  if (!mountRoot) {
    return;
  }
  const helpTheme = fileDecl("--pav-icon-help");
  const hosts = [...mountRoot.querySelectorAll(".help-jump")];
  const title = mountRoot.querySelector("#help-toolbar .pav-module-title");
  if (title) {
    hosts.push(title);
  }
  for (const host of hosts) {
    const current = host.querySelector(".icon, svg, i, img");
    if (alreadyPainted(current, "nav.help")) {
      continue;
    }
    const mark = iconNode("nav.help", {
      icons: ui.icons,
      themeHtml: helpTheme,
      documentRef: document,
      log: (key) => log("ui", "warn", `icon ${key} failed the sanitizer`),
    });
    if (!mark) {
      continue;
    }
    mark.draggable = false;
    markPainted(mark);
    if (current) {
      current.replaceWith(mark);
    } else if (host.classList.contains("pav-module-title")) {
      host.prepend(mark);
    } else {
      host.append(mark);
    }
  }
}

/* Opening a draft paints that composer's zoom and chrome. The Icons table
   stays as it is. */
function paintDraftChrome(el) {
  paintComposeZoom();
  applyZoomKey("navButtons");
  if (!el) {
    return;
  }
  const fa = window.FontAwesome;
  if (fa && fa.dom && typeof fa.dom.i2svg === "function") {
    void Promise.resolve(fa.dom.i2svg({ node: el })).catch(() => {});
  }
}

/* Override wins, then a file theme's --pav-icon-*, then the shipped default.
   Replace the node: WebKit's SVG className is read-only after Font Awesome swaps <i>. */
function applyIcons() {
  dropPaintedIcons();
  setAppliedIcons(ui.icons);
  setAppliedLabels(ui.iconLabels);
  if (!mountRoot) {
    return;
  }
  noteIconPaint();
  paintKeyedIcons();
  const file = activeFile();
  for (const entry of navEntries()) {
    const rail = entry.key.slice("nav.".length);
    const el = iconElement(rail);
    if (!el) {
      continue;
    }
    if (alreadyPainted(el, entry.key)) {
      continue;
    }
    const themeHtml = file && entry.cssVar ? fileDecl(entry.cssVar) : "";
    const node = iconNode(entry.key, {
      icons: ui.icons,
      themeHtml,
      documentRef: document,
      log: (failed) => log("ui", "warn", `icon ${failed} failed the sanitizer`),
    });
    if (!node) {
      continue;
    }
    keepIconClasses(el, node);
    markPainted(node);
    el.replaceWith(node);
  }
  refreshTableMenuIcons(mountRoot);
  paintHelpMarks();
  applyThemeKit();
  if (tabCtl) {
    tabCtl.refreshIcons();
  }
  if (featureEditor) {
    featureEditor.refreshIcons();
  }
  if (draftTabs && typeof draftTabs.refreshIcons === "function") {
    draftTabs.refreshIcons();
  }
  if (mailList && typeof mailList.refreshIcons === "function") {
    mailList.refreshIcons();
  }
  if (contactsView && typeof contactsView.refreshIcons === "function") {
    contactsView.refreshIcons();
  }
  if (iconsPanel && typeof iconsPanel.paintRows === "function") {
    iconsPanel.paintRows();
  }
  /* The kit may already have replaced the arrow node and dropped its key. */
  refreshScrollbarIcons(mountRoot);
  refreshIconLabels(mountRoot, ui.iconLabels, widgets && widgets.tooltips && widgets.tooltips.bind);
  refreshFilterLabels(mountRoot, ui.iconLabels, widgets && widgets.tooltips && widgets.tooltips.bind);
  eachMailReader((reader) => {
    if (typeof reader.noteZoom === "function") {
      reader.noteZoom();
    }
  });
}

function applyThemeKit() {
  const file = activeFile();
  if (!file || !host || typeof host.loadKit !== "function") {
    return;
  }
  const kit = fileDecl("--pav-icon-kit");
  if (!kit || kit.startsWith("<")) {
    return;
  }
  host.loadKit(kit);
}

function applyMark() {
  if (!mountRoot) {
    return;
  }
  const img = mountRoot.querySelector(".nav-mark");
  if (!img) {
    return;
  }
  const file = activeFile();
  const declared = file ? themeMap(file.text).has("--pav-mark") : false;
  const raw = declared ? fileDecl("--pav-mark") : getComputedStyle(mountRoot).getPropertyValue("--pav-mark");
  const src = safeAssetUrl(raw);
  if (!src) {
    img.removeAttribute("src");
    img.classList.remove("is-shown");
    return;
  }
  img.src = src;
  img.classList.add("is-shown");
}

let iconsPanel = null;
let librariesPanel = null;
let assetsPanel = null;
let canSave = false;
let themeChoice = "system";
let themePast = [];
let themeFuture = [];
let catalog = { folder: "", chosen: "", fallback: "", missing: false, themes: [] };
let folderField = "";
let listEpoch = 0;
let schemeList = null;
let onScheme = null;
let hostThemeSent = "";
let themeListKey = "";
let lastThemeBodyKey = "";

function systemPrefersLight() {
  const query = schemeQuery();
  return Boolean(query && query.matches);
}

function detachScheme() {
  if (schemeList && onScheme) {
    schemeList.removeEventListener("change", onScheme);
  }
  schemeList = null;
  onScheme = null;
}

function watchScheme() {
  detachScheme();
  const query = schemeQuery();
  if (!query || typeof query.addEventListener !== "function") {
    return;
  }
  onScheme = () => {
    if (mountRoot) {
      paintTheme();
    }
  };
  schemeList = query;
  schemeList.addEventListener("change", onScheme);
}

function applyFileStyle(text) {
  let style = document.getElementById("pav-file-theme");
  if (!text) {
    if (style) {
      style.remove();
    }
    return;
  }
  if (!style) {
    style = document.createElement("style");
    style.id = "pav-file-theme";
    document.head.append(style);
  }
  style.textContent = liveThemeCss(text);
}

function themeCatalogKey() {
  const light = systemPrefersLight() ? "1" : "0";
  const names = catalog.themes.map((item) => `${item.name}\n${item.text}`).join("\0");
  return `${light}\0${names}`;
}

function fillThemePreviews(rows) {
  const themePane = mountRoot.querySelector('[data-settings="theme"]');
  if (!themePane || themePane.hidden) {
    return;
  }
  const frames = [...mountRoot.querySelectorAll("#theme-list iframe")];
  rows.forEach((row, index) => {
    const frame = frames[index];
    if (!frame) {
      return;
    }
    if ((frame.getAttribute("srcdoc") || "") === row.srcdoc) {
      return;
    }
    frame.srcdoc = row.srcdoc;
    frame.setAttribute("srcdoc", row.srcdoc);
  });
  for (const frame of frames) {
    const height = frame.parentElement.getBoundingClientRect().height;
    if (height > 0) {
      frame.style.transform = `scale(${height / 768})`;
    }
  }
}

function renderThemeList(shown) {
  const list = mountRoot.querySelector("#theme-list");
  if (!list) {
    return;
  }
  const rows = buildCatalog(catalog.themes, systemPrefersLight());
  const key = themeCatalogKey();
  const existing = list.querySelectorAll('input[name="pav-theme"]');
  if (themeListKey === key && existing.length === rows.length) {
    for (const input of existing) {
      input.checked = input.value === shown;
    }
    fillThemePreviews(rows);
    return;
  }
  themeListKey = key;
  list.replaceChildren();
  rows.forEach((row, index) => {
    if (index === 3) {
      const divider = document.createElement("div");
      divider.className = "theme-divider";
      divider.setAttribute("role", "separator");
      list.append(divider);
    }
    const label = document.createElement("label");
    label.className = "theme-row";
    const input = document.createElement("input");
    input.type = "radio";
    input.name = "pav-theme";
    input.value = row.id;
    input.checked = row.id === shown;
    const preview = document.createElement("span");
    preview.className = "theme-preview";
    preview.setAttribute("aria-hidden", "true");
    const frame = document.createElement("iframe");
    frame.setAttribute("sandbox", "");
    frame.tabIndex = -1;
    try {
      frame.inert = true;
    } catch {
      /* The frame is already pointer-events: none. */
    }
    preview.append(frame);
    const copy = document.createElement("span");
    copy.className = "theme-copy";
    const title = document.createElement("span");
    title.className = "theme-title";
    title.textContent = row.label;
    title.title = row.titleFull;
    const author = document.createElement("span");
    author.className = "theme-author";
    author.textContent = row.author;
    author.title = row.authorFull;
    const meta = document.createElement("span");
    meta.className = "theme-meta";
    meta.textContent = row.meta;
    meta.title = row.metaFull;
    copy.append(title, author, meta);
    label.append(input, preview, copy);
    list.append(label);
  });
  if (rows.length === 3) {
    const divider = document.createElement("div");
    divider.className = "theme-divider";
    divider.setAttribute("role", "separator");
    list.append(divider);
  }
  fillThemePreviews(rows);
}

function paintThemeActions() {
  if (!mountRoot) {
    return;
  }
  const undo = mountRoot.querySelector("#theme-undo");
  const redo = mountRoot.querySelector("#theme-redo");
  const defaults = mountRoot.querySelector("#theme-default");
  if (undo) {
    undo.disabled = themePast.length === 0;
  }
  if (redo) {
    redo.disabled = themeFuture.length === 0;
  }
  if (defaults) {
    defaults.disabled = effectiveChoice(themeChoice, catalog.themes) === "system";
  }
}

function paintFolder() {
  const input = mountRoot.querySelector("#theme-folder");
  const note = mountRoot.querySelector("#theme-folder-note");
  if (input && document.activeElement !== input) {
    const chosen = typeof catalog.chosen === "string" ? catalog.chosen : "";
    input.value = chosen;
    folderField = chosen;
    const fallback = catalog.fallback || catalog.folder || "";
    input.placeholder = fallback ? `Default:${fallback}` : "";
  }
  if (note) {
    note.hidden = catalog.missing !== true;
  }
}

function paintTheme() {
  if (!mountRoot) {
    return;
  }
  try {
    paintThemeBody();
  } catch (err) {
    showBanner(messageOf(err));
  }
  paintThemeActions();
  if (draftTabs && typeof draftTabs.refreshChrome === "function") {
    draftTabs.refreshChrome();
  }
  if (signaturesSettings && typeof signaturesSettings.refreshChrome === "function") {
    signaturesSettings.refreshChrome();
  }
}

function paintThemeBody() {
  const shown = effectiveChoice(themeChoice, catalog.themes);
  const light = systemPrefersLight();
  let dataset = "dark";
  let hostTheme = "dark";
  let noteText = "";
  if (shown === "system") {
    dataset = light ? "light" : "dark";
    hostTheme = dataset;
    noteText = `Following the system: ${hostTheme}.`;
    applyFileStyle("");
  } else if (shown === "light" || shown === "dark") {
    dataset = shown;
    hostTheme = shown;
    noteText = `${shown === "light" ? "Light" : "Dark"} is in use.`;
    applyFileStyle("");
  } else {
    const theme = catalog.themes.find((item) => `file:${item.name}` === shown);
    dataset = "file";
    hostTheme = theme ? schemeOf(theme.text) : "dark";
    noteText = `${theme ? theme.name : "Theme"} is in use.`;
    applyFileStyle(theme ? theme.text : "");
    const row = buildCatalog(catalog.themes, light).find((item) => item.id === shown);
    if (row) {
      noteText = `${row.label} is in use.`;
    }
  }
  mountRoot.dataset.theme = dataset;
  const note = mountRoot.querySelector("#theme-resolved");
  if (note) {
    note.textContent = noteText;
  }
  const themePane = mountRoot.querySelector('[data-settings="theme"]');
  const showPreview = Boolean(themePane && !themePane.hidden);
  const bodyKey = `${shown}\0${light ? 1 : 0}\0${showPreview ? 1 : 0}\0${dataset}\0${noteText}\0${themeCatalogKey()}`;
  if (bodyKey !== lastThemeBodyKey) {
    lastThemeBodyKey = bodyKey;
    renderThemeList(shown);
    applyFonts();
    if (iconPaintSig() !== lastIconPaintSig) {
      applyIcons();
    }
    applyMark();
    eachMailReader((reader) => {
      if (typeof reader.noteTheme === "function") {
        reader.noteTheme();
      }
    });
  }
  if (host && typeof host.onTheme === "function" && hostThemeSent !== hostTheme) {
    hostThemeSent = hostTheme;
    host.onTheme(hostTheme);
  }
}

async function refreshThemes(mine) {
  const epoch = ++listEpoch;
  if (!api || typeof api.themes === "undefined") {
    paintTheme();
    watchScheme();
    return;
  }
  try {
    await api.themes.ensure({ files: THEME_TEMPLATES });
  } catch (err) {
    if (mountRoot) {
      showBanner(messageOf(err));
    }
  }
  if (epoch !== listEpoch || (mine && !alive(mine))) {
    return;
  }
  try {
    const listed = await api.themes.list();
    if (epoch !== listEpoch || (mine && !alive(mine))) {
      return;
    }
    catalog = {
      folder: typeof listed.folder === "string" ? listed.folder : "",
      chosen: typeof listed.chosen === "string" ? listed.chosen : "",
      fallback: typeof listed.fallback === "string" ? listed.fallback : "",
      missing: listed.missing === true,
      themes: Array.isArray(listed.themes)
        ? listed.themes.filter((item) => item && typeof item.name === "string" && typeof item.text === "string")
        : [],
    };
  } catch (err) {
    if (mountRoot) {
      showBanner(messageOf(err));
    }
  }
  if (epoch !== listEpoch || !mountRoot || (mine && !alive(mine))) {
    return;
  }
  paintFolder();
  paintTheme();
  watchScheme();
}

function messageOf(err) {
  if (err instanceof Error) {
    return err.message;
  }
  return String(err);
}

function showBanner(text) {
  /* A late rejection after the shell stopped has nowhere to show. */
  if (!mountRoot) {
    return;
  }
  const banner = mountRoot.querySelector("#banner");
  banner.hidden = false;
  banner.textContent = text;
}

function showSaveFailure(err) {
  const detail = messageOf(err);
  const text = detail ? `Could not save the profile. ${detail}` : "Could not save the profile.";
  if (widgets) {
    widgets.toaster.toast(text);
    return;
  }
  showBanner(text);
}

function destroyWidgets() {
  const set = widgets;
  widgets = null;
  if (!set) {
    return;
  }
  set.menus.destroy();
  set.tooltips.destroy();
  set.toaster.destroy();
  set.dialogs.destroy();
}

const SAVE_MS = 300;
let saveTimer = 0;
let sessionTimer = 0;
let sessionDirty = false;
let sessionSnapshot = "";
let quitNoted = false;
let restoring = false;
let launching = false;
let pendingHome = Promise.resolve();
let dirty = false;
let saveChain = Promise.resolve();

function scheduleUiSave() {
  if (!canSave) {
    return;
  }
  dirty = true;
  if (saveTimer) {
    return;
  }
  saveTimer = window.setTimeout(() => {
    saveTimer = 0;
    flushUiSave();
  }, SAVE_MS);
}

function flushUiSave() {
  if (!canSave || !dirty) {
    return saveChain.then(() => true);
  }
  dirty = false;
  sessionDirty = false;
  sessionSnapshot = JSON.stringify(ui.session);
  const snapshot = clampUi(ui);
  const writer = api;
  const pending = saveChain.catch(() => {}).then(() => {
    if (!writer || writer !== api) {
      return false;
    }
    return writer.prefs.ui.set(snapshot).then(() => true);
  }).catch((err) => {
    if (mountRoot && writer === api) {
      showSaveFailure(err);
    }
    return false;
  });
  saveChain = pending.then(() => {});
  return pending;
}

function sessionRecord(shutdown) {
  return {
    tabs: serializeTabs(tabCtl.list()),
    restore: ui.session.restore !== false,
    shutdown: shutdown === "clean" ? "clean" : "open",
    maxTabs: clampMaxTabs(ui.session.maxTabs),
  };
}

function noteSession(shutdown) {
  if (!tabCtl || !ui.session) {
    return;
  }
  const next = sessionRecord(shutdown);
  const encoded = JSON.stringify(next);
  ui.session = next;
  if (encoded === sessionSnapshot) {
    return;
  }
  sessionSnapshot = encoded;
  sessionDirty = true;
  if (shutdown === "clean" || sessionTimer || !canSave) {
    return;
  }
  sessionTimer = window.setTimeout(() => {
    sessionTimer = 0;
    if (!sessionDirty) {
      return;
    }
    dirty = true;
    flushUiSave();
  }, SESSION_MS);
}

/* Write shutdown open before any tab loads. The live list is whatever is already
   open, which is empty at launch. A crash in the first page is then not a clean quit. */
async function markSessionOpen() {
  if (!canSave || !tabCtl || !ui.session) {
    return true;
  }
  ui.session = sessionRecord("open");
  sessionDirty = true;
  dirty = true;
  if (sessionTimer) {
    window.clearTimeout(sessionTimer);
    sessionTimer = 0;
  }
  return flushUiSave();
}

function finishSession(shutdown) {
  noteSession(shutdown);
  if (sessionDirty) {
    dirty = true;
  }
  if (saveTimer) {
    window.clearTimeout(saveTimer);
    saveTimer = 0;
  }
  if (sessionTimer) {
    window.clearTimeout(sessionTimer);
    sessionTimer = 0;
  }
  return flushUiSave();
}

function onPageHide() {
  if (quitNoted) {
    return;
  }
  quitNoted = true;
  if (draftTabs && typeof draftTabs.saveAll === "function") {
    void draftTabs.saveAll(true);
  }
  finishSession("clean");
}

function persistLayout() {
  scheduleUiSave();
}

function applyFormatPrefs(prefs) {
  profileTimeFormat = prefs && prefs.timeFormat === "12h" ? "12h" : "24h";
  profileZone = prefs && typeof prefs.timezone === "string" ? prefs.timezone : "";
  configureFormats({
    timezone: profileZone,
    timeFormat: profileTimeFormat,
    formats: ui.formats,
  });
  logTimeZone = currentZone();
  return logTimeZone;
}

function repaintFormatSurfaces() {
  const zone = currentZone();
  logTimeZone = zone;
  if (logView) {
    logView.setTimeZone(zone);
  }
  if (activityView) {
    activityView.setTimeZone(zone);
  }
  if (logSettings && typeof logSettings.repaintTimes === "function") {
    logSettings.repaintTimes();
  }
  if (limitsSettings && typeof limitsSettings.repaintTimes === "function") {
    limitsSettings.repaintTimes();
  }
  if (accountsView && typeof accountsView.repaintTimes === "function") {
    accountsView.repaintTimes();
  }
}

function activeEditor() {
  const accounts = mountRoot?.querySelector('[data-settings="accounts"]');
  if (accounts && !accounts.closest("[hidden]")) {
    return accountsView;
  }
  const icons = mountRoot?.querySelector('[data-settings="icons"]');
  if (icons && !icons.closest("[hidden]")) {
    return iconsPanel;
  }
  const contacts = mountRoot?.querySelector('[data-nav="contacts"]');
  if (contacts && !contacts.closest("[hidden]") && contactsView) {
    return contactsView;
  }
  return null;
}

function paintDraftActions() {
  if (!mountRoot) return;
  const state = activeEditor()?.draftState();
  for (const action of ["save", "cancel"]) {
    const button = mountRoot.querySelector(`#draft-${action}`);
    if (!button) continue;
    button.disabled = !state?.[action];
    button.setAttribute("aria-disabled", String(button.disabled));
    const tip = action === "save" ? state?.saveTip || "Save" : "Cancel";
    button.dataset.pavTip = tip;
    button.setAttribute("aria-label", tip);
  }
}

function activeDraftId() {
  if (!tabCtl || typeof tabCtl.list !== "function") {
    return "";
  }
  const active = tabCtl.list().find((item) => item.active);
  return active && typeof active.id === "string" && active.id.startsWith("mail:draft:") ? active.id : "";
}

function runHistory(dir) {
  const draftId = activeDraftId();
  if (draftId && draftTabs && typeof draftTabs[dir] === "function" && draftTabs[dir](draftId)) {
    return;
  }
  if (historyCtl) {
    void historyCtl[dir]();
  }
}

function paintHistory(undoBtn, redoBtn) {
  if (!mountRoot) {
    return;
  }
  if (!undoBtn) {
    undoBtn = mountRoot.querySelector("#undo");
  }
  if (!redoBtn) {
    redoBtn = mountRoot.querySelector("#redo");
  }
  if (!historyCtl || !undoBtn || !redoBtn) {
    return;
  }
  const next = historyCtl.view();
  const draftId = activeDraftId();
  const draft = draftId && draftTabs && typeof draftTabs.history === "function" ? draftTabs.history(draftId) : null;
  const canUndo = Boolean((draft && draft.undo) || next.canUndo);
  const canRedo = Boolean((draft && draft.redo) || next.canRedo);
  const undoTip = draft && draft.undo ? "Undo" : next.canUndo ? `Undo ${next.undoLabel}` : "Nothing to undo";
  const redoTip = draft && draft.redo ? "Redo" : next.canRedo ? `Redo ${next.redoLabel}` : "Nothing to redo";
  undoBtn.disabled = !canUndo;
  redoBtn.disabled = !canRedo;
  undoBtn.setAttribute("aria-disabled", canUndo ? "false" : "true");
  redoBtn.setAttribute("aria-disabled", canRedo ? "false" : "true");
  undoBtn.setAttribute("aria-label", undoTip);
  redoBtn.setAttribute("aria-label", redoTip);
  undoBtn.setAttribute("data-pav-tip", undoTip);
  redoBtn.setAttribute("data-pav-tip", redoTip);
}

function bindHistory() {
  if (!mountRoot || !api) {
    return;
  }
  const undoBtn = mountRoot.querySelector("#undo");
  const redoBtn = mountRoot.querySelector("#redo");
  historyCtl = createUndo({
    initial: ui.undo,
    async put(id, bytes) {
      await api.undo.put({ id, base64: bytesToBase64(bytes) });
    },
    async get(id) {
      const data = await api.undo.get({ id });
      return base64ToBytes(data && data.base64);
    },
    async drop(ids) {
      if (!ids || ids.length === 0) {
        return;
      }
      await api.undo.drop({ ids });
    },
    save(index) {
      ui.undo = index;
      dirty = true;
      scheduleUiSave();
    },
    status: postStatus,
  });
  if (undoBtn && undoBtn.dataset.historyBound !== "1") {
    undoBtn.dataset.historyBound = "1";
    undoBtn.addEventListener("click", () => {
      if (undoBtn.getAttribute("aria-disabled") === "true") {
        return;
      }
      runHistory("undo");
    });
  }
  if (redoBtn && redoBtn.dataset.historyBound !== "1") {
    redoBtn.dataset.historyBound = "1";
    redoBtn.addEventListener("click", () => {
      if (redoBtn.getAttribute("aria-disabled") === "true") {
        return;
      }
      runHistory("redo");
    });
  }
  if (historyCtl) {
    historyCtl.subscribe(() => paintHistory(undoBtn, redoBtn));
    if (mailActions) {
      historyCtl.register("mail", mailActions.historyHandler());
    }
  }
  paintHistory(undoBtn, redoBtn);
}

async function loadPrefs() {
  const stored = clampUi(await api.prefs.ui.get());
  ui.nav = stored.nav;
  ui.mail = stored.mail;
  ui.contacts = stored.contacts;
  ui.files = stored.files;
  ui.help = stored.help;
  ui.accounts = stored.accounts; /* K-Q14: the split ratio was never restored */
  /* bindSplit reads these before the Icons, Libraries, and Assets panels mount. */
  ui.iconPane = stored.iconPane;
  ui.libraryPane = stored.libraryPane;
  ui.assetPane = stored.assetPane;
  ui.signaturePane = stored.signaturePane;
  ui.zoom = stored.zoom;
  ui.activity = stored.activity;
  ui.log = stored.log;
  ui.fontawesome_kit = stored.fontawesome_kit;
  ui.fonts = stored.fonts;
  if (stored.fontSource === "theme" || stored.fontSource === "override") {
    ui.fontSource = stored.fontSource;
  } else {
    ui.fontSource =
      stored.fonts.body !== DEFAULT_UI.fonts.body || stored.fonts.mono !== DEFAULT_UI.fonts.mono ? "override" : "theme";
  }
  if (stored.iconSource === "theme" || stored.iconSource === "override") {
    ui.iconSource = stored.iconSource;
  }
  let iconsMigrated = false;
  if (stored.iconsResetD9 === true) {
    ui.icons = stored.icons;
    ui.iconsResetD9 = true;
  } else {
    ui.icons = {};
    ui.iconsResetD9 = true;
    iconsMigrated = true;
  }
  ui.iconLabels = stored.iconLabels && typeof stored.iconLabels === "object" ? stored.iconLabels : {};
  ui.iconMarks = stored.iconMarks && typeof stored.iconMarks === "object" ? stored.iconMarks : {};
  if (Array.isArray(stored.iconLibraries)) {
    const merged = mergeShippedLibraries(stored.iconLibraries);
    ui.iconLibraries = merged;
    if (merged.length !== stored.iconLibraries.length) {
      iconsMigrated = true;
    }
  } else {
    ui.iconLibraries = librariesFromKit(stored.fontawesome_kit, defaultLibraries());
    iconsMigrated = true;
  }
  ui.iconRecent = stored.iconRecent;
  ui.iconRecentMax = stored.iconRecentMax;
  ui.colorSwatches = stored.colorSwatches;
  ui.colorPickerZoom = stored.colorPickerZoom;
  ui.iconWizardZoom = stored.iconWizardZoom;
  ui.iconResultZoom = stored.iconResultZoom;
  ui.iconBenchZoom = stored.iconBenchZoom;
  ui.iconEditorZoom = stored.iconEditorZoom;
  ui.radialZoom = stored.radialZoom;
  ui.motionMs = stored.motionMs;
  if (stored.iconFlagBox) {
    ui.iconFlagBox = stored.iconFlagBox;
  }
  bindColorPicker({
    zoom: ui.colorPickerZoom,
    swatches: ui.colorSwatches,
    toward: () => ui.zoom.wheel === "toward",
    onZoom(next) {
      ui.colorPickerZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    },
    onSwatches(next) {
      ui.colorSwatches = next;
      dirty = true;
      scheduleUiSave();
    },
  });
  if (stored.themeChoice) {
    ui.themeChoice = stored.themeChoice;
    themeChoice = stored.themeChoice;
  }
   ui.features = stored.features;
  ui.rail = stored.rail;
  ui.chords = stored.chords;
  ui.keys = clampKeyOverrides(stored.keys);
  if (keys) {
    keys.setOverrides(ui.keys);
  }
  ui.trees = stored.trees || {};
  ui.tables = stored.tables && typeof stored.tables === "object" && !Array.isArray(stored.tables) ? stored.tables : {};
  paintFeatures();
  ui.formats = stored.formats;
  ui.accountStamp = stored.accountStamp === "relative" ? "relative" : "datetime";
  ui.session = stored.session;
  ui.searchHistory = stored.searchHistory;
  ui.helpSearchHistory = stored.helpSearchHistory;
  ui.accountsSearchHistory = stored.accountsSearchHistory;
  ui.iconsSearchHistory = stored.iconsSearchHistory;
  ui.librariesSearchHistory = stored.librariesSearchHistory;
  ui.assetsSearchHistory = stored.assetsSearchHistory;
  ui.activitySearchHistory = stored.activitySearchHistory;
  ui.logSearchHistory = stored.logSearchHistory;
  ui.watchdogSearchHistory = stored.watchdogSearchHistory;
  ui.contactsSearchHistory = stored.contactsSearchHistory;
  ui.searchOptions = stored.searchOptions;
  ui.savedSearches = stored.savedSearches;
  ui.helpSavedSearches = stored.helpSavedSearches;
  ui.accountsSavedSearches = stored.accountsSavedSearches;
  ui.iconsSavedSearches = stored.iconsSavedSearches;
  ui.librariesSavedSearches = stored.librariesSavedSearches;
  ui.assetsSavedSearches = stored.assetsSavedSearches;
  ui.activitySavedSearches = stored.activitySavedSearches;
  ui.logSavedSearches = stored.logSavedSearches;
  ui.watchdogSavedSearches = stored.watchdogSavedSearches;
  ui.contactsSavedSearches = stored.contactsSavedSearches;
  ui.undo = stored.undo;
  sessionSnapshot = JSON.stringify(ui.session);
  sessionDirty = false;
  paintSessionRestore();
  paintZoomSliders();
  applyZoom();
  applyRadialZoom(ui.radialZoom);
  applyMotion(ui.motionMs, mountRoot);
  applyFonts();
  applyIcons();
  canSave = true;
  if (iconsMigrated) {
    dirty = true;
    await flushUiSave();
  }
  bindHistory();
}

const sections = {
  mail: { title: "Mail", nav: true },
  contacts: { title: "Contacts", nav: true },
  calendars: { title: "Calendars", nav: true },
  tasks: { title: "Tasks", nav: true },
  files: { title: "Files", nav: true },
  notes: { title: "Notes", nav: true },
  argent: { title: "Argent", nav: true },
  bots: { title: "Grok Bots", nav: false },
  github: { title: "GitHub", nav: false },
  settings: { title: "Settings", nav: true },
  activity: { title: "Activity", nav: false },
  help: { title: "Help", nav: false },
};

function featureVisible(section) {
  if (!FEATURE_KEYS.includes(section)) {
    return true;
  }
  return Boolean(ui.features && ui.features[section] === true);
}

function placeRailButtons() {
  if (!mountRoot || !ui.rail) {
    return;
  }
  const bars = mountRoot.querySelectorAll(".nav > .nav-buttons");
  const topBar = bars[0];
  const bottomBar = bars[1];
  if (!topBar || !bottomBar) {
    return;
  }
  for (const jump of mountRoot.querySelectorAll(".help-jump")) {
    if (jump.dataset.wizardHelp) {
      jump.hidden = !(featureVisible("help") && jump.dataset.shelfOn === "true");
      continue;
    }
    jump.hidden = !featureVisible("help");
  }
  for (const key of ui.rail.top) {
    const button = mountRoot.querySelector(`.nav [data-rail="${key}"]`);
    if (button) {
      topBar.append(button);
    }
  }
  for (const key of ui.rail.bottom) {
    const button = mountRoot.querySelector(`.nav [data-rail="${key}"]`);
    if (button) {
      bottomBar.append(button);
    }
  }
  for (const key of RAIL_KEYS) {
    const button = mountRoot.querySelector(`.nav [data-rail="${key}"]`);
    if (!button) {
      continue;
    }
    button.hidden = key === "settings" ? false : !featureVisible(key);
  }
  paintNavChrome();
}

/* The current section is hidden. The first visible section in the top group that owns
   a nav takes over. Grok, GitHub, Activity, and Update do not. Settings always can. */
function fallThroughNav() {
  if (!mountRoot || featureVisible(navSection)) {
    return;
  }
  const top = ui.rail && Array.isArray(ui.rail.top) ? ui.rail.top : [];
  const next = top.find((key) => featureVisible(key) && sections[key] && sections[key].nav) || "settings";
  showNav(next);
}

function clearChords() {
  for (const stop of chordStops.values()) {
    stop();
  }
  chordStops = new Map();
}

function applyChords() {
  if (!keys) {
    return;
  }
  for (const key of RAIL_KEYS) {
    const prev = chordStops.get(key);
    if (prev) {
      prev();
      chordStops.delete(key);
    }
    const digit = ui.chords && ui.chords[key];
    if (typeof digit !== "string" || !/^[1-9]$/.test(digit)) {
      continue;
    }
    const stop = keys.register({
      id: `section.${key}`,
      scope: "global",
      chords: [[`Ctrl+${digit}`]],
      run() {
        if (!featureVisible(key)) {
          return;
        }
        if (key === "update") {
          toggleUpdate();
          return;
        }
        showNav(key);
        openHome(key);
        if (tabCtl) {
          tabCtl.focusActive();
        }
      },
    });
    chordStops.set(key, stop);
  }
}

function onFeatureToggle(key, on) {
  if (!FEATURE_KEYS.includes(key)) {
    return;
  }
  ui.features[key] = on === true;
  placeRailButtons();
  fallThroughNav();
  if (!on && sections[key]) {
    hideFeatureHome(key);
  }
  persistLayout();
}

function onFeatureChord(key, digit) {
  if (!RAIL_KEYS.includes(key) || !ui.chords) {
    return;
  }
  const next = typeof digit === "string" && /^[1-9]$/.test(digit) ? digit : "";
  if (next !== "") {
    for (const other of RAIL_KEYS) {
      if (other !== key && ui.chords[other] === next) {
        ui.chords[other] = "";
      }
    }
  }
  ui.chords[key] = next;
  if (featureEditor) {
    featureEditor.paint(ui.features, ui.chords);
  }
  applyChords();
  if (shortcutsSettings) {
    shortcutsSettings.refresh();
  }
  persistLayout();
}

function refuseShortcut(text) {
  postStatus(text);
}

function onShortcutRail(key, digit) {
  if (!RAIL_KEYS.includes(key) || !ui.chords) {
    return;
  }
  const next = typeof digit === "string" && /^[1-9]$/.test(digit) ? digit : "";
  if (next !== "") {
    for (const other of RAIL_KEYS) {
      if (other !== key && ui.chords[other] === next) {
        const item = RAIL_ITEMS.find((row) => row.key === other);
        refuseShortcut(`Ctrl+${next} is already used by ${item ? item.label : other}.`);
        if (shortcutsSettings) {
          shortcutsSettings.refresh();
        }
        return;
      }
    }
    const clash = collisionOf(`section.${key}`, [[`Ctrl+${next}`]], ui);
    if (clash) {
      refuseShortcut(`Ctrl+${next} is already used by ${clash}.`);
      if (shortcutsSettings) {
        shortcutsSettings.refresh();
      }
      return;
    }
  }
  ui.chords[key] = next;
  if (featureEditor) {
    featureEditor.paint(ui.features, ui.chords);
  }
  applyChords();
  if (shortcutsSettings) {
    shortcutsSettings.refresh();
  }
  persistLayout();
}

function onShortcutDefaults() {
  ui.keys = {};
  ui.chords = chordsOf(null, ui.rail);
  if (keys) {
    keys.setOverrides(ui.keys);
  }
  applyChords();
  if (featureEditor) {
    featureEditor.paint(ui.features, ui.chords);
  }
  if (shortcutsSettings) {
    shortcutsSettings.refresh();
  }
  persistLayout();
}

function onShortcutKeys(id, chords) {
  const nextChords = Array.isArray(chords) ? chords : [];
  const clash = collisionOf(id, nextChords, ui);
  if (clash) {
    refuseShortcut(`${nextChords.length ? nextChords.map((chord) => chord.join(" ")).join(", ") : "That shortcut"} is already used by ${clash}.`);
    if (shortcutsSettings) {
      shortcutsSettings.refresh();
    }
    return;
  }
  ui.keys = clampKeyOverrides({ ...ui.keys, [id]: chordsToStored(nextChords) });
  if (keys) {
    keys.setOverrides(ui.keys);
  }
  if (shortcutsSettings) {
    shortcutsSettings.refresh();
  }
  persistLayout();
}

function onFeatureArrange(next) {
  ui.rail = railOf({ ...ui.rail, top: next.top, bottom: next.bottom });
  ui.chords = chordsOf(ui.chords, ui.rail);
  placeRailButtons();
  if (featureEditor && !featureEditor.dragging()) {
    featureEditor.arrange(ui.rail);
    featureEditor.paint(ui.features, ui.chords);
  }
  applyChords();
  persistLayout();
}

function ensureRailDrag() {
  if (railDrag || !mountRoot) {
    return;
  }
  railDrag = createRailDrag(mountRoot, {
    rail() {
      return ui.rail;
    },
    onArrange: onFeatureArrange,
  });
}

function ensureFeatureEditor() {
  if (featureEditor || !mountRoot) {
    return;
  }
  const list = mountRoot.querySelector("#feature-list");
  if (!list) {
    return;
  }
  featureEditor = createFeatureEditor(list, {
    onToggle: onFeatureToggle,
    onChord: onFeatureChord,
    onArrange: onFeatureArrange,
  });
}

function paintFeatures() {
  if (!mountRoot) {
    return;
  }
  ensureFeatureEditor();
  ensureRailDrag();
  placeRailButtons();
  if (featureEditor && !featureEditor.dragging()) {
    featureEditor.arrange(ui.rail);
    featureEditor.paint(ui.features, ui.chords);
  }
  applyChords();
  fallThroughNav();
}

function hideFeatureHome(section) {
  if (!tabCtl) {
    return;
  }
  const id = `${section}:home`;
  const active = tabCtl.list().find((item) => item.active);
  const stay = !active || active.id !== id;
  void tabCtl.closeTab(id, { stay });
}

/* A hidden top section's home is not offered again. Leave it out before planning
   so the restore notice is reserved for a tab whose item is actually gone. */
function sessionForLaunch(saved) {
  if (!saved || !Array.isArray(saved.tabs)) {
    return saved;
  }
  const tabs = saved.tabs.filter((item) => {
    if (!item || item.kind !== "home") {
      return true;
    }
    return featureVisible(item.section);
  });
  if (tabs.length === saved.tabs.length) {
    return saved;
  }
  return { ...saved, tabs };
}

let tabCtl = null;
let keys = null;
let featureEditor = null;
let railDrag = null;
let chordStops = new Map();
let testSerial = 0;
let navSection = "mail";
let logView = null;
let activityView = null;
let watchdogView = null;
let activityChrome = null;
let helpView = null;
let helpReady = null;
let activityLogLevel = "info";
let iconsPanelMod = null;
let wizardMod = null;
let helpMod = null;
let accountsMod = null;
let librariesMod = null;
let assetsMod = null;

function loadAccountsMod() {
  if (!accountsMod) {
    accountsMod = import("./settings/accounts.js");
  }
  return accountsMod;
}

function loadLibrariesMod() {
  if (!librariesMod) {
    librariesMod = import("./settings/libraries.js");
  }
  return librariesMod;
}

function loadAssetsMod() {
  if (!assetsMod) {
    assetsMod = import("./settings/assets.js");
  }
  return assetsMod;
}

function loadHelpMod() {
  if (!helpMod) {
    helpMod = import("./help/view.js");
  }
  return helpMod;
}

function loadIconsPanelMod() {
  if (!iconsPanelMod) {
    iconsPanelMod = import("./common/icons/panel.js");
  }
  return iconsPanelMod;
}

function loadWizardMod() {
  if (!wizardMod) {
    wizardMod = import("./common/icons/wizard.js");
  }
  return wizardMod;
}

async function storeSvgText(svgApi, svg) {
  return putSvgText(svgApi, svg);
}

function applyIconWizardZoom(next) {
  if (wizardMod) {
    void wizardMod.then((mod) => mod.applyIconWizardZoom(next));
  }
}

function applyIconResultZoom(next) {
  if (wizardMod) {
    void wizardMod.then((mod) => mod.applyIconResultZoom(next));
  }
}

function applyIconBenchZoom(next) {
  if (wizardMod) {
    void wizardMod.then((mod) => mod.applyIconBenchZoom(next));
  }
}

function applyIconEditorZoom(next) {
  if (wizardMod) {
    void wizardMod.then((mod) => mod.applyIconEditorZoom(next));
  }
}

function ensureHelpView() {
  if (helpView || !mountRoot) {
    return Promise.resolve(helpView);
  }
  if (!helpReady) {
    helpReady = loadHelpMod().then((mod) => {
      if (helpView || !mountRoot) {
        return helpView;
      }
      helpView = mod.createHelpView(mountRoot, undefined, {
        api,
        onBack: helpGoBack,
        tooltips: widgets && widgets.tooltips,
        state: ui.trees && ui.trees.help,
        icons: () => ui.icons,
        history: ui.helpSearchHistory,
        onHistory(rows) {
          ui.helpSearchHistory = rows;
          persistLayout();
        },
        savedSearches: ui.helpSavedSearches,
        onSavedSearches(rows) {
          ui.helpSavedSearches = rows;
          persistLayout();
        },
        prompt(spec) {
          if (!widgets || !widgets.dialogs) {
            return Promise.resolve("");
          }
          return widgets.dialogs.prompt(spec);
        },
        openIconWizard: wizardForCaller,
        iconLibraries: () => ui.iconLibraries,
        iconRecent: () => ui.iconRecent,
        swatches: () => ui.colorSwatches,
        iconConfirm(opts) {
          if (!widgets) {
            return Promise.resolve(false);
          }
          return widgets.dialogs.confirm(opts);
        },
        iconSearch: (body) => searchIcons(body),
        pickFile: pickIconFile,
        storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
        storeSvg: (svg) => storeSvgText(api, svg),
        onPersist(treeId, patch) {
          ui.trees = ui.trees || {};
          ui.trees[treeId] = { ...(ui.trees[treeId] || {}), ...patch };
          persistLayout();
        },
      });
      paintHelpMarks();
      paintHelpBack();
      return helpView;
    });
  }
  return helpReady;
}
let helpBack = createBackTracker();
let accountsView = null;
let accountsReady = null;
let logSettings = null;
let limitsSettings = null;
let mailSettings = null;
let composerSettings = null;
let signaturesSettings = null;
let shortcutsSettings = null;
let formatsSettings = null;

function ensureAccountsView() {
  if (accountsView || !mountRoot || !api) {
    return Promise.resolve(accountsView);
  }
  if (!accountsReady) {
    accountsReady = loadAccountsMod().then((mod) => {
      if (accountsView || !mountRoot || !api) {
        return accountsView;
      }
      accountsView = mod.createAccountsView(api, mountRoot, {
    host,
    menu: widgets && widgets.menus,
    onDraftChange: paintDraftActions,
    ...tableStore(),
    timeZone: () => logTimeZone,
    stampKind: () => (ui.accountStamp === "relative" ? "relative" : "datetime"),
    onStampKind(next) {
      ui.accountStamp = next === "relative" ? "relative" : "datetime";
      persistLayout();
    },
    confirm(text, name) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm({ title: `Delete ${name}?`, text, okLabel: "Delete", danger: true });
    },
    openIconWizard: wizardForCaller,
    iconConfirm(opts) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm(opts);
    },
    iconLibraries: () => ui.iconLibraries,
    iconRecent: () => ui.iconRecent,
    swatches: () => ui.colorSwatches,
    pickFile: pickIconFile,
    storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
    searchHistory: ui.accountsSearchHistory,
    onSearchHistory(rows) {
      ui.accountsSearchHistory = rows;
      persistLayout();
    },
    savedSearches: ui.accountsSavedSearches,
    onSavedSearches(rows) {
      ui.accountsSavedSearches = rows;
      persistLayout();
    },
        prompt(spec) {
          if (!widgets || !widgets.dialogs) {
            return Promise.resolve("");
          }
          return widgets.dialogs.prompt(spec);
        },
      });
      scaleTables();
      applyIcons();
      return accountsView;
    });
  }
  return accountsReady;
}

function ensureLogSettings() {
  if (logSettings || !mountRoot || !api) {
    return;
  }
  logSettings = createLogSettings(api, mountRoot, {
    timeZone: () => logTimeZone,
    onError(text) {
      showBanner(text);
    },
  });
}

function ensureLimitsSettings() {
  if (limitsSettings || !mountRoot || !api) {
    return;
  }
  limitsSettings = createLimitsSettings(api, mountRoot, {
    timeZone: () => logTimeZone,
    onError(text) {
      showBanner(text);
    },
    recentMax: () => ui.iconRecentMax,
    onRecent(next) {
      ui.iconRecentMax = next;
      ui.iconRecent = Array.isArray(ui.iconRecent) ? ui.iconRecent.slice(0, next) : [];
      dirty = true;
      return flushUiSave();
    },
    motionMs: () => ui.motionMs,
    onMotion(next) {
      ui.motionMs = next;
      applyMotion(next, mountRoot);
      dirty = true;
      return flushUiSave();
    },
  });
}

function ensureMailSettings() {
  if (mailSettings || !mountRoot || !api) {
    return;
  }
  mailSettings = createMailSettings(api, mountRoot, {
    onError(text) {
      showBanner(text);
    },
  });
}

function ensureComposerSettings() {
  if (composerSettings || !mountRoot || !api) {
    return;
  }
  composerSettings = createComposerSettings(api, mountRoot, {
    onError(text) {
      showBanner(text);
    },
  });
}

function ensureSignaturesSettings() {
  if (signaturesSettings || !mountRoot || !api) {
    return;
  }
  signaturesSettings = createSignaturesSettings(api, mountRoot, {
    ...iconPageCtx(),
    host,
    bodyZoom: () => ui.zoom.shell * ui.zoom.composeBody,
    onZoom(delta, bar) {
      stepZoom(bar ? "navButtons" : "composeBody", -delta);
    },
    onError(text) {
      showBanner(text);
    },
  });
  scaleTables();
  paintComposeZoom();
}

function ensureShortcutsSettings() {
  if (shortcutsSettings || !mountRoot) {
    return;
  }
  shortcutsSettings = createShortcutsSettings(mountRoot, {
    ui: () => ui,
    keys,
    onRail: onShortcutRail,
    onKeys: onShortcutKeys,
    onDefaults: onShortcutDefaults,
    onStatus: refuseShortcut,
    confirm(opts) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm(opts);
    },
  });
}

function ensureFormatsSettings() {
  if (formatsSettings || !mountRoot || !api) {
    return;
  }
  formatsSettings = createFormatsSettings(api, mountRoot, {
    timeFormat: () => profileTimeFormat,
    getUi: () => ui,
    onSave(next) {
      ui.formats = next.formats;
      persistLayout();
      const previousZone = profileZone;
      const zonePromise = next.timezone !== profileZone
        ? api.prefs.set({ timezone: next.timezone }).then((prefs) => {
          profileZone = next.timezone;
          if (prefs && (prefs.timeFormat === "12h" || prefs.timeFormat === "24h")) {
            profileTimeFormat = prefs.timeFormat;
          }
        })
        : Promise.resolve();
      return zonePromise.then(() => {
        applyFormatPrefs({ timezone: profileZone, timeFormat: profileTimeFormat });
      }, (err) => {
        applyFormatPrefs({ timezone: previousZone, timeFormat: profileTimeFormat });
        throw err;
      });
    },
    onError(text) {
      showBanner(text);
    },
  });
}

function ensureSettingsHeading(heading) {
  if (heading === "accounts") {
    void ensureAccountsView().then((view) => {
      if (view && typeof view.refresh === "function") {
        void view.refresh();
      }
      placeSettingsTitle("accounts");
    });
  } else if (heading === "log") {
    ensureLogSettings();
  } else if (heading === "limits") {
    ensureLimitsSettings();
  } else if (heading === "mail") {
    ensureMailSettings();
  } else if (heading === "composer") {
    ensureComposerSettings();
  } else if (heading === "signatures") {
    ensureSignaturesSettings();
    if (signaturesSettings) {
      void signaturesSettings.refresh();
    }
  } else if (heading === "shortcuts") {
    ensureShortcutsSettings();
  } else if (heading === "formats") {
    ensureFormatsSettings();
  }
  placeSettingsTitle(heading);
}

function placeSettingsTitle(heading) {
  if (!mountRoot || typeof heading !== "string") {
    return;
  }
  const pane = mountRoot.querySelector(`[data-settings="${heading}"]`);
  const bar = pane && pane.querySelector(":scope > .button-bar");
  placeBarTitle(bar);
}

let unlistenFormats = null;
let profileTimeFormat = "24h";
let profileZone = "";
let logTimeZone = "America/Vancouver";
let mailTree = null;
let mailActions = null;
let mailNav = null;
let mailList = null;
let contactsView = null;
let mailSearch = null;
let mailTreeStrip = null;
let mailToolbar = null;
let mailReader = null;
let msgTabs = null;
let draftTabs = null;
let syncing = 0;
let syncTurn = null;
let syncIds = [];
let stopRequested = false;
let updateStartedAt = 0;
let updatePie = null;
const cancelSent = new Set();
let motionQuery = null;
let onMotion = null;

function clamp(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

function letters(root, pressed, onPick) {
  for (let code = 65; code <= 90; code += 1) {
    const letter = String.fromCharCode(code);
    const button = document.createElement("button");
    button.type = "button";
    button.dataset.letter = letter;
    button.textContent = letter;
    button.setAttribute("aria-pressed", pressed && letter === "A" ? "true" : "false");
    button.addEventListener("click", () => {
      for (const other of root.querySelectorAll("button")) {
        other.setAttribute("aria-pressed", other === button ? "true" : "false");
      }
      if (typeof onPick === "function") {
        onPick(letter);
      }
    });
    root.append(button);
  }
}

function mondayIndex(date) {
  return (date.getDay() + 6) % 7;
}

function addDays(date, count) {
  const next = new Date(date);
  next.setDate(next.getDate() + count);
  return next;
}

function fillCalendar(today) {
  const mini = mountRoot.querySelector("#mini-cal");
  const month = mountRoot.querySelector("#month");
  const names = document.createElement("div");
  names.className = "week week-names";
  for (const name of ["M", "T", "W", "T", "F", "S", "S"]) {
    const cell = document.createElement("span");
    cell.textContent = name;
    names.append(cell);
  }
  mini.append(names);

  const first = new Date(today.getFullYear(), today.getMonth(), 1);
  const last = new Date(today.getFullYear(), today.getMonth() + 1, 0);
  for (let pad = 0; pad < mondayIndex(first); pad += 1) {
    month.append(document.createElement("div"));
  }
  const start = addDays(first, -7 - mondayIndex(first));
  const end = addDays(last, 7 + (6 - mondayIndex(last)));
  const sameDay = (a, b) =>
    a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate();

  let cursor = start;
  while (cursor <= end) {
    const week = document.createElement("div");
    week.className = "week";
    for (let day = 0; day < 7; day += 1) {
      const cell = document.createElement("span");
      cell.textContent = String(cursor.getDate());
      if (cursor.getMonth() !== today.getMonth()) {
        cell.dataset.outside = "true";
      }
      if (sameDay(cursor, today)) {
        cell.dataset.today = "true";
      }
      const block = document.createElement("div");
      block.textContent = String(cursor.getDate());
      if (sameDay(cursor, today)) {
        block.dataset.today = "true";
      }
      if (cursor >= first && cursor <= last) {
        month.append(block);
      }
      week.append(cell);
      cursor = addDays(cursor, 1);
    }
    mini.append(week);
  }
}

function activityViewName(name) {
  return name === "activity" || name === "watchdog" ? name : "log";
}

function ensureActivityView() {
  if (activityView || !mountRoot || !api) {
    return;
  }
  activityView = createActivityView(mountRoot.querySelector("[data-activity-pane='activity']"), api, {
    defer: true,
    timeZone: logTimeZone,
    history: ui.activity.history === true,
    onHistory(value) {
      ui.activity.history = value === true;
      persistLayout();
    },
    onSync(payload) {
      const snap = syncPayload(payload);
      const prev = syncing;
      syncing = snap.count;
      syncTurn = snap.turn;
      syncIds = snap.ids;
      if (snap.count === 0) {
        if (prev > 0 && !stopRequested) {
          if (updatePie) {
            updatePie.finish();
          }
          if (updateStartedAt) {
            showStatus(`Updated in ${shortDuration(Date.now() - updateStartedAt)}`);
            updateStartedAt = 0;
          }
        } else if (stopRequested) {
          updateStartedAt = 0;
        }
        stopRequested = false;
        cancelSent.clear();
      } else if (stopRequested) {
        if (updatePie) {
          updatePie.hide();
        }
        cancelRunningSync();
      } else if (updatePie) {
        updatePie.follow(snap.turn);
      }
      paintUpdate();
    },
    onError(text) {
      const banner = mountRoot.querySelector("#banner");
      if (banner && !banner.hidden) {
        return;
      }
      showBanner(text);
    },
    optionsbar: mountRoot.querySelector(".log-options"),
    root: mountRoot,
    ...tableStore(),
  });
  scaleTables();
}

function ensureLogView() {
  if (logView || !mountRoot || !api) {
    return;
  }
  logView = createLogView(mountRoot.querySelector("[data-activity-pane='log']"), api, {
    timeZone: logTimeZone,
    zoom: ui.zoom.log,
    filter: ui.log,
    logLevel: activityLogLevel,
    root: mountRoot,
    optionsbar: mountRoot.querySelector(".log-options"),
    host,
    onFilter(next) {
      ui.log = next;
      persistLayout();
    },
    onLogLevel(level) {
      return api.prefs.set({ logLevel: level });
    },
    onError(text) {
      showBanner(text);
    },
    ...tableStore(),
  });
}

function ensureWatchdogView() {
  if (watchdogView || !mountRoot || !api) {
    return;
  }
  watchdogView = createWatchdogView(mountRoot.querySelector("[data-activity-pane='watchdog']"), api, tableStore());
  scaleTables();
}

function ensureActivityViews() {
  const name = activityViewName(ui.activity.view);
  if (name === "activity") {
    ensureActivityView();
  } else if (name === "watchdog") {
    ensureWatchdogView();
  } else {
    ensureLogView();
  }
}

function setActivityView(name) {
  const view = activityViewName(name);
  forwarder?.navigate(`activity view ${view}`);
  ui.activity.view = view;
  paintActivity();
  persistLayout();
  syncLog();
  void kickActivity();
}

function bindNavAffordances() {
  for (const button of mountRoot.querySelectorAll(".nav-buttons button")) {
    widgets.tooltips.bind(button, button.getAttribute("aria-label") || "");
  }
  const addHost = mountRoot.querySelector("#bots-add-host");
  if (addHost) {
    widgets.tooltips.bind(addHost, "A bot cannot be connected yet.");
  }
  const activity = mountRoot.querySelector('.nav-buttons [data-section="activity"]');
  widgets.menus.bind(activity, () => {
    const view = activityViewName(ui.activity.view);
    return [
      {
        label: "Activities",
        current: view === "activity",
        onSelect() {
          setActivityView("activity");
          showNav("activity");
          openHome("activity");
        },
      },
      {
        label: "Logs",
        current: view === "log",
        onSelect() {
          setActivityView("log");
          showNav("activity");
          openHome("activity");
        },
      },
      {
        label: "Watchdogs",
        current: view === "watchdog",
        onSelect() {
          setActivityView("watchdog");
          showNav("activity");
          openHome("activity");
        },
      },
    ];
  });
}

function paintActivity() {
  const name = activityViewName(ui.activity.view);
  if (activityPanelShowing()) {
    ensureActivityViews();
  }
  for (const button of mountRoot.querySelectorAll("[data-activity-view]")) {
    button.setAttribute("aria-selected", button.dataset.activityView === name ? "true" : "false");
  }
  for (const pane of mountRoot.querySelectorAll("[data-activity-pane]")) {
    pane.hidden = pane.dataset.activityPane !== name;
  }
  const top = mountRoot.querySelector(".log-topbar");
  if (top) {
    top.setAttribute("aria-label", name === "activity" ? "Activity tools" : name === "watchdog" ? "Watchdog tools" : "Log tools");
  }
  if (logView) {
    logView.setChrome(name === "log");
  }
  if (activityView) {
    activityView.setShown(name === "activity");
  }
  if (watchdogView) {
    watchdogView.setShown(name === "watchdog");
  }
  if (activityChrome) {
    activityChrome.setView(name);
  }
}

function syncLog() {
  if (activityPanelShowing() && activityViewName(ui.activity.view) === "log") {
    ensureLogView();
  }
  if (!logView) {
    return;
  }
  const panel = mountRoot.querySelector("#panel-activity");
  const show = panel && !panel.hidden && ui.activity.view === "log";
  if (show) {
    logView.setZoom(ui.zoom.log);
    logView.open().then(() => {
      logView.measure();
    }).catch((err) => {
      showBanner(messageOf(err));
    });
  } else {
    logView.close();
  }
}

function homeIconNode(section) {
  const icon = iconElement(section);
  if (!icon) {
    return null;
  }
  const clone = icon.cloneNode(true);
  clone.removeAttribute("id");
  return clone;
}

function homeIconLabel(section) {
  const icon = iconElement(section);
  if (!icon) {
    return "";
  }
  if (icon.tagName === "IMG") {
    return icon.getAttribute("src") || "";
  }
  const classes = [...icon.classList].filter((name) => name !== "icon");
  if (classes.length > 0) {
    return classes.join(" ");
  }
  return icon.dataset.iconDefinition || "";
}

function openHelpTopic(pageId, sectionId) {
  showNav("help");
  openHome("help");
  if (helpView) {
    helpView.open(pageId, sectionId);
    return;
  }
  void ensureHelpView().then((view) => {
    if (view) {
      view.open(pageId, sectionId);
    }
  });
}

function openFontAwesomeHelp() {
  if (!featureVisible("help")) {
    return;
  }
  openHelpTopic("settings", "fontawesome");
}

function onHelpJump(event) {
  const button = event.target instanceof Element ? event.target.closest("[data-help-page]") : null;
  if (!button || !mountRoot || !mountRoot.contains(button) || !featureVisible("help")) {
    return;
  }
  openHelpTopic(button.dataset.helpPage || "", button.dataset.helpSection || "");
}

/* D-10 (D-Q18): Back on the Help toolbar. */
function paintHelpBack() {
  if (helpView && tabCtl) {
    helpView.setBackEnabled(helpBack.target(tabCtl.list()) !== null);
  }
}

function helpGoBack() {
  if (!tabCtl) {
    return;
  }
  const target = helpBack.target(tabCtl.list());
  if (!target) {
    paintHelpBack();
    return;
  }
  showNav(target.section);
  tabCtl.activate(target.id);
}

function showNav(section) {
  if (!mountRoot) {
    return;
  }
  const meta = sections[section];
  if (!meta || !featureVisible(section)) {
    return;
  }
  if (meta.nav) {
    navSection = section;
  }
  for (const button of mountRoot.querySelectorAll(".nav-buttons [data-section]")) {
    button.setAttribute("aria-pressed", button.dataset.section === section ? "true" : "false");
  }
  for (const body of mountRoot.querySelectorAll("[data-nav]")) {
    body.hidden = body.dataset.nav !== navSection;
  }
  if (section === "help") {
    void ensureHelpView();
  }
  if (navSection === "mail" && mailNav) {
    void Promise.resolve(mailNav.start()).then(() => paintActiveMailPath());
  }
  if (navSection === "contacts" && contactsView) {
    void contactsView.start().then(() => paintHelpMarks());
  }
  if (navSection === "activity") {
    ensureActivityViews();
    syncLog();
    void kickActivity();
  }
  syncActivityLive();
}

/* The activity table is not built until that section is showing. A mail
   restore does not paint the history rows or call activity.list. */
function kickActivity() {
  if (!mountRoot || ui.activity.view === "log") {
    return Promise.resolve();
  }
  const pane = mountRoot.querySelector('[data-nav="activity"]');
  if (!pane || pane.hidden) {
    return Promise.resolve();
  }
  ensureActivityViews();
  if (!activityView) {
    return Promise.resolve();
  }
  return activityView.start();
}

function paintSessionRestore() {
  const box = mountRoot && mountRoot.querySelector("#session-restore");
  if (box) {
    box.checked = !ui.session || ui.session.restore !== false;
  }
  const max = mountRoot && mountRoot.querySelector("#session-max");
  if (max) {
    max.value = String(clampMaxTabs(ui.session && ui.session.maxTabs));
  }
}

function openDraftTab(draft, messageId) {
  if (!tabCtl || !draft || typeof draft.id !== "string" || draft.id === "") {
    return null;
  }
  return tabCtl.openTab({
    section: "mail",
    kind: "draft",
    key: draft.id,
    title: draftTitle(draft.subject),
    icon: KIND_ICONS.draft,
    context: {
      draftId: draft.id,
      messageId: typeof messageId === "string" ? messageId : "",
    },
  });
}

async function composeContact(email, name) {
  if (!api || !api.draft || typeof email !== "string" || email === "") {
    return;
  }
  try {
    const draft = await api.draft.new({ mode: "new" });
    const saved = await api.draft.save({
      id: draft.id,
      to: [{ name: typeof name === "string" ? name : "", email }],
    });
    openDraftTab(saved && saved.id ? saved : draft, "");
  } catch (err) {
    showBanner(err instanceof Error && err.message ? err.message : "Could not start a draft");
  }
}

async function composeNew() {
  if (!api || !api.draft) {
    return;
  }
  try {
    const draft = await api.draft.new({ mode: "new" });
    openDraftTab(draft, "");
  } catch (err) {
    showBanner(err instanceof Error && err.message ? err.message : "Could not start a draft");
  }
}

function paintMailCompose() {
  if (!mailToolbar || typeof mailToolbar.setCompose !== "function") {
    return;
  }
  const row = mailList && typeof mailList.selectedRow === "function" ? mailList.selectedRow() : null;
  const current = mailReader && typeof mailReader.current === "function" ? mailReader.current() : null;
  const on = Boolean(current && typeof current.messageId === "string" && current.messageId !== "" &&
    !(row && row.draft === true) && current.isDraft !== true);
  mailToolbar.setCompose(on);
}

async function composeFromMessage(mode, messageId) {
  if (!api || !api.draft || typeof messageId !== "string" || messageId === "") {
    return;
  }
  try {
    const draft = await api.draft.new({ mode, sourceId: messageId });
    openDraftTab(draft, "");
  } catch (err) {
    showBanner(err instanceof Error && err.message ? err.message : "Could not start that draft");
  }
}

async function openDraftFromMessage(messageId) {
  if (!api || !api.draft || typeof messageId !== "string" || messageId === "") {
    return;
  }
  try {
    const draft = await api.draft.get({ messageId });
    openDraftTab(draft, messageId);
  } catch (err) {
    showBanner(err instanceof Error && err.message ? err.message : "Could not open that draft");
  }
}

function openMailMessageTab(ctx) {
  if (!tabCtl || !ctx || typeof ctx.messageId !== "string" || ctx.messageId === "") {
    return null;
  }
  const key = tabKeyOf(ctx.raId, ctx.emailId);
  if (key === "") {
    return null;
  }
  return tabCtl.openTab({
    section: "mail",
    kind: "msg",
    key,
    title: tabTitle(ctx.subject),
    icon: KIND_ICONS.msg,
    context: ctx,
  });
}

function openHomeMessageTab() {
  const current = mailReader && typeof mailReader.current === "function" ? mailReader.current() : null;
  if (!current || typeof current.messageId !== "string" || current.messageId === "") {
    return;
  }
  const mailboxId = mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : "";
  const row = mailList && typeof mailList.selectedRow === "function" ? mailList.selectedRow() : null;
  const fromRow = row ? contextFromRow(row, mailboxId) : null;
  const ctx = fromRow && fromRow.messageId === current.messageId
    ? fromRow
    : contextFromWire(current.messageId, current.subject, mailboxId);
  openMailMessageTab(ctx);
}

function applyHomeContext(entry) {
  if (!mountRoot || !entry || entry.kind !== "home") {
    return;
  }
  if (entry.section === "help") {
    void ensureHelpView();
  }
  const ctx = entry.context;
  if (entry.section === "settings" && ctx && typeof ctx.heading === "string") {
    const buttons = [...mountRoot.querySelectorAll("[data-heading]")];
    const button = buttons.find((item) => item.dataset.heading === ctx.heading);
    if (button) {
      for (const other of buttons) {
        if (other === button) {
          other.setAttribute("aria-current", "true");
        } else {
          other.removeAttribute("aria-current");
        }
      }
      for (const pane of mountRoot.querySelectorAll("[data-settings]")) {
        pane.hidden = pane.dataset.settings !== ctx.heading;
      }
      if (ctx.heading === "theme") {
        paintTheme();
      }
      ensureSettingsHeading(ctx.heading);
      if (ctx.heading === "log" && logSettings) {
        logSettings.refresh();
      }
      if (ctx.heading === "limits" && limitsSettings) {
        limitsSettings.refresh();
      }
      if (ctx.heading === "mail" && mailSettings) {
        mailSettings.refresh();
      }
      if (ctx.heading === "composer" && composerSettings) {
        composerSettings.refresh();
      }
      if (ctx.heading === "signatures" && signaturesSettings) {
        void signaturesSettings.refresh();
      }
      if (ctx.heading === "shortcuts" && shortcutsSettings) {
        shortcutsSettings.refresh();
      }
      if (ctx.heading === "formats" && formatsSettings) {
        formatsSettings.refresh();
      }
      if (ctx.heading === "icons") {
        void ensureIconsPanel().then(() => {
          placeSettingsTitle("icons");
        });
        paintDraftActions();
      }
      if (ctx.heading === "libraries") {
        void ensureLibrariesPanel().then(() => {
          placeSettingsTitle("libraries");
        });
      }
      if (ctx.heading === "assets") {
        void ensureAssetsPanel().then(() => {
          placeSettingsTitle("assets");
        });
      }
      if (ctx.heading === "signatures") {
        ensureSignaturesSettings();
        if (signaturesSettings) {
          void signaturesSettings.refresh();
        }
      }
      if (ctx.heading === "accounts") {
        void ensureAccountsView().then((view) => {
          if (view && typeof view.refresh === "function") {
            void view.refresh();
          }
          placeSettingsTitle("accounts");
        });
      }
      placeSettingsTitle(ctx.heading);
    }
  }
  if (entry.section === "mail") {
    const mailboxId = ctx && typeof ctx.mailboxId === "string" ? ctx.mailboxId : "";
    if (mailboxId !== "") {
      for (const button of mountRoot.querySelectorAll('[data-nav="mail"] .tree [role="treeitem"]')) {
        if (button.dataset.nodeId === mailboxId) {
          button.setAttribute("aria-current", "true");
        } else {
          button.removeAttribute("aria-current");
        }
      }
    }
    if (mailSearch && mailSearch.active()) {
      mailSearch.dismiss();
    }
    paintMailPath(mailboxId);
    if (mailList) {
      pendingHome = Promise.resolve(mailList.open(mailboxId));
    }
  }
  if (entry.section === "contacts") {
    if (contactsView) {
      void contactsView.start().then(() => paintHelpMarks());
    }
  }
}

async function openInitialTabs() {
  if (!tabCtl) {
    return;
  }
  const saved = sessionForLaunch(ui.session);
  pendingHome = Promise.resolve();
  launching = true;
  restoring = true;
  tabCtl.restore([]);
  restoring = false;
  let marked = true;
  try {
    waitLog("session open", "start");
    marked = await markSessionOpen();
    waitLog("session open", marked ? "stop (saved)" : "stop (failed)");
    if (!tabCtl || !mountRoot) {
      return;
    }
    let goneMsg = new Set();
    if (marked && saved && Array.isArray(saved.tabs) && saved.tabs.some((tab) => tab && tab.kind === "msg") && api && api.message && typeof api.message.get === "function") {
      goneMsg = await missingMessageTabs(saved.tabs, (args) => api.message.get(args));
    }
    const plan = planRestore(saved, marked ? (tab) => {
      if (tab && tab.kind === "msg" && goneMsg.has(tab.id)) {
        return false;
      }
      return tabCtl.resolves(tab);
    } : undefined);
    const use = marked ? plan : {
      mode: "quick",
      tabs: [],
      dropped: [],
      unexpected: plan.unexpected === true,
      limited: 0,
    };
    restoring = true;
    launching = false;
    let dropped = [];
    waitLog("restore tabs", "start");
    try {
      if (use.mode === "first") {
        if (featureVisible("mail")) {
          showNav("mail");
          openHome("mail");
        }
      } else if (use.mode === "quick") {
        dropped = tabCtl.restore([]);
      } else if (use.mode === "empty") {
        if (featureVisible("mail")) {
          showNav("mail");
        }
        dropped = tabCtl.restore([]);
      } else {
        dropped = tabCtl.restore(use.tabs);
        const active = tabCtl.list().find((item) => item.active);
        if (active && active.kind === "home" && featureVisible(active.section)) {
          showNav(active.section);
        } else if (featureVisible("mail")) {
          showNav("mail");
        } else {
          navSection = "mail";
          fallThroughNav();
        }
        applyHomeContext(active);
      }
      await pendingHome;
    } finally {
      restoring = false;
      waitLog("restore tabs", "stop (ready)");
    }
    if (use.unexpected && widgets) {
      widgets.toaster.toast("Unexpected shutdown, performing quick start.");
    }
    if (use.limited > 0 && widgets) {
      const max = clampMaxTabs(saved && saved.maxTabs);
      widgets.toaster.toast(`Max tabs is ${max}. Some tabs stayed closed.`);
    }
    const gone = [...use.dropped, ...dropped];
    if (widgets) {
      for (const item of gone) {
        const title = item && typeof item.title === "string" && item.title !== "" ? item.title : "Tab";
        widgets.toaster.toast(`${title} could not be restored.`);
      }
    }
    noteSession();
  } finally {
    launching = false;
    restoring = false;
  }
}

function openHome(section, context) {
  if (!tabCtl || launching) {
    return null;
  }
  forwarder?.navigate(`home ${section}`);
  return tabCtl.openHome(section, context);
}

function bindTabKeys() {
  if (!keys || !tabCtl) {
    return;
  }
  const tab = (id, chords, run) => {
    keys.register({ id, scope: "workspace", chords, run });
  };
  tab("tab.next", [["Ctrl+Tab"]], () => {
    tabCtl.cycle(1);
  });
  tab("tab.previous", [["Ctrl+Shift+Tab"]], () => {
    tabCtl.cycle(-1);
  });
  tab("tab.close", [["Ctrl+W"], ["Ctrl+F4"]], () => {
    void tabCtl.closeActive();
  });
  tab("tab.new", [["Ctrl+T"]], () => {});
  tab("tab.reopen", [["Ctrl+Shift+T"]], () => {
    tabCtl.reopenClosed();
  });
  keys.register({
    id: "edit.undo",
    scope: "global",
    chords: [["Ctrl+Z"]],
    run() {
      runHistory("undo");
    },
  });
  keys.register({
    id: "edit.redo",
    scope: "global",
    chords: [["Ctrl+Shift+Z"]],
    run() {
      runHistory("redo");
    },
  });
  tab("tab.reload", [["Ctrl+R"]], () => {
    tabCtl.reloadActive();
  });
  for (let n = 1; n <= 9; n += 1) {
    const index = n - 1;
    tab(`tab.goto.${n}`, [[`Alt+${n}`]], () => {
      tabCtl.activateAt(index);
    });
  }
}

let navRail = null;

function navLiveMin() {
  if (navRail) {
    return navRail.liveMin();
  }
  return ui.nav.min;
}

function clampNavWidth(width) {
  return Math.round(clamp(width, navLiveMin(), NAV_MAX));
}

function paintNavChrome(instant) {
  if (!mountRoot || !ui.nav) {
    return;
  }
  if (!ui.nav.hidden) {
    ui.nav.width = clampNavWidth(ui.nav.width);
  }
  ui.nav.min = navLiveMin();
  ui.nav.max = NAV_MAX;
  if (navRail) {
    navRail.paint(instant === true);
    return;
  }
  const nav = mountRoot.querySelector("#nav");
  if (!nav) {
    return;
  }
  if (ui.nav.hidden) {
    nav.classList.add("is-hidden");
    nav.style.width = "0px";
  } else {
    nav.classList.remove("is-hidden");
    nav.style.width = `${ui.nav.width}px`;
  }
  if (instant) {
    nav.classList.add("is-instant");
  }
}

function bindNavResize() {
  const nav = mountRoot.querySelector("#nav");
  const handle = mountRoot.querySelector("#nav-resize");
  paintNavChrome(true);
  handle.addEventListener("pointerdown", (event) => {
    if (ui.nav.hidden) {
      return;
    }
    nav.classList.add("is-resizing");
    handle.setPointerCapture(event.pointerId);
    const move = (pointer) => {
      const width = clampNavWidth(pointer.clientX - nav.getBoundingClientRect().left);
      ui.nav.width = width;
      nav.style.width = `${ui.nav.width}px`;
      paintNavChrome();
    };
    const stop = (pointer) => {
      move(pointer);
      nav.classList.remove("is-resizing");
      handle.removeEventListener("pointermove", move);
      handle.removeEventListener("pointerup", stop);
      persistLayout();
    };
    handle.addEventListener("pointermove", move);
    handle.addEventListener("pointerup", stop);
  });
}

function bindNavRail() {
  if (navRail) {
    navRail.destroy();
    navRail = null;
  }
  navRail = createNavRail(mountRoot, {
    zoom() {
      return barZoomOf(ui);
    },
    width() {
      return ui.nav.width;
    },
    hidden() {
      return ui.nav.hidden === true;
    },
    rail() {
      return ui.rail;
    },
    bindTip(node, text) {
      if (widgets && widgets.tooltips) {
        widgets.tooltips.bind(node, text);
      }
    },
    toggleHidden() {
      ui.nav.hidden = ui.nav.hidden !== true;
      paintNavChrome();
      persistLayout();
    },
  });
  paintNavChrome(true);
}

function bindSplit(name) {
  const handle = mountRoot.querySelector(`[data-split="${name}"]`);
  const pane = handle.previousElementSibling;
  const bounds = ui[name];
  pane.style.flexBasis = `${bounds.split * 100}%`;
  handle.addEventListener("pointerdown", (event) => {
    const parent = handle.parentElement;
    handle.setPointerCapture(event.pointerId);
    const move = (pointer) => {
      const rect = parent.getBoundingClientRect();
      const ratio = rect.width > 0
        ? clamp((pointer.clientX - rect.left) / rect.width, bounds.min, bounds.max)
        : bounds.split;
      bounds.split = ratio;
      pane.style.flexBasis = `${ratio * 100}%`;
    };
    const stop = (pointer) => {
      move(pointer);
      handle.removeEventListener("pointermove", move);
      handle.removeEventListener("pointerup", stop);
      persistLayout();
    };
    handle.addEventListener("pointermove", move);
    handle.addEventListener("pointerup", stop);
  });
}

function chooseTheme(next, record, onFail) {
  if (!mountRoot) {
    return;
  }
  const previous = themeChoice;
  const previousUi = ui.themeChoice;
  const pushed = Boolean(record) && next !== previous;
  if (pushed) {
    themePast.push(previous);
    themeFuture = [];
  }
  themeChoice = next;
  ui.themeChoice = next;
  paintTheme();
  watchScheme();
  const core = next === "light" || next === "system" ? next : "dark";
  dirty = true;
  if (saveTimer) {
    window.clearTimeout(saveTimer);
    saveTimer = 0;
  }
  flushUiSave();
  if (!api || typeof api.prefs === "undefined") {
    refreshThemes(session);
    return;
  }
  api.prefs.set({ theme: core }).then(() => {
    if (mountRoot && themeChoice === next) {
      refreshThemes(session);
    }
  }).catch((err) => {
    if (!mountRoot) {
      return;
    }
    if (pushed) {
      themePast.pop();
    }
    if (typeof onFail === "function") {
      onFail();
    }
    themeChoice = previous;
    ui.themeChoice = previousUi;
    paintTheme();
    watchScheme();
    showSaveFailure(err);
  });
}

function bindOneZoom(label) {
  if (!label || label.dataset.zoomBound === "1") {
    return;
  }
  const input = label.querySelector("input");
  if (!input) {
    return;
  }
  label.dataset.zoomBound = "1";
  const boundKey = label.dataset.zoom;
  if (boundKey === "colorPickerZoom" || boundKey === "iconWizardZoom" || boundKey === "iconResultZoom" || boundKey === "iconBenchZoom" || boundKey === "iconEditorZoom" || boundKey === "radialZoom") {
    const key = boundKey;
    const showOwn = () => {
      const next = key === "radialZoom" ? radialZoomOf(input.value) : colorZoomOf(input.value);
      if (key === "colorPickerZoom") {
        ui.colorPickerZoom = next;
        bindColorPicker({ zoom: next });
      } else if (key === "iconWizardZoom") {
        ui.iconWizardZoom = next;
        void loadWizardMod().then((mod) => mod.applyIconWizardZoom(next));
      } else if (key === "iconResultZoom") {
        ui.iconResultZoom = next;
        void loadWizardMod().then((mod) => mod.applyIconResultZoom(next));
      } else if (key === "iconBenchZoom") {
        ui.iconBenchZoom = next;
        void loadWizardMod().then((mod) => mod.applyIconBenchZoom(next));
      } else if (key === "radialZoom") {
        ui.radialZoom = next;
        applyRadialZoom(next);
      } else {
        ui.iconEditorZoom = next;
        void loadWizardMod().then((mod) => mod.applyIconEditorZoom(next));
      }
      paintZoomSliders();
    };
    input.addEventListener("input", showOwn);
    input.addEventListener("change", () => {
      showOwn();
      persistLayout();
    });
    return;
  }
  if (!(boundKey in ui.zoom) && !MAIL_ZOOM_KEYS.has(boundKey)) {
    return;
  }
  const value = label.querySelector(".zoom-value");
  const show = () => {
    const key = label.dataset.zoom;
    if (!(key in ui.zoom)) {
      return;
    }
    ui.zoom[key] = zoomClamp(key, input.value);
    for (const other of mountRoot.querySelectorAll(`[data-zoom="${key}"]`)) {
      const field = other.querySelector("input");
      const reading = other.querySelector(".zoom-value");
      if (field && field !== input) {
        field.value = String(ui.zoom[key]);
      }
      if (reading) {
        reading.textContent = zoomLabel(ui.zoom[key]);
      }
    }
    if (value) {
      value.textContent = zoomLabel(ui.zoom[key]);
    }
    /* Shell multiplies every pane. Any other row changes only itself.
       Button bars used to go through the full pass and measure every scroller. */
    if (key === "shell") {
      applyZoom();
    } else {
      applyZoomKey(key);
    }
  };
  input.addEventListener("input", show);
  input.addEventListener("change", () => {
    show();
    persistLayout();
  });
}

function bindSettings() {
  const sessionRestore = mountRoot.querySelector("#session-restore");
  if (sessionRestore) {
    sessionRestore.addEventListener("change", () => {
      ui.session.restore = sessionRestore.checked === true;
      noteSession();
      persistLayout();
    });
  }
  const sessionMax = mountRoot.querySelector("#session-max");
  if (sessionMax) {
    sessionMax.addEventListener("change", () => {
      const next = clampMaxTabs(sessionMax.value);
      sessionMax.value = String(next);
      ui.session.maxTabs = next;
      noteSession();
      persistLayout();
    });
  }
  for (const label of mountRoot.querySelectorAll("[data-zoom]")) {
    bindOneZoom(label);
  }
  const wheelSwitch = mountRoot.querySelector("#zoom-wheel");
  if (wheelSwitch) {
    wheelSwitch.addEventListener("click", () => {
      ui.zoom.wheel = ui.zoom.wheel === "toward" ? "away" : "toward";
      paintWheelSwitch();
      persistLayout();
    });
  }
  const themeDefault = mountRoot.querySelector("#theme-default");
  const themeUndo = mountRoot.querySelector("#theme-undo");
  const themeRedo = mountRoot.querySelector("#theme-redo");
  if (themeDefault) {
    themeDefault.addEventListener("click", () => {
      if (effectiveChoice(themeChoice, catalog.themes) === "system") {
        return;
      }
      chooseTheme("system", true);
    });
  }
  if (themeUndo) {
    themeUndo.addEventListener("click", () => {
      if (themePast.length === 0) {
        return;
      }
      const current = themeChoice;
      const next = themePast.pop();
      themeFuture.push(current);
      chooseTheme(next, false, () => {
        themeFuture.pop();
        themePast.push(next);
      });
    });
  }
  if (themeRedo) {
    themeRedo.addEventListener("click", () => {
      if (themeFuture.length === 0) {
        return;
      }
      const current = themeChoice;
      const next = themeFuture.pop();
      themePast.push(current);
      chooseTheme(next, false, () => {
        themePast.pop();
        themeFuture.push(next);
      });
    });
  }
  for (const [id, key] of [["#body-font", "body"], ["#mono-font", "mono"]]) {
    const select = mountRoot.querySelector(id);
    if (!select) {
      continue;
    }
    showFont(select, ui.fonts[key]);
    select.addEventListener("change", () => {
      if (ui.fontSource !== "override") {
        return;
      }
      ui.fonts[key] = select.value;
      applyFonts();
      persistLayout();
    });
  }
  const fontSource = mountRoot.querySelector("#font-source");
  if (fontSource) {
    fontSource.addEventListener("change", () => {
      const next = fontSource.value === "override" ? "override" : "theme";
      if (next === "override" && ui.fontSource !== "override") {
        const computed = getComputedStyle(mountRoot);
        const body = unquote(computed.getPropertyValue("--pav-font")).trim();
        const mono = unquote(computed.getPropertyValue("--pav-font-mono")).trim();
        if (body) {
          ui.fonts.body = body;
        }
        if (mono) {
          ui.fonts.mono = mono;
        }
      }
      ui.fontSource = next;
      applyFonts();
      persistLayout();
    });
  }
  const themeList = mountRoot.querySelector("#theme-list");
  if (themeList) {
    themeList.addEventListener("change", (event) => {
      const input = event.target;
      if (!(input instanceof HTMLInputElement) || input.name !== "pav-theme") {
        return;
      }
      chooseTheme(input.value, true);
    });
  }
  const themeFolder = mountRoot.querySelector("#theme-folder");
  if (themeFolder) {
    const commitFolder = () => {
      const next = themeFolder.value.trim();
      if (next === folderField) {
        return;
      }
      api.themes.folder.set(next).then(() => refreshThemes(session)).catch((err) => {
        if (!mountRoot) {
          return;
        }
        themeFolder.value = folderField;
        showBanner(messageOf(err));
      });
    };
    themeFolder.addEventListener("change", commitFolder);
    themeFolder.addEventListener("keydown", (event) => {
      if (event.key === "Enter") {
        event.preventDefault();
        commitFolder();
      }
    });
    const pick = mountRoot.querySelector("#theme-folder-pick");
    if (pick) {
      pick.addEventListener("click", () => {
        const dialog = host && host.dialog;
        if (!dialog || typeof dialog.open !== "function") {
          showBanner("Folder picker is not available.");
          return;
        }
        dialog.open({ directory: true, title: "Themes folder" }).then((picked) => {
          if (!mountRoot || picked == null || picked === "" || Array.isArray(picked)) {
            return;
          }
          themeFolder.value = String(picked);
          commitFolder();
        }).catch((err) => {
          if (mountRoot) {
            showBanner(messageOf(err));
          }
        });
      });
    }
  }
  const themeRefresh = mountRoot.querySelector("#theme-refresh");
  if (themeRefresh) {
    themeRefresh.addEventListener("click", () => {
      refreshThemes(session);
    });
  }
  for (const button of mountRoot.querySelectorAll("[data-heading]")) {
    button.addEventListener("click", () => {
      for (const other of mountRoot.querySelectorAll("[data-heading]")) {
        other.removeAttribute("aria-current");
      }
      button.setAttribute("aria-current", "true");
      for (const pane of mountRoot.querySelectorAll("[data-settings]")) {
        pane.hidden = pane.dataset.settings !== button.dataset.heading;
      }
      paintDraftActions();
      showNav("settings");
      openHome("settings", { heading: button.dataset.heading });
    });
  }
}

function tableEntry(id) {
  const entry = ui.tables && ui.tables[id];
  return entry && typeof entry === "object" ? entry : {};
}

function writeTableEntry(id, patch) {
  ui.tables = { ...(ui.tables || {}), [id]: { ...tableEntry(id), ...patch } };
  persistLayout();
}

function tableStore() {
  return {
    tableHidden(id) {
      const entry = tableEntry(id);
      return Array.isArray(entry.hidden) ? entry.hidden : [];
    },
    saveTableHidden(id, hidden) {
      writeTableEntry(id, { hidden });
    },
    tableWidths(id) {
      const entry = tableEntry(id);
      return entry.widths && typeof entry.widths === "object" ? entry.widths : {};
    },
    saveTableWidths(id, widths) {
      writeTableEntry(id, { widths });
    },
    tableOrder(id) {
      const entry = tableEntry(id);
      return Array.isArray(entry.order) ? entry.order : [];
    },
    saveTableOrder(id, order) {
      writeTableEntry(id, { order });
    },
    /* Row id for a settings list. Empty when nothing is stored. */
    tableSelected(id) {
      return cleanSelected(tableEntry(id).selected);
    },
    saveTableSelected(id, selected) {
      const next = cleanSelected(selected);
      const entry = tableEntry(id);
      const had = Object.prototype.hasOwnProperty.call(entry, "selected");
      if (!had && next === "") {
        return;
      }
      if (had && cleanSelected(entry.selected) === next) {
        return;
      }
      writeTableEntry(id, { selected: next });
    },
    tableScroll(id) {
      return cleanScroll(tableEntry(id).scroll);
    },
    saveTableScroll(id, scroll) {
      const next = cleanScroll(scroll);
      if (!next) {
        return;
      }
      const prev = cleanScroll(tableEntry(id).scroll);
      if (prev && prev.top === next.top && prev.left === next.left) {
        return;
      }
      writeTableEntry(id, { scroll: next });
    },
    /* Mail keeps one folder place, not one id for every folder. */
    tablePlace(id) {
      return cleanPlace(tableEntry(id).place);
    },
    saveTablePlace(id, place) {
      const next = cleanPlace(place);
      if (!next) {
        return;
      }
      const prev = cleanPlace(tableEntry(id).place);
      if (prev && prev.mailbox === next.mailbox && prev.selected === next.selected && prev.top === next.top && prev.left === next.left) {
        return;
      }
      writeTableEntry(id, { place: next });
    },
  };
}

let iconSearch = null;

function searchIcons(body) {
  if (!iconSearch) {
    iconSearch = createIconSearch(api);
  }
  return iconSearch(body);
}

function iconPageCtx() {
  return {
    ui,
    api,
    host,
    menu: widgets && widgets.menus,
    ...tableStore(),
    saveNow() {
      dirty = true;
      return flushUiSave();
    },
    repaint() {
      applyIcons();
    },
    confirm(opts) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm(opts);
    },
    onDraftChange: paintDraftActions,
    toast(text, opts) {
      if (widgets) {
        widgets.toaster.toast(text, opts);
      }
    },
    themeHtml(entry) {
      return entry && entry.cssVar ? fileDecl(entry.cssVar) : "";
    },
    search(body) {
      return searchIcons(body);
    },
    history() {
      return historyCtl;
    },
    reload() {
      if (host && typeof host.reload === "function") {
        host.reload();
      }
    },
    onLibraries() {
      if (librariesPanel) {
        librariesPanel.paint();
      }
    },
    pickFile: pickIconFile,
    saveFile: (spec) => saveIconFile(host, api, spec),
    storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
    swatches: () => ui.colorSwatches,
    wizardZoom: () => ui.iconWizardZoom,
    onWizardZoom(next) {
      ui.iconWizardZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    },
    resultZoom: () => ui.iconResultZoom,
    onResultZoom(next) {
      ui.iconResultZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    },
    benchZoom: () => ui.iconBenchZoom,
    onBenchZoom(next) {
      ui.iconBenchZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconBenchZoom(next);
    },
    editorZoom: () => ui.iconEditorZoom,
    onEditorZoom(next) {
      ui.iconEditorZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconEditorZoom(next);
    },
    flagBox: () => ui.iconFlagBox,
    onFlagBox(next) {
      ui.iconFlagBox = next;
      dirty = true;
      scheduleUiSave();
    },
    showHelp: featureVisible("help"),
    onHelp: openFontAwesomeHelp,
    toward: () => ui.zoom.wheel === "toward",
    prompt(spec) {
      if (!widgets || !widgets.dialogs) {
        return Promise.resolve("");
      }
      return widgets.dialogs.prompt(spec);
    },
    openIconWizard: wizardForCaller,
  };
}

function ensureIconsPanel() {
  if (!mountRoot || iconsPanel || !mountRoot.querySelector("#icons-tree")) {
    return Promise.resolve();
  }
  return loadIconsPanelMod().then((mod) => {
    if (!mountRoot || iconsPanel || !mountRoot.querySelector("#icons-tree")) {
      return;
    }
    iconsPanel = mod.mountIconsPanel(mountRoot, iconPageCtx());
    scaleTables();
    paintDraftActions();
  });
}

function ensureLibrariesPanel() {
  if (!mountRoot || librariesPanel || !mountRoot.querySelector("#libraries-tree")) {
    return Promise.resolve();
  }
  return loadLibrariesMod().then((mod) => {
    if (!mountRoot || librariesPanel || !mountRoot.querySelector("#libraries-tree")) {
      return;
    }
    librariesPanel = mod.mountLibrariesPanel(mountRoot, iconPageCtx());
    scaleTables();
  });
}

function ensureAssetsPanel() {
  if (!mountRoot || assetsPanel || !mountRoot.querySelector("#assets-tree")) {
    return Promise.resolve();
  }
  return loadAssetsMod().then((mod) => {
    if (!mountRoot || assetsPanel || !mountRoot.querySelector("#assets-tree")) {
      return;
    }
    assetsPanel = mod.mountAssetsPanel(mountRoot, iconPageCtx());
    scaleTables();
  });
}

async function pickIconFile(kind) {
  const dialog = host && host.dialog;
  if (!dialog || typeof dialog.open !== "function") {
    return null;
  }
  const picked = await dialog.open({
    title: kind === "png" ? "Import PNG" : "Import SVG",
    filters: [{ name: kind === "png" ? "PNG" : "SVG", extensions: [kind] }],
  });
  if (picked == null || picked === "" || Array.isArray(picked)) {
    return null;
  }
  const path = String(picked);
  if (kind === "svg") {
    const stored = await api.asset.import({ path, kind: "svg" });
    const bytes = await readAssetBytes(api, stored.id);
    await api.asset.delete({ id: stored.id });
    return { text: new TextDecoder().decode(bytes) };
  }
  const stored = await api.asset.import({ path, kind: "png-original" });
  const bytes = await readAssetBytes(api, stored.id);
  return { bytes, id: stored.id };
}

async function wizardForCaller(parent, opts) {
  const caller = { ...(opts || {}) };
  if (typeof caller.search !== "function") {
    caller.search = searchIcons;
  }
  if (caller.resultZoom === undefined) {
    caller.resultZoom = ui.iconResultZoom;
  }
  if (typeof caller.onResultZoom !== "function") {
    caller.onResultZoom = (next) => {
      ui.iconResultZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    };
  }
  if (caller.benchZoom === undefined) {
    caller.benchZoom = ui.iconBenchZoom;
  }
  if (typeof caller.onBenchZoom !== "function") {
    caller.onBenchZoom = (next) => {
      ui.iconBenchZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconBenchZoom(next);
    };
  }
  if (caller.editorZoom === undefined) {
    caller.editorZoom = ui.iconEditorZoom;
  }
  if (typeof caller.onEditorZoom !== "function") {
    caller.onEditorZoom = (next) => {
      ui.iconEditorZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconEditorZoom(next);
    };
  }
  if (caller.flagBox === undefined) {
    caller.flagBox = ui.iconFlagBox;
  }
  if (typeof caller.onFlagBox !== "function") {
    caller.onFlagBox = (next) => {
      ui.iconFlagBox = next;
      dirty = true;
      scheduleUiSave();
    };
  }
  if (caller.showHelp === undefined) {
    caller.showHelp = featureVisible("help");
  }
  if (typeof caller.onHelp !== "function") {
    caller.onHelp = openFontAwesomeHelp;
  }
  if (caller.icons === undefined) {
    caller.icons = ui.icons;
  }
  if (caller.helpThemeHtml === undefined) {
    caller.helpThemeHtml = fileDecl("--pav-icon-help");
  }
  if (caller.history === undefined) {
    caller.history = historyCtl;
  }
  if (host && typeof host.openIconWizard === "function") {
    return host.openIconWizard(parent, caller);
  }
  const wizard = await loadWizardMod();
  return wizard.openIconWizard(parent, {
    ...caller,
    swatches: ui.colorSwatches,
    zoom: ui.iconWizardZoom,
    onZoom(next) {
      ui.iconWizardZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    },
    resultZoom: ui.iconResultZoom,
    onResultZoom(next) {
      ui.iconResultZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
    },
    benchZoom: ui.iconBenchZoom,
    onBenchZoom(next) {
      ui.iconBenchZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconBenchZoom(next);
    },
    editorZoom: ui.iconEditorZoom,
    onEditorZoom(next) {
      ui.iconEditorZoom = next;
      dirty = true;
      scheduleUiSave();
      paintZoomSliders();
      applyIconEditorZoom(next);
    },
    flagBox: ui.iconFlagBox,
    onFlagBox(next) {
      ui.iconFlagBox = next;
      dirty = true;
      scheduleUiSave();
    },
    toward: () => ui.zoom.wheel === "toward",
    icons: ui.icons,
    helpThemeHtml: fileDecl("--pav-icon-help"),
    libraries: Array.isArray(caller.libraries) && caller.libraries.length ? caller.libraries : ui.iconLibraries,
    recent: Array.isArray(caller.recent) && caller.recent.length ? caller.recent : ui.iconRecent,
    search: caller.search,
    confirm: caller.confirm || ((dialogOpts) => (widgets ? widgets.dialogs.confirm(dialogOpts) : Promise.resolve(false))),
    pickFile: caller.pickFile || pickIconFile,
    saveFile: caller.saveFile || ((spec) => saveIconFile(host, api, spec)),
    readAsset: caller.readAsset || ((id) => readAssetBytes(api, id)),
    storePng: caller.storePng || ((bytes, transform) => storeRenderedPng(api, bytes, transform)),
    storeSvg: caller.storeSvg || ((svg) => storeSvgText(api, svg)),
  });
}

function reducedMotion() {
  return Boolean(motionQuery && motionQuery.matches);
}

function syncPayload(payload) {
  if (typeof payload === "number") {
    return { count: payload > 0 ? payload : 0, ids: [], turn: null };
  }
  const count = payload && Number.isFinite(payload.count) && payload.count > 0 ? payload.count : 0;
  const ids = payload && Array.isArray(payload.ids)
    ? payload.ids.filter((id) => typeof id === "string" && id !== "")
    : [];
  const turn = payload && Number.isFinite(payload.turn) ? payload.turn : null;
  return { count, ids, turn };
}

function cancelRunningSync() {
  if (!api) {
    return;
  }
  for (const id of syncIds) {
    if (cancelSent.has(id)) {
      continue;
    }
    cancelSent.add(id);
    api.activity.cancel(id).catch((err) => {
      if (err && err.code === "not_found") {
        return;
      }
      showBanner(messageOf(err));
    });
  }
}

function toggleUpdate() {
  if (!api || !mountRoot) {
    return;
  }
  const pieOn = updatePie && updatePie.shown();
  if (syncing > 0 || pieOn) {
    stopRequested = true;
    updateStartedAt = 0;
    if (updatePie) {
      updatePie.hide();
    }
    cancelRunningSync();
    paintUpdate();
    showStatus("Update stopped");
    return;
  }
  stopRequested = false;
  cancelSent.clear();
  updateStartedAt = Date.now();
  showStatus("Update Started");
  if (updatePie) {
    updatePie.start();
  }
  api.sync.now({}).catch((err) => {
    updateStartedAt = 0;
    if (!stopRequested && updatePie) {
      updatePie.hide();
    }
    showBanner(messageOf(err));
  });
}

function paintUpdate() {
  if (!mountRoot) {
    return;
  }
  const button = mountRoot.querySelector("#update");
  if (!button) {
    return;
  }
  const n = syncing > 0 ? syncing : 0;
  const pieOn = updatePie && updatePie.shown();
  const pct = n > 0 && Number.isFinite(syncTurn) ? `${Math.round(syncTurn)}%` : "";
  const label = n === 0 ? "Update" : (pct ? `${n} syncing, ${pct}` : `${n} syncing`);
  button.setAttribute("aria-label", label);
  if (widgets) {
    const tip = pieOn || n > 0
      ? (n > 0 ? `${label}. Click again to stop.` : "Click again to stop.")
      : label;
    widgets.tooltips.bind(button, tip);
  }
  const badge = button.querySelector(".update-badge");
  if (n > 0) {
    button.classList.add("is-busy");
    button.setAttribute("aria-busy", "true");
  } else {
    button.classList.remove("is-busy");
    button.removeAttribute("aria-busy");
  }
  if (badge) {
    badge.textContent = n > 0 ? String(n) : "";
    badge.hidden = !(reducedMotion() && n > 0);
  }
}

function bindUpdate() {
  const button = mountRoot.querySelector("#update");
  const pie = button.querySelector(".update-pie");
  updatePie = pie ? createUpdatePie(pie, { reducedMotion, onChange: paintUpdate }) : null;
  button.addEventListener("click", () => {
    toggleUpdate();
  });
  const view = mountRoot.ownerDocument.defaultView;
  if (view && typeof view.matchMedia === "function") {
    motionQuery = view.matchMedia("(prefers-reduced-motion: reduce)");
    if (motionQuery && typeof motionQuery.addEventListener === "function") {
      onMotion = () => paintUpdate();
      motionQuery.addEventListener("change", onMotion);
    }
  }
  paintUpdate();
}

function bindDemo(enabled) {
  const shown = enabled === true;
  const button = mountRoot.querySelector("#demo-activity");
  if (button) {
    button.hidden = !shown;
    button.addEventListener("click", () => {
      api.debug.activityDemo({ steps: 8, ms: 400 }).catch((err) => showBanner(messageOf(err)));
    });
  }
  const opener = mountRoot.querySelector("#open-test-tab");
  if (!opener) {
    return;
  }
  opener.hidden = !shown;
  opener.addEventListener("click", () => {
    if (!tabCtl || launching) {
      return;
    }
    testSerial += 1;
    const title = `Test ${testSerial}`;
    tabCtl.openTab({
      section: "help",
      kind: "test",
      key: String(testSerial),
      title,
      icon: KIND_ICONS.file,
      context: { n: testSerial },
    });
  });
}

function alive(mine) {
  return session === mine;
}

export function stopShell() {
  if (api && typeof api.stop === "function") {
    api.stop();
  }
  if (unforward) {
    unforward();
    unforward = null;
  }
  forwarder = null;
  destroyWidgets();
  const current = session;
  session = null;
  detachScheme();
  themeChoice = "system";
  themePast = [];
  themeFuture = [];
  hostThemeSent = "";
  listEpoch += 1;
  catalog = { folder: "", chosen: "", fallback: "", missing: false, themes: [] };
  folderField = "";
  const fileTheme = document.getElementById("pav-file-theme");
  if (fileTheme) {
    fileTheme.remove();
  }
  if (current) {
    window.removeEventListener("pagehide", onPageHide);
    window.removeEventListener("beforeunload", onPageHide);
    if (current.isolationStop) {
      current.isolationStop();
    }
  }
  if (saveTimer) {
    window.clearTimeout(saveTimer);
    saveTimer = 0;
  }
  if (sessionTimer) {
    window.clearTimeout(sessionTimer);
    sessionTimer = 0;
  }
  sessionDirty = false;
  sessionSnapshot = "";
  quitNoted = false;
  restoring = false;
  launching = false;
  if (host) {
    host.onQuit = null;
  }
  if (unlistenFormats) {
    unlistenFormats();
    unlistenFormats = null;
  }
  if (formatsSettings) {
    formatsSettings.destroy();
    formatsSettings = null;
  }
  if (logView) {
    logView.destroy();
    logView = null;
  }
  if (helpView) {
    helpView.destroy();
    helpView = null;
    helpBack = createBackTracker();
  }
  helpReady = null;
  if (accountsView) {
    accountsView.destroy();
    accountsView = null;
  }
  accountsReady = null;
  if (logSettings) {
    logSettings.destroy();
    logSettings = null;
  }
  if (limitsSettings) {
    limitsSettings.destroy();
    limitsSettings = null;
  }
  if (mailSettings) {
    mailSettings.destroy();
    mailSettings = null;
  }
  if (composerSettings) {
    composerSettings.destroy();
    composerSettings = null;
    signaturesSettings = null;
  }
  if (shortcutsSettings) {
    shortcutsSettings.destroy();
    shortcutsSettings = null;
  }
  iconsPanel = null;
  librariesPanel = null;
  assetsPanel = null;
  if (mailReader) {
    mailReader.stop();
    mailReader = null;
  }
  if (msgTabs) {
    msgTabs.stopAll();
    msgTabs = null;
  }
  if (draftTabs) {
    draftTabs.stopAll();
    draftTabs = null;
  }
  stopComposeWarm();
  if (mailSearch) {
    mailSearch.stop();
    mailSearch = null;
  }
  mailTreeStrip = null;
  if (mailToolbar) {
    mailToolbar.stop();
    mailToolbar = null;
  }
  if (mailList) {
    mailList.stop();
    mailList = null;
  }
  mailActions = null;
  if (mailNav) {
    mailNav.stop();
    mailNav = null;
    mailTree = null;
  } else if (mailTree) {
    mailTree.destroy();
    mailTree = null;
  }
  if (contactsView) {
    contactsView.stop();
    contactsView = null;
  }
  if (activityChrome) {
    activityChrome.destroy();
    activityChrome = null;
  }
  if (activityView) {
    activityView.destroy();
    activityView = null;
  }
  if (watchdogView) {
    watchdogView.destroy();
    watchdogView = null;
  }
  stopWatchdogBeat();
  unbindTableTrace();
  if (motionQuery && onMotion && typeof motionQuery.removeEventListener === "function") {
    motionQuery.removeEventListener("change", onMotion);
  }
  motionQuery = null;
  onMotion = null;
  syncing = 0;
  syncTurn = null;
  syncIds = [];
  stopRequested = false;
  updateStartedAt = 0;
  cancelSent.clear();
  if (updatePie) {
    updatePie.destroy();
    updatePie = null;
  }
  if (mountRoot && onZoomWheel) {
    mountRoot.removeEventListener("wheel", onZoomWheel, true);
  }
  onZoomWheel = null;
  if (mountRoot && onHelpJump) {
    mountRoot.removeEventListener("click", onHelpJump);
  }
  wheelRemainder = 0;
  clearStatusTimer();
  if (mountRoot) {
    const statusNode = mountRoot.querySelector("#tabs-message");
    if (statusNode) {
      statusNode.classList.remove("is-shown");
      statusNode.hidden = true;
      statusNode.textContent = "";
    }
  }
  setStatusPoster(null);
  if (featureEditor) {
    featureEditor.destroy();
    featureEditor = null;
  }
  if (railDrag) {
    railDrag.destroy();
    railDrag = null;
  }
  if (navRail) {
    navRail.destroy();
    navRail = null;
  }
  clearChords();
  if (keys) {
    keys.destroy();
    keys = null;
  }
  if (tabCtl) {
    tabCtl.destroy();
    tabCtl = null;
  }
  testSerial = 0;
  navSection = "mail";
  canSave = false;
  dirty = false;
  saveChain = Promise.resolve();
  if (scrollbars) {
    scrollbars.disconnect();
    scrollbars = null;
  }
  mountRoot = null;
  api = null;
  host = null;
  ui = clampUi({});
  historyCtl = null;
  iconPaintStamp = 0;
  lastIconPaintSig = "";
  themeListKey = "";
  lastThemeBodyKey = "";
}

export async function startShell(surface, nextApi, nextHost, result) {
  stopShell();
  const mine = { isolationStop: null };
  session = mine;
  mountRoot = surface;
  setStatusPoster(showStatus);
  onZoomWheel = onWheelZoom;
  mountRoot.addEventListener("wheel", onZoomWheel, { capture: true, passive: false });
  mountRoot.addEventListener("pav-zoom-wheel", onMailZoomWheel);
  scrollbars = installScrollbars(mountRoot);
  api = nextApi;
  if (api.log && typeof api.log.live === "function") {
    void api.log.live({ on: false }).catch(() => {});
  }
  host = nextHost || {};
  host.onQuit = () => {
    quitNoted = true;
    return finishSession("clean");
  };
  widgets = {
    menus: createMenu(mountRoot),
    tooltips: createTooltip(mountRoot),
    toaster: createToaster(mountRoot),
    dialogs: createDialogs(mountRoot),
  };
  tabCtl = createTabs(mountRoot.querySelector("#tablist"), {
    workspace: mountRoot.querySelector(".workspace"),
    sections,
    homeIcon: homeIconNode,
    iconLabel: homeIconLabel,
    offer(section) {
      return featureVisible(section);
    },
    onReveal(section) {
      if (!featureVisible(section)) {
        return;
      }
      showNav(section);
      openHome(section);
    },
    menu: widgets.menus,
    strip: mountRoot.querySelector(".tabs-main"),
    confirm(entry) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm({
        title: `Close ${entry.title}?`,
        text: "This tab has unsaved work.",
        okLabel: "Close",
        danger: true,
      });
    },
    maxTabs() {
      return clampMaxTabs(ui.session && ui.session.maxTabs);
    },
  });
  keys = createKeys(mountRoot);
  bindTabKeys();
  tabCtl.register("test", {
    create(el, ctx) {
      const note = document.createElement("p");
      note.className = "empty";
      note.textContent = `${ctx.title}.`;
      el.append(note);
    },
  });
  tabCtl.subscribe((change) => {
    syncLog();
    if (change.type === "limit" && widgets) {
      widgets.toaster.toast(`Max tabs is ${change.max}.`);
    }
    if (change.type === "close" && change.id === "mail:home" && mailReader) {
      void mailReader.open("");
    }
    if (change.type === "activate" || change.type === "open" || change.type === "context") {
      const active = tabCtl.list().find((item) => item.active);
      applyHomeContext(active);
      helpBack.note(active);
    }
    if (mailActions && typeof mailActions.setScope === "function") {
      const active = tabCtl.list().find((item) => item.active);
      if (active && active.kind === "msg") {
        const row = rowFromContext(active.context);
        mailActions.setScope({
          rows: row ? [row] : [],
          mailboxId: active.context && typeof active.context.mailboxId === "string" ? active.context.mailboxId : "",
        });
      } else {
        mailActions.setScope(null);
      }
    }
    if (mailReaderShowing()) {
      paintMailDetailZoom();
    }
    syncActivityLive();
    paintDraftActions();
    paintHistory();
    paintHelpBack();
    if (!restoring && change.type !== "limit") {
      noteSession();
    }
  });
  bindNavAffordances();
  window.addEventListener("pagehide", onPageHide);
  window.addEventListener("beforeunload", onPageHide);
  const banner = mountRoot.querySelector("#banner");
  if (result.state === "error") {
    banner.hidden = false;
    banner.textContent = result.error || result.state;
  } else {
    mountRoot.querySelector("#profile-name").textContent = result.profileName || "";
    try {
      waitLog("preferences", "start");
      await loadPrefs();
      waitLog("preferences", "stop (ready)");
    } catch (err) {
      waitLog("preferences", "stop (failed)");
      if (!alive(mine)) {
        return;
      }
      canSave = false;
      showBanner(messageOf(err));
    }
  }
  if (!alive(mine)) {
    return;
  }
  if (unlistenFormats) {
    unlistenFormats();
    unlistenFormats = null;
  }
  let timeZone = applyFormatPrefs(null);
  let logLevel = "info";
  if (banner.hidden) {
    try {
      waitLog("profile prefs", "start");
      const prefs = await api.prefs.get();
      if (!alive(mine)) {
        waitLog("profile prefs", "stop (stopped)");
        return;
      }
      timeZone = applyFormatPrefs(prefs);
      if (typeof prefs.logLevel === "string" && prefs.logLevel !== "") {
        logLevel = prefs.logLevel;
      }
      themeChoice = ui.themeChoice || normalizeTheme(prefs.theme);
      await refreshThemes(mine);
      waitLog("profile prefs", "stop (ready)");
    } catch (err) {
      waitLog("profile prefs", "stop (failed)");
      if (!alive(mine)) {
        return;
      }
      showBanner(messageOf(err));
    }
  }
  if (!alive(mine)) {
    return;
  }
  activityLogLevel = logLevel;
  ensureActivityView();
  ensureLogView();
  ensureWatchdogView();
  activityChrome = createActivityChrome(mountRoot, {
    view: ui.activity.view,
    logText: ui.log && typeof ui.log.text === "string" ? ui.log.text : "",
    activityView: () => activityView,
    logView: () => logView,
    watchdogView: () => watchdogView,
    tooltips: widgets && widgets.tooltips,
    historyOf(key) {
      return ui[key];
    },
    savedOf(key) {
      return ui[key];
    },
    onHistory(key, rows) {
      ui[key] = rows;
      persistLayout();
    },
    onSaved(key, rows) {
      ui[key] = rows;
      persistLayout();
    },
    prompt(spec) {
      if (!widgets || !widgets.dialogs) {
        return Promise.resolve("");
      }
      return widgets.dialogs.prompt(spec);
    },
  });
  bindTableTrace(api);
  startWatchdogBeat(api);
  paintActivity();
  for (const button of mountRoot.querySelectorAll("[data-activity-view]")) {
    button.addEventListener("click", () => {
      setActivityView(button.dataset.activityView);
    });
  }
  fillCalendar(new Date());
  for (const button of mountRoot.querySelectorAll(".nav-buttons [data-section]")) {
    button.addEventListener("click", () => {
      if (!featureVisible(button.dataset.section)) {
        return;
      }
      showNav(button.dataset.section);
      openHome(button.dataset.section);
    });
  }
  if (!featureEditor) {
    paintFeatures();
  }
  bindNavRail();
  bindNavResize();
  bindSplit("mail");
  bindSplit("contacts");
  bindSplit("files");
  bindSplit("help");
  bindSplit("accounts");
  bindSplit("iconPane");
  bindSplit("libraryPane");
  bindSplit("assetPane");
  bindSplit("signaturePane");
  bindSettings();
  bindUpdate();
  bindDemo(result.debug === true);
  mine.isolationStop = installIsolationTest({
    api,
    root: mountRoot,
    enabled: result.debug === true || result.selftest === true,
    openMail() {
      showNav("mail");
      openHome("mail");
    },
    confirm(spec) {
      if (!widgets) {
        return Promise.resolve(false);
      }
      return widgets.dialogs.confirm(spec);
    },
  });

  const mailNavEl = mountRoot.querySelector('[data-nav="mail"]');
  if (mailNavEl) {
    const mailTreeContainer = mailNavEl.querySelector("#mail-tree");
    if (mailTreeContainer) {
      /* defer: the tree starts after openInitialTabs, and only when this
         pane is showing. Contacts-only startup skips mailbox.list. */
      mailNav = createMailNav(api, mailTreeContainer, {
        id: "mail",
        label: "Mail",
        defer: true,
        state: ui.trees && ui.trees.mail,
        regions: ["leading", "label", "status", "count", "hover"],
        onPersist(treeId, patch) {
          ui.trees = ui.trees || {};
          ui.trees[treeId] = { ...ui.trees[treeId], ...patch };
          if (treeId === "mail" && mailTree) {
            ui.trees[treeId].showFavorites = mailTree.viewState.showFavorites;
            ui.trees[treeId].showHeart = mailTree.viewState.showHeart;
            ui.trees[treeId].hideInfrequent = mailTree.viewState.hideInfrequent;
          }
          persistLayout();
        },
      });
      mailTree = mailNav.tree;
    }
  }
  async function setMailboxMark(data, name, on) {
    if (!data || typeof data.id !== "string" || !mailTree) {
      return;
    }
    const node = mailTree.getNode(data.id);
    const next = on ? [...new Set([...marksOf(node || data), name])] : marksOf(node || data).filter((item) => item !== name);
    function paintMarks(marks) {
      for (const item of mailTree.model.toArray()) {
        if (item && (item.id === data.id || item.sourceId === data.id)) {
          mailTree.patchNode(item.id, { marks });
        }
      }
    }
    if (node) {
      paintMarks(next);
    }
    const kind = data.kind === "account" || (node && node.kind === "account") ? "account" : "mailbox";
    if (api.mark && typeof api.mark.set === "function") {
      try {
        const reply = await api.mark.set({ kind, id: data.id, mark: name, on });
        if (reply && Array.isArray(reply.marks) && node) {
          paintMarks(marksOf(reply));
        }
      } catch {
        if (node) {
          paintMarks(toggleMark(next, name));
        }
      }
    }
    mailTree.render();
  }

  function bindMailTree() {
    if (!mailTree || !mountRoot) {
      return;
    }
    const treeEl = mailTree.container;
    if (keys) {
      treeEl.addEventListener("focusin", () => {
        keys.setScope("tree");
      });
      treeEl.addEventListener("focusout", (event) => {
        const next = event.relatedTarget;
        if (!(next instanceof Node) || !treeEl.contains(next)) {
          keys.setScope("workspace");
        }
      });
    }
    treeEl.addEventListener("click", (event) => {
      const button = event.target instanceof Element ? event.target.closest('[role="treeitem"]') : null;
      if (!button || !treeEl.contains(button)) {
        return;
      }
      const nodeId = button.dataset.nodeId;
      if (!nodeId) {
        return;
      }
      if (event.detail > 1) {
        mailTree.select(nodeId);
        return;
      }
      if (event.target.closest("[data-region='trailing']")) {
        if (mailTree.isExpanded(nodeId)) {
          mailTree.collapseBranch(nodeId);
        } else {
          mailTree.expand(nodeId);
        }
        return;
      }
      /* The arrow opens the branch. It has pointer-events: none so a drag
         cannot grab the icon, and the hit is the row underneath. */
      const disclosure = button.querySelector(".tree-row-disclosure");
      if (disclosure) {
        const box = disclosure.getBoundingClientRect();
        const onArrow = event.clientX >= box.left && event.clientX <= box.right
          && event.clientY >= box.top && event.clientY <= box.bottom;
        if (onArrow) {
          if (mailTree.isExpanded(nodeId)) {
            mailTree.collapse(nodeId);
          } else {
            mailTree.expand(nodeId);
          }
          return;
        }
      }
      const node = mailTree.getNode(nodeId);
      mailTree.select(nodeId);
      if (node && node.kind === "account") {
        if (mailTree.isExpanded(nodeId)) {
          mailTree.collapse(nodeId);
        } else {
          mailTree.expand(nodeId);
        }
        showNav("mail");
        openHome("mail");
        return;
      }
      showNav("mail");
      const openId = mailOpenId(node);
      openHome("mail", { mailboxId: openId !== "" ? openId : nodeId });
    });

    function rememberHiddenRoots() {
      ui.trees = ui.trees || {};
      ui.trees.mail = { ...(ui.trees.mail || {}), hiddenRoots: [...mailTree.viewState.hiddenRoots] };
      persistLayout();
    }

    function mailTreeMenu(nodeId) {
      const node = mailTree.getNode(nodeId);
      if (!node) {
        return [];
      }
      const items = [
        {
          label: "Collapse this branch",
          onSelect() {
            mailTree.collapseBranch(nodeId);
          },
        },
      ];
      if (node.kind === "account") {
        items.unshift(
          { label: "Account settings", onSelect() { openHome("settings", { heading: "accounts" }); } },
          {
            label: "Hide account",
            onSelect() {
              mailTree.viewState.hideRoot(nodeId);
              mailTree.render();
              rememberHiddenRoots();
            },
          },
        );
      }
      if (node.kind === "mailbox" || node.kind === "folder" || node.kind === "smart") {
        const isFav = mailTree.viewState.isFavorite(nodeId);
        items.push({
          label: isFav ? "Unmark favorite" : "Mark favorite",
          onSelect() {
            mailTree.viewState.toggleFavorite(nodeId);
            mailTree.patchNode(nodeId, { favorite: !isFav });
          },
        });
        const isInfreq = mailTree.viewState.isInfrequent(nodeId);
        items.push({
          label: isInfreq ? "Mark frequent" : "Mark infrequent (hide)",
          onSelect() {
            mailTree.viewState.toggleInfrequent(nodeId);
            mailTree.viewState.hideRoot(nodeId);
            mailTree.render();
            rememberHiddenRoots();
          },
        });
      }
      items.push({ label: "Properties", onSelect() {} });
      return items;
    }

    if (mailTree) {
      mailTree.setRowMenu((nodeId) => mailTreeMenu(nodeId));
    }

    const newSmart = mountRoot.querySelector("#mail-nav-new-smart");
    const newFolderBtn = mountRoot.querySelector("#mail-nav-new-folder");
    const newSearch = mountRoot.querySelector("#mail-nav-new-search");
    const composeBtn = mountRoot.querySelector("#mail-nav-compose");
    if (newSmart) {
      newSmart.addEventListener("click", () => {
        if (mailActions && typeof mailActions.newSmartFolder === "function") {
          void mailActions.newSmartFolder();
        }
      });
    }
    if (newFolderBtn) {
      newFolderBtn.addEventListener("click", () => {
        if (mailActions && typeof mailActions.newFolderFromHeader === "function") {
          void mailActions.newFolderFromHeader();
        }
      });
    }
    if (newSearch) {
      newSearch.addEventListener("click", () => {
        if (mailActions && typeof mailActions.newSearchFolder === "function") {
          void mailActions.newSearchFolder();
        }
      });
    }
    if (composeBtn) {
      composeBtn.addEventListener("click", () => {
        void composeNew();
      });
    }

    const treeChevron = mountRoot.querySelector("#mail-tree-filter-toggle");
    const treePanel = mountRoot.querySelector("#mail-tree-filter-panel");
    if (treeChevron && treePanel) {
      treeChevron.addEventListener("click", () => {
        const open = treeChevron.getAttribute("aria-pressed") !== "true";
        treeChevron.setAttribute("aria-pressed", open ? "true" : "false");
        treePanel.setAttribute("aria-hidden", open ? "false" : "true");
      });
      mailTreeStrip = createFilterStrip(treePanel, {
        tooltips: widgets && widgets.tooltips,
        tipSide: "right",
        savedSearches: () => ui.savedSearches,
        onSaved(item) {
          if (mailSearch && typeof mailSearch.runSaved === "function") {
            void mailSearch.runSaved(item);
          }
        },
        onChange(pressed) {
          if (mailTree && typeof mailTree.setMarkFilter === "function") {
            mailTree.setMarkFilter(pressed);
          }
        },
        onExpand() {
          if (mailTree && typeof mailTree.expandAll === "function") {
            mailTree.expandAll();
          }
        },
        onCollapse() {
          if (mailTree && typeof mailTree.collapseAllReset === "function") {
            mailTree.collapseAllReset();
          }
        },
        onAll() {
          if (mailSearch && typeof mailSearch.clear === "function") {
            void mailSearch.clear();
          }
        },
      });
    }
    mailActions = createMailActions({
      api,
      dialogs: () => (widgets && widgets.dialogs) || null,
      history: () => historyCtl,
      list: () => mailList,
      tree: () => mailTree,
      root: mountRoot,
      mailboxOf(id) {
        if (!mailTree || typeof mailTree.getNode !== "function") {
          return { role: "", swatch: "" };
        }
        const node = mailTree.getNode(id);
        return { role: node && typeof node.role === "string" ? node.role : "", swatch: "" };
      },
      onError: showBanner,
      openIconWizard: wizardForCaller,
      iconLibraries: () => ui.iconLibraries,
      iconRecent: () => ui.iconRecent,
      swatches: () => ui.colorSwatches,
      iconConfirm(opts) {
        if (!widgets) {
          return Promise.resolve(false);
        }
        return widgets.dialogs.confirm(opts);
      },
      pickFile: pickIconFile,
      storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
      storeSvg: (svg) => storeSvgText(api, svg),
    });
    if (historyCtl) {
      historyCtl.register("mail", mailActions.historyHandler());
    }
    if (mailTree && mailTree.container) {
      bindRowMenu(mailTree.container, {
        rowData(row) {
          const node = mailTree.getNode(row.dataset.nodeId || "");
          if (!node) {
            return null;
          }
          if (typeof node.sourceId === "string" && node.sourceId !== "") {
            const source = mailTree.getNode(node.sourceId);
            if (source) {
              return { id: source.id, kind: source.kind, marks: marksOf(source) };
            }
          }
          return { id: node.id, kind: node.kind, marks: marksOf(node) };
        },
        onSelect(row) {
          const nodeId = row.dataset.nodeId || "";
          if (nodeId) {
            mailTree.select(nodeId);
          }
        },
        selectedRow() {
          const id = mailTree.viewState.selected;
          return id ? mailTree.getRow(id) : null;
        },
        onMark(data, name, on) {
          void setMailboxMark(data, name, on);
        },
        actions(data) {
          return mailActions ? mailActions.treeMenu(data) : undefined;
        },
      });
    }

    if (keys) {
      keys.register({
        id: "tree.expand",
        scope: "tree",
        chords: [["+"], ["ArrowRight"]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (nodeId) {
            mailTree.expand(nodeId);
          }
        },
      });
      keys.register({
        id: "tree.collapse",
        scope: "tree",
        chords: [["-"], ["ArrowLeft"]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (nodeId) {
            if (mailTree.isExpanded(nodeId)) {
              mailTree.collapse(nodeId);
            } else {
              const parent = mailTree.getNode(nodeId)?.parentId;
              if (parent) {
                mailTree.collapseBranch(parent);
                const parentButton = treeEl.querySelector(`[data-node-id="${parent}"]`);
                if (parentButton) {
                  parentButton.focus();
                }
              }
            }
          }
        },
      });
      keys.register({
        id: "tree.toggle",
        scope: "tree",
        chords: [["Enter"], [" "]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (nodeId) {
            const isOpen = mailTree.isExpanded(nodeId);
            if (isOpen) {
              mailTree.collapse(nodeId);
            } else {
              mailTree.expand(nodeId);
            }
          }
        },
      });
      keys.register({
        id: "tree.expandSiblings",
        scope: "tree",
        chords: [["*"]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (!nodeId) {
            return;
          }
          const node = mailTree.getNode(nodeId);
          if (!node || !node.parentId) {
            return;
          }
          for (const child of mailTree.model.children(node.parentId)) {
            mailTree.expand(child.id);
          }
        },
      });
      keys.register({
        id: "tree.selectParent",
        scope: "tree",
        chords: [["ArrowUp"]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (nodeId) {
            const node = mailTree.getNode(nodeId);
            if (node && node.parentId && !mailTree.getNode(node.parentId)?.parentId) {
              mailTree.select(node.parentId);
              const btn = treeEl.querySelector(`[data-node-id="${node.parentId}"]`);
              if (btn) {
                btn.focus();
              }
            } else if (node && node.parentId) {
              mailTree.select(node.parentId);
              const btn = treeEl.querySelector(`[data-node-id="${node.parentId}"]`);
              if (btn) {
                btn.focus();
              }
            }
          }
        },
      });
      keys.register({
        id: "tree.selectChild",
        scope: "tree",
        chords: [["ArrowDown"]],
        run() {
          const nodeId = treeEl.querySelector('[role="treeitem"][aria-current="true"]')?.dataset.nodeId;
          if (nodeId) {
            const node = mailTree.getNode(nodeId);
            if (node && node.hasChildren && mailTree.isExpanded(nodeId)) {
              const firstChild = mailTree.model.children(nodeId)[0];
              if (firstChild) {
                mailTree.select(firstChild.id);
                const btn = treeEl.querySelector(`[data-node-id="${firstChild.id}"]`);
                if (btn) {
                  btn.focus();
                }
              }
            }
          }
        },
      });
    }
  }

  forwarder = createForwarder(log);
  unforward = forwardEvents(mountRoot, forwarder);
  bindMailTree();
  paintHelpMarks();
  paintHelpBack();
  mountRoot.addEventListener("click", onHelpJump);
  for (const action of ["save", "cancel"]) {
    mountRoot.querySelector(`#draft-${action}`).addEventListener("click", () => {
      const editor = activeEditor();
      if (editor?.draftState()[action]) void editor[action]();
    });
  }
  if (unlistenFormats) {
    unlistenFormats();
  }
  unlistenFormats = subscribeFormats(repaintFormatSurfaces);
  const mailDetail = mountRoot.querySelector("#panel-mail .pane-detail");
  if (mailDetail) {
    mailReader = createMailReader(mailDetail, {
      api,
      hostServices: host,
      footer: mountRoot.querySelector("#mail-detail-footer"),
      menu: widgets && widgets.menus,
      confirm(spec) {
        if (!widgets || !widgets.dialogs) {
          return Promise.resolve(false);
        }
        return widgets.dialogs.confirm(spec);
      },
      onTab() {
        paintZoomSliders();
        paintMailDetailZoom();
      },
      onOwnTab() {
        openHomeMessageTab();
      },
      onActions(button) {
        if (mailList && typeof mailList.openActions === "function") {
          mailList.openActions(button);
        }
      },
      threaded() {
        return mailList && typeof mailList.threaded === "function" ? mailList.threaded() : false;
      },
      mailboxId() {
        return mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : "";
      },
      onOpenContact(id) {
        showNav("contacts");
        openHome("contacts");
        if (contactsView && typeof contactsView.openContact === "function") {
          void contactsView.openContact(id);
        }
      },
      onThreadPick(wire, stored, row) {
        if (mailList && typeof mailList.hasId === "function" && mailList.hasId(stored)) {
          mailList.selectId(stored);
          return;
        }
        if (mailList && typeof mailList.holdUnread === "function") {
          mailList.holdUnread();
        }
        if (mailReader) {
          void mailReader.open(wire);
        }
        if (mailList && typeof mailList.armRow === "function") {
          mailList.armRow(row);
        }
      },
      ...tableStore(),
    });
    /* Prefs applied zoom before this body existed. Paint it now. */
    applyZoomKey("navButtons");
    applyZoomKey("mailDetail");
    bindOneZoom(mailDetail.querySelector(".mail-reader-zoom"));
    paintZoomSliders();
    applyIcons();
    for (const icon of mailDetail.querySelectorAll(".mail-reader .icon")) {
      icon.draggable = false;
      icon.setAttribute("draggable", "false");
    }
  }
  const mailListEl = mountRoot.querySelector("#mail-list");
  const mailBar = mountRoot.querySelector("#mail-workspace-toolbar");
  const mailFilter = mountRoot.querySelector("#mail-filter-panel");
  if (mailBar) {
    mailToolbar = createMailToolbar(mailBar, mailFilter, {
      menu: widgets && widgets.menus,
      tooltips: widgets && widgets.tooltips,
      onFilter(pressed) {
        if (mailList && typeof mailList.setMarkFilter === "function") {
          mailList.setMarkFilter(pressed);
        }
      },
      onAll() {
        if (mailSearch && typeof mailSearch.clear === "function") {
          void mailSearch.clear();
        }
      },
      onMode(mode) {
        const next = mode === true ? "threaded" : mode === false ? "unthreaded" : mode;
        if (mailList && typeof mailList.setListMode === "function") {
          void mailList.setListMode(next);
        }
        if (mailReader && typeof mailReader.setThreaded === "function") {
          mailReader.setThreaded(next === "threaded");
        }
      },
      onExpand() {
        if (mailList && typeof mailList.expandGroups === "function") {
          mailList.expandGroups();
        }
      },
      onCollapse() {
        if (mailList && typeof mailList.collapseGroups === "function") {
          mailList.collapseGroups();
        }
      },
      onCompose(mode) {
        if (mode === "new") {
          void composeNew();
          return;
        }
        const current = mailReader && typeof mailReader.current === "function" ? mailReader.current() : null;
        if (current && typeof current.messageId === "string") {
          void composeFromMessage(mode, current.messageId);
        }
      },
    });
    paintHelpMarks();
    placeRailButtons();
  }
  if (mailListEl) {
    mailSearch = createMailSearch(api, mailListEl, {
      toolbar: mailToolbar ? mailToolbar.searchHost : null,
      menu: widgets && widgets.menus,
      tooltips: widgets && widgets.tooltips,
      history: ui.searchHistory,
      saved: ui.savedSearches,
      onSaved(rows) {
        ui.savedSearches = rows;
        if (mailTreeStrip && typeof mailTreeStrip.setSaved === "function") {
          mailTreeStrip.setSaved(rows);
        }
      },
      openIconWizard: wizardForCaller,
      iconLibraries: () => ui.iconLibraries,
      iconRecent: () => ui.iconRecent,
      swatches: () => ui.colorSwatches,
      iconConfirm(opts) {
        if (!widgets) {
          return Promise.resolve(false);
        }
        return widgets.dialogs.confirm(opts);
      },
      iconSearch: (body) => searchIcons(body),
      pickFile: pickIconFile,
      storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
      storeSvg: (svg) => storeSvgText(api, svg),
      searchOptions: ui.searchOptions,
      uiBlob: () => ui,
      currentMailbox: () => (mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : ""),
      showLocal(query, flags) {
        return mailList ? mailList.showSearch(query, undefined, flags) : Promise.resolve();
      },
      showServer(query, data) {
        return mailList ? mailList.showSearch(query, data) : Promise.resolve();
      },
      onLeave(mailboxId) {
        paintMailPath(mailboxId);
        return mailList ? mailList.open(mailboxId) : Promise.resolve();
      },
      onPersist(patch) {
        ui.searchHistory = patch.searchHistory;
        ui.savedSearches = patch.savedSearches;
        ui.searchOptions = patch.searchOptions;
        persistLayout();
      },
      prompt(spec) {
        if (!widgets || !widgets.dialogs) {
          return Promise.resolve("");
        }
        return widgets.dialogs.prompt(spec);
      },
      onError(text) {
        showBanner(text);
      },
    });
    if (!mailActions) {
      mailActions = createMailActions({
        api,
        dialogs: () => (widgets && widgets.dialogs) || null,
        history: () => historyCtl,
        list: () => mailList,
        tree: () => mailTree,
        root: mountRoot,
        onError: showBanner,
        openIconWizard: wizardForCaller,
        iconLibraries: () => ui.iconLibraries,
        iconRecent: () => ui.iconRecent,
        swatches: () => ui.colorSwatches,
        iconConfirm(opts) {
          if (!widgets) {
            return Promise.resolve(false);
          }
          return widgets.dialogs.confirm(opts);
        },
        pickFile: pickIconFile,
        storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
        storeSvg: (svg) => storeSvgText(api, svg),
      });
      if (historyCtl) {
        historyCtl.register("mail", mailActions.historyHandler());
      }
    }
    mailList = createMailList(api, mailSearch.listPane, {
      keys,
      footer: mountRoot.querySelector("#mail-list-footer"),
      host,
      menu: widgets.menus,
      onError: showBanner,
      actions: mailActions,
      mailMenu() {
        return mailActions ? mailActions.mailMenu() : undefined;
      },
      onSearchChange() {
        return mailSearch?.reload();
      },
      threadedMap() {
        return ui.mail && ui.mail.threaded ? ui.mail.threaded : {};
      },
      saveListMode(key, mode) {
        if (!ui.mail) {
          ui.mail = { threaded: {} };
        }
        if (!ui.mail.threaded || typeof ui.mail.threaded !== "object") {
          ui.mail.threaded = {};
        }
        if (mode === "threaded" || mode === "date" || mode === "domain") {
          ui.mail.threaded[key] = mode;
        } else {
          delete ui.mail.threaded[key];
        }
        scheduleUiSave();
      },
      onView() {
        paintThreadedMode();
      },
      onSelect(id) {
        if (mailReader) {
          return Promise.resolve(mailReader.open(id)).then(() => {
            paintMailCompose();
          });
        }
        paintMailCompose();
        return undefined;
      },
      onDraft(row) {
        if (row && row.draft === true) {
          const ctx = contextFromRow(row, mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : "");
          if (ctx && ctx.messageId) {
            void openDraftFromMessage(ctx.messageId);
          }
        }
      },
      onOpenTab(row) {
        if (row && row.draft === true) {
          const ctx = contextFromRow(row, mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : "");
          if (ctx && ctx.messageId) {
            void openDraftFromMessage(ctx.messageId);
          }
          return;
        }
        openMailMessageTab(contextFromRow(row, mailList && typeof mailList.mailboxId === "function" ? mailList.mailboxId() : ""));
      },
      ...tableStore(),
      iconLabels() {
        return ui.iconLabels;
      },
      mailboxOf(id) {
        if (!mailTree || typeof mailTree.getNode !== "function") {
          return { role: "", swatch: "" };
        }
        let node = mailTree.getNode(id);
        const role = node && typeof node.role === "string" ? node.role : "";
        let swatch = "";
        for (let guard = 0; node && guard < 64; guard += 1) {
          if (node.kind === "account" && typeof node.swatch === "string") {
            swatch = node.swatch;
            break;
          }
          const parentId = node.parentId;
          node = typeof parentId === "string" && parentId !== "" ? mailTree.getNode(parentId) : null;
        }
        return { role, swatch };
      },
    });
    scaleMailList();
    applyIcons();
    applyZoomKey("navButtons");
  }
  if (!contactsView && mountRoot.querySelector("#panel-contacts")) {
    contactsView = createContactsView(api, mountRoot, {
      dialogs: widgets && widgets.dialogs,
      tooltips: widgets && widgets.tooltips,
      menu: widgets && widgets.menus,
      history: ui.contactsSearchHistory,
      saved: ui.contactsSavedSearches,
      treeState: ui.trees && ui.trees.contacts,
      domainMap() {
        return ui.contacts && ui.contacts.domain ? ui.contacts.domain : {};
      },
      saveDomain(key, on) {
        if (!ui.contacts) {
          ui.contacts = { domain: {} };
        }
        if (!ui.contacts.domain || typeof ui.contacts.domain !== "object") {
          ui.contacts.domain = {};
        }
        if (on === true) {
          ui.contacts.domain[key] = true;
        } else {
          delete ui.contacts.domain[key];
        }
        scheduleUiSave();
      },
      onHistory(rows) {
        ui.contactsSearchHistory = rows;
        scheduleUiSave();
      },
      onSaved(rows) {
        ui.contactsSavedSearches = rows;
        scheduleUiSave();
      },
      onPersist(treeId, patch) {
        ui.trees = ui.trees || {};
        ui.trees[treeId] = { ...(ui.trees[treeId] || {}), ...patch };
        scheduleUiSave();
      },
      onError: showBanner,
      onRevealHome() {
        showNav("contacts");
        openHome("contacts");
      },
      onCompose: composeContact,
      openIconWizard: wizardForCaller,
      iconLibraries: () => ui.iconLibraries,
      iconRecent: () => ui.iconRecent,
      swatches: () => ui.colorSwatches,
      iconConfirm(opts) {
        if (!widgets) {
          return Promise.resolve(false);
        }
        return widgets.dialogs.confirm(opts);
      },
      pickFile: pickIconFile,
      onDraftChange: paintDraftActions,
      history() {
        return historyCtl;
      },
      storePng: (bytes, transform) => storeRenderedPng(api, bytes, transform),
      storeSvg: (svg) => storeSvgText(api, svg),
      ...tableStore(),
    });
    scaleContactsList();
  }
  if (keys && mailListEl) {
    keys.register({
      id: "mail.search",
      scope: "workspace",
      chords: [["/"]],
      run() {
        if (navSection !== "mail" || !mailSearch) {
          return;
        }
        mailSearch.focus();
      },
    });
    keys.register({
      id: "search.focus",
      scope: "workspace",
      chords: [["Ctrl+K"]],
      run() {
        if (navSection === "mail" && mailSearch) {
          mailSearch.focus();
          return;
        }
        if (navSection === "help") {
          const field = mountRoot && mountRoot.querySelector("#help-search");
          if (field) {
            field.focus();
            field.select();
          }
        }
      },
    });
  }
  if (!msgTabs) {
    msgTabs = createMsgTabs({
      api,
      hostServices: host,
      menu: widgets && widgets.menus,
      confirm(spec) {
        if (!widgets || !widgets.dialogs) {
          return Promise.resolve(false);
        }
        return widgets.dialogs.confirm(spec);
      },
      onTab() {
        paintZoomSliders();
        paintMailDetailZoom();
      },
      onCompose(mode, messageId) {
        if (mode === "new") {
          void composeNew();
          return;
        }
        void composeFromMessage(mode, messageId);
      },
      mailMenu() {
        return mailActions ? mailActions.mailMenu() : undefined;
      },
      setScope(scope) {
        if (mailActions && typeof mailActions.setScope === "function") {
          mailActions.setScope(scope);
        }
      },
      markRead(row) {
        return mailActions && typeof mailActions.markRead === "function" ? mailActions.markRead(row) : undefined;
      },
      async onMark(row, name, on) {
        if (!row || !api.mark || typeof api.mark.set !== "function") {
          return;
        }
        try {
          const reply = await api.mark.set({
            kind: "message",
            id: row.id,
            raId: typeof row.raId === "string" ? row.raId : "",
            mark: name,
            on,
          });
          if (reply && Array.isArray(reply.marks)) {
            row.marks = reply.marks;
          }
        } catch (err) {
          showBanner(err instanceof Error && err.message ? err.message : "Could not set that mark");
        }
      },
      afterCreate(pane) {
        applyZoomKey("navButtons");
        applyZoomKey("mailDetail");
        bindOneZoom(pane.querySelector(".mail-reader-zoom"));
        paintZoomSliders();
        applyIcons();
        for (const icon of pane.querySelectorAll(".mail-reader .icon")) {
          icon.draggable = false;
          icon.setAttribute("draggable", "false");
        }
      },
      onShow() {
        paintMailDetailZoom();
      },
    });
    tabCtl.register("msg", msgTabs.view);
  }
  if (!draftTabs) {
    draftTabs = createDraftTabs({
      api,
      host,
      dialogs: widgets && widgets.dialogs,
      swatches: () => ui.colorSwatches,
      onPaint(el) {
        paintDraftChrome(el);
      },
      onHistory() {
        paintHistory();
      },
      onZoom(delta, bar) {
        stepZoom(bar ? "navButtons" : "composeBody", -delta);
      },
      onError(text) {
        showBanner(text);
      },
      onTitle(tabId, subject) {
        if (tabCtl && typeof tabCtl.setTitle === "function") {
          tabCtl.setTitle(tabId, draftTitle(subject));
        }
      },
      async onDiscard(reply) {
        if (!historyCtl || !reply || !Number.isInteger(reply.opId)) {
          return;
        }
        await historyCtl.push({
          kind: "mail",
          label: "Discard draft",
          iconKey: "nav.mail",
          target: "Mail",
          bytes: new TextEncoder().encode(JSON.stringify({ opIds: [reply.opId], command: "draft.discard", args: {}, label: "Discard draft" })),
        });
      },
      onCloseTab(tabId) {
        if (tabCtl) {
          void tabCtl.closeTab(tabId);
        }
      },
    });
    tabCtl.register("draft", draftTabs.view);
  }
  waitLog("initial tabs", "start");
  await openInitialTabs();
  waitLog("initial tabs", "stop (ready)");
  if (accountsView) {
    void accountsView.refresh();
  }
  const contactsPane = mountRoot && mountRoot.querySelector('[data-nav="contacts"]');
  if (contactsView && contactsPane && !contactsPane.hidden) {
    await contactsView.start();
    paintHelpMarks();
  }
  const mailPane = mountRoot && mountRoot.querySelector('[data-nav="mail"]');
  if (mailNav && mailPane && !mailPane.hidden) {
    waitLog("mail nav", "start");
    await mailNav.start();
    paintActiveMailPath();
    waitLog("mail nav", "stop (ready)");
  }
  const activityPane = mountRoot && mountRoot.querySelector('[data-nav="activity"]');
  if (activityPane && !activityPane.hidden && ui.activity.view !== "log") {
    waitLog("activity", "start");
    await kickActivity();
    waitLog("activity", "stop (ready)");
  }
  syncActivityLive();
  if (mountRoot) {
    startComposeWarm(mountRoot.ownerDocument);
  }
}
