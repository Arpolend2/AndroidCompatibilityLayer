#!/usr/bin/env bash
# Puts together the folder the Dalvik runtime starts Android's libcore from
# (mg_dvm_start_android): laid out like Android's /system, out of what
# tools/android9-*.sh left in build/android9.
#
#   tools/dvm-android-root.sh [--abi ABI] [--no-res | --full-res] [folder]
#                       (build/android9/root when no folder is named; for another ABI than armeabi-v7a,
#                        build/android9/root-<abi>, with that ABI's natives from build/android9/lib-<abi>:
#                        tools/android9-natives.sh <abi> builds them -- desktop Windows, docs/DESKTOP.md)
#
#   framework/<name>.dex    the boot class path's bytecode, one DEX file each:
#                           core-oj, core-libart, conscrypt, okhttp,
#                           bouncycastle, apache-xml
#   framework/org.apache.http.legacy.dex
#                           Android's legacy Apache HTTP client, not on the
#                           boot class path: an app that asks for it in its
#                           manifest, or targets an Android before 9, has it
#                           on its class path (drivers/mg_java.c)
#   framework/android.test.base.dex
#                           JUnit 3's junit.framework and Android's
#                           android.test base classes, Megler's own
#                           (core/shared-libraries, built by
#                           tools/build-shared-libraries.sh): an app that asks
#                           for it, or targets Android 10 or before, has it on
#                           its class path (drivers/mg_java.c)
#   framework/platform-framework.dex, -classes2.dex, -classes3.dex, platform-telephony-common.dex, platform-ims-common.dex
#                           Android 9's own framework, the platform's original
#                           bytecode: an app of the platform's own (its
#                           manifest's sharedUserId android.uid.system, as
#                           Settings) has it on its class path after Megler's
#                           framework, for the hidden classes Megler's does not
#                           have (drivers/mg_java.c)
#   framework/core-oj.jar, core-libart.jar, apache-xml.jar
#                           the jars as the device has them: no bytecode in
#                           them, but what else libcore opens them for (ICU4J
#                           reads its configuration out of core-libart.jar,
#                           Xalan's serializer its output properties out of
#                           apache-xml.jar)
#   lib/*.so                libcore's native libraries, 32-bit ARM, where they
#                           have been built (build/android9/lib); without them
#                           the runtime still starts, and libcore is its
#                           bytecode alone. With libjavacrypto.so among them
#                           the security providers are conscrypt's, TLS
#                           included (mg_dvm_art.c, "the security providers")
#   etc/security/cacerts/*  the certificate authorities apps trust, which
#                           conscrypt's trust manager reads: core/cacerts,
#                           Mozilla's root store laid out as Android's
#                           (tools/make-cacerts.py), not Android 9's of 2018;
#                           without them no server's certificate is trusted
#   framework/megler-framework.dex
#                           the Java framework an app with an Activity runs
#                           on, where tools/build-framework.sh has built it
#   framework/megler-stubs.txt
#                           its methods that are signatures alone, whose
#                           first calls the runtime says (tools/list-stubs.py)
#   framework/framework-res.apk
#                           the platform's own resources, Android 9's: the
#                           themes, layouts and pictures an app names as
#                           android.R.*. Cut down to the languages and screen
#                           densities a phone needs, by the SDK's aapt2
#                           (`optimize`): Android's own file is 43 MB, with a
#                           table of 29 MB that an app holds in memory whole,
#                           for every language it speaks; with English and
#                           Russian and the two densities round a phone's it
#                           is 12 MB and its table under 2. --full-res takes
#                           Android's own as it is, and so does a PC with no
#                           aapt2 (it says so). --no-res leaves the file out:
#                           an app then starts bare -- no action bar, no
#                           button shapes -- and fails where it asks for a
#                           platform resource by id.
#   fonts/*.ttf             the fonts of Android's named families (Roboto and
#                           seven more), for the shell's drawing: a Java
#                           app's text is then as wide and as tall as its
#                           layout was made for. Without them the phone's own
#                           fonts stand in.
#   etc/fonts.xml           Android's list of those families and their
#                           files, which native code that draws its own text
#                           reads (Chromium's Skia, in the WebView)
#   usr/icu/icudt60l.dat    ICU's data
#   usr/share/zoneinfo/*    the time zones
#   lib/libc.so, libz.so ...
#                           the names of the system's libraries the core
#                           answers itself (mg_bionic_is_system_lib), each a
#                           file that says so: code that looks for them in
#                           /system/lib before loading (Facebook's SoLoader)
#                           finds them there
#
# Files are copied only when they are missing or older than their source, and
# the script says what the folder holds and how large it is.
#
#   MEGLER_RES_LANGUAGES  the languages kept in the platform's resources
#                            besides the default, as aapt2 names them (en,ru)
#   MEGLER_RES_DENSITIES  the screen densities kept (xhdpi,xxhdpi: 320 and
#                            480 dpi; a resource for another is scaled)
#   MEGLER_ANDROID_SDK    an Android SDK with build-tools 29.0.3, for aapt2
#                            (the user's Documents folder)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
A9="$ROOT/build/android9"
RES=cut
ABI=armeabi-v7a
if [ "${1:-}" = --abi ]; then ABI="${2:?--abi needs an ABI}"; shift 2; fi
if [ "${1:-}" = --no-res ]; then RES=none; shift; elif [ "${1:-}" = --full-res ]; then RES=full; shift; fi
case "$ABI" in
  armeabi-v7a) NATIVES="$A9/lib"; OUT="${1:-$A9/root}" ;;
  arm64-v8a|x86_64|x86) NATIVES="$A9/lib-$ABI"; OUT="${1:-$A9/root-$ABI}" ;;
  *) echo "unknown ABI: $ABI (armeabi-v7a, arm64-v8a, x86_64, x86)" >&2; exit 2 ;;
esac
[ -f "$A9/boot/core-oj.dex" ] || { echo "no build/android9/boot/core-oj.dex: Android 9's boot class path has not been unpacked (tools/android9-*.sh)" >&2; exit 1; }
mkdir -p "$OUT/framework" "$OUT/lib" "$OUT/usr/icu" "$OUT/usr/share/zoneinfo"
put() { # source, destination folder
  if [ -f "$1" ]; then cp -u "$1" "$2/"; else echo "  (not there: ${1#$ROOT/})"; fi
}
for name in core-oj core-libart conscrypt okhttp bouncycastle apache-xml; do put "$A9/boot/$name.dex" "$OUT/framework"; done
# Android's legacy Apache HTTP client, for the apps that get it on their class path (drivers/mg_java.c, add_shared_libraries).
put "$A9/boot/org.apache.http.legacy.dex" "$OUT/framework"
# Android 9's own framework, for the platform's own apps (drivers/mg_java.c, add_platform_framework).
for name in framework framework-classes2 framework-classes3 telephony-common ims-common; do
  if [ -f "$A9/boot/$name.dex" ]; then cp -u "$A9/boot/$name.dex" "$OUT/framework/platform-$name.dex"; else echo "  (not there: build/android9/boot/$name.dex)"; fi
done
bash "$ROOT/tools/build-libcore-overlay.sh"
put "$ROOT/build/libcore-overlay/megler-libcore.dex" "$OUT/framework"
# The shared libraries that are Megler's own (android.test.base), for the apps that get them likewise.
bash "$ROOT/tools/build-shared-libraries.sh"
for f in "$ROOT/build/shared-libraries/"*.dex; do put "$f" "$OUT/framework"; done
for name in core-oj core-libart apache-xml; do put "$A9/system/framework/$name.jar" "$OUT/framework"; done
RES_SRC="$A9/system/framework/framework-res.apk"
RES_SAID="no platform resources"
if [ "$RES" = cut ]; then
  AAPT2="${MEGLER_ANDROID_SDK:-$USERPROFILE/Documents}/build-tools/29.0.3/aapt2.exe"
  LANGS="${MEGLER_RES_LANGUAGES:-en,ru}"
  DENS="${MEGLER_RES_DENSITIES:-xhdpi,xxhdpi}"
  CUT="$A9/res-cut/$LANGS-$DENS/framework-res.apk"
  if [ ! -f "$AAPT2" ]; then
    echo "  (no aapt2 at $AAPT2: the platform's resources are taken whole)"
    RES=full
  elif [ -f "$RES_SRC" ]; then
    if [ ! -f "$CUT" ] || [ "$RES_SRC" -nt "$CUT" ]; then
      mkdir -p "$(dirname "$CUT")"
      "$AAPT2" optimize -o "$(cygpath -m "$CUT")" -c "$LANGS" --target-densities "$DENS" "$(cygpath -m "$RES_SRC")" \
        || { echo "aapt2 could not cut the platform's resources down" >&2; exit 1; }
    fi
    cmp -s "$CUT" "$OUT/framework/framework-res.apk" || cp "$CUT" "$OUT/framework/framework-res.apk"
    RES_SAID="the platform's resources for $LANGS at $DENS"
  else
    echo "  (not there: ${RES_SRC#$ROOT/})"
  fi
fi
if [ "$RES" = full ]; then
  if [ -f "$RES_SRC" ]; then
    cmp -s "$RES_SRC" "$OUT/framework/framework-res.apk" || cp "$RES_SRC" "$OUT/framework/framework-res.apk"
    RES_SAID="the platform's resources, whole"
  else
    echo "  (not there: ${RES_SRC#$ROOT/})"
  fi
elif [ "$RES" = none ]; then
  rm -f "$OUT/framework/framework-res.apk"
fi
put "$A9/system/usr/icu/icudt60l.dat" "$OUT/usr/icu"
for f in "$A9/system/usr/share/zoneinfo/"*; do put "$f" "$OUT/usr/share/zoneinfo"; done
# (Each kind of file copied by one cp: a process a file was most of this script's time on Windows.)
LIBS=0
FILES=("$NATIVES/"*.so)
if [ -f "${FILES[0]}" ]; then cp -u "${FILES[@]}" "$OUT/lib/"; LIBS=${#FILES[@]}; fi
[ "$LIBS" -gt 0 ] || echo "  (no native libraries in ${NATIVES#$ROOT/}: libcore will be its bytecode alone)"
# The certificate authorities: core/cacerts (Mozilla's root store as Android lays it out, tools/make-cacerts.py), the
# folder emptied first, so that a root dropped since (Android 9's of 2018, a distrusted one) does not stay in a root made
# before. Android 9's lacked the authorities of most sites' chains today (GTS Root R1 to R4, ISRG Root X2): Transit's
# WebView was refused eight servers at every start (0.1.0.675).
CERTS=0
rm -rf "$OUT/etc/security/cacerts"
mkdir -p "$OUT/etc/security/cacerts"
# (Their times kept, so that a copy of the root made from this one -- tools/build-tests.sh's in WSL -- copies them again only
# when they changed.)
FILES=("$ROOT/core/cacerts/"*.[0-9])
if [ -f "${FILES[0]}" ]; then cp -p "${FILES[@]}" "$OUT/etc/security/cacerts/"; CERTS=${#FILES[@]}; fi
[ "$CERTS" -gt 0 ] || echo "  (no certificates in core/cacerts: tools/make-cacerts.py makes them)"
FONTS=0
FILES=("$A9/system/fonts/"*.ttf)
if [ -f "${FILES[0]}" ]; then mkdir -p "$OUT/fonts"; cp -u "${FILES[@]}" "$OUT/fonts/"; FONTS=${#FILES[@]}; fi
[ "$FONTS" -gt 0 ] || echo "  (no fonts in build/android9/system/fonts: tools/android9-unpack.sh fonts takes them out of the image)"
# The list of the families and their files, which native code reads as Android's own is read: Chromium's Skia (the WebView)
# has no fonts at all without it, and ends on its first text.
if [ -f "$A9/system/etc/fonts.xml" ]; then
  mkdir -p "$OUT/etc"
  cp -u "$A9/system/etc/fonts.xml" "$OUT/etc/"
fi
size() { du -sk "$1" | cut -f1; }
# Android's own Chromium WebView is not part of the root: apps use the native Aurora WebView. A root staged before
# keeps no copy of it.
rm -rf "$OUT/app/webview" "$OUT/lib/libwebviewchromium_plat_support.so"
# The system's libc.so, a library of its own: Android 9's exports, each a stub to the core's function through the
# library's GOT (tools/libc-so.py, tools/build-libc.sh). The loader maps it from this file and binds the app's imports
# of the C library to it (ld/mg_ld.c, "the system's libc.so"); without the NDK it is a file that names it, as the others.
if LIBC=$(bash "$ROOT/tools/build-libc.sh" "$ABI" 2>/dev/null); then
  cmp -s "$LIBC" "$OUT/lib/libc.so" || cp "$LIBC" "$OUT/lib/libc.so"
  # And the linker beside it, which the loader maps as /system/bin/linker (linker64) when it maps libc.so.
  LINKER="$(dirname "$LIBC")/linker"
  [ -f "$LINKER" ] && { cmp -s "$LINKER" "$OUT/lib/linker" || cp "$LINKER" "$OUT/lib/linker"; }
  # And libart.so, the runtime's library, which the loader maps as /system/lib/libart.so (lib64) with them: the JNI
  # functions' tables and stubs, ART's entry points (art::DexFileLoader::OpenCommon...), Runtime::instance_.
  ART="$(dirname "$LIBC")/libart.so"
  [ -f "$ART" ] && { cmp -s "$ART" "$OUT/lib/libart.so" || cp "$ART" "$OUT/lib/libart.so"; }
else
  echo "  (no libc.so of the system's own: tools/build-libc.sh $ABI could not build it -- is the NDK there?)"
fi
# Android 9's own ART, for the apps that run on it (an app's data folder's flag `art`, core/src/artvm/mg_artvm.c;
# docs/ART-PLAN.md), where tools/android9-art.sh and tools/android9-art-run.sh made it: its libraries in lib-art (the
# root's lib keeps Megler's stand-in libart.so), libcore's jars ART runs and Megler's boot additions in framework/art.
if [ "$ABI" = armeabi-v7a ] && [ -f "$A9/lib-art/libart.so" ] && [ -f "$A9/root-art/framework/core-oj.jar" ]; then
  mkdir -p "$OUT/lib-art" "$OUT/framework/art"
  for f in "$A9/lib-art/"*.so; do cmp -s "$f" "$OUT/lib-art/$(basename "$f")" || cp "$f" "$OUT/lib-art/"; done
  for f in "$A9/root-art/framework/"*.jar; do cmp -s "$f" "$OUT/framework/art/$(basename "$f")" || cp "$f" "$OUT/framework/art/"; done
  # Its boot image, where tools/android9-art-image.sh made one: framework/arm/boot.{art,oat,vdex}.
  if [ -f "$A9/image/arm/boot.oat" ]; then
    mkdir -p "$OUT/framework/arm"
    for f in "$A9/image/arm/"boot.*; do cmp -s "$f" "$OUT/framework/arm/$(basename "$f")" || cp "$f" "$OUT/framework/arm/"; done
  fi
  # And Megler's framework compiled against it, beside its DEX files: framework/oat/arm/<name>.{odex,vdex}, which ART takes
  # with each (mg_artvm_add_path). One made for another build of the framework ART does not take: the vdex holds the
  # checksums of the DEX files it was made from, and ART runs a DEX file whose checksum differs without it.
  rm -rf "$OUT/framework/oat"
  if ls "$A9/image/oat/arm/"*.odex > /dev/null 2>&1; then
    mkdir -p "$OUT/framework/oat/arm"
    cp "$A9/image/oat/arm/"* "$OUT/framework/oat/arm/"
  fi
  # And the WebView's and Apache's legacy HTTP client's odex beside them (tools/android9-art-image.sh, image/extra).
  rm -rf "$OUT/app/webview/oat"
  for d in app framework; do [ -d "$A9/image/extra/$d" ] && mkdir -p "$OUT/$d" && cp -r "$A9/image/extra/$d/." "$OUT/$d/"; done
  echo "  ART: lib-art ($(ls "$OUT/lib-art" | wc -l) libraries), framework/art ($(ls "$OUT/framework/art" | wc -l) jars)$([ -f "$OUT/framework/arm/boot.oat" ] && echo ", its boot image")$(ls "$OUT/framework/oat/arm/"*.odex 2>/dev/null | wc -l | sed 's/^0$//; s/^[1-9].*/, & framework odex/')"
fi
# The system's libraries whose functions the core answers itself, each named in lib by a file that says so, as Android has
# them as files in /system/lib: Facebook's SoLoader looks for an app library's system dependencies there before it loads
# it, and Instagram stopped at "couldn't find DSO to load: libz.so". The names are the core's own list (mg_bionic.c,
# mg_bionic_is_system_lib); a library of that name is loaded by its name, whatever its file holds. A file already there
# (libcore's, the WebView's support above, libc.so) is left as it is.
SYSLIBS=0
for name in $(sed -n '/^bool mg_bionic_is_system_lib/,/^}/p' "$ROOT/core/src/bionic/mg_bionic.c" | grep -o '"lib[^"]*\.so"' | tr -d '"'); do
  [ "$name" = libwebviewchromium_plat_support.so ] && continue
  [ -f "$OUT/lib/$name" ] || echo "A library of the system's whose functions the core answers itself (core/src/bionic/mg_bionic.c, mg_bionic_is_system_lib): it is loaded by its name." > "$OUT/lib/$name"
  SYSLIBS=$((SYSLIBS + 1))
done
[ "$SYSLIBS" -gt 0 ] || { echo "no system libraries named in core/src/bionic/mg_bionic.c (mg_bionic_is_system_lib)" >&2; exit 1; }
# The Java framework an app with an Activity runs on, where it has been built (tools/build-framework.sh).
FW="no Java framework"
if [ -f "$ROOT/build/framework/megler-framework.dex" ]; then
  cp -u "$ROOT/build/framework/megler-framework.dex" "$OUT/framework/"
  # Its further DEX files, where it has outgrown one (tools/build-framework.sh), and none that the last build did not write:
  # the runtime adds every one that is there (core/src/drivers/mg_java.c, add_framework_parts).
  for part in "$OUT/framework/"megler-framework-classes*.dex; do
    if [ -f "$part" ] && [ ! -f "$ROOT/build/framework/$(basename "$part")" ]; then rm -f "$part"; fi
  done
  for part in "$ROOT/build/framework/"megler-framework-classes*.dex; do
    if [ -f "$part" ]; then cp -u "$part" "$OUT/framework/"; fi
  done
  # And the list of its methods that are signatures alone (tools/list-stubs.py), whose first calls the runtime says.
  [ ! -f "$ROOT/build/framework/megler-stubs.txt" ] || cp -u "$ROOT/build/framework/megler-stubs.txt" "$OUT/framework/"
  FW="the Java framework"
fi
echo "${OUT#$ROOT/}: $(size "$OUT") KB in all: framework $(size "$OUT/framework") KB ($FW, $RES_SAID), lib $(size "$OUT/lib") KB ($LIBS libraries and $SYSLIBS of the system's named), $CERTS certificates, $FONTS fonts, usr $(size "$OUT/usr") KB"
