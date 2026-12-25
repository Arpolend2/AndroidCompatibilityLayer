#!/bin/bash
# Android 9's runtime, ART (libart.so), compiled with an Android NDK for plain 32-bit ARMv7-A, the way
# tools/android9-natives.sh compiles libcore's native half: into build/android9/lib-art (docs/ART-PLAN.md).
#
#   tools/android9-art.sh [clean]          (from Git Bash; after tools/android9-sources.sh,
#                                           tools/android9-art-sources.sh and tools/android9-natives.sh)
#
# What is built:
#
#   libdexfile.so  art/libdexfile, its own library as on Android (libartbase has a function of the same name)
#   libopenjdkjvm.so  art/openjdkjvm: the JVM_* functions libcore's libopenjdk.so imports, which under Megler's own
#                  runtime the layer answers (dvm/mg_dvm_jvm.c) and under ART are ART's
#   libart.so      art/runtime (libart_defaults), with these linked in whole as Soong links them or as archives:
#                    libartbase   art/libartbase
#                    sigchain     tools/android9-art/sigchain.cc: libsigchain's three functions for a library (Android's
#                                 interposes sigaction in the main executable); ART's handlers kept, and run by
#                                 MeglerHandleFault for a fault Megler's layer hands on (linked as its object, not as an
#                                 archive, which --exclude-libs would hide that export of)
#                    libziparchive, libutils (FileMap), libcutils (what ART calls of it), liblz4, libbase
#                    art-stubs    tools/android9-art/stubs.cc: libnativeloader and libnativebridge (dlopen alone, no
#                                 bridge), libmetricslogger and libtombstoned_client (nothing); backtrace.cc with
#                                 libbacktrace's BacktraceMap.cpp: the maps, no unwinding (stack dumps say so)
#                  It needs only the system's libc, libm, libdl, liblog and libz, which Megler's layer stands in for,
#                  and libnativehelper.so from tools/android9-natives.sh.
#
# The flags are ART's own (art/build/Android.bp's art_defaults and art/build/art.go's globalFlags and deviceFlags
# for a device), with these choices: -O2 for -O3, no -ggdb3, read barriers on (Baker, the CC collector, Android 9's
# default), the boot image's base address Android's (0x70000000; relocated when that is taken).
set -euo pipefail

SELF="$0"
A=build/android9/aosp
OBJ=build/android9/obj-art
LIB=build/android9/lib-art
NATIVES=build/android9/lib
UNSTRIPPED=$OBJ/unstripped
SHIM=tools/android9-natives
HERE=tools/android9-art
NDK="${MEGLER_NDK:-/c/Users/User/Documents/android-ndk-r21e}"
HOST="${MEGLER_NDK_HOST:-windows-x86_64}"
JOBS="${MEGLER_JOBS:-8}"
TC="$NDK/toolchains/llvm/prebuilt/$HOST"
EXE=""; case "$HOST" in windows-*) EXE=".exe" ;; esac
CC="$TC/bin/clang$EXE"
CXX="$TC/bin/clang++$EXE"
AR="$TC/bin/llvm-ar$EXE"
STRIP="$TC/bin/llvm-strip$EXE"
READELF="$TC/bin/llvm-readelf$EXE"
PY="${MEGLER_PYTHON:-python}"

ARCH=(--target=armv7a-linux-androideabi28 -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mthumb)
COMPILER_RT=(-lunwind -lcompiler_rt-extras -lgcc_real)

die() { echo "android9-art: $*" >&2; exit 1; }
[ -x "$CC" ] || die "no clang at $CC (set MEGLER_NDK to an Android NDK r21)"
[ -f "$A/art/runtime/Android.bp" ] || die "no $A/art: run tools/android9-art-sources.sh first"
[ -f "$NATIVES/libnativehelper.so" ] || die "no $NATIVES/libnativehelper.so: run tools/android9-natives.sh first"
[ -f build/android9/obj/base/libbase.a ] || die "no libbase.a: run tools/android9-natives.sh first"

if [ "${1:-}" = clean ]; then rm -rf "$OBJ" "$LIB"; echo "removed $OBJ and $LIB"; exit 0; fi
mkdir -p "$OBJ/bp" "$OBJ/gen" "$LIB" "$UNSTRIPPED"
# Megler's changes to ART's sources (each made once; tools/android9-art/patch-art.py says what they are).
"${MEGLER_PYTHON:-python3}" -I "$HERE/patch-art.py" "$(cygpath -m "$A/art" 2>/dev/null || echo "$A/art")" || die "patching ART's sources failed"

# bp FILE MODULE PROPERTY: art/build/Android.bp is read with every ART file, for art_defaults.
bp() {
  local merged="$OBJ/bp/$(echo "$1" | tr '/' '_')"
  case "$1" in art/*) cat "$A/art/build/Android.bp" "$A/$1" > "$merged" ;; *) cp "$A/$1" "$merged" ;; esac
  "$PY" "$SHIM/bp.py" "$merged" "$2" "$3" arm | tr -d '\r'
}

# ------------------------------------------------------------------ flags

GLOBAL=(-DANDROID -D_USING_LIBCXX -DNDEBUG -UDEBUG -O2 -fPIC -fno-exceptions -fno-strict-aliasing -ffunction-sections -fdata-sections
        -fno-short-enums -funwind-tables -fstack-protector-strong -fomit-frame-pointer -D_FORTIFY_SOURCE=2 -Wa,--noexecstack)
GLOBAL_C=(-std=gnu99)
GLOBAL_CXX=(-std=gnu++17 -fvisibility-inlines-hidden)
MOD_AS_EXTRA=()
QUIET=(-Wno-everything -Werror=implicit-function-declaration -Werror=int-conversion -Werror=return-type)

# art.go's globalFlags and deviceFlags, and art_defaults' own (less warnings and -ggdb3).
# No read barrier: ART's collector is CMS, which does not move objects (Android 9's own is concurrent copying, which
# does, and needs a read barrier at every reference load). Megler's natives keep ART's objects by handles that outlive a
# call (artvm/mg_artvm.c), and with copying one was seen at an object's old address (Object.identityHashCode aborted on
# its forwarding address); CMS is also cheaper for the interpreter, with no barrier on each load. Android 7's default.
ART_DEFS=(-DART_TARGET -DART_TARGET_ANDROID -DART_DEFAULT_GC_TYPE_IS_CMS -DIMT_SIZE=43
          -DART_DEFAULT_COMPACT_DEX_LEVEL=fast
          -DART_STACK_OVERFLOW_GAP_arm=16384 -DART_STACK_OVERFLOW_GAP_arm64=8192 -DART_STACK_OVERFLOW_GAP_mips=16384
          -DART_STACK_OVERFLOW_GAP_mips64=16384 -DART_STACK_OVERFLOW_GAP_x86=8192 -DART_STACK_OVERFLOW_GAP_x86_64=8192
          -DUSE_D8_DESUGAR=1 -DART_FRAME_SIZE_LIMIT=1736 -DART_BASE_ADDRESS=0x70000000
          -DART_BASE_ADDRESS_MIN_DELTA=-0x1000000 -DART_BASE_ADDRESS_MAX_DELTA=0x1000000
          -D_LIBCPP_ENABLE_THREAD_SAFETY_ANNOTATIONS -fno-rtti -fvisibility=protected -fstrict-aliasing)

S=$A/system/core
INCLUDES=(-I$A/art/runtime -I$A/art/libartbase -I$A/art/libdexfile -I$A/art/cmdline -I$A/art/sigchainlib
          -I$A/art/runtime/generated -I$OBJ/gen/include -I$HERE/include
          -I$A/libnativehelper/include_jni -I$A/libnativehelper/include -I$A/libnativehelper/header_only_include
          -I$A/libnativehelper/platform_include
          -I$S/base/include -I$S/liblog/include -I$S/libcutils/include -I$S/libutils/include -I$S/libsystem/include
          -I$S/libziparchive/include -I$S/libbacktrace/include -I$S/libnativebridge/include
          -I$S/libnativeloader/include -I$S/libprocessgroup/include -I$S/libmetricslogger/include
          -I$S/libunwindstack/include -I$S/debuggerd/tombstoned/include -I$S/debuggerd/include -I$S/debuggerd/common/include
          -I$A/external/lz4/lib -I$A/external/zlib -I$A/external/icu/icu4c/source/common)

# ------------------------------------------------------------------ compiling

# objects MODULE: compiles SRCS with MOD_FLAGS after the global ones; leaves $OBJ/MODULE/objects.rsp.
objects() {
  local name="$1" dir="$OBJ/$1" src rel obj n failed=0
  mkdir -p "$dir"
  printf '%s\n' "${ARCH[@]}" "${GLOBAL[@]}" "${GLOBAL_C[@]}" "${MOD_FLAGS[@]}" "${INCLUDES[@]}" "${QUIET[@]}" -MMD > "$dir/c.rsp.new"
  printf '%s\n' "${ARCH[@]}" "${GLOBAL[@]}" "${GLOBAL_CXX[@]}" "${MOD_FLAGS[@]}" "${INCLUDES[@]}" "${QUIET[@]}" -MMD > "$dir/cxx.rsp.new"
  printf '%s\n' "${ARCH[@]}" "${GLOBAL[@]}" "${MOD_FLAGS[@]}" "${MOD_AS_EXTRA[@]}" "${INCLUDES[@]}" "${QUIET[@]}" > "$dir/as.rsp.new"
  for k in c cxx as; do
    if ! cmp -s "$dir/$k.rsp.new" "$dir/$k.rsp"; then rm -rf "$dir/o"; fi
    mv "$dir/$k.rsp.new" "$dir/$k.rsp"
  done
  : > "$dir/todo.c"; : > "$dir/todo.cxx"; : > "$dir/todo.as"; : > "$dir/objects.rsp"; : > "$dir/compile.log"
  : > "$dir/pairs"
  for src in "${SRCS[@]}"; do
    [ -f "$src" ] || die "$name: no source $src"
    rel="${src#$A/}"; rel="${rel#$OBJ/}"; obj="$dir/o/${rel%.*}.o"
    mkdir -p "$(dirname "$obj")"
    echo "$obj" >> "$dir/objects.rsp"
    echo "$src $obj" >> "$dir/pairs"
  done
  # (What is out of date by its source or by a header it includes: the compiler's dependency files, -MMD.)
  while read -r src obj; do
    case "$src" in
      *.c) echo "$src -o $obj" >> "$dir/todo.c" ;;
      *.S) echo "$src -o $obj" >> "$dir/todo.as" ;;
      *) echo "$src -o $obj" >> "$dir/todo.cxx" ;;
    esac
  done < <("${MEGLER_PYTHON:-python3}" "$(dirname "$0")/android9-art/stale.py" < "$dir/pairs" | tr -d '\r')
  n=$(cat "$dir/todo.c" "$dir/todo.cxx" "$dir/todo.as" | wc -l)
  [ "$n" = 0 ] && { echo "    $name: up to date (${#SRCS[@]} sources)"; return 0; }
  echo "    $name: compiling $n of ${#SRCS[@]}"
  xargs -r -P "$JOBS" -L 1 "$CC" "@$dir/c.rsp" -c < "$dir/todo.c" >> "$dir/compile.log" 2>&1 || failed=1
  xargs -r -P "$JOBS" -L 1 "$CXX" "@$dir/cxx.rsp" -c < "$dir/todo.cxx" >> "$dir/compile.log" 2>&1 || failed=1
  xargs -r -P "$JOBS" -L 1 "$CC" "@$dir/as.rsp" -c < "$dir/todo.as" >> "$dir/compile.log" 2>&1 || failed=1
  if [ "$failed" = 1 ]; then
    echo "android9-art: $name did not compile; the first errors (all of it: $dir/compile.log):" >&2
    grep -E "error:|fatal error:" "$dir/compile.log" | sort -u | head -40 >&2
    exit 1
  fi
}

archive() { rm -f "$OBJ/$1/lib$1.a"; "$AR" rcs "$OBJ/$1/lib$1.a" "@$OBJ/$1/objects.rsp" || die "$1: llvm-ar failed"; }

# gensrcs: art/tools/generate_operator_out.py over each header, as the gensrcs modules do.
operator_srcs() {   # operator_srcs BPFILE MODULE DIR: prints the generated sources' paths
  local h out
  bp "$1" "$2" srcs | while read -r h; do
    out="$OBJ/gen/$2/${h%.h}_operator_out.cc"
    mkdir -p "$(dirname "$out")"
    if [ ! -f "$out" ] || [ "$A/$3/$h" -nt "$out" ]; then
      "$PY" "$A/art/tools/generate_operator_out.py" "$A/$3" "$A/$3/$h" > "$out.part" || die "generate_operator_out failed on $3/$h"
      mv "$out.part" "$out"
    fi
    echo "$out"
  done
}

# ------------------------------------------------------------------ the modules

echo "=== platform pieces ==="
SRCS=($A/external/lz4/lib/lz4.c $A/external/lz4/lib/lz4hc.c $A/external/lz4/lib/lz4frame.c $A/external/lz4/lib/xxhash.c)
MOD_FLAGS=(); objects lz4; archive lz4

SRCS=($S/libziparchive/zip_archive.cc $S/libziparchive/zip_archive_stream_entry.cc $S/libziparchive/zip_writer.cc)
MOD_FLAGS=(-DZLIB_CONST -D_FILE_OFFSET_BITS=64); objects ziparchive; archive ziparchive

SRCS=($S/libutils/FileMap.cpp)
MOD_FLAGS=(); objects utils; archive utils

SRCS=($S/libcutils/properties.cpp $S/libcutils/trace-dev.cpp $S/libcutils/ashmem-dev.cpp $S/libcutils/sched_policy.cpp
      $S/libcutils/threads.cpp $S/libcutils/native_handle.cpp $S/libcutils/sockets.cpp $S/libcutils/socket_local_client_unix.cpp
      $S/libcutils/socket_local_server_unix.cpp $S/libcutils/socket_inaddr_any_server_unix.cpp $S/libcutils/socket_network_client_unix.cpp
      $S/libcutils/sockets_unix.cpp $S/libcutils/android_get_control_file.cpp $S/libcutils/fs.cpp $S/libcutils/multiuser.cpp)
MOD_FLAGS=(-D_GNU_SOURCE); objects cutils; archive cutils

SRCS=($HERE/stubs.cc $HERE/backtrace.cc $S/libbacktrace/BacktraceMap.cpp)
MOD_FLAGS=("${ART_DEFS[@]}"); objects art-stubs; archive art-stubs

SRCS=($HERE/sigchain.cc)
MOD_FLAGS=("${ART_DEFS[@]}"); objects sigchain; archive sigchain

echo "=== libartbase ==="
mapfile -t SRCS < <(bp art/libartbase/Android.bp libartbase_defaults srcs | sed "s|^|$A/art/libartbase/|")
mapfile -t -O "${#SRCS[@]}" SRCS < <(operator_srcs art/libartbase/Android.bp art_libartbase_operator_srcs art/libartbase)
MOD_FLAGS=("${ART_DEFS[@]}"); objects artbase; archive artbase

echo "=== libdexfile ==="
mapfile -t SRCS < <(bp art/libdexfile/Android.bp libdexfile_defaults srcs | sed "s|^|$A/art/libdexfile/|")
mapfile -t -O "${#SRCS[@]}" SRCS < <(operator_srcs art/libdexfile/Android.bp dexfile_operator_srcs art/libdexfile)
MOD_FLAGS=("${ART_DEFS[@]}"); objects dexfile; archive dexfile

echo "=== libopenjdkjvm ==="
SRCS=($A/art/openjdkjvm/OpenjdkJvm.cc)
MOD_FLAGS=("${ART_DEFS[@]}"); objects openjdkjvm

echo "=== libart ==="
mapfile -t SRCS < <(bp art/runtime/Android.bp libart_defaults srcs | sed "s|^|$A/art/runtime/|")
mapfile -t -O "${#SRCS[@]}" SRCS < <(operator_srcs art/runtime/Android.bp art_operator_srcs art/runtime)
# Android 9 assembles ART's ARM assembly with GNU as (libart_defaults: arch.arm.clang_asflags), for adrl and the like.
MOD_AS_EXTRA=(-no-integrated-as)
MOD_FLAGS=("${ART_DEFS[@]}" -DBUILDING_LIBART=1); objects art; MOD_AS_EXTRA=()

# ------------------------------------------------------------------ linking

LDFLAGS=(-shared -fuse-ld=lld -nodefaultlibs -Wl,--no-undefined -Wl,--gc-sections -Wl,-z,relro -Wl,-z,now
         -Wl,-z,noexecstack -Wl,-z,max-page-size=4096 -Wl,--hash-style=both -Wl,--pack-dyn-relocs=none
         -Wl,--build-id=sha1 -Wl,--exclude-libs,ALL)
# liblog and libdl: what ART links against is a stub of the NDK's names and the platform's few (tools/android9-natives/stub.py).
STUBS=$OBJ/stubs
mkdir -p "$STUBS"
SYSLIB="$TC/sysroot/usr/lib/arm-linux-androideabi/28"
for l in liblog libdl; do
  "$TC/bin/llvm-nm$EXE" -D --defined-only "$SYSLIB/$l.so" | tr -d '\r' > "$STUBS/$l.ndk.txt"
  "$PY" "$SHIM/stub.py" "$STUBS/$l.S" --arch arm --nm "$STUBS/$l.ndk.txt" --names "$HERE/$l-platform.syms" || die "stub.py failed for $l.so"
  "$CC" "${ARCH[@]}" -shared -nostdlib -fuse-ld=lld "-Wl,-soname,$l.so" -o "$STUBS/$l.so" "$STUBS/$l.S" || die "$l.so: the stub did not link"
done

# link_so SONAME OBJECTS-MODULE ARCHIVES-AND-LIBRARIES...: a shared library, stripped into $LIB.
link_so() {
  local so="$1" module="$2" out="$UNSTRIPPED/$1"
  shift 2
  echo "=== linking $so ==="
  "$CXX" "${ARCH[@]}" "${LDFLAGS[@]}" "-Wl,-soname,$so" -o "$out" "@$OBJ/$module/objects.rsp" "$@" \
      -lc++_static -lc++abi "${COMPILER_RT[@]}" -L"$STUBS" -L"$LIB" -L"$NATIVES" -llog -lz -lc -lm -ldl \
      > "$OBJ/link-$so.log" 2>&1 || {
    echo "android9-art: $so did not link (all of it: $OBJ/link-$so.log):" >&2
    grep -o "undefined symbol: .*" "$OBJ/link-$so.log" | sort | uniq -c | sort -rn | head -60 >&2
    grep -v "undefined symbol\|>>> " "$OBJ/link-$so.log" | cut -c1-240 | head -10 >&2
    exit 1
  }
  "$STRIP" --strip-all --keep-section=.ARM.attributes -o "$LIB/$so" "$out" || die "$so: llvm-strip failed"
  echo "    $so: $(stat -c%s "$LIB/$so") bytes; needs $("$READELF" -d "$LIB/$so" | tr -d '\r' | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | tr '\n' ' ')"
}

# libdexfile.so as Android has it (its shared_libs: liblog libbase libz libutils, the last two linked in here).
link_so libdexfile.so dexfile "$OBJ/ziparchive/libziparchive.a" "$OBJ/utils/libutils.a" build/android9/obj/base/libbase.a
# libart.so: libartbase whole, as libart's whole_static_libs has it; libdexfile.so beside it.
# libartbase's objects themselves, not its archive: --exclude-libs would hide what an archive gives, and dex2oat
# (libdex2oat.so below) calls libartbase through libart.so, as Android 9's own libart.so exports it.
link_so libart.so art "@$OBJ/artbase/objects.rsp" \
    "$OBJ/ziparchive/libziparchive.a" "$OBJ/utils/libutils.a" "$OBJ/cutils/libcutils.a" "$OBJ/lz4/liblz4.a" \
    "@$OBJ/sigchain/objects.rsp" "$OBJ/art-stubs/libart-stubs.a" build/android9/obj/base/libbase.a \
    -ldexfile -lnativehelper
# libopenjdkjvm.so: the JVM_* functions libcore's libopenjdk.so imports, ART's own (art/openjdkjvm), on libart.so.
link_so libopenjdkjvm.so openjdkjvm build/android9/obj/base/libbase.a -lart -lnativehelper

# ------------------------------------------------------------------ dex2oat (the boot image)
#
# libdex2oat.so: ART's ahead-of-time compiler, dex2oat, as a library Megler's loader loads (mg_tests --dex2oat,
# core/tests/mg_art_mode.c; tools/android9-art-image.sh makes the boot image with it): Android 9's dex2oat binary,
# libart-compiler, libart-dexlayout, libart-dex2oat and libvixl-arm in one, on libart.so and libdexfile.so. Its main is
# MeglerDex2oat (patch-art.py, "dex2oatmain"); it compiles ARM code with ART's implicit null and stack checks, faults its
# fault manager turns into exceptions (Megler's layer hands them on: sigchain.cc, MeglerHandleFault);
# no liblzma ("xzheaders": mini debug info is not made) and no libcrypto (tools/android9-art/sha1.cc: the build ID's SHA-1).
# MEGLER_NO_DEX2OAT=1 skips it.
if [ "${MEGLER_NO_DEX2OAT:-}" != 1 ]; then
  CODEGEN=(-DART_ENABLE_CODEGEN_arm)
  INCLUDES+=(-I$A/art/compiler -I$A/art/disassembler -I$A/art/dexlayout -I$A/art/dex2oat -I$A/art/dex2oat/include
             -I$A/external/vixl/src)

  echo "=== vixl (arm) ==="
  SRCS=($A/external/vixl/src/*.cc $A/external/vixl/src/aarch32/*.cc)
  MOD_FLAGS=(-DVIXL_GENERATE_SIMULATOR_INSTRUCTIONS_VALUE=0 -DVIXL_CODE_BUFFER_MALLOC -DVIXL_INCLUDE_TARGET_T32 -O3)
  objects vixl

  echo "=== libart-compiler ==="
  mapfile -t SRCS < <(bp art/compiler/Android.bp libart-compiler-defaults srcs | sed "s|^|$A/art/compiler/|")
  # (Soong's codegen property, which the reader gives as a map: the ARM generator's own sources.)
  mapfile -t -O "${#SRCS[@]}" SRCS < <(bp art/compiler/Android.bp libart-compiler-defaults codegen |
      "$PY" -I -c "import ast,sys; [print(f) for l in sys.stdin if l.strip() for f in ast.literal_eval(l).get('arm', {}).get('srcs', [])]" | tr -d '\r' |
      sed "s|^|$A/art/compiler/|")
  mapfile -t -O "${#SRCS[@]}" SRCS < <(operator_srcs art/compiler/Android.bp art_compiler_operator_srcs art/compiler)
  MOD_FLAGS=("${ART_DEFS[@]}" "${CODEGEN[@]}"); objects compiler

  echo "=== libart-dexlayout ==="
  mapfile -t SRCS < <(bp art/dexlayout/Android.bp libart-dexlayout-defaults srcs | sed "s|^|$A/art/dexlayout/|")
  MOD_FLAGS=("${ART_DEFS[@]}" "${CODEGEN[@]}"); objects dexlayout

  echo "=== dex2oat ==="
  # (art/dex2oat/Android.bp names art_static_dependencies, a variable of art/build/Android.bp's static binaries that
  # the reader does not have there: given as empty, which the libraries read here do not use.)
  { echo "art_static_dependencies = []"; cat "$A/art/build/Android.bp" "$A/art/dex2oat/Android.bp"; } > "$OBJ/bp/dex2oat.bp"
  mapfile -t SRCS < <("$PY" "$SHIM/bp.py" "$OBJ/bp/dex2oat.bp" libart-dex2oat-defaults srcs arm | tr -d '\r' | sed "s|^|$A/art/dex2oat/|")
  [ "${#SRCS[@]}" -ge 5 ] || die "dex2oat: its sources were not read from art/dex2oat/Android.bp"
  mapfile -t -O "${#SRCS[@]}" SRCS < <(operator_srcs art/dex2oat/Android.bp art_dex2oat_operator_srcs art/dex2oat)
  SRCS+=($A/art/dex2oat/dex2oat_options.cc $A/art/dex2oat/dex2oat.cc $HERE/sha1.cc)   # dex2oat-defaults srcs
  MOD_FLAGS=("${ART_DEFS[@]}" "${CODEGEN[@]}"); objects dex2oat

  mkdir -p "$OBJ/dex2oat-all"
  cat "$OBJ/vixl/objects.rsp" "$OBJ/compiler/objects.rsp" "$OBJ/dexlayout/objects.rsp" "$OBJ/dex2oat/objects.rsp" \
      > "$OBJ/dex2oat-all/objects.rsp"
  link_so libdex2oat.so dex2oat-all "$OBJ/ziparchive/libziparchive.a" "$OBJ/utils/libutils.a" "$OBJ/cutils/libcutils.a" \
      "$OBJ/lz4/liblz4.a" build/android9/obj/base/libbase.a -lart -ldexfile -lnativehelper
fi
