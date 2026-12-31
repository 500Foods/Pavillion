# B — CONFIG

**Status:** B-5 complete (2026-10-14). No further phase in this document. The index names the next phase.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

The working directory, `Pavillion.json`, and profile files. The loader is C, called from the core. The shell never reads these files.

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| B-1 | Parse the index and a profile | Easy | Complete |
| B-2 | First-run files | Easy | Complete |
| B-3 | Scan, kind, and a broken active profile | Medium | Complete |
| B-4 | Paths and file modes | Medium | Complete |
| B-5 | An unknown engine is an error | Easy | Complete |

Kind: **Easy** is one module and a Unity test. **Medium** is the filesystem rules. **Hard** is unused in this document.

## How a session works

1. Read Resume in `PAVILLION_PLAN.md`, the Status column above, and the previous phase's Status, Accomplished, Lessons learned, and Handoff.
2. Re-read only this phase: Goal, Work items, Done means, Exit gate. Open the lock below when the phase cites it.
3. Ask the qualifying questions. Wait for approval before editing source.
4. Do this phase only. Check a work item `[x]` only after its check has passed. Defer with `[~]`, one line, and the phase it moves to.
5. Before marking complete, write Status, Accomplished, Lessons learned, and Handoff, and append the Working log. Before that, update `ui/src/help/pages.js` for what this phase changed: augment, replace, fix, or extend the user page, or add a Developer section when the user page has nothing new. Then stop.
6. A sitting that ends early sets Status to **in progress**, names the last finished work item, and leaves the rest unchecked.

Leave Accomplished, Lessons learned, and Handoff off a phase that has not started.

## Lock

This lock is the contract for every phase below. A phase that needs a field added stops and asks. It does not invent one.

### Layout

```
<workdir>/
  Pavillion.json
  profiles/
    default.json
  logs/
    default.log
  default.sqlite
  blobs/
    default/
  cache/
    default/
```

From H-4 ([H-LOGGING.md](H-LOGGING.md) Lock, written 2026-10-19): there is no `logs/` directory and no log file. Each profile's log is a SQLite database next to its store, named `<profile id>.log.db` (`default.log.db` beside `default.sqlite`), mode `0600`. H-4 deletes the old `logs/` files (`<id>.log`, `<id>.log.1`, `pavillion.log`) and the `logs/` directory at attach, without importing them. The `logs` key names that path (Andrew, 2026-10-19): from H-4 it is `<profile id>.log.db`, and an old profile whose `logs` names a `.log` file is rewritten once on load, schema still 1. H-4 also adds `preferences.log_max_mb`, an integer from 1 to 100 (default 10), the size cap of `log.db` ([H-LOGGING.md](H-LOGGING.md) Lock, Retention). `preferences.log_levels` (H-Q2) was dropped on 2026-10-19.

Profile lock (Andrew, 2026-10-19): at attach the core takes a non-blocking exclusive lock on `<profile file>.lock` beside the profile (`profiles/default.json.lock`), mode `0600`: `flock(LOCK_EX|LOCK_NB)` on POSIX, `LockFileEx` on Windows. If the lock is held the attach fails with `This profile is open in another Pavillion window.` and boot publishes that as the error state; nothing in the profile, store, or `log.db` is opened. The lock is released at detach and at shutdown, and the OS drops it if the process dies. The file is never deleted and holds no data. The profile scan skips `*.json.lock` silently. This guards the data even when two processes get past the shell's single-instance check.

`Pavillion.json` is the index. It is never a profile. The scan looks in `profile_dir`, default `profiles` under the working directory. A relative `profile_dir` resolves against the working directory. An absolute one is used as given.

A file is a profile when it ends in `.json`, is not the index, and contains `"kind": "pavillion-profile"`. Anything else is ignored and logged at `warn`. The `id` must match the filename without `.json`. A mismatch is logged and that file is skipped.

### Index

The app writes this on first run. Unknown keys are preserved on a later rewrite.

```json
{
  "kind": "pavillion-index",
  "schema": 1,
  "active": "default.json",
  "profile_dir": "profiles",
  "log_level": "info",
  "next_account_number": 1
}
```

`log_level` is `error`, `warn`, `info`, `debug`, or `trace`. Default `info`. It lives on the index. From H-4 it is only the Log view's default level filter; every level is captured ([H-LOGGING.md](H-LOGGING.md) Lock, Levels).

`next_account_number` is the next account number to assign, starting at `1`. It is written by `account.add` and never reset, so numbers are never reused. A missing key defaults to `1` on read.

`themes_folder` is optional and is omitted on first run. Absent or empty means `*.theme` files sit in the working directory beside this index. A relative path resolves against the working directory. An absolute path is stored as the user typed it. The folder is one level, shared by every profile in that working directory. The page does not read the index. D-6 sets the key through `themes.folder.set` and clears it when the field is empty. A missing folder does not fail startup. Unknown keys, including this one, survive a rewrite.

When the index is absent, create it and create `profiles/default.json`. When the index exists and `active` is missing or broken, start in state `error`. Do not invent a replacement profile.

### Profile

One profile is loaded for the life of the process. Switching is a restart. Schema 1:

```json
{
  "kind": "pavillion-profile",
  "schema": 1,
  "id": "default",
  "name": "Default",
  "storage": {
    "engine": "sqlite",
    "path": "default.sqlite"
  },
  "logs": "default.log.db",
  "blobs": "blobs/default",
  "cache": "cache/default",
  "accounts": [],
  "preferences": {
    "timezone": "America/Vancouver",
    "week_start": "monday",
    "time_format": "24h",
    "theme": "system",
    "density": "comfortable",
    "zoom": { "shell": 1 },
    "cache": { "bodiesMb": 2048, "blobsMb": 4096, "listRows": 10000, "inlineMb": 2 },
    "window": {
      "maximized": false,
      "width": 1200,
      "height": 800,
      "x": null,
      "y": null,
      "chrome": "system"
    }
  }
}
```

Relative paths are under the working directory. A path beginning with `/` is absolute. `storage.engine` defaults to `sqlite`. `storage.connection` is present only for another engine, and it holds no password. Message bodies stay files under `blobs` for every engine.

`preferences.ui.zoom` is an object of panel id to a scale. Schema 1 has `shell`, `navButtons`, `navBody`, `mailList`, `contactsList`, `mailDetail`, `mailWrapper`, `mailPlain`, `mailAttachments`, `mailHeader`, `mailSource`, `composeHeader`, `composeBody`, `log`, `helpIndex`, `helpContent`, `filters`, `tables`, `details`, and `settings`. `contactsList` is Contacts list (Andrew, 2026-12-30). A missing `contactsList` starts at 1. `mailDetail` is the Message tab, and Translate uses that same row. `mailWrapper` is Message Wrapper (Andrew, 2026-12-23). `composeHeader` is Composer header and `composeBody` is Composer body (Andrew, 2026-12-25). A missing `mailPlain`, `mailAttachments`, `mailHeader`, or `mailSource` copies `mailDetail` once (Andrew, 2026-12-20). A missing `mailWrapper`, `composeHeader`, or `composeBody` starts at 1. On 2026-10-20 K-Q14 stored `accountsTable` and `accountsForm`. On 2026-10-28 a missing `tables` copies `accountsTable`, and a missing `details` copies `accountsForm`, and both old keys are then dropped. On 2026-10-30 a missing `filters` copies `helpFilter`, and `helpFilter` is then dropped. On 2026-12-21 the filter strip follows Button bars. A saved `filters` is kept and unused. Settings → Zooms has no Filters row. `shell` runs from `0.5` to `2` (50%–200%). Every other scale in this object runs from `0.05` to `5` (5%–500%). Every scale steps by `0.05`. `preferences.ui.colorPickerZoom` and `preferences.ui.iconWizardZoom` sit beside `zoom`, not inside it. Each runs from `1` to `3` (100%–300%) in steps of `0.05`. `preferences.ui.radialZoom` also sits beside `zoom`. It runs from `0.5` to `3` (50%–300%) in steps of `0.05`. Shell does not multiply them. Color picker defaults to `2`. Icon Wizard and Radial default to `1`. The same value is used every time that control opens. `preferences.ui.motionMs` is a whole number of milliseconds from 0 to 2500, default 600. The page clamps it. The core does not read `radialZoom` or `motionMs`. `zoom.wheel` is `away` or `toward`, not a scale. `away` means a roll away from you increases the pane under the pointer by one step while Ctrl is held. `toward` reverses that. Any other value is kept as `away`. The wheel never changes `shell`. A missing `wheel` is `away`. `shell` is the master scale on the root font size; each pane scale multiplies on top of it. The settings page keeps a session stack for these keys. Default sets every zoom key back to `1`. Undo and Redo walk that stack. One slider gesture is one step. The stack is not written into the profile. A later panel is another key on the same object. Unknown keys are kept. The page fills a missing key from its defaults and writes them on the next change. The core does not clamp these values and does not invent missing pane keys. An old profile with `preferences.zoom` outside `ui` is rewritten once on load: the object moves under `preferences.ui` and the schema stays 1. `preferences.window` is how the shell opens: maximized or a size, position when the compositor reports one, and `chrome` of `system` or `hidden`. `x` and `y` are null when unknown. The shell writes this object on move, resize, and quit, and applies it on the next launch. `chrome` of `hidden` is stored. Decorations stay the system frame until that setting is turned on. `preferences.cache` is `{bodiesMb, blobsMb, listRows}`, outside `preferences.ui` (Andrew, 2026-10-21: 2048 and 4096). `listRows` is the message-list cap (Andrew, 2026-10-22: 10000, whole numbers from 1 to 10000). A missing object or key is filled on load. `prefs.set` writes `bodiesMb` or `blobsMb` from 1 to 1048576, and `listRows` from 1 to 10000. The core evicts to the two megabyte limits. `message.list` stops at `listRows`. Settings → Limits is the page for these three integers. The labels are Database, Document, and Message list. The log size cap stays on Logs. A later disk budget is another row there. `preferences.mail` holds `cssExtra`, `messageTheme`, the Load caps `remoteImageMb`, `remoteImageCount`, `remoteImagesMb`, `remoteImageSec`, and `remoteImagesSec`, and `readingWpm`. Settings → Limits edits those five caps and `readingWpm`. The N Lock owns the defaults and the ranges. A missing Load cap is filled on load. A missing `readingWpm` is filled with 250 on load. New profiles also include `preferences.ui`:

```json
"ui": {
  "nav": { "width": 320, "min": 200, "max": 500 },
  "mail": { "split": 0.5, "min": 0.25, "max": 0.75 },
  "contacts": { "split": 0.5, "min": 0.25, "max": 0.75 },
  "files": { "split": 0.5, "min": 0.25, "max": 0.75 },
  "help": { "split": 0.25, "min": 0.15, "max": 0.6 },
  "zoom": {
    "shell": 1,
    "navButtons": 1,
    "navBody": 1,
    "mailList": 1,
    "contactsList": 1,
    "mailDetail": 1,
    "mailWrapper": 1,
    "mailPlain": 1,
    "mailAttachments": 1,
    "mailHeader": 1,
    "mailSource": 1,
    "composeHeader": 1,
    "composeBody": 1,
    "log": 1,
    "helpIndex": 1,
    "helpContent": 1,
    "filters": 1,
    "tables": 1,
    "details": 1,
    "settings": 1
  }
}
```

A profile that does not have `preferences.ui` gains the object the next time it loads. The core does not fill missing zoom or pane keys into an object that already exists, and a new profile's `ui` does not contain `fonts`. The page adds `fonts.body` and `fonts.mono` on the next save. From F-2, `preferences.ui` is opaque to the core (except the icon-library allowlist check in F-3) and also holds zoom, fonts, icons, tabs, colors, and session; see the [F-HARDEN.md](F-HARDEN.md) Lock. `preferences.ui.formats` (D-8, Andrew, 2026-10-23) is the display formats: an optional `locale`, and optional Luxon strings `date`, `time`, `timeSeconds`, `datetime`, `dateShort`, `weekday`, `duration`, plus `relative` (`long`, `short`, or `narrow`). The core does not read it. Absent keys use the D Lock defaults, and a missing time string follows `time_format`. The page validates a string with Luxon before it saves. An invalid string is not written. The sample above the `ui` block is the profile B-2 wrote, before `ui` and the pane zoom keys were added. `preferences.ui.fontawesome_kit` (a kit id or raw HTML in the preview) is replaced by `preferences.ui.iconLibraries` in F-3. `preferences.ui.icons` (nav id to a class string or raw HTML in the preview) becomes registry key to sanitized HTML snippet in F-7. Both are migrated on load; see the Icons section of the [F-HARDEN.md](F-HARDEN.md) Lock. Later fields added by other documents: the index `next_account_number` and account `number` (K-2, added), `preferences.cache` (`{bodiesMb, blobsMb}`, core-enforced, so it lives **outside** the opaque `preferences.ui` blob; [L-STORE.md](L-STORE.md) L-2), `preferences.mail` (including the Load caps `remoteImageMb`, `remoteImageCount`, `remoteImagesMb`, `remoteImageSec`, and `remoteImagesSec`; the N Lock owns those defaults and ranges), `preferences.sync`, the profile `rules` and `scripts` arrays ([R-RULES.md](R-RULES.md)), and `preferences.ui.features` (`mail`, `contacts`, `calendars`, `files`, `bots`; the page clamps them; a missing value is on, except `bots`, which is off; [V-CLI.md](V-CLI.md) V-5). Each is added to this lock by the phase that introduces it. `preferences.ui.tables` (2026-10-20, D-10): table id to `{hidden: [field, ...], widths: {field: px}}`, the column chooser's hidden columns and the user's column widths (widths added 2026-10-20; TABULATOR.md); the page drops unknown fields and out-of-range widths.

Modes: the index, the profile, the log, and the database file are `0600`. `blobs` is `0700`.

### Accounts and secrets

An account object in `accounts`:

```json
{
  "id": "<account id>",
  "number": "001",
  "name": "<email address>",
  "kind": "jmap",
  "session_url": "https://mail.example.com/.well-known/jmap",
  "username": "<email address>",
  "auth": "basic",
  "color": "#2a7",
  "enabled": true,
  "sync_mail": true,
  "sync_contacts": true,
  "sync_calendars": true,
  "fetch_bodies": "recent"
}
```

`number` is a three-digit, zero-padded string (`"001"`), assigned by `account.add` and never renumbered. It is omitted on the first schema and added by K-2.

`kind` is `jmap` or `imap`. When a session URL is stored, sync uses that session. `kind` is `imap` only for an account with no session URL; mail sync for that account waits on M-8. `auth` is the auth method. In v1 it is `basic`, a username plus a keyring password, used as HTTP Basic for JMAP and DAV and as SASL PLAIN for IMAP and SMTP, always over TLS. `oidc` arrives with K-4, and `bearer` is reserved. See the [K-ACCOUNTS.md](K-ACCOUNTS.md) Authentication Lock. `kind` gains `dav` when S-5 lands. `fetch_bodies` is `none`, `recent`, or `all`. The account form always stores `recent` (K-Q18).

`caFile` is optional: an absolute path (starts with `/`, or on Windows a drive or UNC path per API.md Conventions; under 4096 bytes) to a PEM CA bundle that is trusted for that account in addition to the system store. It is for internal or test endpoints such as the W-2 Stalwart container. It is absent when unset, and it is a path, never certificate content. Added 2026-10-19 before M-3; the sample above is not extended.

`apiUrl` and `apiUrlDetected` are optional `https://` URLs under 2048 bytes (K-Q15, 2026-12-01). Absent when unset. The sample above is not extended.

`displayName`, `groupName`, `organization`, and `replyAddress` are optional local labels (K-Q18, 2026-12-07). Each is a string under 256 bytes with no control characters, or absent. `replyAddress` is empty or an email address. An empty string on `account.update` removes the key. They are not the server identity. `sessionOn`, `apiOn`, `imapOn`, and `smtpOn` are optional booleans. Absent means that row is on when its address is present. `syncFiles` is an optional boolean, the same kind of switch as `syncMail`. Absent means on. File sync itself is later. The sample above is not extended.

`caOn` is an optional boolean (2026-12-09). Absent means a set `caFile` is used. `false` keeps the path, and sync, body fetch, and cache usage do not pass it. `account.test` and `account.discover` take `caFile` on the call. The page omits it when the row is off.

`modified` is optional UTC milliseconds, an integer (2026-12-09). The core writes it on `account.add`, `account.update`, and a stored Test. It is not an argument and not a patch key. It stays absent until the next save. The sample above is not extended.

`preferences.ui.accountStamp` is `relative` or absent (2026-12-09). Absent means the account header uses the Date and time format. The core does not read it. The sample above is not extended.

`preferences.ui.undo` is the tab-bar history index (J Lock, 2026-12-21): `{ undo, redo }`, each an array of `{ id, kind, label, iconKey, target }`, at most 30 entries together. The core does not read it. The bytes for each id are a `0600` file in `undo/` beside the sqlite file. The sample above is not extended.

`preferences.ui.keys` is the shortcut remap map (N-6b, Andrew, 2026-12-23): binding id to an array of chord strings, such as `{ "tab.close": ["Ctrl+Q"] }`. An empty array means None. A missing id uses the shipped chord. A rail digit stays in `preferences.ui.chords`, not here. The core does not read it. The page clamps it. The sample above is not extended.

`preferences.ui.mail.threaded` is the per-view Threaded map (N-6c, Andrew, 2026-12-24): view key to `true`. A view key is a mailbox id, a smart folder id, or `search`. A missing key, or any value other than `true`, is Unthreaded. The core does not read it. The page clamps it. Adding the key does not bump `PAVILLION_API_VERSION`. The sample above is not extended.

`preferences.ui.contacts.domain` is the per-view Domain map (Andrew, 2026-12-30): view key to `true`. A view key is a collection id or an address book id. A missing key, or any value other than `true`, is the flat list. The core does not read it. The page clamps it. Adding the key does not bump `PAVILLION_API_VERSION`. The sample above is not extended.

`preferences.default_identity` is `{accountId, raId, id}` (O-1, Andrew, 2026-12-25). Settings → Composer writes it. A missing key uses the first identity of the first account. The core reads it when `draft.new` omits `identityId`. Adding the key does not bump `PAVILLION_API_VERSION`. The sample above is not extended.

`preferences.mail.composeFormat` is `html` or `plain` (O-2, Andrew, 2026-12-25). Default `html`. A missing key is filled on load. Settings → Composer edits it. The core copies it onto a new draft's `format`. Changing it does not rewrite an open draft. Adding the key does not bump `PAVILLION_API_VERSION`.

`preferences.ui.helpSavedSearches`, `preferences.ui.accountsSavedSearches`, `preferences.ui.iconsSavedSearches`, `preferences.ui.librariesSavedSearches`, and `preferences.ui.assetsSavedSearches` hold saved searches for those views (Andrew, 2026-12-22). From I-3, Activities, Logs, and Watchdogs use `preferences.ui.activitySavedSearches`, `preferences.ui.logSavedSearches`, and `preferences.ui.watchdogSavedSearches`. Mail keeps `preferences.ui.savedSearches`. Contacts uses `preferences.ui.contactsSavedSearches` and `preferences.ui.contactsSearchHistory` (Andrew, 2026-12-30). Each entry is `{ id, name, query, icon? }`. History for Accounts, Icons, Libraries, and Assets is `preferences.ui.accountsSearchHistory`, `preferences.ui.iconsSearchHistory`, `preferences.ui.librariesSearchHistory`, and `preferences.ui.assetsSearchHistory`. From I-3, Activities, Logs, and Watchdogs use `preferences.ui.activitySearchHistory`, `preferences.ui.logSearchHistory`, and `preferences.ui.watchdogSearchHistory`. The Mail list column chooser stores hidden columns in `preferences.ui.tables.mail`. The Contacts list stores hidden columns in `preferences.ui.tables.contacts`. From I-3, Activities, Logs, and Watchdogs store hidden columns, widths, and order in `preferences.ui.tables.activity`, `preferences.ui.tables.log`, and `preferences.ui.tables.watchdog`. The core does not read these keys. The sample above is not extended.

`keywords` is an optional object on the account (Andrew, 2026-12-21). Its keys are the six marks `heart`, `star`, `bookmark`, `tag`, `clock`, and `briefcase`, each `true`. An absent key is off. `mark.set` writes it. `account.list` returns `marks`. The sample above is not extended.

`mailVia`, `imapHost`, `imapPort`, `imapSecurity`, `smtpHost`, `smtpPort`, and `smtpSecurity` are the send and receive choice and the IMAP and SMTP servers (K-Q17, 2026-12-01). `mailVia` is `jmap` or `imap`. Absent means `jmap`. A host is a hostname under 256 bytes. A port is an integer from 1 to 65535. Security is `ssl` or `starttls`. The three IMAP fields are stored together or not at all, and the same for SMTP. `""` for `imapHost` or `smtpHost` on `account.update` removes that trio. No cleartext. The sample above is not extended.

No password, token, or connection secret is a JSON field. A profile that contains a key named `password`, `token`, `secret`, or `refresh_token` is rejected. The keyring is service `pavillion`, user `<profile id>/<account id>`. Keyring calls are not part of B. Rejecting the key is.

X adds `sync_tasks` on this object when task sync exists. Y does not add a flag: notes follow the files sync of the one account named in `preferences.ui.notes.accountId`. GitHub does not add a flag. This sample is not extended for any of those fields. Do not reopen B to add them.

The core is the only writer. Hand-edits are allowed while the process is stopped.

## B-1: Parse the index and a profile

**Kind:** Easy
**Status:** Complete (2026-10-14). No variances.

**Goal:** Jansson turns fixture text into the lock's structures, in memory.

**Entry gate:** A-2 complete. The Unity runner exists.

**Work items:**

- [x] Parse an index fixture and a profile fixture that match the lock.
- [x] Reject schema other than `1`, a missing `kind`, and an account object that contains `password`, `token`, `secret`, or `refresh_token`.
- [x] Preserve unknown keys on a rewrite of the in-memory object back to text.
- [x] Empty `accounts` parses as an empty list.

**Done means:** Unity tests cover the four cases above and pass.

**Exit gate:** `make test` exits 0. Passed: 9 tests, 0 failures. The profile fixture's `accounts` length is 0. `editor` and `note` are still in the rewritten text. Schema `2`, a missing `kind`, and each forbidden key are rejected.

**Accomplished:** `pav_index_parse`, `pav_profile_parse`, and the rewrite functions are in `core/src/config.c`. The parsed object is kept, so a rewrite dumps that object, unknown keys included. A forbidden key anywhere in the tree is rejected. That covers an account field and matches the lock's rule for the whole profile.

**Lessons learned:** Unity's double asserts stay off unless the test build defines `UNITY_INCLUDE_DOUBLE`. `zoom.shell` is a number, so the test binary defines it. Jansson 2.14 is the system library. The shell link line names `-ljansson` even though the window does not call the parser yet.

**Handoff:** B-2 writes the default index and `profiles/default.json` when the index is missing. Use these parsers on the bytes it writes. Do not create a profile when the index is already there.

## B-2: First-run files

**Kind:** Easy
**Status:** Complete (2026-10-14). No variances.

**Goal:** A missing index creates the lock's default index and `profiles/default.json`.

**Entry gate:** B-1 complete.

**Work items:**

- [x] Given an empty temp directory, write both files with the lock's default contents.
- [x] Set mode `0600` on both.
- [x] A second call, when the index exists, does not rewrite `default.json`.

**Done means:** A Unity test on a temp directory asserts the bytes and the modes, and asserts the second call leaves the profile untouched.

**Exit gate:** `make test` exits 0. Passed: 10 tests, 0 failures. The two files match the lock's JSON, mode `0600`. After the profile is overwritten with `changed`, a second `pav_config_ensure` leaves that text in place.

**Accomplished:** `pav_config_ensure` creates `profiles/` and both files when `Pavillion.json` is absent. The index is written last. If that write fails, the new profile is removed so a retry can create both. An existing index makes the call return without opening the profile.

**Lessons learned:** `open` with mode `0600` is still passed through `fchmod`, so the mode does not depend on a lucky umask. The `profiles` directory is created mode `0700`. The lock names `0600` for the two files and does not name this directory.

**Handoff:** B-3 scans `profile_dir`. `pav_config_ensure` does not scan, and it does not create a profile when the index is already present. A missing active file stays missing.

## B-3: Scan, kind, and a broken active profile

**Kind:** Medium
**Status:** Complete (2026-10-14). No variances.

**Goal:** The scan rules and the "do not invent a profile" rule are tested.

**Entry gate:** B-2 complete.

**Work items:**

- [x] Scan `profile_dir`. Ignore a file whose `kind` is wrong. Ignore the index if it appears in that directory.
- [x] Skip a profile whose `id` does not match its filename, and record a warning the test can see.
- [x] When `active` names a missing or unparsable file, return state `error` and do not create a file.
- [x] `profile_dir` omitted means `profiles`. An absolute `profile_dir` is used as given.

**Done means:** Unity fixtures cover a stray JSON file, an id mismatch, a missing active file, and an absolute profile directory.

**Exit gate:** `make test` exits 0. Passed: 14 tests, 0 failures. A stray `notes.json` is warned and kept. `Pavillion.json` inside the profile directory is skipped with no warning. An id mismatch warns and is not loaded. A missing active file and a file that is `{` both come back `error` and are not replaced. An omitted `profile_dir` reads `profiles`. An absolute `profile_dir` is used as given.

**Accomplished:** `pav_config_load` reads the index, scans the directory, and returns the active profile or `state` `error`. It does not create files. Warnings go through `pav_log` at `warn` with subsystem `config`. A missing `profile_dir` key fills the C field `profiles` and is not written back into the JSON object.

**Lessons learned:** Directories in the profile folder are skipped without a warning. Other files that are not profiles are warned. The index is recognized by the filename `Pavillion.json`, so a copy of it in the profile directory does not become a profile.

**Handoff:** B-4 resolves `logs`, `blobs`, `cache`, and `storage.path`, creates the directories and the log file, and does not create the SQLite file. Call it only after a ready load. A broken active profile stays a load error and does not reach path creation.

## B-4: Paths and file modes

**Kind:** Medium
**Status:** Complete (2026-10-14). No variances.

**Goal:** Relative paths resolve under the working directory, and the directories exist with the lock's modes.

**Entry gate:** B-3 complete.

**Work items:**

- [x] Resolve `logs`, `blobs`, `cache`, and `storage.path` against the working directory. A path beginning with `/` stays absolute.
- [x] Create those directories. `blobs` is `0700`. The log file is created `0600`.
- [x] Do not create the SQLite file. [C-CORE.md](C-CORE.md) C-4 opens it.
- [x] A path that cannot be created becomes state `error` and names the path.

**Done means:** A Unity test asserts the resolved paths and the modes, and asserts that no `*.sqlite` file was created.

**Exit gate:** `make test` exits 0. Passed: 16 tests, 0 failures. Relative paths resolve under the working directory. The log file is mode `0600` and `blobs` is mode `0700`. No `*.sqlite` file is created. An absolute log path is created at that path. A parent that is a file returns -1 and the error names the resolved log path.

**Accomplished:** `pav_config_prepare` resolves the four paths onto the profile and creates the log file and the blobs and cache directories. It does not create the SQLite file. A failure returns -1 with `cannot create` and the resolved path. C-6 is what copies that into status state `error`.

**Lessons learned:** An existing directory is not chmod'd. `ensure_dir` returns success when `stat` already finds a directory, so an absolute path does not change the mode of `/tmp`. Cache is created mode `0700`. The lock names that mode for `blobs`; cache uses it for the same reason `profiles/` did in B-2. The error names the log, blobs, or cache path that was requested, not an intermediate component.

**Handoff:** B-5 reads `storage.engine` and does not open a database. Call `pav_config_prepare` only after a ready load.

## B-5: An unknown engine is an error

**Kind:** Easy
**Status:** Complete (2026-10-14). No variances.

**Goal:** A profile whose `storage.engine` is not `sqlite` fails with an error that names the engine. No driver is loaded.

**Entry gate:** B-3 complete. B-4 may still be open. This phase only reads the field.

**Work items:**

- [x] `sqlite` is accepted, including when the key is omitted (default `sqlite`).
- [x] Any other string returns an error that contains that string.
- [x] The test links no database client other than SQLite, and this phase does not call SQLite.

**Done means:** Unity covers the default, an explicit `sqlite`, and `db2`.

**Exit gate:** `make test` exits 0. Passed: 16 tests, 0 failures. An omitted engine and an explicit `sqlite` pass `pav_profile_check_engine`. `db2` parses, and the check returns -1 with `db2` in the error. `nm -u build/core_test` shows no `sqlite3` symbol.

**Accomplished:** `pav_profile_parse` fills `engine` with `sqlite` when the key is omitted. `pav_profile_check_engine` accepts `sqlite` and rejects any other name. Nothing in this phase calls a database.

**Lessons learned:** The default is stored on the C struct only. The missing key is not written back into the JSON object. An empty engine string is treated as `sqlite` by the check. This phase does not link SQLite either. Linking nothing satisfies "no database client other than SQLite" by linking no database client at all.

**Handoff:** C-3 is next in the sequence. C-6 calls `pav_profile_check_engine` and, on a ready load, `pav_config_prepare`. An unknown engine stays a check error and does not open a store.

## Lessons learned (2026-12-23 reading speed, not a phase)

B-5 stays Done. The next session does not need to reconstruct this sitting from the Working log.

- `preferences.mail.readingWpm` is the reading-time rate, default 250, from 50 to 1000. A missing key is filled on load. Settings → Limits edits it. The N Lock owns the note that word count and grade are calculated when a message is first stored.
- `preferences.mail.markReadMs` is the mark-read delay, default 1000, from 0 to 60000. 0 means never. A missing key is filled on load. Settings → Mail edits it in N-8. The N Lock owns the timer.
- The window is the check. The agent does not open the window and does not commit.

## Working log

- 2026-10-14 B-1: Jansson parses the lock's index and profile. Schema other than 1, a missing kind, and a forbidden key are rejected. Unknown keys survive a rewrite. Empty `accounts` is an empty list.
- 2026-10-14 B-2: A missing index creates `Pavillion.json` and `profiles/default.json`, both mode 0600. A second call leaves the profile file untouched.
- 2026-10-14 B-3: The scan ignores a stray JSON file and a copied index, warns on an id mismatch, and returns error for a missing or unparsable active profile without creating a file. An omitted profile_dir means profiles. An absolute profile_dir is used as given.
- 2026-10-14 B-4: `pav_config_prepare` resolves logs, blobs, cache, and the SQLite path. It creates the log file mode 0600 and the blobs and cache directories. It does not create the SQLite file. A blocked parent names the resolved path.
- 2026-10-14 B-5: An omitted engine is sqlite. `db2` parses and fails the check with that name in the error. The test binary does not link SQLite.
- 2026-10-17 D-6: optional index key `themes_folder`. Absent means `*.theme` files sit beside `Pavillion.json`. The page does not read the index.
- 2026-10-18 X will add `sync_tasks`. Y uses the files flag of one account and `preferences.ui.notes.accountId`. The sample JSON above stays as B wrote it.
- 2026-10-18 GitHub does not add a sync flag. The sample JSON stays as B wrote it.
- 2026-10-18 K-2: Added `next_account_number` to the index and `number` to the account object in the Lock.
- 2026-10-19 H-4 Lock note: `logs/` and the log file go away and each profile gets a log database beside its store (name proposed `<profile id>.log.db`), plus `preferences.log_levels` (H-Q2). The key for the log path is asked at H-4. The `logs` key is unchanged until then.
- 2026-10-19 Andrew approved `<profile id>.log.db` and `preferences.log_levels`. The `logs` key names the log database from H-4; the key question is closed.
- 2026-10-19 Pre-M-3 fix: per-account `caFile` (pinned CA path) in the account object, `account.add`/`update`/`test`, and the Accounts form's Advanced field; Stalwart test certs generated by `make it-up` into `build/stalwart-tls/` and mounted read-only.
- 2026-10-19 H-4 revision: `log_level` gains `trace` and becomes the view default only; `preferences.log_levels` dropped; `preferences.log_max_mb` (1 to 100, default 10) added.
- 2026-12-20 N-4 Lock: `preferences.ui.zoom` gains `mailPlain`, `mailAttachments`, `mailHeader`, and `mailSource`. `mailDetail` stays the Message row, and Translate uses it. A missing new key copies `mailDetail` once. Adding these keys does not bump `PAVILLION_API_VERSION`. The code is not written yet.
- 2026-12-20 N-4: the page fills those four zoom keys, and a missing key copies `mailDetail` once. A new profile writes them at 1. The window is not accepted.
- 2026-12-21 Not a phase. `preferences.mail` holds the five Load caps. A missing key is filled on load. Settings → Limits edits them. The N Lock owns the defaults and the ranges.
- 2026-12-23 Not a phase. `preferences.mail.readingWpm` is the reading-time rate, default 250, from 50 to 1000. A missing key is filled on load. Settings → Limits edits it. The N Lock owns the note that word count and grade are calculated when a message is first stored. The B Lock was written first. `make test`: 301 Unity, 2 Rust, 654 Vitest, exit 0. The window is Andrew's. Stamp stays `0.76.0`. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. An account may hold optional `keywords` for the six marks. `mark.set` writes it. `account.list` returns `marks`. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. The filter strip follows Button bars. A saved `filters` zoom is kept and unused. Settings → Zooms has no Filters row. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-22 Not a phase. `preferences.ui.radialZoom` sits beside `zoom`, 100%–300%, default 1. `preferences.ui.motionMs` is 0–2500, default 600. The core does not read either key. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-22 Not a phase. `preferences.ui.radialZoom` runs from 50% to 300%. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-22 Not a phase. `preferences.ui.iconMarks` sits beside `iconLabels`. The core does not read it. The D Lock and the F Lock were written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-22 Not a phase. `preferences.ui.helpSavedSearches`, `preferences.ui.accountsSavedSearches`, `preferences.ui.iconsSavedSearches`, `preferences.ui.accountsSearchHistory`, and `preferences.ui.iconsSearchHistory` sit in the opaque ui blob. The core does not read them. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-22 Not a phase. `preferences.ui.librariesSavedSearches`, `preferences.ui.assetsSavedSearches`, `preferences.ui.librariesSearchHistory`, and `preferences.ui.assetsSearchHistory` sit in the opaque ui blob. The Mail list column chooser stores hidden columns in `preferences.ui.tables.mail`. The core does not read these keys. The B Lock was written first. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-23 I-3 in progress. Activities, Logs, and Watchdogs store hidden columns, widths, and order in `preferences.ui.tables.activity`, `preferences.ui.tables.log`, and `preferences.ui.tables.watchdog`. The core does not read these keys. The B Lock was written first. Stamp stays `0.75.0`. M-6 was not started. The agent does not commit.
- 2026-12-23 Not a phase. Andrew closed this cleanup round. Lessons learned for `preferences.mail.readingWpm` are in this file. Next session is M-6. Stamp stays `0.76.0`. The agent does not commit.
- 2026-12-23 Not a phase. `preferences.ui.zoom` gains `mailWrapper`, Message Wrapper. A missing key starts at 1. Adding the key does not bump `PAVILLION_API_VERSION`. The B Lock was written first. `make test`: 301 Unity, 2 Rust, 655 Vitest, exit 0. The window is Andrew's. Stamp stays `0.76.0`. M-6 was not started. The agent does not commit.
- 2026-12-25 O-1 in progress. `preferences.ui.zoom` gains `composeHeader` and `composeBody`. A missing key starts at 1. Adding these keys does not bump `PAVILLION_API_VERSION`. The B Lock was written first. Stamp stays `0.84.0`. The agent does not commit.
