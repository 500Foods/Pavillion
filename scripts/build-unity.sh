#!/usr/bin/env bash
# Build one Unity executable per tests/unity/src/*_test.c into build/unity/.
set -euo pipefail

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"
export PKG_CONFIG_PATH="${HOME}/.local/lib/pkgconfig:${PKG_CONFIG_PATH:-}"

build="$root/build"
out="$build/unity"
obj="$build/unity-obj"
unity_dir="$root/tests/unity/framework/src"
src_dir="$root/tests/unity/src"
lib="$build/libpavillion_core.a"
lexbor_a="$build/lexbor/liblexbor_static.a"

mkdir -p "$out" "$obj"

uname_s=$(uname -s)
cc=${CC:-cc}
cflags="-std=c11 -Wall -Wextra -Wpedantic -Werror -pthread -DUNITY_INCLUDE_DOUBLE"
cflags="$cflags -Icore/include -Icore/src -I$unity_dir -I$src_dir"
cflags="$cflags -DLEXBOR_STATIC -Ithird_party/lexbor/source"
if [ "$uname_s" = Linux ]; then
  cflags="$cflags -Icore/platform"
fi
cflags="$cflags ${CFLAGS:-}"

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

compile_one() {
  local src=$1 dest=$2
  # shellcheck disable=SC2086
  $cc $cflags -c -o "$dest" "$src"
}

compile_one "$src_dir/harness.c" "$obj/harness.o"
compile_one "$unity_dir/unity.c" "$obj/unity.o"
platform_obj=""
if [ "$uname_s" = Linux ]; then
  compile_one "$root/core/platform/fake/fake.c" "$obj/fake.o"
  platform_obj="$obj/fake.o"
fi

lexbor_link=""
if [ "$uname_s" = Darwin ]; then
  lexbor_link="-Wl,-force_load,$lexbor_a"
else
  lexbor_link="-Wl,--whole-archive $lexbor_a -Wl,--no-whole-archive"
fi

libs="-lm -ljansson -lsqlite3"
if [ "$uname_s" = Linux ] || [ "$uname_s" = Darwin ]; then
  libs="$libs -lresolv"
fi
case "${OS:-}" in
  Windows_NT) libs="$libs -ldnsapi -liconv" ;;
esac
if [ "$uname_s" = Darwin ]; then
  libs="$libs -liconv"
fi
libs="$libs $(pkg-config --libs libsecret-1 2>/dev/null || true)"
libs="$libs $(pkg-config --libs libcurl 2>/dev/null || true)"
libs="$libs $(pkg-config --libs dbus-1 2>/dev/null || true)"
libs="$libs $(pkg-config --libs gmime-3.0)"
if [ "${OS:-}" != Windows_NT ]; then
  gmime_lib=$(pkg-config --variable=libdir gmime-3.0 2>/dev/null || true)
  if [ -n "$gmime_lib" ]; then
    libs="$libs -Wl,-rpath,$gmime_lib"
  fi
fi
if [ -f "$root/core/platform/stronghold/target/release/libpav_stronghold.a" ]; then
  libs="$libs $root/core/platform/stronghold/target/release/libpav_stronghold.a -ldl -lm"
fi
libs="$libs ${LDFLAGS:-}"

link_one() {
  local src=$1
  local name dest
  name=$(basename "$src" .c)
  dest="$out/$name"
  compile_one "$src" "$obj/$name.o"
  # shellcheck disable=SC2086
  $cc -std=c11 -pthread -o "$dest" "$obj/$name.o" "$obj/harness.o" "$obj/unity.o" \
    $platform_obj "$lib" $lexbor_link $libs
}

export -f compile_one link_one
export cc cflags obj out platform_obj lib lexbor_link libs

# Link in parallel. harness.o and unity.o are already built.
find "$src_dir" -maxdepth 1 -name '*_test.c' | sort | \
  xargs -P "$jobs" -I{} bash -c 'link_one "$1"' _ {}

echo "Unity executables: $(find "$out" -maxdepth 1 -type f | wc -l | tr -d ' ')"
