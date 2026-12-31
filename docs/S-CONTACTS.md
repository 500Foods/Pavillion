# S — CONTACTS

**Status:** S-2 complete (2026-12-31). S-1 complete (2026-12-30). L-3 is complete (2026-12-30). Lock rewritten 2026-12-30: mail-like nav, in-place editor, CardDAV in this break. S-2 Lock additions the same day: nested collections, local marks, Contacts list zoom, book create/rename/delete. Trusted Senders starter the same day. The index names the next phase.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

Address books and contacts over JMAP for Contacts (RFC 9610, `urn:ietf:params:jmap:contacts`), then CardDAV into the same tables, replacing CardBook. The sync pattern is [M-SYNC.md](M-SYNC.md); the tables are L-3 in [L-STORE.md](L-STORE.md).

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| S-1 | Verify Stalwart's JMAP Contacts; sync AddressBook and ContactCard | Medium | Complete |
| S-2 | Contacts screen: smart collections, list, letter bar, contact pane | Medium | Complete |
| S-3 | In-place contact editor: create, edit, delete; address books | Medium | Not started |
| S-4 | vCard and JSContact import and export; compose autocomplete from contacts | Medium | Not started |
| S-5 | CardDAV adapter and the shared DAV client (username/password over TLS) | Hard | Not started |

Kind: **Easy** is one module and a test. **Medium** crosses one boundary.

## How a session works

1. Read Resume in [PAVILLION_PLAN.md](../PAVILLION_PLAN.md), the Status column above, and the previous phase's Status, Accomplished, Lessons learned, and Handoff.
2. Re-read only this phase: Goal, Entry gate, Work items, Done means, Exit gate. Open the lock section this phase cites.
3. Ask the qualifying questions. Wait for approval before editing source.
4. Do this phase only. Check a work item `[x]` only after its check has passed. Defer with `[~]`, one line, and the phase it moves to.
5. Before marking complete, write Status, Accomplished, Lessons learned, and Handoff, update the Status column here and in the index, and append the Working log. Before that, update `ui/src/help/pages.js` for what this phase changed: augment, replace, fix, or extend the user page, or add a Developer section when the user page has nothing new. Then stop.
6. A sitting that ends early sets Status to **in progress**, names the last finished work item, and leaves the rest unchecked.

Leave Accomplished, Lessons learned, and Handoff off a phase that has not started.

## Lock

- Requires `urn:ietf:params:jmap:contacts`. Andrew confirmed on 2026-12-30 that the running Stalwart advertises it (S-Q1). S-1 still records the version and which JSContact properties round-trip. If a later check finds it absent, contacts are local-only (stored with `ra_id` `local`) until S-5's CardDAV adapter can sync them.
- The full JSContact card is stored in `contact.card_json`. The editor edits known fields and preserves unknown ones byte for byte. Known fields: name components, nicknames, emails (typed), phones, addresses, organizations and titles, notes, anniversaries (birthday), photo (blob), online services.
- Address books: list, create, rename, delete, default book per account (`AddressBook/set`). S-2 owns create, rename, and delete (Andrew, 2026-12-30). Contacts can be in several books (`addressBookIds`). A book has no trust flag. The user files people into whatever books they want, including ones they treat as trusted or not. Membership does not allow remote images.
- Remote images for a sender who is already a contact (Andrew, 2026-10-30, N Lock): `contact.allow_remote` is a local integer, default 0. It is not a JSContact field, it is not stored in `card_json`, and sync does not send it. `contact.save` leaves it unchanged. The contact view has a switch. The mail banner's Remember, added here, calls `contact.allow_remote` for every contact whose email matches the message's first From address. N-4 builds Load only.
- Remember and later letters (Andrew, 2026-12-25). With `contact.allow_remote` on, opening a later letter from that contact loads the remote pictures as part of that open, without the Load click. Idle prefetch stores the letter itself: the HTML, the MIME parts, and pictures that arrived inside the message. Website pictures wait until that viewing. After the first successful load, the saved copies in `remote_image` are ready the next time that same letter is opened. Arrival-time fetch of those website pictures is S-Q3.
- Search: `contact_fts` over full name, emails, org, notes. `contact.list {bookId?, smartId?, letter?, query?, offset, limit}`. `letter` is `A`–`Z` or `0-9`. A missing letter lists every letter.
- Compose autocomplete merges contacts and `recent_address`, ranked by frequency × recency, each showing the account color.
- Import: `.vcf` (vCard 3 and 4, multi-card files) and JSContact JSON; export the same. vCard mapping in `core/src/vcard.c` (libical's vCard support where it helps, else a small parser in that module). Migration: CardBook and Betterbird vCard exports import into a chosen book.
- Screen (Andrew, 2026-12-30). Contacts mirrors Mail. The nav is smart collections, then accounts and their address books, on the tree renderer. There is no letter rolodex in the nav. Starters, in order: All Contacts, Recently added, Recently modified, Trusted Senders. All Contacts lists every stored contact, one row per card. Recently added lists contacts whose `created` is within the last 30 days; a missing `created` uses `updated`. Recently modified lists contacts whose `updated` is within the last 30 days. Trusted Senders lists every contact that belongs to an address book whose name is exactly `Trusted Senders`, on any account (Andrew, 2026-12-30). A starter stays live. A custom collection has no live match. Membership overrides are include and exclude rows on address books, the same include and exclude as a Mail smart folder. Nested collections are allowed, the same as Mail smart folders (Andrew, 2026-12-30). A parent lists the union of its own members and every descendant. A search collection stores a contact query and lists the local hits. The Contacts nav header holds New contact, then new smart collection, new address book, and new search collection. New contact stays disabled until S-3. New address book asks which account. New smart collection asks for a name. New search collection asks for a name and a contact query. The radial gear opens that collection's settings: name, badge, membership, and, for a custom or search collection, an Icon Wizard snippet. Rename and Delete work on starters and custom collections. A custom or search collection may store an Icon Wizard snippet. Starters keep their shipped icons. A line separates the smart collections from the accounts. An account row shows that account's icon on that account's color, the same as Mail, and the number of stored contacts on that account (Andrew, 2026-12-30). An address book row shows the stored server name and the number of contacts in that book (Andrew, 2026-12-30). Contacts have no unread state. The nav count is that one number. A zero count keeps the empty badge. The Contacts nav draws that one count badge and does not keep Mail's empty message-count column (Andrew, 2026-12-30). Marks sit immediately left of that badge, right-aligned, and only as wide as the marks that are on. A nav name that does not fit ends in an ellipsis just before those marks and the count. Address books can be created, renamed, and deleted from that nav. Rename stays the radial Rename action. Settings stays on a smart collection. The home tab is the list beside the open contact (split `ui.contacts`). That split copies the D Lock split table footer: the database navigator under the list, and the right footer for the selected contact. The how-to is [UI-FILTER.md](UI-FILTER.md). Add, Clone, and Delete stay hidden until S-3. The list is the shared Tabulator. Columns start as name, email, organization, and phone. The column chooser can show more. Cells stay text. The list toolbar puts a vertical border to the right of the filter disclosure, the same as Mail. That toolbar then shows the open collection, or the account and address book: each part has its icon and name, `>` between parts, the account icon on the account color, and the shipped default icon when a custom icon is missing (Andrew, 2026-12-30). Those icons and names use the standard toolbar icon size and font size. Every path name is shown in full, with no ellipsis (Andrew, 2026-12-30). The list header holds a horizontal A–Z and 0–9 bar. The bar fits the list width and scales with Contacts list zoom (`preferences.ui.zoom.contactsList`, D Lock). A letter filters the current collection. 0–9 holds a sort name whose first character is not A–Z. A second click on the pressed letter clears it. The pressed letter inverts: the letter takes the canvas color and the button takes the text color (Andrew, 2026-12-30). Search uses the shared search control. History is `preferences.ui.contactsSearchHistory`. Saved searches are `preferences.ui.contactsSavedSearches`. The Contacts nav and the Contacts list each have the shared filter strip. The Contacts list strip has Domain (`mail.filter.domain`). Domain groups by the first email address domain, ASCII-lowercased. A card with no domain is Unknown, and that group is last. The other groups are alphabetical. The choice is `preferences.ui.contacts.domain`, keyed by collection id or address book id. All leaves Domain. All on the Contacts list also clears the pressed letter (Andrew, 2026-12-30). Collapse all and Expand all open or close Domain groups. Marks on a contact, an address book, or a collection are the six names `heart`, `star`, `bookmark`, `tag`, `clock`, and `briefcase`. They stay local. They are not written into `card_json` and they are not sent to the server. A contact keeps them in `contact.keywords`. An address book keeps them in `addressbook.keywords`. A collection keeps them in `contact_smart.keywords`. `mark.set` writes one mark. The list and the nav return `marks`. The right pane shows the selected contact. Empty fields stay hidden. A click on an email starts a draft. A click on a phone copies it. Notes are text; HTML notes go through the F-4 pane. Timeline, Mail, Calendar, Tasks, Notes, Files, linked identities, and organization profiles stay later. One store row stays one remote card.
- In-place editor (Andrew, 2026-12-30). The same right pane is the viewer and the editor. S-2 shows the card. S-3 makes that pane editable, including New contact. There is no separate composer tab. Known fields can be added and removed as typed rows. Photo pick crops to 512 px. Save writes `contact.save`. Unknown JSContact fields stay byte for byte.
- Photos are blobs served through `pav-blob`.
- CardDAV (S-5): a `dav` account kind (or a DAV endpoint on an existing account) syncs address books into the same tables. vCards are converted to JSContact with S-4's `vcard.c`, so screens and commands don't know which protocol an account uses.
- The shared DAV client in `core/src/dav.c` serves both CardDAV and CalDAV (T-7). Discovery tries `/.well-known/carddav`, then `current-user-principal`, then `addressbook-home-set`. Delta uses `sync-collection` (RFC 6578), falling back to ctag/ETag comparison. Writes use `If-Match` ETags.
- DAV auth is Basic with the keyring password over verified TLS (K Authentication Lock), and each DAV server gets its own net thread (M Lock).

## S-1: Verify and sync

**Kind:** Medium
**Status:** Complete (2026-12-30). The exit gate passed. This is not a window phase. `make test` is 358 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. CI on `5a50f24` (run 52885794617) is green for `fedora`, `macos-core`, and `windows-core`. The phase stamp is `0.90.0`. Andrew asked to close S-1. S-2 is not started.

**Goal:** Contacts from the server are in the store and stay current.

**Entry gate:** L-3 complete. L-3 is the contacts tables only. L-3 closed on 2026-12-30 after CI on `cea1ec5` went green.

**Work items:**

- [x] Check the capability on Andrew's Stalwart and the container; record the version and properties in Accomplished. Andrew confirmed on 2026-12-30 that Stalwart advertises JMAP Contacts. If a check finds it absent, record that and switch the phase to local-only storage. Andrew asked on 2026-12-30 to check the container and the fixture in this sitting; he confirms the live Stalwart separately. Container Stalwart 0.16.26 advertises `urn:ietf:params:jmap:contacts` with an empty capability object. AddressBook/get returns id, name, description, sortOrder, isDefault, isSubscribed, shareWith, and myRights. ContactCard/get returns `@type`, `version`, `uid`, `addressBookIds`, `name`, `emails`, `phones`, `organizations`, and `notes`. An unknown property is rejected on ContactCard/set. The fixture Session advertises the same contacts capability.
- [x] `AddressBook/get|changes`, `ContactCard/get|changes|query` in `core/src/contacts_sync.c` on the M engine; `addressbook.list`, `contact.list`, `contact.get`; `contacts.changed`; activity `sync.contacts`.
- [x] Unity on fixtures: `test_contacts_initial`, `test_contacts_delta`, `test_card_unknown_fields_preserved`.

**Done means:** Contacts and books mirror the server.

**Exit gate:** `make test` exits 0; container contacts appear in the store and a change made on the server arrives within one cycle.

**Accomplished:** Container Stalwart 0.16.26 advertises `urn:ietf:params:jmap:contacts`. AddressBook/get returns id, name, description, sortOrder, isDefault, isSubscribed, shareWith, and myRights. ContactCard/get returns `@type`, `version`, `uid`, `addressBookIds`, `name`, `emails`, `phones`, `organizations`, and `notes`. An unknown property is rejected on ContactCard/set. After each remote mail walk, Pavillion syncs books and cards when that remote advertises contacts. The first walk asks AddressBook/get and ContactCard/query, then ContactCard/get. A later walk asks AddressBook/changes and ContactCard/changes. A StateChange that names AddressBook or ContactCard runs that delta. Photo blobs download during the walk. `addressbook.list`, `contact.list`, and `contact.get` are real. `contacts.changed` fires when books or cards change. The activity kind is `sync.contacts`. Against the container, `andrew@test-a.local` as `s1gate` stored Ada Lovelace, then stored Ada Byron after ContactCard/set. Unity covers the first walk, a ContactCard/set delta, and unknown JSContact fields. The fixture Session advertises contacts only with `contacts=1`. Mail `/jmap/api` calls use `jmap-api-mail.jq`. `make test` is 358 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. CI on `5a50f24`, run [52885794617](https://github.com/500Foods/Pavillion/actions/runs/52885794617), is green for `fedora`, `macos-core`, and `windows-core`. windows-core finished in 11m22s. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.90.0`. The Contacts screen is still the preview.

**Lessons learned:** Advertising contacts on every fixture Session made every mail walk also sync books, cards, and photos. Mail tests then missed their idle waits, and windows-core ran out the 15-minute cap. The fixture Session advertises contacts only with `contacts=1`. Contacts tests, the capability checks, and prefetch ask for that flag. The 15-minute cap was already tight: L-3 windows-core took 13m25s. Each CI job now sets `timeout-minutes: 25`. A mail `/jmap/api` call uses `jmap-api-mail.jq`, recorded fixtures load once, and the filter writes state and body as two compact lines. Andrew confirms the live Stalwart separately. The container check is this phase's live proof. The Contacts screen is S-2. Do not treat the preview as this exit gate.

**Handoff:** S-2 is next, step 90, in this file. Do not start it in this sitting. New contact stays disabled until S-3. Remember waits for S-3. Grok contact context waits for V-8. O-5 stays paused until S-5 is Done. Do not edit `015_contacts.sql`. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.90.0`. The newest green three-job CI is on `5a50f24`, run [52885794617](https://github.com/500Foods/Pavillion/actions/runs/52885794617). The close-out is uncommitted. Andrew commits. The agent does not commit.

## S-2: Contacts screen

**Kind:** Medium
**Status:** Complete (2026-12-31, step 90). Andrew accepted the window the same day. `make test`: 363 Unity, 2 Rust, 793 Vitest, exit 0. CI on `0c54257` (run 52923833979) is green for `fedora`, `macos-core`, and `windows-core`. The phase stamp is `0.91.0`. Andrew commits. The agent does not commit.

**Goal:** Browse and read contacts.

**Entry gate:** S-1 complete.

**Work items:**

- [x] Schema v16: `contact.keywords`, `addressbook.keywords`, `contact_smart.keywords`, and `contact_smart.parent_id`. Do not edit `015_contacts.sql`. Schema v17 adds the Trusted Senders starter.
- [x] Smart collections, search, and address books in the nav (tree renderer). Starters: All Contacts, Recently added, Recently modified, Trusted Senders. Nested collections. Header: new smart collection, new address book, and new search collection. New contact stays disabled until S-3. Collection settings, rename, and delete. Address book create, rename, and delete.
- [x] List on the shared Tabulator (`ui/src/common/table.js`, N-3) with name, email, organization, and phone; A–Z and 0–9 bar in the list header; contact pane (text) with photo. Cells stay text. The split copies the D Lock split table footer ([UI-FILTER.md](UI-FILTER.md)). Shared search, saved searches, filter strips on the nav and the list, and radial marks. Contacts list zoom.
- [x] Click an email to compose; click a phone to copy.
- [~] Grok contact context waits for V-8. V-8 is later in the sequence. S-2 does not add it.

**Done means:** Andrew's contacts browse by collection, letter, and search.

**Exit gate:** `make test` exits 0; in `make build` collections, the letter bar, search, and the contact pane work on the container, then on Andrew's live data.

**Accomplished:** Schema v16 adds keywords on contacts, address books, and collections, and `parent_id` on collections. Schema v17 adds the Trusted Senders starter. The Contacts nav lists smart collections, then accounts and address books, with live counts, Mail-style account icons and color, one count badge, and shrink-to-fit marks. Nested collections, search collections, collection settings, rename, and delete work. Address books create, rename, and delete. The list is the shared Tabulator with name, email, organization, and phone, the A–Z and 0–9 bar, Domain grouping, search, saved searches, filter strips, radial marks, and Contacts list zoom. The letter bar inverts the pressed letter. All clears the letter. The Mail and Contacts list toolbars show each path part's icon and full name, with `>` between parts. A click on an email starts a draft. A click on a phone copies it. The contact pane shows the card. New contact stays disabled until S-3. `make test` is 363 Unity tests, 2 Rust tests, and 793 Vitest tests, exit 0. Andrew accepted the live window on 2026-12-31. CI on `0c54257`, run [52923833979](https://github.com/500Foods/Pavillion/actions/runs/52923833979), is green for `fedora`, `macos-core`, and `windows-core`. windows-core finished in 14m21s. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.91.0`.

**Lessons learned:** A persisted letter filter can hide almost every contact and look like missing data. Contacts reused Mail's two count columns, so an empty message-count column trimmed names early. The Contacts nav now draws one count badge. `CARGO_TARGET_DIR` in the agent environment can pack a stale binary unless it is unset before `make build` or `make mini`. The settings dialog painted checks while the tree `const` was still in the temporal dead zone. Other accounts can have address books and no stored cards when ContactCard/query is empty. Andrew reviews the window himself.

**Handoff:** S-3 is next, step 91, in this file. Do not start it in this sitting. New contact stays disabled until S-3. Remember waits for S-3. The contact editor, photo, Save and Cancel, undo, and the interaction tabs wait for S-3 and later. Grok contact context waits for V-8. O-5 stays paused until S-5 is Done. Do not edit `015_contacts.sql`. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.91.0`. The newest green three-job CI is on `0c54257`, run [52923833979](https://github.com/500Foods/Pavillion/actions/runs/52923833979). The close-out is uncommitted. Andrew commits. The agent does not commit.

## S-3: Contact editor

**Kind:** Medium
**Status:** Not started.

**Goal:** Create, edit, and delete contacts, and the server agrees. Address books already create, rename, and delete in S-2.

**Entry gate:** S-2 complete.

**Work items:**

- [ ] The S-2 contact pane becomes the editor for the known fields, with add and remove of typed rows; photo pick and crop to 512 px. New contact uses that same pane. Empty fields stay hidden until edit.
- [ ] Remote images switch on the contact. `contact.allow_remote {id, allow}` sets the local flag and does not write `card_json`. The mail banner offers Remember when the first From address matches a contact and that flag is off, and choosing it sets the flag on every match. No match, no Remember. With the flag on, opening a later letter from that contact loads remote pictures without asking. Prefetch does not fetch those website pictures. Ask S-Q3 before fetching them when the mail arrives.
- [ ] `contact.save` and `contact.delete` through the op queue (`ContactCard/set`). Address book create, rename, and delete landed in S-2.
- [ ] Unity: `test_contact_save_preserves_unknown`, `test_contact_save_conflict_reapplies`.

**Done means:** An edit on the server reflects locally and vice versa (plan P4 acceptance).

**Exit gate:** `make test` exits 0; edit both ways against the container.

## S-4: Import, export, autocomplete

**Kind:** Medium
**Status:** Not started.

**Goal:** CardBook data comes in, and compose suggests contacts.

**Entry gate:** S-3 complete.

**Work items:**

- [ ] `contact.import {bookId, path}`, `contact.export {bookId|ids, path, format}` with `core/src/vcard.c`; activity `import`/`export`.
- [ ] Autocomplete ranking merges contacts with recents.
- [ ] Unity: vCard 3 and 4 fixtures, multi-card, folded lines, encodings, photos; `test_autocomplete_ranks_frequent_first`.

**Done means:** A CardBook/Betterbird export imports, and autocomplete ranks frequent recipients first (plan P4 acceptance).

**Exit gate:** `make test` exits 0; Andrew's real export imports with a count matching the file.

## S-5: CardDAV adapter

**Kind:** Hard
**Status:** Not started.

**Goal:** A CardDAV address book syncs both ways into the same contact tables as JMAP Contacts, through a DAV client that T-7 reuses.

**Entry gate:** S-4 complete.

**Work items:**

- [ ] `core/src/dav.c`:
  - PROPFIND and REPORT over the M net layer
  - discovery as in the Lock
  - `sync-collection` with a ctag/ETag fallback
  - multistatus parsing with libxml2 (added to the dependency list in A and W)
- [ ] `core/src/carddav_sync.c`: address books, then cards. vCard to JSContact through `vcard.c`, with unknown properties preserved. PUT with `If-Match`, DELETE, and a 412 handled as a conflict (refetch, then re-apply).
- [ ] The account `kind` `dav` (B and K) holds the DAV base URL. The K-3 form enables it. Auth is `basic` through `PavAuth`.
- [ ] Fixture: Stalwart's CardDAV in the W-2 container, plus recorded multistatus responses in the fixture server.
- [ ] Unity: `test_dav_discovery_wellknown`, `test_dav_sync_collection_delta`, `test_dav_ctag_fallback`, `test_carddav_put_if_match_conflict`, `test_carddav_unknown_vcard_props_preserved`.

**Done means:** A CardDAV account's contacts show in the Contacts screen and edits round-trip, with no protocol-specific code above the store.

**Exit gate:** `make test` exits 0 with the five tests. Against the Docker Stalwart, add a card on the server and see it arrive within one cycle, then edit it in Pavillion and see it on the server.

## Open questions for Andrew

- S-Q1. Answered 2026-12-30 by Andrew: the running Stalwart advertises `urn:ietf:params:jmap:contacts`. S-1 still records the version and the properties that round-trip.
- S-Q2. Is a CardBook/Betterbird vCard export available to test with? (plan Q6)
- S-Q3. When a sender is approved for remote images, should those website pictures download when the mail arrives, so the letter is ready before it is opened? The Lock today loads them on open.

## Working log

- 2026-10-16 Opened from old plan §8 and §10. Decisions: local-only fallback, unknown-field preservation, `vcard.c`, the rolodex nav, autocomplete merge.
- 2026-10-16 Andrew: CalDAV/CardDAV come after the JMAP contacts and calendars phases. Added S-5, a CardDAV adapter with the shared `dav.c` client, Basic auth over TLS, and a per-server net thread.
- 2026-10-30 Lock only. Remote images are a local flag on the contact, default off. Remember on the mail banner is this phase, and only when the sender is already in a book. A book does not grant the flag. The flag is not synced. S-1 was not started.
- 2026-12-23 Lock only. S-2 copies the D Lock split table footer. S-1 was not started.
- 2026-12-25 Lock only. Andrew asked that Remember be written down for S-3. With the flag on, opening a later letter from that contact loads remote pictures without asking. Prefetch stores the letter. Website pictures wait until that viewing. After the first load, the saved copies are ready for the next open of that letter. Whether those pictures should download when the mail arrives is S-Q3. S-1 was not started. O-2 was not started.
- 2026-12-30 Lock only. Andrew paused mail after O-4 and asked Contacts to mirror Mail: smart collections, a contact list, and an in-place editor. Starters are All Contacts, Recently added, and Recently modified. The letter bar sits in the list header, A–Z and 0–9, fitted to the width. This break runs through CardDAV. S-Q1 is answered: Stalwart advertises JMAP Contacts. Timeline and the CRM tabs stay later. L-3 is next. S-1 was not started. The agent does not commit.
- 2026-12-30 S-1 in progress. Andrew started S-1 without waiting for L-3 CI. Container and fixture advertise JMAP Contacts. Stalwart 0.16.26. Sync, commands, and fixture work are underway. S-2 was not started. The agent does not commit.
- 2026-12-30 S-1 still in progress. Address books and contacts sync after each remote mail walk. `addressbook.list`, `contact.list`, and `contact.get` are real. Fixture Unity covers the first walk, a ContactCard/set delta, and unknown JSContact fields. `make test` is 358 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. Against the container, `andrew@test-a.local` as `s1gate` in a temporary workdir stored Ada Lovelace, then stored Ada Byron after ContactCard/set. The probe card was restored, `account.remove` deleted the keyring entry, and the live profile was not opened. The row stays In progress until CI is green and Andrew accepts. S-2 was not started. The agent does not commit.
- 2026-12-30 S-1 still in progress. CI on `1d729d2` ([52870345424](https://github.com/500Foods/Pavillion/actions/runs/52870345424)): fedora failed `push_fallback_test`, windows-core failed `delta_more_test` while still in Contacts and then hit the 15-minute cap, macos-core passed. Advertising contacts on every fixture Session made every mail walk also sync books and cards. The fixture now advertises contacts only with `contacts=1`. Contacts tests, the capability checks, and prefetch ask for that flag. `make test` is 358 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. The repair is uncommitted. S-2 was not started. The agent does not commit.
- 2026-12-30 S-1 still in progress. CI on `2337f79` ([52876975802](https://github.com/500Foods/Pavillion/actions/runs/52876975802)): fedora and macos-core passed. windows-core finished Unity 358/0 and was cancelled at 15 minutes during Vitest. Andrew asked to speed the fixture and raise the cap. Each CI job now sets `timeout-minutes: 25`. Mail `/jmap/api` calls use `jmap-api-mail.jq`. Recorded fixtures load once. The handler reads state and body from the filter output. `make test` is 358 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. The repair is uncommitted. S-2 was not started. The agent does not commit.
- 2026-12-30 S-1 complete, step 89. Andrew asked to close it. CI on `5a50f24` (run 52885794617) is green for `fedora`, `macos-core`, and `windows-core`. windows-core finished in 11m22s. The phase stamp is `0.90.0`. S-2 was not started. The agent does not commit.
- 2026-12-30 S-2 in progress. Andrew chose nested collections, Mail-like collection settings, header create for collections and books, book rename and delete in S-2, strips and radial marks on the nav and the list, marks in keywords columns, Contacts list zoom like the Mail list, and the container check before the live profile. The Lock was written first. The agent does not commit.
- 2026-12-30 S-2 still in progress. Live review: account rows take the Mail icon and color and the stored contact count; the list toolbar puts a vertical border after the filter disclosure. The one-row list is the persisted letter A. `make test` is 363 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. The agent does not commit.
- 2026-12-30 S-2 still in progress. Andrew kept full address book names, left Rename as the book rename, and left the editor for S-3. Address book rows show a contact count. Nav names ellipsize. The Contacts list Domain chip groups by the first email domain. All clears the letter. The Mail and Contacts list toolbars show icon, name, and `>` between parts. The Lock was written first. `make test` is 363 Unity tests, 2 Rust tests, and 789 Vitest tests, exit 0. The agent does not commit.
- 2026-12-30 S-2 still in progress. Andrew asked for full path names, standard toolbar sizes, one Contacts count badge, shrink-to-fit nav marks, a wider prompt field, and an inverted pressed letter. Mail and Contacts both show the full path. Every prompt is wider. Contacts keeps one count badge. The Lock was written first. `make test` is 363 Unity tests, 2 Rust tests, and 793 Vitest tests, exit 0. The agent does not commit.
- 2026-12-31 S-2 complete, step 90. Andrew accepted the window. CI on `0c54257` (run 52923833979) is green for `fedora`, `macos-core`, and `windows-core`. windows-core finished in 14m21s. The phase stamp is `0.91.0`. S-3 was not started. The agent does not commit.
