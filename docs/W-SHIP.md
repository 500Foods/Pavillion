# W — SHIP

**Status:** W-1 complete (2026-10-16). W-2 complete (2026-10-19). W-3 is in progress (release workflow, 2026-10-27). W-4 is not started. The index names the next phase.
**Resume:** The index ([PAVILLION_PLAN.md](../PAVILLION_PLAN.md)) names the one phase that may be worked. If that id is not in this file, do not start here.

Continuous integration, the test fixtures every network phase depends on, the testing rules, and packaging. W-1 and W-2 come early. W-3 and W-4 come right after daily-driver mail (milestone 3), before calendars and files, so the Betterbird replacement is installable on its own.

## Phases

One phase is one session. Do not start the next one in the same conversation.

| Phase | What | Kind | Status |
| --- | --- | --- | --- |
| W-1 | CI on GitHub Actions: `make test` and `make build` on Fedora | Medium | Complete |
| W-2 | JMAP fixtures: a recorded fixture server and a disposable Stalwart container with seeded accounts | Hard | Complete |
| W-3 | Fedora rpm, the dnf repository, desktop file, autostart, release workflow | Medium | In progress |
| W-4 | Arch `PKGBUILD` (Omarchy) | Easy | Not started |

Kind: **Easy** is one file and a check. **Medium** crosses one boundary. **Hard** is a new process the tests depend on.

## How a session works

1. Read Resume in [PAVILLION_PLAN.md](../PAVILLION_PLAN.md), the Status column above, and the previous phase's Status, Accomplished, Lessons learned, and Handoff.
2. Re-read only this phase: Goal, Entry gate, Work items, Done means, Exit gate. Open the lock section this phase cites.
3. Ask the qualifying questions. Wait for approval before editing source.
4. Do this phase only. Check a work item `[x]` only after its check has passed. Defer with `[~]`, one line, and the phase it moves to.
5. Before marking complete, write Status, Accomplished, Lessons learned, and Handoff, update the Status column here and in the index, and append the Working log. Before that, update `ui/src/help/pages.js` for what this phase changed: augment, replace, fix, or extend the user page, or add a Developer section when the user page has nothing new. Then stop.
6. A sitting that ends early sets Status to **in progress**, names the last finished work item, and leaves the rest unchecked.

Leave Accomplished, Lessons learned, and Handoff off a phase that has not started.

## Lock

### Tests (was old plan §13)

- C unit tests use Unity, vendored under `tests/unity/framework` without Hydrogen's mock set. `make test` runs Unity, `cargo test` (from F-1), and Vitest (from G-3). It must pass at the end of every phase.
- Pavillion C compiles with `-Wall -Wextra -Wpedantic -Werror` (Andrew, 2026-12-24). That is the core library and the Unity sources. A warning fails the compile. Lexbor keeps its own flags.
- Unity is one executable per `*_test.c` file under `tests/unity/src`. Shared helpers live in `tests/unity/src/harness.c`. `make test` builds those executables, starts one fixture server, and runs up to `nproc` of them at once (Andrew, 2026-12-24). Each worker sets `PAV_FIXTURE_URL` to the fixture origin plus `/w/<id>` and uses a private `build/fixture-run/<id>`. The fixture strips that prefix, seeds that directory on first use, and writes Session URLs with the same prefix. A request with no prefix still uses `build/fixture-run`. A passing executable is cached in `build/unity-cache.txt` until that binary, `tests/support`, or `tests/corpus` is newer than the cache. A failed executable is not cached. `PAV_UNITY_JOBS` overrides the worker count. `./build/unity/<name>_test` runs one file.
- Unit coverage named across the docs: MIME parse and build round-trip, the sanitizer policy, the query parser, RRULE expansion including DST in America/Vancouver, identity selection, queue coalescing, retention selection, rule compilation, vCard mapping.
- **Fixture server** (`tests/support/jmapfix.sh`, Bash with socat for TLS, the openssl command for the test CA, and jq for JSON, started and stopped by `make test`): serves recorded JMAP responses from `tests/support/fixtures/*.json` keyed by method and arguments (recorded from the W-2 container by `tests/support/record.sh`, curl and jq, secrets scrubbed; M-3c), and scripted cases: Session, Mailbox/Email/Thread get, changes, query, set, `cannotCalculateChanges`, `stateMismatch`, 401, 429 with `Retry-After`, 503, a slow response, an EventSource stream with drops, a held stream, a StateChange on demand, a refused stream, an upload, a download, and a proxy toggle that cuts the network. The `/jmap/api` filter is `tests/support/jmap-api.jq`, loaded with `jq -f`. Windows cannot take that program on the command line. TLS with a test CA generated into `build/test-ca/` and passed as the account `ca_file`. Pavillion itself never ships an HTTP server.
- **Stalwart container** (`tests/stalwart/`): `docker compose` running Stalwart **v0.16.26**. That's the latest release on GitHub `stalwartlabs/stalwart`, published 2026-10-11 10:33 PT and checked 2026-10-16. The tag is pinned in `tests/stalwart/VERSION` and is the image tag. Bump it on purpose, never with `latest`. Andrew's production is believed to be 0.16.x, so W-2 records the production version and flags a gap of more than one patch line, two domains (`test-a.local`, `test-b.local`) and five accounts (`andrew@` and `alice@test-a.local`; `bob@`, `carol@`, and `dave@test-b.local`) provisioned through the admin API, seeded mailboxes and a message corpus (`tests/corpus/` including the hostile set), contacts, calendars, and files if supported. Configuration: `tests/stalwart/config.json` names only the RocksDB datastore at `/var/lib/stalwart/` (Stalwart v0.16 ignores TOML); `build/stalwart-data` is mounted there, created by make, and the container runs as the invoking user (`PAV_UID`/`PAV_GID`). The environment sets `STALWART_RECOVERY_ADMIN=admin:$PAV_STALWART_ADMIN_PW` (fallback: a fixed test-only value in the Makefile) and `STALWART_PUBLIC_URL=https://localhost:1443`, so Session URLs carry port 1443. `seed.sh` (curl and jq) idempotently creates over JMAP (`urn:stalwart:jmap`) the certificate, both domains, `SystemSettings` (hostname `mail.test-a.local`, default domain and certificate), restarts the container only when the certificate or settings changed, creates missing accounts, and checks the Session with `--cacert`. All five accounts use the test password `pavtest-pw`; Stalwart rejects passwords under 8 characters. `make it-up` creates the CA and data dir, starts the container, waits for `/healthz/live`, and seeds; `make it-seed` reruns the seed alone; `make it-down` stops it; `make it-reset` also wipes `build/stalwart-data`. TLS: `make it-up` first runs `tests/support/testca.sh build/stalwart-tls`, the same generator `jmapfix.sh` uses, which writes one self-signed `test-ca.crt` and `test-ca.key` (SAN `localhost`, `127.0.0.1`, `test-a.local`, `test-b.local`) and regenerates them when missing or expiring within a day. `compose.yaml` mounts `build/stalwart-tls` read-only at `/etc/stalwart/tls`, which the seeded certificate names. No key is in git. `seed.sh` verifies with `--cacert build/stalwart-tls/test-ca.crt`, and an account added against the container sets `caFile` to that path. `build/` is gitignored. Integration tests run with `PAVILLION_IT=1 make test-it` and only against this container or Andrew's dedicated test mailbox.
- Integration tests create and delete their own mailbox `pavillion-it-*` and never touch other folders.
- Corpus `tests/corpus/`: plain, multipart/alternative, HTML newsletters, cid-image signatures (the pattern from Andrew's bot reports), huge attachments, malformed MIME, non-UTF-8 charsets, and the hostile HTML set. Assertion: nothing executes and no network request is made.
- The sanitizer fuzz target is manual. It is not part of `make test` or CI. `make fuzz-sanitize` builds `build/sanitize_fuzz` with clang `-fsanitize=fuzzer,address` from `tests/fuzz/sanitize_fuzz.c`, `core/src/sanitize.c`, `core/src/css_filter.c`, and `liblexbor_static.a`. A 10-minute run is `build/sanitize_fuzz -max_total_time=600`. N-2 logs that run in Accomplished.
- Frontend: Vitest for modules without a window; Playwright is optional, against a mock-transport web build (the G-4 harness), for keyboard flows, compose, and the iframe isolation check.
- Performance budgets: cold start under 1.5 s with 20 accounts cached; list scroll 60 fps at 100k messages; local search under 100 ms on 200k messages. Each has a named test or a recorded manual measurement in the phase that owns it.

### CI

- `.github/workflows/ci.yml` (beside the existing `main.yml` line-count workflow, which stays): job `fedora` in a `fedora:latest` container runs `dnf install` of the A-INIT package list, `make test`, and `make build`, and uploads `dist/pavillion` as an artifact. The list includes `glibc-gconv-extra`: `fedora:latest` does not ship the CJK iconv modules, and without them `test_mime_shift_jis` decodes every byte as U+FFFD. Job `macos-core` (added by G-1) builds the core and runs Unity on the fake platform. Job `windows-core` (added 2026-10-19) does the same on `windows-latest` under MSYS2 UCRT64 (gcc, make, cmake with `MSYS Makefiles`): `make test` with `LDFLAGS=-lws2_32` after creating `<drive>:\tmp` for the Unity temp paths, no window. The stronghold `cargo test` on that job uses Rust 1.99.1 (`RUSTUP_TOOLCHAIN`). Rust 1.100, which the Windows image picked up on 2026-11-17, aborts those release tests at startup (`0xc0000005`) with both the image's MSVC rustc and the UCRT64 rustc. The C build stays on UCRT64 gcc. Both jobs are required (2026-10-20): no `continue-on-error`; a break is fixed in the same round. MinGW is the Windows toolchain (G-Q4, resolved 2026-10-19, G Lock). `macos-core` adds `-lcurl` to its `LDFLAGS`. Both catch core portability breaks cheaply. Each of `fedora`, `macos-core`, and `windows-core` sets `timeout-minutes: 15` (Andrew, 2026-12-11). GitHub cancels that job at the mark, so a hung `make test` fails the run instead of sitting until the six-hour default.
- The CSP-only failure that started F shows up only in `make build`, so CI always runs `make build`, not just `make test`.
- Integration tests are not in CI until the Stalwart container runs on the runner reliably; then a nightly job runs `test-it`.

### Packaging (was old plan §12)

- One executable, `pavillion`. `make build` builds the release binary and copies it to `dist/pavillion`. Cargo writes `src-tauri/target/release/pavillion` on the way. `build/` is the C library and tests. `ui/dist/` is the page Tauri embeds. `make clean` removes `build/` and `dist/`. V-1 does not split that name. See the V Lock.
- WebKit bytes are never inside the ELF or the rpm. No static link, and no vendored WebKit outside the AppImage. `bundle.active` is false, so `make build` produces no AppImage, deb, or rpm. The rpm is hand-written (`packaging/rpm/pavillion.spec`) around `dist/pavillion` and `Requires` the system packages. The AppImage comes after rpm and msi and before dmg (Andrew, 2026-10-27); a `.deb` (system WebKit, `Depends` on `libwebkit2gtk-4.1-0`) comes after dmg. The AppImage is the one Linux artifact that carries WebKit, and it bundles everything (Andrew, 2026-10-27): WebKitGTK and its helper processes, JavaScriptCore, GTK, libsoup, GMime, curl, and the rest, so it runs with nothing installed. It is a convenience download, never the dnf path. `packaging/linux/appimage.sh` (`make appimage`) runs Tauri's bundler with `--bundles appimage` and `bundle.active` on for that run only, like the msi; the bundler uses linuxdeploy and its GTK plugin. GStreamer is left out (`bundleMediaFramework` false). The bundled binary is stripped but not UPX-packed, because linuxdeploy patches it. Expect roughly 110 MiB. `pavillion` has a dynamic `NEEDED` entry for system `libwebkit2gtk-4.1` (and the GTK, JavaScriptCore, and libsoup libraries Tauri needs with it). A command-line start maps those libraries. The rpm depends on `webkit2gtk4.1`, so the process maps the system copy. The bytes stay in that system package. The binary contains neither Chromium nor a copy of WebKit.
- Release compile (Andrew, 2026-10-27): same size path as `make mini` — Cargo profile `mini` (`opt-level = "z"`, LTO, strip), `--no-default-features` so the embedded page is raw, `scripts/mini-assets.sh` shrinks the nav mark, then **UPX (`--best --lzma`) on `pavillion` / `pavillion.exe` only**. MinGW DLLs in the MSI are never UPX'd. On Linux, `scripts/upx-hatch.ld` leaves 64 bytes past the next page of the executable segment. UPX 5.2 traps in `memfd:upX` when that segment ends fewer than 11 bytes before a page, and `upx -t` still says OK. The splash embeds `icons/128x128@2x.png` (256 px), not `source.png`. `release.yml` copies the packed Linux binary to `dist/pavillion` for the rpm. `--version` / `upx -t` gate the pack. The size that matters for the window is still system WebKit on Linux (not in the package).
- `ui/dist` gzipped size is recorded in Accomplished when H-2 (CodeMirror), N-3 (Tabulator), and O-2 (SunEditor) land. Those three are accepted. A further UI library needs a Lock change first. The recorded size is not a reason to drop one of the three.
- Dynamic link only, for curl, SQLite, OpenSSL (via curl), Jansson, GMime, libical, libsecret, and libuuid. Lua 5.5 and lexbor are the exceptions: they are vendored (R-1, N-2) so the version is pinned and there is no system package to depend on. Do not static-link the system libraries to "make one file".
- `cargo tauri build` embeds `ui/dist`; the WebView loads it through Tauri's custom protocol. Dev uses the Vite URL. The UI is not a Hydrogen payload: Pavillion has no HTTP server for its own window.
- Updates are a dnf repository fed by the rpm. No in-app updater and no telemetry. The rpm depends on `webkit2gtk4.1`, `libsecret`, `gmime30`, `libical`, `jansson`, `libcurl`, `sqlite-libs`, `libuuid`, and a Secret Service provider (gnome-keyring or KeePassXC, as a weak dependency); `libayatana-appindicator-gtk3` only if the tray is enabled. Lua and lexbor are not dependencies; they are inside the core library.
- Desktop file: Plasma on Wayland takes the taskbar icon from `applications/<app id>.desktop`, then the icon theme name in that file's `Icon` key. The Wayland app id is the executable basename (`pavillion` for `/usr/bin/pavillion`, `pavillion-mini` for a direct `dist/pavillion-mini`). GTK is not passed `com.500nodes.pavillion`, because that string is not a valid GApplication id (the `500nodes` element starts with a digit). A window with no matching desktop file gets the generic Wayland icon from the theme. The PNG embedded in the ELF is the X11 `_NET_WM_ICON` only; Dolphin does not read it, and UPX hides the bytes. The rpm installs `pavillion.desktop` (`Icon=pavillion`, `StartupWMClass=pavillion`) plus a copy at `com.500nodes.pavillion.desktop` for the mailto registration, and the mark at `hicolor/128x128` and `hicolor/256x256` under both icon names. `make mini` runs `scripts/linux-window-icon.sh`, which installs the same mark for each `dist/pavillion*` basename and writes `~/.local/share/applications/<basename>.desktop`. Document `xdg-mime default com.500nodes.pavillion.desktop x-scheme-handler/mailto`.
- Autostart optional via `tauri-plugin-autostart` (XDG autostart), off by default, with a start-minimized option. Reminders and retention only run while the app runs, so Settings recommends autostart.
- Wayland: no X11-only APIs; test under GNOME (Fedora) and Hyprland (Omarchy). Document `WEBKIT_DISABLE_DMABUF_RENDERER=1` as a fallback for rendering glitches. That variable is not the exit workaround. The GUI sets `WEBKIT_DISABLE_COMPOSITING_MODE=1` when it is unset, before the webview exists, so WebKitGTK 2.52 does not abort its web process during EGL teardown (bug 303336). An inherited value wins. Tray optional (Wayland support varies).
- Fonts: Vanadium Sans is the primary UI font and Vanadium Mono the monospace. Whether they ship in the package or rely on a system install is open (W-Q2); the UI falls back to `system-ui` and `ui-monospace`.

### Releases (Andrew, 2026-10-27)

- The public version is `X.Y` (the phase stamp's first two parts). The first release is `0.69`. `Z` is the local build number. Andrew picks a commit he likes ("release 0.69.338 as 0.69") and it ships as `X.Y`. A new public release happens when `Y` warrants it.
- Trigger: `.github/workflows/release.yml`, `workflow_dispatch` with inputs `version` (X.Y), `ref` (SHA or branch), `build` (Z, for About), `notes`, and `draft` (default true, a dry run). A draft=true run never uploads onto an already-published `vX.Y`: it creates or updates only a draft release, and skips the upload (artifacts stay on the run) if `vX.Y` is public. `gh workflow run release.yml -f version=0.69 -f ref=<sha> -f build=338 -f draft=false`. The workflow seeds `PAVILLION_BUILD` on the runner; nobody bumps it locally for a release.
- Artifacts, in order: Fedora rpm and Windows msi first; then AppImage (everything bundled, built on ubuntu-22.04 in `release.yml`); then macOS dmg; then deb; then iPad, then maybe Android. Unsigned until signing lands (Authenticode, Apple notarization, rpm GPG key with the dnf repo).
- Tauri's bundler runs only for the msi (`--bundles msi`) and the AppImage (`--bundles appimage`), with `bundle.active` switched on for that build only. Linux keeps the hand rpm.
- Checksums are SHA-256 only: a `<file>.sha256` beside each asset on the GitHub Release and `sha256` in `web/releases.json`.
- `web/releases.json` (schema 1, newest first) is the brochure's only data source: `releases[]` of `{version, build, date, commit, commitUrl, releaseUrl, notes, assets[]}`, each asset `{platform, arch, filename, url, size, sha256}`, `platform` one of `linux-rpm`, `linux-deb`, `linux-appimage`, `windows-msi`, `macos-dmg`. `scripts/release-json.sh` writes it. A non-draft release commits it to `main` and calls `static.yml` to redeploy Pages.
- The brochure home table always shows the full artifact matrix for the latest release, one row per artifact (matched on `platform` + `arch`), with TBD (dimmed, no link) for unshipped rows, in this order: Linux rpm, Linux AppImage, Linux deb, macOS Apple Silicon, macOS Intel, Windows x64, Windows ARM64. `releases.html` shows only real assets for prior releases, same order.
- `main.yml` (cloc) also pushes to `main` with `GITHUB_TOKEN`. The release push does `pull --rebase` and retries three times; a local commit made while a release runs needs `git pull --rebase` before Andrew pushes.

## W-1: CI on GitHub Actions

**Kind:** Medium
**Status:** Complete (2026-10-16).

**Goal:** Every push runs `make test` and `make build` on Fedora.

**Entry gate:** F-1 complete.

**Work items:**

- [x] `.github/workflows/ci.yml` per the CI Lock; cache cargo and npm.
- [x] Add the A-INIT Fedora package list as `scripts/fedora-deps.txt` used by CI and by the README.
- [x] The artifact `pavillion-<sha>` is the `dist/pavillion` binary.

**Done means:** A push shows a green Fedora job.

**Exit gate:** A green run linked in Accomplished. A deliberately broken Unity test turns it red (then revert). Passed.

**Accomplished:** `.github/workflows/ci.yml` runs job `fedora` in `fedora:latest` on every push and pull request. It installs `scripts/fedora-deps.txt`, caches the cargo registry, `src-tauri/target`, and `~/.npm`, runs `make test` and `make build`, and uploads `dist/pavillion` as `pavillion-<full sha>`. The README Build section installs from that file. `main.yml` is unchanged.

Green: [run 38961249214](https://github.com/500Foods/Pavillion/actions/runs/38961249214) at `976e16954727ab0f40cb5168d0234b07421d1532`. Fedora 44. Unity 28 tests, 0 failures. Release build 4m 09s. Artifact `pavillion-976e16954727ab0f40cb5168d0234b07421d1532` (1,904,328 bytes).

Red: [run 38962441480](https://github.com/500Foods/Pavillion/actions/runs/38962441480) at `9c486b5`. `test_api_version_matches_header` failed at `tests/unity/src/core_test.c:1378` (`Expected TRUE Was FALSE`). The Test step failed and the Build step did not run.

Revert green: [run 38962706169](https://github.com/500Foods/Pavillion/actions/runs/38962706169) at `4c176869f4ada1cbc44fc6a1a2399c96ccb6020b`. Unity 28 tests, 0 failures. Release build 1m 56s with a cargo cache hit. Artifact `pavillion-4c176869f4ada1cbc44fc6a1a2399c96ccb6020b` (1,904,328 bytes).

**Lessons learned:** `fedora:latest` was Fedora 44, and its `rustc` compiled edition 2024, so Rust and Node stayed Fedora packages. `pkgconf` does not install the `pkg-config` command; `pkgconf-pkg-config` does. `dnf install wget` and `dnf install npm` resolve to `wget2-wget` and `nodejs-npm`. The cargo cache cut the release build from 4m 09s to 1m 56s. `git` is installed in the job before checkout and is not in the package list. `main.yml` commits `README.md` back to `main` on every push, so a following push has to rebase onto that "Apply automatic changes" commit. `make test` is still the Unity binary. The Tests lock's `cargo test` and Vitest are not in the Makefile yet.

**Handoff:** F-5 is next. The assertion in `test_api_version_matches_header` is `version >= 1` again. Do not add the macOS job here; G-1 does. Do not bump `PAVILLION_API_VERSION` for a new helper. A push to `main` also runs the line-count workflow, which will commit `README.md`.

## W-2: JMAP fixtures

**Kind:** Hard
**Status:** Complete (2026-10-19).

**Goal:** Every sync, compose, rules, and PIM phase can test against a fixture server and a disposable Docker Stalwart (v0.16.26) that serves JMAP, IMAP/SMTP, and CalDAV/CardDAV.

**Entry gate:** K-2 complete.

**Work items:**

- [x] `tests/support/jmapfix.sh` with the Lock's cases and the test CA; `make test` starts it on a free port and passes the URL and CA to the Unity runner through environment variables.
- [x] `tests/stalwart/compose.yaml`, `config.json`, `VERSION`, and `seed.sh` (pins `stalwartlabs/stalwart:v0.16.26`). `seed.sh` provisions the two domains and five accounts through the admin API (Lock) and checks `andrew@test-a.local`'s Session.
- [x] `make it-up`, `make it-seed`, `make it-down`, `make test-it`.
- [x] Record the first real Session and responses from the container into `tests/support/fixtures/` with `tests/support/record.sh`, scrubbed of secrets. Landed in M-3c (2026-10-21).
- [x] Seed the `tests/corpus/` messages into the container. Landed in M-4 (2026-10-22): `seed.sh` imports each message into Inbox when its subject is absent, and a second seed imports nothing. Mailboxes landed in M-3c: `seed.sh` creates a missing role and a mailbox named Later.
- [x] A smoke Unity test `test_fixture_server_session`; integration smoke `it_session_lists_mail_capability` is skipped until M-2 (`account.test`) exists.

**Done means:** `make test` runs against the fixture server, and `make it-up && make it-seed && PAVILLION_IT=1 make test-it` passes against Stalwart.

**Exit gate:** Both commands pass on Andrew's machine; `docker ps` shows nothing from the fixture project after `make it-down`.

**Accomplished:** `tests/support/jmapfix.sh` is a Bash HTTPS fixture server (socat, openssl, jq) serving a JMAP Session at `/jmap/session`, a `/.well-known/jmap` redirect, a JMAP API at `/jmap/api`, and an EventSource stream at `/jmap/events`. Scripted cases: `error=401`, `error=429` (with Retry-After), `error=503`, `error=cannotCalculateChanges`, `error=stateMismatch`, `slow=1`, `proxy=cut`/`proxy=restore`, plus `/jmap/upload` and `/jmap/download/<id>`. It generates a test CA into `build/test-ca/` and writes `build/fixture-state.txt` (port, CA path) for `make test`. `tests/stalwart/` has `compose.yaml`, `config.toml` (two domains, five seeded accounts), `VERSION` (v0.16.26), and `seed.sh`. `make test` starts the fixture server via `scripts/run-fixture.sh`, runs Unity with `PAV_FIXTURE_URL` and `PAV_FIXTURE_CA`, then runs Vitest, and stops the fixture on exit. `make it-up`, `make it-seed`, `make it-down`, and `make test-it` targets are defined. Unity test `test_fixture_server_session` verifies the fixture serves a Session with `apiUrl` and `mail` capability. `make test`: 100 Unity tests, 0 failures; 134 Vitest tests, 0 failures.

**Lessons learned:** The fixture state file has two lines (port, CA path); read them with `sed -n '1p'` and `sed -n '2p'`, not `awk '{print $2}'` (the CA line has one field). The `trap` in `run-test.sh` reliably stops the fixture even when Unity fails. Python 3.14 removed `ssl.wrap_socket`; use `SSLContext.wrap_socket` instead.

**Handoff:** M-1 is next (step 46), and needs W-2 complete. The fixture server's port and CA are passed to the Unity runner through `PAV_FIXTURE_URL` and `PAV_FIXTURE_CA`. The `record` mode for capturing real Stalwart responses is not yet implemented; it needs the container running. The integration smoke test is skipped until M-2 implements `account.test`.

## W-3: rpm, dnf repository, desktop integration

**Kind:** Medium
**Status:** Not started.

**Goal:** Pavillion installs and updates on Fedora with `dnf`.

**Entry gate:** N-9 complete. Milestone 3 includes the composer, so `mailto:` has somewhere to go. Packaging does not wait on files or on the CLI.

**Work items:**

- [ ] `packaging/rpm/pavillion.spec` installing `/usr/bin/pavillion`, the desktop file, icons, and the metainfo file. First cut (2026-10-27) packages the CI-built `dist/pavillion`, desktop file, and icons; the metainfo file and a source-rpm build are still open.
- [ ] `.github/workflows/release.yml` producing the rpm and msi on a GitHub Release (see Releases).
- [ ] AppImage after rpm and msi, before dmg: `release.yml` job `linux-appimage` (ubuntu-22.04, mini profile, unpacked) uploads `Pavillion-<X.Y>-x86_64.AppImage`. Local: `make build && make appimage` writes `dist/Pavillion-dev-x86_64.AppImage`. Recipe and job added 2026-10-27; the job has not run.
- [ ] `.deb`, after dmg.
- [x] UPX on the release exe only (Packaging Lock, 2026-10-27).
- [ ] A dnf repository layout (`createrepo_c`), signing key, and a `.repo` file; where it is hosted is open question W-Q1.
- [ ] Autostart setting through `tauri-plugin-autostart`.
- [ ] The `mailto:` registration verified after install.

**Done means:** `dnf install pavillion` from the repo works, and `dnf upgrade` picks up a new build.

**Exit gate:** On a clean Fedora VM: install, launch, mailto opens a composer, upgrade to a bumped version.

## W-4: Arch `PKGBUILD`

**Kind:** Easy
**Status:** Not started.

**Goal:** Omarchy builds Pavillion from source against system libraries.

**Entry gate:** W-3 complete.

**Work items:**

- [ ] `packaging/arch/PKGBUILD` with `depends` on `webkit2gtk-4.1`, `libsecret`, `gmime3`, `libical`, `jansson`, `curl`, `sqlite`.
- [ ] Test under Hyprland.

**Done means:** `makepkg -si` installs a working Pavillion on Omarchy.

**Exit gate:** Andrew runs it on the Omarchy machine.

## Open questions for Andrew

- W-Q1. Fedora rpm only to start, or the Omarchy build from day one? Where is the dnf repo hosted? (old plan Q12)
- W-Q2. Vanadium Sans and Mono: package the font files with the app (license permitting) or rely on a system install? (old plan Q13)
- W-Q3. Resolved 2026-10-16: Docker, with Stalwart pinned to v0.16.26 (the latest GitHub release, checked 2026-10-16). Record the production version at W-2.

## CI hang (2026-12-11)

**Status:** Wrapped. Not a phase. D-9 is Done (2026-12-19). N-4 is the next sitting. The phase stamp is `0.72.0`. The cap is the CI Lock bullet. The deadlock is the M Lock.

**Lessons learned:**

- GitHub emails on failure. A job that is still running sends nothing. Silence is not a green run.
- `gh run view --log` has no log until the job completes, and the public Actions page does not show the log text. There is no annotation while the suite is inside one Unity test. Cancel the run to read where it stopped. On [run 48905690242](https://github.com/500Foods/Pavillion/actions/runs/48905690242) the last flushed line on fedora, macos-core, and windows-core was `test_account_rejects_http_url:PASS`.
- Each of `fedora`, `macos-core`, and `windows-core` sets `timeout-minutes: 15`. The GitHub default is 360 minutes. The cap cancels that job, which cancels the run. It does not fix a deadlock. A healthy job on this tree finishes inside it. On [run 48913789293](https://github.com/500Foods/Pavillion/actions/runs/48913789293) (`f5a5746`) macos-core was about 7 minutes, fedora about 9, and windows-core about 12.
- A push does not cancel an earlier run. The workflow has no concurrency group, so both run. [Run 48912227383](https://github.com/500Foods/Pavillion/actions/runs/48912227383) (`5d0d838`, the cap without the lock fix) kept going after the next push. Fedora and windows-core on it passed. macos-core stayed on Test until 15 minutes, and the run was cancelled. That conclusion is the cap. It is not the lock-fix commit.
- `main.yml` still commits "Apply automatic changes" onto main, so this work landed as a merge. That is the W-1 lesson.

**Handoff:** The next session resumes D-9. Do not reopen this. Do not add a concurrency group unless Andrew asks.

## CI repair (2026-12-24)

**Status:** Wrapped. Not a phase. N-6b is Done (2026-12-24). N-6c is the next sitting. The phase stamp is `0.81.0`. The three-job gate is the CI Lock and AGENTS.md. Fedora and windows-core passed on [run 51675232235](https://github.com/500Foods/Pavillion/actions/runs/51675232235) (`cb863aa`). macos-core on that run was cancelled with no runner.

**Lessons learned:**

- Start with `scripts/check-ci.sh`, then the failed job log, then the job annotations. A local `make test` pass does not explain a Windows or macOS break. Several rounds on 2026-12-24 changed the net thread, EventSource order, and fixture body reads while windows-core still failed the same sync waits. The access log already showed the real split: Session GET succeeded, and the later `/jmap/api` POST never arrived.
- A cancelled job with `runner_id` 0, no steps, and the annotation `The job was not acquired by Runner of type hosted even after multiple attempts` never compiled. Read the annotations before treating it as a product failure. The notice `Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times` is GitHub's hosted macOS pool. `timeout-minutes: 15` does not assign a runner. Raising that cap is a Lock change and still would not create a machine. Re-run `macos-core` after capacity returns. Do not drop the job, and do not mark it `continue-on-error`.
- macos-core exists to catch AppleClang. `-Werror -Wunneeded-internal-declaration` treats a file-static used only in `sizeof` as unused. `sizeof(k_row_skel) - 1` failed on [run 51664773696](https://github.com/500Foods/Pavillion/actions/runs/51664773696). `strlen` of that string is the repair. Linux gcc did not warn.
- windows-core is MSYS2 UCRT64 with native `jq`. MSYS2 rewrites a native-program argument that starts with `/` into a Windows path. `jq --arg prefix /w/<id>` handed Session a broken `apiUrl`. Pass the worker id and let jq write `/w/<id>`. `session_test` checks that `apiUrl` and `eventSourceUrl` keep that prefix. The `/jmap/api` filter stays in `tests/support/jmap-api.jq` and is loaded with `jq -f`, because Windows cannot take that program on the command line.
- When many Windows Unity tests wait for idle and stay `syncing` with no error, read `build/fixture-run/<id>/access.log` and `build/fixture-access.log`. A missed wait already prints those logs. Direct `/jmap/api` POST can pass while the prefixed Session URL is wrong. `account_late_test` is the short fixture check.
- A wait that asks for a state the previous step already stored can pass before the new server call. `test_delta_cannot_calculate_resyncs` waited for Thread `th-3` after the keep overlay had stored `th-3`, then looked for `cannot calculate Thread`. windows-core on [run 51670337533](https://github.com/500Foods/Pavillion/actions/runs/51670337533) missed that warn. Wait for the fixture note (`Thread/changes:cannot`) and for a state the previous step did not store (`th-4`). Overlay writes replace `email-delta.json` from a temp file.
- `gh api .../logs` needs `--allow-escape-sequences`. The public Actions page does not show the log text. `main.yml` still commits "Apply automatic changes" onto main, so a repair often lands as a merge.

**Handoff:** Re-run macos-core on `cb863aa` when a hosted runner is available. The next sitting is N-6c. Do not reopen this repair unless a later run fails. Do not start N-6c in this sitting.

## Working log

- 2026-10-16 Opened from old plan §12 and §13 and the 2026-10-15 suggestions (CI with `make build`, a disposable Stalwart with seeded accounts). Decisions: a Python fixture server with a test CA, a pinned Stalwart version, `make it-*` targets, rpm dependency list, UPX fallback by `--version`.
- 2026-10-16 Andrew: the fixtures use Docker. Stalwart pinned to v0.16.26, the latest GitHub release (published 2026-10-11 10:33 PT, checked 2026-10-16). W-Q3 resolved.
- 2026-10-16 W-1 in progress. Added `.github/workflows/ci.yml` (job `fedora` in `fedora:latest`, cargo registry and `src-tauri/target` cached, npm cache is `~/.npm`), `scripts/fedora-deps.txt` (24 names; `dnf install --assumeno` resolved every name on Fedora 43), and the README Build section. Rust and Node are the Fedora packages. `pkgconf-pkg-config` is the package that installs the `pkg-config` command. `git` is installed in the workflow and is not in the package list. No commit and no push. `make test` is 28 Unity tests. The exit gate waits on Andrew's push.
- 2026-10-16 W-1 green run: https://github.com/500Foods/Pavillion/actions/runs/38961249214 at `976e169`. Fedora 44. Unity 28/0. Release build 4m 09s. Artifact `pavillion-976e16954727ab0f40cb5168d0234b07421d1532`. The deliberate red test is still open.
- 2026-10-16 W-1 complete. Red run https://github.com/500Foods/Pavillion/actions/runs/38962441480 at `9c486b5` (`test_api_version_matches_header` failed, Build did not run). Revert green https://github.com/500Foods/Pavillion/actions/runs/38962706169 at `4c17686`, cargo cache hit, release build 1m 56s. F-5 is next.
- 2026-10-18 The packaging lock names `WEBKIT_DISABLE_COMPOSITING_MODE` as the WebKitGTK 2.52 exit workaround. `WEBKIT_DISABLE_DMABUF_RENDERER` stays the Wayland rendering fallback. No phase was started.
- 2026-10-18 Packaging stays one executable. V-1 does not add `pavillion-gui`. A command-line start maps system WebKit. No phase was started.
- 2026-10-19 W-2 complete. Added `tests/support/jmapfix.py` (HTTPS fixture server with test CA, JMAP Session at `/jmap/session`, `/.well-known/jmap` redirect, JMAP API at `/jmap/api`), `tests/stalwart/` (compose.yaml, config.toml with test-a.local and test-b.local and five accounts, VERSION v0.16.26, seed.py), `scripts/run-fixture.sh`, `scripts/run-test.sh`, Makefile `test`, `it-up`, `it-seed`, `it-down`, and `test-it` targets, and Unity test `test_fixture_server_session`. `make test`: 100 Unity tests + 134 Vitest tests, 0 failures.
- 2026-10-19 Fixtures moved to the AGENTS.md Bash toolset. `tests/support/jmapfix.py` is now `tests/support/jmapfix.sh` (socat `OPENSSL-LISTEN` forks one Bash handler per connection; openssl makes the test CA; jq builds the JSON; cut, event count, and blobs live in `build/fixture-run/`), and `tests/stalwart/seed.py` is now `tests/stalwart/seed.sh` (curl and jq). `scripts/run-fixture.sh`, `make it-seed`, the macOS CI brew line, and `scripts/fedora-deps.txt` (socat, openssl, jq) follow. Same routes, status codes, headers, and bodies. `POST /jmap/proxy?restore=1` now works while cut, and `proxy=cut`/`proxy=restore` and `error=cannotCalculateChanges`/`error=stateMismatch` on the URL now do what this Lock says.
- 2026-10-19 W-2's seed line corrected: `seed.sh` only sends `Capability/get`. Seeding mailboxes and the `tests/corpus/` messages is deferred to M-3.
- 2026-10-19 Pre-M-3 fix: per-account `caFile` (pinned CA path) in the account object, `account.add`/`update`/`test`, and the Accounts form's Advanced field; Stalwart test certs generated by `make it-up` into `build/stalwart-tls/` and mounted read-only.
- 2026-10-19 Added the `windows-core` CI job (MSYS2 UCRT64, `make test`, no window, `continue-on-error` until G-6), beside `macos-core`. G-Q4 stays open.
- 2026-10-19 CI portability: `windows-core` links `ws2_32` and creates `<drive>:\tmp`; `macos-core` links `-lcurl`. G-Q4 resolved as MinGW.
- 2026-10-19 Stalwart test server moved to v0.16 config: `config.toml` replaced by `config.json` (datastore only) and API seeding in `seed.sh`; `make it-up` auto-seeds; data in `build/stalwart-data`; test password `pavtest-pw`.
- 2026-10-19 Fixture recording is `tests/support/record.sh` (curl and jq), not a `jmapfix.sh` mode; lands in M-3c.
- 2026-10-20 Policy (Andrew): `macos-core` and `windows-core` are required; `continue-on-error` removed from both. Platform breaks are fixed in the same round, never deferred.
- 2026-10-21 W-2's open seed line corrected: mailboxes are M-3c, and the corpus messages are M-4. The 2026-10-19 log line that sent both to M-3 is that morning's note. [M-SYNC.md](M-SYNC.md) owns the split.
- 2026-10-21 The recorded-fixture line and the mailbox half of the seed line landed in M-3c. Corpus messages stay deferred to M-4.
- 2026-10-27 Andrew: release rpm and msi use the mini size path and UPX the executable only (not MinGW DLLs). Splash embeds the 256 px mark, not `source.png`.
- 2026-10-27 Andrew: releases are `X.Y` (first `0.69`), manual `workflow_dispatch` on a chosen ref, rpm (system WebKit) and msi first, dmg next, then deb and AppImage (no longer banned), SHA-256 only, `web/releases.json` feeds the brochure. Added `packaging/rpm/pavillion.spec`, `packaging/linux/com.500nodes.Pavillion.desktop`, `web/releases.json`, `scripts/release-json.sh`, `.github/workflows/release.yml`, and `workflow_call` on `static.yml`. Local `rpmbuild` on Fedora 44 from the existing release binary: `pavillion-0.69-1.fc44.x86_64.rpm`, 2515349 bytes, requires `webkit2gtk4.1` and the system libraries. The msi job has not run. No commit.
- 2026-10-27 Andrew moved the AppImage ahead of dmg and asked for a fully bundled AppImage built by `release.yml`. Added `packaging/linux/appimage.sh`, `make appimage`, and the `linux-appimage` job (ubuntu-22.04). Local run on Fedora 44 from the 0.59.227 release binary: 116251128 bytes (110.9 MiB), carries `libwebkit2gtk-4.1`, JavaScriptCore, libsoup, and `WebKitWebProcess`; `--version` runs. The CI job has not run. No commit.
- 2026-11-23 CI repair, not a phase. Fedora 45's `fedora:latest` image omits `glibc-gconv-extra`, so `iconv_open` of Shift-JIS failed and `test_mime_shift_jis` returned U+FFFD. The package is in `scripts/fedora-deps.txt`. `windows-core` stronghold tests die at startup with `0xc0000005` under Rust 1.100 (the image moved from 1.99.1 to 1.100.0 on 2026-11-17; run 45299389847). UCRT64 rustc 1.100 crashes the same way (run 45308203712). The job pins `RUSTUP_TOOLCHAIN=1.99.1`. The C build stays on UCRT64 gcc. No phase status change.
- 2026-11-23 CI repair, continued. Run 45309785107: fedora test and build passed. `macos-core` failed `test_email_backfill_pages` (`hits >= 4`) after all 2000 rows were stored. `msg_watch_end` sampled `mail.messages_changed` as soon as the first event arrived, while later pages could still be in the event queue. The watch now stays through a quiet stretch, and that test ends the watch after the account is idle. No phase status change.
- 2026-12-11 Not a phase. Andrew: each CI job sets `timeout-minutes: 15`, so a hung `make test` fails the run instead of sitting until the six-hour default. The hang itself was the M lock deadlock. Lessons are under CI hang above. [Run 48905690242](https://github.com/500Foods/Pavillion/actions/runs/48905690242) was cancelled by hand. [Run 48912227383](https://github.com/500Foods/Pavillion/actions/runs/48912227383) hit the cap on macos-core. [Run 48913789293](https://github.com/500Foods/Pavillion/actions/runs/48913789293) at `f5a5746` is green on all three jobs. A later push does not cancel an earlier run. D-9 and N-4 stay in progress. Stamp stays `0.71.0`. No phase status change. The agent does not commit.
- 2026-12-12 Not a phase. `make mini` at build 440 packed `dist/pavillion-mini`, `upx -t` said OK, and `--version` died with `Trace/breakpoint trap`. The kernel line was `trap int3` in `memfd:upX`. The unpacked binary printed the version. The executable segment ended at `0x353ffd`, three bytes short of the next page. UPX 5.2 needs 11 bytes there for its escape hatch; this build had 3, so the stub took the new-page path and hit `int3`. `scripts/upx-hatch.ld` now lands that segment 64 bytes into the next page. A sweep of page offsets on a small program left 4032 bytes free every time, and the shape that used to trap ran after UPX. The rebuilt mini binary's executable segment ends with 4032 bytes free, and `make mini` at build 443 prints `pavillion 0.71.443`. D-9 and N-4 stay in progress. Stamp stays `0.71.0`. The window was not opened. CI has not run. The agent does not commit.
- 2026-12-20 Not a phase. CI on `a3bf602` ([50675115536](https://github.com/500Foods/Pavillion/actions/runs/50675115536)) failed on fedora, macos-core, and windows-core. CI on `c527a2c` ([50687305900](https://github.com/500Foods/Pavillion/actions/runs/50687305900)) is green on those three jobs. `scripts/check-ci.sh` reports active runs and the last completed CI run. N-4 stays in progress. The agent does not commit.
- 2026-12-21 Not a phase. CI repair. `windows-core` failed `test_undo_payload_files` (`Expected 384 Was 438`) and `test_net_body_max` (the 3 MiB fixture body was short). The undo test now uses `ASSERT_MODE` and still checks the payload size. `/bytes/3m` writes a 3145728-byte file and sends that file. The body-cap test asserts the 2 MiB cap length and the full 3 MiB body. `make test`: 293 Unity, 2 Rust, 598 Vitest, exit 0. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-21 Not a phase. `windows-core` still failed `test_net_body_max` after the file send. The capped 2 MiB request passed. The raised request received a short body on a 16 KiB boundary and curl reported a peer failure. `/bytes/3m` now sends the checked file in 16 KiB blocks and the handler waits one second before it exits, so Windows socat can finish reading the pipe. The test still requires exactly 3145728 bytes. `make test`: 293 Unity, 2 Rust, 598 Vitest, exit 0. Stamp stays `0.74.0`. M-6 was not started. The agent does not commit.
- 2026-12-23 Not a phase. CI repair. [Run 51472481784](https://github.com/500Foods/Pavillion/actions/runs/51472481784) on `71e3228` failed. Fedora Unity: `test_delta_cannot_calculate_resyncs`, `test_undo_after_flush` (inverse move stayed `pending` with `attempts=0`), and `test_account_capabilities_stored` (`cannot store secret` after the earlier tests leaked a fake-keyring slot). A kick during flush is remembered. The delta test waits for a new sync attempt. The debug dumps are gone. `windows-core` stored the Session, then every later fixture sync failed `request rejected`. M-6 grew the `/jmap/api` jq program past the Windows 32767-character command line. The filter is now `tests/support/jmap-api.jq`, loaded with `jq -f`. `macos-core` on that run, and on the runs since 21:05, was cancelled at 15 minutes with no runner and no steps. `make test`: 312 Unity, 2 Rust, 670 Vitest, exit 0. Stamp stays `0.78.0`. M-7 was not started. The agent does not commit.
- 2026-12-24 Not a phase. Andrew asked for the parallel Unity runner before N-6c. He chose one executable per test file, one fixture server with a private `fixture-run` directory per worker, `nproc` workers, a Hydrogen-style cache, and the W Lock first. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. The parallel Unity runner is in. `make test` builds `build/unity/*_test` and runs up to `nproc` of them. `pav_work_call` no longer reads the stack job after it signals done. Generated fixture image URLs keep the worker prefix, and a blob rewrite is a rename. `make test`: 318 Unity, 2 Rust, 686 Vitest, exit 0, 150 s. Stamp stays `0.81.0`. N-6c was not started. CI has not run. The agent does not commit.
- 2026-12-24 Not a phase. Andrew asked to fix the `body.c` warnings and compile Pavillion C with `-Werror`. The W Lock was written first. `k_nav_script_fmt` now writes `%%` for the color regex and the two `100%` heights. Unused `links_json` is gone. Those warnings have been in the tree since N-4 on 2026-12-21. Incremental compiles hid them locally. CI printed them and still exited 0, because warnings were not failures. Unity 318 and Rust 2 passed. Vitest timed out one mount at 5 s while `pavillion-mini` held a CPU. Isolation of that file and the two earlier timeouts passed. The timeout was not raised. Stamp stays `0.81.0`. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. [Run 51653203937](https://github.com/500Foods/Pavillion/actions/runs/51653203937) on `e0a4d1e`: fedora passed, windows-core failed 39 Unity tests, macos-core was cancelled at 15 minutes with no runner. Windows stored the prefixed Session, then every wait for idle stayed `syncing` with no error. Direct `/jmap/api` POST still passed. `account_late_test` got fixture 500 `worker run failed` after the 300 ms abort. Each handler now writes the request body to a mktemp file, and a missing body file after that read is empty instead of a second wait on stdin. The worker seed lock records a pid and clears a dead holder. The Unity runner seeds each worker with one Session GET before the test. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. CI has not run on this repair. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. [Run 51657890542](https://github.com/500Foods/Pavillion/actions/runs/51657890542) on `21f5eb5`: fedora passed, windows-core failed 38 Unity tests, macos-core was cancelled. `account_late_test` passed, so the seed and body-file repair held. Every wait for idle still stayed `syncing` with no error after the prefixed Session was stored. After Session the sync thread opens EventSource, then queues the API POST. The net thread started that stream first and only signalled the condition variable for the POST. The POST now wakes the multi handle, starts before EventSource, and opens a fresh connection while a stream is open. The fixture logs each request, and a missed wait prints that log. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. CI has not run on this repair. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. [Run 51664773696](https://github.com/500Foods/Pavillion/actions/runs/51664773696) on `a311e2a`: fedora passed, windows-core failed the same 38 Unity sync waits, macos-core compiled and failed `message_list.c` (`k_row_skel` unused under AppleClang `-Werror`). The Windows access log showed the prefixed Session GET and no later `/jmap/api` POST or EventSource. Direct `/jmap/api` POST still passed. Windows `jq` is a native binary, so MSYS2 rewrote `--arg prefix /w/<id>` into a Windows path and Session handed the client a broken `apiUrl`. Session rewrite now passes the worker id and lets jq write `/w/<id>`. `session_test` checks that `apiUrl` and `eventSourceUrl` keep that prefix. `row_bytes` uses `strlen(k_row_skel)`. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. CI has not run on this repair. The agent does not commit.
- 2026-12-24 Not a phase. CI repair. [Run 51670337533](https://github.com/500Foods/Pavillion/actions/runs/51670337533) on `f88a96f`: fedora passed, windows-core failed `test_delta_cannot_calculate_resyncs` at the Thread warn line, macos-core was cancelled with no runner (`The job was not acquired by Runner of type hosted even after multiple attempts`). The jq worker-id rewrite held: the earlier 38 Windows sync waits passed. The Thread wait asked for `th-3`, which the keep step had already stored, so the test could finish before `Thread/changes`. Overlay writes now replace `email-delta.json` from a temp file. The test waits for the fixture notes `Email/changes:cannot` and `Thread/changes:cannot`, and the lost-Thread overlay stores `th-4`. Raising `timeout-minutes` would not give macos-core a runner. `make test`: 319 Unity, 2 Rust, 686 Vitest, exit 0. Stamp stays `0.81.0`. N-6c was not started. CI has not run on this repair. The agent does not commit.
- 2026-12-24 Not a phase. [Run 51675232235](https://github.com/500Foods/Pavillion/actions/runs/51675232235) on `cb863aa`: fedora passed, windows-core passed 319 Unity tests including `delta_resync_test`, macos-core was cancelled with no runner and the same hosted-runner annotations. Lessons are under CI repair above. Stamp stays `0.81.0`. N-6c was not started. The agent does not commit.
- 2026-12-24 Not a phase. Two EventSource streams on one host filled `CURLMOPT_MAX_HOST_CONNECTIONS` of 2, so later API calls timed out locally. The M Lock now keeps two connections for API calls and adds one per queued or live stream. `make test`: 321 Unity, 2 Rust, 699 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-24 Not a phase. Sync change events wait until the account leaves `syncing` after the body wave. The page holds the tree and list refresh until every account in that update is idle, then 200 ms. `log.live` delivers `log.lines` only while Logs is open. `make test`: 322 Unity, 2 Rust, 702 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-24 Not a phase. Choosing another message starts the reading-pane cover before the remote-image line moves. That line stays until the new message is painted. `make test`: 322 Unity, 2 Rust, 703 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-24 Not a phase. Choosing another message fades the remote-image line with the reading-pane cover and keeps that line's space until the new message is painted. `make test`: 322 Unity, 2 Rust, 703 Vitest, exit 0. Stamp stays `0.82.0`. N-6d stays in progress. The agent does not commit.
- 2026-12-24 N-6d still in progress. The reader footer keeps its top border, keeps the stats on the right, labels the word count, shortens a long hover URL in the middle, and centers that text on Mail and on a message tab. `make test`: 322 Unity, 2 Rust, 704 Vitest, exit 0. Stamp stays `0.82.0`. The agent does not commit.
- 2026-12-24 N-6d complete, step 140. Andrew accepted the window. Stamp `0.83.0`. `make test`: 322 Unity, 2 Rust, 704 Vitest, exit 0. N-7 was not started. The agent does not commit.
- 2026-12-25 N-7 complete, step 67. Andrew accepted the window. Stamp `0.84.0`. `make test`: 328 Unity, 2 Rust, 707 Vitest, exit 0. O-1 was not started. The agent does not commit.
