#!/bin/bash
# The extra parts of Android 9's source that ART (art/runtime and what it links) is built from, on top of what
# tools/android9-sources.sh fetches, at the same tag, into build/android9/aosp/<project>/... (docs/ART-PLAN.md).
#
#   tools/android9-art-sources.sh        (from Git Bash or WSL; run tools/android9-sources.sh first)
#
#   art                  whole: runtime, libdexfile, sigchainlib, cmdline, compiler, dex2oat, dalvikvm, tools
#   system/core          whole: libbase, liblog, libcutils, libutils, libziparchive, libbacktrace, libunwindstack,
#                        libnativebridge, libnativeloader, libprocessgroup, libsystem
#   external/lz4         ART's image compression
#   external/vixl        the ARM assembler the JIT and dex2oat emit with
#   external/libunwind_llvm? not used by 9's ART; libunwindstack is
set -euo pipefail

TAG="${MEGLER_AOSP_TAG:-android-9.0.0_r47}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/android9/aosp"
BASE="https://android.googlesource.com/platform"
mkdir -p "$OUT"

# part <project>: the whole project, into its own folder (a project already whole is not fetched again: a marker
# file says it is; tools/android9-sources.sh may have fetched folders of it before).
part() {
  local project="$1" dest="$OUT/$1" url="$BASE/$1/+archive/refs/tags/$TAG.tar.gz" tmp="$OUT/.fetch-art.tar.gz" try
  if [ -f "$dest/.whole" ]; then echo "    have $project"; return; fi
  mkdir -p "$dest"
  for try in 1 2 3 4; do
    if curl -s -S -L -f -m 3600 -o "$tmp" "$url"; then break; fi
    echo "    $project: try $try failed, waiting" >&2
    sleep $((try * 20))
    [ "$try" = 4 ] && { echo "cannot fetch $url" >&2; exit 1; }
  done
  if ! tar -m -xzf "$tmp" -C "$dest" 2> "$OUT/.tar-art.err"; then
    if grep -v -e "Cannot create symlink" -e "Exiting with failure status" "$OUT/.tar-art.err" | grep -q .; then cat "$OUT/.tar-art.err" >&2; exit 1; fi
  fi
  rm -f "$OUT/.tar-art.err"
  touch "$dest/.whole"
  echo "    $project: $(stat -c%s "$tmp") bytes fetched, $(du -sh "$dest" | cut -f1) unpacked"
  rm -f "$tmp"
}

echo "=== AOSP at $TAG for ART, into $OUT ==="
part art
part system/core
part external/lz4
part external/vixl
part external/dlmalloc
du -sh "$OUT" | sed 's/^/in all: /'
