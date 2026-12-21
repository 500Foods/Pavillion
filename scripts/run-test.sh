#!/usr/bin/env bash
# Run the full test suite with the JMAP fixture server.
set -euo pipefail

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)

bash scripts/run-fixture.sh start
trap 'bash scripts/run-fixture.sh stop' EXIT

state="$root/build/fixture-state.txt"
port=$(sed -n '1p' < "$state")
ca=$(sed -n '2p' < "$state")
httpport=$(sed -n '3p' < "$state")

PAV_FIXTURE_URL="https://127.0.0.1:$port" \
PAV_FIXTURE_CA="$ca" \
PAV_FIXTURE_HTTP="http://127.0.0.1:$httpport" \
"$root/build/core_test"

# Stronghold wrapper (K Lock: work factor 0, old snapshots re-saved). One
# thread: the tests set the library-wide work factor.
# windows-core sets RUSTUP_TOOLCHAIN=1.99.1. Rust 1.100 aborts these tests
# at startup on Windows (0xc0000005). Do not point cargo at /ucrt64/bin:
# that rustc is 1.100 as well.
if command -v cargo >/dev/null 2>&1; then
    (cd "$root/core/platform/stronghold" && cargo test --release --quiet -- --test-threads=1)
fi

# cd rather than --prefix: Windows npm ignores --prefix for install.
(cd "$root/ui" && npm install && npm test)
