#!/bin/bash
# Runs a Java program on Android 9's own runtime, ART, under Megler, in WSL under qemu-arm (docs/ART-PLAN.md,
# milestone 2): mg_tests --art (core/tests/mg_art_mode.c) loads libart.so with Megler's linker and calls its
# JNI_CreateJavaVM.
#
#   tools/android9-art-run.sh [dex class [argument...]]    (from Git Bash)
#
# With no program named, tools/android9-art/hello/Hello.java, compiled here; with one class named (Bridge), that class of
# tools/android9-art/hello. Before it:
#   tools/android9-art.sh        libart.so, libdexfile.so, libopenjdkjvm.so (build/android9/lib-art)
#   tools/android9-natives.sh    libcore's natives (build/android9/lib)
#   tools/android9-boot.sh       libcore's DEX files (build/android9/boot), out of the image tools/android9-unpack.sh unpacked
#   tools/build-tests.sh arm --no-run    mg_tests, in WSL (~/megler-build)
#
# ART's /system is put together here, in build/android9/root-art, as a device's is: the boot class path as jars --
# each the image's own jar (the resources ICU4J and Xalan read out of it) with its classes.dex put back, or a jar of the
# classes.dex alone where the image kept no jar -- ICU's data and the time zones. Nothing of Megler's own libcore overlay
# or framework is in it: ART runs Android's libcore as Android has it, but for core-libart's android.icu.number, renamed
# (own_icu_number below).
#
#   MEGLER_JAVA, MEGLER_BUILD_TOOLS   a JDK's java and javac's folder, and build-tools with d8.jar (for Hello)
#   MEGLER_WSL_BUILD                  where mg_tests was built (~/megler-build)
#   MEGLER_QEMU_CPU                   cortex-a7, as the phones are
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
A9=build/android9
RA=$A9/root-art
JAVA="${MEGLER_JAVA:-/c/Program Files/Java/jdk1.8.0_202/bin/java.exe}"
JDKBIN="$(dirname "$JAVA")"
BT="${MEGLER_BUILD_TOOLS:-/c/Users/User/Documents/build-tools/29.0.3}"
PY="${MEGLER_PYTHON:-python}"
CPU="${MEGLER_QEMU_CPU:-cortex-a7}"
WB="${MEGLER_WSL_BUILD:-~/megler-build}"
WB="\$HOME${WB#\~}"
die() { echo "android9-art-run: $*" >&2; exit 1; }
for f in libart.so libdexfile.so libopenjdkjvm.so; do [ -f "$A9/lib-art/$f" ] || die "no $A9/lib-art/$f: run tools/android9-art.sh"; done
[ -f "$A9/lib/libjavacore.so" ] || die "no $A9/lib/libjavacore.so: run tools/android9-natives.sh"
[ -f "$A9/boot/core-oj.dex" ] || die "no $A9/boot/core-oj.dex: run tools/android9-boot.sh"

# ------------------------------------------------------------------ the program
if [ $# -ge 2 ]; then
  DEX="$1"; CLASS="$2"; shift 2
else
  CLASS="${1:-Hello}"
  O=$A9/art-hello
  rm -rf "$O" && mkdir -p "$O/classes"
  "$JDKBIN/javac" -source 8 -target 8 -d "$(cygpath -w "$O/classes")" $(for f in tools/android9-art/hello/*.java; do cygpath -w "$f"; done) 2>&1 | grep -v "^warning: \[options\]\|^1 warning" || true
  [ -f "$O/classes/$CLASS.class" ] || die "javac did not compile tools/android9-art/hello/$CLASS.java"
  set --
  "$JAVA" -cp "$(cygpath -w "$BT/lib/d8.jar")" com.android.tools.r8.D8 --min-api 28 --output "$(cygpath -w "$O")" \
      $(find "$O/classes" -name '*.class' | while read -r f; do cygpath -w "$f"; done)
  DEX="$O/classes.dex"
fi
[ -f "$DEX" ] || die "no $DEX"

# ------------------------------------------------------------------ /system
mkdir -p "$RA/framework" "$RA/usr/icu" "$RA/usr/share/zoneinfo"
for jar in core-oj core-libart conscrypt okhttp bouncycastle apache-xml; do
  "$PY" - "$A9/system/framework/$jar.jar" "$A9/boot/$jar.dex" "$RA/framework/$jar.jar" <<'EOF'
import os, sys, zipfile
src, dex, out = sys.argv[1:4]

def own_icu_number(data):
    """
    Core-libart keeps its android.icu.number to itself, as Megler's runtime has it (core/src/dvm/mg_dvm_class.c, k_own):
    Android 9's is ICU 60's, which its DecimalFormat is made of, and apps of now call Android 11's, which the framework
    has (core/framework-overlay/android/icu/number). ART takes a boot class over any other of its name, so core-libart's
    are renamed android.icu.numbeR: the same length, and no other name starts "android/icu/numbe", so the file's
    string table stays in order. Its SHA-1 and checksum are made again.
    """
    import hashlib, zlib
    old, new = b'Landroid/icu/number/', b'Landroid/icu/numbeR/'
    if data.count(b'Landroid/icu/numbe') != data.count(old):
        sys.exit('core-libart has another name that starts android/icu/numbe: renaming its android.icu.number would reorder its strings')
    data = bytearray(data.replace(old, new))
    data[12:32] = hashlib.sha1(bytes(data[32:])).digest()
    data[8:12] = (zlib.adler32(bytes(data[12:])) & 0xffffffff).to_bytes(4, 'little')
    return bytes(data)

if os.path.exists(out) and os.path.getmtime(out) >= max(os.path.getmtime(dex), os.path.getmtime(sys.argv[0]) if os.path.exists(sys.argv[0]) else 0):
    sys.exit(0)
with zipfile.ZipFile(out + '.part', 'w') as z:
    # classes.dex first, stored and its data on a 4-byte boundary, as zipalign leaves a device's boot jars: ART maps
    # it from the jar instead of extracting a copy. The local header is 30 bytes and the name's 11; the extra field
    # pads the data's start to the boundary.
    info = zipfile.ZipInfo('classes.dex', date_time=(2008, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_STORED
    info.extra = b'\0' * ((4 - (30 + len('classes.dex')) % 4) % 4)
    with open(dex, 'rb') as f:
        data = f.read()
    if os.path.basename(out) == 'core-libart.jar':
        data = own_icu_number(data)
    z.writestr(info, data)
    if os.path.exists(src):
        with zipfile.ZipFile(src) as s:
            for i in s.infolist():
                if i.filename != 'classes.dex':
                    z.writestr(i, s.read(i))
os.replace(out + '.part', out)
EOF
done
# Boot classes changed in their bytecode, ahead of the files they come from (tools/android9-art-boot.sh).
[ "$RA/framework/megler-art-boot.jar" -nt tools/android9-art/boot-classes.py ] || MEGLER_PYTHON="$PY" bash tools/android9-art-boot.sh
cp -u "$A9/system/usr/icu/icudt60l.dat" "$RA/usr/icu/"
cp -u "$A9/system/usr/share/zoneinfo/"* "$RA/usr/share/zoneinfo/"

# ------------------------------------------------------------------ the run
w() { echo "/mnt/$(echo "${1:1:1}" | tr A-Z a-z)${1:2}"; }
R="$(w "$ROOT")"
WDEX="$(w "$(cd "$(dirname "$DEX")" && pwd)/$(basename "$DEX")")"
echo "=== ART on Megler, under qemu-arm ($CPU): $CLASS from $DEX ==="
MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e; cp $WB/mg_tests $WB/mg_tests-art; rm -rf $WB/art-data; mkdir -p $WB/art-data;
  qemu-arm -cpu $CPU -L /usr/arm-linux-gnueabihf $WB/mg_tests-art --art '$R/$A9/lib-art' '$R/$A9/lib' '$R/$RA' $WB/art-data '$WDEX' '$CLASS' $*" \
  2>&1 | tee "$A9/art-run.log"
