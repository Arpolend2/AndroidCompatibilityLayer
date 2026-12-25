#!/usr/bin/env bash
# Builds Megler's libc.so for one ABI (tools/libc-so.py says what it is) into build/libc/<abi>/libc.so, with the NDK's
# clang and lld, again only when tools/libc-so.py or this script is newer than it.
#
#   tools/build-libc.sh [armeabi-v7a | arm64-v8a | x86_64 | x86]      (armeabi-v7a when none is named)
#
# Prints the library's path. tools/dvm-android-root.sh puts it in the Android root's lib (the system's /system/lib or
# /system/lib64), tools/build-guest.sh beside the guest test libraries (build/guest/<abi>/system).
#
# Environment: MEGLER_NDK, the NDK (C:\Users\User\Documents\android-ndk-r21e).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ABI="${1:-armeabi-v7a}"
NDK="${MEGLER_NDK:-${USERPROFILE:-$HOME}/Documents/android-ndk-r21e}"
[ -d "$NDK" ] || NDK=/c/Users/User/Documents/android-ndk-r21e
BIN="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"
case "$ABI" in
  armeabi-v7a) TRIPLE=arm-linux-androideabi; TARGET=(--target=armv7a-linux-androideabi28 -mthumb) ;;
  arm64-v8a) TRIPLE=aarch64-linux-android; TARGET=(--target=aarch64-linux-android28) ;;
  x86_64) TRIPLE=x86_64-linux-android; TARGET=(--target=x86_64-linux-android28) ;;
  x86) TRIPLE=i686-linux-android; TARGET=(--target=i686-linux-android28) ;;
  *) echo "usage: tools/build-libc.sh [armeabi-v7a | arm64-v8a | x86_64 | x86]" >&2; exit 2 ;;
esac
STUB="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/$TRIPLE/28/libc.so"
[ -f "$STUB" ] || { echo "no NDK libc.so of API level 28 at $STUB (set MEGLER_NDK)" >&2; exit 1; }
OUT="$ROOT/build/libc/$ABI"
mkdir -p "$OUT"
w() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
if [ ! -f "$OUT/libc.so" ] || [ "$ROOT/tools/libc-so.py" -nt "$OUT/libc.so" ] || [ "$ROOT/tools/libc-calls.c" -nt "$OUT/libc.so" ] ||
   [ "$0" -nt "$OUT/libc.so" ]; then
  python -I "$(w "$ROOT/tools/libc-so.py")" "$ABI" "$(w "$STUB")" "$(w "$OUT")" >&2
  # (No libraries at all: its imports, __megler_*, are the core's, bound by Megler's loader. BIND_NOW, both hash tables,
  # separate read-only and executable segments as an NDK build of the platform's makes them. tools/libc-calls.c, bionic's
  # open() and close() in C, freestanding: no stack protector, no unwind tables, nothing of a C library's; its calls of
  # libc.so's own functions direct, never through a PLT entry (-Bsymbolic-functions). It comes first in the text: libc.S
  # ends it, padded to its last page's end.)
  MSYS2_ARG_CONV_EXCL="*" "$BIN/clang.exe" "${TARGET[@]}" -shared -nostdlib -fuse-ld=lld -Wl,-soname,libc.so \
    "-Wl,--version-script=$(w "$OUT/libc.map")" -Wl,-z,now -Wl,-z,relro -Wl,--hash-style=both -Wl,-z,max-page-size=4096 \
    -Wl,--build-id=sha1 -Wl,-Bsymbolic-functions -O2 -fPIC -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-unwind-tables -fno-asynchronous-unwind-tables -o "$(w "$OUT/libc.so")" "$(w "$ROOT/tools/libc-calls.c")" \
    "$(w "$OUT/libc.S")"
fi
# And the linker, /system/bin/linker (linker64), beside it as `linker` (tools/libc-so.py's linker mode, tools/linker-calls.c):
# a library as libc.so is, which the loader maps under the linker's path.
if [ ! -f "$OUT/linker" ] || [ "$ROOT/tools/libc-so.py" -nt "$OUT/linker" ] || [ "$ROOT/tools/linker-calls.c" -nt "$OUT/linker" ] ||
   [ "$0" -nt "$OUT/linker" ]; then
  python -I "$(w "$ROOT/tools/libc-so.py")" "$ABI" linker "$(w "$OUT")" >&2
  MSYS2_ARG_CONV_EXCL="*" "$BIN/clang.exe" "${TARGET[@]}" -shared -nostdlib -fuse-ld=lld -Wl,-soname,ld-android.so \
    "-Wl,--version-script=$(w "$OUT/linker.map")" -Wl,-z,now -Wl,-z,relro -Wl,--hash-style=both -Wl,-z,max-page-size=4096 \
    -Wl,--build-id=sha1 -Wl,-Bsymbolic-functions -O2 -fPIC -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-unwind-tables -fno-asynchronous-unwind-tables -o "$(w "$OUT/linker")" "$(w "$ROOT/tools/linker-calls.c")" \
    "$(w "$OUT/linker.S")"
fi
# And libart.so, /system/lib/libart.so (lib64), beside them (tools/libc-so.py's art mode, tools/libart-calls.cpp): the JNI
# functions' stubs and tables, ART's entry points under Android 9's names, Runtime::instance_. Its C++ freestanding: no
# exceptions, no RTTI, no C++ library.
if [ ! -f "$OUT/libart.so" ] || [ "$ROOT/tools/libc-so.py" -nt "$OUT/libart.so" ] || [ "$ROOT/tools/libart-calls.cpp" -nt "$OUT/libart.so" ] ||
   [ "$0" -nt "$OUT/libart.so" ]; then
  python -I "$(w "$ROOT/tools/libc-so.py")" "$ABI" art "$(w "$OUT")" >&2
  MSYS2_ARG_CONV_EXCL="*" "$BIN/clang++.exe" "${TARGET[@]}" -shared -nostdlib -fuse-ld=lld -Wl,-soname,libart.so \
    "-Wl,--version-script=$(w "$OUT/art.map")" -Wl,-z,now -Wl,-z,relro -Wl,--hash-style=both -Wl,-z,max-page-size=4096 \
    -Wl,--build-id=sha1 -Wl,-Bsymbolic-functions -O2 -fPIC -ffreestanding -fno-builtin -fno-stack-protector -std=c++14 \
    -fno-exceptions -fno-rtti -fno-unwind-tables -fno-asynchronous-unwind-tables -o "$(w "$OUT/libart.so")" \
    "$(w "$ROOT/tools/libart-calls.cpp")" "$(w "$OUT/art.S")"
fi
echo "$OUT/libc.so"
