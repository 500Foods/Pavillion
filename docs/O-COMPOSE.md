# O — COMPOSE

**Status:** O-1 complete (step 69, 2026-12-25). Andrew accepted the window the same day. Scoped 2026-10-16 from plan §5.8, §6.7–§6.11, §10, §12.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

Drafts, the composer, identities, quoting, attachments, signatures, the outbox and sending, and `mailto:`. Nothing sends without an explicit Send by the user (or a CLI `send` with the `send` scope, [V-CLI.md](V-CLI.md)).

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| O-1 | Draft model: `draft.new`, local autosave, server save to Drafts | Medium | Done |
| O-2 | Composer frame: SunEditor in a sandboxed page, plain-text mode | Hard | In progress |
| O-3 | Identities, reply/reply-all/forward, quoting, address autocomplete | Medium | Not started |
| O-4 | Attachments, inline images, HTML signatures with `cid:` images | Medium | Not started |
| O-5 | Outbox and sending: MIME build, upload, `EmailSubmission/set`, undo send, retry | Hard | Not started |
| O-6 | `mailto:` and one window per workdir | Medium | Not started |

Kind: **Easy** is one module and a test. **Medium** crosses one boundary. **Hard** is a security boundary or the first irreversible network action.

## How a session works

1. Read Resume in [PAVILLION_PLAN.md](../PAVILLION_PLAN.md), the Status column above, and the previous phase's Status, Accomplished, Lessons learned, and Handoff.
2. Re-read only this phase: Goal, Entry gate, Work items, Done means, Exit gate. Open the lock section this phase cites.
3. Ask the qualifying questions. Wait for approval before editing source.
4. Do this phase only. Check a work item `[x]` only after its check has passed. Defer with `[~]`, one line, and the phase it moves to.
5. Before marking complete, write Status, Accomplished, Lessons learned, and Handoff, update the Status column here and in the index, and append the Working log. Before that, update `ui/src/help/pages.js` for what this phase changed: augment, replace, fix, or extend the user page, or add a Developer section when the user page has nothing new. Then stop.
6. A sitting that ends early sets Status to **in progress**, names the last finished work item, and leaves the rest unchecked.

Leave Accomplished, Lessons learned, and Handoff off a phase that has not started. Send tests go to the Stalwart container or to Andrew's dedicated test mailbox only (`PAVILLION_IT=1`), never to real recipients.

## Lock

### Drafts

- A draft is `{ id, accountId, identityId, mode: "new"|"reply"|"reply_all"|"forward"|"forward_attach", sourceId?, to[], cc[], bcc[], replyTo[], subject, html?, text, format: "html"|"plain", attachments[], inReplyTo?, references[], updatedMs }`. `replyTo` is the draft's Reply-To list. A missing `replyTo` on an old row is an empty list. `format` is the draft's compose format. A missing `format` on an old row is `html`. A draft keeps both `html` and `text`. Switching format is not offered on the composer (Andrew, 2026-12-25, O-2).
- Autosave locally (`draft_local`) every 5 s while changed and on blur; save to the server Drafts mailbox every 30 s and on close (`Email/set` create with `$draft` and `$seen`, destroying the previous server draft id, which is how JMAP "replaces" a draft). A draft survives an app kill.
- Closing a composer tab with unsaved changes saves first; there is no "discard changes?" prompt unless the save fails. Discard is an explicit button with undo.
- Tab-bar close on a composer tab does the same Save and Close step: write the draft, then close the tab (Andrew, 2026-12-25).
- O-1 (Andrew, 2026-12-25). Compose sits on the Mail nav header after the three folder buttons (`mail.nav.compose`, `fa-pen-to-square`). The placeholder composer tab has From, Reply-To, To, Cc, Bcc, Subject, and a textarea body. Labels sit in a left column sized to the longest caption, left-justified, each with its registry icon, and stay on one line. Each label is centered vertically against its field. The editors sit on the right. From is a dropdown of identities by email address for this draft; changing it writes `identityId`. Settings → Composer still holds the default From for a new draft. Reply-To, To, Cc, and Bcc are address fields. A usable address followed by space, Tab, or Enter becomes a pill with an × to remove it. A pill can be dragged onto another of those four fields. Lookups stay later (O-3). Validation is a regex for a usable mailbox: a local part, `@`, and a domain with at least one dot. `Name <user@example.com>` is accepted and stored as that address. An address that fails the regex stays in the field. The body fills the space under the header. The header and the body each have their own zoom (`composeHeader`, `composeBody`). Ctrl+wheel anywhere in the header changes Composer header; Ctrl+wheel on the body changes Composer body. The composer footer is a Button bars toolbar. Discard sits on the left with a trash icon. Save, Save and Close, and Send sit on the right, each with its icon. Save writes the draft and leaves the tab open. Save and Close writes the draft and closes the tab. Tab-bar close on that composer does the same Save and Close step. Send stays disabled until O-5. A click on a `$draft` row opens that composer tab. Opening Drafts, or bringing the Mail tab forward, shows the folder list and does not open a composer. A new composer tab opens from the Compose button on the Mail nav header. Clicking a tab activates that tab. Settings → Composer holds a dropdown of identities by email address; that choice is `preferences.default_identity` `{accountId, raId, id}`. A missing key uses the first identity of the first account. A new draft copies the chosen identity's stored Reply-To when that identity has one. After `kill -9`, the draft is in Drafts; opening that row reopens the composer with the saved text. Discard goes on the tab-bar undo stack. The agent may run `make dev` and the `kill -9` check. Reply and Forward stay O-3. `c` stays N-8. SunEditor stays O-2; when O-2 lands, the editor fills that same body space. The composer tab id is `mail:draft:<draftId>`.

### Composer isolation

- The composer edits quoted outside HTML, so it may not run in the main DOM (F Lock). It runs in its own page, `ui/compose.html` (a second Vite entry), loaded in `<iframe sandbox="allow-scripts">` (no `allow-same-origin`, so it has an opaque origin, no storage, and no IPC). The editor in that page is SunEditor, bundled by Vite into the frame, not loaded from a CDN. It talks to the parent only by `postMessage` with a fixed message schema (`init`, `content`, `command`, `ready`, `dirty`, `zoom`); the parent checks `event.source` is that frame and validates every message. Unknown types and a message whose `event.source` is not that frame are dropped.
- HTML going into the composer (quotes, signatures) passes the core sanitizer first. HTML coming out passes it again before it is saved or sent. Draft HTML uses compose mode: the same drop of script, handlers, and hostile URLs, without the mail `m-` class prefix, and keeping `data-se-value` and `data-se-type` so a math node can be edited again. Incoming quoted mail still uses the mail sanitizer.
- O-2 installs SunEditor 3.4.3. The toolbar matches the Reception set (Andrew, 2026-12-25): undo, redo, font, font size, block style, finder, bold, underline, italic, strike, font color, highlight, indent, outdent, align, list, table, link, image, video, math, and code view. Image and video stay on the toolbar and stay disabled until O-4. Code view edits the HTML source. A plain-text mode remains. The isolation checks do not wait on a smaller editor failing first. The editor fills the body space under the header, the same fill as the O-1 textarea. Composer body zoom applies to that editor. Ctrl+wheel inside the frame posts `zoom` to the parent. `Ctrl+S` and `Ctrl+Enter` inside the frame post `command`. Send stays disabled until O-5.
- KaTeX is bundled into the composer frame (Andrew, 2026-12-25). Math is saved as rendered HTML plus the TeX source on `data-se-value`. The recipient sees the rendered HTML. Reopening the draft restores the TeX from that attribute.
- SunEditor's 178 default icons are Settings → Icons rows, section Composer, keys `mail.compose.se.<name>`. The shipped default of each row is a Font Awesome Classic Solid glyph. The SunEditor SVG is a Wizard preset on that row. The parent paints each icon after the kit swap and posts the sanitized HTML into the frame. The frame does not load Font Awesome.
- Settings → Composer holds Default format, `preferences.mail.composeFormat`, `html` or `plain`, default `html` (O-Q2, Andrew, 2026-12-25). A new draft copies that setting onto `format`. Changing the setting does not change an open draft. There is no format toggle on the composer.
- **Scrollbar (2026-12-10).** SunEditor 3.4.3 is the current release. O-2 uses DIV mode, not the editor's iframe mode. In DIV mode the scrolling element is `.sun-editor .se-wrapper .se-wrapper-inner` (`overflow-y` and `overflow-x` are `auto`). `.se-wrapper` clips and does not scroll. Iframe mode scrolls `body.sun-editor-editable` and adds `allow-same-origin` even when a sandbox is set, so O-2 does not use it. O-2 calls `attachScrollbar` on `.se-wrapper-inner` inside the composer frame. Do not add OverlayScrollbars.
- Plain text or HTML default (`preferences.mail.composeFormat`, default HTML); text alternative generated from HTML on send. `pav_html_text` is that conversion.

### Identities and quoting

- Identity choice: the address the original was sent to, else the mailbox's account default, else `preferences.default_identity`. A picker shows all identities of all accounts, grouped by account number. Until O-3, a new draft uses `preferences.default_identity`. Settings → Composer edits that key (Andrew, 2026-12-25). The in-composer picker stays O-3.
- Reply quotes with the attribution line `On 2026-10-14 17:04, Name <addr> wrote:` in 24 h local time. Reply-all removes the user's own identities. Forward inline quotes with the header block; forward as attachment attaches the raw `.eml`. `In-Reply-To` and `References` are set; the subject gets one `Re:` or `Fwd:`.
- Autocomplete: contacts plus `recent_address` (filled from sent mail), ranked by frequency × recency, showing the account color ([S-CONTACTS.md](S-CONTACTS.md) S-4 adds contacts; O-3 starts with recents).

### Attachments and signatures

- Drag and drop or picker; files are copied to the draft's blob area. Warn over 20 MB total; refuse over the server's `maxSizeUpload`.
- Inline images get a `Content-ID` and `cid:` references and are sent as `multipart/related`.
- Signatures per identity: HTML and text alternatives, inline images stored locally and attached as `multipart/related` with `cid:` on send. Andrew's bots use cid images, so a signature with cid images must round-trip exactly. A signature is HTML from the user, so it is sanitized like mail and edited in the composer frame. JMAP `Identity` `htmlSignature` and `textSignature` are synced when the server has them; local wins when both exist and is pushed with `Identity/set`.

### Sending

- Outbox worker: build MIME with GMime (`core/src/mime_build.c`) by writing a `GMimeStreamFs` to a temp file, so attachments are streamed in from disk and never held whole. Upload that file to `uploadUrl` with the M streaming rule, `Email/import` into Drafts, then `EmailSubmission/set` with `onSuccessUpdateEmail` moving it to Sent and removing `$draft`. Status through `outbox.update`. A failed send stays in the outbox with a visible error and a Retry; nothing is dropped silently.
- Undo send: `preferences.mail.sendDelaySeconds` (default 10; 0 = off). The outbox item waits that long with an Undo toast before upload.
- Send later: `sendAt`. If the server advertises `FUTURERELEASE` in submission capabilities, use `HOLDUNTIL`; else the outbox holds it locally and the UI says "sends while Pavillion is running".
- Every sent message records `outbox.created_by` (`user` or a bot key name) and sets `local_marks.bot` for bot sends (V Lock).

### `mailto:` and single instance (was plan §12)

- `tauri-plugin-deep-link` registers `mailto:`; the desktop file declares `MimeType=x-scheme-handler/mailto;`; document `xdg-mime default com.500nodes.Pavillion.desktop x-scheme-handler/mailto`. The lock is the canonical workdir, the same hash the V Lock uses for the socket. A plugin that can only lock the app id is not used, because that would block a second directory. A second launch of the same workdir focuses that window and does not start a second core. A different workdir starts. `mailto:` with no directory goes to the default workdir only (`$HOME/.local/share/pavillion`) and does not pick another running instance. RFC 6068 parsing (to, cc, bcc, subject, body; never attachments).
- Single instance pulled forward (Andrew, 2026-10-19): `tauri-plugin-single-instance` (Apache-2.0 OR MIT) is in the shell now, ahead of O-6. Its identifier carries the workdir: the default workdir keeps `com.500nodes.pavillion`; any other workdir uses `com.500nodes.pavillion.w` plus the first 32 hex of the V Lock hash, so a different workdir still starts. On Linux the plugin gets an explicit D-Bus name (`dbus_id`) built from that id with each element sanitized, because D-Bus forbids an element that starts with a digit (`500nodes`): characters outside `[A-Za-z0-9_-]` become `_` and a leading digit gets a `_` prefix (`com._500nodes.pavillion`, plus `.w<hex>` for other workdirs). The Tauri identifier itself is unchanged. If the name is not valid or the plugin cannot start (no session bus), the shell logs one `WARN` and runs without it; it never stops the app, and the core profile lock still protects the data. A second launch of the same workdir prints one line to stderr, `Pavillion is already running for this profile; bringing it to the front.`, and exits 0 before starting a core; the running instance logs the second launch at `INFO` and unminimizes, shows, then focuses its main window, logging one `WARN` (never a crash) when a step fails or the window is missing (Andrew, 2026-10-19). A launch the plugin cannot catch but the profile lock refuses (`This profile is open in another Pavillion window.`) prints the same line, logs it at `INFO`, stops the core, and exits 0. Behind it, the core holds a profile lock ([B-CONFIG.md](B-CONFIG.md) Lock). O-6 keeps the `mailto:` forwarding: deep-link registration, RFC 6068 parsing, and handing the URL from the second launch's argv to the running window through this plugin's callback.

## O-1: Draft model

**Kind:** Medium
**Status:** Complete (2026-12-25, step 69). Andrew accepted the window the same day. `make test`: 332 Unity, 2 Rust, 716 Vitest, exit 0. The phase stamp is `0.85.0`. Andrew commits. The agent does not commit.

**Goal:** Drafts exist, autosave locally, and appear in the server's Drafts mailbox.

**Decided (Andrew, 2026-12-25), before any O-1 code:**

- Compose sits on the Mail nav header, next to the new-folder buttons.
- The placeholder composer shows From, Reply-To, To, Cc, Bcc, Subject, and a textarea body that fills the remaining space.
- Header labels sit in a left column sized to the longest caption, left-justified, with icons, and stay on one line. Each label is centered vertically against its field. Address fields turn a usable address into a pill on space, Tab, or Enter.
- The composer footer is a Button bars toolbar: Discard on the left; Save, Save and Close, and Send on the right. Send stays disabled until O-5.
- The header and the body each have their own zoom. Ctrl+wheel in the header changes Composer header.
- A click on a `$draft` row opens the composer tab. Opening Drafts, or clicking the Mail tab, shows Mail home and does not open a composer. Tab-bar close on a composer does Save and Close.
- Settings → Composer has a dropdown of identities by email address. That choice is the default From for a new draft.
- After relaunch, the draft is in Drafts; opening that row reopens the composer with the saved text.
- Discard uses tab-bar Undo, the same as N-5 mail actions.
- The agent may run `make dev` and the `kill -9` check.

**Entry gate:** M-7 complete.

**Work items:**

- [x] `core/src/draft.c`: `draft.new`, `draft.save`, `draft.discard`, `draft.get`; `draft_local` rows; server save on the 30 s timer and on close through the M-6 op queue. This phase registers op kinds `draft.save` (`Email/set` create plus destroy of the previous draft version) and `draft.destroy` with `pav_op_register`.
- [x] Open a draft from Drafts reopens it in a composer tab (plain `<textarea>` placeholder until O-2).
- [x] Unity: `test_draft_new_reply_sets_headers`, `test_draft_local_autosave`, `test_draft_server_replace_destroys_old`, `test_draft_survives_restart`.

**Done means:** A draft typed in the placeholder survives `kill -9` and shows in another client's Drafts.

**Exit gate:** `make test` exits 0. In `make dev`, type a draft, `kill -9`, relaunch, it is there; the container's Drafts has it.

**Accomplished:** Drafts exist, autosave locally, and appear in the server's Drafts mailbox. Compose sits on the Mail nav header. The placeholder composer has From, Reply-To, To, Cc, Bcc, Subject, and a textarea that fills the remaining space. Header labels sit left, sized to the longest caption, with icons, and stay on one line. A usable address becomes a pill on Space, Tab, or Enter. The footer is Discard on the left, and Save, Save and Close, and Send on the right. Send stays disabled until O-5. Tab-bar close does Save and Close. A click on a `$draft` row opens that composer. Opening Drafts, or the Mail tab, shows Mail home. Settings → Composer chooses the default From by email address. After `kill -9`, the draft is in Drafts and opening that row reopens the composer. Discard uses tab-bar Undo. `draft.new`, `draft.save`, `draft.discard`, and `draft.get` are real.

Andrew accepted the window on 2026-12-25. `PAVILLION_API_VERSION` stays 3. `make test`: 332 Unity, 2 Rust, 716 Vitest, exit 0.

**Lessons learned:**

- Opening Drafts, or bringing the Mail tab forward, auto-selected the first row. That selection opened the composer and hid the folder list. A `$draft` row opens the composer on click. Auto-select only shows the row.
- Tab-bar close on a composer is Save and Close. Clicking a tab activates that tab and does not open another.
- Blur cleared `dirty`, so the 30 s server save did not run. Server save uses `needsServer`.
- Identity pick ordered by email put `Alice@a2` ahead of `Andrew@a1`. The default From is the chosen identity, not the first address alphabetically.
- The composer footer is a Button bars toolbar. Ctrl+wheel over it changes Button bars.
- A Features boot can hit the 5 s timeout while `pavillion-mini` is open. Isolation passed, and the rerun passed. Do not raise the timeout to hide that load.
- `pavillion-mini` was left running. The agent did not kill it.

**Handoff:** O-1 is complete (2026-12-25, step 69). Andrew accepted the window the same day. The index names O-2 next (step 70, this file). O-2 was not started. Its entry gate is O-1 complete. The composer placeholder is a plain `<textarea>` until O-2. O-2 adds SunEditor in `ui/compose.html`, a sandboxed `allow-scripts` frame, and the message schema. The editor fills the same body space. Image stays O-4. Send stays O-5. The next sitting reads O-2, the O Lock composer-isolation rules, the F Lock, and those API headings, then asks the qualifying questions and waits before editing source. Do not start O-2, O-3, or N-8 in that sitting. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.85.0`. The newest green three-job CI is on `0e1848c`, run [51741549959](https://github.com/500Foods/Pavillion/actions/runs/51741549959): fedora, macos-core, windows-core. The uncommitted O-1 work is not on CI. Andrew commits. The agent does not commit. Do not start O-2 in this sitting.

## O-2: Composer frame

**Kind:** Hard
**Status:** In progress (2026-12-25, step 70). Last finished work item: none. Andrew answered the qualifying questions the same day. The agent does not commit.

**Goal:** A rich composer that cannot reach the app even if quoted HTML were hostile.

**Decided (Andrew, 2026-12-25), before any O-2 code:**

- Default compose format is HTML (O-Q2).
- Toolbar matches 500-Courses-Reception: undo, redo, font, font size, block style, finder, bold, underline, italic, strike, font color, highlight, indent, outdent, align, list, table, link, image, video, math, and code view.
- Image and video stay visible and stay disabled until O-4.
- KaTeX is bundled in the frame. Saved math is rendered HTML plus TeX on `data-se-value`.
- All 178 SunEditor icons go into Settings → Icons. Shipped defaults are Classic Solid. Each SunEditor SVG is a Wizard preset on that row.
- Settings → Composer holds HTML or plain text. A new draft copies that setting. An open draft keeps the format it already has. There is no toggle on the composer. A draft keeps both HTML and text copies.
- The isolation check pastes the hostile corpus into a new draft. Reply stays O-3.
- The agent may run `make build` and `make dev`. Leave `pavillion-mini` alone.

**Entry gate:** O-1 complete.

**Work items:**

- [ ] Add `suneditor` and `katex`. `ui/compose.html` and `ui/src/compose/frame.js` (SunEditor and KaTeX, bundled into the frame), the message schema, and `ui/src/compose/host.js` in the parent. Record the gzipped size of `ui/dist` in Accomplished. The size is a record. It is not a reason to drop SunEditor.
- [ ] Verify in `make build`: the frame's origin is opaque, `__TAURI__` and `__TAURI_INTERNALS__` are undefined, `parent.document` throws, and the frame's script is a bundled file, not inline.
- [ ] Toolbar: the Lock's Reception set. Image and video stay disabled until O-4. All 178 SunEditor icons are Settings → Icons rows with Classic Solid defaults and SVG presets.
- [ ] Plain-text mode from Settings → Composer (HTML to text conversion in the core). A new draft copies `preferences.mail.composeFormat`. An open draft keeps its format. Both copies stay on the draft.
- [ ] `Ctrl+S` saves, `Ctrl+Enter` sends (O-5; until then disabled).
- [ ] Vitest: message schema validation rejects unknown types and wrong sources.

**Done means:** A composer tab edits rich text, saves drafts, and passes the isolation checks.

**Exit gate:** `make test` exits 0. In `make build`, paste the hostile corpus into a new draft; nothing executes, the checks hold, the draft saves.

## O-3: Identities, reply, forward, autocomplete

**Kind:** Medium
**Status:** Not started.

**Goal:** Replies and forwards are correct and come from the right identity.

**Entry gate:** O-2 complete.

**Work items:**

- [ ] Identity selection per the Lock, with the picker; Unity `test_identity_choice_order` over fixtures.
- [ ] Reply, reply-all, forward inline, forward as attachment; attribution in 24 h; headers per the Lock. Unity: `test_reply_all_removes_self`, `test_subject_prefix_once`, `test_attribution_24h_vancouver`.
- [ ] `recent_address` filled from sent mail and from M-4 Sent sync; `contact.autocomplete` returns recents (contacts added in S-4).
- [ ] Recipient chips: text only, paste of many addresses, validation.

**Done means:** A reply-all to a message sent to an alias comes from that alias and excludes the user.

**Exit gate:** `make test` exits 0. In `make build`, reply to messages received on three identities; the From is right each time.

## O-4: Attachments, inline images, signatures

**Kind:** Medium
**Status:** Not started.

**Goal:** Files and inline images attach correctly, and cid signatures round-trip.

**Entry gate:** O-3 complete.

**Work items:**

- [ ] `draft.attach {draftId, path, inline}`, drag and drop into the composer (host file drop routed to the composer tab), picker, removal, size warnings.
- [ ] Inline images in the editor as `pav-blob` previews mapped to `cid:` on save.
- [ ] `signature.list`, `signature.set`; Settings → Accounts → Mail → Signature page using the composer frame; insertion on new, reply, and forward per identity; `Identity/set` sync.
- [ ] Unity: `test_build_multipart_related_with_cid`, `test_signature_cid_roundtrip`.

**Done means:** A signature with a cid logo appears intact at the recipient.

**Exit gate:** `make test` exits 0. Inspect the built MIME of a message with the signature: the logo is a `multipart/related` part whose `Content-ID` matches the `cid:` in the HTML. (The real send-to-container check is part of O-5's exit gate.)

## O-5: Outbox and sending

**Kind:** Hard
**Status:** Not started.

**Goal:** Messages send reliably from any identity, with undo, retry, and visible failure.

**Entry gate:** O-4 complete.

**Work items:**

- [ ] `core/src/mime_build.c` (GMime), `core/src/outbox.c`: the Lock's pipeline, `draft.send {draftId, sendAt?}` (enqueues a final `draft.save` op, then hands the draft to the outbox; the outbox is a separate durable pipeline, not an op kind), `outbox.list`, `outbox.retry`, events `outbox.update`, activity `send`.
- [ ] Undo send delay and toast; send later with `FUTURERELEASE` or local hold.
- [ ] Failure states shown in the composer tab and in an Outbox view in the Mail nav.
- [ ] Wire H-3's "Email this log" to create a draft with the log attached.
- [ ] Unity on fixtures: `test_outbox_pipeline_calls_in_order`, `test_outbox_failure_kept_and_retryable`, `test_undo_send_cancels`, `test_send_later_uses_holduntil`, `test_outbox_100mb_attachment_flat_memory` (the MIME build and upload of a 100 MB attachment keep peak RSS growth under 8 MB).

**Done means:** Send from three identities on two tenants; recipients see the correct From, threading headers, and the cid signature; a failed send is visible and retryable (plan P2 acceptance).

**Exit gate:** `make test` exits 0. `PAVILLION_IT=1` send-to-self from three identities succeeds, and the message with the cid signature shows the logo inline (carried over from O-4); with the fixture forcing a 500 on submission, the outbox shows the failure and Retry succeeds after the fixture recovers.

## O-6: `mailto:` and single instance

**Kind:** Medium
**Status:** Not started.

**Goal:** Clicking a `mailto:` link anywhere on the desktop opens a composer in the default workdir's app.

**Entry gate:** O-5 complete.

**Work items:**

- [ ] `tauri-plugin-deep-link`; RFC 6068 parser in the core (`mailto.parse`) with Unity tests; `app.mailto` event opens a composer in the default-workdir instance. The lock id is the workdir hash from the V Lock. `tauri-plugin-single-instance` is already in, with the workdir hash in its identifier (Lock); O-6 forwards the `mailto:` argv through its callback.
- [ ] The desktop file entry and the `xdg-mime` note in [W-SHIP.md](W-SHIP.md).
- [x] A second plain launch of the same workdir focuses that window instead of starting a second core. A different workdir starts. The CLI never reaches this path (V Lock). Pulled forward 2026-10-19 (Lock, single instance); O-6 adds only the `mailto:` hand-off in the plugin callback.

**Done means:** `xdg-open 'mailto:someone@example.com?subject=Hi'` opens a composer with those fields.

**Exit gate:** `make test` exits 0. With the built binary registered, the `xdg-open` call opens the composer in the default workdir's app. A second launch of that workdir focuses the window. A second workdir starts its own window.

## Open questions for Andrew

- O-Q1. Undo-send delay: default 10 seconds, or off?
- O-Q2. Answered 2026-12-25 by Andrew: default compose format is HTML.

## Working log

- 2026-10-16 Opened from plan §5.8, §6.7–§6.11, §10, §12. Decisions: the composer runs in a sandboxed `allow-scripts` page (resolving SunEditor against the F Lock), sanitize in and out, undo send and send later, draft replace by destroy-and-create, signatures sanitized and synced with `Identity/set`, `mailto:` parsed in the core.
- 2026-10-16 The outbox builds MIME to a file with GMime streams and uploads it with curl's read callback, with a flat-memory test.
- 2026-10-18 O-6 is one window per canonical workdir, not one window per user. `mailto:` with no directory goes to the default workdir. The app-id single-instance plugin is not the lock. No phase was started.
- 2026-10-16 Andrew restored SunEditor as the O-2 composer. It still runs in the sandboxed frame. Isolation is unchanged. A plain-text mode remains.
- 2026-12-10 Not a phase. The scrollbar sidequest records the SunEditor 3.4.3 attach point (`.se-wrapper-inner`, DIV mode). O-2 was not started. The package was not installed.
- 2026-10-19 Single instance pulled forward ahead of O-6 (Andrew): `tauri-plugin-single-instance` with a per-workdir identifier, plus the core profile lock in B. O-6 keeps the `mailto:` forwarding. O-6 is still Not started.
- 2026-10-19 Regression fix: D-Bus rejected `com.500nodes.pavillion` ("Invalid well-known name") and the app panicked at start. The plugin now gets a sanitized `dbus_id`, and a plugin that cannot start is a WARN, not a crash.
- 2026-12-25 O-1 in progress, step 69. Andrew chose nav-header Compose, To/Cc/Bcc/Subject and a textarea, click on a `$draft` row opens the composer, Settings → Composer for the default From, Drafts after relaunch, tab-bar undo for Discard, and the agent may run `make dev` and `kill -9`. The O Lock, the J Lock, the B Lock, the D Lock, the N Lock, and the API headings were written first. Stamp stays `0.84.0`. The agent does not commit.
- 2026-12-25 O-1 still in progress. Work items checked. `make test`: 332 Unity, 2 Rust, 710 Vitest, exit 0. In `make dev` on a temporary workdir with `andrew@test-a.local`, a typed draft survived `kill -9`; relaunch opened that Drafts row in the composer with the saved To, Subject, and body. The container Drafts mailbox held the same `$draft` message. Status stays in progress until Andrew accepts the window. Stamp stays `0.84.0`. The agent does not commit.
- 2026-12-25 O-1 still in progress. Andrew asked for a separate header zoom, a body that fills the remaining space, From and Reply-To fields, a label column with icons, and address pills. The O Lock, the D Lock, the B Lock, and the API headings were written first. O-2 was not started. `make test`: 332 Unity, 2 Rust, 712 Vitest, exit 0. In `make dev` on `/tmp/pavillion-o1`, Compose opened From, Reply-To, To, Cc, Bcc, and Subject; `user@example.com` became a pill; Ctrl+wheel on the header and the body changed Composer header and Composer body separately. Status stays in progress until Andrew accepts the window. Stamp stays `0.84.0`. The agent does not commit.
- 2026-12-25 O-1 still in progress. Andrew asked for left-aligned autosized captions, more padding inside address pills, and a composer footer with Discard, Save, Save and Close, and Send. The send review panel is not in the Lock; sending is O-5. The O Lock was written first. `make test`: 332 Unity, 2 Rust, 713 Vitest, exit 0. In `make dev` on `/tmp/pavillion-o1`, the captions sat left on one line and centered against their fields; `user@example.com` became a pill; the footer showed Discard on the left and Save, Save and Close, and Send on the right, with Send disabled. Status stays in progress until Andrew accepts the window. Stamp stays `0.84.0`. The agent does not commit.
- 2026-12-25 O-1 still in progress. Andrew asked that tab-bar close save and close a draft, and that Drafts and the Mail tab show Mail home instead of jumping to the composer. The O Lock, the N Lock, and the J Lock were written first. `make test`: 332 Unity, 2 Rust, 716 Vitest, exit 0. In `make dev` on `/tmp/pavillion-o1`, Drafts showed the folder list, the Mail tab stayed on Mail home, a draft row opened the composer, and tab-bar close closed that composer. Status stays in progress until Andrew accepts the window. Stamp stays `0.84.0`. The agent does not commit.
- 2026-12-25 O-1 complete, step 69. Andrew accepted the window. Stamp `0.85.0`. `make test`: 332 Unity, 2 Rust, 716 Vitest, exit 0. O-2 was not started. The agent does not commit.
- 2026-12-25 O-2 in progress, step 70. Andrew chose HTML as the default format, the Reception toolbar with KaTeX and code view, image and video disabled until O-4, all 178 SunEditor icons in Settings → Icons with Classic Solid defaults and SVG presets, Settings → Composer for format, both HTML and text kept, hostile corpus pasted into a new draft, and the agent may run `make build` and `make dev`. The O Lock, the F Lock, the D Lock, the B Lock, the J Lock, the N Lock, and the API headings were written first. Stamp stays `0.85.0`. The agent does not commit.
