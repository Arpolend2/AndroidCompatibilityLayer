#!/usr/bin/env bash
# Builds the guest test libraries (core/tests/guest/*.c) as real Android
# shared objects of one ABI, into build/guest/<abi>.
#
#   tools/build-guest.sh [armeabi-v7a | arm64-v8a | x86_64 | x86]
#
# armeabi-v7a unless another is named: the phone's, which the tests run under
# qemu-arm and the phone's package carries. The others are desktop Windows'
# (docs/DESKTOP.md), whose tests run them natively: x86_64 on this PC and on
# Linux x86_64 (tools/build-tests.sh linux64).
#
# clang and ld.lld from an LLVM install do it; no NDK is involved. The sources
# declare what they use from Android themselves (core/tests/guest/t_abi.h has
# what differs between the ABIs), and the "system libraries" they are linked
# against are empty stand-ins made here, which is all a linker needs to record
# DT_NEEDED: the loader binds the imports by name at run time.
#
# Libraries, to cover what real ones differ in:
#   libt_basic.so      both hash tables, stack protector, initial-exec TLS; Thumb-2 on armeabi-v7a. On the x86s its
#                      thread-local accesses go through the thread pointer read as bionic's __get_tls() reads it,
#                      `mov %fs:0` (-mno-tls-direct-seg-refs), which the loader redirects (x86/mg_patch_x86.c)
#   libt_basic_arm.so  armeabi-v7a only: the same source in ARM mode, GNU hash only, packed (APS2) and RELR relocations
#   libt_basic_packed.so  the other ABIs: the same source with GNU hash only, packed (APS2) and RELR relocations and
#                      global-dynamic TLS -- the loader's paths libt_basic_arm.so takes on ARM, here on RELA (and x86's REL)
#   libt_dep.so        needs libt_basic.so: its calls go through a PLT
#   libt_jni.so        native methods of a class the Dalvik runtime's tests have in DEX
#   libt_art.so        a protector's view of libart.so, as AppGuard (Ark ReCode's) has it: ART 9's entry points found in
#                      the file maps names, art::DexFileLoader::OpenCommon hooked inline, enciphered DEX files deciphered
#                      there (t_art.cpp, C++ with ART's signatures)
#   libt_xposed.so     stands in for Aliucord's libaliuhook.so: XposedBridge's natives by their JNI names, a JNI_OnLoad
#                      that fails (t_xposed.c); the runtime loads it without the one and answers the others itself
#   libt_onload.so, libt_onload_dep.so
#                      a library without a JNI_OnLoad and the one it needs, which has it, as Microsoft OneDrive's
#                      libcore.so and libQt.so (t_onload.c): Java loads the first, and the second's JNI_OnLoad is run
#   libt_svc.so, libt_svc_diag.so, libt_svc_arm.so
#                      armeabi-v7a: direct ARM EABI system calls (t_svc.c), Thumb and ARM; arm64-v8a: libt_svc.so and
#                      libt_svc_diag.so, svc 0 led out to the core, and left traps by the flag trap-svc
#   libt_x18.so, libt_x18_plain.so
#                      arm64-v8a only: code that uses x18 as a register of its own (t_x18.c), in every form; the tests
#                      load the first with x18 made virtual (arm64/mg_x18_arm64.c), the second without, as the reference
#   libt_eglswap.so    DAVA's render loop on a SurfaceView's window (t_eglswap.c): its surface made current once on a
#                      render thread that swaps on and on, as World of Tanks Blitz draws
#   libt_aaudio.so     AAudio looked up by name
#   libt_text.so       code and read-only data of many pages, shared by its copies in two scopes and filled as they are
#                      touched (t_text.c): 96 functions a page each, 128 KB of read-only data, patched sites far into it
#   libt_go.so         one of Go's by its build ID note: a goroutine's stack in its heap given back with madvise by
#                      number, and the reservations Go's runtime makes for its heap as it starts (t_go.c); on x86, whose
#                      own system calls (int 0x80) are not led out to the core, only the reservations are tried
#   libt_sealed.so     x86_64 and x86 only: code it unpacks as it runs, two pages of its .text enciphered in the file and
#                      deciphered in place, as a protection's loader does (t_sealed.c)
#   system/libc.so     the system's libc.so (tools/build-libc.sh), which the tests load as the Android root's
#   libt_sqlite.so     SQLite as an app carries it (Signal's SQLCipher, Telegram's): the amalgamation of build/sqlite with
#                      its own unix VFS over the layer's file calls, and a driver of it (t_sqlite.c). The one library
#                      here the NDK builds, against bionic's own headers as an app's is: where there is no NDK it is not
#                      built, and the tests say that they leave it out
#   libt_same.so, libt_user.so, and in runtime/ another libt_same.so and libt_ruser.so:
#                      two libraries of one name, the app's and the runtime's, and one
#                      of each kind that needs "libt_same.so" (t_same.c, t_user.c)
#   libt_weakdef.so, libt_weakglob.so, libt_weaksib.so, libt_weakuse.so, libt_weakroot.so
#                      weak imports bound where bionic binds them -- the global group, the root's closure -- and 0
#                      elsewhere, a variable of their name in an unrelated library included (t_weak.c)
# and an app: native-test.apk, a NativeActivity "game" (t_native.c) with a
# manifest and an asset, put together by tools/make-test-apk.py, its library in
# lib/<abi>/; and unity-test.apk, a Unity "game" of four libraries (t_unity.c)
# for the Unity driver (mg_tests --unity).
# And the demo, megler-demo.apk (t_demo.c): the app the package carries for a
# first look at the picture, touch and sound on a phone.
#
# Where armeabi-v7a's go is where they always went: build/guest/armeabi-v7a, the
# stand-ins in build/guest/stubs, the apps' libraries in build/guest/apk and the
# demo in build/guest/demo. Another ABI's stand-ins, apps' libraries and demo go
# into a folder of its name in each of those.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LLVM="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}"
CLANG="$LLVM/clang.exe"
[ -f "$CLANG" ] || { echo "no clang at $CLANG (set MEGLER_LLVM)" >&2; exit 1; }
ABI="${1:-armeabi-v7a}"
SRC="$ROOT/core/tests/guest"
OUT="$ROOT/build/guest/$ABI"
w() { cygpath -w "$1"; }
export MSYS2_ARG_CONV_EXCL="*"

# THUMB: how the libraries are built, Thumb-2 on armeabi-v7a; TLS_IE: libt_basic.so's initial-exec thread-local accesses.
case "$ABI" in
  armeabi-v7a)
    TARGET=(--target=armv7a-linux-androideabi29 -march=armv7-a -mfloat-abi=softfp -mfpu=neon)
    THUMB=(-mthumb)
    TLS_IE=(-ftls-model=initial-exec)
    STUBS="$ROOT/build/guest/stubs"
    APKLIBS="$ROOT/build/guest/apk"
    DEMO="$ROOT/build/guest/demo"
    ;;
  arm64-v8a|x86_64|x86)
    case "$ABI" in
      # (Atomics inline, as an NDK build has them: clang's default calls __aarch64_ldadd4_acq_rel and its kin, which an
      # NDK build links in from compiler-rt and which -nostdlib leaves an import that no library provides.)
      arm64-v8a) TARGET=(--target=aarch64-linux-android29 -mno-outline-atomics); TLS_IE=(-ftls-model=initial-exec) ;;
      x86_64) TARGET=(--target=x86_64-linux-android29); TLS_IE=(-ftls-model=initial-exec -mno-tls-direct-seg-refs) ;;
      x86) TARGET=(--target=i686-linux-android29); TLS_IE=(-ftls-model=initial-exec -mno-tls-direct-seg-refs) ;;
    esac
    THUMB=()
    STUBS="$ROOT/build/guest/stubs/$ABI"
    APKLIBS="$ROOT/build/guest/apk/$ABI"
    DEMO="$ROOT/build/guest/demo/$ABI"
    ;;
  *) echo "usage: tools/build-guest.sh [armeabi-v7a | arm64-v8a | x86_64 | x86]" >&2; exit 2 ;;
esac
mkdir -p "$OUT" "$STUBS"

COMMON=("${TARGET[@]}" -O2 -fPIC -shared -nostdlib -fuse-ld=lld -fno-unwind-tables -fno-asynchronous-unwind-tables
        -fvisibility=default -Wall -Wno-incompatible-library-redeclaration -Wno-builtin-requires-header
        -Wl,-z,relro -Wl,-z,now -Wl,-z,max-page-size=4096 -Wl,--no-rosegment)

echo "int megler_stub;" > "$STUBS/empty.c"
for lib in c m dl log android EGL GLESv2 OpenSLES; do
  "$CLANG" "${TARGET[@]}" -shared -nostdlib -fuse-ld=lld "-Wl,-soname,lib$lib.so" -o "$(w "$STUBS/lib$lib.so")" "$(w "$STUBS/empty.c")"
done
SYS=("-L$(w "$STUBS")" -lc -lm -ldl -llog)

"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -fstack-protector-strong "${TLS_IE[@]}" -Wl,--hash-style=both \
  -Wl,-soname,libt_basic.so -o "$(w "$OUT/libt_basic.so")" "$(w "$SRC/t_basic.c")" "${SYS[@]}"
if [ "$ABI" = armeabi-v7a ]; then
  "$CLANG" "${COMMON[@]}" -marm -ftls-model=global-dynamic -Wl,--hash-style=gnu -Wl,--pack-dyn-relocs=android+relr \
    -Wl,-soname,libt_basic_arm.so -o "$(w "$OUT/libt_basic_arm.so")" "$(w "$SRC/t_basic.c")" "${SYS[@]}"
else
  "$CLANG" "${COMMON[@]}" -ftls-model=global-dynamic -Wl,--hash-style=gnu -Wl,--pack-dyn-relocs=android+relr \
    -Wl,-soname,libt_basic_packed.so -o "$(w "$OUT/libt_basic_packed.so")" "$(w "$SRC/t_basic.c")" "${SYS[@]}"
fi
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both \
  -Wl,-soname,libt_dep.so -o "$(w "$OUT/libt_dep.so")" "$(w "$SRC/t_dep.c")" "-L$(w "$OUT")" -lt_basic "${SYS[@]}"
# Native methods for the Dalvik runtime's tests: softfp on armeabi-v7a, as an app's library is.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both   -Wl,-soname,libt_jni.so -o "$(w "$OUT/libt_jni.so")" "$(w "$SRC/t_jni.c")" "${SYS[@]}"
# And one that stands in for Aliucord's libaliuhook.so: loaded without its JNI_OnLoad, its natives the runtime's own.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both   -Wl,-soname,libt_xposed.so -o "$(w "$OUT/libt_xposed.so")" "$(w "$SRC/t_xposed.c")" "${SYS[@]}"
# And a protector's hooks on libart.so (t_art.cpp): C++ with ART's signatures, freestanding, no C++ library.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -std=c++17 -fno-exceptions -fno-rtti -ffreestanding -Wl,--hash-style=both   -Wl,-soname,libt_art.so -o "$(w "$OUT/libt_art.so")" "$(w "$SRC/t_art.cpp")" "${SYS[@]}"
# And a pair like Microsoft OneDrive's libcore.so and libQt.so: the one Java loads has no JNI_OnLoad, the one it needs has.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -DDEP -Wl,-soname,libt_onload_dep.so -o "$(w "$OUT/libt_onload_dep.so")" "$(w "$SRC/t_onload.c")" "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_onload.so -o "$(w "$OUT/libt_onload.so")" "$(w "$SRC/t_onload.c")" "-L$(w "$OUT")" -lt_onload_dep "${SYS[@]}"
if [ "$ABI" = armeabi-v7a ]; then
  "$CLANG" "${COMMON[@]}" -mthumb -Wl,--hash-style=both   -Wl,-soname,libt_svc.so -o "$(w "$OUT/libt_svc.so")" "$(w "$SRC/t_svc.c")" "${SYS[@]}"
  "$CLANG" "${COMMON[@]}" -mthumb -Wl,--hash-style=both   -Wl,-soname,libt_svc_diag.so -o "$(w "$OUT/libt_svc_diag.so")" "$(w "$SRC/t_svc.c")" "${SYS[@]}"
  "$CLANG" "${COMMON[@]}" -marm -Wl,--hash-style=both   -Wl,-soname,libt_svc_arm.so -o "$(w "$OUT/libt_svc_arm.so")" "$(w "$SRC/t_svc.c")" "${SYS[@]}"
  "$CLANG" "${COMMON[@]}" -marm -Wl,--hash-style=both   -Wl,-soname,libt_pristine.so -o "$(w "$OUT/libt_pristine.so")" "$(w "$SRC/t_pristine.c")" "${SYS[@]}"
elif [ "$ABI" = arm64-v8a ]; then
  # ARM64's svc 0 led out to the core through pieces of island (arm64/mg_patch_arm64.c), and the flag trap-svc's traps.
  "$CLANG" "${COMMON[@]}" -Wl,--hash-style=both   -Wl,-soname,libt_svc.so -o "$(w "$OUT/libt_svc.so")" "$(w "$SRC/t_svc.c")" "${SYS[@]}"
  "$CLANG" "${COMMON[@]}" -Wl,--hash-style=both   -Wl,-soname,libt_svc_diag.so -o "$(w "$OUT/libt_svc_diag.so")" "$(w "$SRC/t_svc.c")" "${SYS[@]}"
  # Code that uses x18 as a register (arm64/mg_x18_arm64.c, the virtual x18): one copy loaded with it made, one without.
  for name in t_x18 t_x18_plain; do
    "$CLANG" "${COMMON[@]}" -Wl,--hash-style=both -Wl,-soname,lib$name.so -o "$(w "$OUT/lib$name.so")" "$(w "$SRC/t_x18.c")" "${SYS[@]}"
  done
fi
# What a library's glGetString is told of the graphics processor (core/src/ndk/mg_gpuname.c): one source twice, an app's
# library and one named as the WebView's Chromium is, which is told the host's name of it.
for name in t_gpuname webviewchromium_t; do
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,lib$name.so -o "$(w "$OUT/lib$name.so")" "$(w "$SRC/t_gpuname.c")" \
    "${SYS[@]}" -lGLESv2
done
# DAVA's render loop on a SurfaceView's window (World of Tanks Blitz): its surface made current once on a render thread
# that swaps on and on, a loader thread's shared context beside it (t_eglswap.c; core/tests/mg_gl_tests.c, test_dava_window).
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_eglswap.so -o "$(w "$OUT/libt_eglswap.so")" "$(w "$SRC/t_eglswap.c")" \
  "${SYS[@]}" -lEGL -lGLESv2
# AAudio looked up by name, as an app that decodes its own sound does (core/src/ndk/mg_aaudio.c).
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both   -Wl,-soname,libt_aaudio.so -o "$(w "$OUT/libt_aaudio.so")" "$(w "$SRC/t_aaudio.c")" "${SYS[@]}"
# One of Go's, by its build ID note: a goroutine's stack in its heap given back by number (bionic/mg_libc_mem.c, madvise),
# and its runtime's reservations for its heap.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_go.so -o "$(w "$OUT/libt_go.so")" "$(w "$SRC/t_go.c")" "${SYS[@]}"
if [ "$ABI" = armeabi-v7a ]; then
  # The same again, which the tests load with no island taken to be in reach (mg_patch_set_far_only): the ARM sites of a
  # library of Go's larger than a branch reaches.
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_go_far.so -o "$(w "$OUT/libt_go_far.so")" "$(w "$SRC/t_go.c")" "${SYS[@]}"
  # And t_text.c's Thumb reads of the thread pointer so: any library's, made traps (arm/mg_patch.c, trap_tp_read).
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_text_far.so -o "$(w "$OUT/libt_text_far.so")" "$(w "$SRC/t_text.c")" "${SYS[@]}"
fi
# Code and read-only data of many pages, which copies in two scopes share and whose pages are filled as they are touched
# (ld/mg_ld_text.c): a call through 96 functions a page each, 128 KB of read-only data, patched sites far into its code.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_text.so -o "$(w "$OUT/libt_text.so")" "$(w "$SRC/t_text.c")" "${SYS[@]}"
# The same linked for 16 KB pages, as the NDK's libc++_shared.so has been since r27: its read-only data a segment of its own
# first, its code 16 KB further on, pages of no segment's between them in the span its copies share (t_text16k.c).
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,-z,max-page-size=16384 -Wl,--rosegment -Wl,--hash-style=both \
  -Wl,-soname,libt_text16k.so -o "$(w "$OUT/libt_text16k.so")" "$(w "$SRC/t_text16k.c")" "${SYS[@]}"
if [ "$ABI" = x86_64 ] || [ "$ABI" = x86 ]; then
  # Code the library unpacks as it runs (x86/mg_patch_x86.c): two pages of its .text enciphered in the file, deciphered in
  # place between two mprotects, and a read of the stack guard written into anonymous memory (t_sealed.c).
  "$CLANG" "${COMMON[@]}" -fno-stack-protector -Wl,--hash-style=both -Wl,-soname,libt_sealed.so -o "$(w "$OUT/libt_sealed.so")" "$(w "$SRC/t_sealed.c")" "${SYS[@]}"
fi
# Imports nothing provides, which the loader names as it loads them: a few, and more than its line has room for.
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_unres.so -o "$(w "$OUT/libt_unres.so")" "$(w "$SRC/t_unres.c")" "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -DMANY -Wl,-soname,libt_unres_many.so -o "$(w "$OUT/libt_unres_many.so")" "$(w "$SRC/t_unres.c")" "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_gecko_crash.so \
  -o "$(w "$OUT/libt_gecko_crash.so")" "$(w "$SRC/t_gecko_crash.c")" "${SYS[@]}"
for fixture in provider before sibling after strong root flag_child flag_global flag_after; do
  EXTRA=()
  case "$fixture" in
    provider) EXTRA=(-DSCOPE_PROVIDER) ;;
    strong) EXTRA=(-DSCOPE_STRONG) ;;
    root) EXTRA=(-DSCOPE_ROOT "-L$(w "$OUT")" -Wl,--no-as-needed -lt_scope_provider -lt_scope_sibling) ;;
    flag_child|flag_after) EXTRA=(-DSCOPE_FLAG_PROBE) ;;
    flag_global) EXTRA=(-DSCOPE_FLAG_GLOBAL "-L$(w "$OUT")" -Wl,-z,global,--no-as-needed -lt_scope_flag_child) ;;
  esac
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both "-Wl,-soname,libt_scope_$fixture.so" \
    -o "$(w "$OUT/libt_scope_$fixture.so")" "$(w "$SRC/t_weak_scope.c")" "${EXTRA[@]}"
done
for fixture in libt_gpu_name libwebviewchromium_t_gpu_name; do
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both "-Wl,-soname,$fixture.so" \
    -o "$(w "$OUT/$fixture.so")" "$(w "$SRC/t_gpu_name.c")" "${SYS[@]}" -lEGL -lGLESv2
done
for fixture in provider own consumer; do
  EXTRA=()
  case "$fixture" in
    own) EXTRA=("-L$(w "$OUT")" -Wl,--no-as-needed -lt_onload_provider) ;;
    consumer) EXTRA=(-DONLOAD_CONSUMER "-L$(w "$OUT")" -lt_onload_provider) ;;
  esac
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both "-Wl,-soname,libt_onload_$fixture.so" \
    -o "$(w "$OUT/libt_onload_$fixture.so")" "$(w "$SRC/t_onload_scope.c")" "${EXTRA[@]}"
done
if [ "$ABI" != arm64-v8a ]; then  # The ARM64 compiler uses TLSDESC rather than __tls_get_addr.
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -ftls-model=global-dynamic -Wl,--hash-style=both \
    -Wl,-soname,libt_dynamic_tls.so -o "$(w "$OUT/libt_dynamic_tls.so")" "$(w "$SRC/t_dynamic_tls.c")" "${SYS[@]}"
fi

# Weak imports looked up where bionic looks (t_weak.c): a variable of their name in a library outside their groups (folly's
# sdallocx in React Native's), the global group, a sibling in the root's closure.
for part in DEF:weakdef GLOB:weakglob SIB:weaksib USE:weakuse; do
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both "-D${part%%:*}" "-Wl,-soname,libt_${part#*:}.so" \
    -o "$(w "$OUT/libt_${part#*:}.so")" "$(w "$SRC/t_weak.c")" "${SYS[@]}"
done
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_weakroot.so -o "$(w "$OUT/libt_weakroot.so")" \
  "$(w "$SRC/t_weak.c")" "-L$(w "$OUT")" -lt_weaksib -lt_weakuse "${SYS[@]}"

# The system's libc.so (tools/build-libc.sh), in system/ beside the libraries: the tests load it as the Android root's,
# and every guest library's imports of the C library are bound to it as an app's are (ld/mg_ld.c, "the system's libc.so").
mkdir -p "$OUT/system"
if LIBC=$(bash "$ROOT/tools/build-libc.sh" "$ABI" 2>/dev/null); then
  cmp -s "$LIBC" "$OUT/system/libc.so" || cp "$LIBC" "$OUT/system/libc.so"
  # (And the linker beside it, mapped as /system/bin/linker with it: ld/mg_ld.c, "the system's libc.so".)
  LINKER="$(dirname "$LIBC")/linker"
  [ -f "$LINKER" ] && { cmp -s "$LINKER" "$OUT/system/linker" || cp "$LINKER" "$OUT/system/linker"; }
  # (And libart.so, the runtime's, mapped as /system/lib/libart.so with them: its JNI tables, ART's entry points.)
  ART="$(dirname "$LIBC")/libart.so"
  [ -f "$ART" ] && { cmp -s "$ART" "$OUT/system/libart.so" || cp "$ART" "$OUT/system/libart.so"; }
else
  echo "(no libc.so of the system's own for $ABI: tools/build-libc.sh could not build it -- the tests bind the C library to the core)" >&2
  rm -f "$OUT/system/libc.so"
fi
# What an app finds of that libc.so (t_libc.c), linked against it where it was built, so that its imports carry Android's
# versions (LIBC, LIBC_N, LIBC_O, LIBC_P) as an NDK build's do.
LIBC_DIR="$OUT/system"
[ -f "$LIBC_DIR/libc.so" ] || LIBC_DIR="$STUBS"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_libc.so -o "$(w "$OUT/libt_libc.so")" \
  "$(w "$SRC/t_libc.c")" "-L$(w "$LIBC_DIR")" "${SYS[@]}"
# SQLite itself with its unix VFS (os_unix.c: pread and pwrite, fsync, ftruncate, fcntl's locks, the mapped -shm file of
# a write-ahead log), and what drives it in the tests (t_sqlite.c). The NDK's clang and sysroot build it, as they build
# an app's; made again only when it is older than what it is made of -- the amalgamation takes the longest of all here.
NDK="${MEGLER_NDK:-${USERPROFILE:-}/Documents/android-ndk-r21e}"
NDKCC="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
SQLITE="$ROOT/build/sqlite"
case "$ABI" in
  armeabi-v7a) NDKT=(--target=armv7a-linux-androideabi21 -mthumb) ;;
  arm64-v8a) NDKT=(--target=aarch64-linux-android21) ;;
  x86_64) NDKT=(--target=x86_64-linux-android21) ;;
  *) NDKT=(--target=i686-linux-android21) ;;
esac
if [ ! -f "$NDKCC" ] || [ ! -f "$SQLITE/sqlite3.c" ]; then
  echo "(libt_sqlite.so is not built: it takes the NDK at $NDK (MEGLER_NDK) and build/sqlite/sqlite3.c)"
elif [ ! -f "$OUT/libt_sqlite.so" ] || [ "$SRC/t_sqlite.c" -nt "$OUT/libt_sqlite.so" ] || [ "$SQLITE/sqlite3.c" -nt "$OUT/libt_sqlite.so" ]; then
  "$NDKCC" "${NDKT[@]}" -O2 -fPIC -shared -Wl,-soname,libt_sqlite.so -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -DUSE_PREAD64 -DHAVE_USLEEP=1 -DHAVE_FDATASYNC=1 "-I$(w "$SQLITE")" -o "$(w "$OUT/libt_sqlite.so")" "$(w "$SRC/t_sqlite.c")" "$(w "$SQLITE/sqlite3.c")"
fi

# C++ exceptions from one library caught in another through libc.so's unwinder (t_cxx.cpp, bionic/mg_unwind.c): the NDK's
# libc++abi and libc++ linked into libt_cxx.so and exported, as libc++_shared.so has them, with no unwinder of its own --
# its _Unwind_* are imports, as Microsoft Office's libraries' are -- and libt_cxx_user.so, which needs it. Not armeabi-v7a,
# whose exceptions go by ARM's own tables.
NDKCXX="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe"
if [ "$ABI" != armeabi-v7a ] && [ -f "$NDKCXX" ]; then
  case "$ABI" in arm64-v8a) RT=aarch64; TRIPLE=aarch64-linux-android ;; x86_64) RT=x86_64; TRIPLE=x86_64-linux-android ;; *) RT=i686; TRIPLE=i686-linux-android ;; esac
  CXXLIBS="$NDK/sources/cxx-stl/llvm-libc++/libs/$ABI"
  CRT="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/$TRIPLE/21"
  RTLIB="$(ls "$NDK"/toolchains/llvm/prebuilt/windows-x86_64/lib64/clang/*/lib/linux/libclang_rt.builtins-$RT-android.a | head -1)"
  CXXFLAGS=("${NDKT[@]}" -O2 -fPIC -shared -nostdlib -fuse-ld=lld -fexceptions -frtti -Wl,-z,max-page-size=4096)
  "$NDKCXX" "${CXXFLAGS[@]}" -Wl,-soname,libt_cxx.so -o "$(w "$OUT/libt_cxx.so")" "$(w "$CRT/crtbegin_so.o")" "$(w "$SRC/t_cxx.cpp")" \
    "$(w "$CXXLIBS/libc++_static.a")" "$(w "$CXXLIBS/libc++abi.a")" "$(w "$RTLIB")" "${SYS[@]}" "$(w "$CRT/crtend_so.o")"
  "$NDKCXX" "${CXXFLAGS[@]}" -DUSER -Wl,-soname,libt_cxx_user.so -o "$(w "$OUT/libt_cxx_user.so")" "$(w "$CRT/crtbegin_so.o")" "$(w "$SRC/t_cxx.cpp")" \
    "-L$(w "$OUT")" -lt_cxx "${SYS[@]}" "$(w "$CRT/crtend_so.o")"
elif [ "$ABI" != armeabi-v7a ]; then
  echo "(libt_cxx.so and libt_cxx_user.so are not built: they take the NDK's clang++ at $NDKCXX)"
fi

# One file name twice: the app's, and the one that stands for a library of the Android root's.
mkdir -p "$OUT/runtime"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -DWHICH=1 -Wl,-soname,libt_same.so -o "$(w "$OUT/libt_same.so")" "$(w "$SRC/t_same.c")" "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -DWHICH=2 -Wl,-soname,libt_same.so -o "$(w "$OUT/runtime/libt_same.so")" "$(w "$SRC/t_same.c")" "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libt_user.so -o "$(w "$OUT/libt_user.so")" "$(w "$SRC/t_user.c")" "-L$(w "$OUT")" -lt_same "${SYS[@]}"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -DRUNTIME -Wl,-soname,libt_ruser.so -o "$(w "$OUT/runtime/libt_ruser.so")" "$(w "$SRC/t_user.c")" "-L$(w "$OUT/runtime")" -lt_same "${SYS[@]}"

# (The APK's libraries in lib/<abi>/: make-test-apk.py's own default is armeabi-v7a's.)
APKABI=()
[ "$ABI" = armeabi-v7a ] || APKABI=(--abi "$ABI")
mkdir -p "$APKLIBS"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both   -Wl,-soname,libnative-test.so -o "$(w "$APKLIBS/libnative-test.so")" "$(w "$SRC/t_native.c")" "${SYS[@]}" -landroid -lEGL -lGLESv2 -lOpenSLES
python "$(w "$ROOT/tools/make-test-apk.py")" "$(w "$OUT/native-test.apk")" --package org.megler.test.native --label "Megler Native Test"   --lib-name native-test --lib "$(w "$APKLIBS/libnative-test.so")" --asset "hello.txt=hello asset" ${APKABI[@]+"${APKABI[@]}"}
# A Unity "game" (t_unity.c) for the Unity driver: Unity's loader and engine, and a library that keeps its JavaVM as
# Firebase's C++ App does and is loaded by System.load through the driver's JNI, and one whose JNI_OnLoad answers a bad version.
UNITY="$APKLIBS/unity"
mkdir -p "$UNITY"

for spec in MAIN:main ENGINE:unity FIREBASE:t_unity_fb BAD:t_unity_bad; do
  kind="${spec%%:*}"
  name="${spec#*:}"
  "$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both "-D$kind" "-Wl,-soname,lib$name.so" -o "$(w "$UNITY/lib$name.so")" "$(w "$SRC/t_unity.c")" "${SYS[@]}"
done
python "$(w "$ROOT/tools/make-test-apk.py")" "$(w "$OUT/unity-test.apk")" --package org.megler.test.unity --label "Megler Unity Test" --landscape --lib-name main \
  --lib "$(w "$UNITY/libmain.so")" --lib "$(w "$UNITY/libunity.so")" --lib "$(w "$UNITY/libt_unity_fb.so")" --lib "$(w "$UNITY/libt_unity_bad.so")" ${APKABI[@]+"${APKABI[@]}"}

mkdir -p "$DEMO"
"$CLANG" "${COMMON[@]}" ${THUMB[@]+"${THUMB[@]}"} -Wl,--hash-style=both -Wl,-soname,libmegler-demo.so -o "$(w "$APKLIBS/libmegler-demo.so")" "$(w "$SRC/t_demo.c")" "${SYS[@]}" -landroid -lEGL -lGLESv2 -lOpenSLES
python "$(w "$ROOT/tools/make-test-apk.py")" "$(w "$DEMO/megler-demo.apk")" --package org.megler.demo --label "Megler Demo" --lib-name megler-demo --lib "$(w "$APKLIBS/libmegler-demo.so")" ${APKABI[@]+"${APKABI[@]}"}

ls -la "$OUT" "$DEMO"
