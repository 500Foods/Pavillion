# Pavillion API

API version: 3

`PAVILLION_API_VERSION` goes up when this contract or the C surface in the G L2 Lock changes incompatibly: a function is removed or changed, or a command or event is removed, renamed, or given a different meaning. Adding a command, an event, or an optional field does not bump it. The shell refuses to start when `pavillion_api_version()` disagrees with the number it was built against.

G-2 added `pavillion_call`, `pavillion_free`, and `pav_on_event`. G-3 removed the shell's callers of the older C entry points. G-8 removed those declarations from this header (`pavillion_status`, `pavillion_prefs_get`, `pavillion_prefs_apply`, `pavillion_ui_get`, `pavillion_ui_set`, `pavillion_icons_get`, `pavillion_icons_apply`, `pavillion_kit_get`, `pavillion_kit_apply`, `pav_ui_log`, `PavillionStatus`, and `PavShellPrefs`). That removal is version 3. The header now also has `pav_protocol` (`PavBytes`) and `pav_cli_main`.

## Conventions

Commands are `noun.verb` in lowercase with dots (`mailbox.list`). Events are `noun.change` (`mail.messages_changed`). Wire fields are camelCase. C structs stay snake_case.

`pavillion_call` blocks until the core thread replies. Arguments are one JSON object, at most 2 MB. A missing value, a non-object, or invalid JSON is `bad_args`. The reply is UTF-8 JSON, freed with `pavillion_free`:

```json
{"ok": true, "data": {}}
{"ok": false, "error": {"code": "bad_args", "message": "unknown command no.such", "retryable": false}}
```

An "absolute path" argument (`caFile`, `log.export`, `export.read_text`, `export.write_text`, and `export.write_bytes` `path`, the themes folder) is one that starts with `/`; on Windows (2026-10-20, G-6 CI) it may also be a drive path (`C:\x` or `C:/x`) or a UNC path (`\\server\share`), and both `/` and `\` separate folders. Before this, Windows drive paths were refused as `bad_args`.

`retryable` is true only for `network` and for some `server` errors. A full command queue is `internal` and returns at once.

Commands run on the core thread unless the dispatcher marks them `worker`. `debug.activity_demo` is the worker command. Bulk bodies and attachments do not cross this boundary as JSON; they use a file path or the `pav-cid` and `pav-blob` schemes.

`pav_on_event` registers one callback. The event thread calls it, so a slow host does not block the core thread. The callback only queues work. An event posted with no callback, or before the event thread is running, is dropped and counted. The event queue holds 256 payloads of at most 64 KB each.

`test_api_md_lists_every_command` reads this file. Under `## Commands`, each command is a `### name` heading followed by a `State: real (...)` or `State: planned (...)` line. Real headings are the dispatcher table. Planned headings are not callable. A later phase adds its command here in the same shape and moves `planned` to `real` when the handler exists.

## Errors

| Code | When | Retryable |
| --- | --- | --- |
| `bad_args` | The command, the arguments, or a field is missing or invalid, including an unknown command | no |
| `not_found` | The id is not in the local store | no |
| `not_ready` | The core is stopped or the profile is not loaded | no |
| `auth` | The server rejected the credentials | no |
| `network` | The transport failed before a response | yes |
| `server` | The server returned an error. Retryable only when the handler says so | sometimes |
| `conflict` | The server state moved (`stateMismatch` and the same class) | no |
| `forbidden` | The profile contains a secret field, or the action is not allowed | no |
| `too_large` | The JSON, the UI blob, or a message exceeds its cap | no |
| `cancelled` | The caller cancelled the activity | no |
| `internal` | The queue is full, or the core failed without a more specific code | no |

## Commands

### account.add

State: real (K-2)

Creates an account and stores its secret in the keyring. When `id` is absent it is generated from `name` (lowercase, non-alphanum to `-`, deduplicated with a `-2` suffix).

Args: `{name?, kind, sessionUrl?, username, auth?, secret, color?, syncMail?, syncContacts?, syncCalendars?, syncFiles?, fetchBodies?, enabled?, caFile?, apiUrl?, apiUrlDetected?, mailVia?, imapHost?, imapPort?, imapSecurity?, smtpHost?, smtpPort?, smtpSecurity?, displayName?, groupName?, organization?, replyAddress?, sessionOn?, apiOn?, imapOn?, smtpOn?, caOn?}`. `sessionUrl` is required unless `mailVia` is `imap`, `kind` is `imap`, and both IMAP and SMTP servers are complete (K-Q17). `caFile` is an absolute path to a PEM CA bundle trusted for this account (B Lock); it is omitted from the account object when unset. `apiUrl` and `apiUrlDetected` are optional `https://` URLs under 2048 bytes with a host (K-Q15); an empty string is omitted. An absent `apiUrl` means sync uses the session's `apiUrl`. `auth` defaults to `basic` and is the only K-2 method. `kind` is `jmap` or `imap`. `sessionUrl`, when present, must be `https://`. The form sends `kind` `jmap` whenever a session URL is set, so sync keeps using it. `kind` `imap` with a session URL is still accepted (K-Q17). `color` is `#rgb` or `#rrggbb`. `fetchBodies` is `none`, `recent`, or `all`. Booleans default true except `enabled` which defaults true. `name` is required when `id` is absent.

From 2026-10-19 (Andrew): `email?` is the account's address, stored on every account as a string. It is `""` or `name@domain` (under 256 bytes); absent, it defaults to `username` when that looks like an address, else `""`.

From 2026-10-19 (Andrew, K-Q9): `icon?` is an HTML snippet of Font Awesome markup, `""` for the default envelope. The interim form writes `<i class="fa-solid fa-name"></i>`; the Icon Wizard (D-9) will write larger snippets in the same key. Accepted: `""`, or under 4096 bytes, starting with `<`, without `<script`, an `on…=` attribute, or `javascript:`; otherwise `bad_args`. The page sanitizes it before drawing. Stored on every account; patchable with `account.update`.

From 2026-10-19 (K-Q10): `capabilities?` (array of capability words; others dropped) and `capabilitiesChecked?` (UTC ISO 8601) store a Test made before Add; absent means `[]` and `null`.

From 2026-12-01 (K-Q17): `mailVia?` is `jmap` or `imap` (absent means `jmap`). `imapHost?`, `imapPort?`, `imapSecurity?` and `smtpHost?`, `smtpPort?`, `smtpSecurity?` are optional. A host is a hostname under 256 bytes. A port is an integer from 1 to 65535. Security is `ssl` or `starttls`. The three fields of a server are set together or omitted. `mailVia` `imap` requires both servers. No cleartext.

From 2026-10-19 (Andrew): `email?` is the account's address, stored on every account as a string. It is `""` or `name@domain` (under 256 bytes); absent, it defaults to `username` when that looks like an address, else `""`.

From 2026-12-09: `caOn?` is a boolean. Absent means a set `caFile` is used. `false` keeps the path, and sync, body fetch, and cache usage do not pass it. `modified` is UTC milliseconds. The core writes it on add, update, and a stored Test. It is not an argument. A caller that sends it gets `unknown argument`. Adding these fields does not bump `PAVILLION_API_VERSION`.

Result: the account object (without the secret). Includes `number`. Includes `modified` after the core has stamped it.

Errors: `bad_args`, `forbidden` (secret in profile), `failed` (keyring), `internal`. A keyring failure rolls back the profile write and the `account_state` row insertion. A profile write failure deletes the keyring entry.

### account.discover

State: real (K-Q5)

`{email, caFile?}` returns `{sessionUrl, apiUrl, via, username}` when a JMAP session is found, and `imap` and `smtp` (`{host, port, security}`) when those servers were found (K-Q17). `sessionUrl` and `apiUrl` are omitted when no session was found. Each candidate gets one attempt (no net retries). `username` is the email address. `via` is `"autoconfig"`, `"srv"`, `"autodiscover"`, or `"well-known"`. Tries, in order, a JMAP `<url>` from the domain's autoconfig (`https://autoconfig.<domain>/mail/config-v1.1.xml`, then `https://<domain>/.well-known/autoconfig/mail/config-v1.1.xml`), the SRV record `_jmap._tcp.<domain>` (`https://<target>[:port]/.well-known/jmap`), a JMAP URL from autodiscover, then `https://<domain>/.well-known/jmap`. No credentials are sent. Redirects follow the `account.test` rules; the final response must be JSON with an `apiUrl`. `sessionUrl` is that final URL. `apiUrl` is the session's `apiUrl` when that host answers as JMAP (200 or 401, JSON). When it does not, `apiUrl` keeps the published path and query and takes the host that served the session (K-Q16). Runs as an activity of kind `account.discover` (title `Configure <domain>`); logs the domain and the found host at `INFO`. It does not write the profile.

Autoconfig and autodiscover are also read for IMAP and SMTP. A missing server is filled from SRV `_imaps._tcp` (`ssl`) or else `_imap._tcp` (`starttls`), and `_submissions._tcp` (`ssl`) or else `_submission._tcp` (`starttls`). The first source that names a server wins. Cleartext is skipped. The call succeeds with no `sessionUrl` when IMAP or SMTP was found and no JMAP session was. `via` is then the source of those servers.

Errors: `bad_args` (missing or invalid email), `not_found` (no JMAP session and no IMAP or SMTP server; the message starts with `no JMAP session found`), `network`, `server`.


### account.list

State: real (K-2)

From 2026-10-19: every account in the result carries `email`; an account saved before the field existed gets the username default (K-Q6).

From 2026-10-19 (K-Q10): every account also carries `capabilities` (array of capability words) and `capabilitiesChecked` (UTC ISO 8601 or `null`); older accounts get `[]` and `null`.

Lists the accounts on the active profile. Secrets are not included.

Args: `{}`.

Result: `{accounts: [account]}`. Each account also carries `marks`, the six names that are on in its `keywords` (Andrew, 2026-12-21).

### account.print

State: real (Accounts, 2026-12-22)

Args: `{id}` of one saved account. Prepares an escaped, non-secret account detail sheet in the same temporary print slot as `message.print`. Neither keyring contents nor external files are read.

Result: `{url: "pav-html://print/1"}`. The next print replaces this document.

Errors: `bad_args`, `not_found`, `internal`.

### account.remove

State: real (K-2)

`{id, purgeLocal?}`. Removes the keyring entry, the profile entry, and the `account_state` row. When `purgeLocal` is true, also deletes rows in `remote_account`, `identity`, `mailbox`, and `sync_state` belonging to the account (cascading).

Result: `{id}`.

Errors: `bad_args`, `not_found`.

### account.set_secret

State: real (K-2)

`{id, secret}`. Replaces the keyring value for that account. The secret is never written to the profile or the database.

Result: `{id}`.

Errors: `bad_args`, `not_found`, `failed` (keyring).

### account.test

State: real (M-2)

`{sessionUrl | email, username, auth?, secret, caFile?}` returns `{ok, capabilities[], error?}`. `caFile` pins a CA bundle for this test; without it the system store is used (the test build also honours `PAV_FIXTURE_CA`). It does not write the profile. `capabilities` holds `mail`, `submission`, `contacts`, `calendars`, `sieve`, `files`, and `websocket` for what the Session advertises: `urn:ietf:params:jmap:mail`, `…:submission`, `…:contacts`, `…:calendars`, `…:sieve`, `…:websocket`, and for `files` `urn:ietf:params:jmap:filenode` (JMAP File Storage, 2026-10-19) or the older aliases `urn:ietf:params:jmap:files`, `urn:ietf:params:jmap:files:0`, and `urn:apache:jmap:files`.

From 2026-10-19 (Andrew): any failure, including an early one (bad redirect, queue or memory failure, timeout), returns a not-ok reply with an error code; it never returns `ok` without data. Redirects (301, 302, 307, 308, at most 3) read `Location` case-insensitively and resolve a relative value (`/jmap/session`, `//host/path`, or a bare path) against the request URL; the target must still be `https://`. Each test runs as an activity of kind `account.test` (title `Test <host>`), ended `done` or `failed` with the error message. Log lines name the session host (`account.test ok: localhost:1443`); the username appears only at `DEBUG`, per the H redaction rule for email addresses.

From 2026-10-19 (Andrew): a 200 that is not JSON (an HTML `Content-Type`, or a body whose first non-space byte is `<`) fails with `server`, "the server returned a web page, not a JMAP session (check the URL)". A redirect that changes scheme, host, or port drops the `Authorization` header for the rest of the chain, logged at `DEBUG` with both hosts. Each request's state (request, headers, URL, reply) is heap-owned and shared by the waiter and the net thread with a reference count: when the 30 s wait gives up, the waiter cancels the request and lets go; a reply that arrives later is dropped and logged at `DEBUG` (`late reply dropped`), never written to freed memory.

From 2026-10-19 (Andrew, K-Q7): the result also carries `sessionUrl`, the URL that answered after redirects, and `authSent` (false when a redirect to another host dropped `Authorization`, so the credentials were not checked).

From 2026-12-01 (Andrew, K-Q15, K-Q16): the result also carries `apiUrl` and `api_url` with the same value. That value is the session's `apiUrl` when that host answers as JMAP (200 or 401, JSON). When it does not, it keeps the published path and query and takes the host that served the session.

From 2026-10-19 (K-Q10): when `id` names a saved account and the test succeeds with `authSent` true, the core stores `capabilities` and `capabilitiesChecked` on that account (profile write on the core thread, before the reply). A failure or `authSent` false stores nothing.

From 2026-10-19 (Andrew): `id?` names a saved account. When `secret` is absent or empty and `id` is given, the test uses that account's saved secret from the secret store; a typed `secret` still wins. Errors: `not_found` (no such account), `locked`, `bad_args` "no saved password for this account". The secret is never returned or logged.


### account.update

State: real (K-2)

`{id, patch}`. Changes account fields other than the secret. `sessionUrl`, `username`, `color`, `syncMail`, `syncContacts`, `syncCalendars`, `syncFiles`, `fetchBodies`, `enabled`, `name`, `email`, `icon`, `caFile`, `apiUrl`, `apiUrlDetected`, `mailVia`, `imapHost`, `imapPort`, `imapSecurity`, `smtpHost`, `smtpPort`, `smtpSecurity`, and `kind` may be patched. `caFile: ""` removes the field. `apiUrl: ""` and `apiUrlDetected: ""` remove those fields (K-Q15). `imapHost: ""` removes `imapHost`, `imapPort`, and `imapSecurity`. `smtpHost: ""` removes that trio (K-Q17). `mailVia` is `jmap` or `imap`. `kind` is `jmap` or `imap`. `auth` is not patchable. `displayName`, `groupName`, and `organization` are optional strings under 256 bytes with no control characters (K-Q18). `replyAddress` is empty or an email address. An empty string removes the key. `sessionOn`, `apiOn`, `imapOn`, `smtpOn`, and `caOn` are booleans. `modified` is not a patch key (`unknown patch key`). The result includes `modified`, UTC milliseconds written by the core. Adding these fields does not bump `PAVILLION_API_VERSION`. A result with `mailVia` `imap` and without both servers is `bad_args`. A result with no session URL, `kind` other than `imap`, or without both servers, is `bad_args`.

Result: the updated account object (without the secret).

Errors: `bad_args`, `not_found`.

### activity.cancel

State: real (I-1)

`{id}`. `id` is `act-<n>`. Sets the cancel flag when the activity is `running` or `queued` and `cancellable` is true. The state stays as it is until the operation ends itself. Cancel does not kill a thread.

Result: the activity object.

Errors: `bad_args`, `not_found`.

### activity.dismiss

State: real (I-1)

`{id}`. The activity must be `failed`. Sets dismissed. It leaves the default list and stays in history until the 500-row cap drops it.

Result: the activity object.

Errors: `bad_args`, `not_found`.

### activity.list

State: real (I-1)

`{includeHistory?}`. Omitted or false, the result is `running`, `queued`, and `failed` activities that have not been dismissed. True adds the finished history loaded from the profile database.

Result: `{activities:[activity]}`. Each activity is:

```json
{ "id": "act-42", "kind": "sync.mail", "accountId": "a-500foods-andrew",
  "title": "Sync <email address>", "detail": "Inbox: headers 300 of 1,200",
  "state": "running", "startedMs": 1760630581452, "endedMs": null,
  "progress": { "done": 300, "total": 1200, "unit": "messages" },
  "etaMs": 4200, "cancellable": true, "error": null, "parentId": null,
  "dismissed": false, "marks": [] }
```

`state` is `queued`, `running`, `done`, `failed`, or `cancelled`. `dismissed` is true only after `activity.dismiss`. `kind` is `sync.mail`, `sync.contacts`, `sync.calendar`, `sync.files`, `body.fetch`, `attachment.download`, `cache.evict`, `files.upload`, `files.download`, `send`, `index.rebuild`, `search.server`, `rules.run`, `import`, `export`, `retention`, or `queue.flush`. A later phase adds a kind here in the same sitting that first uses it. `progress` is null until the first progress report. `progress.total` and `etaMs` are null when the total is unknown. `etaMs` stays null until two progress samples exist. `parentId` is `act-<n>` or null. `endedMs` and `error` are null while the activity is unfinished. `marks` is the six names that are on (I-3). Finished rows are reloaded from SQLite on the next start. Running rows are not.

Errors: `bad_args`.

### addressbook.create

State: real (S-2)

Creates an address book through `AddressBook/set`. Args: `{name, raId}` or `{name, accountId}`. `accountId` uses that profile account's first remote account. Returns `{opId}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### addressbook.delete

State: real (S-2)

Deletes an address book through `AddressBook/set`. Args: `{id}`. `id` is `<raId>/<bookId>`. Returns `{opId}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### addressbook.list

State: real (S-1)

Args: `{accountId?}`. Omitted lists every account. An unknown id returns an empty list.

Result: `{books:[{id, raId, accountId, name, isDefault, myRights, marks}]}`. `id` is `<raId>/<bookId>`. `isDefault` is a boolean. `myRights` is the stored JSON or null. `marks` is the six names that are on. Rows are ordered by `raId`, then `name`, then book id. Adding `marks` does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_ready`, `internal`.

### addressbook.rename

State: real (S-2)

Renames an address book through `AddressBook/set`. Args: `{id, name}`. `id` is `<raId>/<bookId>`. Returns `{opId}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### asset.delete

State: real (D-9)

Deletes one stored icon asset. `id` is the SHA-256 hex of the bytes. A missing id is `not_found`. An `origin` on another row that names this id is left in place.

Args: `{id}`.

Result: `{deleted:true}`.

Errors: `bad_args`, `not_found`, `internal`.

### asset.fetch

State: real (D-9)

Downloads one https image and stores it. Any https host is accepted. The URL must not carry credentials. HTML is refused. The body must be a PNG or an SVG, at most 5 MB. Redirects stay on https. The stored kind is `fetch`. The same bytes store once.

Args: `{url}`.

Result: `{id, bytes, totalBytes, warn}`. `id` is 64 lowercase hex characters. `bytes` is the stored size. `warn` is true when the profile's icon assets total at least 128 MB.

Errors: `bad_args`, `too_large`, `network`, `internal`.

### asset.import

State: real (D-9)

Reads a PNG or SVG from an absolute path and stores it. The cap is 5 MB. `kind` is `svg`, `png-render`, or `png-original`, and it must match the file.

Args: `{path, kind}`. `path` is absolute, under 4096 bytes, and a regular file.

Result: `{id, bytes, totalBytes, warn}`.

Errors: `bad_args`, `too_large`, `internal`.

### asset.list

State: real (D-9)

Lists stored icon assets. The bytes themselves are not in the result.

Args: `{}`.

Result: `{assets:[{id, mime, kind, bytes, created, origin}], totalBytes, warn}`. `origin` is the id of a kept PNG original, or null. `created` is unix milliseconds. `warn` is true at 128 MB or more.

Errors: `bad_args`, `internal`.

### asset.put

State: real (D-9)

Stores one small PNG or SVG that is already in memory. After base64 decoding, the raw bytes are at most 1 MB. The same bytes store once. `origin`, when set, is the id of the PNG original a render was made from. A later put of the same bytes does not clear an origin already stored.

Args: `{mime, kind, base64, origin?}`. `mime` is `image/png` or `image/svg+xml`. `kind` is `svg`, `png-render`, `png-original`, or `fetch`. `origin` is 64 lowercase hex characters, or omitted.

Result: `{id, bytes, totalBytes, warn}`.

Errors: `bad_args`, `too_large`, `internal`.

### asset.read

State: real (D-9)

Returns one slice of a stored asset so a larger file can be reassembled. `len` is at most 1 MB of raw bytes, then base64.

Args: `{id, offset, len}`. `offset` is 0-based. `len` is from 1 to 1048576.

Result: `{mime, offset, base64}`. The base64 is the slice that starts at `offset`. An `offset` equal to the size returns an empty slice. An `offset` past the size is `bad_args`.

Errors: `bad_args`, `not_found`, `internal`.

### attachment.open

State: real (N-7)

Copies one stored part into the runtime open directory and asks the host to open it.

Args: `{messageId, partId}`. `messageId` is `msg:<ra_id>:<emailId>`. `partId` is the stored part id. Any other key, a missing or empty id, an id that does not start with `msg:`, or a missing `partId` is `bad_args`. A well-formed id that is not a stored row, or a part that is not on that message, is `not_found`.

When the body is not stored, this command fetches it first. A download runs as activity `attachment.download`. The copy uses a sanitized filename under `$XDG_RUNTIME_DIR/pavillion/open/`. The host opens that copy. The page asks first when the type is executable. This command does not ask.

Result: `{}`.

Errors: `bad_args`, `not_found`, `not_ready`, `auth`, `network`, `server`, `internal`.

### attachment.save

State: real (N-7)

Writes one stored part to disk.

Args: `{messageId, partId, destPath}`. `messageId` and `partId` match `attachment.open`. `destPath` is an absolute path. The page opens the host save dialog and then calls with that path. An omitted or empty `destPath` is `bad_args`. When the body is not stored, this command fetches it first. A download runs as activity `attachment.download`. Save does not warn on executable types.

Result: `{}`.

Errors: `bad_args`, `not_found`, `not_ready`, `auth`, `network`, `server`, `internal`.

### attachment.save_all

State: real (N-7)

Writes every stored part whose disposition is attachment into one folder.

Args: `{messageId, destDir}`. `messageId` matches `attachment.open`. `destDir` is an absolute directory that already exists. The page opens the host folder dialog and then calls with that path. An omitted or empty `destDir`, or a path that is not a directory, is `bad_args`. Embedded Content is not written. A filename already in that folder gets a numeric suffix before the extension. When the body is not stored, this command fetches it first. A download runs as activity `attachment.download`. Save All does not warn on executable types.

Result: `{}`.

Errors: `bad_args`, `not_found`, `not_ready`, `auth`, `network`, `server`, `internal`.

### calendar.list

State: planned (T-1)

Lists calendars, including color and account.

### calendar.set

State: planned (T-4)

Creates or updates one calendar.

### contact.allow_remote

State: real (S-3)

`{id, allow}`. `id` is a contact id. `allow` is boolean. Sets the local `contact.allow_remote` flag. The flag is not written into `card_json` and it is not sent to the server. `contact.save` does not change it. An unknown id is `not_found`. Result: `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contact.autocomplete

State: real (O-3)

`{prefix, limit?}`. `prefix` is a string. An omitted `limit` is 8. `limit` is an integer from 1 to 8. Matches `recent_address` whose email or name contains `prefix`, ignoring case. Rank is `count` × recency of `last_used`. Result: `{matches:[{email, name, accountId, color, count, lastUsed}]}`. `accountId` and `color` are the account that last saw that address, or null. Contacts join this list in S-4. A missing `prefix`, a non-string, a `limit` outside that range, or an unknown key is `bad_args`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_ready`, `internal`.

### contact.delete

State: real (S-3)

Deletes one contact through the op queue (`ContactCard/set`). Args: `{id}`. `id` is `<raId>/<contactId>`. Returns `{opId}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contact.export

State: planned (S-4)

`{format:"vcard"|"jscontact"}`. Writes an export the host can save.

### contact.get

State: real (S-1)

Args: `{id}`. `id` is `<raId>/<contactId>`.

Result: `{id, raId, accountId, card, allowRemote, created, updated, marks}`. `card` is the stored JSContact object, including unknown fields. `allowRemote` is the local flag and is not part of the card. `created` and `updated` are unix milliseconds. `marks` is the six names that are on. Adding `marks` does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contact.import

State: planned (S-4)

Imports vCard or JSContact.

### contact.move

State: real (S-3)

Moves one contact into one address book. Args: `{id, bookId}`. `id` is `<raId>/<contactId>`. `bookId` is `<raId>/<bookId>`. The card leaves every book it is in and lands only in the chosen book. A book on the same remote account rewrites `addressBookIds` through `ContactCard/set`. A book on another remote account creates the card there, copies `allow_remote`, marks, and photo blobs, then deletes the original. The book that is already the card's only book is a no-op and returns `{id}` with no `opId`. Otherwise the result is `{id, opId, opIds}`. `id` is the card after the move. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contact.list

State: real (S-1)

Args: `{bookId?, smartId?, letter?, query?, offset, limit}`. `bookId` is `<raId>/<bookId>`. `smartId` is a stored collection id. `letter` is `A`–`Z` or `0-9`. A missing letter lists every letter. `query` is a contact search. `offset` is an integer `>= 0`. `limit` is an integer from 1 to 10000. `offset` and `limit` are required.

Result: `{contacts:[{id, raId, accountId, fullName, sortName, emails, bookIds, organization, phone, allowRemote, created, updated, marks, primaryEmail}], total}`. `id` is `<raId>/<contactId>`. `emails` and `bookIds` are arrays. `emails` lists every address on the card. `primaryEmail` is the address with JSContact `pref` 1, or Personal, then Work, then the first other filled email when none is marked (Andrew, 2026-12-31). `marks` is the six names that are on. Rows are ordered by `sortName`, then `fullName`. A `smartId` lists that collection, including nested collections and a stored search query. Adding `marks` or `primaryEmail` does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contact.save

State: real (S-3)

Creates or updates one contact through the op queue (`ContactCard/set`). Args: `{card, id?, bookId?, photoPng?}`. `card` is a JSContact object. `id` is `<raId>/<contactId>` for an update. A create omits `id` and requires `bookId` as `<raId>/<bookId>`. `photoPng` is a base64 PNG. The core stores it as a blob and writes `photos` on the card. Unknown JSContact fields already stored stay. `allow_remote` stays. Returns `{id, opId}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contactsmart.create

State: real (S-2)

Creates a custom collection. Args: `{name, parentId?, query?}`. `name` is a non-empty string under 128 bytes. `parentId`, when present, is an existing collection id. `query`, when present, is a non-empty contact search string under 2000 bytes and makes a search collection. Returns `{id}`. The id is `cs:u` plus a number. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contactsmart.delete

State: real (S-2)

Deletes a collection and its nested collections. Args: `{id}`. Starters may be deleted. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contactsmart.get

State: real (S-2)

One collection. Args: `{id}`. Result: `{id, parentId, name, badge, starter, members, icon, query, marks}`. `members` is the address book ids currently in that collection, not counting nested collections. `parentId`, `icon`, and `query` are null when unset. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contactsmart.list

State: real (S-2)

Args: `{}`. Result: `{nodes:[{id, parentId, kind, label, order, total, hasChildren, members, badge, starter, icon, query, marks}]}`. `kind` is `smart`. Counts are live from the store. A parent includes every descendant. A search collection counts the local hits of its query. `members` is the address book ids in that collection. A starter lists its live match, after include and exclude. A custom collection lists only the books that were included. `hasChildren` is true when a nested collection is present. `badge` is `total`. `icon` and `query` are null when unset. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_ready`, `internal`.

### contactsmart.rename

State: real (S-2)

Renames a collection. Args: `{id, name}`. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### contactsmart.set

State: real (S-2)

Updates a collection. Args: `{id, name?, badge?, members?, icon?, query?}`. `badge` is `total`. `members`, when present, is the complete list of address book ids that should be on for that collection alone. The core stores include and exclude rows against the live match. `icon` is an Icon Wizard snippet, or null to clear it. A starter ignores `icon`. `query` is a contact search string, or null to clear it. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### debug.activity_demo

State: real (I-1)

Debug builds only. A build with `NDEBUG` does not register this command. `make test` builds the core without `NDEBUG`.

`{steps, ms}`. `steps` is an integer from 1 to 10000. `ms` is an integer from 0 to 60000, the pause between progress reports. This command is `worker`. It begins a cancellable `sync.mail` activity titled `Demo activity` and returns before the steps run. The stepper honors cancel. At most 8 demos are outstanding in one session.

Result: `{id}`. `id` is `act-<n>`.

Errors: `bad_args`, `internal`.

### debug.secret_smoke

State: real (K-1)

Debug builds only. A build with `NDEBUG` does not register this command. `make test` builds the core without `NDEBUG`.

`{op, user, label?, value?, expect?}`. `op` is `set`, `get`, or `delete`. `user` is the account key. `set` requires `label` and `value`. `get` compares `expect` when it is present and does not return the secret.

Result: `{state}` for `set` and `delete` (`ok` or `missing`). `{state, match}` for `get`. `state` is `stored` or `missing`. `match` is true only when the stored value equals `expect`.

Errors: `bad_args`, `locked`, `failed`, `internal`.

### debug.seed_messages

State: real (N-3)

Debug builds only. A build with `NDEBUG` does not register this command. `make test` builds the core without `NDEBUG`.

`{mailboxId, count}`. `mailboxId` is a mailbox tree node id. `count` is an integer of at least 1. The command inserts `min(count, preferences.cache.listRows)` new local rows into that mailbox. It does not use the network. A missing mailbox is `not_found`.

Result: `{inserted, mailboxId}`. `inserted` is how many rows were written. The command posts `mail.messages_changed` for that account with empty `created`, `updated`, and `destroyed` arrays.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### draft.attach

State: real (O-4)

`{draftId, path, inline}`. `path` is an absolute path. `inline` is boolean. Copies the file into the profile SHA-256 store and appends it to the draft. Result: the Lock draft object. An omitted field, a relative path, or an unknown key is `bad_args`. A missing draft is `not_found`.

### draft.detach

State: real (O-4)

`{draftId, id}`. Removes one attachment from the draft. Result: the Lock draft object.

### draft.discard

State: real (O-1)

`{id}`. `id` is the local draft id. Discards the local draft and queues deletion of the server copy. Result: `{opId}`. `opId` is the `draft.destroy` queue row, for tab-bar Undo. A missing id, an unknown key, or an id that is not a local draft is `bad_args` or `not_found`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### draft.get

State: real (O-1)

`{id}` or `{messageId}`. One of them is required. `id` is the local draft id. `messageId` is `msg:<raId>:<emailId>`. A stored `$draft` with no local row is copied into `draft_local`. Result: the Lock draft object, plus `serverEmailId` (null until the first successful server save). `format` is `html` or `plain`. A missing `format` on an old row is `html`. A missing `quoteHtml` or `quoteText` on an old row is empty. A missing both, both present, an unknown key, or an id that is not a draft is `bad_args` or `not_found`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### draft.new

State: real (O-1)

`{mode, sourceId?, identityId?, accountId?}`. `mode` is `new`, `reply`, `reply_all`, `forward`, or `forward_attach`. Starts a draft and writes `draft_local` at once. A new draft with omitted `identityId` uses `preferences.default_identity`, else the first identity of `accountId`, else the first identity in the profile. `reply`, `reply_all`, and `forward` with omitted `identityId` use the O Lock order: the identity whose email matches the original To, then Cc, then Bcc, else the first identity of the source mailbox's remote account, else `preferences.default_identity`. An explicit `identityId` wins. A new draft copies that identity's stored Reply-To onto `replyTo` when the identity has one. A new draft copies `preferences.mail.composeFormat` onto `format`. `reply` and `reply_all` set `inReplyTo` and `references` from `sourceId`, fill To and Cc per the O Lock, and prefix the subject once. `forward` prefixes the subject once. When the sanitized original has pictures, the attribution line or forward header plus that body go onto `quoteHtml` and `quoteText`, and the editable `html` is an empty paragraph. That pictured `quoteHtml` carries the light message defaults, black text on white, at the start of the head. A letter that set its own colors keeps them. When that original has no pictures, the quote goes into `html` and `text` as the traditional editable quote, and `quoteHtml` and `quoteText` stay empty. `reply`, `reply_all`, and `forward` copy the source Content-ID parts as inline attachments, copy disposition `attachment` parts as chips, fetch remote pictures with the Load caps, and rewrite those quote pictures to `cid:`. `forward_attach` prefixes the subject once, leaves To empty, and attaches the raw `.eml` of `sourceId`. Result: the Lock draft object.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### draft.save

State: real (O-1)

`{id, to?, cc?, bcc?, replyTo?, subject?, text?, html?, identityId?, server?}`. Writes `draft_local`. `replyTo` is the draft Reply-To list. `html` is sanitized in compose mode before it is stored. When `html` is present and `text` is omitted, `text` is `pav_html_text` of that HTML. `quoteHtml` and `quoteText` stay as `draft.new` wrote them. The page does not send them. `server` true queues `draft.save` (`Email/set` create with `$draft` and `$seen`, destroying the previous server draft id). When `quoteHtml` is non-empty, that server body is one HTML document: the editable HTML, then `quoteHtml`. When `quoteHtml` is a full document, the editable HTML is inserted at the start of that body. A pictured `quoteHtml` keeps the light message defaults in that joined HTML. The plain part is then the editable text followed by `quoteText`. When `quoteHtml` is empty, the stored `html` and `text` are the body. Omitted `server` is false. Result: the Lock draft object.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### html.sanitize

State: real (O-2)

`{html?, text?}`. Sanitizes `html` in compose mode and returns `{html, text, wordCount, readingGrade}`. `text` is `pav_html_text` of the sanitized HTML. When `html` is omitted, `text` is required and the reply keeps that text with an empty `html`. `wordCount` and `readingGrade` are the same core count the reader stores: words of the whole text, and an English Flesch–Kincaid grade or null when that estimate is not made. A missing `html` and a missing `text`, a non-string, or an unknown key is `bad_args`. Adding this command, and adding `wordCount` and `readingGrade`, does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_ready`, `internal`.

### draft.mime

State: real (O-4)

`{id}`. Builds the draft MIME to a file under the profile cache and returns `{path}`. When `quoteHtml` is non-empty, the HTML part is one document: the editable HTML, then `quoteHtml`. When `quoteHtml` is a full document, the editable HTML is inserted at the start of that body. A pictured `quoteHtml` keeps the light message defaults in that joined HTML. The plain part is then the editable text followed by `quoteText`. When `quoteHtml` is empty, the stored `html` and `text` are the body. Inline parts are `multipart/related` with `Content-ID` matching the `cid:` in that HTML. Send stays O-5.

### draft.send

State: planned (O-5)

`{draftId, sendAt?}`. Queues a final save, then hands the draft to the outbox.

### event.delete

State: planned (T-4)

Deletes one event, with the same scope fields as `event.save`.

### event.export

State: planned (T-5)

Exports events as `.ics`.

### event.get

State: planned (T-1)

Returns one event.

### event.import

State: planned (T-5)

Imports `.ics`.

### event.range

State: planned (T-3)

`{calendarIds, start, end, tz}`. Returns occurrences in that window.

### event.save

State: planned (T-4)

`{event, scope:"this"|"following"|"all", occurrenceStart?}`.

### export.read_text

State: real (D-9, 2026-10-29)

Reads a text file the user picked in the host open dialog (`host.dialog.open`). The page never reads files itself. Icon import uses this for `{ kind: "pavillion.icons", icons }`.

Args: `{path}`. `path` follows the `export.write_text` rules, and the path must name an existing regular file.

Result: `{text}`. The file is at most 1.5 MiB, enough for an account transfer with a 1 MiB icon encoded in base64. An embedded NUL is refused. The core does not log the text.

Logs one `INFO` line (`export`): `read <bytes> bytes from <file name>` (the name only, not the directory).

Errors: `bad_args`, `too_large`, `internal` (cannot read).

### export.write_bytes

State: real (D-9, 2026-12-19)

Writes a page-built binary file to a path the user picked in the host save dialog (`host.dialog.save`). The Icon Wizard uses this for the edited PNG. The page never writes files itself. SVG text uses `export.write_text`, because a PNG contains NUL bytes and that command refuses them.

Args: `{path, base64}`. `path` follows the `export.write_text` rules. `base64` is standard base64 of the file bytes. The decoded file is at most 8 MiB. An empty or invalid encoding is refused. The core does not log the bytes.

Result: `{bytes}`, the number of bytes written. The file is written whole through the platform private writer (`0600`, replaced if present).

Logs one `INFO` line (`export`): `wrote <bytes> bytes to <file name>` (the name only, not the directory). Failures log `WARN` with the file name.

Errors: `bad_args`, `too_large`, `internal` (cannot write).

### export.write_text

State: real (D-10, 2026-10-20)

Writes a page-built text export (for example the Accounts CSV) to a file the user picked in the host save dialog (`host.dialog.save`). The page never writes files itself: a WebKitGTK blob download does nothing in the Tauri window, and there is no fs plugin.

Args: `{path, text}`. `path` follows the `log.export` rules: absolute, under 4096 bytes, no CR or LF, not ending in `/`, not a directory, and its parent directory exists. `text` is a UTF-8 string of at most 8 MiB (JSON strings are UTF-8, and an embedded NUL is refused). The file is written whole through the platform private writer (`0600`, replaced if present). Callers must never pass secrets; the accounts export carries no username or password and account rows never hold a secret.

Result: `{bytes}`, the number of bytes written.

Logs one `INFO` line (`export`): `wrote <bytes> bytes to <file name>` (the name only, not the directory). Failures log `WARN` with the code.

Errors: `bad_args`, `too_large`, `internal` (cannot write).

### iconlib.refresh

State: real (D-9)

Fetches the search catalog for `fontawesome` or `material` and replaces that library's rows. Font Awesome is the public GraphQL catalog for release 7.3.1: `icons { id label membership { free pro } }`. A row is stored with family `brands` when `membership.free` or `membership.pro` contains the style string `brands`. Other rows store an empty family. Material Symbols is the fonts.google.com metadata document, with the `)]}'` prefix removed, and its family is empty. Those hosts are not added to the page. The core does not log the body.

Args: `{id}`.

Result: `{id, count}`.

Errors: `bad_args`, `too_large`, `network`, `internal`.

### iconlib.search

State: real (D-9)

Searches one library's cached names. An empty or omitted query returns the first page, ordered by popularity, then name. `limit` defaults to 80 and is clamped to 200.

Args: `{id, query?, limit?}`.

Result: `{icons:[{name, label, family}]}`. `family` is a string, `brands` or empty. Adding it does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `internal`.

### files.delete

State: planned (U-2)

Deletes a file or an empty folder after the UI confirms.

### files.download

State: planned (U-2)

Streams a file to a local path. The bytes are not part of the JSON reply.

### files.get

State: planned (U-1)

Returns metadata for one file node.

### files.list

State: planned (U-1)

`{accountId, parentId}`. Lists one folder.

### files.mkdir

State: planned (U-2)

Creates a folder.

### files.move

State: planned (U-2)

Moves or renames a file node.

### files.upload

State: planned (U-2)

Streams a local file into a folder. The bytes are not part of the JSON arguments.

### identity.list

State: real (M-3)

Args: `{accountId?}`. Omitted lists every account. An unknown id returns an empty list.

Result: `{identities:[{accountId, raId, id, name, email, replyTo, bcc, mayDelete, number}]}`. `replyTo` and `bcc` are the stored JSON or null. `mayDelete` is a boolean. `number` is the account number. Signatures are stored and are not returned.

Errors: `bad_args`, `not_ready`, `internal`.

### index.rebuild

State: real (Q-1)

Args: `{}`.

Result: `{activityId}`. `activityId` is `act-<n>`. The activity kind is `index.rebuild`, the title is `Rebuild`, and it is cancellable. A rebuild that is already running returns that same id. The work deletes the full-text index and inserts it again from the stored messages, in batches, and reports progress in messages. Cancel leaves a partial index. Body text is indexed only when `body_state` is `fetched`.

Errors: `bad_args`, `not_ready`, `internal`.

### link.open

State: real (N-4)

`{url}`. Opens an http or https URL in the system browser. The page asks first. Any other scheme, including mailto, is `bad_args`. The command does not ask. The URL is not logged.

Result: `{}`.

Errors: `bad_args`, `internal`.

### log.client

State: real (G-2)

Replaces `pav_ui_log` for hosts that speak JSON.

Args: `{subsystem, level, message}`. `subsystem` matches `^[a-z][a-z0-9_]{0,15}$`. `level` is `error`, `warn`, `info`, `debug`, or `trace`. `message` is a string of at most 2000 bytes. CR, LF, and CRLF become U+23CE. The formatted line keeps that message. The core accepts 50 lines per second (H-4): later lines in that second are dropped, still answer `{}`, and are counted into one `WARN ui log.client dropped N lines over 50 per second` at the next accepted second. Every line is redacted and collapses with an identical previous line like any `pav_log` line.

Result: `{}`.

Errors: `bad_args`, `too_large`, `not_ready`, `internal`.

### log.export

State: real (H-3, from H-4 reads log.db)

Writes the lines that match a filter from the profile's `log.db`, oldest first, through the log thread (H-4). The bytes are C-CORE file lines with UTC stamps, including each trailing newline. When `log.db` is not open (no profile attached) it writes the matching ring lines instead. The view uses this same predicate for the lines it shows. Copy uses those UTC lines. Print draws the on-screen line instead.

Args: `{path, filter}`. `path` is an absolute file path whose parent directory exists. `filter.levels` is an array of `ERROR`, `WARN`, `INFO`, `DEBUG`, and `TRACE`. A line is kept only when its level is in that array. An empty array keeps nothing. `filter.subsystems` is an array of subsystem names, or null. Null and omitted both keep every subsystem. An empty array keeps nothing. `filter.text` is a string of at most 2000 bytes. Omitted or empty, it keeps every line. Otherwise the line is kept when the file line, without its trailing newline, contains that text. The match is literal and ASCII case-insensitive. `filter.since`, `filter.until`, and `filter.session` are as in `log.query`, so Copy, Save, and Print use the view's query.

Result: `{lines}`. `lines` is how many lines were written.

Errors: `bad_args`, `too_large`, `internal`.

### log.live

State: real (H-4, 2026-12-24)

Turns `log.lines` delivery on or off. The ring and `log.db` still keep every line.

Args: `{on}`. `on` is a boolean.

Result: `{}`.

Errors: `bad_args`, `not_ready`.

### log.query

State: real (H-4)

Reads older lines from the profile's `log.db` through the log thread ([H-LOGGING.md](H-LOGGING.md) Lock). `log.tail` stays the ring.

Args: `{beforeSeq?, since?, until?, limit, levels?, subsystems?, text?, session?}`. `since` and `until` are UTC milliseconds (`since <= ts < until`; either omitted is open), read through the `ts` index; the Log view passes its time range (default the last 12 hours) when the user widens it. The result is the newest matching lines with a `seq` below `beforeSeq`, oldest first. `session` is `current`, `previous`, `all` (default), or a session id. `limit` is required, an integer from 1 to 10000. `beforeSeq` is an integer >= 1. `levels`, `subsystems`, and `text` are as in `log.export`'s filter; `levels` omitted keeps every level.

Result: `{lines:[{seq, ts, level, subsystem, text, session, marks}], sessions:{"<id>": startedMs}, currentSession}`: the `log.tail` row shape plus each row's session id, the start (UTC ms) of each session in the page, and this run's id (separators, H-4). `marks` is the six names that are on (I-3). Fewer than `limit` lines means there is nothing older in range. `previous` with no earlier run returns no lines.

Errors: `bad_args`, `not_ready` (no `log.db` open), `internal`.

### log.stats

State: real (H-4)

Reads the size of the profile's `log.db` through the log thread ([H-LOGGING.md](H-LOGGING.md) Lock, Retention).

Args: `{}`. Returns `{bytes, records, oldestSeq, oldestTs, capMb}`. `bytes` is `(page_count - freelist_count) * page_size`. `oldestTs` is UTC milliseconds or null when empty. `capMb` is `preferences.log_max_mb`. `oldestSeq` is null when empty.

Errors: `bad_args`, `not_ready` (no `log.db` open).

### log.tail

State: real (H-1)

Reads the in-memory ring, not the file. The ring keeps the last 10,000 lines, the same bytes the log thread wrote.

Args: `{sinceSeq?, limit?, minLevel?, subsystems?}`. `sinceSeq` is an integer; the result is lines with a greater `seq`. Omitted, it is 0. `limit` is an integer from 1 to 10000 and defaults to 10000. The result is the newest matching lines, oldest first. `minLevel` is `error`, `warn`, `info`, `debug`, or `trace` and defaults to `debug`; a line numerically above it is left out (`error` is the most severe). `subsystems` is an array of subsystem names as they appear in the file (`core`, `ui`, `config`). Omitted, every subsystem is kept.

Result: `{lines:[{seq, ts, level, subsystem, text, marks}]}`. `seq` counts from 1 for the life of the process. `ts` is the file's UTC stamp. `level` is `ERROR`, `WARN`, `INFO`, or `DEBUG`. `text` is the message without the trailing newline. `marks` is the six names that are on when that seq is already in `log.db`, otherwise `[]` (I-3). The file line is the stamp, a space, the level padded to five characters, a space, the subsystem, two spaces, and the message.

The log thread also posts `log.lines` with that same object, at most one batch per 100 ms. There is no `log.line` event. A batch waits so a burst is one event; shutdown posts whatever is still waiting.

Errors: `bad_args`, `not_ready`, `internal`.

### log.trim

State: real (H-4)

Trims `log.db` oldest first until it fits the cap, then runs `incremental_vacuum`, on the same path as shutdown.

Args: `{mb?}`. With `mb` (integer 1 to 100) it writes `preferences.log_max_mb` and trims to it (Settings Apply). Without `mb` it trims to the saved cap and writes nothing (Settings Trim Now). Returns the `log.stats` result after the trim. Other values are `bad_args`.

Errors: `bad_args`, `not_ready`, `internal`.

### log.trim_preview

State: real (H-4)

Deletes nothing. Args: `{mb}` (integer 1 to 100). Returns `{bytes, records, oldestTs}` estimated for a trim to `mb`, from per-row size estimates scaled to the measured size (about 10 % accuracy). The Settings slider calls it while moving. `oldestTs` is null when nothing would be kept.

Errors: `bad_args`, `not_ready`.

### mailbox.create

State: real (M-6)

Creates a mailbox through `Mailbox/set`. Args: `{name, raId}` or `{name, accountId}`, optional `parentId` and `role`. `accountId` uses that profile account's first remote account. Returns `{opId}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### mailbox.delete

State: real (M-6)

Deletes a mailbox through `Mailbox/set`. Args: `{id}`. `id` is `mbx:<raId>:<mailboxId>`. Returns `{opId}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### mailbox.list

State: real (M-3)

Args: `{accountId?}`. Omitted lists every profile account. An unknown id returns `{nodes:[]}`.

Result: `{nodes:[{id, parentId, kind, label, role, order, unread, total, hasChildren, swatch, marks, subscribed}]}`. `marks` is the six names that are on for that mailbox or account (Andrew, 2026-12-21). `subscribed` is true or false on a mailbox node, from `mailbox.is_subscribed`. An account node omits `subscribed`. Adding `subscribed` does not bump `PAVILLION_API_VERSION`. One root per profile account (`kind` `account`, `id` the account id, `swatch` the account color or null, `order` the account's index). `unread` and `total` are counted from local messages in that mailbox. `total` skips a message whose keywords contain `$deleted`. `unread` also requires not seen and not draft. The account root sums those recounted numbers. A parent mailbox adds the recounted unread and total of every mailbox inside it (Andrew, 2026-12-29). The account root still sums each mailbox once. Adding that rollup does not bump `PAVILLION_API_VERSION`. A message in two mailboxes counts in each. The stored `mailbox.unread` and `mailbox.total` stay the server's `unreadEmails` and `totalEmails`. Mailbox `id` is `mbx:<accountId>/<jmapAccountId>:<mailboxId>`, `kind` `mailbox`, `swatch` null, `role` null when the mailbox has none. A mailbox whose parent is missing hangs off the account root. `order` is the sibling index after `sortOrder`, then role (inbox, drafts, sent, archive, junk, trash, then any other role, then none), then name, then id.

Errors: `bad_args`, `not_ready`, `internal`.

### mailbox.move

State: real (M-6)

Reparents a mailbox. Args: `{id, parentId?}`. `id` is `mbx:<raId>:<mailboxId>`. A missing `parentId` moves it to the account root. Returns `{opId}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### mailbox.rename

State: real (M-6)

Renames a mailbox. Args: `{id, name}`. `id` is `mbx:<raId>:<mailboxId>`. Returns `{opId}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### mailbox.subscribe

State: real (M-6)

Subscribes or unsubscribes a mailbox. Args: `{id, subscribed}`. `subscribed` is a boolean. Returns `{opId}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### message.archive

State: real (M-6)

Moves messages to the Archive mailbox. Args: `{ids, raId?}`. Each id is a stored email id with `raId`, or `msg:<raId>:<id>`. A missing archive mailbox is `not_found`. The op flushes at once. Returns `{opId, opIds}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### message.delete

State: real (M-6)

`{ids, raId?, permanent?}`. Moves to Trash, or destroys when `permanent` is true. The op flushes at once. Returns `{opId, opIds}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### message.get

State: real (N-1)

One stored message. Args: `{id, allowRemote, trusted, headers}`. `id` is `msg:<ra_id>:<emailId>`, the same non-splitting shape as a mailbox id. `allowRemote` is a boolean and defaults to false. `trusted` is a boolean and defaults to false. `headers` is a boolean and defaults to false. Any other key, a missing or empty id, an id that does not start with `msg:`, a non-boolean `allowRemote`, a non-boolean `trusted`, or a non-boolean `headers` is `bad_args`. A well-formed id that is not a stored row is `not_found`. Adding `trusted` does not bump `PAVILLION_API_VERSION`. Adding `headers` does not bump it either.

A cached body is returned when `body_state` is `fetched` and every stored body file is still on disk. When `body_cache.store_version` is missing or behind the current store version, that open downloads the raw message once and stores the current parse. A failed upgrade still returns the old cache. Anything else fetches. When an HTML file is present, this command uses the sanitized files written when the body was stored, writes them first if they are missing or stale, and returns `htmlUrl`, `htmlBytes`, `links`, and `linkText`. `htmlBytes` is the size of the HTML `pav-html` will serve for this viewing. `hasRemote` is true when that HTML referred to a remote image. `allowRemote` false serves the blocked file for this viewing and drops a loaded viewing. `allowRemote` true serves the stored loaded file when that file is current. Otherwise it sanitizes the raw HTML again with those remote addresses kept, fetches the images, rewrites each saved picture to `pav-blob://localhost/<raId>/<hash>`, writes `body-load:<rowid>` and `body-load-trusted:<rowid>`, and does not write the cached sanitized files. A picture already saved for that email and URL is read from the shared store. Arrival-time fetch writes those loaded files after the pictures are saved. A new successful fetch is written to the shared store and `remote_image`. A fetch follows one same-host redirect when `Location` is `https`, including a relative `Location`. The request may be `http` or `https`. A `cf-mitigated: challenge` reply retries that URL in the hidden browser view. That view keeps bytes only when the loaded resource is that same URL. If that fetch does not return the picture, Load tries that URL two more times. After the third miss, that picture stays the pixel. `remoteLoaded` is true only when at least one image was embedded. When this call has `allowRemote` true, `attachments` includes each saved remote picture.

`trusted` true serves the cached trusted file, which keeps a checkbox `input` and a `label` `for`, and which writes chart tooltips as `data-pav-tip`. Scripts stay out. An untrusted file writes no chart tip. That file is written with the untrusted file. It does not replace the untrusted file. `trusted` false, or the next `message.get` that omits it, serves the untrusted file and drops a loaded slot unless `allowRemote` installed one. Leaving the message, which is the next `message.get` with `allowRemote` false and `trusted` false, serves the blocked file. The loaded files stay. A failed image stays the pixel. Attachment rows carry part id, name, mime, size, cid, disposition, and the leaf hash when that parse stored it. Embedded Content also includes each `data:image` picture and each top-level inline SVG drawing extracted from the stored HTML. Those rows use part ids `html:img:<n>` and `html:svg:<n>`. When this call has `allowRemote` true, Embedded Content also includes each saved remote picture as part id `remote:<n>`. Before Load, those remote rows are omitted. A Content-ID leaf is served on `pav-cid` when that cid belongs to that email. Other attachment bytes stay in the shared store after the parse. `pav-blob://<raId>/<hash>` serves a stored leaf when that remote account names the hash. The page asks with `pav-blob://localhost/<raId>/<hash>`. Opening and saving them is `attachment.open`, `attachment.save`, and `attachment.save_all`. A cached body whose store version is behind, or whose cid leaf is missing, downloads the raw message once and splits every leaf into the profile-wide store. When the cached sanitizer version is older, and the letter has Content-ID parts, that open downloads the raw message again and stores those parts again. `headers` true downloads the raw message once when `body-head:<rowid>` is missing, and writes that header block.

Result:

```json
{
  "id": "msg:foods/a1:e1",
  "from": [{"name": "Ann", "email": "a@b"}],
  "to": [],
  "cc": [],
  "bcc": [],
  "replyTo": [],
  "subject": "",
  "date": 1700000000000,
  "messageId": ["<id@host>"],
  "listId": "",
  "authenticationResults": "",
  "text": "",
  "textOmitted": false,
  "htmlUrl": "pav-html://mail/1",
  "htmlBytes": 128,
  "headerUrl": "pav-html://header/1",
  "sourceUrl": "pav-html://source/1",
  "links": ["https://example.test/a"],
  "linkText": ["Go"],
  "hasRemote": false,
  "remoteLoaded": false,
  "attachments": [
    {"partId": "2", "name": "a.png", "mime": "image/png", "size": 68, "cid": "logo@pavillion.test", "disposition": "inline"}
  ],
  "isDraft": false,
  "identityHint": null,
  "size": 4096,
  "wordCount": 120,
  "readingGrade": 8
}
```

`date` is `sent_at`, then `received_at`, then null. Address fields are the stored arrays, or `[]`. `messageId` is the stored array of strings, a bare string wrapped as one entry, or `[]`. `identityHint` is the identity on that remote account whose email equals the first From address, or null. `text` is the whole plain-text file when that file is at most `preferences.cache.inlineMb` megabytes (default 2). A larger file leaves `text` null and sets `textOmitted` true. The reply never contains a prefix of the part. `htmlUrl` is `pav-html://mail/<rowid>` when a sanitized file is ready, and null when the message has no HTML. `htmlBytes` is that document's size in bytes, and 0 when `htmlUrl` is null. Adding `htmlBytes` does not bump `PAVILLION_API_VERSION`. `size` is `email.size`. `wordCount` is the stored word count, or 0 when none is stored yet. `readingGrade` is the stored Flesch–Kincaid grade, or null when that estimate was not made. Adding `size`, `wordCount`, and `readingGrade` does not bump `PAVILLION_API_VERSION`. `headerUrl` is `pav-html://header/<rowid>` when the body is stored. That URL serves the RFC header block, a blank line, and the MIME wrapper as `text/plain`. The bytes are not in the reply. `sourceUrl` is `pav-html://source/<rowid>` when the stored HTML file exists, and null otherwise. That URL serves the stored HTML as `text/plain`, not the sanitized letter. Adding `headerUrl` and `sourceUrl` does not bump `PAVILLION_API_VERSION`. `links` is the real URLs in order, or `[]`. `linkText` is the visible text of each of those links, in the same order, or `[]`. Adding `linkText` does not bump `PAVILLION_API_VERSION`. `remoteLoaded` is true only when this call embedded at least one remote image. HTML bytes are not in the reply. The cached file uses the sentinel pane id `pav-sentinel`. `pav-html` rewrites that to the pane id in the URL as it serves. Strings are data.

Errors: `bad_args`, `not_found`, `not_ready`, `auth`, `network`, `server`, `internal`.

### message.print

State: real (N-4)

Hold a light print document for one tab of a stored message. Args: `{id, tab}`. `id` is `msg:<ra_id>:<emailId>`. `tab` is `plain`, `attachments`, `header`, or `source`. Any other key, a missing id, an id that does not start with `msg:`, or a tab outside that list is `bad_args`. A well-formed id that is not a stored row is `not_found`. Message and Translate print the open `pav-html` letter and do not use this command. The held document is black text on white. Plain is the plain body, or a short note when that body is missing or too large to show. Attachments is a table of filename, type, and size. Header is the stored RFC header block, a blank line, and the MIME wrapper. Source is the stored HTML. Those texts are escaped. The command does not change the open viewing. Adding `message.print` does not bump `PAVILLION_API_VERSION`.

Result:

```json
{"url": "pav-html://print/1"}
```

`pav-html://print/1` serves that held document as `text/html`. A later `message.print` replaces it. Stop drops it.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### message.list

State: real (N-3)

One stored page, newest `receivedAt` first. The page loads this one reply. It does not ask again while scrolling.

Args: `{view}`. `view.kind` is `mailbox`, `search`, `unified`, `threaded`, or `smart`.

`mailbox` and `threaded` take `{id}`. `id` is the mailbox tree node id (`mbx:<ra_id>:<mailboxId>`). `threaded` returns the same rows as `mailbox`. The page groups those rows when Threaded is on (N-6c). A missing id is `bad_args`. An id that is not a stored mailbox is `not_found`.

`smart` takes `{id}`. `id` is the smart folder id (`sf:…`). The reply is the distinct messages in that folder and every nested smart folder, one row per message, newest membership `received_at` first, then `email.rowid`. A search smart folder lists the local hits of its query, newest `received_at` first. A missing id is `bad_args`. An unknown id is `not_found`. `accountId` is null. Adding `smart` does not bump `PAVILLION_API_VERSION`.

`unified` takes `{name}`. `name` is `inbox`, `unread`, `flagged`, `drafts`, or `sent`. `inbox`, `drafts`, and `sent` are those roles across accounts. `unread` is every unseen message, including an unseen draft. `flagged` is every flagged message. There is no `id`. An unknown name is `bad_args`. An empty match is `total` 0.

`search` takes `{query}` and is the local search syntax. There is no `id`. It is the same call as `search.run` with `server` false.
Optional `caseSensitive`, `includeArchive`, and `includeJunk` are booleans.
Omitted means case off, archive on, and junk and trash on. A non-boolean is `bad_args`.

Any other key, any other `view` key, a missing kind, `offset`, or `limit` is `bad_args`.

Result:

```json
{
  "accountId": "andrew-500foods-com",
  "total": 3,
  "messages": [
    {
      "id": "e3",
      "raId": "andrew-500foods-com/a1",
      "from": "Ann",
      "to": "Pat",
      "subject": "Hello",
      "preview": "",
      "receivedAt": 1700000000000,
      "seen": false,
      "flagged": false,
      "answered": false,
      "forwarded": false,
      "hasAttachment": false,
      "accountId": "andrew-500foods-com",
      "marks": [],
      "threadId": "t1",
      "size": 2048
    }
  ]
}
```

`messages` is at most `preferences.cache.listRows` (default 10,000, from 1 to 10,000). `total` counts every matching row, including rows past that cap and past the 2 MB cut. A row whose `keywords` object contains `$deleted` is omitted, and `total` counts the rows that remain. Null or invalid keywords stay. The keyword stays stored. Order for a mailbox, a role, a smart folder, or a flat thread is `received_at` descending, then `email.rowid` descending. `receivedAt` for those is the mailbox membership time. A smart folder uses the newest membership time among its member mailboxes. Unread, flagged, and search use the message's `received_at`. Search order is bm25, then that time, then `email.rowid`. `from` and `to` are the first address's name, or its email when the name is empty, or `""`. `subject` and `preview` are `""` when stored null. The result `accountId` is the profile account for `mailbox` and `threaded`, and null for `unified`, `smart`, and for a search that is not pinned to one account. Each row's `accountId` is the profile account that owns that message. Each row includes `raId`, the remote account id.

Each row also includes `marks`, the six names `heart`, `star`, `bookmark`, `tag`, `clock`, and `briefcase` that are on in that message's keywords (Andrew, 2026-12-21). Each row includes `threadId`, the stored server thread id, or `""` when that id is missing (N-6c). Adding `threadId` does not bump `PAVILLION_API_VERSION`. Each row includes `draft`, true when the stored keywords contain `$draft` (O-1). Adding `draft` does not bump `PAVILLION_API_VERSION`. Each row includes `size`, the stored `email.size` in bytes, or 0 when that value is missing (Andrew, 2026-12-29). Adding `size` does not bump `PAVILLION_API_VERSION`. Each row includes `fromDomain`, the host of the first From address, ASCII-lowercased, or `""` when that address has no domain (Andrew, 2026-12-29). Adding `fromDomain` does not bump `PAVILLION_API_VERSION`. Each row includes `folders`, the mailbox names that message belongs to, alphabetical (Andrew, 2026-12-31). Adding `folders` does not bump `PAVILLION_API_VERSION`.

The command still returns the newest rows first. The page shows a mailbox, a smart folder, a unified list, and a threaded list oldest at the top. Unthreaded search stays in this command's order. The row `id` stays the stored email id, and the page asks `message.get` for `msg:<raId>:<id>`. Strings are data. The reply stays under 2 MB: a further row that would pass that is left out, and the first row is kept even when it alone passes 2 MB. `total` does not change.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`, `too_large`.

### message.move

State: real (M-6)

Moves messages to another mailbox. Args: `{ids, mailboxId, raId?}`. `mailboxId` is a stored mailbox id with `raId`, or `mbx:<raId>:<mailboxId>`. The op flushes at once. Returns `{opId, opIds}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### message.raw

State: real (N-7)

Writes the raw `.eml` into the profile cache and returns its path.

Args: `{id, destPath?}`. `id` is `msg:<ra_id>:<emailId>`. Any other key, a missing or empty id, or an id that does not start with `msg:` is `bad_args`. A well-formed id that is not a stored row is `not_found`. `destPath`, when present, is an absolute path. The page opens the host save dialog and then calls again with that path.

The exact server bytes stay named by `email.blob_id`. When that file is not already in the cache, this command downloads it. The page then offers the path through the host save dialog. When `destPath` is set, the cache file is copied there.

Result: `{path}`. `path` is the absolute cache file.

Errors: `bad_args`, `not_found`, `not_ready`, `auth`, `network`, `server`, `internal`.

### message.set_flags

State: real (M-6)

`{ids, raId?, seen?, flagged?, answered?, forwarded?, keywords?:{add,remove}}`. Writes those keywords through the queue, including `$seen`. The op flushes at once. Consecutive flag ops on the same message coalesce. A mail mark stays local: `mark.set` does not enqueue. Returns `{opId, opIds}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### outbox.list

State: planned (O-5)

Lists outbox rows and their state.

### outbox.retry

State: planned (O-5)

Retries a failed send.

### cache.usage

State: real (L-2)

Bytes on disk for cached message text and documents, each account's server counts and sizes, and free space on the storage volume.

Args: `{}`, `{measure?: boolean}`, or `{cancel: true}`. Any other key is `bad_args`. `measure` and `cancel` must be booleans. `cancel` true together with `measure` is `bad_args`. `{}` is the quick read. `{measure: true}` also walks the mail and file sizes the quota does not already split. `{cancel: true}` stops that walk and does not start another. Its result is `{"cancelled": true}`.

Result:

```json
{
  "bodiesBytes": 0,
  "blobsBytes": 0,
  "volumeFreeBytes": null,
  "sizesCheckedAt": null,
  "accounts": [
    {
      "id": "andrew-500foods-com",
      "name": "Andrew",
      "bodiesBytes": 0,
      "blobsBytes": 0,
      "serverBytes": null,
      "mail": { "count": null, "bytes": null, "bodiesBytes": null, "attachmentsBytes": null, "attachmentsCount": null },
      "contacts": { "count": null, "bytes": null },
      "calendars": { "count": null, "bytes": null },
      "files": { "count": null, "bytes": null }
    }
  ]
}
```

`bodiesBytes` and `blobsBytes` are the files the cache limits measure. A missing file counts as 0. One blob file counts once. The totals are the sum of the account rows. Each store object is that account's count and size on the server. `null` means this read does not have the figure. `serverBytes` is the account-wide octet total when the server reports one quota for more than one kind. `volumeFreeBytes` is the free space on the volume that holds the blob directory, or the profile file when that directory is not there. Null when the platform cannot read it. The page builds two columns. Database is `mail.count`, contact `count`, and calendar `count`, and `mail.bodiesBytes` plus contact and calendar `bytes` when those sizes are integers. Document is `mail.attachmentsCount` plus file `count`, and `mail.attachmentsBytes` plus file `bytes` when those sizes are integers. A pool size, and the Document entry count, stay blank until the mail split for that pool is known. A Total row sums each column on its own, leaving out a missing figure. The two columns are not added together. `serverBytes` is not shown.

For an account whose `kind` is missing or `jmap`, and whose stored session has an `https` `apiUrl`, the quick read posts `Quota/get` when `urn:ietf:params:jmap:quota` is present, and `Email/query`, `ContactCard/query`, `CalendarEvent/query`, and `FileNode/query` (`calculateTotal`, `limit` 1) for each capability the raw session advertises. A query `total` is the count and wins over a quota count. An octets or count quota is that column only when every type is the same kind: `Email` or `Mail`, `ContactCard` or `Contact`, `CalendarEvent` or `Calendar`, `FileNode` or `File`. Any other type, or a mix, stays in `serverBytes` and is not labeled as one store. A single-kind octets quota is that store's `bytes`. Calendars and contacts have no other size. A count of 0 is `bytes` 0.

`measure` walks `Email/get` and `FileNode/get` when that store's bytes are still null. The mail get asks for `size`, `textBody`, `htmlBody`, and `attachments`, with `bodyProperties` of `size` only. It does not fetch body values. `mail.bytes` stays the whole message. `mail.bodiesBytes` is the decoded text plus the decoded HTML. `mail.attachmentsBytes` is the decoded attachment sizes. `mail.attachmentsCount` is how many of those attachment parts were counted. A missing part list, or a part without an integer `size`, fails that mail walk and keeps the previous split. A count of 0 is 0 for both. A single-kind octets quota does not skip the mail walk, because a quota does not separate bodies from attachments. The page size is the session's `maxObjectsInGet`, and at most 500. One request carries several windows: half of `maxCallsInRequest`, at most 8, and at most 4 for mail. At most 1,000 windows. A window that stops early (no ids before the total is covered, a missing integer `size`, a non-empty `notFound`, a repeated id, a short window before the total, or the window cap) leaves that store's bytes unset and keeps the previous value. While the walk runs, `cache.change` reports the account, the store, and the running sum, at most every 250 ms, and once more when a store finishes. Cancel stops the walk. A store that finished is kept. A store that did not finish keeps its previous size. The result may include `"cancelled": true`. The last finished walk is stored in `kv` key `limits.server`. `sizesCheckedAt` is its unix millisecond time, or null when none has finished. The quick read fills a null mail or file size from that cache when the session still advertises the store. It also fills `mail.bodiesBytes` and `mail.attachmentsBytes` from `mailBodiesBytes` and `mailAttachmentsBytes` when both are stored. It fills `mail.attachmentsCount` from `mailAttachmentsCount` when that integer is stored. A missing count does not drop the byte split.

Any other `kind`, including `imap`, leaves the five server fields null. M-8 and the later calendar and contacts phases write the same fields. This command does not speak IMAP, CalDAV, or CardDAV. One account's failed read does not fail the command.

Errors: `bad_args`, `not_ready`, `internal`.

### prefs.get

State: real (G-2)

Reads the window and the preferences the core interprets. `preferences.ui` is not included.

Args: `{}`.

Result:

```json
{
  "timezone": "America/Vancouver",
  "weekStart": "monday",
  "timeFormat": "24h",
  "theme": "system",
  "density": "comfortable",
  "windowMaximized": false,
  "windowWidth": 1200,
  "windowHeight": 800,
  "windowX": null,
  "windowY": null,
  "chrome": "system",
  "logLevel": "info",
  "cache": { "bodiesMb": 2048, "blobsMb": 4096, "listRows": 10000, "inlineMb": 2 },
  "mail": { "cssExtra": [], "messageTheme": null, "remoteImageMb": 10, "remoteImageCount": 500, "remoteImagesMb": 50, "remoteImageSec": 8, "remoteImagesSec": 20, "readingWpm": 250, "markReadMs": 1000, "composeFormat": "html" },
  "sync": { "maxInFlightPerServer": 6, "maxInFlightPerAccount": 2 },
  "defaultIdentity": null
}
```

`windowX` and `windowY` are null when the position is unset. `chrome` is `system` or `hidden`. `logLevel` is the index `log_level`: `error`, `warn`, `info`, `debug`, or `trace`. From H-4 it is the Log view's default level filter only; every level is captured.

Errors: `bad_args`, `not_ready`, `internal`.

### prefs.set

State: real (G-2)

Writes the same fields. Keys that are absent stay as stored. `{}` is `bad_args`. An unknown key is `bad_args`. Profile fields are written once. `logLevel` is written on the index and applied to the running process as the view default; it does not change what is captured. A request that only sets `logLevel` does not write the profile.

Args: any subset of the `prefs.get` result. Booleans are JSON booleans. Width, height, and coordinates are integers. `windowX` or `windowY` set to null clears that coordinate. Strings must be non-empty and fit the profile field (`timezone` 63 bytes, `weekStart` 15, `timeFormat` 7, `theme` 15, `density` 15, `chrome` 15). Width and height are 200 to 10000. A set coordinate is -32000 to 32000. `chrome` is `system` or `hidden`. `logLevel` is `error`, `warn`, `info`, or `debug`.

`cache` is an object with `bodiesMb`, `blobsMb`, `listRows`, `inlineMb`, or any subset of those. `bodiesMb`, `blobsMb`, and `inlineMb` are integers from 1 to 1048576. `inlineMb` defaults to 2 and is the largest plain-text file `message.get` includes. `listRows` is an integer from 1 to 10000. An empty `cache` object, or any other cache key, is `bad_args`. Absent cache keys stay as stored.

`mail` is an object with `cssExtra`, `messageTheme`, `remoteImageMb`, `remoteImageCount`, `remoteImagesMb`, `remoteImageSec`, `remoteImagesSec`, `readingWpm`, `markReadMs`, `composeFormat`, or any subset of those. `composeFormat` is `html` or `plain`. `cssExtra` is an array of property names. A name matches `^[a-z][a-z0-9-]{0,39}$`. `position`, `behavior`, and a leading `-` are rejected. At most 32 names. Duplicates are allowed. An empty array clears the extras. `messageTheme` is `light` or `dark`. `remoteImageMb` is an integer from 1 to 20. `remoteImageCount` is an integer from 1 to 1000. `remoteImagesMb` is an integer from 1 to 100. `remoteImageSec` is an integer from 1 to 16. `remoteImagesSec` is an integer from 1 to 40. `readingWpm` is an integer from 50 to 1000. `markReadMs` is an integer from 0 to 60000. Absent mail keys stay as stored. An empty `mail` object, a non-string, an unknown mail key, a `messageTheme` outside that pair, a `composeFormat` outside `html` and `plain`, a Load cap, `readingWpm`, or `markReadMs` that is not an integer or is outside its range, or a name outside that rule is `bad_args`. The built-in CSS list does not change. `prefs.get` returns `messageTheme` as the stored string, or null when it is unset. `prefs.get` returns the five Load caps, `readingWpm`, and `markReadMs` as stored integers.

`sync` is an object with `maxInFlightPerServer`, `maxInFlightPerAccount`, or both. Each is an integer from 1 to 32. The account cap is stored no higher than the server cap. An empty `sync` object, or any other sync key, is `bad_args`. Absent sync keys stay as stored. The running caps change with the write.

`defaultIdentity` is `{accountId, raId, id}` or null. Null clears the key. A missing identity is `not_found`. Adding the field does not bump `PAVILLION_API_VERSION`.

Result: the `prefs.get` object after the write.

Errors: `bad_args`, `not_ready`, `internal`.

### prefs.ui.get

State: real (G-2)

Args: `{}`.

Result: the stored `preferences.ui` object. A missing object is `{}`. The core does not add or clamp keys.

Errors: `bad_args`, `not_ready`, `internal`.

### prefs.ui.set

State: real (G-2)

Replaces `preferences.ui` with the argument object. This is not a merge. The object is at most 64 KB of compact JSON and must not contain `password`, `token`, `secret`, or `refresh_token`. When `iconLibraries` is present, each entry is an https script on `kit.fontawesome.com` or `code.iconify.design`, or an https stylesheet on `fonts.googleapis.com` or `cdn.jsdelivr.net`. Optional `group` and `style` are stored and unread by the core. An `@` in the query or fragment is not credentials (the Material preset uses font axes). Userinfo (`user:pass@host`) is refused. An off-list host is `bad_args` and the message says that host is not shipped. A blob without `iconLibraries` is unchanged. Adding these hosts or the optional fields does not bump `PAVILLION_API_VERSION`.

Args: the new object.

Result: the stored object.

Errors: `bad_args`, `forbidden`, `too_large`, `not_ready`, `internal`.

### reminder.snooze

State: planned (T-5)

Snoozes a reminder by 5, 10, or 30 minutes.

### retention.get

State: planned (N-9)

Returns the per-mailbox retention rules.

### retention.set

State: planned (N-9)

Stores one mailbox's retention rule.

### rule.compile_preview

State: planned (R-3)

Compiles one rule to Lua source without saving it.

### rule.delete

State: planned (R-3)

Deletes one rule.

### rule.export_sieve

State: planned (R-5)

Exports simple rules as Sieve for Stalwart.

### rule.list

State: planned (R-3)

Lists the profile's rules in order.

### rule.order

State: planned (R-3)

Sets the rule order.

### rule.run

State: planned (R-4)

`{mailboxId, dryRun}`. Runs the enabled rules on one mailbox.

### rule.save

State: planned (R-3)

Creates or updates one rule.

### script.list

State: planned (R-2)

Lists scripts in the profile manifest.

### script.run

State: planned (R-2)

Runs one script. The script thread returns intents; it does not write the store.

### script.save

State: planned (R-2)

Saves one script. `minApi` is optional.

### search.run

State: real (Q-2)

Args: `{query, scope?, server, limit?, caseSensitive?, includeArchive?, includeJunk?}`. `query` is required, non-empty, and at most 2000 bytes. `server` is required. `false` searches the local index. `true` runs that local search, then `Email/query` on each JMAP remote account in scope, fetches headers for ids that are not local, and merges those rows. IMAP accounts are skipped until M-8. `limit` is an integer from 1 to 1000. Omitted, it is 100. `scope` is `{accountIds?, mailboxId?}`. Omitted or `{}` searches every account. `accountIds` is profile account ids, at most 64, and an empty array is `bad_args`. An id that is not in `account_state` or `remote_account` is `not_found`. `mailboxId` is `mbx:<ra_id>:<mailbox id>`. A missing mailbox is `not_found`.
`caseSensitive`, `includeArchive`, and `includeJunk` are optional booleans. Omitted means case off, archive on, and junk and trash on. A non-boolean is `bad_args`.
Case sensitive keeps a row only when each positive term appears with that case in the field it names. Include archive off drops a message in a mailbox whose role is `archive`. Include junk off drops `junk` and `trash` the same way.

The query syntax is `from:`, `to:`, `cc:`, `subject:`, `has:attachment`, `is:unread`, `is:read`, `is:flagged`, `is:answered`, `before:YYYY-MM-DD`, `after:YYYY-MM-DD`, `in:<mailbox name or role>`, `account:<number|name>`, `"exact phrase"`, bare words, `-word`, and `OR`. An unknown `key:` is text. Dates are local days in the profile timezone. `before:` is strictly before local midnight. `after:` is at or after it. `account:` is not an error when nothing matches. An `in:` that matches nothing is an empty result.

Result: the same shape as `message.list`: `{accountId, total, messages:[{id, raId, from, to, subject, preview, receivedAt, seen, flagged, answered, forwarded, hasAttachment, accountId, marks}]}`. A bare word that is `heart`, `star`, `bookmark`, `tag`, `clock`, or `briefcase` also matches a message that carries that mark. `accountId` is the one profile account the search is pinned to, or null. Each row's `accountId` is that message's profile account. `raId` is that message's remote account id. `total` is the full match count. A row whose keywords contain `$deleted` is omitted from the page and from `total`. `messages` is the first page, ranked by bm25, then `received_at` descending, then `email.rowid` descending, and also cut so the reply stays under 2 MB. Message ids are the stored email ids. The page asks `message.get` for `msg:<raId>:<id>`. When `server` is true, the reply also has `serverPending` (false when the call returns) and each row has `serverOnly` (true when that header was fetched for this search). The activity kind is `search.server`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`, `too_large`, `network`.

### signature.list

State: real (O-4)

No args, or `{}`. Result: `{signatures:[{id, name, group, html, text, updatedMs, parts}], defaults:[{accountId, raId, identityId, signatureId}]}`. `html` is compose-mode sanitized. `group` is free text and may be empty (Andrew, 2026-12-26). A part is `{cid, hash, name, mime, size, inline}`. A missing list is empty. Every identity on one account shares that account's default (Andrew, 2026-12-26).

### signature.set

State: real (O-4)

`{id?, name, group?, html, text?, identityId?, accountId?, raId?, signatureId?, parts?, attachPath?, attachInline?}`. Creates or updates a named signature. `group` is free text and may be empty. A missing `group` on an update keeps the stored Group. `attachPath` is an absolute path; the file is copied into the profile SHA-256 store and appended as a part. `attachInline` true makes that part a cid part. A defaults-only call `{accountId, raId, signatureId}` with no `name` sets that account's default on every identity of `raId`, or clears it when `signatureId` is null. `{accountId, raId, identityId, signatureId}` still sets one identity. Result: the signature row, or `{ok:true}` for a default-only write.

### signature.delete

State: real (O-4)

`{id}`. Deletes one named signature and clears any identity default that named it.

### smartfolder.create

State: real (N-6a)

Creates a custom smart folder. Args: `{name, parentId?, query?}`. `name` is a non-empty string under 128 bytes. `parentId`, when present, is an existing smart folder id. `query`, when present, is a non-empty Mail search string under 2000 bytes and makes a search smart folder. Returns `{id}`. The id is `sf:u` plus a number. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### smartfolder.delete

State: real (N-6a)

Deletes a smart folder and its nested smart folders. Args: `{id}`. Starters may be deleted. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### smartfolder.get

State: real (N-6a)

One smart folder. Args: `{id}`. Result: `{id, parentId, name, badge, matchRole, matchName, starter, members, icon, query}`. `members` is the mailbox node ids currently in that folder, not counting nested smart folders. `parentId`, `matchRole`, `matchName`, `icon`, and `query` are null when unset. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### smartfolder.list

State: real (N-6a)

Args: `{}`. Result: `{nodes:[{id, parentId, kind, label, role, order, unread, total, sizeBytes, hasChildren, members, badge, starter, icon, query}]}`. `kind` is `smart`. Counts are live from the store. Unread is not seen, not draft, and not `$deleted`. Total skips `$deleted`. Size sums `email.size` for the distinct messages. A parent includes every descendant. A message in two member mailboxes counts once. A search folder counts the local hits of its query. `members` is the mailbox node ids in that folder alone, the same ids `smartfolder.get` returns, and not the members of a nested smart folder (Andrew, 2026-12-29). `hasChildren` is true when a nested smart folder or one of those member mailboxes is present. `badge` is `unread`, `total`, or `size`. `icon` and `query` are null when unset. Adding `members` does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_ready`, `internal`.

### smartfolder.rename

State: real (N-6a)

Renames a smart folder. Args: `{id, name}`. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### smartfolder.set

State: real (N-6a)

Updates a smart folder. Args: `{id, name?, badge?, members?, icon?, query?}`. `badge` is `unread`, `total`, or `size`. `members`, when present, is the complete list of mailbox node ids that should be on for that folder alone. The core stores include and exclude rows against the live match. `icon` is an Icon Wizard snippet, or null to clear it. A starter ignores `icon`. `query` is a Mail search string, or null to clear it. Returns `{}`. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### sync.now

State: real (M-3)

`{accountId?}`. `accountId`, when present, is a non-empty string. Starts a Session sync for every enabled JMAP account, or for `accountId` when that account is enabled. An unknown or disabled id does nothing. An empty profile records no activity. Accounts present at boot wait for this command before the first Session. The page sends it with no account id five seconds after the splash has finished fading out. An account added later, or a secret change, still starts on its own. Omitting `accountId` starts every enabled account, including one still waiting from boot. A poll does not start an account that has never connected. The call returns when the request is accepted. It does not wait while a page is being stored.

Result: `{}`.

Errors: `bad_args`, `internal`.

### system.status

State: real (G-2)

Args: `{}`.

Result: `{profileName, profileId, state, error, debug, selftest}`. `state` is `ready` or `error`. `error` is empty when the profile loaded. A profile that failed to load is still `ok: true`; `state` carries the failure. `not_ready` means the core thread is not running. `debug` and `selftest` are booleans. The shell sets `PAVILLION_DEBUG=1` for a debug build and `PAVILLION_SELFTEST=1` when `--selftest` is passed. `pavillion_start` reads each variable once. The value is true only when the variable is `1`.

Errors: `bad_args`, `not_ready`, `internal`.

### system.version

State: real (not a phase, 2026-12-22)

Args: `{}`.

Result: `{apiVersion, version, releaseDate, os, arch}`. `apiVersion` is `PAVILLION_API_VERSION`. `version` is `0.phase.build`. `releaseDate` is the date in `src-tauri/build.rs`. `os` is the platform name. `arch` is the machine architecture. The core reads the shown version and the release date at compile time.

Errors: `bad_args`, `not_ready`, `internal`.

### thread.get

State: real (N-6c)

Returns one thread, oldest message first.

Args: `{id, mailboxId?}`. `id` is `msg:<raId>:<emailId>`. Optional `mailboxId` is the current mailbox tree node id, or a smart folder id (`sf:…`). A missing id, a non-string id, or an unknown extra key is `bad_args`. An id that is not a stored message is `not_found`.

Result: `{threadId, messages}`. `messages` uses the `message.list` row shape, oldest `receivedAt` first, then `email.rowid`. A row whose keywords contain `$deleted` is omitted. A member that lives only in Trash or Junk is omitted unless `mailboxId` names a Trash or Junk mailbox, or `sf:trash` or `sf:junk`. When a member named by the stored thread is missing locally, the command asks the server for `Thread/get` and `Email/get`, stores the headers, downloads and stores those bodies, then returns the conversation. If the server cannot be reached, the reply is the stored members. Adding this command does not bump `PAVILLION_API_VERSION`.

Errors: `bad_args`, `not_found`, `not_ready`, `network`, `internal`.

### undo.run

State: real (M-6)

`{opId}`. Reverts that mail op. When the op is still `pending`, it reverts the local change and drops the op. When the op is already `done`, it applies the inverse locally and enqueues that inverse. A permanent delete or a mailbox delete that has already flushed is `conflict`. An op that is `sending` is `conflict`. There is no 5 s hold (Andrew, 2026-12-23).

Errors: `bad_args`, `not_found`, `conflict`, `not_ready`, `internal`.

### themes.ensure

State: real (D-6)

Args: `{files}`. `files` is an array of `{name, text}`. `name` is one path component, ends with `.theme`, does not start with `.`, and is at most 200 characters. `text` is at most 256 KB.

Result: `{wrote}`. `wrote` lists the names that were created. A name that is already on disk is left unchanged, including when the text differs. The files are written into the themes folder from the index, or into the working directory when `themes_folder` is absent. A missing folder writes nothing and returns `wrote: []`. It does not create the folder and it does not fail startup.

Errors: `bad_args`, `not_ready`, `internal`.

### themes.folder.set

State: real (D-6)

Args: `{folder}`. `folder` is a string. Empty clears `themes_folder` on the index, and themes are read from the working directory. Any other value must be an existing directory. A relative path is resolved from the working directory. The index stores the string that was sent.

Result: `{folder}`. `folder` is the absolute directory that `themes.list` will read.

Errors: `bad_args`, `not_ready`, `internal`.

### themes.list

State: real (D-6)

Args: `{}`.

Result: `{folder, chosen, fallback, themes, missing?}`. `folder` is the absolute directory being read. `chosen` is the stored `themes_folder` string, or `""` when the index has none. `fallback` is the working directory, which is the directory read when `chosen` is empty. `themes` is `[{name, text}]`, sorted by name, one level only, and only names that end with `.theme`. A file over 256 KB, a file that cannot be read, or a file that is not text is skipped. At most 128 files are returned. `missing` is true when that directory cannot be read. `themes` is then empty. Startup still succeeds. `chosen` and `fallback` are still present when `missing` is true.

Errors: `bad_args`, `not_ready`, `internal`.

### undo.drop

State: real (2026-12-21)

Deletes undo payload files by id. A missing file is left out of `dropped`. The directory is `undo/` beside the profile sqlite file.

Args: `{ids}`. `ids` is an array of 1 to 30 ids. Each id matches `[A-Za-z0-9_-]{1,64}`.

Result: `{dropped}`. `dropped` is how many files were removed.

Errors: `bad_args`, `not_ready`, `internal`.

### undo.get

State: real (2026-12-21)

Returns one undo payload. The raw bytes are at most 1 MB, then base64.

Args: `{id}`. `id` matches `[A-Za-z0-9_-]{1,64}`.

Result: `{base64}`.

Errors: `bad_args`, `not_found`, `not_ready`, `too_large`, `internal`.

### mark.list

State: real (2026-12-21)

Returns the Help page marks. Mail, mailbox, and account marks travel on their own list commands.

Args: `{}`.

Result: `{help:[{id, marks}]}`. `id` is the Help page id. `marks` is the names that are on.

Errors: `bad_args`, `not_ready`, `internal`.

### mark.set

State: real (2026-12-21)

Turns one mark on or off. The write stays local. M-6 does not push a mail mark (Andrew, 2026-12-23).

Args: `{kind, id, mark, on}`. `kind` is `message`, `mailbox`, `account`, `help`, `activity`, `log`, `watchdog`, `contact`, `addressbook`, or `contactsmart`. `mark` is `heart`, `star`, `bookmark`, `tag`, `clock`, or `briefcase`. `on` is a boolean. For `message`, `id` is the stored email id and `raId` is required. For `mailbox`, `id` is the tree node id `mbx:<ra_id>:<mailboxId>`. For `account`, `id` is the profile account id. For `help`, `id` is the page id. For `activity`, `id` is `act-<n>`. For `log`, `id` is the decimal `seq`. For `watchdog`, `id` is the decimal row `id`. For `contact`, `id` is `<raId>/<contactId>`. For `addressbook`, `id` is `<raId>/<bookId>`. For `contactsmart`, `id` is the collection id. Log and watchdog writes go through the log thread. Contact, address book, and collection marks stay local. Adding those kinds does not bump `PAVILLION_API_VERSION`.

Result: `{kind, id, marks}`.

Errors: `bad_args`, `not_found`, `not_ready`, `internal`.

### undo.put

State: real (2026-12-21)

Stores one undo payload. After base64 decoding, the raw bytes are at most 1 MB. The file is `0600` in `undo/` beside the profile sqlite file. The directory is `0700`. A new id is refused when that directory already holds 30 files. The same id overwrites its file. The core does not read the bytes.

Args: `{id, base64}`. `id` matches `[A-Za-z0-9_-]{1,64}`.

Result: `{id}`.

Errors: `bad_args`, `not_ready`, `too_large`, `internal`.

### window.initial

State: real (G-8)

Args: `{monitors?}`. `monitors` is an array of `{x, y, w, h}` in logical pixels, at most 16. Omit it when the host has none.

Result: `{x, y, w, h, maximized}`. `x` and `y` are null when the profile has no saved position. A new profile is `w` 1200, `h` 800, and `maximized` false. When `monitors` is present the reply is clamped onto the monitor that holds the window center. This command does not write the profile.

Errors: `bad_args`, `not_ready`, `internal`.

### watchdog.beat

State: real (H-5)

Fast path. `pavillion_call` answers this before the core queue ([H-LOGGING.md](H-LOGGING.md) Lock). The page sends it once a second after mount.

Args: `{op?}`. `op` is a string of at most 64 bytes, the last JavaScript operation name. Omitted or empty clears nothing; the previous name stays until a later beat names another. From 2026-12-23 a table reload names `table <id> <rows>` before `replaceData`, then `idle` when that call settles. Opening a letter names `message open`. A mail zoom names `zoom mailDetail` and the other mail zoom keys. A Shell zoom names `zoom shell`.

Result: `{}`.

Errors: `bad_args`.

### watchdog.list

State: real (H-5)

Reads stall rows from `log.db` through the log thread. Newest first.

Args: `{limit?}`. `limit` is an integer from 1 to 1000, default 200.

Result: `{rows:[{id, session, started, ended, durationMs, side, name, jsOp, jsAgeMs, hostAgeMs, webkitResponsive, coreRssKb, childrenRssKb, childCount, marks}]}`. `ended` and `durationMs` are null while the stall is open. `webkitResponsive` is `-1`, `0`, or `1`. Times are UTC milliseconds. `marks` is the six names that are on (I-3).

Errors: `bad_args`, `not_ready`, `internal`.

### watchdog.status

State: real (H-5)

Current heartbeat ages. Does not read `log.db`.

Args: `{}`.

Result: `{jsAgeMs, hostAgeMs, jsArmed, hostArmed, uiVisible, webkitResponsive, threads:[{name, ageMs}]}`. Ages are monotonic milliseconds, or null when that side is not armed.

Errors: `bad_args`.

### window.report

State: real (G-8)

Args: `{x?, y?, w, h, maximized, monitors?}`. `w` and `h` are required integers. `maximized` is a boolean. `x` and `y` are optional integers. `monitors` matches `window.initial`.

Result: `{}`. The core clamps the rectangle onto the reported monitors, or onto the absolute ranges when none are sent. It writes `windowMaximized`, `windowWidth`, `windowHeight`, `windowX`, and `windowY` 500 ms after the last report. `maximized` true keeps the rectangle already remembered and sets only the flag. Quitting inside that 500 ms still writes. `chrome` is left as stored.

Errors: `bad_args`, `not_ready`, `internal`.

## Events

Events are not commands. Payloads are JSON objects. No event is emitted yet; G-2 only delivers what a caller posts.

### activity.changed

Kind: event
State: real (I-1)

`{activity}`. The activity object from `activity.list`. Posted on begin, on end, on dismiss, and on progress when at least 250 ms have passed since the last event for that same activity. Begin, end, and dismiss are not throttled.

### cache.change

Kind: event
State: real (L-2)

`{accountId, store, done, total, bytes, scanned, scanTotal}`. Posted while Check sizes walks one account. `store` is `mail` or `files`. `done` and `total` are that store. `bytes` is the running sum. `scanned` and `scanTotal` are the whole check. Posted at most every 250 ms, and once without that wait when a store finishes.

### accounts.changed

Kind: event
State: real (K-2)

`{accounts:[account]}`. Posted after any account mutation (add, update, remove, set_secret). Each account object omits the secret.

### app.mailto

Kind: event
State: planned (O-6)

`{url}`. A second instance forwarded a `mailto:` URL.

### calendar.changed

Kind: event
State: planned (T-1)

Calendars or events changed.

### calendar.reminder

Kind: event
State: planned (T-5)

`{eventId, occurrenceStart, title, location?}`.

### contacts.changed

Kind: event
State: real (S-1)

`{accountId}`. Address books or contacts changed for that account.

### core.state

Kind: event
State: planned (not sequenced)

The core published a new readiness state. No phase emits this yet.

### files.changed

Kind: event
State: planned (U-1)

A file listing changed.

### link.clicked

Kind: event
State: real (F-4)

`{paneId, n}`. Emitted by `pav-link://<paneId>/<n>`. `paneId` is 1 to 64 characters from `A-Za-z0-9_-`. `n` is an integer from 0 through 2^53−1. The scheme reply is 204 with an empty body. Any other URL is 404 and emits nothing.

### log.lines

Kind: event
State: real (H-4)

`{lines:[{seq, ts, level, subsystem, text}, ...]}`. At most one batch per 100 ms. There is no `log.line` event. Posted only while live delivery is on (`log.live`). The default is on.

### mail.mailboxes_changed

Kind: event
State: real (M-3)

`{accountId}`. Posted once when that account leaves `syncing`, after the body wave, if a page wrote or destroyed mailbox rows. A sync that only advances state does not emit it. `sync.state` still posts during the sync. The page holds the tree refresh until every account in that update is idle, then 200 ms.

### mail.messages_changed

Kind: event
State: real (M-4)

`{accountId, created, updated, destroyed}`. `created`, `updated`, and `destroyed` are arrays of server email ids. Posted once when that account leaves `syncing`, after the body wave, if a page stored or destroyed rows. The arrays are the ids from those pages. A quiet poll does not emit it. A flag change made in the app still emits it at once. `destroyed` is empty on the initial sync. The page holds the list refresh until every account in that update is idle, then 200 ms.

### mail.new_mail

Kind: event
State: planned (N-8)

`{accountId, mailboxId, summaries}`. Inbox-role mail (and mailboxes marked notify) after rules have filed it.

### outbox.update

Kind: event
State: planned (O-5)

`{outboxId, state:"queued"|"sending"|"sent"|"failed", error?}`.

### queue.conflict

Kind: event
State: real (M-6)


`{opId, kind, detail}`. Posted when a flush cannot store the server result, or the server rejects the op. `notFound` on an email drops quietly and does not emit this event.

### rule.disabled

Kind: event
State: planned (R-3)

`{ruleId, reason}`. The rule failed three times in an hour.

### sync.state

Kind: event
State: real (M-3)

`{accountId, state, detail}`. `state` is `idle`, `syncing`, `offline`, `locked`, `error:auth`, `error:server`, or `disabled`. `detail` is a short string and is empty when idle.

### watchdog.change

Kind: event
State: real (H-5)

`{id, side, name, state}`. `state` is `open` or `closed`. Posted when a stall row opens or closes.
