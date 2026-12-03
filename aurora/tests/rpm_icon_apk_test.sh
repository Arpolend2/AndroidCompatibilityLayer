#!/usr/bin/env bash
set -eu
root="$(cd "$(dirname "$0")/../.." && pwd)"
hello="${1:-$root/build/guest/java/hello.apk}"
tmp="$(mktemp -d)"
trap 'rm -f "$tmp/mg_apk.o" "$tmp/mg_icon.o" "$tmp/mg_zip.o" "$tmp/mg_base.o" "$tmp/mg_api.o" "$tmp/mg_host_common.o" "$tmp/mg_host_posix.o" "$tmp/mg_webp.o" "$tmp/layers_test" "$tmp/adaptive.xml" "$tmp/missing.xml" "$tmp/adaptive.apk" "$tmp/missing.apk" "$tmp/apk_test" "$tmp/fake_splits/fake.apk"; rmdir "$tmp/fake_splits" 2>/dev/null || true; rmdir "$tmp"' EXIT
cd "$tmp"

for f in apk/mg_apk.c apk/mg_icon.c zip/mg_zip.c mg_base.c mg_api.c host/mg_host_common.c host/mg_host_posix.c webp/mg_webp.c; do
    gcc -std=gnu99 -D_GNU_SOURCE -ffunction-sections -fdata-sections -I"$root/core/third_party/zlib" \
        -c "$root/core/src/$f" -o "$(basename "$f" .c).o"
done
mkdir fake_splits
g++ -std=c++11 -fPIC "$root/aurora/tests/rpm_icon_layers_test.cpp" mg_icon.o \
    $(pkg-config --cflags --libs Qt5Gui) -Wl,--gc-sections -lz -lm -o layers_test
./layers_test
./layers_test adaptive.xml
./layers_test missing.xml missing
python3 - "$hello" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as source:
    files = {name: source.read(name) for name in source.namelist() if name != "classes.dex"}
old, new = b"res/drawable/mark.png", b"res/drawable/mark.xml"
assert files["resources.arsc"].count(old) == 1
files["resources.arsc"] = files["resources.arsc"].replace(old, new)
del files[old.decode()]
for name in ("adaptive", "missing"):
    with open(name + ".xml", "rb") as xml:
        files[new.decode()] = xml.read()
    with zipfile.ZipFile(name + ".apk", "w", zipfile.ZIP_DEFLATED) as output:
        for path, data in files.items():
            output.writestr(path, data)
table = bytearray(files["resources.arsc"])
def u16(p): return int.from_bytes(table[p:p+2], "little")
def u32(p): return int.from_bytes(table[p:p+4], "little")
pos = u16(2)
while pos + 8 <= len(table):
    end = pos + u32(pos + 4)
    if u16(pos) == 0x0200:
        child = pos + u16(pos + 2)
        while child + 8 <= end:
            length = u32(child + 4)
            if u16(child) == 0x0201 and u16(child + 2) >= 36:
                table[child + 34:child + 36] = b"\xfe\xff"
            child += length
    pos = end
files["resources.arsc"] = table
files[new.decode()] = open("adaptive.xml", "rb").read()
with zipfile.ZipFile("fake_splits/fake.apk", "w", zipfile.ZIP_DEFLATED) as output:
    for path, data in files.items():
        output.writestr(path, data)
PY
g++ -std=c++11 -fPIC "$root/aurora/tests/rpm_icon_apk_test.cpp" "$root/aurora/rpm_icon.cpp" ./*.o \
    $(pkg-config --cflags --libs Qt5Quick) -Wl,--gc-sections -lz -lm -ldl -lpthread -o apk_test
./apk_test "$hello" "$tmp/adaptive.apk" "$tmp/missing.apk" "$tmp/fake_splits"
