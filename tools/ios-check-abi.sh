#!/bin/bash
# The core's calls into iOS, checked for what the two calling conventions lay out differently
# (tools/ios-check-abi.py says how). Run inside WSL from the repository:
#   bash tools/ios-check-abi.sh [folder for the IR, in WSL's own file system]
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$HOME/megler-ios-build/ir}"
cd "$ROOT"
. tools/ios-env.sh
mkdir -p "$OUT"
SQL=""
[ -f build/sqlite/sqlite3.c ] && SQL="-DMG_HAVE_SQLITE=1 -Ibuild/sqlite"
WEBP=""
[ -f build/webp/src/dec/webp_dec.c ] && WEBP="-DMG_HAVE_WEBP=1 -Ibuild/webp"
# (With SQLite or without, with the WebP decoder or without, is a matter of flags, which no IR file remembers.)
[ "$(cat "$OUT/flags" 2>/dev/null)" = "$CORE_CFLAGS $SQL $WEBP" ] || rm -f "$OUT"/*.ll
echo "$CORE_CFLAGS $SQL $WEBP" > "$OUT/flags"
ir() {
  local src="$1" out="$OUT/$(echo "$1" | tr '/' '_').ll"
  if [ ! -f "$out" ] || [ "$src" -nt "$out" ] || [ -n "$(find core/include core/src core/tests -name '*.h' -newer "$out" -print -quit)" ]; then
    "$CC" $CORE_CFLAGS $SQL $WEBP -O1 -Icore/third_party/zlib -Icore/third_party/libxaac -w -S -emit-llvm -c "$src" -o "$out"
  fi
}
export -f ir
export OUT CC CORE_CFLAGS SQL WEBP
find core/src core/tests core/third_party/zlib -maxdepth 3 -name '*.c' ! -path 'core/tests/guest/*' ! -path 'core/src/host/darwin/*' ! -name 'gz*.c' \
  | sort | xargs -P 8 -I{} bash -c 'ir {}'
python3 tools/ios-check-abi.py "$OUT" tools/ios-check-abi.allowed
