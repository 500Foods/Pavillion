# M — SYNC

**Status:** M-1 through M-7 complete (M-7 on 2026-12-23). Q-2 complete (2026-12-21). N-5 complete (2026-12-23). M-8 is not started. The index names N-6.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

The network and the sync engine: HTTP through libcurl, JMAP session discovery, initial and delta sync, the mutation queue, and push. Mail first; contacts, calendars, and files reuse the same engine with their own types ([S-CONTACTS.md](S-CONTACTS.md), [T-CALENDAR.md](T-CALENDAR.md), [U-FILES.md](U-FILES.md)). Tasks ([X-TASKS.md](X-TASKS.md)) sync over CalDAV after T-7, on that DAV client, not as a JMAP tasks capability. Notes ([Y-NOTES.md](Y-NOTES.md)) reuse the files sync of one account. Sending is [O-COMPOSE.md](O-COMPOSE.md).

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| M-1 | Per-server network threads, a curl multi handle each, caps, retries, redaction | Hard | Complete |
| M-2 | JMAP session discovery, `account.test`, remote accounts, capabilities | Medium | Complete |
| M-3 | Sync supervisor, Identity and Mailbox sync, `mailbox.list`, `sync.state` | Medium | Complete |
| M-4 | Email initial sync: headers, first page, background backfill, threads | Medium | Complete |
| M-5 | Delta sync: `/changes`, `cannotCalculateChanges`, deletes | Medium | Complete |
| M-6 | Mutation queue: optimistic apply, `ifInState`, conflicts, coalescing, undo | Hard | Complete |
| M-7 | Push: EventSource, debounce, backoff, polling fallback, network and resume | Medium | Complete |
| M-8 | IMAP/SMTP backend behind the same table (mail only) | Hard | Not started |

Protocol order (K Lock): JMAP first. M-8 (IMAP/SMTP) comes right after daily-driver JMAP mail (index milestone 3), and CalDAV/CardDAV are S-5 and T-7.

Kind: **Easy** is one module and a test. **Medium** crosses one boundary. **Hard** is a new thread model or a new protocol.

## How a session works

1. Read Resume in [PAVILLION_PLAN.md](../PAVILLION_PLAN.md), the Status column above, and the previous phase's Status, Accomplished, Lessons learned, and Handoff.
2. Re-read only this phase: Goal, Entry gate, Work items, Done means, Exit gate. Open the lock section this phase cites.
3. Ask the qualifying questions. Wait for approval before editing source.
4. Do this phase only. Check a work item `[x]` only after its check has passed. Defer with `[~]`, one line, and the phase it moves to.
5. Before marking complete, write Status, Accomplished, Lessons learned, and Handoff, update the Status column here and in the index, and append the Working log. Before that, update `ui/src/help/pages.js` for what this phase changed: augment, replace, fix, or extend the user page, or add a Developer section when the user page has nothing new. Then stop.
6. A sitting that ends early sets Status to **in progress**, names the last finished work item, and leaves the rest unchecked.

Leave Accomplished, Lessons learned, and Handoff off a phase that has not started. Sync phases test against the fixture server first and the Stalwart container second ([W-SHIP.md](W-SHIP.md) W-2). Never against Andrew's live accounts in an automated test.

## Lock

### Owner and threads (the F-6 decision, revised 2026-10-16)

- JMAP, IMAP, and sync live in the C core (L2), with libcurl and Jansson. Rust does none of it. The UI never calls a mail server; the main window's CSP could not allow it anyway.
- Threads (extends the C-CORE thread table):

| Thread | Owns | Does not touch |
| --- | --- | --- |
| Core | The profile, the command queue; reads through the read pool. Answers UI commands. When the sync thread is between pages, `sync.now`, an account change, a secret change, a removal, and the poll run here and return. During a page write they are queued and the core does not wait | curl, the write connection, a page apply |
| Sync | One thread. Account supervisors, applying a net completion, and `pav_db_call` for those pages. Started in `pav_sync_boot` and joined at the start of `pav_sync_shutdown`, before the supervisors are freed | The command queue, curl |
| Store writer | The only write connection; every mutation through the write queue ([L-STORE.md](L-STORE.md) Lock) | curl |
| Net (one per server endpoint) | Its own `CURLM` multi handle, the transfers of every account on that server, that server's EventSource streams and timers | SQLite, other servers' handles |
| Work pool (2) | CPU work: MIME parse, sanitize, FTS text, rule evaluation hand-off. A net completion posts that work here and returns (Andrew, 2026-12-20) | SQLite, curl |
| Command workers (2) | `PAV_CMD_WORKER` commands, including `message.get` | The core queue |
| Script | Lua ([R-RULES.md](R-RULES.md)) | SQLite, curl |
| Log, Event | as in H and G | |

- **Servers are independent.** There is one net thread per server endpoint: the scheme, host, and port of a JMAP API URL, an IMAP or SMTP server, or a DAV base. Each thread has its own multi handle, and every account on that server shares it. Every easy handle sets `CURLOPT_HTTP_VERSION` to `CURL_HTTP_VERSION_2TLS`. The multi handle sets `CURLMOPT_PIPELINING` to `CURLPIPE_MULTIPLEX`, `CURLMOPT_MAX_HOST_CONNECTIONS` to 2 plus one for each EventSource queued or live on that server, and `CURLMOPT_MAX_CONCURRENT_STREAMS` to the per-server cap (6). Two connections stay available for API calls. Each EventSource takes one more connection, because a stream that falls back to HTTP/1.1 occupies a whole connection. Two logins on one host therefore do not fill the API slots. A request that starts while a stream is open uses `CURLOPT_FRESH_CONNECT`. The stream uses a fresh connection and is not reused. HTTP/1.1 pipelining is never turned on.
- A slow, hanging, or failing server stalls only its own thread. No request to another server ever waits on it, in the net layer or on the sync thread. The core thread never blocks on a net thread or on a page write. It posts sync commands when the sync thread is busy and returns to the next UI command. Completions go to the sync thread, which is what calls `pav_db_call` for a page.
- Thread lifetime: a server's thread starts when its first account starts syncing and stops when its last account is disabled or removed. Endpoints are keyed after the Session's `apiUrl` and redirects resolve, so `/.well-known/jmap` on the mail domain and the API host map to one thread. The count is bounded by servers (a handful of tenants), not by logins.
- This replaces both plan §2.1's thread per login and the first draft's single shared net thread (M-Q1, resolved by Andrew 2026-10-16). Isolation is per server, not per login. Per-login state is still a **supervisor** struct (a state machine) on the sync thread. The core thread does not sit inside that machine.
- Caps, each a whole number from 1 to 32. Settings → Limits writes them through `prefs.set`, and they apply to the running net threads:
  - per server: `preferences.sync.maxInFlightPerServer`, default 6
  - per account: `preferences.sync.maxInFlightPerAccount`, default 2, and never stored above the server cap, so one account can't starve its neighbours
  - when an account is the only one with queued or in-flight work on that server, it uses the server cap
  - optional overall cap: `preferences.sync.maxInFlightTotal`, unset by default (no limit). The running process still takes it only through `pav_net_set_overall_cap`
- The overall cap is an atomic counter shared by the net threads. A request waiting for it stays queued on its own server and never holds another server's slot.
- What crosses to the UI: commands and ids, summaries in pages of at most 500, never message bodies in bulk.

### HTTP rules

- TLS is required, verified against the system trust store. No "accept invalid certificate" toggle. An optional per-account pinned CA path (`ca_file`) for internal endpoints. It comes from the account's profile field `caFile` (B Lock): `account.test` takes it as an argument, and whatever builds a `PavJmapCtx` for an account sets `ctx->ca_file` from it.
- Timeouts: connect 10 s, request 60 s (uploads and downloads use a low-speed limit instead: 1 KB/s for 30 s). EventSource has no request timeout. `PavReq.timeout_ms` of 0 keeps 60 s. A caller that wants one attempt presets `retry_count` to `PAV_NET_RETRY_MAX - 1`.
- An open's Email/get is one attempt and 10 s (N Lock). Its raw download is one attempt at the 60 s cap. A failed Email/get does not start that download, on an open or a prefetch. The download runs only when that get returned a message that still needs the file. Prefetch and sync keep 60 s and the retry policy. `cancelled` aborts an in-flight easy handle on that server thread before the next perform. The server thread drops its mutex before `curl_multi_remove_handle` and before `on_done` (Andrew, 2026-12-11). A sync caller drops `g_sync_mu` before `pav_net_wakeup`: wakeup takes the server mutex, and `on_done` takes `g_sync_mu`. A request that has not started is finished without removing a null handle. Quit calls `pav_net_cancel_all` before the worker is joined. A request submitted after that is finished as cancelled and is not sent. The progress callback still aborts when it sees the flag. The caller waits until that completion and does not free the request while the transfer still holds it.
- Retry: 429 and 503 honor `Retry-After` (seconds or date), else exponential backoff 1 s → 5 min with ±20 % jitter. Network errors back off the same way. 401 goes to `error:auth` and stops that account (K Lock). Other 4xx are not retried.
- Redaction: the debug transfer log (only at `debug` level, subsystem `http`) prints method, host, path without query, status, bytes, and duration. Never headers, never bodies. `CURLOPT_VERBOSE` is never on.
- Every transfer has an activity or a parent activity, and the cancel flag aborts it from the progress callback.
- User agent `Pavillion/<version>`.
- **Streaming I/O:**
  - Blob downloads stream to a temp file in the blob directory through `CURLOPT_WRITEFUNCTION`, then are renamed into place when complete. Uploads stream from disk through `CURLOPT_READFUNCTION` with a known `Content-Length`.
  - Nothing over 1 MB is held whole in memory. The exceptions are JMAP JSON responses, already capped by `maxSizeRequest` and the paging rules, and bodies deliberately capped for rendering (N Lock).
  - `PavReq` has `download_path` and `upload_path`, and a body buffer is only for small requests.
  - **Parse on the net thread.** Jansson parses the response there, the supervisor's reducer turns it into the rows or the error it asked for, and the DOM and the raw buffer are freed before anything is posted to the sync thread. The core queue never carries a sync body. At most one response is parsed at a time on that thread; the other finished transfers wait as bytes on the socket or in curl's own buffers, still under the in-flight cap.

### Backend table (was plan §2.4)

```c
typedef struct PavBackend {
    const char *kind;                      /* "jmap", "imap" */
    int (*connect)(PavSup *s);             /* session or login */
    int (*sync_mailboxes)(PavSup *s);
    int (*sync_emails)(PavSup *s, int initial);
    int (*fetch_body)(PavSup *s, int64_t email_rowid);
    int (*apply)(PavSup *s, const PavOp *op);   /* flags, move, delete */
    int (*submit)(PavSup *s, int64_t outbox_id);
    int (*query)(PavSup *s, const char *filter_json, int64_t req_id);
    int (*push_start)(PavSup *s);
} PavBackend;
```

`JmapBackend` is the full account (mail, contacts, calendars, files by capability). `ImapBackend` (M-8) is mail only. Nothing in the UI knows which backend an account uses.

### JMAP sync (was plan §5)

Launch. `pav_sync_boot` registers each enabled JMAP account and does not open its Session. The page calls `sync.now` with no account id five seconds after the splash has finished fading out (`pav-splash-closed`). That event comes after the local store has painted and every enabled icon library is ready. An account added after boot, a secret change, and the Update button still connect at once. The poll retries an account that already connected. It does not start one that is still waiting for that first `sync.now`. `cannotCalculateChanges` is unchanged.

1. **Session:** GET the session URL (follow `/.well-known/jmap` redirects). Cache the Session in `account_state.session_json`. Use `apiUrl`, `downloadUrl`, `uploadUrl`, `eventSourceUrl`, `primaryAccounts`, and `capabilities` limits. When the account's saved `apiUrl` is an `https` URL (K-Q15), method calls post there instead, and the cached session's `downloadUrl`, `uploadUrl`, and `eventSourceUrl` keep their paths and take that URL's origin before they are stored. A login may expose several JMAP accounts (shared mailboxes or calendars); each is a `remote_account`. When the Session `state` changes, refresh caps and remote accounts.
2. **Initial sync** (no `sync_state` for the type): `Identity/get`, then every mailbox. A single `Mailbox/get` with `ids: null` stops at the server's `maxObjectsInGet`. Stalwart returns a normal list of exactly that many when more exist. The client sends `Mailbox/query` with `calculateTotal: true`, then `Mailbox/get` of those ids, and repeats until `position` reaches `total` or a page comes back short. The page size is the Session's core `maxObjectsInGet`, and at most 500 so one page stays under the 1 MB type-response cap. A saved tree whose row count is already at that cap is not finished: the next sync reads `Mailbox/query` `total`, and a larger total runs the walk again. Changes never recover mailboxes the capped get left out. The stored Mailbox state is the `state` from `Mailbox/get`, written when the walk finishes. Each page upserts. The walk does not delete the mailbox rows first: `email_mailbox` references `mailbox` with `ON DELETE CASCADE`, and deleting every folder would drop every message link. When the walk finishes, mailbox ids the server did not return are deleted, and only those links go with them. A state change in the middle clears the saved Mailbox state and restarts the walk once. It does not delete the folder rows before the new walk has stored them. Then per mailbox, Inbox and Sent first, `Email/query` sorted `receivedAt desc`, first page 500, then backfill newest-first in pages of 500. Header backfill runs to the end of the mailbox: offline mail is the point, and a header row is small. It is idle work. A page waits while that server has a user command in flight (open, search, send, flag) and resumes when the command completes. It never waits on another server. `Email/get` with header properties only (`id, threadId, mailboxIds, keywords, size, receivedAt, sentAt, messageId, inReplyTo, references, subject, from, to, cc, bcc, replyTo, preview, hasAttachment, blobId`) via back-reference (`#ids`) in the same request. Record each `/get` state. The sync thread is posted the reduced rows, not the JSON body (HTTP rules). `mail.messages_changed` and `mail.mailboxes_changed` wait until that account leaves `syncing`, and they are posted only if a page changed rows. The account stays `syncing` through the body wave, so those events wait until that wave finishes. `sync.state` and the activity pie still update on each page. A flag change made in the app still posts `mail.messages_changed` at once. The page holds the mailbox-tree and message-list refresh while any account is `syncing`. When every account in that update is idle, the page waits 200 ms and then refreshes the tree and the list once (Andrew, 2026-12-24).
3. **Delta sync:** `Mailbox/changes`, `Email/changes`, `Thread/changes` with `maxChanges` 500, or the Session's `maxObjectsInGet` when that is lower, looping while `hasMoreChanges`. One changes request at a time for an account: the next call needs the state from the previous response. Sending those pages together would repeat work, not shrink it. The net thread may still carry several accounts, or a body fetch beside a sync, up to the caps above. Fetch created and updated headers; delete destroyed. On `cannotCalculateChanges` for Email or Thread, drop that type's local data for the remote account and rerun initial sync for it. For Mailbox, clear the saved Mailbox state and walk the folders again. Folders the server still returns stay, and so do their message links.
4. **Push:** one EventSource per login, at that Session's `eventSourceUrl` with `types=*&closeafter=no&ping=60`. When the URL contains `{types}`, `{closeafter}`, or `{ping}`, those placeholders are replaced. When it has none of them, the query is appended. Not one per account and not one per remote account: the events already name the account id. The stream opens after that login's first successful Session. A `StateChange` is RFC 8620: `@type` `StateChange` and a `changed` map of account id to type names. On `StateChange` for a remote account, run the matching `/changes` for the named types, debounced 500 ms. A change that arrives while that login is still syncing waits until the login is idle, then runs delta. Reconnect with backoff 1 s → 5 min, ±20 %. The stream has no request timeout and no low-speed abort. A stream that receives no bytes for 120 s is a drop (Andrew, 2026-12-23). While the stream is live, the 2-minute poll does not run. If push is unavailable or fails three times in a row, poll every 2 minutes (`preferences.sync.pollSeconds`) and keep trying push every 15 minutes. A 401 on the stream goes to `error:auth` and stops that login. Network change and resume from suspend (L1 hooks; NetworkManager over D-Bus and logind `PrepareForSleep` on Linux, both optional) trigger an immediate delta sync and a fresh EventSource. A delivered message is stored and `mail.messages_changed` fires. `mail.new_mail` stays N-8.
5. **Bodies:** a body store downloads the raw message through `downloadUrl` and GMime parses it (Andrew, 2026-12-21). `Email/get` still runs when `blobId` is missing, so the download can name the blob. Prefetch after headers still follows `fetch_bodies` (`recent` = last 30 days) for rows that have never been fetched. The same wave also upgrades every fetched row whose `store_version` is missing or behind, even outside that window, and even when `fetch_bodies` is `none`. The account stays `syncing`. The same `sync.mail` activity keeps running, and its progress becomes that body count: posted when the count is known, at most every 5 seconds while downloads are in flight, and once when they finish. There is not one activity per message. In flight for that account follows the cap above. Stored text and HTML are the full decoded parts. The mailbox tree and the message list refresh once after every account in that update is idle, then 200 ms, and not when the headers are stored. Owned by N-1. The N Lock owns `store_version`.
6. **Attachments:** the raw parse stores every leaf hash with the body (Andrew, 2026-12-21). From N-7, each leaf is extracted with GMime file streams to a temp file, hashed from that file, and moved into the shared store. A whole part is not held in memory. Opening, saving, and preview are N-7.
7. **Mutation queue** (`op_queue`): UI operations apply to the local store first, then enqueue. The net side sends `Email/set` with `ifInState` set to the last known Email state where sensible. `stateMismatch`: run delta sync, reapply if still meaningful (flags and moves patch `keywords/…` and `mailboxIds/…` rather than replacing, so they are idempotent), else drop and emit `queue.conflict`. That account's queue waits until the sync leaves `syncing` before it sends the mismatched op again, so a retry cannot cancel the sync that is refreshing Email state (Andrew, 2026-12-26). A successful `Email/set` stores `newState` as that remote account's Email state. `notFound` on an email: drop quietly. Network errors: keep and retry with backoff; the queue survives restarts. Order is FIFO per remote account; consecutive flag ops on the same email coalesce. Op kinds come from a registration table (M-6), so other docs add their own (drafts in O-1, cards in S, events in T). Every mail op flushes at once (Andrew, 2026-12-23). There is no 5 s hold. A flush that finishes one op and starts the next stays on the same stack frame. It does not call itself. Pavillion threads have 512 KB stacks (C Lock). A mail mark stays local: `mark.set` does not enqueue, and a sync still keeps the six local marks when it stores the server keywords.
8. **Undo:** every N-5 mail action goes on the tab-bar undo stack (J Lock, Andrew, 2026-12-23): flags, junk, move, archive, delete, permanent delete, and mailbox create, rename, delete, move, and subscribe. `undo.run {opId}` reverts that op. When the op is still `pending`, it reverts the local change and drops the op, so the server never sees it. When the op is already `done`, it applies the inverse locally and enqueues that inverse, which flushes at once. Redo re-runs the original command. A permanent delete (`Email/set destroy`) and a mailbox delete can be undone only while that op is still `pending`. After the server has destroyed the message or the mailbox, `undo.run` returns `conflict`. An op that is `sending` is `conflict`. The tab-bar Undo and Redo buttons are the control. There is no undo toast.
9. **Bandwidth:** headers first, then raw body downloads for the rows the body wave selects. Batch method calls up to the server's `maxCallsInRequest` and `maxObjectsInGet`; respect `maxSizeRequest` and `maxConcurrentRequests`.
10. **Other types:** `AddressBook`, `ContactCard`, `Calendar`, `CalendarEvent`, and `FileNode` use the same pattern, gated on capability presence in the Session.

### Account states

`idle`, `syncing`, `offline` (network down, retrying), `locked` (keyring), `error:auth`, `error:server` (repeated 5xx after backoff cap), `disabled`. `sync.state` events carry the state and a short `detail`. The Update button and the tree's account row show them.

## M-1: Network thread and curl multi

**Kind:** Hard
**Status:** Complete (2026-10-19, step 46).

**Goal:** The core makes concurrent HTTPS requests on one net thread per server, with the Lock's caps, retries, cancel, and redaction. A stalled server never delays another.

**Entry gate:** K-2 and W-2 complete.

**Work items:**

- [x] `core/src/net.c`, `core/include/pav_net.h`: `pav_net_start/stop`, a server registry (`pav_net_server_for(url)` creates or reuses the endpoint's thread and multi handle), `pav_net_request(PavReq *)` routed to that server's thread with method, URL, headers (auth added on the net thread through K-2's `PavAuth.apply`, with the secret read just for that request), body or upload file, download-to-file option. `on_done` posts status, the headers the caller named (`Retry-After`, `Content-Type`), and the reduced result. The raw body is freed on the net thread (HTTP rules, "Parse on the net thread"). HTTP/2 settings are the Lock's.
- [~] Wake the multi loop with `curl_multi_wakeup` (curl ≥ 7.68) on new requests. Timers through `curl_multi_timeout`. — Deferred to M-3; the `pthread_cond_signal` + `curl_multi_perform` loop works for M-2's single-request-per-redirect pattern.
- [x] Caps (per server, per account, and the optional overall cap), the retry policy, timeouts, cancel through the activity flag, TLS settings, optional `ca_file`.
- [x] Redacted debug transfer log.
- [x] Unity against the fixture server: `test_net_start_and_stop`, `test_net_simple_get`, `test_net_post_with_body`, `test_net_streaming_download_to_file`, `test_net_streaming_upload_from_file`, `test_net_per_account_cap`, `test_net_per_server_cap`, `test_net_retry_on_429_with_retry_after`, `test_net_retry_on_503_backoff`, `test_net_401_not_retried`, `test_net_release_account_exits_thread`, `test_net_overall_cap`, `test_net_ca_file_rejected_for_wrong_ca`, `test_net_server_for_matches_url`.
- [x] Link `libcurl` in CMake and `build.rs`.

**Done means:** Twenty requests across four accounts on two fixture servers run up to six per server and two per account. A hung server A leaves server B's requests unaffected, and a 429 waits as told.

**Exit gate:** `make test` exits 0 with the thirteen tests and two fixture server instances started by `make test`.

### Accomplished

- `pav_net_start/stop` initialize/cleanup the net subsystem with `curl_global_init/cleanup`.
- `pav_net_server_for(url)` keys servers by scheme+host+port, creates one `PavNetServer` with its own `CURLM *` multi handle per endpoint, and reuses existing servers for the same host.
- `pav_net_request(PavReq *)` queues requests to the server's thread, which dispatches them respecting per-server (6), per-account (2), and optional overall caps.
- `should_retry` excludes SSL verification errors and write errors; 429/503 honor `Retry-After` (seconds), falling back to exponential backoff (1s → 5min with ±20% jitter); 401 and other 4xx are not retried.
- Requeued items are re-enqueued for the server thread to pick up after the backoff delay.
- Streaming download writes to `download_path`; upload reads from `upload_path`.
- Redacted transfer log at `debug` level, subsystem `http`, with method, host, path (no query), status, bytes, duration.
- `ThreadingHTTPServer` in the fixture enables concurrent slow-response tests.
- All 120 Unity tests and 134 Vitest tests pass. `make build` CSP check passes.

### Lessons learned

- The fixture server initially used `HTTPServer` (single-threaded), which serialized `?slow=1` requests and caused cap tests to time out with only 1 completion. Switching to `ThreadingHTTPServer` fixed this.
- `curl_multi_setopt(CURLMOPT_MAX_HOST_CONNECTIONS, 2)` per the Lock limits concurrent HTTP/1.1 connections. With 6 concurrent requests against an HTTP/1.1 fixture, only 2 connections are available, so 3 batches of 2 × 2s = 6s. The per-server cap test timeout was increased to 8s to accommodate this.
- `CURLE_WRITE_ERROR` must not be retried — it indicates a write callback failure (e.g., body exceeds 2 MB), and retrying would reuse freed memory since the `PavReq` lives on the caller's stack.
- The overall cap's `g_overall_in_flight` counter was not decremented on request completion, permanently blocking further requests. Fixed with a dedicated mutex.
- Requeued retry items must be re-enqueued to the server's queue; the original code only set `in_flight = 0` without adding the item back, causing the item to be lost.

### Handoff

M-1 implements the net thread and curl multi infrastructure with caps, retries, and redaction. The `pav_net_*` API is real and tested against the fixture server. M-2 can build on `PavReq` and `pav_net_request` to implement JMAP session discovery and `account.test`. The `curl_multi_wakeup` approach for immediate dispatch of new requests (vs. the current `pthread_cond_signal` + `curl_multi_perform` loop) is deferred to M-2.

## M-2: JMAP session, `account.test`, remote accounts

**Kind:** Medium
**Status:** Complete (2026-10-19, step 47).

**Goal:** Given a URL and credentials, the core discovers the session, lists capabilities, and records remote accounts.

**Entry gate:** M-1 complete.

**Work items:**

- [x] `core/src/jmap.c`: `pav_jmap_parse_session`, `pav_jmap_build_request`, `pav_jmap_post`, `pav_jmap_parse_response`. Request builder with `using`, `methodCalls` with call ids and back-references. Response parser with per-method errors and `stateMismatch`/`cannotCalculateChanges` detection. Session parser maps JMAP URN capability keys to `mail`, `submission`, `contacts`, `calendars`, `sieve`, `files`, `websocket`.
- [x] `account.test` registered as `PAV_CMD_WORKER`, activity kind `account.test`. 2026-10-19 fix: early failures return not-ok, relative `Location` resolved case-insensitively, and the test now actually begins and ends an `account.test` activity ([API.md](API.md)). Follows 302/301/307/308 redirects (max 3) using the `Location` header captured by `CURLOPT_HEADERFUNCTION`. A domain alone derives `https://<domain>/.well-known/jmap`. Returns capability names, limits, accounts, and session state. Does not add tasks or github. Runs on the net thread, returns data through the worker queue.
- [~] On account add and at supervisor start: store the Session, create or update `remote_account` rows, handle Session `state` change. — Deferred to M-3 (sync supervisor).
- [x] Unity on fixtures: `test_session_parse_stalwart`, `test_session_redirect_wellknown`, `test_account_test_reports_caps`, `test_account_test_bad_password`, `test_account_test_bad_args`, `test_remote_accounts_from_session`.

**Done means:** `account.test` against the fixture server reports capabilities and follows the `.well-known/jmap` redirect. `make test` exits 0.

**Exit gate:** `make test` exits 0.

### Accomplished

- `core/src/jmap.c`: `pav_jmap_parse_session` parses a JMAP Session, extracting `apiUrl`, `downloadUrl`, `uploadUrl`, `eventSourceUrl`, `state`, `primaryAccounts`, `accounts` (as JSON), and boolean capability flags for mail, submission, contacts, calendars, sieve, files, and websocket. Capability URN mapping: `urn:ietf:params:jmap:mail` → `has_mail`, `urn:ietf:params:jmap:submission` → `has_submission`, `urn:ietf:params:jmap:contacts` → `has_contacts`, `urn:ietf:params:jmap:calendars` → `has_calendars`, `urn:ietf:params:jmap:sieve` → `has_sieve`, `urn:ietf:params:jmap:files` → `has_files`, `urn:ietf:params:jmap:websocket` → `has_websocket`.
- `core/src/account_test.c`: `pav_account_test` calls `do_account_test` which starts the net layer, sends a GET to the session URL, and follows up to 3 redirects (302/301/307/308) by extracting the `Location` header from response headers via `CURLOPT_HEADERFUNCTION`. The `account_test_done` callback copies the body and Location header before freeing `resp_headers` and `body_out`. The final response is parsed as a JMAP session and mapped to capability names, limits, and accounts.
- `core/src/net.c`: Added `CURLOPT_HEADERFUNCTION` (`header_callback`) and `CURLOPT_HEADERDATA` set to `&item->hctx` (the `HeaderCtx` within `NetReqItem`), capturing response headers into `req->resp_headers`. The `header_callback` stores headers as-is in a JSON object for caller retrieval (Location, Retry-After, Content-Type).
- `core/src/net.c`: Fixed `pav_net_stop` to drain queued items and fire their callbacks with `status_code = 0` when `s->stop` is set, preventing the net thread from busy-looping on requeued retry items with future `ready_at_ms`.
- `tests/support/jmapfix.sh` (then `jmapfix.py`): responses are HTTP/1.1 with a `Connection: close` header, so curl opens separate connections for concurrent requests and the server closes cleanly after each response.
- `docs/API.md`: Updated `account.test` to `State: real (M-2)`.
- `core/src/activity.c`: Added `"account.test"` to `k_kinds[]`.
- `core/src/dispatch.c`: Registered `account.test` as `PAV_CMD_WORKER`.

### Lessons learned

- `CURLOPT_HEADERDATA` must point to the `HeaderCtx` struct (`&item->hctx`), not the `NetReqItem` itself. Casting the `NetReqItem*` to `HeaderCtx*` reads unrelated struct fields as the headers pointer, causing the callback to silently skip all headers and leaving `Location` empty.
- When following redirects, the `on_done` callback fires on the net thread while the caller waits on a condition variable. The callback must copy out `body_out`, `status_code`, and any header fields (Location) before freeing `resp_headers` and `body_out`, because `complete_request` frees the curl handle immediately after the callback returns.
- `pav_net_stop` must handle requeued retry items (with future `ready_at_ms`) by draining them and firing callbacks, otherwise the net thread busy-loops and `pav_net_stop`'s `pav_thread_join` hangs forever.
- The fixture server must send `Content-Length: 0` on 302 responses with no body, or curl reports `CURLE_RECV_ERROR (56)` when the connection closes before curl expects it.
- `http.server.ThreadingHTTPServer` with `protocol_version = "HTTP/1.1"` and `Connection: close` allows curl to open separate connections for concurrent requests, which is required for the per-server cap test.

### Handoff

M-1's net layer is complete and tested. M-2 adds `account.test`, JMAP session parsing, and redirect following on top of it. The `remote_account` table exists in the L-1 schema; M-3 will populate it from the session and start the sync supervisor. The `curl_multi_wakeup` optimization (deferred from M-1) can be added in M-3 when sync polling starts.

## M-3: Supervisor, Identity and Mailbox sync

**Kind:** Medium
**Status:** Complete (2026-10-21, step 53). Andrew accepted the window the same day. The container exit gate passed the same day. `make test`: 184 Unity, 2 Rust, 349 Vitest, exit 0.

**Goal:** Every enabled account keeps its identities and mailboxes in the store, and the UI can list them with counts.

**Entry gate:** K-3 and E-4 complete, and K-3's exit gate verified against the W-2 Stalwart container (`make it-up`, `make it-seed`): in `make build`, add `andrew@test-a.local` and `alice@test-a.local` (tenant A) and `bob@test-b.local` (tenant B) with Override session URL `https://localhost:1443/.well-known/jmap`; each Test shows capabilities, all three are listed with numbers 001–003 after a restart, a wrong password on Test shows one error and no loop, and `rg -a` over the workdir finds none of the test passwords (`pavtest-pw`, set by `tests/stalwart/seed.sh`; Stalwart requires at least 8 characters) ([K-ACCOUNTS.md](K-ACCOUNTS.md) K-3 and K Lock, Accounts).

The UI half of this gate (the `make build` steps above) is Andrew's to run before M-3a starts. The server half (`make it-up`, each account's Session with `apiUrl` on 1443, 401 on a wrong password) passed on 2026-10-19.

**Gate status (2026-10-21):**
- K-3 and E-4 are complete, and the server half passed on 2026-10-19.
- H-4 and D-10 are complete (accepted 2026-10-21). Neither is in this entry gate. The Accounts table polish stays paused and does not block M-3.
- Andrew, 2026-10-21: two live JMAP accounts are saved, Test returns the expected services for both, and a wrong password fails. He asked to open M-3 on that report.
- The written UI script was not rerun: three container accounts (`andrew@test-a.local`, `alice@test-a.local`, `bob@test-b.local`), numbers 001–003 after a restart, and `rg -a` for `pavtest-pw`. Since 2026-10-20 Save on a blank form adds an account (K-Q13).
- Andrew, 2026-10-21, answered yes and yes. The live-account report is the UI half of this gate. This sitting is M-3a only (supervisor, stored Session, account states, `sync.now`). M-3b and M-3c stay for later sittings. The 2026-10-19 decisions below stay. Automated tests use the fixture, not the live accounts.

**Handoff for a cold-start agent (2026-10-20):**
- **Rules:** read [AGENTS.md](../AGENTS.md) first, then this file's Lock and the M-3 section.
  - Update the Lock docs before the code, in the same round.
  - Bash tooling only, no Python.
  - Never stage or commit; Andrew alone commits.
  - Never commit or touch `PAVILLION_BUILD`.
  - Logs go to the DB only (`pav_log`), never stderr or files.
  - Never write to `/fvl/git`.
  - Secrets are read only through `pav_secret_get`, are never cached unlocked, never logged and never exported.
- **Gate:** `make test` locally, plus all three CI jobs (`fedora`, `macos-core`, `windows-core`) green on the push. None is `continue-on-error`. A macOS or Windows break is fixed in the same round. Do not rerun or push CI yourself.
  - **Portability:** paths go through `pav_path_is_absolute` / `pav_path_parent` (Windows drive paths). macOS needs `_DARWIN_C_SOURCE`. Vitest path checks must normalize `\` to `/`.
- **Stalwart test server:** `tests/stalwart/` holds `compose.yaml`, `config.json`, `VERSION` (pinned v0.16.26) and `seed.sh` ([W-SHIP.md](W-SHIP.md)).
  - `make it-up` creates the test CA in `build/stalwart-tls`, starts the container on `https://localhost:1443` and seeds two domains and five accounts, all with password `pavtest-pw`.
  - `make it-seed` reseeds, `make it-down` stops the container, and `make it-reset` also wipes `build/stalwart-data`.
  - Integration tests: `PAVILLION_IT=1 make test-it`, only against this container.
  - An account added against it sets `caFile` to `build/stalwart-tls/test-ca.crt`.
- **Uncommitted:** at hand-off the tree had only the 2026-10-20 docs-only status round uncommitted: `docs/TABULATOR.md`, `docs/D-UI.md`, `docs/M-SYNC.md` and `PAVILLION_PLAN.md`, plus last round's Tabulator fixes if Andrew has not committed them. Check `git status`, and do not build on uncommitted Tabulator work.

**Work items:**

- [x] `core/src/sync.c`: one `PavSup` per enabled account, started after `core ready`, stopped on remove or disable; account states and `sync.state` events; `sync.now {accountId?}`.
- [x] Each `PavJmapCtx` the supervisor builds sets `ca_file` from the account's `caFile` (M Lock, TLS). No context is built outside tests before M-3, so this lands with `sync.c`.
- [x] `Identity/get` and `Mailbox/get` initial; `Mailbox/changes` and `Identity/changes` delta (polling every 2 minutes until M-7).
- [x] Commands `mailbox.list {accountId?}` (nodes in the [E-TREE.md](E-TREE.md) contract shape: `id`, `parentId`, `kind`, `label`, `role`, `order`, `unread`, `total`, `hasChildren`, `swatch`), `identity.list`. Event `mail.mailboxes_changed`.
- [x] Activity `sync.mail` per account with detail per step.
- [x] 401 path per the K Lock; keyring locked path.
- [x] Unity on fixtures: `test_sync_mailboxes_initial`, `test_sync_mailboxes_delta_rename`, `test_sync_401_stops_account`, `test_mailbox_list_tree_shape`.
- [x] Moved from W-2: `tests/support/record.sh` (curl and jq) records a scrubbed Session, `Mailbox/get`, and `Identity/get` from the W-2 container into `tests/support/fixtures/`. `jmapfix.sh` serves a file when the method and arguments match. The scripted mailboxes stay for every other call ([W-SHIP.md](W-SHIP.md) Lock, Fixture server).
- [x] Moved from W-2: `tests/stalwart/seed.sh` creates missing role mailboxes and a mailbox named Later (idempotent). Seeding the `tests/corpus/` messages stays in M-4.
- [x] `pav_jmap_parse_session` takes the account id from the object key and mail from `accountCapabilities`. Unity: `test_recorded_session_keeps_mail_account`. The fixture Session uses that shape.
- [x] An Identity method is sent with `urn:ietf:params:jmap:submission` when the account advertises it. A method error reads RFC `type` as well as `code`. The fixture rejects `Identity/get` without submission, and its `cannotCalculateChanges` error uses `type`.
- [x] Initial mailbox sync pages. `Mailbox/query` with `calculateTotal`, then `Mailbox/get` of each id page. The page is the Session's core `maxObjectsInGet`, at most 500. The walk ends when `position` reaches `total` or a page is short. The Mailbox state is written when the walk finishes. Unity: `test_sync_mailboxes_paged`.
- [x] A saved mailbox tree whose row count is already at `maxObjectsInGet` reads `Mailbox/query` `total`. A larger total runs the paged walk again. Changes do not recover mailboxes the capped get left out. Unity: `test_sync_mailboxes_refill`.

**Done means:** Mailboxes and unread counts for the accounts in Settings are in the store and update on change.

**Exit gate:** `make test` exits 0. Against the container: create a mailbox from another client (or the container's admin API), and within one poll `mail.mailboxes_changed` fires and `mailbox.list` shows it.

### Decisions (2026-10-19)

- Row 53 stays one phase. M-3a, M-3b, and M-3c are sittings inside it, each ending with `make test` green and a review commit; a sitting that ends early marks M-3 in progress and names the last finished sub-phase.
- Every remote account in the Session with the `mail` capability is synced, not only the personal one.
- `ra_id` is the composite string `<accountId>/<jmapAccountId>`.
- `mailbox.list` returns one root node per account (`kind: "account"`, `swatch` from the account color) with that account's mailboxes under it. Mailbox node ids are `mbx:<ra_id>:<mailboxId>`.
- Sibling order: the server's `sortOrder`, then role (inbox, drafts, sent, archive, junk, trash, then none), then name.
- The poll timer runs on the core thread (timed wait in the core queue loop), since sync decisions are the core's (Lock, threads). Net threads only carry transfers.
- A locked keyring is retried on `sync.now` and on the next poll. Watching libsecret's `locked` property is deferred.
- `curl_multi_wakeup` stays deferred; 2-minute polling does not need it.
- Recording uses a separate `tests/support/record.sh` (curl and jq, secrets scrubbed), not a proxy mode in `jmapfix.sh` ([W-SHIP.md](W-SHIP.md) Lock, Fixture server).
- Seeding the `tests/corpus/` messages moved to M-4, the first phase that syncs email. M-3 seeds mailboxes only.
- The exit gate's new mailbox is created with `Mailbox/set` by curl as `andrew@test-a.local` against `https://localhost:1443/jmap/`.

### M-3a: Supervisor, Session, and account states

**Scope:** `core/src/sync.c` with `PavSup` and the JMAP backend's `connect`; start after `core ready`, stop on disable or remove; store the Session in `account_state.session_json`, upsert `remote_account` rows, refresh on Session `state` change; `ca_file` from `caFile`; states `idle`, `syncing`, `offline`, `locked`, `error:auth`, `error:server`; `sync.state` events, `sync.now`, activity `sync.mail`; the 401 and locked-keyring paths.

**Tests:** `test_sync_401_stops_account`, plus Unity tests that the Session and `remote_account` rows are stored and that a locked keyring gives `locked` with no retry loop.

**Acceptance:** `make test` exits 0. Against the container, `sync.now` leaves all three gate accounts `idle` with `remote_account` rows and `session_json` stored.

### M-3b: Identity and Mailbox sync, `mailbox.list`, `identity.list`

**Scope:** `jmapfix.sh` serves `Identity/get`, `Identity/changes`, `Mailbox/get`, and `Mailbox/changes` with a mutable state; initial and delta reducers on the net thread; `sync_state` per type; the 2-minute poll; `cannotCalculateChanges` reruns the initial sync for that type; commands `mailbox.list` and `identity.list`; event `mail.mailboxes_changed`.

**Tests:** `test_sync_mailboxes_initial`, `test_sync_mailboxes_delta_rename`, `test_mailbox_list_tree_shape`, `test_sync_mailboxes_cannot_calculate`.

**Acceptance:** the M-3 exit gate.

### M-3c: Recorded fixtures and seeded mailboxes

**Scope:** `tests/stalwart/seed.sh` creates mailboxes (idempotent); `tests/support/record.sh` records the first real Session and responses from the container into `tests/support/fixtures/`, scrubbed of secrets; `jmapfix.sh` serves them.

**Tests:** `test_recorded_mailbox_get_replay`.

**Acceptance:** `make test` exits 0, a reseed is idempotent, and `rg` finds no secrets in `tests/support/fixtures/`. Passed 2026-10-21: 181 Unity, 2 Rust, 349 Vitest. A second `make it-seed` created nothing.

### M-3d: Stalwart Session shape

**Scope:** `pav_jmap_parse_session` keeps the account id from the object key and copies `accountCapabilities` onto the capabilities object sync already reads. An inner `id`, or a `capabilities` object, is still accepted when the RFC fields are absent. The fixture Session uses the RFC shape.

**Tests:** `test_recorded_session_keeps_mail_account`. The existing mailbox sync tests then run against that shape.

**Acceptance:** `make test` exits 0. Passed 2026-10-21: 182 Unity, 2 Rust, 349 Vitest.

### M-3e: Identity submission and method error type

**Scope:** `Identity/get` and `Identity/changes` go out with `urn:ietf:params:jmap:submission` in `using` when that account advertises it. An account without it syncs mailboxes only. A JMAP method error is read from `type`, then from `code`, including the fixture's nested `error` object.

**Tests:** the existing mailbox sync tests. The fixture returns `unknownMethod` with `type` when `using` omits submission, and `cannotCalculateChanges` with `type` on an unknown `sinceState`.

**Acceptance:** `make test` exits 0. Passed 2026-10-21: 182 Unity, 2 Rust, 349 Vitest.

### M-3f: Paged mailbox list

**Scope:** An initial mailbox sync, and a `cannotCalculateChanges` resync, walk `Mailbox/query` then `Mailbox/get`. The page size is the Session's core `maxObjectsInGet`, and at most 500. `calculateTotal: true`. The walk stops when `position` reaches `total`, or when a page is short and `total` was absent. Rows from earlier pages are replaced on the first page of a walk. The Mailbox `sync_state` is written when the walk finishes. A `state` change between pages clears the rows and starts the walk once more. `Mailbox/changes` sends `maxChanges` of that same page size. The fixture answers `Mailbox/query` from its mailbox list and can advertise a small `maxObjectsInGet`.

**Tests:** `test_sync_mailboxes_paged`. The account's Session says `maxObjectsInGet` 2. Both remote accounts still store every mailbox, including ones past the first page.

**Acceptance:** `make test` exits 0. Passed 2026-10-21: 183 Unity, 2 Rust, 349 Vitest.

### M-3g: Refill a capped mailbox tree

**Scope:** A remote account that already has Mailbox `sync_state`, and at least `maxObjectsInGet` mailbox rows, asks `Mailbox/query` for `total` (one id). When `total` is larger than the stored count, the paged walk runs and replaces the tree. When `total` is not larger, the sync continues with `Mailbox/changes`. A smaller tree does not ask.

**Tests:** `test_sync_mailboxes_refill`. Cap 2, four mailboxes stored, then Sent and Drafts deleted locally with the state left in place. The next `sync.now` stores them again.

**Acceptance:** `make test` exits 0. Passed 2026-10-21: 184 Unity, 2 Rust, 349 Vitest.

### Accomplished

- One supervisor per enabled JMAP account stores the Session, upserts every mail remote account, and reports `sync.state`. `sync.now` refetches the Session. `ra_id` is `<accountId>/<jmapAccountId>`. The account id is the `accounts` object key. Mail is read from `accountCapabilities`.
- Identity methods include `urn:ietf:params:jmap:submission` when the account advertises it. A method error is read from `type`, then from `code`.
- Mailbox sync pages at the Session's `maxObjectsInGet`, and at most 500. A tree already saved at that cap asks `Mailbox/query` for `total` and walks again when the total is larger. `Mailbox/changes` uses that page size as `maxChanges`. The poll is 2 minutes.
- `mailbox.list` and `identity.list` are real. A tree change emits `mail.mailboxes_changed`. `record.sh` stores a scrubbed Session, `Mailbox/get`, and `Identity/get`. `seed.sh` creates a missing role mailbox and Later. `make test` stays on the fixture.
- Andrew's two accounts stayed idle after the 11:41 walk (foods 537 mailboxes, courses 5) and after the 11:52 restart (foods still 537, emails 58241 to 58244, courses unchanged).
- The container exit gate passed on 2026-10-21. A temporary workdir added `andrew@test-a.local` as account `m3gate` against `https://localhost:1443`. The first sync went idle with 7 mailboxes. `Mailbox/set` created one mailbox. `mail.mailboxes_changed` fired and `mailbox.list` showed it 119 seconds later, inside one poll. The mailbox was destroyed, `account.remove` deleted the keyring entry, and the temporary workdir was removed. The live profile was not opened.

### Lessons learned

Sitting notes from 2026-10-21.

- A sync job must not open its own transaction. The writer already wraps the batch in `BEGIN IMMEDIATE`. A nested `BEGIN` fails and rolls the update back. This showed up in M-3a: the state write reported success in memory and left the database row at `idle`.
- Jansson 2.14 steals on failure. `json_array_append_new` and `json_object_set_new` decref the value even when the call fails. Do not `json_decref` after either call. A NULL value is not stolen.
- `pav_db_prepare` keys its cache by pointer equality, not by `strcmp`. The same literal resets one statement. Two literals with the same SQL text are two entries. Do not change the SQL text of an existing key. List commands prepare with `sqlite3_prepare_v2` on a read-pool connection after `pav_db_read_begin`, and finish with `pav_db_read_end`. They do not call `pav_db_prepare`.
- `account.add` inserts `account_state` `idle` before the first sync finishes. A wait that only checks `idle` returns immediately. Wait for the `sync_state` row and `idle` together.
- `/.well-known/jmap` on the fixture is a 302, and `start_connect` counts that follow as another attempt. Tests that assert `pav_sync_attempt_count` use `$PAV_FIXTURE_URL/jmap/session`.
- Fixture mail state is one file for the whole Unity process. A `Mailbox/set` is visible to every later test. The order is initial, tree, cannot, delta. The tree expects the label Later. A cannot-calculate test that expects `mbx-1` runs before any `Mailbox/set`. After a resync `Mailbox/get`, the stored Mailbox state is the server's current `mbxState`.
- `Mailbox/get` does not return `cannotCalculateChanges`. Only `Mailbox/changes` with an unknown `sinceState` does. At most one resync per type per cycle. An Identity state of `idn-1` survives a Mailbox resync.
- Foreign keys are on. Deleting a `remote_account` cascades `mailbox`, `identity`, and `sync_state`. `publish_session` with `remote_count` 0 deletes those rows.
- A command is real only when [API.md](API.md) lists `State: real` under `## Commands`, in the shape the Unity test parses, and `k_commands[]` matches that list in `strcmp` order. The events test counts only `## Events` lines that start `State: real`, also in `strcmp` order (`log.lines`, `mail.mailboxes_changed`, `sync.state`).
- Unity is built without `UNITY_USE_COMMAND_LINE_ARGS`, so `-n` does not filter. Do not leave a `PAV_ONLY` hook in `main()`.
- `flock(1)` is not portable. The fixture lock is the directory `$run/mailstate.lockd`, with a pid file and a stale-holder steal.
- `mailbox.list` returns the tree shape. The on-screen tree is E-7.

The one that cost M-3b: after another connection commits, the writer's next `BEGIN IMMEDIATE` failed with `SQLITE_BUSY_SNAPSHOT` (517, `database is locked`) while `sqlite3_get_autocommit` was 1. A stepped statement on the writer connection was still holding that connection's WAL snapshot. `pav_db_prepare` resets a statement when that statement is next prepared, and the begin ran before that prepare, so the snapshot was never released. `run_batch` treated any begin failure as fatal, so every later `pav_db_call` failed until the process restarted. The cannot-calculate test updated `sync_state` to `gone`, called `sync.now`, and the client never sent `Mailbox/changes`. The row stayed `gone`. The delta test did not hit this, because nothing else writes the profile database between its two syncs. `begin_write` now calls `pav_db_cache_reset` before every writer `BEGIN` and retries once when the extended code is `SQLITE_BUSY_SNAPSHOT` or the primary code is `SQLITE_BUSY`. A retry without the reset fails the same way. The extended code has been 517 since SQLite 3.7; `db_writer.c` defines it when the header does not. A final failure logs `write begin failed %d` and nothing else.

M-3c was smaller, and two Stalwart details mattered:

- Stalwart v0.16 already creates inbox, drafts, sent, junk, and trash. The names are Sent Items, Junk Mail, and Deleted Items. Archive was the missing role. `seed.sh` creates a missing role, then a mailbox named Later under Inbox. A second `make it-seed` creates nothing. Match on `role`, not on the display name.
- `Identity/get` needs `urn:ietf:params:jmap:submission` in `using`. Core and mail alone return `unknownMethod`. `Mailbox/get` accepts core and mail.
- The recorded mailbox uses the keys `append_mailbox` already reads (`id`, `name`, `parentId`, `role` as a string or null, `sortOrder`, the email and thread counts, `myRights`, `isSubscribed`). `sync.c` was not changed.
- A recorded file is served only when the method and the arguments match. The scripted account ids do not match Stalwart's account id, so the other Unity mail tests stay on `mailstate.json`.

M-3d: a live Update that logs Session 200 and then idle, with no `POST`, means `remote_count` was 0. RFC 8620 makes `accounts` an `Id[Account]` map. Stalwart does not repeat the id inside the account, and it puts mail under `accountCapabilities`. The parser copied an inner `id` and a `capabilities` object, so the account was dropped and sync stored the Session and stopped. The fixture used to send that inner shape, so the mailbox tests never saw the drop. The recorded Session is the check. The fixture Session now uses the key and `accountCapabilities`, and `test_sync_session_stored` still counts the mailboxes. Session-level capability flags stay capped at 8. That cap did not cause this drop.

M-3e: once the account was kept, the next POST was `Identity/get` plus `Mailbox/get` with only core and mail in `using`. Stalwart returns `["error", {"type": "unknownMethod"}, ...]`. The parser read `code`, found none, and stored `request rejected`. Both live accounts went to `error:server`. `Identity/get` needs `urn:ietf:params:jmap:submission` in `using`. The method-error field is `type`.

The 10:22 process was the binary from before that fix. Both accounts parsed the Session (the "8 capabilities" line is the client cap of 8, and each Session had one account), POSTed, got HTTP 200, and ended `sync.mail failed: request rejected` / `error:server`. Courses returned 2124 bytes. Foods returned 183541 bytes, a mailbox list the client discarded because `Identity/get` failed the batch.

The process stopped at 10:35. The 10:36:42 start is the M-3e binary. The first poll stored both trees: courses 2473 bytes, foods 184039 bytes, then `mailboxes changed` and idle for each. Update at 10:37 re-fetched the Session and POSTed empty changes (courses 328 bytes, foods 340 bytes). Both ended done, then idle. The supervisor then POSTed changes every 2 minutes and left the Session alone. Courses stayed at 328 bytes. Foods posted a second get of the changed ids at 10:42 (425 then 490), 10:44 (434 then 1236), and 10:52 (425 then 490), and each of those logged `mailboxes changed` in that same poll. The other polls were empty. 10:56:46 is the Activity Session filter (`log.session`).

A read-only look at the profile store at 11:01, after the 11:00 poll had written `sync_state` (that timestamp moves on an empty changes result too): both accounts `idle`. Courses holds 5 role mailboxes (inbox, drafts, sent, junk, trash), 1 email, and 3 identities. Foods holds 500 mailboxes, the same five roles, 477 with a parent, 56536 emails, and 4 identities. Identity and Mailbox `sync_state` rows exist for both. The count stayed 500, so those three foods deltas updated rows already stored. `last_sync` is the last Session fetch (10:37:01). Polls do not move it.

Both stored Sessions advertise `maxObjectsInGet` 500. `Mailbox/get` with `ids: null` was one call. The `500` in `method_args` was `maxChanges` on a changes call. Stalwart 0.16 can answer `ids: null` with a normal list of exactly that limit when more objects exist, and it does not return `requestTooLarge` (Bulwark issue 1069 saw this on `FileNode/get`). A foods tree of exactly 500 was not proof every mailbox came back. This log did not show `requestTooLarge`.

M-3f: the folder list belongs in this phase. Done means every mailbox is in the store, and one get stops at the server cap. The client now sends `Mailbox/query` with `calculateTotal` and `Mailbox/get` of each page. The page is the Session's core `maxObjectsInGet`, and at most 500 so a page stays under the 1 MB type-response cap. The walk stops when `position` reaches `total`, or when a page is short and `total` was absent. The Mailbox state is written at the end of the walk. A state change between pages restarts the walk once. `Mailbox/changes` uses that same page size as `maxChanges`. The fixture cuts an `ids: null` get at the advertised cap. `test_sync_mailboxes_paged` sets the cap to 2 and still stores Sent and Drafts, which sit past the first page.

M-3g: a tree already saved at the cap still has Mailbox state, so the next start only asks for changes. Changes never return the mailboxes the capped get left out. The 11:28 rebuild was that binary. Foods logged `mailboxes changed` after two small posts (425 then 490 bytes). Courses posted 328 bytes and stayed idle without that line. A read-only look still had foods at 500 and courses at 5, both idle. The next sync now asks `Mailbox/query` for `total` with one id when the stored count is already at the page cap. A larger total replaces the tree with the paged walk. A total that is not larger continues with changes. A smaller tree, such as courses, does not ask. `test_sync_mailboxes_refill` deletes Sent and Drafts, leaves the state, and the next `sync.now` stores them again.

The 11:41:06 restart walked foods. The traced posts were 2656 bytes, then 183341, then 369, then 13790, and one `mailboxes changed` at 11:41:08. Courses went idle with no `mailboxes changed`. Update at 11:41:32 fetched both Sessions (4980 and 4994 bytes). Courses posted 328 bytes. Foods posted 331 then 193 and did not log `mailboxes changed`. A read-only look after that poll's `sync_state` write (11:43:07): foods 537 mailboxes, 511 with a parent, the same five roles, 58241 emails, 4 identities; courses 5 role mailboxes, 1 email, 3 identities; both idle. The 13790-byte get is the 37 mailboxes past 500. The Update's two small posts are the total check and then changes. The server total was not larger than 537.

The 11:52 restart kept foods at 537 mailboxes and moved the email count from 58241 to 58244. Courses stayed at 5 mailboxes and 1 email. Both ended idle. Startup logged one `mailboxes changed` for foods after two traced posts (282 then 864 bytes). Update fetched both Sessions, posted 328 bytes for courses, and posted 331 then 193 for foods. It did not walk again.

The exit gate waited on the poll timer and did not call `sync.now`. A fresh workdir still uses profile id `default`, so the temporary account id was `m3gate` and the keyring user was `default/m3gate`. `account.remove` deleted that entry before stop. The live profile is a different workdir and was not opened. The first sync stored 7 mailboxes, under the page cap, so that account took the changes path. The new mailbox was in `mailbox.list` 119 seconds later. It was destroyed after the check, and the temporary workdir was removed. The container was left up.

### Handoff

M-3 is complete (2026-10-21, step 53). Andrew accepted the window the same day. The container exit gate passed the same day: one new mailbox was in `mailbox.list` 119 seconds after `Mailbox/set`, and `mail.mailboxes_changed` fired, inside the 2-minute poll.

The index names E-7 next (step 54, [E-TREE.md](E-TREE.md)). Mail nav becomes the tree from `mailbox.list`, patched by `mail.mailboxes_changed`. Its entry gate is M-3 and E-4, both complete. E-7 was not started here. The on-screen tree is still the placeholder.

M-4 stays after L-2. Corpus messages stay in M-4. The poll stays 2 minutes until M-7. `curl_multi_wakeup` stays deferred. `make test` keeps the fixture with the container down. The container was left up. CI for this close-out waits on Andrew's push.

## M-4: Email initial sync

**Kind:** Medium
**Status:** Complete (2026-10-22, step 56). Andrew accepted the window the same day. `make test`: 207 Unity, 2 Rust, 376 Vitest, exit 0. The container exit gate passed the same day. The phase stamp is `0.62.0`. The Windows suite stayed red after the first push: the backfill test crashed, then `test_email_batches_respect_max_objects` and one run of `test_sync_mailboxes_refill` were still `syncing` at 8 seconds. The shared sync wait is 30 seconds. Andrew's push of this change is what the three CI jobs run.

**Goal:** Headers for every message are in the store, newest first, without blocking the UI.

**Entry gate:** L-2 and E-7 complete.

**Work items:**

- [x] Per mailbox `Email/query` + `Email/get` (header properties) with back-references, first page 500 for Inbox and Sent, then others, then backfill in pages of 500. Batch to server limits.
- [x] Write `email`, `email_mailbox`, `thread` rows as one `pav_db_write` job per page (L Lock write queue). Insert header-only FTS rows (Q-1 owns the index; this phase calls `pav_fts_index_headers` as a stub that Q-1 fills, or inserts directly if Q-1 already landed).
- [x] `Thread/get` for thread membership as needed.
- [x] Events `mail.messages_changed` per page; activity progress `done/total` from the query's `total`.
- [x] Moved from M-3: make `tests/stalwart/seed.sh` import the `tests/corpus/` messages into the container's mailboxes (idempotent), so the exit gate has a seeded mailbox.
- [x] Unity on fixtures: `test_email_initial_first_page`, `test_email_backfill_pages`, `test_email_batches_respect_max_objects`, `test_email_sync_cancel_resumes`.

**Done means:** A fixture account with 2,000 messages lands in four pages, first page first.

**Exit gate:** `make test` exits 0. Against the container's seeded mailbox, message counts per mailbox in the store equal the server's.

**Accomplished:** `core/src/sync_email.c` (included from `sync.c`) walks each mailbox with `Email/query` and `Email/get` of the header properties, Inbox and Sent first, then the others, then the rest of each mailbox. The page is the Session's `maxObjectsInGet`, also limited by `maxObjectsInQuery`, and at most 500. One `pav_db_call` per page writes `email`, `email_mailbox`, and `thread`. `pav_fts_index_headers` stores the header row. `Thread/get` is a second request. Each page that stores rows emits `mail.messages_changed`. The activity progress is messages done and total. `Email` `sync_state` is written when the walk finishes. A cancel drops the in-flight page, leaves that state unset, and `sync.now` runs the initial walk again. The fixture generates the messages and can hold a backfill page. `seed.sh` imports each `tests/corpus/` message into Inbox when the subject is absent. A second seed imports nothing.

A wiped store restores `account_state` on boot. A passive checkpoint after each commit lets a reader see the rows. An `Email` state with no local messages and a folder total above 0 walks the messages again, and a walk that saw no mailboxes does not write that state. Progress starts from the folder counts, and the first page of a folder replaces that folder's count with the query total. The mail nav draws the percent as a pie on the account row. The Update button draws it behind the icon, puts it in the tooltip, and a second click cancels. Quit wakes the transfer. The success line `secret get ok` is not logged. Unity waits 30 seconds for a sync count. Help's developer Mail sync page describes the walk, the pies, and that wait.

**Lessons learned:**

- `length > 0` on a jq array of booleans is true when the only element is `false`. The hold check has to `select` the `Email/query` calls whose position is past 0. Mapping every call to a boolean made a position-0 page wait the full 15 seconds.
- The hold toggle is `POST /jmap/proxy?emailHold=1`. A GET is 404, and `curl -f` then looks like a failed release.
- `activity.list` orders by id. After a cancel and `sync.now`, the finished `sync.mail` row is the last match, not the first.
- `Email` state is written once, at the end of the walk. A missing row means the initial walk has not finished. M-5 uses that row for `/changes` and must not treat a missing row as already synced. Cancel does not write it, so the next `sync.now` upserts from the start.
- A first sync that stores messages ends the activity with detail `Messages`. A later sync that already has `Email` state skips the email walk and can still end on `Mailboxes`.
- Do not apply the mailbox page-count cap to email pages. `Thread/get` cannot use a JSON Pointer wildcard, so it is its own request, and the page is written after it returns.
- Statement-cache keys are the pointer, not the text. The email statements use their own literals. `received_at` does not fit in a 32-bit `sqlite3_column_int`. Contentless FTS is read with `MATCH`.
- The fixture generates mail only for account `a1` and `inMailbox` `in`. A Session GET without `?emails=` writes `email-count` 0. `sync_email.c` is included from `sync.c` and is not a second CMake source.
- Stalwart's upload URL contains `{accountId}`. `Email/import` takes `keywords` `{"$seen": true}` as a JSON string inside the jq program. A second `make it-seed` finds the subject and imports nothing.
- Readers do not see rows that are still only in the WAL. A passive checkpoint after a successful commit makes the page visible. The busy-retry checkpoint is the one that counts.
- cmd.exe keeps the quotes in `curl --data ''`, so that posts two apostrophes. The hold toggle posts `{}` and redirects stdin from `NUL` on Windows and `/dev/null` elsewhere. That is what let `test_email_backfill_pages` finish on Windows.
- Eight seconds is shorter than a cap-of-2 sync on the Windows runner. Five messages at `maxObjectsInGet` 2, and one run of the mailbox refill, were still `syncing` with no error. The 2,000-message walk on that runner finished in about 13 seconds. The shared wait is 30 seconds, and the failure text includes the count.
- `test_jmap_post_url_outlives_call` posts to `/jmap/session`, which answered 404 without reading the body. On Windows that close is a RST, curl reports `Transferred a partial file` with 0 bytes, and the retries outlast the test's 10 second wait. The handler now reads `Content-Length` before it replies. The test stops the net thread before it asserts, so a late retry cannot call back into a finished frame.

**Handoff:** M-4 is complete (2026-10-22, step 56). Andrew accepted the window the same day. The index names M-5 next (step 57). M-5 was not started. `mail.new_mail` stays planned for N-8 and is not emitted. The poll stays 2 minutes until M-7. The container was left up. The Windows sync wait is 30 seconds. Andrew pushes this change. The agent does not commit. The three CI jobs are the confirmation of that push.

## M-5: Delta sync

**Kind:** Medium
**Status:** Complete (2026-10-22, step 57). Andrew accepted it on the log the same day. The tree total is a hover badge and was not a useful check. `make test`: 212 Unity, 2 Rust, 376 Vitest, exit 0. The container exit gate passed the same day. The phase stamp is `0.63.0`. Andrew pushes this change. The agent does not commit. The three CI jobs are the confirmation of that push.

**Goal:** Changes made elsewhere arrive, including deletes and lost state.

**Entry gate:** M-4 complete.

**Work items:**

- [x] `Email/changes` and `Thread/changes` loops with `maxChanges=500`; created and updated fetch headers; destroyed delete rows, bodies, FTS rows, and blobs not shared.
- [x] `cannotCalculateChanges` drops that type for the remote account and reruns initial sync, logged at warn.
- [x] Mailbox counts updated from the server (`Mailbox/get` for changed mailboxes), never computed locally.
- [x] Unity: `test_delta_created_updated_destroyed`, `test_delta_has_more_changes_loops`, `test_delta_cannot_calculate_resyncs`, `test_delta_destroy_removes_blobs`.

**Done means:** A flag, move, or delete made in another client shows up within one poll.

**Exit gate:** `make test` exits 0. Against the container, flag and delete from another client; the store matches after one cycle.

**Accomplished:** `core/src/sync_delta.c` (included from `sync.c`) runs once an Email state is stored and the store is not the empty-mail backfill. The first of those syncs pages `Thread/get` over the threads already stored, saves that state, and does not call `Thread/changes` in the same cycle. A later sync calls `Email/changes` and `Thread/changes` with `maxChanges` at the Session's `maxObjectsInGet` and at most 500, and loops while `hasMoreChanges`. Created and updated ids fetch the same headers as M-4. An id in both created and destroyed is destroyed. One `pav_db_call` per page. A destroyed message drops its row, its full-text row, its body files, and a blob no other message still uses. `cannotCalculateChanges` on Email drops that account's messages, threads, files, full-text rows, and unshared blobs, then runs the M-4 walk, and logs a warning with the account id. The same error on Thread drops thread rows and Thread state, then `Thread/get` of the threads the remaining messages name. Folder totals come from `Mailbox/get`. The email writer does not add or subtract them. A mailbox named on a changed message is fetched when this cycle has not already fetched it, and that get does not write Mailbox state. Intermediate `em-part` and `th-part` states are not stored. Cancel leaves the saved Email and Thread states. A changes pass reports activity detail Changes with no percent. The fixture overlay is `build/fixture-run/email-delta.json`, scoped to account `a1`. Help's developer Mail sync page describes the pass.

Unity: `test_delta_created_updated_destroyed`, `test_delta_has_more_changes_loops`, `test_delta_cannot_calculate_resyncs`, `test_delta_destroy_removes_blobs`. `test_delta_container` returns immediately unless `PAV_DELTA_CONTAINER=1`. That run flagged the seeded Inbox message, imported a second message, destroyed the import, and after one 2-minute poll, without `sync.now`, the store matched the server's keywords and Inbox total and unread. `account.remove` deleted the temporary account. The seeded Inbox message on the server is now seen and flagged.

Andrew opened the live profile. Courses was idle in under a second. Foods took about 38 seconds: the thread catch-up, then `messages changed` twice, then `mailboxes changed`, then idle. The tree redrew from 542 nodes to 536. Update about 12 seconds later was small posts for both accounts and did not log `messages changed`. Both activity rows closed as done. No `cannot calculate` and no `mail backfill`.

**Lessons learned:**

- `SyncId` has to be defined before `SupRemote`. A field of that type above the typedef compiles as `int *`.
- `email_fts` is contentless. A delete that names only the rowid returns success and leaves the row. The delete has to repeat the subject, the address text, and an empty body. Rebuild that text from `subject` and the stored address JSON with `addresses_text`. On this SQLite a mismatch is a silent no-op, and a delete of a missing rowid reports the database malformed.
- M-4 stores Email state and thread rows, and does not store Thread state. The first delta pages `Thread/get` over those threads and skips `Thread/changes` for that cycle. On foods, that catch-up was the long sync. The Update after it was three small posts.
- Do not store `em-part` or `th-part`. Cancel leaves the saved Email and Thread states where they were.
- Email `cannotCalculateChanges` drops messages, threads, files, full-text rows, and unshared blobs, then runs the initial walk. Thread `cannotCalculateChanges` drops thread rows and Thread state only. The warning names the account id. An address in that line is redacted.
- The email writer does not adjust folder totals. A `Mailbox/get` for mailboxes touched by the changed messages must not write Mailbox state.
- `account.add` rejects a relative `caFile`. The container test passes the absolute path.
- The standing tree badge is the unread count. The folder total fades in on hover and is omitted at zero. That was not enough to check a flag or a delete. Andrew accepted this phase on the log.
- A mailbox-only fixture overlay must not make `Email/changes` return `cannotCalculateChanges`. Canned changes for an account outside the overlay return `newState` `em-1` and do not note `Email/changes`. Keyword and `mailboxIds` updates replace those objects.
- `pav_db_prepare` caches by the key pointer. A new SQL string needs a new literal. `put_json` steals the value.
- Unity's `main` ignores `-n`. `test_delta_container` returns at once unless `PAV_DELTA_CONTAINER=1`, and that run still executes the whole suite.

**Handoff:** M-5 is complete (2026-10-22, step 57). Andrew accepted it on the log the same day. The index names N-3a next (step 135, [N-MAIL.md](N-MAIL.md)). N-3a is a From and Subject list for the selected folder, so a sync can be seen on screen. It was not started here. N-1 stays after N-3a. The rest of the message list stays N-3 (step 61). `mail.new_mail` stays planned for N-8. The poll stays 2 minutes until M-7. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.63.0`. The container was left up. The seeded Inbox message there is seen and flagged. Andrew pushes this change. The agent does not commit. The three CI jobs are the confirmation of that push.

## M-6: Mutation queue

**Kind:** Hard
**Status:** Complete (2026-12-23, step 64). Andrew accepted it the same day. `make test`: 310 Unity, 2 Rust, 655 Vitest, exit 0. The container check passed the same day. The phase stamp is `0.77.0`. Andrew pushes this change. The agent does not commit. The three CI jobs are the confirmation of that push.

**Goal:** Local changes apply instantly, reach the server reliably, survive restarts and offline time, and resolve conflicts without data loss.

**Entry gate:** N-4 complete.

**Decided (Andrew, 2026-12-23), before any M-6 code:**

- M-6 implements the queue and the commands. N-5 wires the toolbar, the radial mail actions, the shortcuts, and the tab-bar Undo button.
- `message.set_flags` writes `$seen` through the queue. N-5 starts the 1 s mark-read timer on open.
- Mail marks stay local in M-6. `mark.set` does not push. A later sitting may push a mail mark.
- Hold only move, delete, and archive, for 5 s. Flag ops flush at once. Mail undo is `undo.run` until N-5 wires the button.
- Unity uses the fixture, including the proxy cut, restart, coalesce, mismatch, and undo. The container check is 20 ops, reconnect, and a conflicting change from another client.

**Work items:**

- [x] Every op-queue mutation, both the local apply and the `op_queue` row, is one `pav_db_write` job (L Lock).
- [x] `core/src/opqueue.c` with an **op-kind table**: `pav_op_register(kind, apply_local, build_request, on_result)`. This phase registers the mail kinds (`email.flags`, `email.move`, `email.destroy`, `mailbox.set`). Later docs register their own kinds without editing the queue: O-1 adds `draft.save` and `draft.destroy`, and S and T add their card and event writes. Sending is not an op: O-5's outbox is its own durable pipeline and enqueues a `draft.save` before it starts. Enqueue with optimistic local apply and an `undo_payload`; held ops and `undo.run`; FIFO per remote account; coalescing of flag ops; flush on the net thread with `ifInState`.
- [x] `stateMismatch`, `notFound`, network, and other-error handling per the Lock; `queue.conflict` event; failed ops visible in Activity as kind `queue.flush` (add the kind, I Lock).
- [x] Commands used by N-5: `message.set_flags`, `message.move`, `message.archive`, `message.delete`, `undo.run`, plus `mailbox.create`, `mailbox.rename`, `mailbox.delete`, `mailbox.move`, `mailbox.subscribe` (`Mailbox/set`).
- [x] Unity: `test_queue_optimistic_then_flush`, `test_queue_survives_restart`, `test_queue_coalesces_flags`, `test_queue_state_mismatch_reapplies`, `test_queue_not_found_dropped`, `test_queue_offline_then_flush`, `test_undo_within_hold`, `test_op_kind_registered_later_flushes` (a test kind registered after start).

**Done means:** Offline, flag, move, and delete 20 messages; reconnect; the server matches (plan P3 acceptance).

**Exit gate:** `make test` exits 0. Unity covers the fixture proxy cut. Against the container: 20 operations, reconnect, server state equals local state. A conflicting change from another client resolves without loss.

**Accomplished:** `core/src/opqueue.c` registers op kinds with `pav_op_register`. This phase registers `email.flags`, `email.move`, `email.destroy`, and `mailbox.set`. A later kind can register after start. Each mutation writes the local apply and the `op_queue` row in one `pav_db_write` job. Flag ops flush at once. Move, delete, and archive stay held for 5 s. `undo.run` reverts the local change and drops a held op. FIFO is per remote account. Consecutive flag ops on the same email coalesce. Flush sends `Email/set` or `Mailbox/set` with `ifInState`. `stateMismatch` runs delta sync and reapplies when the change still matters. `notFound` on an email drops the op. A network error keeps the row and retries with backoff. A restart turns `sending` back to `pending`. A dropped change emits `queue.conflict`. Failed ops show in Activity as kind `queue.flush`. Commands: `message.set_flags`, `message.move`, `message.archive`, `message.delete`, `undo.run`, `mailbox.create`, `mailbox.rename`, `mailbox.delete`, `mailbox.move`, `mailbox.subscribe`. `message.set_flags` writes `$seen`. Mail marks stay local. `docs/API.md` lists those commands and `queue.conflict` as real. Help's developer Network and sync page describes the queue.

Unity: `test_queue_optimistic_then_flush`, `test_queue_survives_restart`, `test_queue_coalesces_flags`, `test_queue_state_mismatch_reapplies`, `test_queue_not_found_dropped`, `test_queue_offline_then_flush`, `test_undo_within_hold`, `test_op_kind_registered_later_flushes`. Fixture tests also cover the proxy cut. `test_queue_container` returns immediately unless `PAV_QUEUE_CONTAINER=1`. That run used `andrew@test-a.local` as `m6gate`: flagged 10, moved 5 to Later, deleted 5 to Trash. After stop, start, and `sync.now`, the store and the server still matched. Another client's `$answered` arrived on `sync.now` and the local flag stayed. `account.remove` deleted the keyring entry. The live profile was not opened. The window was not launched.

Andrew accepted M-6 on 2026-12-23. `PAVILLION_API_VERSION` stays 3. `make test`: 310 Unity, 2 Rust, 655 Vitest, exit 0.

**Lessons learned:**

- The fake keyring holds 32 secrets. A test that adds an account removes it, or a later `account.add` fails with `cannot store secret`.
- The fixture session for `test-a.local` has mail accounts `a1` and `a2`. Both sync. An `Email/changes` count that assumes only `a1` is wrong. Count the paging traces.
- GET `/jmap/session` must not reset Email/set patches. The client's session URL includes `?emails=N`. Isolation is `POST /jmap/proxy?emailReset=1`.
- Queue flush owns retry. The net request uses one attempt (`retry_count = PAV_NET_RETRY_MAX - 1`). Extra net retries left rows in `sending`.
- The core idle loop holds `g_core_mu` while it computes deadlines. `pav_opqueue_deadline` reads through the read pool. A `pav_db_call` there stalled the writer and made `test_log_client_rate_limited` see 60 instead of 50.
- A `jq` def used by a later def must be defined first. `eindex` above `apply_email_set` stopped a JMAP 400.
- After `stateMismatch`, do not kick the queue from `on_result`. `finish_idle` calls `pav_opqueue_kick`. `pav_sync_now` from the sync thread fails the `g_sync_op` trylock and queues `SYNC_JOB_NOW`.
- Boot holds launch until `sync.now` and does not open Session on its own. Queue flush uses the stored session and API URL.
- `PAV_QUEUE_CONTAINER=1` runs the container gate. `make test` leaves it unset, and `test_queue_container` returns at once. Unity `main` ignores `-n`.
- Restart turns `sending` into `pending`. Every `sync.now` re-GETs the account Session URL.

**Handoff:** M-6 is complete (2026-12-23, step 64). Andrew accepted it the same day. The index names N-5 next (step 65, [N-MAIL.md](N-MAIL.md)). N-5 wires the toolbar, the radial mail actions, the shortcuts, the tab-bar Undo button, and the 1 s mark-read timer. It was not started here. Mail marks stay local. M-7 stays step 68. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.77.0`. The container was left up. Andrew pushes this change. The agent does not commit. The three CI jobs are the confirmation of that push.

## M-7: Push

**Kind:** Medium
**Status:** Complete (2026-12-23, step 68). Andrew accepted it the same day. `make test`: 317 Unity, 2 Rust, 670 Vitest, exit 0. The container check passed the same day. The phase stamp is `0.79.0`. Andrew commits. The agent does not commit. The three CI jobs are the confirmation of that push.

**Goal:** New mail and remote changes arrive within seconds when the server supports push.

**Entry gate:** N-5 complete. M-6 is already complete. Andrew moved this phase ahead of N-6 and N-7 on 2026-12-23.

**Decided (Andrew, 2026-12-23), before any M-7 code:**

- The exit gate is the stored message and `mail.messages_changed` within 5 s. `mail.new_mail` stays N-8.
- A silent EventSource reconnects after 120 s with no bytes.
- While the stream is live, the 2-minute poll does not run.
- This sitting proves M-7 with `make test` and the container delivery check in a temporary workdir. No window unless Andrew asks.

**Work items:**

- [x] EventSource on the net thread (a streaming transfer with a write callback parsing `event:`/`data:` lines and `ping`).
- [x] Debounce, backoff, polling fallback and periodic push retry per the Lock.
- [x] L1 hooks: network change and resume trigger delta sync (Linux: optional D-Bus listeners in `core/platform/linux/`, compiled out cleanly if D-Bus is unavailable).
- [x] Unity on the fixture's EventSource stream with drops: `test_push_state_change_triggers_changes`, `test_push_debounce`, `test_push_reconnect_backoff`, `test_push_fallback_to_poll`.

**Done means:** A message delivered to the container appears in under 5 seconds (plan P3 acceptance).

**Exit gate:** `make test` exits 0. Against the container, send a message with `swaks` or the container's SMTP; the store holds it and `mail.messages_changed` fires within 5 s.

**Accomplished:** One EventSource opens per login on that server's existing net thread, after the first successful Session. The URL is the Session `eventSourceUrl`, with `{types}`, `{closeafter}`, and `{ping}` replaced, or with `types=*&closeafter=no&ping=60` appended. The stream has no request timeout and no low-speed abort. Live means HTTP 200, because Stalwart holds the stream with no body until a ping or a StateChange. A `StateChange` runs the matching `/changes` after 500 ms. A change that arrives while that login is still syncing waits until idle. While the stream is live, the 2-minute poll does not run. Reconnect uses backoff 1 s → 5 min with ±20 % jitter. Three failures fall back to `preferences.sync.pollSeconds` and retry push every 15 minutes. A silent stream reconnects after 120 s. A 401 on the stream goes to `error:auth`. Network change and resume from sleep, through optional Linux D-Bus listeners, run delta and open a fresh stream. Update does not drop a live stream. Shutdown keeps each EventSource handle until the net thread finishes it.

Unity: `test_push_state_change_triggers_changes`, `test_push_debounce`, `test_push_reconnect_backoff`, `test_push_fallback_to_poll`. `test_push_container` returns immediately unless `PAV_PUSH_CONTAINER=1`. That run used `andrew@test-a.local` as `m7gate` in a temporary workdir. A message delivered over SMTP 1465 was stored and `mail.messages_changed` fired in under 5 s. `account.remove` deleted the keyring entry. The live profile was not opened.

Andrew accepted M-7 on 2026-12-23 after moving mail in another client and seeing Pavillion update at once. `PAVILLION_API_VERSION` stays 3. `make test`: 317 Unity, 2 Rust, 670 Vitest, exit 0.

**Lessons learned:**

- Stalwart answers EventSource with HTTP 200 and then holds the stream with no body until a ping or a StateChange. Live is those headers, not the first body byte.
- The fixture login has mail accounts `a1` and `a2`. One StateChange logs two `Email/changes` waves. Count the wave, not a single increment.
- The fake keyring holds 32 secrets. A push test removes its account, or a later `account.add` fails with `cannot store secret`.
- The container SMTP listener on 1465 rejects `MAIL FROM` `gate@pavillion.test`. Use the local account `andrew@test-a.local`.
- `run_gate_script` must run the script path it is given. A hard-coded M-6 path fails the M-7 container check after the stream is already live.
- `start_connect` must not close a live EventSource on Update. A 401, disable, secret change, or account change still closes it.
- Shutdown must keep each EventSource handle until the net thread finishes it. Freeing that handle while close still writes `cancelled` is a use-after-free. AddressSanitizer caught it in `push_close_sup`.
- A cancelled EventSource is aborted on the net thread the same way a cancelled request is. Waiting for the next ping leaves stop hanging on a held stream.
- `cmake --build build --target core_test` does not rebuild `tests/unity/src/core_test.c`. Use `make build/core_test` or `make test`.
- `mail.messages_changed` waits until the account leaves `syncing`. A push test that sees the new row and then ends the event watch can miss that event. Wait until the account is idle, then end the watch. A failed assert that skips `remove_fixture_account` leaves a fake-keyring slot, and a later `account.add` fails.

**Handoff:** M-7 is complete (2026-12-23, step 68). Andrew accepted it the same day. The index names N-6 next (step 66, [N-MAIL.md](N-MAIL.md)). N-6 was not started. Its entry gate is M-7 complete. N-6 threads are conversation threads, not C threads. `message.list` already returns `unified` rows, and `threaded` still returns the same flat rows as `mailbox`. `thread.get` is planned. The open-in-tab button is present and does nothing. Ctrl+Enter still opens the home reading pane. Double-click opens the radial menu. The next sitting reads N-6, the N Lock threading and views rules, the J Lock tab rules, and those API headings, then asks the qualifying questions and waits before editing source. `PAVILLION_API_VERSION` stays 3. The phase stamp is `0.79.0`. The container was left up. Andrew commits. The agent does not commit. Do not start N-6 in this sitting.

## M-8: IMAP/SMTP backend

**Kind:** Hard
**Status:** Not started.

**Goal:** An `imap` account syncs and sends mail through the same backend table (mail only), with username and password auth over TLS.

**Entry gate:** N-9 complete (index milestone 3: daily-driver JMAP mail).

**Work items:**

- [ ] IMAP through libcurl's IMAP support, or a small client over a TLS socket. Decide in the phase: libcurl's IMAP lacks IDLE and CONDSTORE handling, which a small client needs. CONDSTORE/QRESYNC for delta, IDLE for push, SMTP submission through libcurl.
- [ ] Auth is `basic`, through the K `PavAuth` interface. That means SASL PLAIN (or LOGIN when PLAIN isn't offered) with the keyring password, only over implicit TLS (993/465) or STARTTLS (143/587). A server that offers neither is refused with `forbidden`, and nothing goes in cleartext.
- [ ] Each IMAP and SMTP server gets its own net-thread entry per the M Lock. A stuck IMAP server never stalls a JMAP one.
- [ ] Map to the same tables. Mailbox ids are IMAP names plus UIDVALIDITY.
- [ ] Settings: `kind` `imap` becomes selectable in K-3's add form (host, port, SMTP host and port, TLS mode). The form fields and `mailVia` landed under K-Q17 (2026-12-01). Choosing IMAP and SMTP stores that choice. Mail sync still uses the JMAP session while one is saved. This phase still owns the backend.
- [ ] The account form's Test logs in to the saved IMAP server and the saved SMTP server, then logs out. No mailbox sync. Mail lists each server on its own line. Until this item, Test names those servers and does not open a connection (2026-12-09).
- [ ] Fixture: Stalwart's own IMAP and SMTP listeners in the W-2 Docker container.

**Done means:** An IMAP account reads, flags, moves, and sends like a JMAP account.

**Exit gate:** The M-4 to M-6 tests pass against the IMAP fixture.

## Open questions for Andrew

- M-Q1. Resolved 2026-10-16: one net thread per server endpoint with its own multi handle, accounts multiplexed on it, a per-server cap and an optional overall cap (Lock).
- M-Q2. Resolved 2026-10-16: JMAP first. M-8 follows daily-driver JMAP mail (before rules, contacts, and calendars).

## CI hang (2026-12-11)

**Status:** Wrapped. Not a phase. D-9 is Done (2026-12-19). N-4 is the next sitting. The phase stamp is `0.72.0`. The rule is the HTTP timeouts bullet. This section is why it is there.

**Lessons learned:**

- Account remove, and every other `drop_inflight` caller, set `cancelled` and called `pav_net_wakeup` while `g_sync_mu` was still held. Wakeup takes the server mutex and then `curl_multi_wakeup`. The net thread's cancel path held that mutex across `curl_multi_remove_handle` and `on_done`. `sync_on_done` calls `sync_stopped`, which takes `g_sync_mu`. Each thread held the lock the other was waiting for. `test_account_numbers_never_reused` is the first Unity test that adds a JMAP account (`https://a.com/jmap`) and removes it while that session GET can still be in flight. The IMAP adds in that test do not sync. A fast answer from `a.com` finishes before the remove, so a local pass does not show the overlap. All three jobs on [run 48905690242](https://github.com/500Foods/Pavillion/actions/runs/48905690242) (`511f15a`) stopped after `test_account_rejects_http_url:PASS` and never printed the next line. Unity prints PASS only when the function returns.
- `drop_inflight` now only marks the request and returns whether a wake is needed. Callers call `wake_cancelled` after they unlock `g_sync_mu`. The net thread unlinks the request under `s->mu`, drops that mutex, then calls curl and `on_done`. Shutdown still stores `s->multi` as NULL under the mutex before `curl_multi_cleanup`, so a wakeup after that sees NULL.
- The retry budget is not this hang. Eight attempts, a 60 s request timeout, and backoff from 1 s to 5 min is about 12 minutes. Fedora was still inside that test at 30 minutes. A cancelled request does not retry.
- The scrollbar note that called this a futex flake, and said not to change the core, was wrong. A later local pass of the same test is the fast-connect case.

**Handoff:** The next session resumes D-9. Do not reopen this. The 15-minute cap and the overlapping-run note are in [W-SHIP.md](W-SHIP.md).

## Lessons learned (2026-12-26 sync queue kinds, not a phase)

M-7 stays Done. The next session does not need to reconstruct this repair from the Working log.

- Every object posted to the sync thread starts with a kind. `pav_sync_on_result` dispatches on that integer. A reused value sends the object to the wrong handler. Body core is 7. Push stays 4. Kick stays 5. Op result stays 6. Session, types, email, and body resume stay 0 through 3.
- `pav_sync_result_free` already treated body kinds before push. The apply path did not. Both paths have to agree.
- A fixture message that always carries `blobId` never exercises the Email/get continuation. The uniqueness test and the no-`blobId` prefetch test are the gate for that path.

## Working log

- 2026-10-16 Opened from plan §2.1, §2.4, §3, §5 and F-6. Decisions: C core owns JMAP; one net thread with one multi handle and per-account supervisors (replaces one thread per login); per-account in-flight cap of 2 within the global 6; explicit retry, timeout, and redaction rules; held ops for undo; account states; push retry while polling; IMAP after the initial working copy.
- 2026-10-16 Andrew: servers must be independent. One net thread and multi handle per server endpoint, accounts multiplexed on it, a per-server cap of 6, per-account 2, an optional overall cap. M-Q1 and M-Q2 resolved, and M-8 moved to right after milestone 3 with SASL PLAIN over TLS.
- 2026-10-16 Added the store writer to the thread table, and sync and op-queue writes are now `pav_db_write` jobs. Streaming I/O added to the HTTP rules: curl read and write callbacks, with no blob over 1 MB held in memory, plus a 100 MB flat-memory download test.
- 2026-10-18 Tasks sync on the CalDAV client after T-7. Notes reuse one account's files sync. `account.test` does not grow a tasks capability.
- 2026-10-19 M-1 complete, step 46. Added `core/src/net.c` and `core/include/pav_net.h`: one net thread and multi handle per server endpoint, the per-server, per-account, and overall caps, retries, and the redacted transfer log. `curl_multi_wakeup` deferred to M-3. All 120 Unity and 134 Vitest tests pass.
- 2026-10-19 M-2 complete. Added JMAP session parsing (`pav_jmap_parse_session`), `account.test` with redirect following via `CURLOPT_HEADERFUNCTION`, and capability URN mapping. Fixed `pav_net_stop` to drain queued retry items. Fixed fixture server to HTTP/1.1 with Connection: close. All 120 Unity and 134 Vitest tests pass.
- 2026-10-19 Andrew: M-3's entry gate now includes K-3's exit gate (three accounts, two tenants, `make build`, the password scan). K-Q1 resolved the same day: the accounts are the W-2 Stalwart container's.
- 2026-10-19 W-2's deferred item (record real Stalwart responses into `tests/support/fixtures/`) moved to M-3 as a work item.
- 2026-10-19 Seeding mailboxes and corpus messages moved from W-2 to M-3. The record-mode item now notes that the W Lock's recorded `tests/support/fixtures/*.json` responses are not implemented yet.
- 2026-10-19 Pre-M-3 fix: per-account `caFile` (pinned CA path) in the account object, `account.add`/`update`/`test`, and the Accounts form's Advanced field; Stalwart test certs generated by `make it-up` into `build/stalwart-tls/` and mounted read-only.
- 2026-10-19 M-3 gate: the Stalwart accounts are seeded by `tests/stalwart/seed.sh` with test password `pavtest-pw` (8-character minimum), not `config.toml`.
- 2026-10-19 M-3 split into sittings M-3a, M-3b, M-3c (row 53 stays one phase); decisions recorded (mail-capable remote accounts, composite `ra_id`, account-root tree and `mbx:` ids, sort order, core-thread poll, keyring retry, `curl_multi_wakeup` deferred, `record.sh`, corpus to M-4, exit-gate `Mailbox/set`); entry gate UI half is Andrew's.
- 2026-10-19 account.test fixes (Andrew): early `goto done` paths returned `{ok:true,data:null}`; Stalwart's `307 location: /jmap/session` (relative, lowercase) was not followed. Now every failure is not-ok, relative and case-insensitive `Location` resolves against the request URL, and the test runs as an `account.test` activity. Unity: `test_account_test_relative_redirect`, `test_account_test_early_failure_not_ok`.
- 2026-10-21 M-3 in progress. M-3a finished: one supervisor per enabled JMAP account, Session and mail remote accounts stored, states and `sync.state`, `sync.now`, `ca_file` from `caFile`, a 401 stops until the secret changes, and a locked keyring retries only on `sync.now` or the next poll. The state job does not open its own transaction; the writer already holds one. Unity: `test_sync_session_stored`, `test_sync_401_stops_account`, `test_sync_locked_keyring_no_retry`. `make test`: 176 Unity, 2 Rust, 349 Vitest, exit 0. M-3b and M-3c are not started. The container check for M-3a was not run.
- 2026-10-21 M-3 in progress. M-3b finished: Identity and Mailbox initial and delta sync, `sync_state` per type, `cannotCalculateChanges` reruns that type, `mailbox.list` and `identity.list`, `mail.mailboxes_changed`. An outside UPDATE of `sync_state` made the next writer `BEGIN IMMEDIATE` fail with `SQLITE_BUSY_SNAPSHOT` (517) until cached statements were reset; `begin_write` now resets them and retries once. Unity: `test_sync_mailboxes_initial`, `test_sync_mailboxes_delta_rename`, `test_mailbox_list_tree_shape`, `test_sync_mailboxes_cannot_calculate` (plus the existing 401 and locked-keyring tests). `make test`: 180 Unity, 2 Rust, 349 Vitest, exit 0. M-3c is not started. The container half of the exit gate was not run. The window was not launched.
- 2026-10-21 Lessons for M-3a and M-3b written, and the M-3c handoff added. M-3 stays in progress. The next sitting is M-3c. Corpus messages stay in M-4. The container exit gate was not run. The window was not launched.
- 2026-12-09 The account form's IMAP and SMTP login check is an M-8 work item. It is not built. M-8 stays not started.
- 2026-10-21 M-3 in progress. M-3c finished: `record.sh` wrote a scrubbed Session, `Mailbox/get`, and `Identity/get`; `jmapfix.sh` serves a file when the method and arguments match; `seed.sh` creates a missing role mailbox and Later, and a second seed creates nothing. Stalwart names the role mailboxes Sent Items, Junk Mail, and Deleted Items. `Identity/get` needs the submission capability in `using`. The recorded mailbox keys match `append_mailbox`, so `sync.c` was not changed. Unity: `test_recorded_mailbox_get_replay`. `make test`: 181 Unity, 2 Rust, 349 Vitest, exit 0. The phase exit gate was not run. The window was not launched. The container was left up.
- 2026-10-21 M-3 in progress. M-3d finished: `pav_jmap_parse_session` takes the account id from the object key and copies `accountCapabilities`. The fixture Session uses that shape. Unity: `test_recorded_session_keeps_mail_account`. `make test`: 182 Unity, 2 Rust, 349 Vitest, exit 0. The phase exit gate was not run. The window was not launched. Help was not checked in a browser.
- 2026-10-21 M-3 in progress. M-3e finished: Identity methods include `urn:ietf:params:jmap:submission` when the account advertises it, and a method error is read from `type`. A live Update had reached the POST and both accounts ended `error:server` / `request rejected`. The fixture rejects `Identity/get` without submission and sends `cannotCalculateChanges` as `type`. `make test`: 182 Unity, 2 Rust, 349 Vitest, exit 0. The phase exit gate was not run. The window was not launched. Help was not checked in a browser.
- 2026-10-21 M-3 in progress. The 10:22 process was the pre-M-3e binary (POST 200, then `request rejected`; the foods mailbox list was discarded). The 10:36:42 restart stored both trees (`mailboxes changed`, then idle). Update at 10:37 and most 2-minute polls were empty changes (courses 328 bytes, foods 340 bytes). Foods fetched changed ids inside the 10:42, 10:44, and 10:52 polls. The store at 11:01: courses 5 role mailboxes, 1 email, 3 identities; foods 500 mailboxes, 56536 emails, 4 identities; both idle. Foods equals `maxObjectsInGet` 500. `Mailbox/get` sends `ids: null`. Stalwart can truncate that call at the cap without `requestTooLarge`. Paging was not started. The phase exit gate was not run. The window was not launched. Help gained one Developer sentence and was not opened in the window.
- 2026-10-21 M-3 in progress. M-3f finished: initial mailbox sync walks `Mailbox/query` and `Mailbox/get` at the Session's `maxObjectsInGet`, at most 500 per page, until `total`. The fixture caps an `ids: null` get the same way. Unity: `test_sync_mailboxes_paged` (cap 2, Sent and Drafts still stored). `make test`: 183 Unity, 2 Rust, 349 Vitest, exit 0. The phase exit gate was not run. The window was not launched. Help was not opened in the window.
- 2026-10-21 M-3 in progress. M-3g finished: a saved tree already at the page cap asks `Mailbox/query` for `total` (one id) and walks again when that total is larger. The 11:28 rebuild only did changes (courses POST 328, foods POST 425 then 490, then `mailboxes changed`). The store was still foods 500 and courses 5. Unity: `test_sync_mailboxes_refill`. `make test`: 184 Unity, 2 Rust, 349 Vitest, exit 0. The phase exit gate was not run. The window was not launched. Help was not opened in the window.
- 2026-10-21 M-3 in progress. The 11:41 restart walked foods: posts of 2656, 183341, 369, and 13790 bytes, then one `mailboxes changed`. Courses went idle without that line. Update at 11:41:32 posted courses 328 and foods 331 then 193, with no further walk. Read-only store after the 11:43 poll: foods 537 mailboxes, 511 with a parent, 58241 emails, 4 identities; courses 5 mailboxes, 1 email, 3 identities; both idle. The phase exit gate was not run.
- 2026-10-21 M-3 complete, step 53. Andrew accepted the window the same day. The 11:52 restart kept foods at 537 mailboxes and courses at 5; foods emails moved from 58241 to 58244; Update stayed on changes. The container exit gate added `andrew@test-a.local` as `m3gate` in a temporary workdir. The first sync went idle with 7 mailboxes. `Mailbox/set` created one mailbox. `mail.mailboxes_changed` fired and `mailbox.list` showed it in 119 seconds, inside one poll. The mailbox and the temporary account were removed. The live profile was not opened. Stamp `0.59.0`. `make test`: 184 Unity, 2 Rust, 349 Vitest, exit 0. E-7 was not started. The container was left up.
- 2026-10-22 M-4 complete, step 56. Header sync walks Inbox and Sent first, then the other mailboxes, in pages of at most 500, and writes `email`, `email_mailbox`, and `thread` as one job per page. A fixture account of 2,000 messages landed in four pages, newest first. `mail.messages_changed` is real. Cancel drops the held page and leaves `Email` state unset; `sync.now` upserts the rest. `seed.sh` imports the corpus into Inbox and a second seed imports nothing. Against the container, `andrew@test-a.local` as `m4gate` in a temporary workdir went idle with the server's counts: Inbox 1, and Later, Drafts, Sent Items, Archive, Junk Mail, and Deleted Items 0. `account.remove` deleted the keyring entry. The live profile was not opened. The window was not launched. Stamp `0.62.0`. `make test`: 206 Unity, 2 Rust, 366 Vitest, exit 0. M-5 was not started. The container was left up.
- 2026-10-22 Andrew accepted the window. A wiped store restores `account_state`. A passive checkpoint after each commit lets readers see the rows. Empty local mail with a folder total above 0 walks again. The account row and the Update button show the percent, and a second click cancels. Quit wakes the transfer. The Windows backfill crash was the hold toggle's `curl --data ''` under cmd.exe. After that, five messages at a cap of 2, and one mailbox refill, were still `syncing` at 8 seconds. The shared sync wait is 30 seconds. `make test`: 207 Unity, 2 Rust, 376 Vitest, exit 0. M-5 was not started. Andrew's push is what the three CI jobs run.
- 2026-10-22 Windows CI was still red after that push. `test_jmap_post_url_outlives_call` posts to `/jmap/session`. The fixture answered without reading the body, Windows reset the socket, and curl reported a partial file with 0 bytes. Three retries outlasted the test's 10 second wait, and the next retry called back into the finished frame and segfaulted, so the later sync tests never ran. The handler now reads `Content-Length` before it replies, and that test stops the net thread before it asserts. M-5 was not started.
- 2026-10-22 M-5 in progress, step 57. Once an Email state is stored, a later sync asks Email/changes and Thread/changes, at most 500 changes a page, and fetches headers for created and updated messages. The first of those syncs asks Thread/get for the threads already stored and does not also ask Thread/changes. A destroyed message drops its row, its full-text row, its body files, and a blob no other message still uses. `cannotCalculateChanges` drops that type and syncs it again, and the log records a warning. Folder totals come from Mailbox/get. The email sync does not add or subtract them. A changes pass reports activity detail Changes with no percent. Against the container, `andrew@test-a.local` as `m5gate` in a temporary workdir saw a flag and a delete from another client on the next 2-minute poll, without `sync.now`. The seeded Inbox message is now seen and flagged on the server. `account.remove` deleted the keyring entry. The live profile was not opened. The window was not launched. Stamp `0.62.0`. `make test`: 212 Unity, 2 Rust, 376 Vitest, exit 0. M-6 was not started.
- 2026-10-22 M-5 complete, step 57. Andrew accepted it on the log. Courses was idle in under a second. Foods took about 38 seconds for the thread catch-up, logged `messages changed` twice and `mailboxes changed`, then went idle. Update was small posts and did not log `messages changed`. The tree redrew from 542 nodes to 536. The hover total was not visible. Stamp `0.63.0`. `make test`: 212 Unity, 2 Rust, 376 Vitest, exit 0. The index names N-3a next. N-3a was not started.
- 2026-10-24 N-3 complete, step 61. The `mailbox.list` recount (unread = not seen, not draft, not `$deleted`; total skips `$deleted`) is the M-Lock rule N-Q6. `make test`: 248 Unity, 2 Rust, 395 Vitest, exit 0. CI on `28ec6a9` is green: fedora, macos-core, windows-core.
- 2026-11-23 Not a phase. Andrew: the first sync waits until the local store has painted. Boot registers enabled JMAP accounts and does not open a Session. The page calls `sync.now` after `pav-app-ready`. An account added later, a secret change, Update, and the poll keep their starts. The poll does not start an account that has never connected. `cannotCalculateChanges` is unchanged. D-9 stays in progress. The stamp stays `0.70.0`.
- 2026-11-23 Not a phase. Andrew: that first `sync.now` waits until five seconds after `pav-splash-closed`, which is the cover's fade-out finishing. An account added later, a secret change, Update, and the poll keep their starts. D-9 stays in progress. The stamp stays `0.70.0`.
- 2026-11-23 Not a phase. Andrew: the core thread only answers the UI. A sync completion is applied on the sync thread, which is what calls `pav_db_call` for a page. The core does not wait on that write. `sync.now`, an account change, a secret change, a removal, and the poll run inline when the sync thread is between pages, and are queued without blocking the core during a page write. `sync.state` and the activity pie still update during the sync. `mail.messages_changed` and `mail.mailboxes_changed` post once when that account leaves `syncing`, and only if a page changed rows. A quiet poll posts neither. Email/changes and Thread/changes stay one request at a time. D-9 stays in progress. The stamp stays `0.70.0`.
- 2026-12-03 Not a phase. Andrew: Settings → Limits stores `preferences.sync.maxInFlightPerServer` (default 6) and `maxInFlightPerAccount` (default 2), each from 1 to 32. An account alone on a server uses the server cap. After headers, that `sync.mail` activity stays up and its progress is the body count, posted at the count, then at most every 5 seconds, then at the end. The list events post when the headers are stored. The account stays `syncing` until the bodies finish. D-9 stays in progress. The stamp stays `0.70.0`.
- 2026-12-03 Not a phase. Andrew: the stamp moves to `0.71.0`. Stored text and HTML are the full decoded parts. The index is one lexbor extract, written at fetch. `message.get` includes plain text only when the file is within Inline text. D-9 stays in progress. N-4 was not started.
- 2026-12-03 Not a phase. Andrew: the first open of a message downloads the raw message, splits every leaf into the profile-wide SHA-256 store, and discards that download. Sync does not do that split. N-4 was not started. D-9 stays in progress.
- 2026-12-10 Not a phase. A folder whose stored total is above its local membership is read again on the next sync. The walk rewrites `email_mailbox` from the server's `mailboxIds` and does not delete `email` rows. It does not replace the saved Email state; the delta still runs from that state. A state change during that walk does not clear the account's mail. A short Email/query page no longer marks the folder done while position is still below total. There is no Repair command. The missing links came from that cascade: a folder refresh deleted every `mailbox` row before inserting the new tree. A refresh now upserts, and only a folder the server no longer returns is deleted. N-4 stays in progress. The stamp stays `0.71.0`. The sitting record and the lessons are under N-4 in [N-MAIL.md](N-MAIL.md). The next session resumes D-9. `make test` on 2026-12-10: 267 Unity, 2 Rust, 511 Vitest, exit 0. CI has not run.
- 2026-12-10 Not a phase. `PavReq.timeout_ms` of 0 keeps 60 s. An open's Email/get is one attempt and 10 s. Its raw download is one attempt at the 60 s cap. `cancelled` aborts the in-flight easy handle before the next perform. Quit calls `pav_net_cancel_all` before the worker is joined. A request submitted after that is not sent. The caller waits for that completion and does not free the request while the transfer still holds it. N-4 and D-9 stay in progress. Stamp stays `0.71.0`. `make test`: 269 Unity, 2 Rust, 538 Vitest, exit 0. The window was not opened.
- 2026-12-10 Not a phase. A failed Email/get does not start the raw download, on an open or a prefetch. The download runs only when that get returned a message that still needs the file. N-4 and D-9 stay in progress. Stamp stays `0.71.0`. `make test`: 270 Unity, 2 Rust, 539 Vitest, exit 0. The window was not opened.
- 2026-12-11 Not a phase. A remove during an in-flight session GET deadlocked the sync thread and the net thread. `drop_inflight` now wakes after it drops `g_sync_mu`, and the net thread drops `s->mu` before curl and before `on_done`. Lessons are under CI hang above. Unity with the fixture: 270 tests, 0 failures, including `test_account_numbers_never_reused` and `test_net_cancel_all_drops_inflight`. Full `make test` was not re-run. CI on `f5a5746` is green: [run 48913789293](https://github.com/500Foods/Pavillion/actions/runs/48913789293). D-9 and N-4 stay in progress. Stamp stays `0.71.0`. The window was not opened. The agent does not commit.
- 2026-12-11 Not a phase. Andrew: a prefetch whose stored size is over 2 MB, and whose `blobId` is known, downloads that blob to a temp file and renames it. It is not fetched as body values. A JSON body that still hits the memory cap is logged (`body capped`, and `response capped` on the transfer) and then downloaded the same way. Those file bytes are not held in the request buffer. A write logs `body written` with the byte count. A non-200, a failed rename, a failed private mode, or a parse that cannot store the file logs why it stopped. N-4 and D-9 stay in progress. Stamp stays `0.71.0`. `make test`: 270 Unity, 2 Rust, 552 Vitest, exit 0. The three later log lines were compiled into `build/core_test` after that run. The window was not opened. CI has not run. The agent does not commit.
- 2026-12-12 Not a phase. `dist/pavillion-mini` segfaulted in `pthread_mutex_lock` as soon as a prefetch over 2 MB finished its download. That path calls `submit_download` and never `submit_json`, so `PavReq.user` stayed null and `on_net` locked `job->mu` at address 0. The same skip left the keyring fields unset, so the GET was anonymous and the server answered 401. `submit_download` now sets the callback job and the keyring fields. Build `0.71.448`: `--version` prints, and a launch stayed up. The unauthenticated GET (build 447) logged `body file … failed 401` instead of dying, and those two messages are `body_state` `failed`, so they are not selected again. The authenticated GET was not re-run. N-4 and D-9 stay in progress. Stamp stays `0.71.0`. The window was opened. CI has not run. The agent does not commit.
- 2026-12-21 Not a phase. A body store downloads the raw message and GMime parses it. The body wave also upgrades every fetched row whose `store_version` is missing or behind, even outside the 30-day window and even when `fetch_bodies` is `none`. The M Lock was written first. The N Lock owns `store_version`. `make test`: 291 Unity, 2 Rust, 588 Vitest, exit 0. The window was not opened. Stamp stays `0.73.0`. Q-2 stays in progress. The agent does not commit.
- 2026-12-21 Not a phase. Move, delete, and archive stay held for 5 s. The control is the tab-bar pair. M-6 does not add a toast. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. A sync that stores server keywords keeps the six local marks `heart`, `star`, `bookmark`, `tag`, `clock`, and `briefcase`. Mailbox upsert leaves `mailbox.keywords` in place. M-6 later pushes a mail mark. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. The fixture `/bytes/3m` route writes a 3145728-byte file and sends that file only when the size matches. `test_net_body_max` asserts the default cap holds 2 MiB and the raised cap receives all 3145728 bytes. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. Windows still closed `/bytes/3m` before the full 3145728-byte body arrived. The route now sends that file in 16 KiB blocks and waits one second before the handler exits. The test still requires the exact length. M-6 was not started. The agent does not commit.
- 2026-12-23 M-6 in progress, step 64. Qualifying answers: commands and the queue only; `message.set_flags` writes `$seen`, and N-5 starts the mark-read timer; mail marks stay local; hold only move, delete, and archive; Unity uses the fixture proxy cut, and the container check is 20 ops, reconnect, and a conflicting change. The Lock is written. Stamp stays `0.76.0`. The agent does not commit.
- 2026-12-23 M-6 in progress, step 64. Last finished work item: Unity queue tests. Local apply and the `op_queue` row are one write job. Mail kinds flush with `ifInState`. Fixture tests cover optimistic flush, restart, coalesce, mismatch, notFound, proxy cut, undo, and a kind registered after start. Against the container, `andrew@test-a.local` as `m6gate` flagged 10 messages, moved 5 to Later, and deleted 5 to Trash. After reconnect the store and the server still matched. Another client's `$answered` on one flagged message arrived on `sync.now` and the local flag stayed. `account.remove` deleted the keyring entry. The live profile was not opened. The window was not launched. That container run was Unity with `PAV_QUEUE_CONTAINER=1`. `make test`: 310 Unity, 2 Rust, 655 Vitest, exit 0. Stamp stays `0.76.0`. N-5 was not started. The container was left up. The agent does not commit.
- 2026-12-23 M-6 complete, step 64. Andrew accepted it. Stamp `0.77.0`. `make test`: 310 Unity, 2 Rust, 655 Vitest, exit 0. The container check passed. The index names N-5 next. N-5 was not started. The agent does not commit.
- 2026-12-23 N-5 complete. Andrew moved M-7 ahead of N-6 and N-7. The index names M-7 next. M-7 was not started. Stamp `0.78.0`. The agent does not commit.
- 2026-12-23 Not a phase. CI repair. Fedora `test_undo_after_flush` left the inverse move `pending` because a kick during flush was dropped. `start_flush` now remembers that kick. Windows fixture POSTs failed after M-6 because the API jq program no longer fitted on the command line; `jmapfix.sh` loads `tests/support/jmap-api.jq` with `jq -f`. `make test`: 312 Unity, 2 Rust, 670 Vitest, exit 0. M-7 was not started. The agent does not commit.
- 2026-12-23 M-7 in progress, step 68. Qualifying answers: exit gate is the store and `mail.messages_changed`, and `mail.new_mail` stays N-8; silent stream reconnects after 120 s; poll stays off while the stream is live; proof is `make test` and the container check, no window. The Lock is written. Stamp stays `0.78.0`. The agent does not commit.
- 2026-12-23 M-7 still in progress, step 68. Last finished work item: Unity EventSource tests. One EventSource per login on the existing net thread. A StateChange runs the matching delta after 500 ms. Three failed streams fall back to the poll and retry push every 15 minutes. A silent stream reconnects after 120 s. Network change and resume reopen the stream and run delta. Stalwart holds the stream with no body until a ping, so live means HTTP 200. Shutdown keeps each EventSource handle until the net thread finishes it. Against the container, `andrew@test-a.local` as `m7gate` in a temporary workdir stored a delivered message and posted `mail.messages_changed` in under 5 s. `account.remove` deleted the keyring entry. The live profile was not opened. The window was not launched. `make test`: 317 Unity, 2 Rust, 670 Vitest, exit 0. Stamp stays `0.78.0`. N-6 was not started. The container was left up. The agent does not commit.
- 2026-12-23 M-7 complete, step 68. Andrew accepted it after moving mail in another client and seeing Pavillion update at once. Stamp `0.79.0`. `make test`: 317 Unity, 2 Rust, 670 Vitest, exit 0. The container check passed. The index names N-6 next. N-6 was not started. The agent does not commit.
- 2026-12-23 Not a phase. After the stamp moved, `make test` missed `mail.messages_changed` in `test_push_state_change_triggers_changes` because the watch ended when the new row appeared, before the account left `syncing`. The test now waits until idle. A later `account.add` then failed because that assert skipped `remove_fixture_account`. `make test`: 317 Unity, 2 Rust, 670 Vitest, exit 0. Stamp stays `0.79.0`. N-6 was not started. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. Windows stored the prefixed Session, then the first API POST never finished while EventSource was opening. `pav_net_request` now calls `curl_multi_wakeup`. The net thread starts queued API calls before EventSource. A request that starts while a stream is open uses `CURLOPT_FRESH_CONNECT`. The stream uses a fresh connection and is not reused. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. The Windows fixture access log showed Session and then no `/jmap/api` POST. Native Windows `jq` received `--arg prefix /w/<id>` after MSYS2 rewrote that value as a Windows path, so Session `apiUrl` was not the worker URL. Session rewrite now passes the worker id. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. Windows `test_delta_cannot_calculate_resyncs` missed the Thread `cannotCalculateChanges` warn because the wait asked for Thread state `th-3`, already stored by the keep step. The overlay write is a replace, the test waits for the fixture `Thread/changes:cannot` note, and the lost-Thread overlay stores `th-4`. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. Two logins on one host each held an EventSource, and those streams filled the two host connections. Later Session GET and API POST waited in libcurl until the 10 s timeout with 0 bytes. The Lock was written first. Two connections stay for API calls, and each queued or live EventSource takes one more. `test_two_logins_keep_api_open` holds two streams on one host and then stores a new message through `sync.now`. `make test`: 321 Unity, 2 Rust, 699 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-24 Not a phase. Andrew asked to stop the first-sync JS stall. The Lock was written first. Change events wait until the account leaves `syncing` after the body wave. The page holds the tree and list refresh while any account is `syncing`, then waits 200 ms and refreshes once. `make test`: 322 Unity, 2 Rust, 702 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-26 Not a phase. Completions on the sync queue share one kind field. Body core used kind 4, the same as push, so a prefetch that asked Email/get because the header had no `blobId` was applied as a push result and crashed in `strcmp`. Body core is kind 7. `pav_sync_on_result` handles body kinds before push. `_Static_assert` and `test_sync_queue_kinds_are_unique` keep the values distinct. `make test`: 340 Unity, 2 Rust, 740 Vitest, exit 0. Stamp stays `0.86.0`. O-3 was not started. The agent does not commit.
- 2026-12-26 Not a phase. The sync-queue lessons from that crash are in this file. Stamp stays `0.86.0`. O-3 was not started. The agent does not commit.
- 2026-12-27 Not a phase. Overnight idle kicks overflowed the 512 KB stack because flush called itself for the next op. The Lock was written first. Flush now stays on one stack frame. `test_queue_flush_many_immediate_failures` covers 200 immediate failures. `make test`: 352 Unity, 2 Rust, 756 Vitest, exit 0. Stamp stays `0.87.0`. O-4 stays in progress. The agent does not commit.
