#!/usr/bin/env bash
# Boot classes changed in their bytecode for ART, which cannot change a class as it loads as Megler's runtime does:
# Conscrypt's Platform with ALPN through javax.net.ssl.SSLParameters, MeasureUnit with the methods of an object
# megler.members adds (tools/android9-art/boot-classes.py says what and why). Each is the system image's own class,
# copied out of its DEX file and changed, in build/android9/root-art/framework/megler-art-boot.jar, which
# artvm/mg_artvm.c puts on ART's boot class path ahead of the files they come from.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
DEX=build/android9/boot/core-libart.dex
OUT=build/android9/obj-art/boot-classes
JAR=build/android9/root-art/framework/megler-art-boot.jar
PY="${MEGLER_PYTHON:-python}"
[ -f "$DEX" ] || { echo "android9-art-boot: no $DEX: run tools/android9-boot.sh" >&2; exit 1; }
mkdir -p "$OUT" "$(dirname "$JAR")"
"$PY" -I tools/android9-art/boot-classes.py build/android9/boot "$OUT/classes.dex"
"$PY" -I - "$OUT/classes.dex" "$JAR" <<'PY'
import sys, zipfile
dex, out = sys.argv[1:3]
with zipfile.ZipFile(out, 'w') as z:
    # (stored, its data on a 4-byte boundary, as the other boot jars: ART maps it from the jar)
    info = zipfile.ZipInfo('classes.dex', date_time=(2008, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_STORED
    info.extra = b'\0' * ((4 - (30 + len('classes.dex')) % 4) % 4)
    z.writestr(info, open(dex, 'rb').read())
PY
echo "built $JAR"
