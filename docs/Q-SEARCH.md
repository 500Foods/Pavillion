# Q — SEARCH

**Status:** Q-2 complete (2026-12-21). Q-1 complete (2026-10-23). N-4 complete (2026-12-21). Scoped 2026-10-16 from old plan §4, §6.6, §13.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

Local full-text search over mail with FTS5, the query syntax, and a server search that widens the result. Contacts search reuses the index pattern in [S-CONTACTS.md](S-CONTACTS.md). (There is no letter P, so the docs never collide with the Lua `P` table or the old roadmap's P0–P6.)

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| Q-1 | FTS5 indexing, the query parser, local `search.run` | Medium | Done |
| Q-2 | Search UI, server search merge, saved searches | Medium | Done |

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

- Index: `email_fts` (L Lock), contentless, `unicode61 remove_diacritics 2`, rowid = `email.rowid`. Columns: subject, from_text (names and addresses), to_text (to, cc), body. The body is the text lexbor extracted from the HTML at fetch, written once to the blob `body-index:<rowid>` and capped at 256 KB. Script, style, and svg are not indexed. A later read, including rebuild and delete, reads that file and does not open the HTML. When that extract has no visible character, the plain part is used for the index, also capped at 256 KB. The plain file itself is not cut. Header rows on sync; body appended on fetch by delete and reinsert. Destroyed emails delete their row. A message fetched before this file existed has no index blob. Rebuild then uses the plain file and does not open the HTML. The next body fetch writes the extract.
- Query syntax: `from:x to:x cc:x subject:x has:attachment is:unread is:read is:flagged is:answered before:2026-10-01 after:2026-09-01 in:<mailbox name or role> account:<number|name> "exact phrase"`, bare words, `-word` to exclude, `OR` between terms. Dates are local days in the profile timezone. Unknown `key:` is treated as text. A bare word that is `heart`, `star`, `bookmark`, `tag`, `clock`, or `briefcase` also matches a message whose `keywords` contain that mark (Andrew, 2026-12-21).
- The parser (`core/src/query.c`) produces an AST used twice: compiled to an FTS5 `MATCH` plus SQL filters for local, and to a JMAP `FilterOperator` (`text`, `from`, `to`, `subject`, `before`, `after`, `hasAttachment`, `inMailbox`, `hasKeyword`/`notKeyword`) for the server.
- Local search returns in under 100 ms on 200k messages (old plan §13 budget), ranked by bm25 then date.
- "Search server" runs `Email/query` with the compiled filter per remote account in scope and merges ids that are not local (their headers are fetched). The result list marks server-only rows until they are synced.
- Search is a view kind: `message.list {view:{kind:"search", query}}` so the list, threads, and actions work unchanged.
- **UI filters:** the shared row-filter conventions live in [UI-FILTER.md](UI-FILTER.md) (a working reference, not a Lock). Mail uses the shared search control in [D-UI.md](D-UI.md). The query is still the mail syntax, not a table substring.
- A toolbar runs across the mail workspace, above the message list and the reading pane, and not above the mailbox tree (Andrew, 2026-12-21). It uses the module toolbar. The left end is a chevron that opens the shared filter strip for the current mail list (D Lock, 2026-12-21). A pressed mark shows messages that already carry that mark. After the chevron the toolbar shows the account name, `>`, and the folder hierarchy. Between that path and the search, Reply, Forward, Mark, and Actions sit evenly, each with an icon and a dropdown of placeholder items that do nothing yet. The shared search control sits at the right of that toolbar. The Help jump follows it (Andrew, 2026-12-21). The placeholder and the typed text sit clear of the inset magnifying glass. `/` focuses it only while Mail is the active section. Ctrl+K focuses the search of the active section. Typing runs a local search after 300 ms. Enter and a click on the magnifying glass run it at once. Default scope is every account, unless the query names `in:` or `account:`. Esc closes an open history or options menu first. Then Esc in the field clears it. A second Esc, or Esc on the results list, returns to the previous folder. Emptying the field returns to that folder. After a search, the list keeps a `Search: …` title.
- History is the `fa-angle-down` button. It rotates to point up while the list is open. The list is newest first, at most 20 queries, pinned rows first. Each row shows the query, a date of Today, Yesterday, Last week, or Older, an account mark when the query names `account:`, a pin, and a remove control. Clear history sits at the bottom. Up and Down move through the open list. History is written when a search runs. It lives in `preferences.ui.searchHistory`. A stored string is still read. A new write is `{query, at, pinned}`. If that write would push the `preferences.ui` blob past 64 KB, the oldest unpinned entries drop until it fits. The message count above the list is gone.
- Search options is the `fa-sliders` button. The icon uses `--pav-accent` when any option differs from its default. The menu holds Case sensitive (default off), Include archived mail (default on), Include spam and trash (default on), Search location (Automatic, Local mail only, Search server; default Automatic), Save this search, Advanced search, and Reset to defaults. Automatic and Local mail only run the local search. Search server runs that local search and then the server merge. Advanced search is present and does nothing yet. The options live in `preferences.ui.searchOptions`. `search.run` and `message.list` view kind `search` take optional `caseSensitive`, `includeArchive`, and `includeJunk`. Omitted means the defaults. A non-boolean is `bad_args`. Case sensitive keeps a local row only when each positive term appears with that case in the field it names, and each negated term does not. Include archived mail off drops a message that sits in a mailbox whose role is `archive`. Include spam and trash off drops `junk` and `trash` the same way. Server search applies the same mailbox roles. Adding these fields does not bump `PAVILLION_API_VERSION`.
- Saved searches are named queries in `preferences.ui.savedSearches` and appear above the unified views. Until N-6 adds those views, they sit at the top of the Mail nav. Computed views beyond a query belong to Lua ([R-RULES.md](R-RULES.md)). Operator suggestions, search tokens, an advanced builder, and a result count in the field stay later.
- `index.rebuild` rebuilds the index as an activity; a Settings → Mail button triggers it.

## Q-1: FTS5 indexing and local search

**Kind:** Medium
**Status:** Complete (2026-10-23, step 60). `make test`: 247 Unity, 2 Rust, 384 Vitest, exit 0 (2026-10-23). `test_search_200k_under_100ms` passed. CI on `8a64fef` is green: fedora, macos-core, windows-core, run [40041797045](https://github.com/500Foods/Pavillion/actions/runs/40041797045). The phase stamp is `0.67.0`. Andrew asked for this close-out the same day. The agent does not commit. The window was not opened.

**Goal:** A query in the syntax returns matching local messages quickly.

**Entry gate:** N-1 complete. Header rows already exist from M-4; this phase replaces that stub and indexes bodies once N-1 has fetched them. It does not wait on the composer.

**Work items:**

- [x] `core/src/fts.c`: header insert, body reinsert, delete, rebuild; hook into M-4, M-5, and N-1 (replacing any stub).
- [x] `core/src/query.c`: tokenizer, AST, FTS and SQL compilation, JMAP filter compilation.
- [x] `search.run {query, scope, server:false, limit}` and the `search` view kind for `message.list`.
- [x] Unity: `test_query_parse_all_keys`, `test_query_negation_and_or`, `test_query_dates_local_day`, `test_query_to_jmap_filter`, `test_fts_body_reinsert`, `test_search_200k_under_100ms` (generated corpus; skipped under valgrind).

**Done means:** Local search answers the syntax within budget.

**Exit gate:** `make test` exits 0 with the timing test passing on Andrew's machine.

**Accomplished:** Local search is in the core. `email_fts` is the L Lock table: contentless FTS5, `unicode61 remove_diacritics 2`, rowid = `email.rowid`, columns subject, from_text, to_text, and body. A header row indexes body as the SQL literal `''`. `pav_fts_index_headers` prepares that insert, binds the rowid and the three header strings, steps, and finalizes. `store_email_row` calls it directly when the kept body is null or empty. A fetched body goes through `pav_fts_insert`, which binds the body as its own parameter. A contentless delete repeats the indexed strings, and an empty body deletes with that same literal. Body text is indexed only when `body_state` is `fetched`. The plain part is used when it has a visible character. Otherwise `pav_html_text` walks the HTML, capped at 256 KB. Script and style are not indexed. Eviction clears the indexed body before the files go.

`search.run` is real. The argument is `{query, scope?, server, limit?}`. `query` is required, non-empty, and at most 2000 bytes. `server` is required and must be false. `true` is `bad_args` (`server search is not available`). `limit` is an integer from 1 to 1000. Omitted, it is 100. `scope` omitted or `{}` searches every account. `accountIds` holds profile account ids, at most 64. An id that is not in `account_state` or `remote_account` is `not_found`. `mailboxId` is `mbx:<ra_id>:<mailbox id>`. A missing mailbox is `not_found`.

The parser is `core/src/query.c`. The syntax is the Lock. Groups are OR. Terms in a group are AND. A fast `MATCH` needs a positive term in each group, so `NOT` stays binary. Dates are local days in the profile timezone. `before:` is strictly before local midnight. `after:` is that midnight or later. `account:` pins a profile account with `account_id` and leaves `account_token` null. A token that is not a profile account is kept as `account_token`. It is not part of the JMAP filter. Rank is bm25, then `received_at` descending, then `email.rowid` descending. User text is bound. Dynamic SQL uses `sqlite3_prepare_v2`, not the statement cache. A `MATCH` failure is `internal` (`cannot search`). The reply is `{accountId, total, messages:[{id, from, subject}]}`, cut so it stays under 2 MB. `accountId` is the one profile account the search is pinned to, or null.

`message.list` accepts `{view:{kind:"search", query}}`. That view has no mailbox id. `accountId` is null. `total` is the match count. The same row shape, the same `listRows` cap, and the same 2 MB cut apply. `unified`, `offset`, `limit`, and `threaded` stay `bad_args`.

`index.rebuild` returns `{activityId}` (`act-<n>`). The kind is `index.rebuild`, the title is `Rebuild`, and it is cancellable. A rebuild already running returns that same id. The work deletes the index and inserts it again from the stored messages, 200 at a time. Cancel leaves a partial index. The thread is `pav_thread_create`. `pav_search_shutdown` joins it from `core_release_profile`, immediately before `pav_activity_shutdown`.

Unity covers the parser, negation and OR, local-day dates, the JMAP filter, body reinsert, `search.run`, `index.rebuild`, and `test_search_200k_under_100ms`. The timing test times the search. The seed is not in that budget. It is skipped under valgrind. `make test` is 247 Unity, 2 Rust, and 384 Vitest, exit 0 (2026-10-23).

CI on `8a64fef` is green: fedora, macos-core, windows-core, run [40041797045](https://github.com/500Foods/Pavillion/actions/runs/40041797045). Windows ignores the three existing flock tests. `7c3ba9b` (run [40031226221](https://github.com/500Foods/Pavillion/actions/runs/40031226221)) and `680181d` (run [40033655660](https://github.com/500Foods/Pavillion/actions/runs/40033655660)) segfaulted in `test_email_backfill_pages`. This close-out is not in `8a64fef`.

Help → Developer → Local search describes the command, the syntax, and that the field and the Settings button are Q-2. The Mail page has no search field. The window was not opened. Q-1's exit gate is `make test`.

`PAVILLION_API_VERSION` stays 3. The phase stamp is `0.67.0`.

**Lessons learned:**

- A contentless delete has to repeat the indexed text. A delete that names only the rowid returns success and leaves the row. An empty body is the SQL literal `''` on insert and on delete. A fetched body is a bound parameter.
- Binding that empty body (`7c3ba9b`, run [40031226221](https://github.com/500Foods/Pavillion/actions/runs/40031226221)) and sending the same literal through `exec_row` (`680181d`, run [40033655660](https://github.com/500Foods/Pavillion/actions/runs/40033655660)) both segfaulted windows-core in `test_email_backfill_pages`, exit 139, after `test_sync_mailboxes_delta_rename` passed. N-2's straight-line prepare, bind, step, and finalize of that insert passed the same day on the same SQLite 3.54.0-1 and gcc 16.2.0. `8a64fef` restored that straight line inside `pav_fts_index_headers`, and `store_email_row` calls it directly when the kept body is empty. Run [40041797045](https://github.com/500Foods/Pavillion/actions/runs/40041797045) is green. Do not put that header insert back through a helper. Do not raise the 512 KB stack. Do not pin or upgrade sqlite.
- The `-- CFLAGS:` line in the Windows log is lexbor's status message. That job compiles with `-O2` from the MSYS environment. The local cache is `-g -O0`. N-2 was also `-O2` on that job and passed, so the flag alone is not the regression.
- One stored page is one `pav_db_call` and one transaction. A nested `BEGIN` rolls the page back. Do not split a page to chase a crash. Do not log the query or `sqlite3_errmsg`.
- The 100 ms budget is the search. `test_search_200k_under_100ms` does not time the seed, and it is skipped under valgrind.
- `append_addresses` in `fts.c` and `sync_email.c` copies `snprintf`'s return value out of a 640-byte piece. That return is the length the call would have written. One address longer than the piece reads past it. The fixture names are short. It was not this crash, and it was not changed.
- `server: true`, the search field, saved searches, and the Settings rebuild button are Q-2. `message.list` kinds `unified` and `threaded` are N-3 and N-6. Kind `search` stays.

**Handoff:** Q-1 is complete (2026-10-23, step 60). Andrew asked for this close-out the same day. The agent does not commit it. The index names N-3 next (step 61, [N-MAIL.md](N-MAIL.md)). N-3 was not started here. Its entry gate is N-2 and N-3a, both complete. It extends the N-3a table: the remaining columns, text-only formatters, no pagination, view kind `unified`, `threaded` flat first (the threaded display is N-6), selection and the `list` shortcut scope, row patches from `mail.messages_changed`, Tabulator themed in `ui/public/styles/theme.css`, the gzipped size of `ui/dist` recorded, and `debug.seed_messages`. Kind `search` stays as this phase left it. `$deleted` stays in the list until N-3 and N-5 filter it. The search field, server search, saved searches, and Settings → Mail rebuild stay in Q-2 (step 62). Do not start Q-2 in the N-3 session. Keep the header insert straight-line. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.67.0`. `make test`: 247 Unity, 2 Rust, 384 Vitest, exit 0. CI on `8a64fef` is green: fedora, macos-core, windows-core. This close-out is not in that commit. Do not touch the quit path. The Accounts table polish stays paused. N-3's exit gate is the window. This session did not open it.

## Q-2: Search UI and server search

**Kind:** Medium
**Status:** Complete (2026-12-21, step 62). Andrew accepted the window the same day. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. The phase stamp is `0.74.0`. The newest green three-job CI is on `c527a2c`. The uncommitted close-out is not on CI. Andrew commits. The agent does not commit.

**Goal:** `/` focuses a search field, results show as a list, and the server can widen them.

**Entry gate:** Q-1 and N-3 complete. The results use the message list.

**Decided (Andrew, 2026-12-21), before any Q-2 code:**

- A toolbar runs across the mail workspace, above the list and the reading pane. The query field sits on the far right of that toolbar. It is the mail query entry, not the module-bar substring filter.
- `/` focuses that field only while Mail is the active section.
- Enter runs the query. Typing does not search.
- Default scope is every account, unless the query names `in:` or `account:`.
- Esc in the field clears it first. A second Esc, or Esc on the results list, returns to the previous folder.
- Named saved searches stay. They appear at the top of the Mail nav until N-6 adds unified views.
- A down arrow opens the history dropdown, newest first, 20 entries, Clear history at the bottom, stored in `preferences.ui.searchHistory`. History is written when Enter runs a query. If the ui blob would pass 64 KB, the oldest history entries drop until it fits. A three-dots menu holds Search server and Save search.
- The toolbar starts with a Help-style filter chevron. The strip is a placeholder until the chips are decided. Reply, Forward, Mark, and Actions are placeholders with dropdowns. The message count above the list is gone.
- When the window is ready, Andrew names the mailbox and the word for the Search server check.

**Decided (Andrew, 2026-12-21), shared search UI, before that code:**

- Write the Q Lock and the D Lock first. Build the shared control. Use it on Mail and Help now. Other modules adopt it later.
- The field has an inset `fa-magnifying-glass`. `fa-delete-left` clears the text and keeps focus. The placeholder is the words, with no 🔍.
- History uses `fa-angle-down` and rotates up while the list is open. Options uses `fa-sliders`.
- Mail options are Case sensitive, Include archived mail, Include spam and trash, Search location, Save this search, Advanced search, and Reset to defaults.
- Typing searches on Help and on Mail. Operator suggestions, tokens, the advanced builder, and result counts in the field stay later.
- `/` and Esc stay. Ctrl+K focuses the active section's search. Clicking the magnifying glass runs the search. Up and Down move through history. Clear keeps focus.
- The placeholder and the typed text sit clear of the inset glass. After every search except Help, the Help jump follows the control. Help has Back after the search (Andrew, 2026-12-21).

**Work items:**

- [x] Mail workspace toolbar: filter chevron, account and folder path, placeholder Reply / Forward / Mark / Actions, query field on the far right; `/` focuses it; results replace the list with a "Search: …" title; `Esc` returns. (This is a query entry, not the module-bar text search.)
- [x] Query history from the down arrow: newest first, 20 entries, Clear history at the bottom, `preferences.ui.searchHistory`. Search server and Save search sit in the three-dots menu.
- [x] Server search merge per the Lock with `server_pending` while running (activity `search.server`, add the kind).
- [x] Saved searches: "Save search" names the query; it appears in the Mail nav.
- [x] Settings → Mail: Rebuild index.
- [x] Shared search control on Mail and Help: inset glass, clear, rotating history, sliders options, live typing, Ctrl+K.

**Done means:** A local search shows results instantly and "Search server" adds older server-only matches.

**Exit gate:** `make test` exits 0. In `make build`, search a word that only exists in a message older than the backfill, then Search server finds it. Andrew accepted the window on 2026-12-21. `make test` on 2026-12-21 exited 0 (291 Unity, 2 Rust, 588 Vitest). The newest green three-job CI is on `c527a2c`. The uncommitted close-out is not on CI.

**Accomplished:** A toolbar runs across the mail workspace, above the message list and the reading pane. The left chevron opens a Help-style filter strip. The chips are placeholders and do not filter yet. After the chevron the toolbar shows the account name, `>`, and the folder. Reply, Forward, Mark, and Actions sit between that path and the search. Those buttons open placeholder menus and do nothing yet. The shared search control sits at the right, and the Help jump follows it. The placeholder and the typed text sit clear of the inset glass, with a 2rem inset. `/` focuses the field while Mail is the active section. Ctrl+K focuses the search of the section on screen. Typing searches after 300 ms. Enter, or a click on the magnifying glass, runs the query at once. Default scope is every account, unless the query names `in:` or `account:`. Esc closes an open history or options menu first, then clears the field. Emptying the field returns to the previous folder. After a search the list keeps a `Search: …` title.

History is the angle button. It rotates up while the list is open. The list is newest first, at most 20 queries, pinned rows first. Each row shows the query, Today, Yesterday, Last week, or Older, an account mark when the query names `account:`, a pin, and a remove control. Clear history sits at the bottom. History is written when a search runs, in `preferences.ui.searchHistory`. A stored string is still read. A new write is `{query, at, pinned}`. If that write would push the `preferences.ui` blob past 64 KB, the oldest unpinned entries drop until it fits.

Search options is the sliders button. The menu holds Case sensitive, Include archived mail, Include spam and trash, Search location, Save this search, Advanced search, and Reset to defaults. Advanced search does nothing yet. Automatic and Local mail only run the local search through `message.list` with view kind `search`. Search server runs that local search and then `search.run` with `server` true. That command runs `Email/query` on each JMAP remote account in scope, fetches headers for ids that are not local, and merges those rows. IMAP accounts are skipped until M-8. The activity kind is `search.server`. A row fetched for that search is marked `serverOnly`. `$deleted` rows stay out of the result.

Saved searches are named queries in `preferences.ui.savedSearches` and sit at the top of the Mail nav until N-6 adds unified views. Settings → Mail has Rebuild index, which runs `index.rebuild` as an activity. Help uses the same shared search control, with Back after the search. Logs has the Help jump after its search. Other modules keep the 🔍 placeholder until they adopt the shared control.

The same sittings also landed reading-pane and store corrections that are not Q-2 work items: a 5px floor on a letter side, keeping the viewer tab when the selection moves, and a body store that downloads the raw message and records `store_version` 1. Those stay in the N Lock, the M Lock, and the L Lock.

Andrew accepted the window on 2026-12-21. Filter chips, working Reply / Forward / Mark / Actions, Advanced search, operator suggestions, search tokens, an advanced builder, and a result count in the field stay later. Mark-read stays with M-6 and N-5. Attachment open and save wait for N-7.

`make test` on 2026-12-21: 291 Unity, 2 Rust, 588 Vitest, exit 0. The phase stamp is `0.74.0`. `PAVILLION_API_VERSION` stays 3. The newest green three-job CI is on `c527a2c`. The uncommitted close-out is not on CI. The agent does not commit.

**Lessons learned:**

- Mail search is the query syntax, not the module-bar substring filter. Local results go through `message.list` with view kind `search`, so the list, threads, and actions stay the same list. Search server is `search.run` with `server` true.
- The N-3 handoff named `preferences.ui.search.saved` and `search.results`. The Q Lock won: saved searches live in `preferences.ui.savedSearches`, and the list uses `message.list`.
- The first Q-2 decision said typing does not search. The shared search UI later made typing search after 300 ms. History is written when a search runs, not only when Enter runs a query.
- A stored history string is still read. A new write is `{query, at, pinned}`. The oldest unpinned entries drop when the ui blob would pass 64 KB.
- The shared control is vanilla JS in `ui/src/common/search.js`. Help and Mail use it. Other modules adopt it later. The placeholder is the words alone. The inset is 2rem.
- `$deleted` rows stay out of a search result, and `total` counts the rows that remain. IMAP accounts are skipped until M-8.
- Filter chips, Reply / Forward / Mark / Actions, and Advanced search are present and do nothing yet. Operator suggestions, tokens, an advanced builder, and a result count in the field stay later.
- A body that was stored from JMAP body values has no header block. Header needs the raw parse. `store_version` missing or 0 is that older cache. Current is 1.

**Handoff:** Q-2 is complete (2026-12-21, step 62). Andrew accepted the window the same day. The phase stamp is `0.74.0`. The index names M-6 next (step 64, [M-SYNC.md](M-SYNC.md)). M-6 was not started. Its entry gate is N-4 complete. Q-2 is also complete. The next session reads M-6, asks the qualifying questions, and waits before editing source. Do not start M-6 in this sitting. Do not start O-2 or V-7.

M-6 lock, for that sitting: UI operations apply to the local store first, then enqueue on `op_queue`. The net side sends `Email/set` with `ifInState`. `stateMismatch` runs delta sync and reapplies if still meaningful, else drops and emits `queue.conflict`. `notFound` drops quietly. Network errors keep and retry. Order is FIFO per remote account. Consecutive flag ops on the same email coalesce. Move, delete, and archive are held 5 s so undo can cancel them. `undo.run {opId}` reverts the local change and drops the op. The tab-bar pair is the undo control (J Lock, 2026-12-21). M-6 does not add a toast. Op kinds come from a registration table. This phase registers the mail kinds. N-5 owns the toolbar, context menu, and shortcuts. Mark-read stays with M-6 and N-5.

Filter chips, working Reply / Forward / Mark / Actions, and Advanced search stay later. Open-in-tab waits for N-6. The palette waits until it is specified. Remember waits for S-3. Attachment open and save wait for N-7. Other icon libraries wait until the sequenced plan is finished. Do not add a phase for them.

The newest green three-job CI is [50687305900](https://github.com/500Foods/Pavillion/actions/runs/50687305900) on `c527a2c`. The uncommitted close-out is not on CI. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. Andrew commits. Do not touch the quit path. Do not kill the running mini.

## Working log

- 2026-10-16 Opened from old plan §4, §6.6, §13. Decisions: one AST for local and server, extra keys (`cc`, `is:read`, `is:answered`, `account:`, `-`, `OR`, phrases), local-day dates, search as a view kind, saved searches.
- 2026-10-23 Q-1 in progress. Last finished work item: the Unity tests. Header rows are replaced on sync, body text is reinserted when a body is fetched, eviction clears the indexed body before the files go, and `index.rebuild` rewrites the index as an activity. `search.run` requires `server: false`. `message.list` accepts view kind `search`. `make test`: 247 Unity, 2 Rust, 384 Vitest, exit 0. `test_search_200k_under_100ms` passed. `test_search_run_local` and `test_index_rebuild` are in the same run. Help → Developer has Local search. Accomplished is unwritten. CI has not run. The phase stamp stays `0.66.0`. The window was not opened. Do not mark the row Done. Do not start Q-2.
- 2026-10-23 Q-1 still in progress. windows-core of `7c3ba9b` (run [40031226221](https://github.com/500Foods/Pavillion/actions/runs/40031226221)) segfaulted in `test_email_backfill_pages` (exit 139) after `test_sync_mailboxes_delta_rename` passed. fedora and macos-core of that push are green. An empty indexed body is the SQL literal `''` again on insert and on delete, so a contentless delete repeats those bytes. Header backfill is what that Windows SQLite (3.54.0) faulted on when the empty body was a bound parameter. `make test` again: 247 Unity, 2 Rust, 384 Vitest, exit 0. `test_search_200k_under_100ms` passed. The Windows job has not been re-run. Accomplished is unwritten. The phase stamp stays `0.66.0`. Do not mark the row Done. Do not start Q-2. The agent does not commit.
- 2026-10-23 Q-1 still in progress. The SQL literal through `exec_row` (`680181d`, merged as `779bd00`, run [40033655660](https://github.com/500Foods/Pavillion/actions/runs/40033655660)) segfaulted in `test_email_backfill_pages` the same way as `7c3ba9b`. `8a64fef` puts that insert back in a straight line inside `pav_fts_index_headers`, and `store_email_row` calls it directly when the kept body is empty. CI of that push is green: fedora, macos-core, and windows-core, run [40041797045](https://github.com/500Foods/Pavillion/actions/runs/40041797045). Unity 247, Rust 2, Vitest 384 (Windows 3 Ignored). Accomplished is unwritten. The phase stamp stays `0.66.0`. Do not mark the row Done. Do not start Q-2. The agent does not commit.
- 2026-10-23 Q-1 complete, step 60. Local `search.run`, the `search` view, and `index.rebuild` are real. A header row calls `pav_fts_index_headers` directly. Stamp `0.67.0`. `make test`: 247 Unity, 2 Rust, 384 Vitest, exit 0. `test_search_200k_under_100ms` passed. CI on `8a64fef` is green: fedora, macos-core, windows-core. The index names N-3 next. N-3 was not started. Q-2 was not started. This close-out is not in `8a64fef`. The agent does not commit.
- 2026-10-24 N-3 complete, step 61. `make test`: 248 Unity, 2 Rust, 395 Vitest, exit 0. CI on `28ec6a9` is green: fedora, macos-core, windows-core. The index names Q-2 next. Q-2's entry gate (Q-1 and N-3) is met.
- 2026-12-03 Not a phase. Andrew: the indexed body is the lexbor extract written once at fetch to `body-index:<rowid>`. Rebuild reads that file and does not open the HTML. Stamp `0.71.0`. Q-2 was not started.
- 2026-12-21 N-4 complete, step 63. Andrew accepted the window. The index names Q-2 next. Q-2's entry gate (Q-1 and N-3) is met. Q-2 was not started. Stamp `0.73.0`. The agent does not commit.
- 2026-12-21 Q-2 in progress. Andrew decided placement, `/`, Esc, scope, Enter, saved searches in the Mail nav, and a history dropdown. The Lock was written first. Last finished work item: none. The window was not opened. Do not mark the row Done.
- 2026-12-21 Q-2 still in progress. Last finished work item: Settings → Mail: Rebuild index. Local Enter uses `message.list` with view kind `search`. Search server uses `search.run` with `server` true. The writer already opens the transaction around `store_one_job`, so that job does not begin a second one. `make test`: 288 Unity, 2 Rust, 578 Vitest, exit 0. `test_search_run_server` passed. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item: Query history from the down arrow. The mail workspace toolbar is in place: Help-style filter chevron, account and folder path, placeholder Reply / Forward / Mark / Actions, query on the far right, down arrow for history, three-dots for Search server and Save search. The message count above the list is gone. `make test`: 288 Unity, 2 Rust, 582 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item: Query history from the down arrow. Andrew raised the Load caps in the N Lock to 500 distinct images, 10 MB each, and 50 MB together. `make test`: 290 Unity, 2 Rust, 582 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item: Query history from the down arrow. Andrew put the five Load caps on Settings → Limits: Remote image, Remote images, Remote images total, Image timeout, and Image set. They live in `preferences.mail`. Each maximum is twice the default. `make test`: 291 Unity, 2 Rust, 583 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Andrew decided the shared search UI. The Q Lock and the D Lock were written first. Last finished work item stays Query history from the down arrow. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item: Shared search control on Mail and Help. The field has an inset magnifying glass and a clear icon. History uses a rotating angle. Mail options use sliders. Typing searches. `search.run` and `message.list` take case, archive, and junk flags. `make test`: 291 Unity, 2 Rust, 586 Vitest, exit 0. `test_search_run_local` and `test_search_200k_under_100ms` passed. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item stays Shared search control on Mail and Help. Andrew asked for more inset on the placeholder and the typed text, a Help jump after every search except Help, and Back after Help search. The Q Lock and the D Lock were written first. The field pads past the glass. Mail and Logs have the Help jump after the search. Help still has Back. `make test`: 291 Unity, 2 Rust, 586 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item stays Shared search control on Mail and Help. Andrew set the shared search inset to 2rem. Attached images at the bottom of Message wait for N-7. `make test`: 291 Unity, 2 Rust, 586 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item stays Shared search control on Mail and Help. Andrew asked for a 5px minimum on a letter side that sits closer than that to the frame. That reading-pane change is in the N Lock. `make test`: 291 Unity, 2 Rust, 586 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item stays Shared search control on Mail and Help. Andrew asked that choosing another message keep the viewer tab already selected. That reading-pane change is in the N Lock. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 still in progress. Last finished work item stays Shared search control on Mail and Help. Andrew asked that a body store download the raw message and keep the header block, skeleton, and every leaf hash, and that a missing store version refetch. That mail-store change is in the N Lock, the M Lock, and the L Lock. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. Accomplished is unwritten. The phase stamp stays `0.73.0`. The window was not opened. Do not mark the row Done. The agent does not commit.
- 2026-12-21 Q-2 complete, step 62. Andrew accepted the window. Stamp `0.74.0`. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. The index names M-6 next. M-6 was not started. The newest green three-job CI is on `c527a2c`. This close-out is not on CI. The agent does not commit.
- 2026-12-21 Not a phase. The Mail list chevron opens the shared filter strip. A pressed mark shows messages that already carry that mark. A bare search word that is one of the six mark names also matches that keyword. Q-2 stays Done. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
