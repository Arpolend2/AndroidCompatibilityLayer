#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
android_root=$(realpath "${1:-build/android9/root-x86_64}")
dex_fixtures=$(realpath "${2:-build/guest/armeabi-v7a/dvm}")
out=$(mktemp -d)
trap 'rm -r -- "$out"' EXIT

compile() {
    local file=$1
    gcc -std=gnu11 -O1 -D_GNU_SOURCE -Icore/third_party/zlib -c "$file" -o "$out/${file//\//_}.o"
}
export -f compile
export out
find core/src -maxdepth 3 -name '*.c' ! -path 'core/src/mg_diag.c' -print0 |
    xargs -0 -P "${JOBS:-8}" -n 1 bash -c 'compile "$1"' _
find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' -print0 |
    xargs -0 -P "${JOBS:-8}" -n 1 bash -c 'compile "$1"' _
compile core/tests/isolated-splits/native_test.c
gcc -Wl,--wrap=mg_dvm_find_method -o "$out/split-test" "$out"/*.o -lm -lpthread -ldl
gcc -shared -fPIC -nostdlib -Wl,--hash-style=sysv,-soname,libsplitprobe.so \
    -o "$out/libsplitprobe.so" core/tests/isolated-splits/onload.c
python3 tools/dexasm.py asm -o "$out/plugin-loader.dex" core/tests/isolated-splits/host/OwnFirstLoader*.smali >/dev/null
python3 tools/dexasm.py asm -o "$out/memory-cookie.dex" core/tests/isolated-splits/host/MemoryCookie.smali >/dev/null

python3 - "$dex_fixtures" "$out" <<'PY'
from pathlib import Path
import sys
from zipfile import ZipFile

dex, out = map(Path, sys.argv[1:])
for name, source in [('base', 'a'), ('parent', 'b'), ('child', 'c'), ('config', 'b'), ('plugin', 'b'), ('plugin2', 'b'), ('ordinary', 'b')]:
    with ZipFile(out / (name + '.apk'), 'w') as archive:
        archive.write(dex / (source + '.dex'), 'classes.dex')
with ZipFile(out / 'multi.apk', 'w') as archive:
    archive.write(dex / 'b.dex', 'classes.dex')
    archive.write(dex / 'c.dex', 'classes2.dex')
PY
ln "$out/parent.apk" "$out/alias.apk"
cd "$out"
timeout 180 ./split-test "$android_root" "$out/base.apk" "$out/parent.apk" "$out/child.apk" \
    "$out/config.apk" "$out/alias.apk" "$out/libsplitprobe.so" "$out/plugin.apk" "$out/plugin-loader.dex" \
    "$out/plugin2.apk" "$out/ordinary.apk" "$out/memory-cookie.dex" "$out/multi.apk"
