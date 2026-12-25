#!/bin/bash
# The iOS build of the core's tests, inside WSL (tools/ios-run-tests.sh calls it).
#   $1  the repository, as WSL sees it
#   $2  the folder for objects, in WSL's own file system (the Windows drive is slow from there)
set -e
ROOT="$1"
OUT="$2"
cd "$ROOT"
. tools/ios-env.sh
mkdir -p "$OUT/obj"
SQL=""
[ -f build/sqlite/sqlite3.c ] && SQL="-DMG_HAVE_SQLITE=1 -Ibuild/sqlite"
WEBP=""
[ -f build/webp/src/dec/webp_dec.c ] && WEBP="-DMG_HAVE_WEBP=1 -Ibuild/webp"
FLAGS_NOW="$CORE_CFLAGS $SQL $WEBP"
[ "$(cat "$OUT/flags" 2>/dev/null)" = "$FLAGS_NOW" ] || rm -f "$OUT"/obj/*.o
echo "$FLAGS_NOW" > "$OUT/flags"

compile() {
  local src="$1" kind="$2" obj="$OUT/obj/$(echo "$1" | tr '/' '_').o"
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] \
     || [ -n "$(find core/include core/src core/tests \( -name '*.h' -o -name '*.inc' \) -newer "$obj" -print -quit)" ]; then
    if [ "$kind" = asm ]; then
      "$CC" $ASM_FLAGS -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; }
    elif [ "$kind" = sys ]; then
      "$CC" $SYS_CFLAGS -O1 -g -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; }
    else
      "$CC" $CORE_CFLAGS $SQL $WEBP -O1 -g -Icore/third_party/zlib -Icore/third_party/libxaac $3 -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; }
    fi
    [ -s "$obj.log" ] && cat "$obj.log"
  fi
  return 0
}
export -f compile
export OUT CC CORE_CFLAGS SYS_CFLAGS ASM_FLAGS SQL WEBP

CORE_SRCS=$(find core/src core/tests -maxdepth 3 -name '*.c' ! -path 'core/tests/guest/*' ! -path 'core/src/host/darwin/*' | sort)
SYS_SRCS=$(find core/src/host/darwin -name '*.c' | sort)
ASM_SRCS=$(find core/src/host/darwin -name '*.S' | sort)
Z_SRCS=$(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)
FAIL=0
printf '%s\n' $CORE_SRCS | xargs -P "$JOBS" -I{} bash -c 'compile {} core ""' || FAIL=1
printf '%s\n' $SYS_SRCS | xargs -P "$JOBS" -I{} bash -c 'compile {} sys ""' || FAIL=1
printf '%s\n' $ASM_SRCS | xargs -P "$JOBS" -I{} bash -c 'compile {} asm ""' || FAIL=1
printf '%s\n' $Z_SRCS | xargs -P "$JOBS" -I{} bash -c 'compile {} core "-w"' || FAIL=1
[ "$FAIL" = 0 ] || { echo "compile failed"; exit 1; }
# (ld says, of every object, that it was built for iOS 9 and linked for 6: that is the triple's doing, docs/IOS-ABI.md; and that
# the SDK's .tbd files name the simulator. Both are left out of what is shown.)
rm -f "$OUT/mg_tests"
"$CC" $LD_FLAGS -o "$OUT/mg_tests" "$OUT"/obj/*.o 2>&1 | sed 's/ld: warning/\nld: warning/g' \
  | grep -v -e 'built for newer iOS version' -e 'built for iOS Simulator' -e 'building for iOS 6.0.0 is deprecated' -e '^ld: warning: *$' -e '^\s*$' || true
[ -f "$OUT/mg_tests" ] || { echo "link failed"; exit 1; }
# Every function the program imports must be one iOS 6 has (tools/ios6-symbols.txt, where it has been taken from a device).
python3 tools/ios-check-imports.py "$OUT/mg_tests" "$TC/nm"
"$LDID" -S"$ROOT/tools/ios.entitlements" "$OUT/mg_tests"
echo "built $OUT/mg_tests"
