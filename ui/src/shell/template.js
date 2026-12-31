/* Static checkbox face: a square, with a check or an x drawn on it. */
function accountToggle(id, label, attrs) {
  const extra = attrs ? ` ${attrs}` : "";
  return `<label class="accounts-check"><input id="${id}" type="checkbox" aria-label="${label}"${extra}><span class="accounts-toggle" aria-hidden="true"><i class="icon fa-regular fa-square" data-icon-key="ui.checkbox" data-icon-definition="fa-regular fa-square" draggable="false"></i><i class="icon fa-solid fa-check accounts-toggle-on" data-icon-key="ui.check" data-icon-definition="fa-solid fa-check" draggable="false"></i><i class="icon fa-solid fa-xmark accounts-toggle-off" data-icon-key="ui.cancel" data-icon-definition="fa-solid fa-xmark" draggable="false"></i></span></label>`;
}

// html-ok: static shell markup. No outside data is interpolated.
export const shellMarkup = `<div class="shell">
      <nav class="nav" id="nav" aria-label="Sections">
        <div class="nav-buttons button-bar" role="toolbar" aria-label="Sections">
          <button type="button" data-section="mail" data-rail="mail" aria-pressed="true" aria-label="Mail">
            <img class="nav-mark" alt="">
            <img class="icon" src="pav-system://mark" alt="" data-icon-key="nav.mail">
          </button>
          <button type="button" data-section="contacts" data-rail="contacts" aria-pressed="false" aria-label="Contacts">
            <i class="icon fa-solid fa-address-book" data-icon-key="nav.contacts" data-icon-definition="fa-solid fa-address-book" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="calendars" data-rail="calendars" aria-pressed="false" aria-label="Calendars">
            <i class="icon fa-solid fa-calendar-days" data-icon-key="nav.calendars" data-icon-definition="fa-solid fa-calendar-days" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="tasks" data-rail="tasks" aria-pressed="false" aria-label="Tasks" hidden>
            <i class="icon fa-solid fa-list-check" data-icon-key="nav.tasks" data-icon-definition="fa-solid fa-list-check" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="files" data-rail="files" aria-pressed="false" aria-label="Files">
            <i class="icon fa-solid fa-folder" data-icon-key="nav.files" data-icon-definition="fa-solid fa-folder" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="notes" data-rail="notes" aria-pressed="false" aria-label="Notes" hidden>
            <i class="icon fa-solid fa-note-sticky" data-icon-key="nav.notes" data-icon-definition="fa-solid fa-note-sticky" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="argent" data-rail="argent" aria-pressed="false" aria-label="Argent" hidden>
            <i class="icon fa-solid fa-coins" data-icon-key="nav.argent" data-icon-definition="fa-solid fa-coins" aria-hidden="true"></i>
          </button>
          <button type="button" class="nav-rail-toggle" hidden aria-label="Sections" aria-expanded="false" aria-haspopup="true">
            <i class="icon fa-solid fa-bars" data-icon-key="ui.menu" data-icon-definition="fa-solid fa-bars" aria-hidden="true"></i>
          </button>
          <div class="nav-rail-menu" hidden role="menu" aria-label="Sections"></div>
        </div>
        <div class="nav-body">
          <div data-nav="mail">
            <div class="button-bar pav-module-toolbar mail-nav-head" role="toolbar" aria-label="Mailboxes">
              <button type="button" id="mail-tree-filter-toggle" class="pav-filter-chevron help-filter-chevron" aria-label="Toggle filter panel" aria-pressed="false" data-pav-tip="Toggle filter panel" data-pav-tip-side="right">
                <span class="pav-filter-caret" aria-hidden="true">
                  <i class="icon fa-solid fa-chevron-right" data-icon-key="ui.disclosure" data-icon-definition="fa-solid fa-chevron-right" aria-hidden="true"></i>
                </span>
              </button>
              <div class="help-filter-separator" aria-hidden="true"></div>
              <button type="button" id="mail-nav-new-smart" aria-label="New smart folder" data-pav-tip="New smart folder">
                <i class="icon fa-solid fa-plus" data-icon-key="mail.nav.newSmart" data-icon-definition="fa-solid fa-plus" aria-hidden="true"></i>
              </button>
              <button type="button" id="mail-nav-new-folder" aria-label="New folder" data-pav-tip="New folder">
                <i class="icon fa-solid fa-folder" data-icon-key="mail.nav.newFolder" data-icon-definition="fa-solid fa-folder" aria-hidden="true"></i>
              </button>
              <button type="button" id="mail-nav-new-search" aria-label="New search smart folder" data-pav-tip="New search smart folder">
                <i class="icon fa-solid fa-magnifying-glass" data-icon-key="mail.nav.newSearch" data-icon-definition="fa-solid fa-magnifying-glass" aria-hidden="true"></i>
              </button>
              <button type="button" id="mail-nav-compose" aria-label="Compose" data-pav-tip="Compose">
                <i class="icon fa-solid fa-pen-to-square" data-icon-key="mail.nav.compose" data-icon-definition="fa-solid fa-pen-to-square" aria-hidden="true"></i>
              </button>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="mail" data-help-section="tree" aria-label="Help for Mailboxes">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="mail-nav-split">
              <div class="pav-filter-panel" id="mail-tree-filter-panel" aria-hidden="true"></div>
              <div id="mail-tree" class="tree-root"></div>
            </div>
          </div>
          <div data-nav="contacts" hidden>
            <div class="button-bar pav-module-toolbar contacts-nav-head" role="toolbar" aria-label="Contacts">
              <button type="button" id="contacts-tree-filter-toggle" class="pav-filter-chevron help-filter-chevron" aria-label="Toggle filter panel" aria-pressed="false" data-pav-tip="Toggle filter panel" data-pav-tip-side="right">
                <span class="pav-filter-caret" aria-hidden="true">
                  <i class="icon fa-solid fa-chevron-right" data-icon-key="ui.disclosure" data-icon-definition="fa-solid fa-chevron-right" aria-hidden="true"></i>
                </span>
              </button>
              <div class="help-filter-separator" aria-hidden="true"></div>
              <button type="button" id="contacts-nav-new" aria-label="New contact" data-pav-tip="New contact" disabled>
                <i class="icon fa-solid fa-user-plus" data-icon-key="nav.contacts" data-icon-definition="fa-solid fa-user-plus" aria-hidden="true"></i>
              </button>
              <button type="button" id="contacts-nav-new-smart" aria-label="New smart collection" data-pav-tip="New smart collection">
                <i class="icon fa-solid fa-plus" data-icon-key="mail.nav.newSmart" data-icon-definition="fa-solid fa-plus" aria-hidden="true"></i>
              </button>
              <button type="button" id="contacts-nav-new-book" aria-label="New address book" data-pav-tip="New address book">
                <i class="icon fa-solid fa-address-book" data-icon-key="tree.addressbook" data-icon-definition="fa-solid fa-address-book" aria-hidden="true"></i>
              </button>
              <button type="button" id="contacts-nav-new-search" aria-label="New search collection" data-pav-tip="New search collection">
                <i class="icon fa-solid fa-magnifying-glass" data-icon-key="mail.nav.newSearch" data-icon-definition="fa-solid fa-magnifying-glass" aria-hidden="true"></i>
              </button>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="contacts" data-help-section="tree" aria-label="Help for Contacts">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="mail-nav-split contacts-nav-split">
              <div class="pav-filter-panel" id="contacts-tree-filter-panel" aria-hidden="true"></div>
              <div id="contacts-tree" class="tree-root"></div>
            </div>
          </div>
          <div data-nav="calendars" hidden>
            <div class="weeks" id="mini-cal" aria-label="Calendar"></div>
            <p class="group-label">Account</p>
            <label class="swatch-row"><input type="checkbox" checked /> <span class="swatch swatch-1"></span> Personal</label>
            <label class="swatch-row"><input type="checkbox" checked /> <span class="swatch swatch-2"></span> Shared</label>
          </div>
          <div data-nav="tasks" hidden>
            <p class="empty">Tasks are not available yet.</p>
          </div>
          <div data-nav="files" hidden>
            <p class="empty">No folders.</p>
          </div>
          <div data-nav="notes" hidden>
            <p class="empty">Notes are not available yet.</p>
          </div>
          <div data-nav="argent" hidden>
            <p class="empty">Argent is not available yet.</p>
          </div>
          <div data-nav="settings" hidden>
            <div class="heading-list" role="list">
              <button type="button" data-heading="accounts"><i class="icon fa-solid fa-users fa-fw" data-icon-key="settings.nav.accounts" aria-hidden="true"></i>Accounts</button>
              <button type="button" data-heading="assets"><i class="icon fa-solid fa-image fa-fw" data-icon-key="settings.nav.assets" aria-hidden="true"></i>Assets</button>
              <button type="button" data-heading="composer"><i class="icon fa-solid fa-pen-to-square fa-fw" data-icon-key="settings.nav.composer" aria-hidden="true"></i>Composer</button>
              <button type="button" data-heading="features" aria-current="true"><i class="icon fa-solid fa-sliders fa-fw" data-icon-key="settings.nav.features" aria-hidden="true"></i>Features</button>
              <button type="button" data-heading="fonts"><i class="icon fa-solid fa-font fa-fw" data-icon-key="settings.nav.fonts" aria-hidden="true"></i>Fonts</button>
              <button type="button" data-heading="formats"><i class="icon fa-solid fa-calendar-day fa-fw" data-icon-key="settings.nav.formats" aria-hidden="true"></i>Formats</button>
              <button type="button" data-heading="icons"><i class="icon fa-solid fa-icons fa-fw" data-icon-key="settings.nav.icons" aria-hidden="true"></i>Icons</button>
              <button type="button" data-heading="libraries"><i class="icon fa-solid fa-book fa-fw" data-icon-key="settings.nav.libraries" aria-hidden="true"></i>Libraries</button>
              <button type="button" data-heading="limits"><i class="icon fa-solid fa-gauge-high fa-fw" data-icon-key="settings.nav.limits" aria-hidden="true"></i>Limits</button>
              <button type="button" data-heading="log"><i class="icon fa-solid fa-scroll fa-fw" data-icon-key="settings.nav.log" aria-hidden="true"></i>Logs</button>
              <button type="button" data-heading="mail"><i class="icon fa-solid fa-envelope fa-fw" data-icon-key="settings.nav.mail" aria-hidden="true"></i>Mail</button>
              <button type="button" data-heading="shortcuts"><i class="icon fa-solid fa-keyboard fa-fw" data-icon-key="settings.nav.shortcuts" aria-hidden="true"></i>Shortcuts</button>
              <button type="button" data-heading="signatures"><i class="icon fa-solid fa-signature fa-fw" data-icon-key="settings.nav.signatures" aria-hidden="true"></i>Signatures</button>
              <button type="button" data-heading="tabs"><i class="icon fa-solid fa-window-restore fa-fw" data-icon-key="settings.nav.tabs" aria-hidden="true"></i>Tabs</button>
              <button type="button" data-heading="theme"><i class="icon fa-solid fa-palette fa-fw" data-icon-key="settings.nav.theme" aria-hidden="true"></i>Themes</button>
              <button type="button" data-heading="zoom"><i class="icon fa-solid fa-magnifying-glass fa-fw" data-icon-key="settings.nav.zoom" aria-hidden="true"></i>Zooms</button>
            </div>
          </div>
        </div>
        <div class="nav-buttons button-bar" role="toolbar" aria-label="Tools">
          <button type="button" data-section="bots" data-rail="bots" aria-pressed="false" aria-label="Grok Bots" hidden>
            <i class="icon fa-solid fa-ghost" data-icon-key="nav.bots" data-icon-definition="fa-solid fa-ghost" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="github" data-rail="github" aria-pressed="false" aria-label="GitHub" hidden>
            <i class="icon fa-brands fa-github" data-icon-key="nav.github" data-icon-definition="fa-brands fa-github" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="activity" data-rail="activity" aria-pressed="false" aria-label="Activity">
            <i class="icon fa-solid fa-timeline" data-icon-key="nav.activity" data-icon-definition="fa-solid fa-timeline" aria-hidden="true"></i>
          </button>
          <button type="button" data-section="settings" data-rail="settings" aria-pressed="false" aria-label="Settings">
            <i class="icon fa-solid fa-gear" data-icon-key="nav.settings" data-icon-definition="fa-solid fa-gear" aria-hidden="true"></i>
          </button>
          <button type="button" id="update" data-rail="update" aria-label="Update">
            <span class="update-pie" hidden aria-hidden="true"></span>
            <i class="icon fa-solid fa-up-down" data-icon-key="nav.update" data-icon-definition="fa-solid fa-up-down" aria-hidden="true"></i>
            <span class="update-badge" hidden></span>
          </button>
          <button type="button" data-section="help" data-rail="help" aria-pressed="false" aria-label="Help">
            <i class="icon fa-solid fa-circle-question fa-fw" data-icon-key="nav.help" data-icon-definition="fa-solid fa-circle-question" aria-hidden="true"></i>
          </button>
          <button type="button" class="nav-rail-toggle" hidden aria-label="Tools" aria-expanded="false" aria-haspopup="true">
            <i class="icon fa-solid fa-bars" data-icon-key="ui.menu" data-icon-definition="fa-solid fa-bars" aria-hidden="true"></i>
          </button>
          <div class="nav-rail-menu" hidden role="menu" aria-label="Tools"></div>
        </div>
        <button type="button" class="nav-resize" id="nav-resize" aria-label="Resize navigation"></button>
      </nav>
      <div class="workspace">
        <div class="tabs button-bar">
          <button type="button" class="tabs-nav-toggle pav-filter-chevron" id="nav-toggle" aria-pressed="true" aria-label="Hide navigation" data-pav-tip="Hide navigation">
            <span class="pav-filter-caret" aria-hidden="true">
              <i class="icon fa-solid fa-chevron-right" data-icon-key="ui.disclosure" data-icon-definition="fa-solid fa-chevron-right" aria-hidden="true" draggable="false"></i>
            </span>
          </button>
          <div class="tabs-main" role="tablist" aria-label="Open views">
            <div id="tablist"></div>
            <div class="tabs-spacer" data-tauri-drag-region></div>
          </div>
          <p class="tabs-message" id="tabs-message" role="status" aria-live="polite" hidden></p>
          <button type="button" class="tabs-history" id="draft-save" aria-label="Save" aria-disabled="true" data-pav-tip="Save" disabled>
            <i class="icon fa-solid fa-floppy-disk fa-fw" data-icon-key="ui.save" draggable="false" aria-hidden="true"></i>
          </button>
          <button type="button" class="tabs-history" id="draft-cancel" aria-label="Cancel" aria-disabled="true" data-pav-tip="Cancel" disabled>
            <i class="icon fa-solid fa-xmark fa-fw" data-icon-key="ui.cancel" draggable="false" aria-hidden="true"></i>
          </button>
          <button type="button" class="tabs-history" id="undo" aria-label="Nothing to undo" aria-disabled="true" data-pav-tip="Nothing to undo" disabled>
            <i class="icon fa-solid fa-rotate-left fa-fw" data-icon-key="ui.undo" data-icon-definition="fa-solid fa-rotate-left" draggable="false" aria-hidden="true"></i>
          </button>
          <button type="button" class="tabs-history" id="redo" aria-label="Nothing to redo" aria-disabled="true" data-pav-tip="Nothing to redo" disabled>
            <i class="icon fa-solid fa-rotate-right fa-fw" data-icon-key="ui.redo" data-icon-definition="fa-solid fa-rotate-right" draggable="false" aria-hidden="true"></i>
          </button>
        </div>
        <p class="banner" id="banner" hidden></p>
        <div class="panel" id="panel-mail" role="tabpanel">
          <div class="button-bar pav-module-toolbar mail-workspace-toolbar" id="mail-workspace-toolbar" role="toolbar" aria-label="Mail"></div>
          <div class="mail-workspace split">
            <div class="mail-filter-panel" id="mail-filter-panel" aria-hidden="true"></div>
            <div class="pane pane-list">
              <div id="mail-list"></div>
              <div class="button-bar" id="mail-list-footer"></div>
            </div>
            <button type="button" class="split-resize" data-split="mail" aria-label="Resize mail panes"></button>
            <div class="mail-detail-stack">
              <div class="pane pane-detail"></div>
              <div class="button-bar pav-module-footer pav-detail-footer mail-detail-footer" id="mail-detail-footer"></div>
            </div>
          </div>
        </div>
        <div class="panel" id="panel-contacts" role="tabpanel" hidden>
          <div class="button-bar pav-module-toolbar contacts-workspace-toolbar" id="contacts-workspace-toolbar" role="toolbar" aria-label="Contacts"></div>
          <div class="mail-workspace contacts-workspace split">
            <div class="mail-filter-panel pav-filter-panel" id="contacts-filter-panel" aria-hidden="true"></div>
            <div class="pane pane-list">
              <div class="letters contacts-letters" id="letters-main"></div>
              <div id="contacts-list"></div>
              <div class="button-bar" id="contacts-list-footer"></div>
            </div>
            <button type="button" class="split-resize" data-split="contacts" aria-label="Resize contact panes"></button>
            <div class="mail-detail-stack contacts-detail-stack">
              <div class="pane pane-detail" id="contacts-detail"></div>
              <div class="button-bar pav-module-footer pav-detail-footer" id="contacts-detail-footer"></div>
            </div>
          </div>
        </div>
        <div class="panel" id="panel-calendars" role="tabpanel" hidden>
          <div class="month" id="month"></div>
        </div>
        <div class="panel" id="panel-tasks" role="tabpanel" hidden>
          <p class="empty">Tasks are not available yet.</p>
        </div>
        <div class="panel split" id="panel-files" role="tabpanel" hidden>
          <div class="pane pane-list"></div>
          <button type="button" class="split-resize" data-split="files" aria-label="Resize file panes"></button>
          <div class="pane pane-detail"></div>
        </div>
        <div class="panel" id="panel-notes" role="tabpanel" hidden>
          <p class="empty">Notes are not available yet.</p>
        </div>
        <div class="panel" id="panel-argent" role="tabpanel" hidden>
          <p class="empty">Argent is not available yet.</p>
        </div>
        <div class="panel" id="panel-bots" role="tabpanel" hidden>
          <div class="button-bar bots-bar" role="toolbar" aria-label="Grok Bots">
            <span id="bots-add-host" class="bots-add-host">
              <button type="button" id="bots-add" disabled>Add</button>
            </span>
            <span class="log-bar-spacer"></span>
            <button type="button" class="help-jump" data-help-page="bots" data-help-section="section" aria-label="Help for Grok Bots">
              <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
            </button>
          </div>
          <div id="bots-transcript">
            <p class="empty">No bots yet.</p>
          </div>
        </div>
        <div class="panel" id="panel-github" role="tabpanel" hidden>
          <p class="empty">GitHub is not available yet.</p>
        </div>
        <div class="panel settings" id="panel-settings" role="tabpanel" hidden>
          <div data-settings="features">
            <div class="button-bar settings-bar" role="toolbar" aria-label="Features">
              <span class="settings-bar-title"><i class="icon fa-solid fa-sliders fa-fw" data-icon-key="settings.nav.features" aria-hidden="true"></i>Features</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="features" aria-label="Help for Features">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <p class="muted">Show a button, hide it, or move it between the bars. Dragging an icon on the top or bottom bar does the same move: left or right stays in that bar, and crossing to the other bar moves it. A short press on the bar still opens the section. A check shows that button. Settings stays on. A shortcut is Ctrl and a number, and each number is used once.</p>
              <div id="feature-list" class="feature-list"></div>
            </div>
          </div>
          <div data-settings="zoom" hidden>
            <div class="button-bar settings-bar" role="toolbar" aria-label="Zooms">
              <span class="settings-bar-title"><i class="icon fa-solid fa-magnifying-glass fa-fw" data-icon-key="settings.nav.zoom" aria-hidden="true"></i>Zooms</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="zoom" aria-label="Help for Zooms">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
            <div class="zoom-list">
              <label class="zoom" data-zoom="shell"><span class="zoom-label">Shell</span>
                <input id="zoom" type="range" min="0.5" max="2" step="0.05" value="1" />
                <span class="zoom-value" id="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="navButtons"><span class="zoom-label">Button bars</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="navBody"><span class="zoom-label">Nav body</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailList"><span class="zoom-label">Mail list</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="contactsList"><span class="zoom-label">Contacts list</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailDetail"><span class="zoom-label">Message</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailWrapper"><span class="zoom-label">Message Wrapper</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailPlain"><span class="zoom-label">Plain</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailAttachments"><span class="zoom-label">Attachments</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailHeader"><span class="zoom-label">Header</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="mailSource"><span class="zoom-label">Source</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="composeHeader"><span class="zoom-label">Composer header</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="composeBody"><span class="zoom-label">Composer body</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="log"><span class="zoom-label">Log</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="helpIndex"><span class="zoom-label">Help index</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="helpContent"><span class="zoom-label">Help content</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="tables"><span class="zoom-label">Tables</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="details"><span class="zoom-label">Details</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="settings"><span class="zoom-label">Settings</span>
                <input type="range" min="0.05" max="5" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="scrollbars"><span class="zoom-label">Scrollbars</span>
                <input type="range" min="0.2" max="2" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="colorPickerZoom"><span class="zoom-label">Color picker</span>
                <input type="range" min="1" max="3" step="0.05" value="2" />
                <span class="zoom-value">200%</span>
              </label>
              <label class="zoom" data-zoom="iconWizardZoom"><span class="zoom-label">Icon Wizard</span>
                <input type="range" min="1" max="3" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="iconResultZoom"><span class="zoom-label">Icon results</span>
                <input type="range" min="1" max="3" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="iconBenchZoom"><span class="zoom-label">Icon tools</span>
                <input type="range" min="1" max="3" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="iconEditorZoom"><span class="zoom-label">Icon editor</span>
                <input type="range" min="1" max="3" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <label class="zoom" data-zoom="radialZoom"><span class="zoom-label">Radial</span>
                <input type="range" min="0.5" max="3" step="0.05" value="1" />
                <span class="zoom-value">100%</span>
              </label>
              <div class="zoom zoom-wheel">
                <span class="zoom-label">Wheel</span>
                <button type="button" class="zoom-wheel-switch" id="zoom-wheel" role="switch" aria-checked="false">Away zooms in</button>
                <span class="zoom-value" aria-hidden="true"></span>
              </div>
            </div>
            <p class="muted">Shell multiplies every row below except Color picker, Icon Wizard, Icon results, Icon tools, Icon editor, and Radial. Color picker, Icon Wizard, Icon results, Icon tools, and Icon editor run from 100% to 300%. Radial runs from 50% to 300%. Those six follow that control wherever it opens. Tables is the list on the left of Accounts, Icons, Libraries, and Assets. Details is the form on the right of Accounts, Libraries, and Assets. The Icons editor uses Icon Wizard. Icon results is the search grid inside that editor. Icon tools is the column of PNG and SVG controls. Icon editor is the picture beside that column. Settings is the body of the other settings pages, including this one. Scrollbars is the thickness of every bar, from 20% to 200%. Button bars covers the navigation, the main tabs, the mail tab strip, the log bars, the Help search bar, and the bars on settings pages. Hold Ctrl and roll the wheel over a button bar, the nav, the calendar, a mail pane, a table, a form, a settings page, the log, the Help index, or the Help page to change that row by 5%. The same wheel on a scrollbar changes Scrollbars. A wheel on the page under the bar still changes that page. The wheel leaves Shell alone. The row name and the percent show at the right of the tab bar, for example Button bars: 90%. The line fades in, stays a few seconds, and fades out. Away zooms in unless the switch says toward.</p>
            <p class="muted" id="profile-name"></p>
            </div>
          </div>
          <div data-settings="log" hidden>
            <div class="button-bar settings-bar" role="toolbar" aria-label="Logs">
              <span class="settings-bar-title"><i class="icon fa-solid fa-scroll fa-fw" data-icon-key="settings.nav.log" aria-hidden="true"></i>Logs</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="log" aria-label="Help for Logs">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body log-settings">
              <label class="zoom"><span class="zoom-label">Size cap</span>
                <input id="log-cap" type="range" min="1" max="100" step="1" value="10" aria-label="Log size cap in MB" />
                <span class="zoom-value" id="log-cap-value">10 MB</span>
              </label>
              <p id="log-stats" aria-live="polite"></p>
              <p id="log-preview" class="muted" aria-live="polite"></p>
              <div class="log-settings-actions">
                <button type="button" id="log-refresh">Refresh</button>
                <button type="button" id="log-apply">Apply</button>
                <button type="button" id="log-trim-now">Trim Now</button>
              </div>
              <p class="muted">The log is kept in the profile's log database. Every level is kept. At shutdown, and on Apply or Trim Now, the oldest lines are removed until the database fits the cap. Apply saves the cap and trims to it. Trim Now trims to the saved cap.</p>
            </div>
          </div>
          <div data-settings="limits" hidden>
            <div class="button-bar pav-module-toolbar" id="limits-toolbar" role="toolbar" aria-label="Limits">
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="limits" aria-label="Help for Limits">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="limits-list">
                <label class="zoom"><span class="zoom-label">Database</span>
                  <input id="limits-bodies" type="number" min="1" max="1048576" step="1" value="2048" inputmode="numeric" />
                  <span class="zoom-value">MB</span>
                  <span id="limits-bodies-used" class="limits-used">0.0 MB on disk</span>
                </label>
                <label class="zoom"><span class="zoom-label">Document</span>
                  <input id="limits-blobs" type="number" min="1" max="1048576" step="1" value="4096" inputmode="numeric" />
                  <span class="zoom-value">MB</span>
                  <span id="limits-blobs-used" class="limits-used">0.0 MB on disk</span>
                </label>
                <label class="zoom"><span class="zoom-label">Message list</span>
                  <input id="limits-list-rows" type="number" min="1" max="10000" step="1" value="10000" inputmode="numeric" />
                  <span class="zoom-value">rows</span>
                </label>
                <label class="zoom"><span class="zoom-label">Inline text</span>
                  <input id="limits-inline" type="number" min="1" max="1048576" step="1" value="2" inputmode="numeric" />
                  <span class="zoom-value">MB</span>
                </label>
                <label class="zoom"><span class="zoom-label">Remote image</span>
                  <input id="limits-remote-image" type="number" min="1" max="20" step="1" value="10" inputmode="numeric" />
                  <span class="zoom-value">MB</span>
                </label>
                <label class="zoom"><span class="zoom-label">Remote images</span>
                  <input id="limits-remote-count" type="number" min="1" max="1000" step="1" value="500" inputmode="numeric" />
                  <span class="zoom-value">pictures</span>
                </label>
                <label class="zoom"><span class="zoom-label">Remote images total</span>
                  <input id="limits-remote-total" type="number" min="1" max="100" step="1" value="50" inputmode="numeric" />
                  <span class="zoom-value">MB</span>
                </label>
                <label class="zoom"><span class="zoom-label">Image timeout</span>
                  <input id="limits-remote-sec" type="number" min="1" max="16" step="1" value="8" inputmode="numeric" />
                  <span class="zoom-value">s</span>
                </label>
                <label class="zoom"><span class="zoom-label">Image set</span>
                  <input id="limits-remote-set" type="number" min="1" max="40" step="1" value="20" inputmode="numeric" />
                  <span class="zoom-value">s</span>
                </label>
                <label class="zoom"><span class="zoom-label">Reading speed</span>
                  <input id="limits-reading-wpm" type="number" min="50" max="1000" step="1" value="250" inputmode="numeric" />
                  <span class="zoom-value">wpm</span>
                  <span class="limits-used">Word count and reading grade are calculated the first time a message is stored.</span>
                </label>
                <label class="zoom"><span class="zoom-label">Requests per server</span>
                  <input id="limits-server" type="number" min="1" max="32" step="1" value="6" inputmode="numeric" />
                </label>
                <label class="zoom"><span class="zoom-label">Requests per account</span>
                  <input id="limits-account" type="number" min="1" max="32" step="1" value="2" inputmode="numeric" />
                </label>
                <label class="zoom"><span class="zoom-label">Recent icons</span>
                  <input id="limits-recent" type="number" min="1" max="48" step="1" value="12" inputmode="numeric" />
                  <span class="zoom-value">icons</span>
                </label>
                <label class="zoom"><span class="zoom-label">Motion</span>
                  <input id="limits-motion" type="number" min="0" max="2500" step="1" value="600" inputmode="numeric" />
                  <span class="zoom-value">ms</span>
                </label>
              </div>
              <div class="limits-check">
                <button type="button" id="limits-measure">Check sizes</button>
                <progress id="limits-progress" class="limits-progress" hidden value="0" max="1" aria-label="Size check progress"></progress>
                <button type="button" id="limits-cancel" hidden>Cancel</button>
                <p id="limits-checked" class="limits-checked" aria-live="polite"></p>
              </div>
              <table class="limits-accounts" id="limits-accounts" hidden>
                <thead>
                  <tr>
                    <th>Account</th>
                    <th class="limits-num">Database<span class="limits-kind">(Mail, Contacts, Calendars)</span></th>
                    <th class="limits-num">Document<span class="limits-kind">(Attachments, Files)</span></th>
                  </tr>
                </thead>
                <tbody id="limits-account-rows"></tbody>
                <tfoot>
                  <tr>
                    <th scope="row">Total</th>
                    <td id="limits-total-database" class="limits-num"></td>
                    <td id="limits-total-document" class="limits-num"></td>
                  </tr>
                </tfoot>
              </table>
              <p class="muted">Database is message text, contacts, and calendars. Document is attachments and files. They stay on this machine up to these sizes. Beside each one is what is on disk now, and the free space on the volume that holds this storage. Each account lists how many of those entries are on the server, and their size. The Total row adds each column on its own. Database and Document are not added together. Database counts messages, contacts, and events. Document counts attachments and files. A size is shown after Check sizes has split mail into message text and attachments. A contact, calendar, or file size that was not reported is left out. A progress bar and Cancel show while that runs, and the line beside the button is when it last finished. Message list is how many messages a folder shows, newest first. It starts at 10000 and is a whole number from 1 to 10000. It is not a disk size. Inline text starts at 2 MB and is a whole number from 1 to 1048576. A plain-text message within that size is included whole. A larger one stays in its file, and a cut-off copy is not shown. HTML stays in its file. Remote image starts at 10 MB and is a whole number from 1 to 20. Remote images starts at 500 and is a whole number from 1 to 1000. Remote images total starts at 50 MB and is a whole number from 1 to 100. Image timeout starts at 8 s and is a whole number from 1 to 16. Image set starts at 20 s and is a whole number from 1 to 40. Those five are how Load fetches pictures in a letter. A picture past the saved count, size, or total stays blank. Requests per server starts at 6 and requests per account starts at 2. Each is a whole number from 1 to 32, and the account number is not saved above the server number. When one account is the only one using a server, it may use the full server number. Recent icons is how many Icon Wizard picks are kept, from 1 to 48, starting at 12. Motion is how long the radial menu, the filter bars, and tree and table sections take to open or close, from 0 to 2500 ms, starting at 600. 0 is instant. Apply saves these limits. The next finished sync drops the oldest opened message text and documents that are over a limit. Drafts, flagged messages, and mail waiting to send stay. Contacts and calendars stay. The log size cap is on Logs.</p>
            </div>
            <div class="button-bar pav-module-footer" id="limits-footer" role="toolbar" aria-label="Limits actions"></div>
          </div>
          <div data-settings="composer" hidden>
            <div class="button-bar settings-bar" role="toolbar" aria-label="Composer">
              <span class="settings-bar-title"><i class="icon fa-solid fa-pen-to-square fa-fw" data-icon-key="settings.nav.composer" aria-hidden="true"></i>Composer</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="composer" aria-label="Help for Composer">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <label class="composer-identity">Default From
                <select id="composer-identity" aria-label="Default From"></select>
              </label>
              <p class="muted">A new draft uses this address. The first identity is used when none is chosen.</p>
              <label class="composer-identity">Default format
                <select id="composer-format" aria-label="Default format">
                  <option value="html">HTML</option>
                  <option value="plain">Plain text</option>
                </select>
              </label>
              <p class="muted">A new draft uses this format. An open draft keeps the format it already has.</p>
            </div>
          </div>
          <div data-settings="signatures" hidden>
            <div class="button-bar pav-module-toolbar" id="signatures-toolbar" role="toolbar" aria-label="Signatures">
              <span class="pav-module-title"><i class="icon fa-solid fa-signature fa-fw" data-icon-key="settings.nav.signatures" aria-hidden="true"></i>Signatures</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="signatures" aria-label="Help for Signatures">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="settings-split">
                <div class="settings-tree-pane" id="signatures-tree-pane">
                  <div class="settings-list">
                    <div id="signatures-tree" class="settings-tree"></div>
                  </div>
                  <div class="button-bar pav-module-footer" id="signatures-footer" role="toolbar" aria-label="Signature navigation"></div>
                </div>
                <button type="button" class="split-resize" data-split="signaturePane" aria-label="Resize signature panes"></button>
                <div class="settings-detail">
                  <div class="settings-form-pane" id="signatures-form" hidden>
                    <div class="compose-header signatures-fields">
                      <label class="signatures-field">Name
                        <input id="signatures-name" type="text" aria-label="Signature name">
                      </label>
                      <label class="signatures-field">Group
                        <input id="signatures-group" type="text" aria-label="Signature group">
                      </label>
                    </div>
                    <div id="signatures-body" class="compose-body signatures-editor"></div>
                  </div>
                  <div class="button-bar pav-module-footer pav-detail-footer" id="signatures-detail-footer" role="toolbar" aria-label="Signature actions"></div>
                </div>
              </div>
            </div>
          </div>
          <div data-settings="mail" hidden>
            <div class="button-bar pav-module-toolbar" id="mail-toolbar" role="toolbar" aria-label="Mail">
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="mail" aria-label="Help for Mail">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <label class="mail-css-extra">Extra CSS properties
                <textarea id="mail-css-extra" rows="8" spellcheck="false" aria-label="Extra CSS properties"></textarea>
              </label>
              <p class="muted">One property name per line. The built-in list stays fixed. A name starts with a lowercase letter and may continue with lowercase letters, digits, and hyphens. position, behavior, and a name that starts with a hyphen are refused. At most 32 names. Apply saves the list. An empty box clears it.</p>
              <p class="mail-rebuild">
                <button type="button" id="mail-rebuild">Rebuild index</button>
              </p>
              <p class="muted">Rebuild index rewrites the local search index from the stored messages. It runs as an activity and can be cancelled.</p>
            </div>
            <div class="button-bar pav-module-footer" id="mail-footer" role="toolbar" aria-label="Mail actions"></div>
          </div>
          <div data-settings="theme" hidden>
            <div class="button-bar settings-bar" role="toolbar" aria-label="Themes">
              <span class="settings-bar-title"><i class="icon fa-solid fa-palette fa-fw" data-icon-key="settings.nav.theme" aria-hidden="true"></i>Themes</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="theme" aria-label="Help for Themes">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="theme-head">
              <p class="muted">Light, Dark, and System are built in. System follows the desktop, and Dark is used when that scheme cannot be read. A theme file is plain CSS. The row name is the Title inside the file. The same Title twice shows the filename in brackets. A selected theme file sets the rail icons. Settings → Icons Override puts this profile's icons back on Light, Dark, and System.</p>
            </div>
            <div class="button-bar theme-actions" role="toolbar" aria-label="Theme">
              <button type="button" id="theme-default">Default</button>
              <button type="button" id="theme-undo" disabled>Undo</button>
              <button type="button" id="theme-redo" disabled>Redo</button>
            </div>
            <p class="muted" id="theme-resolved">Following the system: dark.</p>
            <div id="theme-list" class="theme-list" role="radiogroup" aria-label="Theme"></div>
            <p class="muted" id="theme-folder-note" hidden>That folder is missing. Built-in themes are still available.</p>
            <div class="button-bar theme-bar" role="toolbar" aria-label="Themes">
              <button type="button" id="theme-refresh">Refresh</button>
              <label class="theme-folder">Themes folder
                <input id="theme-folder" type="text" spellcheck="false" autocomplete="off">
              </label>
              <button type="button" id="theme-folder-pick">Browse</button>
            </div>
          </div>
          <div data-settings="fonts" hidden>
            <div class="button-bar settings-bar" role="toolbar" aria-label="Fonts">
              <span class="settings-bar-title"><i class="icon fa-solid fa-font fa-fw" data-icon-key="settings.nav.fonts" aria-hidden="true"></i>Fonts</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="fonts" aria-label="Help for Fonts">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
            <label class="font-row">Source
              <select id="font-source">
                <option value="theme" selected>Theme</option>
                <option value="override">Override</option>
              </select>
            </label>
            <label class="font-row">Body font
              <select id="body-font">
                <option value="&quot;Vanadium Sans&quot;, system-ui, sans-serif">Vanadium Sans</option>
                <option value="system-ui, sans-serif">System UI</option>
                <option value="ui-monospace, monospace">Monospace</option>
              </select>
            </label>
            <label class="font-row">Mono font
              <select id="mono-font">
                <option value="ui-monospace, monospace">System mono</option>
                <option value="&quot;Vanadium Mono&quot;, ui-monospace, monospace">Vanadium Mono</option>
                <option value="&quot;Liberation Mono&quot;, ui-monospace, monospace">Liberation Mono</option>
              </select>
            </label>
            <p class="muted">Vanadium Sans is the default body font. Packaging those font files is still open. Mono is used for logs and the icon fields.</p>
            </div>
          </div>
          <div data-settings="formats" hidden>
            <div class="button-bar pav-module-toolbar" id="formats-toolbar" role="toolbar" aria-label="Formats">
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="formats" aria-label="Help for Formats">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body" id="formats-body"></div>
            <div class="button-bar pav-module-footer" id="formats-footer" role="toolbar" aria-label="Formats actions"></div>
          </div>
          <div data-settings="icons" hidden>
            <div class="button-bar pav-module-toolbar" id="icons-toolbar" role="toolbar" aria-label="Icons">
              <span class="pav-module-title"><i class="icon fa-solid fa-icons fa-fw" data-icon-key="settings.nav.icons" aria-hidden="true"></i>Icons</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="icons" aria-label="Help for Icons">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="settings-split">
                <div class="settings-tree-pane" id="icons-tree-pane">
                  <div class="settings-list">
                    <div class="pav-filter-panel" id="icons-filter-panel" aria-hidden="true"></div>
                    <div id="icons-tree" class="settings-tree"></div>
                  </div>
                  <div class="button-bar pav-module-footer" id="icons-footer" role="toolbar" aria-label="Icon navigation"></div>
                </div>
                <button type="button" class="split-resize" data-split="iconPane" aria-label="Resize icon panes"></button>
                <div class="settings-detail">
                  <div class="settings-form-pane" id="icons-form"></div>
                  <div class="button-bar pav-module-footer pav-detail-footer" id="icons-detail-footer" role="toolbar" aria-label="Icon actions"></div>
                </div>
              </div>
            </div>
          </div>
          <div data-settings="libraries" hidden>
            <div class="button-bar pav-module-toolbar" id="libraries-toolbar" role="toolbar" aria-label="Libraries">
              <span class="pav-module-title"><i class="icon fa-solid fa-book fa-fw" data-icon-key="settings.nav.libraries" aria-hidden="true"></i>Libraries</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="libraries" aria-label="Help for Libraries">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="settings-split">
                <div class="settings-tree-pane" id="libraries-tree-pane">
                  <div class="settings-list">
                    <div id="libraries-tree" class="settings-tree"></div>
                  </div>
                  <div class="button-bar pav-module-footer" id="libraries-footer" role="toolbar" aria-label="Library navigation"></div>
                </div>
                <button type="button" class="split-resize" data-split="libraryPane" aria-label="Resize library panes"></button>
                <div class="settings-detail">
                  <div class="settings-form-pane" id="libraries-form"></div>
                  <div class="button-bar pav-module-footer pav-detail-footer" id="libraries-detail-footer" role="toolbar" aria-label="Library actions"></div>
                </div>
              </div>
            </div>
          </div>
          <div data-settings="assets" hidden>
            <div class="button-bar pav-module-toolbar" id="assets-toolbar" role="toolbar" aria-label="Assets">
              <span class="pav-module-title"><i class="icon fa-solid fa-image fa-fw" data-icon-key="settings.nav.assets" aria-hidden="true"></i>Assets</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="assets" aria-label="Help for Assets">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="settings-split">
                <div class="settings-tree-pane" id="assets-tree-pane">
                  <div class="settings-list">
                    <div id="assets-tree" class="settings-tree"></div>
                  </div>
                  <div class="button-bar pav-module-footer" id="assets-footer" role="toolbar" aria-label="Asset navigation"></div>
                </div>
                <button type="button" class="split-resize" data-split="assetPane" aria-label="Resize asset panes"></button>
                <div class="settings-detail">
                  <div class="settings-form-pane" id="assets-form"></div>
                  <div class="button-bar pav-module-footer pav-detail-footer" id="assets-detail-footer" role="toolbar" aria-label="Asset actions"></div>
                </div>
              </div>
            </div>
          </div>
          <div data-settings="shortcuts" hidden>
            <div class="button-bar pav-module-toolbar" id="shortcuts-toolbar" role="toolbar" aria-label="Shortcuts">
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="shortcuts" aria-label="Help for Shortcuts">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div id="shortcuts-table" class="shortcuts-table"></div>
              <div class="button-bar pav-module-footer" id="shortcuts-footer" role="toolbar" aria-label="Shortcut actions"></div>
            </div>
          </div>
           <div data-settings="tabs" hidden>
             <div class="button-bar settings-bar" role="toolbar" aria-label="Tabs">
               <span class="settings-bar-title"><i class="icon fa-solid fa-window-restore fa-fw" data-icon-key="settings.nav.tabs" aria-hidden="true"></i>Tabs</span>
               <span class="log-bar-spacer"></span>
               <button type="button" class="help-jump" data-help-page="tabs" data-help-section="restore" aria-label="Help for Tabs">
                 <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
               </button>
             </div>
             <div class="settings-body">
            <label class="swatch-row">
              <input id="session-restore" type="checkbox" checked />
              Restore tabs on launch
            </label>
            <p class="muted">On brings back the open tabs, including pins and the active tab. Off opens nothing, so the first nav button you click opens that section. The first launch opens Mail, unless Mail is hidden in Features. A clean quit with no tabs open stays empty. Closing the window and Ctrl+C both save the tabs. An unexpected shutdown opens nothing and says so.</p>
            <label class="swatch-row">
              Max tabs
              <input id="session-max" type="number" min="1" max="200" step="1" value="50" />
            </label>
            <p class="muted">The strip stops at this many tabs. Home tabs still open, so Settings stays reachable. A restart keeps every home tab, then the active tab and the pins, and leaves the rest closed. The default is 50.</p>
             </div>
           </div>
          <div data-settings="accounts" hidden>
            <div class="button-bar pav-module-toolbar" id="accounts-toolbar" role="toolbar" aria-label="Accounts">
              <span class="pav-module-title"><i class="icon fa-solid fa-users fa-fw" data-icon-key="settings.nav.accounts" aria-hidden="true"></i>Accounts</span>
              <span class="log-bar-spacer"></span>
              <button type="button" class="help-jump" data-help-page="settings" data-help-section="accounts" aria-label="Help for Accounts">
                <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
              </button>
            </div>
            <div class="settings-body">
              <div class="accounts-split">
                <div class="accounts-tree-pane">
                  <div class="accounts-list">
                    <div class="pav-filter-panel" id="accounts-filter-panel" aria-hidden="true"></div>
                    <div id="accounts-tree" class="accounts-tree"></div>
                  </div>
                  <div class="button-bar pav-module-footer" id="accounts-footer" role="toolbar" aria-label="Account navigation"></div>
                </div>
                <button type="button" class="split-resize" data-split="accounts" aria-label="Resize accounts panes"></button>
                <div class="accounts-detail">
                  <div id="accounts-form" class="accounts-form accounts-form-pane">
                    <form id="account-form" autocomplete="off">
                      <section class="accounts-band" data-group="account" id="accounts-form-header">
                        <h3 class="accounts-spine" data-pav-tip-anchor=".icon" data-pav-tip="Account" aria-label="Account"><i class="icon fa-solid fa-mailbox-flag-up" data-icon-key="accounts.section.account" aria-hidden="true" draggable="false"></i></h3>
                        <div class="accounts-band-body">
                          <div class="accounts-row">
                            ${accountToggle("account-enabled", "Enabled", "checked data-pav-tip=\"Enabled\"")}
                            <span class="accounts-label accounts-form-number" id="account-form-number"></span>
                            <div class="accounts-account-value">
                              <button type="button" class="accounts-form-title" id="account-form-title">Add account</button>
                              <span class="accounts-account-mark">
                                <input id="account-color-input" class="accounts-color" type="text" value="#2a7" aria-label="Color" spellcheck="false" autocomplete="off" />
                                <button type="button" id="account-icon-choose" class="accounts-icon-choices" aria-label="Choose icon"></button>
                              </span>
                            </div>
                          </div>
                        </div>
                      </section>
                      <section class="accounts-band" data-group="identity">
                        <h3 class="accounts-spine" data-pav-tip-anchor=".icon" data-pav-tip="Identity" aria-label="Identity"><i class="icon fa-solid fa-id-card" data-icon-key="accounts.section.identity" aria-hidden="true" draggable="false"></i></h3>
                        <div class="accounts-band-body">
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Account Name</span>
                            <input id="account-name-input" type="text" spellcheck="true" autocomplete="off" aria-label="Account Name" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Display Name</span>
                            <input id="account-display-input" type="text" spellcheck="true" autocomplete="off" aria-label="Display Name" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Email Address</span>
                            <input id="account-email-input" type="email" spellcheck="false" autocomplete="off" placeholder="you@example.com" aria-label="Email Address" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Group Name</span>
                            <input id="account-group-input" type="text" spellcheck="true" autocomplete="off" aria-label="Group Name" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Organization</span>
                            <input id="account-org-input" type="text" spellcheck="true" autocomplete="off" aria-label="Organization" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Reply Address</span>
                            <input id="account-reply-input" type="email" spellcheck="false" autocomplete="off" aria-label="Reply Address" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Signature</span>
                            <select id="account-signature-input" aria-label="Signature"></select>
                          </div>
                        </div>
                      </section>
                      <section class="accounts-band" data-group="server">
                        <h3 class="accounts-spine" data-pav-tip-anchor=".icon" data-pav-tip="Server" aria-label="Server"><i class="icon fa-solid fa-server" data-icon-key="accounts.section.server" aria-hidden="true" draggable="false"></i></h3>
                        <div class="accounts-band-body">
                          <div class="accounts-row">
                            ${accountToggle("account-session-on", "JMAP Session enabled")}
                            <span class="accounts-label">JMAP Session</span>
                            <div class="accounts-server-fields">
                              <input id="account-session-url-input" type="url" spellcheck="false" autocomplete="off" placeholder="https://example.com/.well-known/jmap" aria-label="JMAP Session URL" />
                              <input id="account-session-port" class="accounts-port" type="number" min="1" max="65535" inputmode="numeric" aria-label="JMAP Session port" placeholder="443" />
                              <select id="account-session-kind" aria-label="JMAP Session connection" disabled><option value="url" selected>URL</option></select>
                            </div>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-api-on", "JMAP API enabled")}
                            <span class="accounts-label">JMAP API</span>
                            <div class="accounts-server-fields">
                              <input id="account-api-url-input" type="url" spellcheck="false" autocomplete="off" placeholder="https://jmap.example.com/jmap/" aria-label="JMAP API URL" />
                              <input id="account-api-port" class="accounts-port" type="number" min="1" max="65535" inputmode="numeric" aria-label="JMAP API port" placeholder="443" />
                              <select id="account-api-kind" aria-label="JMAP API connection" disabled><option value="url" selected>URL</option></select>
                            </div>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-imap-on", "IMAP Server enabled")}
                            <span class="accounts-label">IMAP Server</span>
                            <div class="accounts-server-fields">
                              <input id="account-imap-host" type="text" spellcheck="false" autocomplete="off" placeholder="imap.example.com" aria-label="IMAP server" />
                              <input id="account-imap-port" class="accounts-port" type="number" min="1" max="65535" inputmode="numeric" aria-label="IMAP port" placeholder="993" />
                              <select id="account-imap-security" aria-label="IMAP security">
                                <option value="ssl">SSL</option>
                                <option value="starttls">STARTTLS</option>
                              </select>
                            </div>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-smtp-on", "SMTP Server enabled")}
                            <span class="accounts-label">SMTP Server</span>
                            <div class="accounts-server-fields">
                              <input id="account-smtp-host" type="text" spellcheck="false" autocomplete="off" placeholder="smtp.example.com" aria-label="SMTP server" />
                              <input id="account-smtp-port" class="accounts-port" type="number" min="1" max="65535" inputmode="numeric" aria-label="SMTP port" placeholder="465" />
                              <select id="account-smtp-security" aria-label="SMTP security">
                                <option value="ssl">SSL</option>
                                <option value="starttls">STARTTLS</option>
                              </select>
                            </div>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-ca-on", "CA File enabled")}
                            <span class="accounts-label">CA File</span>
                            <div class="accounts-server-fields">
                              <input id="account-ca-file-input" type="text" spellcheck="false" autocomplete="off" placeholder="/path/to/ca.pem" aria-label="CA file" />
                              <button type="button" id="account-ca-browse">Browse</button>
                              <span></span>
                            </div>
                          </div>
                        </div>
                      </section>
                      <section class="accounts-band" data-group="credentials">
                        <h3 class="accounts-spine" data-pav-tip-anchor=".icon" data-pav-tip="Credentials" aria-label="Credentials"><i class="icon fa-solid fa-key" data-icon-key="accounts.section.credentials" aria-hidden="true" draggable="false"></i></h3>
                        <div class="accounts-band-body">
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Username</span>
                            <input id="account-username-input" type="text" spellcheck="false" autocomplete="off" aria-label="Username" />
                          </div>
                          <div class="accounts-row">
                            <span class="accounts-check"></span>
                            <span class="accounts-label">Password</span>
                            <input id="account-secret-input" type="password" autocomplete="new-password" aria-label="Password" />
                          </div>
                        </div>
                      </section>
                      <section class="accounts-band" data-group="services">
                        <h3 class="accounts-spine" data-pav-tip-anchor=".icon" data-pav-tip="Services" aria-label="Services"><i class="icon fa-solid fa-layer-group" data-icon-key="accounts.section.services" aria-hidden="true" draggable="false"></i></h3>
                        <div class="accounts-band-body">
                          <div class="accounts-row">
                            ${accountToggle("account-sync-mail", "Mail", "checked")}
                            <span class="accounts-label">Mail</span>
                            <span class="accounts-summary" id="account-mail-summary"></span>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-sync-contacts", "Contacts", "checked")}
                            <span class="accounts-label">Contacts</span>
                            <span class="accounts-summary" id="account-contacts-summary"></span>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-sync-calendars", "Calendars", "checked")}
                            <span class="accounts-label">Calendars</span>
                            <span class="accounts-summary" id="account-calendars-summary"></span>
                          </div>
                          <div class="accounts-row">
                            ${accountToggle("account-sync-files", "Files", "checked")}
                            <span class="accounts-label">Files</span>
                            <span class="accounts-summary" id="account-files-summary"></span>
                          </div>
                        </div>
                      </section>
                      <div class="accounts-feedback" role="status"><span id="account-test-status" class="accounts-test-status"></span><span id="account-url-note" class="accounts-test-status"></span><span id="account-detect-status" class="accounts-test-status"></span><span id="account-detect-error" class="accounts-error"></span><span id="account-test-error" class="accounts-error"></span><span id="account-test-capabilities" class="accounts-capabilities"></span></div>
                    </form>
                  </div>
                  <div class="button-bar pav-module-footer" id="accounts-detail-footer" role="toolbar" aria-label="Account actions"></div>
                </div>
              </div>
            </div>
          </div>
        </div>
        <div class="panel" id="panel-activity" role="tabpanel" hidden>
          <div class="button-bar log-topbar" role="toolbar" aria-label="Log tools">
            <button type="button" id="activity-filter-toggle" class="pav-filter-chevron help-filter-chevron" aria-label="Toggle filter panel" aria-pressed="false" data-pav-tip="Toggle filter panel" data-pav-tip-side="left">
              <span class="pav-filter-caret" aria-hidden="true">
                <i class="icon fa-solid fa-chevron-right" data-icon-key="ui.disclosure" data-icon-definition="fa-solid fa-chevron-right" aria-hidden="true"></i>
              </span>
            </button>
            <div class="help-filter-separator" aria-hidden="true"></div>
            <div class="log-switch" role="tablist" aria-label="Activity views">
              <button type="button" role="tab" data-activity-view="activity" aria-selected="false">Activities</button>
              <button type="button" role="tab" data-activity-view="log" aria-selected="true">Logs</button>
              <button type="button" role="tab" data-activity-view="watchdog" aria-selected="false">Watchdogs</button>
            </div>
            <span class="log-bar-spacer"></span>
            <button type="button" class="help-jump" data-help-page="activity" data-help-section="views" aria-label="Help for Activity">
              <i class="icon fa-solid fa-circle-question fa-fw" aria-hidden="true"></i>
            </button>
          </div>
          <div class="button-bar log-options" role="toolbar" aria-label="View options"></div>
          <div class="activity-body">
            <div class="pav-filter-panel" id="activity-filter-panel" data-activity-filter="activity" aria-hidden="true"></div>
            <div class="pav-filter-panel" id="log-filter-panel" data-activity-filter="log" aria-hidden="true"></div>
            <div class="pav-filter-panel" id="watchdog-filter-panel" data-activity-filter="watchdog" aria-hidden="true"></div>
            <div class="log-pane" data-activity-pane="activity" hidden></div>
            <div class="log-pane" data-activity-pane="log"></div>
            <div class="log-pane" data-activity-pane="watchdog" hidden></div>
          </div>
        </div>
        <div class="panel help-panel" id="panel-help" role="tabpanel" hidden>
          <div class="button-bar help-bar pav-module-toolbar" id="help-toolbar" role="toolbar" aria-label="Help">
            <button type="button" id="isolation-test" hidden>Show isolation test</button>
            <button type="button" id="demo-activity" hidden>Run demo activity</button>
            <button type="button" id="open-test-tab" hidden>Open test tab</button>
          </div>
          <div class="help-content split">
            <div class="help-filter-panel pav-filter-panel" id="help-filter-panel" aria-hidden="true"></div>
            <div class="pane pane-list help-index" id="help-index"></div>
            <button type="button" class="split-resize" data-split="help" aria-label="Resize help panes"></button>
            <div class="pane pane-detail help-article" id="help-article" tabindex="-1"></div>
          </div>
           <div class="button-bar pav-module-footer help-toolbar-bottom" id="help-toolbar-bottom" role="toolbar" aria-label="Help actions">
          </div>
        </div>
      </div>
    </div>`;
