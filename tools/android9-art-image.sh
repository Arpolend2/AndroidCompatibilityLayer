#!/bin/bash
# ART's boot image for Megler (docs/ART-PLAN.md, part 3): the boot class path compiled ahead of time by Android 9's own
# dex2oat (libdex2oat.so, tools/android9-art.sh) run under Megler in WSL under qemu-arm (mg_tests --dex2oat), into
# build/android9/image/arm: boot.art (the classes, laid out as the runtime's heap has them), boot.oat (their code) and
# boot.vdex (the DEX they come from). tools/dvm-android-root.sh puts them in the Android root as framework/arm, where
# the runtime finds them (core/src/artvm/mg_artvm.c: -Ximage:/system/framework/boot.art; the flag art-no-image runs
# without them).
#
#   tools/android9-art-image.sh          (from Git Bash; after tools/android9-art.sh, tools/dvm-android-root.sh and
#                                         tools/build-tests.sh arm --no-run)
#
# The boot class path is the runtime's, file for file and in its order (mg_artvm.c): Megler's libcore overlay, Megler's
# changes to boot classes (megler-art-boot.jar), then libcore's six jars. Its code is ARM's, for a Cortex-A7 (which the
# phones' processors and qemu's -cpu cortex-a7 run), with ART's implicit null and stack checks: faults ART's fault
# handler turns into exceptions, which Megler's layer hands it (patch-art.py says how).
#
#   MEGLER_WSL_BUILD    where mg_tests was built (~/megler-build)
#   MEGLER_QEMU_CPU     cortex-a7
#   MEGLER_DEX2OAT_JOBS dex2oat's threads (4)
#   MEGLER_DEX2OAT_FILTER  its compiler filter (speed)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
A9=build/android9
CPU="${MEGLER_QEMU_CPU:-cortex-a7}"
JOBS="${MEGLER_DEX2OAT_JOBS:-4}"
FILTER="${MEGLER_DEX2OAT_FILTER:-speed}"
WB="${MEGLER_WSL_BUILD:-~/megler-build}"
WB="\$HOME${WB#\~}"
die() { echo "android9-art-image: $*" >&2; exit 1; }
[ -f "$A9/lib-art/libdex2oat.so" ] || die "no $A9/lib-art/libdex2oat.so: run tools/android9-art.sh"
[ -f "$A9/root/framework/megler-libcore.dex" ] || die "no $A9/root/framework/megler-libcore.dex: run tools/dvm-android-root.sh"
[ -f "$A9/root-art/framework/core-oj.jar" ] || die "no $A9/root-art/framework/core-oj.jar: run tools/android9-art-run.sh once"
w() { echo "/mnt/$(echo "${1:1:1}" | tr A-Z a-z)${1:2}"; }
R="$(w "$ROOT")"

BOOT=(/system/framework/megler-libcore.dex /system/framework/art/megler-art-boot.jar)
for j in core-oj core-libart conscrypt okhttp bouncycastle apache-xml; do BOOT+=("/system/framework/art/$j.jar"); done
ARGS=""
for d in "${BOOT[@]}"; do ARGS="$ARGS --dex-file=$d --dex-location=$d"; done
ARGS="$ARGS --image=/data/arm/boot.art --oat-file=/data/arm/boot.oat --oat-location=/system/framework/arm/boot.oat"
ARGS="$ARGS --instruction-set=arm --instruction-set-variant=cortex-a7 --instruction-set-features=default"
ARGS="$ARGS --base=0x50000000 --compiler-filter=$FILTER -j$JOBS --no-generate-debug-info --no-generate-mini-debug-info"
ARGS="$ARGS --avoid-storing-invocation --runtime-arg -Xms64m --runtime-arg -Xmx512m ${MEGLER_DEX2OAT_EXTRA:-}"

# Then Megler's framework, which ART runs from the system class path as /system/megler-art/<name> (mg_artvm.c,
# mg_artvm_add_path), compiled against that image: an odex and a vdex for each of its DEX files, for that path, which
# ART takes from /system/megler-art/oat/arm/ (build/android9/image/oat/arm here; the root's framework/oat/arm). The
# class loader context is "&", which ART does not hold an odex to: the class path's order is the driver's.
FRAMEWORK=""
for f in "$A9/root/framework/"megler-framework*.dex; do FRAMEWORK="$FRAMEWORK $(basename "$f" .dex)"; done
BOOTCP=$(IFS=:; echo "${BOOT[*]}")
FARGS="--boot-image=/system/framework/boot.art --class-loader-context=\\& --instruction-set=arm"
FARGS="$FARGS --instruction-set-variant=cortex-a7 --instruction-set-features=default --compiler-filter=$FILTER -j$JOBS"
FARGS="$FARGS --no-generate-debug-info --no-generate-mini-debug-info --avoid-storing-invocation"
FARGS="$FARGS --runtime-arg -Xbootclasspath:$BOOTCP --runtime-arg -Xbootclasspath-locations:$BOOTCP"
FARGS="$FARGS --runtime-arg -Xnorelocate --runtime-arg -Xms64m --runtime-arg -Xmx512m ${MEGLER_DEX2OAT_EXTRA:-}"

OUT="$WB/art-image"
# Made again only when what it is made from changed: the boot image from ART's libraries, the boot class path and the
# arguments (image/arm/.inputs); the framework's odex from those and the framework's DEX (image/oat/arm/.inputs). An
# image made again from the same files is another file all the same (its times, its layout), and every app compiled
# against the old one would be compiled again at the next update of Megler's (artvm/mg_artvm.c, boot.id).
BOOT_INPUTS=$( (cat "$A9/lib-art/"*.so "$A9/root-art/framework/"*.jar "$A9/root/framework/megler-libcore.dex"; echo "$ARGS $CPU") | sha256sum | cut -c1-64)
FRAMEWORK_INPUTS=$( (echo "$BOOT_INPUTS"; cat "$A9/root/framework/"megler-framework*.dex; echo "$FARGS $FRAMEWORK") | sha256sum | cut -c1-64)
BOOT_SAME=0
if [ -f "$A9/image/arm/boot.oat" ] && [ "$(cat "$A9/image/arm/.inputs" 2>/dev/null)" = "$BOOT_INPUTS" ]; then
  BOOT_SAME=1
  echo "=== the boot image is up to date (made from these files before): kept ==="
else
echo "=== the boot image, by dex2oat under qemu-arm ($CPU, $FILTER, -j$JOBS) ==="
rm -f "$A9/image/arm/.inputs" "$A9/image/arm/"boot.*
mkdir -p "$A9/image/arm"
MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e
  mkdir -p $WB/android-root/framework/art $WB/android-root/lib-art
  cp -u '$R/$A9/lib-art/'*.so $WB/android-root/lib-art/
  cp -u '$R/$A9/root-art/framework/'*.jar $WB/android-root/framework/art/
  cp -u '$R/$A9/root/framework/megler-libcore.dex' $WB/android-root/framework/
  cp -u '$R/$A9/root/framework/'megler-framework*.dex $WB/android-root/framework/
  rm -rf $OUT && mkdir -p $OUT/arm
  cd $WB && time qemu-arm -cpu $CPU -L /usr/arm-linux-gnueabihf $WB/mg_tests --dex2oat $WB/android-root/lib-art $WB/android-root/lib \
      $WB/android-root $OUT $ARGS
  ls -la $OUT/arm
  cp $OUT/arm/boot.art $OUT/arm/boot.oat $OUT/arm/boot.vdex '$R/$A9/image/arm/'
  mkdir -p $WB/android-root/framework/arm $WB/android-root/megler-art $OUT/oat/arm '$R/$A9/image/oat/arm'
  cp $OUT/arm/boot.* $WB/android-root/framework/arm/
  " 2>&1 | tee "$A9/art-image.log"
[ -f "$A9/image/arm/boot.oat" ] && echo "$BOOT_INPUTS" > "$A9/image/arm/.inputs"
fi
if [ "$BOOT_SAME" = 1 ] && [ "$(cat "$A9/image/oat/arm/.inputs" 2>/dev/null)" = "$FRAMEWORK_INPUTS" ]; then
  echo "=== the framework's odex are up to date: kept ==="
  FRAMEWORK=""
else
  rm -f "$A9/image/oat/arm/.inputs"
  # (The odex are made against the boot image in WSL's root: put there again where it was kept here.)
  MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e
    mkdir -p $WB/android-root/framework/arm $WB/android-root/megler-art $OUT/oat/arm
    cp '$R/$A9/image/arm/'boot.art '$R/$A9/image/arm/'boot.oat '$R/$A9/image/arm/'boot.vdex $WB/android-root/framework/arm/
    cp -u '$R/$A9/root/framework/'megler-framework*.dex $WB/android-root/framework/"
fi
# (One wsl.exe per file: wsl.exe hands the command to a shell of its own, which would expand a loop's variable first.)
mkdir -p "$A9/image/oat/arm"
for f in $FRAMEWORK; do
  MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e
    cp -u $WB/android-root/framework/$f.dex $WB/android-root/megler-art/
    echo '=== $f, against the boot image ==='
    cd $WB && time qemu-arm -cpu $CPU -L /usr/arm-linux-gnueabihf $WB/mg_tests --dex2oat $WB/android-root/lib-art $WB/android-root/lib \
        $WB/android-root $OUT --dex-file=/system/megler-art/$f.dex --dex-location=/system/megler-art/$f.dex \
        --oat-file=/data/oat/arm/$f.odex $FARGS
    cp $OUT/oat/arm/$f.odex $OUT/oat/arm/$f.vdex '$R/$A9/image/oat/arm/'" \
    2>&1 | tee -a "$A9/art-image.log"
done
# And what else runs in an app's process from the root with no compiled code of its own -- the WebView's Java
# (app/webview/webview.apk, which megler.ServiceClassLoader loads) and Apache's legacy HTTP client
# (framework/org.apache.http.legacy.dex) -- compiled against the boot image with Megler's framework as their loader's parent,
# into image/extra/<their folder>/oat/arm, which tools/dvm-android-root.sh puts beside them in the root: ART takes an APK's
# odex from oat/<isa> beside it. Without, their classes were verified as they were first used, at every start of every app.
# Made again only when they, the boot image or the framework changed (image/extra/.inputs).
EXTRA_INPUTS=$( (echo "$BOOT_INPUTS"; cat "$A9/root/framework/"megler-framework*.dex "$A9/root/app/webview/webview.apk" "$A9/root/framework/org.apache.http.legacy.dex" 2>/dev/null) | sha256sum | cut -c1-64)
if [ -f "$A9/root/app/webview/webview.apk" ] && [ "$(cat "$A9/image/extra/.inputs" 2>/dev/null)" != "$EXTRA_INPUTS" ]; then
  rm -rf "$A9/image/extra"
  mkdir -p "$A9/image/extra/app/webview/oat/arm" "$A9/image/extra/framework/oat/arm"
  FWCP=""
  for f in "$A9/root/framework/"megler-framework*.dex; do FWCP="$FWCP${FWCP:+:}/system/megler-art/$(basename "$f")"; done
  WARGS="--boot-image=/system/framework/boot.art '--class-loader-context=PCL[];PCL[$FWCP]' --instruction-set=arm"
  WARGS="$WARGS --instruction-set-variant=cortex-a7 --instruction-set-features=default --compiler-filter=$FILTER -j$JOBS"
  WARGS="$WARGS --compact-dex-level=none --no-generate-debug-info --no-generate-mini-debug-info --avoid-storing-invocation"
  WARGS="$WARGS --runtime-arg -Xbootclasspath:$BOOTCP --runtime-arg -Xbootclasspath-locations:$BOOTCP"
  WARGS="$WARGS --runtime-arg -Xnorelocate --runtime-arg -Xms64m --runtime-arg -Xmx512m ${MEGLER_DEX2OAT_EXTRA:-}"
  EXTRA_MADE=1
  for spec in "app/webview/webview.apk:app/webview:webview" "framework/org.apache.http.legacy.dex:framework:org.apache.http.legacy"; do
    rel=${spec%%:*}; rest=${spec#*:}; folder=${rest%%:*}; name=${rest#*:}
    [ -f "$A9/root/$rel" ] || continue
    MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e
      mkdir -p $WB/android-root/megler-art $WB/android-root/$folder $OUT/oat/arm
      cp -u '$R/$A9/root/framework/'megler-framework*.dex $WB/android-root/megler-art/
      cp -u '$R/$A9/root/$rel' $WB/android-root/$rel
      echo '=== $rel, against the boot image and the framework ==='
      cd $WB && time qemu-arm -cpu $CPU -L /usr/arm-linux-gnueabihf $WB/mg_tests --dex2oat $WB/android-root/lib-art $WB/android-root/lib \
          $WB/android-root $OUT --dex-file=/system/$rel --dex-location=/system/$rel --oat-file=/data/oat/arm/$name.odex $WARGS
      cp $OUT/oat/arm/$name.odex $OUT/oat/arm/$name.vdex '$R/$A9/image/extra/$folder/oat/arm/'" \
      2>&1 | tee -a "$A9/art-image.log"
    [ -f "$A9/image/extra/$folder/oat/arm/$name.odex" ] || EXTRA_MADE=0
  done
  [ "$EXTRA_MADE" = 1 ] && echo "$EXTRA_INPUTS" > "$A9/image/extra/.inputs"
else
  echo "=== the WebView's and Apache's odex are up to date (or there is no WebView): kept ==="
fi
[ -f "$A9/image/arm/boot.oat" ] || die "no boot image was made ($A9/art-image.log says why)"
MADE=1
for f in $FRAMEWORK; do [ -f "$A9/image/oat/arm/$f.odex" ] || MADE=0; done
if [ -n "$FRAMEWORK" ] && [ "$MADE" = 1 ]; then echo "$FRAMEWORK_INPUTS" > "$A9/image/oat/arm/.inputs"; fi
# What an app's code compiled ahead of time is compiled against, by content: the boot image and the framework's DEX and
# odex. The core's stamp of an app's compile names it (artvm/mg_artvm.c, compile_app), so that an update of Megler's with
# none of these changed compiles no app again (their files' times are the new install's).
# (By the files' names alone, not where this checkout is: two checkouts' builds of the same files name the same.)
# Not boot.art: its objects' identity hash codes come from a seed of the time it was made (mirror::Object's
# hash_code_seed), so every build of the image differs there, and a change of ART's libraries that left the image's code
# as it was compiled every app again (0.1.0.934's against this: boot.oat, boot.vdex and the odex the same). ART itself
# takes an app's code by the boot image's oat checksum alone (OatFileAssistant, ImageHeader::GetOatChecksum), and the
# boot image's objects the code names are at addresses boot.oat names too.
(cd "$A9/image/arm" && sha256sum boot.oat boot.vdex; cd ../oat/arm && sha256sum *.odex *.vdex 2>/dev/null) > "$A9/image/arm/boot.id"
(cd "$A9/root/framework" && sha256sum megler-framework*.dex) >> "$A9/image/arm/boot.id"
ls -la "$A9/image/arm" "$A9/image/oat/arm"
