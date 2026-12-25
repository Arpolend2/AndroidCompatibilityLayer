#!/usr/bin/env bash
# Builds tools/ipc-probe/ipcprobe.c for this PC (x64) and runs it: two app containers, a folder both may use, and what
# each found of the ways between them (shared memory, lock bytes as signals, named objects, loopback TCP).
#
#   tools/ipc-probe/run.sh [folder]     (default: build/ipc-probe; the folder is made, used, and left with the logs)
#
# The toolchain is found as tools/build-pubcache-probe.sh finds it (MEGLER_VC, MEGLER_SDK, MEGLER_SDK_VERSION).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:-$ROOT/build/ipc-probe}"
if [ -z "${MEGLER_VC:-}" ]; then
  for cl in "/c/Program Files/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe; do
    [ -f "$cl" ] && MEGLER_VC="${cl%/bin/Hostx64/x64/cl.exe}"
  done
fi
VC="${MEGLER_VC:?no MSVC toolset; set MEGLER_VC}"
SDK="${MEGLER_SDK:-/c/Program Files (x86)/Windows Kits/10}"
SDKV="${MEGLER_SDK_VERSION:-10.0.22621.0}"
w() { cygpath -w "$1"; }
export INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$SDKV/ucrt");$(w "$SDK/Include/$SDKV/shared");$(w "$SDK/Include/$SDKV/um")"
export LIB="$(w "$VC/lib/x64");$(w "$SDK/Lib/$SDKV/ucrt/x64");$(w "$SDK/Lib/$SDKV/um/x64")"
export VSLANG=1033
export MSYS2_ARG_CONV_EXCL="*"
mkdir -p "$OUT"
rm -f "$OUT"/log-*.txt "$OUT"/chan.dat
"$VC/bin/Hostx64/x64/cl.exe" /nologo /O2 /MT /W3 /DUNICODE /D_UNICODE "/Fo$(w "$OUT/ipcprobe.obj")" \
  "/Fe$(w "$OUT/ipcprobe.exe")" "$(w "$ROOT/tools/ipc-probe/ipcprobe.c")" > "$OUT/build.txt" || { cat "$OUT/build.txt"; exit 1; }
"$OUT/ipcprobe.exe" parent "$(w "$OUT")"
