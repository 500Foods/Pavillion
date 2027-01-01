# build/ is the C library and the Unity executables. ui/dist/ is the page Tauri embeds.
# src-tauri/target/ is Cargo's tree. dist/pavillion is the program make build publishes.
# dist/pavillion-mini is make mini: a size build, then UPX. It is not the rpm.
# The shell links the archive from src-tauri/build.rs.

# Local GMime 3.2.15 lives here when the system package is the 2.6 gmime-devel.
# A missing directory is ignored, so a distro pc file still wins on CI.
export PKG_CONFIG_PATH := $(HOME)/.local/lib/pkgconfig:$(PKG_CONFIG_PATH)

BUILD_DIR := build
DIST_DIR := dist
LIB := $(BUILD_DIR)/libpavillion_core.a
TEST_BIN := $(BUILD_DIR)/unity
RELEASE_BIN := src-tauri/target/release/pavillion
MINI_CMAKE_DIR := build-mini
MINI_BIN := src-tauri/target/mini/pavillion
MINI_DIST := $(DIST_DIR)/pavillion-mini
# Override with `make mini UPX_FLAGS='--ultra-brute'` if you want UPX to search longer.
UPX_FLAGS ?= --best --lzma
MINI_RUSTFLAGS := $(strip $(RUSTFLAGS) -C force-unwind-tables=no -C link-arg=-Wl,--gc-sections -C link-arg=-Wl,--as-needed -C link-arg=-Wl,-O1)
# Wall clock from when make read this file, so lib and the rest of the target count.
BUILD_START := $(shell date +%s)
PRINT_ELAPSED = elapsed=$$(( $$(date +%s) - $(BUILD_START) )); printf 'build time    %dh%dm%ds\n' $$((elapsed / 3600)) $$(((elapsed % 3600) / 60)) $$((elapsed % 60))

UNITY_DIR := tests/unity/framework/src
TEST_SRC := tests/unity/src/harness.c tests/unity/src/harness.h $(wildcard tests/unity/src/*_test.c)
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
PLATFORM_TEST_SRC := core/platform/fake/fake.c
PLATFORM_TEST_INC := -Icore/platform
else
PLATFORM_TEST_SRC :=
PLATFORM_TEST_INC :=
endif
# srv_lookup (G Lock): libresolv on Linux and macOS, dnsapi on Windows.
ifeq ($(OS),Windows_NT)
PLATFORM_TEST_LIBS := -ldnsapi
else ifneq ($(filter Linux Darwin,$(UNAME_S)),)
PLATFORM_TEST_LIBS := -lresolv
else
PLATFORM_TEST_LIBS :=
endif

.PHONY: all lib dev build test clean mini appimage it-up it-seed it-down it-reset test-it fuzz-sanitize

all: lib

lib: $(LIB)

$(LIB): core/CMakeLists.txt core/include/pavillion.h core/include/pav_config.h \
		core/include/pav_cfg.h core/include/pav_store.h core/include/pav_platform.h \
		core/src/pavillion.c core/src/logring.c core/src/logring.h \
		core/src/dispatch.c core/src/dispatch.h \
		core/src/window_state.c core/src/window_state.h \
		core/src/protocol.c core/src/themes.c core/src/themes.h core/src/cli.c \
		core/src/cfg.c core/src/config.c core/src/config_prefs.c \
		core/src/config_fs.c core/src/config_internal.h core/src/store.c \
		core/src/db.c core/src/db_writer.c core/src/db_readpool.c \
		core/src/migrate.c core/src/migrations_embed.h \
		core/src/migrations/001_accounts.sql core/src/migrations/002_mail.sql \
		core/embed_sql.cmake \
		core/src/blobs.c core/src/cache_usage.c core/include/pav_blob.h \
		core/src/undo.c core/include/pav_undo.h \
		core/src/mark.c core/include/pav_mark.h \
		core/src/logdb.c core/include/pav_logdb.h core/src/migrations/log/001_log.sql \
		core/src/watchdog.c core/include/pav_watchdog.h core/src/migrations/log/002_watchdog.sql \
		core/src/migrations/log/003_marks.sql \
		core/include/pav_db.h \
		core/src/activity.c core/include/pav_activity.h \
		core/platform/platform_internal.h core/platform/posix/posix.c \
		core/platform/linux/linux.c core/platform/linux/secrets.c core/platform/linux/wake.c \
		core/platform/stronghold/Cargo.toml core/platform/stronghold/src/lib.rs \
		core/src/secret.c core/include/pav_secret.h \
		core/src/auth_basic.c core/include/pav_auth.h \
		core/src/account.c core/include/account.h \
		core/src/net.c core/include/pav_net.h \
	core/src/jmap.c core/include/pav_jmap.h \
	core/src/fts.c core/include/pav_fts.h \
	core/src/query.c core/include/pav_query.h \
	core/src/search.c core/src/search_server.c core/include/pav_search.h \
	core/src/sync.c core/src/sync_email.c core/src/sync_delta.c core/src/sync_push.c core/src/contacts_sync.c core/src/pav_contact.h core/include/pav_sync.h \
	core/src/opqueue.c core/include/pav_opqueue.h \
	core/src/message_list.c core/src/thread.c core/src/smartfolder.c core/src/smartfolder.h \
	core/src/contactsmart.c core/src/contactsmart.h \
	core/src/mime.c core/include/pav_mime.h core/src/mime_build.c core/include/pav_mime_build.h \
	core/src/body.c core/src/html_embed.c core/src/attach.c core/src/draft.c core/include/pav_draft.h core/src/signature.c core/include/pav_signature.h core/src/compose_reply.c core/src/recent.c core/include/pav_compose.h core/src/text_stats.c core/include/pav_text_stats.h core/src/work.c core/include/pav_work.h core/src/scheme_pool.c core/include/pav_scheme.h core/src/remote_view.c core/src/remote_cache.c core/src/browser_fetch.c core/include/pav_body.h \
	core/src/migrations/003_headers.sql \
	core/src/migrations/004_icons.sql \
	core/src/migrations/005_icon_family.sql \
	core/src/migrations/006_store_version.sql \
		core/src/migrations/007_marks.sql \
		core/src/migrations/008_activity_marks.sql \
		core/src/migrations/009_body_stats.sql \
		core/src/migrations/010_smart.sql \
		core/src/migrations/011_smart_icon.sql \
		core/src/migrations/012_remote_image.sql \
		core/src/migrations/013_signature.sql \
		core/src/migrations/014_signature_group.sql \
		core/src/migrations/015_contacts.sql \
		core/src/migrations/016_contact_marks.sql \
	core/include/pav_icon.h core/src/icon_hosts.c core/src/icon_asset.c \
	core/src/icon_mark.h core/embed_bytes.cmake ui/public/mark.png \
	core/src/account_test.c \
	core/src/sanitize.c core/src/css_filter.c core/include/pav_sanitize.h \
	third_party/lexbor/CMakeLists.txt third_party/lexbor/PAVILLION_PIN \
	PAVILLION_BUILD ui/src/version.js src-tauri/build.rs
	cmake -S core -B $(BUILD_DIR)
	cmake --build $(BUILD_DIR)

LEXBOR_A := $(BUILD_DIR)/lexbor/liblexbor_static.a
ifeq ($(UNAME_S),Darwin)
LEXBOR_LINK := -Wl,-force_load,$(LEXBOR_A)
else
LEXBOR_LINK := -Wl,--whole-archive $(LEXBOR_A) -Wl,--no-whole-archive
endif

$(TEST_BIN): $(LIB) $(TEST_SRC) $(PLATFORM_TEST_SRC) $(UNITY_DIR)/unity.c $(UNITY_DIR)/unity.h \
		$(UNITY_DIR)/unity_internals.h scripts/build-unity.sh
	bash scripts/build-unity.sh

# dev, build, and mini add one to PAVILLION_BUILD before they compile.
# test does not. The shell and the page read that file. The file is local and
# ignored by git; a fresh clone gets 1 from the rule below.
PAVILLION_BUILD:
	printf '1\n' >$@

dev: lib PAVILLION_BUILD
	bash scripts/bump-build.sh
	npm --prefix ui install
	npm --prefix ui exec -- tauri dev $(if $(DEV_DIR),-- -- "$(DEV_DIR)",)

build: lib PAVILLION_BUILD
	bash scripts/bump-build.sh
	npm --prefix ui install
	npm --prefix ui exec -- tauri build
	mkdir -p $(DIST_DIR)
	cp -f $(RELEASE_BIN) $(DIST_DIR)/pavillion
	@$(PRINT_ELAPSED)

# Same program as make build, aimed at the smallest file. Uses build-mini/ and
# target/mini/ so it does not rewrite build/ or dist/pavillion.
# If those inputs have not changed since the last successful pack, keep
# dist/pavillion-mini and the build count. make mini FORCE=1 rebuilds anyway.
mini: PAVILLION_BUILD
	@command -v upx >/dev/null 2>&1 || { printf '%s\n' "make mini needs upx" >&2; exit 1; }
	@command -v strip >/dev/null 2>&1 || { printf '%s\n' "make mini needs strip" >&2; exit 1; }
	@command -v magick >/dev/null 2>&1 || command -v convert >/dev/null 2>&1 || { printf '%s\n' "make mini needs ImageMagick" >&2; exit 1; }
	@if [ "$(FORCE)" != "1" ] && UPX_FLAGS="$(UPX_FLAGS)" MINI_RUSTFLAGS="$(MINI_RUSTFLAGS)" bash scripts/mini-stamp.sh check; then \
		printf '%s\n' "mini unchanged: $(MINI_DIST)"; \
		$(MINI_DIST) --version; \
		exit 0; \
	fi
	bash scripts/bump-build.sh
	npm --prefix ui install
	PAVILLION_CMAKE_DIR=$(MINI_CMAKE_DIR) PAVILLION_SIZE=1 \
		RUSTFLAGS="$(MINI_RUSTFLAGS)" \
		npm --prefix ui exec -- tauri build --config "$(CURDIR)/src-tauri/tauri.mini.conf.json" -- --profile mini --no-default-features
	strip --strip-unneeded $(MINI_BIN)
	@readelf -d $(MINI_BIN) | grep -q 'Shared library: \[libwebkit2gtk-4.1.so.0\]' \
		|| { printf '%s\n' "mini binary does not dynamically need libwebkit2gtk" >&2; exit 1; }
	@grep -a -q -F '.pav-root .nav-mark.is-shown' $(MINI_BIN) \
		|| { printf '%s\n' "mini binary is missing the raw stylesheet" >&2; exit 1; }
	mkdir -p $(DIST_DIR)
	rm -f $(MINI_DIST)
	upx $(UPX_FLAGS) --no-backup -o $(MINI_DIST) $(MINI_BIN)
	upx -t -q $(MINI_DIST)
	$(MINI_DIST) --version
	$(MINI_DIST) --help >/dev/null
	bash scripts/linux-window-icon.sh
	@echo "mini unpacked $$(stat -c%s $(MINI_BIN)) bytes"
	@echo "mini packed   $$(stat -c%s $(MINI_DIST)) bytes"
	@if [ -f $(DIST_DIR)/pavillion ]; then echo "make build    $$(stat -c%s $(DIST_DIR)/pavillion) bytes"; fi
	UPX_FLAGS="$(UPX_FLAGS)" MINI_RUSTFLAGS="$(MINI_RUSTFLAGS)" bash scripts/mini-stamp.sh write
	@$(PRINT_ELAPSED)

# Portable AppImage (bundles WebKitGTK, W-SHIP) from the unpacked release binary. Run make build first.
appimage:
	bash packaging/linux/appimage.sh

test: PAVILLION_BUILD $(TEST_BIN)
	bash scripts/run-test.sh

# Manual sanitizer fuzz (N-2, W Lock). Not part of test or all.
fuzz-sanitize: $(LIB)
	clang -std=c11 -O1 -g -fsanitize=fuzzer,address -DLEXBOR_STATIC \
		-Icore/include -Ithird_party/lexbor/source \
		-o $(BUILD_DIR)/sanitize_fuzz tests/fuzz/sanitize_fuzz.c \
		core/src/sanitize.c core/src/css_filter.c \
		$(LEXBOR_LINK) -lm

# Integration tests against the Stalwart container (PAVILLION_IT=1).
# Skipped until M-2 (account.test) exists; for now it only checks the
# container is reachable.
# Stalwart test container (tests/stalwart/). The admin password is test-only;
# PAV_STALWART_ADMIN_PW overrides it. The container runs as the invoking user
# so build/stalwart-data stays owned by them.
PAV_STALWART_ADMIN_PW ?= pavtest-admin
STALWART_ENV = PAV_UID=$(shell id -u) PAV_GID=$(shell id -g) PAV_STALWART_ADMIN_PW='$(PAV_STALWART_ADMIN_PW)'
STALWART_COMPOSE = docker compose -f tests/stalwart/compose.yaml

it-up:
	bash tests/support/testca.sh build/stalwart-tls
	mkdir -p build/stalwart-data
	$(STALWART_ENV) $(STALWART_COMPOSE) up -d
	$(MAKE) it-seed

it-seed:
	$(STALWART_ENV) PAV_STALWART_HOST=localhost PAV_STALWART_PORT=1443 bash tests/stalwart/seed.sh

it-down:
	$(STALWART_ENV) $(STALWART_COMPOSE) down --remove-orphans || true

it-reset: it-down
	rm -rf build/stalwart-data

test-it:
	@if [ "${PAVILLION_IT}" != "1" ]; then \t	echo "set PAVILLION_IT=1 to run integration tests" >&2; \t	exit 0; \tfi
	@echo "integration tests skipped until M-2 (account.test)"

clean:
	rm -rf $(BUILD_DIR) $(MINI_CMAKE_DIR) $(DIST_DIR)
