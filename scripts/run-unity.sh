#!/usr/bin/env bash
# Run build/unity/*_test in parallel. Cache passing executables.
set -euo pipefail

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"

unity_dir="$root/build/unity"
cache="$root/build/unity-cache.txt"
counts="$root/build/unity-counts.txt"
result_dir="$root/build/unity-results"
state="$root/build/fixture-state.txt"

port=$(sed -n '1p' < "$state")
ca=$(sed -n '2p' < "$state")
httpport=$(sed -n '3p' < "$state")
base_url="https://127.0.0.1:$port"
base_http="http://127.0.0.1:$httpport"

jobs=${PAV_UNITY_JOBS:-}
if [ -z "$jobs" ]; then
  if command -v nproc >/dev/null 2>&1; then
    jobs=$(nproc)
  elif command -v sysctl >/dev/null 2>&1; then
    jobs=$(sysctl -n hw.ncpu)
  else
    jobs=4
  fi
fi

file_mtime() {
  if stat -c '%Y' "$1" >/dev/null 2>&1; then
    stat -c '%Y' "$1"
  else
    stat -f '%m' "$1"
  fi
}

newest_mtime() {
  local newest=0 t f
  if [ -d "$1" ]; then
    while IFS= read -r f; do
      t=$(file_mtime "$f")
      if [ "$t" -gt "$newest" ]; then
        newest=$t
      fi
    done <<EOF
$(find "$1" -type f)
EOF
  fi
  printf '%s\n' "$newest"
}

cache_lookup() {
  local file=$1 name=$2
  [ -f "$file" ] || return 1
  awk -F'|' -v n="$name" '$1 == n { print $2; found=1 } END { exit found ? 0 : 1 }' "$file"
}

support_mtime=$(newest_mtime "$root/tests/support")
corpus_mtime=$(newest_mtime "$root/tests/corpus")
inputs_mtime=$support_mtime
if [ "$corpus_mtime" -gt "$inputs_mtime" ]; then
  inputs_mtime=$corpus_mtime
fi

cache_mtime=0
cache_fresh=0
if [ -f "$cache" ]; then
  cache_mtime=$(file_mtime "$cache")
  if [ "$cache_mtime" -ge "$inputs_mtime" ]; then
    cache_fresh=1
  fi
fi

rm -rf "$result_dir"
mkdir -p "$result_dir" "$root/build/fixture-run"

run_one() {
  local exe=$1
  local name id rundir log rc tests fails
  name=$(basename "$exe")
  name=${name%.exe}
  id=$name
  rundir="$root/build/fixture-run/$id"
  log="$result_dir/$name.log"
  mkdir -p "$rundir"
  # Seed before the test so a 300 ms abort cannot interrupt the first worker seed.
  curl -sk --max-time 30 --cacert "$ca" -o /dev/null "$base_url/w/$id/jmap/session" >/dev/null 2>&1 || true

  set +e
  PAV_FIXTURE_URL="$base_url/w/$id" \
  PAV_FIXTURE_CA="$ca" \
  PAV_FIXTURE_HTTP="$base_http/w/$id" \
  PAV_FIXTURE_RUN="$rundir" \
  "$exe" >"$log" 2>&1
  rc=$?
  set -e

  tests=$(sed -n 's/^\([0-9][0-9]*\) Tests .*/\1/p' "$log" | tail -1)
  fails=$(sed -n 's/.*Tests \([0-9][0-9]*\) Failures.*/\1/p' "$log" | tail -1)
  tests=${tests:-0}
  fails=${fails:-0}
  if [ "$rc" -ne 0 ] && [ "$fails" -eq 0 ]; then
    fails=1
  fi
  printf '%s|%s|%s|%s\n' "$rc" "$tests" "$fails" "$(file_mtime "$exe")" > "$result_dir/$name.result"
  if [ "$rc" -ne 0 ]; then
    printf 'FAIL %s\n' "$name"
    cat "$log"
  else
    printf 'PASS %s (%s)\n' "$name" "$tests"
  fi
}

export -f run_one file_mtime
export base_url base_http ca root result_dir

to_run="$result_dir/to-run.txt"
: > "$to_run"
exe_list="$result_dir/exes.txt"
: > "$exe_list"

shopt -s nullglob
for exe in "$unity_dir"/*_test "$unity_dir"/*_test.exe; do
  [ -f "$exe" ] || continue
  printf '%s\n' "$exe" >> "$exe_list"
  name=$(basename "$exe")
  name=${name%.exe}
  mtime=$(file_mtime "$exe")
  cached=""
  if [ "$cache_fresh" -eq 1 ]; then
    cached=$(cache_lookup "$cache" "$name" || true)
  fi
  if [ -n "$cached" ] && [ "$cached" = "$mtime" ]; then
    printf 'CACHED %s\n' "$name"
    continue
  fi
  printf '%s\n' "$exe" >> "$to_run"
done
shopt -u nullglob

if [ ! -s "$exe_list" ]; then
  echo "no Unity executables in $unity_dir" >&2
  exit 1
fi

if [ -s "$to_run" ]; then
  xargs -P "$jobs" -I{} bash -c 'run_one "$1"' _ {} < "$to_run"
fi

total_tests=0
total_fails=0
failed=0
new_cache=""
new_counts=""

while IFS= read -r exe; do
  name=$(basename "$exe")
  name=${name%.exe}
  mtime=$(file_mtime "$exe")
  if [ -f "$result_dir/$name.result" ]; then
    IFS='|' read -r rc tests fails _mtime < "$result_dir/$name.result"
  else
    rc=0
    tests=$(cache_lookup "$counts" "$name" || true)
    fails=0
    if [ -z "$tests" ]; then
      echo "cache hit for $name has no stored count" >&2
      failed=1
      tests=0
    fi
  fi
  total_tests=$((total_tests + tests))
  total_fails=$((total_fails + fails))
  if [ "$rc" -ne 0 ]; then
    failed=1
  else
    new_cache="${new_cache}${name}|${mtime}"$'\n'
    new_counts="${new_counts}${name}|${tests}"$'\n'
  fi
done < "$exe_list"

printf '%s' "$new_cache" > "$cache.tmp"
mv "$cache.tmp" "$cache"
printf '%s' "$new_counts" > "$counts.tmp"
mv "$counts.tmp" "$counts"

printf '%s Tests %s Failures 0 Ignored\n' "$total_tests" "$total_fails"
if [ "$failed" -ne 0 ] || [ "$total_fails" -ne 0 ]; then
  echo "FAIL"
  exit 1
fi
echo "OK"
