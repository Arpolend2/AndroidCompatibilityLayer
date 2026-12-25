#!/usr/bin/env bash
# Builds Megler for an Android device: Megler on an older Android, running the apps that Android is too old for
# (docs/ANDROID.md).
#
#   tools/build-android.sh lib   <abi> [--api <level>]     the native library of the Android shell
#   tools/build-android.sh tests <abi> [--api <level>] [--no-run] [-- arguments for mg_tests]
#   tools/build-android.sh apk   [<abi>...] [--api <level>] [--release] [the options of tools/build-android-apk.sh]
#
#   <abi>  armeabi-v7a | arm64-v8a | x86 | x86_64
#
#   lib    build/android/<abi>/libmegler.so: the core with its POSIX host layer (MG_HOST_ANDROID: the host is an Android
#          device's own bionic, loaded by its linker, core/src/host/mg_host_android.c) and the Android shell's native half
#          (app/MeglerDroid/jni), one shared library of Android's ABI that the shell loads with System.loadLibrary.
#          It is linked with -z defs against the NDK's stubs of the OLDEST Android it is for (--api: 19, Android 4.4, for
#          the 32-bit ABIs; 21, Android 5.0, the first with 64-bit ones): a function the core calls that such a phone's
#          libc, libm, libdl, liblog, libandroid or OpenSL ES lacks stops the build here instead of the library failing to
#          load there. GNU and SysV hash tables both, no packed relocations, no ELF TLS: what Android 4.4's linker reads.
#   tests  build/android/<abi>/mg_tests: the core and its tests compiled the same way (the same MG_HOST_ANDROID, the
#          same API level's headers), linked statically against the NDK's bionic and run in WSL -- under qemu-arm
#          (armeabi-v7a) or qemu-aarch64 (arm64-v8a), as they are on x86_64 -- on the guest test libraries of the ABI
#          (build/guest/<abi>, tools/build-guest.sh <abi>; MEGLER_GUEST for another folder).
#   apk    the library of each ABI named (else armeabi-v7a and arm64-v8a, the ABIs whose Android roots are made), packed
#          with the shell's Java half and the ABI's Android root into build/android/MeglerDroid-<abi>.apk, one package
#          an ABI with everything in it -- Google's apps and Android's Settings as Megler's Windows package has them
#          too -- by tools/build-android-apk.sh (--no-webview, --no-root, --no-google, --bitgapps... : see there).
#
# Environment:
#   MEGLER_NDK     the NDK (C:\Users\User\Documents\android-ndk-r21e): its sysroot's headers, API stubs, static bionic
#   MEGLER_LLVM    LLVM's bin: clang, ld.lld, llvm-nm (C:\Program Files\LLVM\bin)
#   MEGLER_JOBS    compilers at once (12)
#   MEGLER_CFLAGS  more flags for the compiler (their objects are kept apart)
#   MEGLER_SQLITE  a folder with sqlite3.c (build/sqlite, tools/sqlite-fetch.sh); MEGLER_WEBP the same for libwebp
#   MEGLER_GUEST   the guest test libraries' folder for `tests` (build/guest/<abi>)
#   MEGLER_ANDROID_SYSTEM  for `tests`: a folder in WSL with an Android's own system/bin/linker[64] and system/lib[64]
#                  (out of an emulator's system.img: 7z x system.img system/bin/linker64 'system/lib64/*'). The tests
#                  are then linked as a phone's program is, against that API level's stubs, and run on that Android's
#                  own linker and bionic under qemu (-L), as libmegler.so runs on a phone, rather than on the NDK's
#                  static libc
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WHAT="${1:-}"
shift || true
ABIS=()
API=""
RUN=1
RELEASE=0
APK_ARGS=()
EXTRA=()
while [ $# -gt 0 ]; do
  case "$1" in
    --api) API="$2"; shift ;;
    --no-run) RUN=0 ;;
    --release) RELEASE=1 ;;
    --no-webview|--no-root|--no-google|--no-settings|--no-demo|--debuggable) APK_ARGS+=("$1") ;;
    --bitgapps|--gms|--play-store|--microg) APK_ARGS+=("$1" "$2"); shift ;;
    --) shift; EXTRA=("$@"); break ;;
    armeabi-v7a|arm64-v8a|x86|x86_64) ABIS+=("$1") ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
case "$WHAT" in
  lib|tests) [ ${#ABIS[@]} = 1 ] || { echo "usage: tools/build-android.sh $WHAT <abi> [--api N]" >&2; exit 2; } ;;
  apk) [ ${#ABIS[@]} -gt 0 ] || ABIS=(armeabi-v7a arm64-v8a) ;;
  *) echo "usage: tools/build-android.sh lib|tests|apk ... (see the head of this file)" >&2; exit 2 ;;
esac

if [ "$WHAT" = apk ]; then
  for abi in "${ABIS[@]}"; do
    bash "$0" lib "$abi" ${API:+--api "$API"}
  done
  args=("${ABIS[@]}" ${APK_ARGS[@]+"${APK_ARGS[@]}"})
  [ "$RELEASE" = 1 ] && args+=(--release)
  exec bash "$ROOT/tools/build-android-apk.sh" "${args[@]}"
fi

ABI="${ABIS[0]}"
NDK="${MEGLER_NDK:-/c/Users/User/Documents/android-ndk-r21e}"
LLVM="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}"
JOBS="${MEGLER_JOBS:-12}"
SYSROOT="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot"
[ -d "$SYSROOT/usr/include" ] || { echo "no NDK sysroot at $SYSROOT (set MEGLER_NDK)" >&2; exit 1; }
[ -x "$LLVM/clang.exe" ] || { echo "no clang in $LLVM (set MEGLER_LLVM)" >&2; exit 1; }

# Each ABI's triple, its folder in the sysroot, compiler-rt's name for it, its own flags, and the oldest Android it runs on.
case "$ABI" in
  armeabi-v7a)
    TRIPLE=armv7a-linux-androideabi; LIBTRIPLE=arm-linux-androideabi; RT=arm; MIN_API=19
    # Thumb-2 and NEON as the phone's build (the core's stubs keep d16-d31, arm/mg_stubs_blob.h); softfp, Android's own
    # convention, so that the core calls the device's libc and libm as they are. The few functions the Thumb-2 JIT calls
    # with floats in VFP registers say so themselves (MG_VFP_CC, mg_base.h).
    ARCH_FLAGS=(-mthumb -march=armv7-a -mfpu=neon -mfloat-abi=softfp)
    QEMU=qemu-arm ;;
  arm64-v8a)
    TRIPLE=aarch64-linux-android; LIBTRIPLE=aarch64-linux-android; RT=aarch64; MIN_API=21
    # (NDK r21e's compiler-rt has no __aarch64_ldadd4_acq_rel and its kin, which clang's outline atomics call.)
    ARCH_FLAGS=(-mno-outline-atomics)
    QEMU=qemu-aarch64 ;;
  x86)
    TRIPLE=i686-linux-android; LIBTRIPLE=i686-linux-android; RT=i686; MIN_API=19
    ARCH_FLAGS=(-mstackrealign)
    QEMU="" ;;
  x86_64)
    TRIPLE=x86_64-linux-android; LIBTRIPLE=x86_64-linux-android; RT=x86_64; MIN_API=21
    ARCH_FLAGS=()
    QEMU="" ;;
esac
API="${API:-$MIN_API}"
[ "$API" -ge "$MIN_API" ] || { echo "$ABI has no Android before API $MIN_API" >&2; exit 2; }
LIBDIR="$SYSROOT/usr/lib/$LIBTRIPLE/$API"
[ -d "$LIBDIR" ] || { echo "the NDK has no API $API for $ABI ($LIBDIR)" >&2; exit 1; }
BUILTINS="$(ls "$NDK"/toolchains/llvm/prebuilt/windows-x86_64/lib64/clang/*/lib/linux/libclang_rt.builtins-$RT-android.a 2>/dev/null | head -1)"
[ -f "$BUILTINS" ] || { echo "no compiler-rt builtins for $RT in $NDK" >&2; exit 1; }

OUT="$ROOT/build/android/$ABI"
# (MEGLER_CFLAGS, more flags for the compiler -- such as -DMG_TEST_PROCESS_LOCKS, the file locks of a kernel before
# 3.15 on any kernel -- build in a folder of their own.)
OBJ="$OUT/obj-$WHAT-$API${MEGLER_CFLAGS:+-$(printf %s "$MEGLER_CFLAGS" | md5sum | cut -c1-8)}"
mkdir -p "$OBJ"
cd "$ROOT"
unset MSYS2_ARG_CONV_EXCL

OPT=()
SQLITE="${MEGLER_SQLITE:-$ROOT/build/sqlite}"
WEBP="${MEGLER_WEBP:-$ROOT/build/webp}"
[ -f "$SQLITE/sqlite3.c" ] && OPT+=(-DMG_HAVE_SQLITE=1 "-I$(cygpath -m "$SQLITE")")
[ -f "$WEBP/src/dec/webp_dec.c" ] && OPT+=(-DMG_HAVE_WEBP=1 "-I$(cygpath -m "$WEBP")")

# The core's flags are the arm64 tests' (tools/build-tests.sh arm64: the core and its POSIX host on bionic), for the API
# level of the oldest device. -fPIC for the shared library (Android 6 refuses text relocations, 4.4 warns), emulated TLS
# (Android's linker has ELF TLS from API 29 alone: the host layer's thread-locals the patched guest code reads are found
# another way there, mg_host_android.c).
FLAGS=(--target=$TRIPLE$API "--sysroot=$SYSROOT" "${ARCH_FLAGS[@]}" -std=gnu11 -O2 -g -fPIC -femulated-tls
  -fno-omit-frame-pointer -ffunction-sections -fdata-sections
  -D_GNU_SOURCE -DMG_HOST_ANDROID=1 -Icore/include -Icore/third_party/zlib -Icore/third_party/libxaac "${OPT[@]}"
  -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Wno-format-truncation
  -Wno-unknown-warning-option -Werror=implicit-function-declaration -Werror=int-conversion
  -Werror=incompatible-function-pointer-types -Werror=unguarded-availability -Werror=partial-availability)
# (A function the headers of API $API mark as newer, __INTRODUCED_IN, is an error rather than a weak reference: the
# host layer looks such functions up itself where it can use them, mg_host_android.c's later().)
# (clang turns a strcpy whose end is then used into stpcpy, which bionic has from API 21.)
[ "$API" -lt 21 ] && FLAGS+=(-fno-builtin-stpcpy)
[ "$WHAT" = lib ] && FLAGS+=(-fvisibility=hidden)
# shellcheck disable=SC2206
[ -n "${MEGLER_CFLAGS:-}" ] && FLAGS+=($MEGLER_CFLAGS)

mapfile -t SRCS < <(find core/src core/tests -maxdepth 3 -name '*.c' ! -path 'core/tests/guest/*' ! -path 'core/src/host/win32/*' \
                     ! -name 'mg_tests_main.c' | sort)
[ "$WHAT" = tests ] && SRCS+=(core/tests/mg_tests_main.c)
[ "$WHAT" = lib ] && [ -d app/MeglerDroid/jni ] && mapfile -t -O "${#SRCS[@]}" SRCS < <(find app/MeglerDroid/jni -name '*.c' | sort)
mapfile -t ZSRCS < <(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)

[ "$(cat "$OBJ/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || rm -f "$OBJ/"*.o
echo "${FLAGS[*]}" > "$OBJ/flags"
HDIRS=(core/include core/src core/tests)
[ -d app/MeglerDroid/jni ] && HDIRS+=(app/MeglerDroid/jni)
newest_header="$(find "${HDIRS[@]}" \( -name '*.h' -o -name '*.inc' \) | xargs ls -t | head -1)"
compile() {
  local src="$1" extra="$2" obj="$OBJ/$(echo "$1" | tr '/' '_').o"
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] || [ "$newest_header" -nt "$obj" ] \
     || { [ "$src" = core/src/sqlite/mg_sqlite3.c ] && [ -f "$SQLITE/sqlite3.c" ] && [ "$SQLITE/sqlite3.c" -nt "$obj" ]; }; then
    "$LLVM/clang.exe" "${FLAGS[@]}" $extra -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log" >&2; rm -f "$obj"; echo "FAILED: $src" >&2; return 1; }
  fi
}
for s in "${SRCS[@]}"; do
  compile "$s" "" &
  while [ "$(jobs -r | wc -l)" -ge "$JOBS" ]; do sleep 0.1; done
done
for s in "${ZSRCS[@]}"; do
  compile "$s" "-w" &
  while [ "$(jobs -r | wc -l)" -ge "$JOBS" ]; do sleep 0.1; done
done
wait
missing=0
for s in "${SRCS[@]}" "${ZSRCS[@]}"; do
  [ -f "$OBJ/$(echo "$s" | tr '/' '_').o" ] || { echo "not compiled: $s" >&2; missing=1; }
done
[ "$missing" = 0 ] || exit 1
for o in "$OBJ/"*.o; do printf '"%s"\n' "$(cygpath -m "$o")"; done > "$OBJ/objects.rsp"

if [ "$WHAT" = lib ]; then
  LIB="$OUT/libmegler.so"
  # -z defs: every name must be found in the stubs of API $API. What the shell uses beyond the C library: liblog
  # (logcat), libandroid (ANativeWindow, API 9), libjnigraphics (AndroidBitmap, API 8), OpenSL ES (API 9), libEGL.
  "$LLVM/ld.lld.exe" -shared -soname libmegler.so -o "$LIB" "$LIBDIR/crtbegin_so.o" "@$(cygpath -m "$OBJ/objects.rsp")" \
    "$BUILTINS" -L"$LIBDIR" -lc -lm -ldl -llog -landroid -ljnigraphics -lOpenSLES "$LIBDIR/crtend_so.o" \
    -z defs -z noexecstack -z relro -z now --hash-style=both --pack-dyn-relocs=none -z max-page-size=4096 \
    --exclude-libs=ALL --gc-sections --build-id=sha1
  # What Android $API's linker must find: each imported name in a library of that API (ld.lld checked), and nothing of
  # ELF TLS, which the linker of an Android before 10 refuses.
  if "$LLVM/llvm-objdump.exe" -p "$LIB" | grep -q '^ *TLS '; then echo "$LIB has a TLS segment, which Android before 10 cannot load" >&2; exit 1; fi
  echo "built $LIB ($(stat -c %s "$LIB") bytes, for Android API $API and later)"
  exit 0
fi

# MARK: tests
PROG="$OUT/mg_tests"
if [ -n "${MEGLER_ANDROID_SYSTEM:-}" ]; then
  # A phone's program: position independent, its imports bound by that Android's linker to its own libraries.
  "$LLVM/clang.exe" --target=$TRIPLE$API "--sysroot=$SYSROOT" "${ARCH_FLAGS[@]}" -pie -nostdlib -fuse-ld=lld -Wl,-z,max-page-size=4096 \
    -Wl,--hash-style=both -Wl,--pack-dyn-relocs=none -o "$PROG" "$LIBDIR/crtbegin_dynamic.o" "@$(cygpath -m "$OBJ/objects.rsp")" "$BUILTINS" \
    -L"$LIBDIR" -lc -lm -ldl -llog "$LIBDIR/crtend_android.o"
  QEMU="${QEMU:-env} -L $MEGLER_ANDROID_SYSTEM"
  [ "$QEMU" = "env -L $MEGLER_ANDROID_SYSTEM" ] && { echo "MEGLER_ANDROID_SYSTEM needs qemu: an ARM ABI" >&2; exit 2; }
else
  "$LLVM/clang.exe" --target=$TRIPLE$API "--sysroot=$SYSROOT" "${ARCH_FLAGS[@]}" -static -nostdlib -fuse-ld=lld -Wl,-z,max-page-size=4096 \
    -o "$PROG" "$LIBDIR/crtbegin_static.o" "@$(cygpath -m "$OBJ/objects.rsp")" \
    -Wl,--start-group "$LIBDIR/libm.a" "$LIBDIR/libdl.a" "$BUILTINS" "$LIBDIR/libc.a" -Wl,--end-group "$LIBDIR/crtend_android.o"
fi
echo "built $PROG"
[ "$RUN" = 1 ] || exit 0
GUEST="${MEGLER_GUEST:-$ROOT/build/guest/$ABI}"
[ -f "$GUEST/libt_basic.so" ] || bash "$ROOT/tools/build-guest.sh" "$ABI" > /dev/null
WIN2WSL() { local p; p="$(cygpath -m "$1")"; echo "/mnt/$(echo "${p:0:1}" | tr 'A-Z' 'a-z')${p:2}"; }
WB="${MEGLER_WSL_BUILD:-~/megler-build}-android-$ABI"
DVM=""
[ -d "$GUEST/../armeabi-v7a/dvm" ] && DVM="--dvm '$(WIN2WSL "$GUEST/../armeabi-v7a/dvm")'"
# (On a terminal of its own, script(1)'s: bionic's stdout to a pipe is written in blocks, and a run that ends badly would
# take its last lines with it. MG_TESTS_ONLY passes through: only those groups.)
RUN_CMD="${QEMU:+$QEMU }./mg_tests '$(WIN2WSL "$GUEST")' $WB/scratch $DVM ${EXTRA[*]:-}"
MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash -c "mkdir -p $WB && cp '$(WIN2WSL "$PROG")' $WB/mg_tests && rm -rf $WB/scratch && cd $WB && MG_TESTS_ONLY='${MG_TESTS_ONLY:-}' script -qefc \"$RUN_CMD\" /dev/null"
