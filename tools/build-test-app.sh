#!/usr/bin/env bash
# Builds the test apps of the Java driver: ordinary Android apps, made the way
# an app is made -- aapt2 for the manifest, the resources and the assets,
# javac against the SDK's android.jar, d8, and the NDK for the one that has
# native code -- and not signed (the layer asks no signature of an APK).
#
#   tools/build-test-app.sh [--force] [app]
#
#   core/tests/app/<name>/AndroidManifest.xml, res/, src/, assets/, jni/   ->   build/guest/java/<name>.apk
#
# An app with a file named `splits` is built as a base and split APKs, as for
# Google Play, and bundled: build/guest/java/<name>.apks and <name>.xapk
# (tools/build-split-app.py; the file says what the splits are).
#
# An app with a jni/ folder has native libraries, built by the NDK's clang
# against the NDK's own headers and libraries, as an app's are: armeabi-v7a,
# Thumb-2, softfp. Each jni/<x>.c becomes lib/armeabi-v7a/lib<x>.so; those
# named <x>_dep.c are built first, and every other library is linked against
# them (so that it needs them: DT_NEEDED). Where there is no NDK such an app is
# not built, which is said, and its APK is not there for the tests to run.
#
# An app with a file named `built-by` is left to the script the file names: the
# video app's films are made by ffmpeg (tools/build-video-test.py).
#
# An app with a module-src/ folder carries a second DEX file, made of those
# sources alone, as assets/module.dex: a module of its own, for a class loader
# the app makes (the data app's step delegate-last-scope).
#
# An app with a loader/ folder (an AndroidManifest.xml and res/) carries an
# APK of those resources alone, a package of its own made by aapt2, as
# assets/loader.apk: what the data app's step resources-loader puts over the
# platform's resources with a ResourcesLoader, as Google Play services'
# DynamiteLoader puts a module's.
#
# An app with a carries/ folder (an AndroidManifest.xml and src/) carries an
# APK made of those two alone, as assets/carried.apk: the manifest as aapt2
# links it with no resources, and the sources' classes.dex. It is a split of
# another app -- its manifest names that app's package and the split -- which
# the stand-in for the Play Store (playstore) adds to that app (playclient)
# as the Play Store adds an app's on-demand feature module.
#
# An app with a stubs/ folder is compiled against those classes before
# android.jar's, and they are not in its DEX file: the platform's classes as a
# later Android has them, for code that calls what android.jar has not (the data
# app's step icu-number calls Android 13's android.icu.number), as an app built
# against that Android's SDK does. A class there takes the place of android.jar's
# whole for the compiler: it declares what the app calls of it.
#
# The one picture among the resources (res/drawable/mark.png of `hello`) is
# written by this script the first time, so that the tests know every pixel of
# it: 16 x 16, 8-bit RGBA, the left half opaque orange (255, 128, 0), the
# right half opaque green (0, 160, 64), with a transparent one-pixel border.
#
# Nothing is rebuilt when an APK is newer than its sources, unless --force is
# given. Nothing is downloaded.
#
#   MEGLER_JDK          a JDK's folder (C:\Program Files\Java\jdk1.8.0_202)
#   MEGLER_ANDROID_SDK  an Android SDK (the user's Documents folder)
#   MEGLER_BUILD_TOOLS_VERSION  build-tools version (default 29.0.3)
#   MEGLER_ANDROID_PLATFORM     platform name (default android-29)
#   MEGLER_NDK          an Android NDK (android-ndk-r21e in the user's
#                          Documents folder), for the apps with jni/.
#   MEGLER_TEST_APPS    directory containing the test applications
#   MEGLER_JOBS         maximum number of concurrent builds (default 6)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
JDK="${MEGLER_JDK:-/c/Program Files/Java/jdk1.8.0_202}"
SDK="${MEGLER_ANDROID_SDK:-$USERPROFILE/Documents}"
BUILD_TOOLS_VERSION="${MEGLER_BUILD_TOOLS_VERSION:-29.0.3}"
ANDROID_PLATFORM="${MEGLER_ANDROID_PLATFORM:-android-29}"
BT="$SDK/build-tools/$BUILD_TOOLS_VERSION"
NDK="${MEGLER_NDK:-$USERPROFILE/Documents/android-ndk-r21e}"
NDKCC="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
JAR="$SDK/platforms/$ANDROID_PLATFORM/android.jar"
# (MEGLER_TEST_APPS: another folder of apps, laid out the same: the iOS shell's own, app/ios-tests.)
APPS="${MEGLER_TEST_APPS:-$ROOT/core/tests/app}"
OUT="$ROOT/build/guest/java"
FORCE=0
APP_NAME="${1:-}"
if [ "$APP_NAME" = --force ]; then
  FORCE=1
  APP_NAME="${2:-}"
fi
[ -f "$BT/aapt2.exe" ] && [ -f "$BT/lib/d8.jar" ] && [ -f "$JAR" ] || { echo "no build-tools/$BUILD_TOOLS_VERSION (aapt2.exe, lib/d8.jar) or platforms/$ANDROID_PLATFORM/android.jar in $SDK (MEGLER_ANDROID_SDK)" >&2; exit 1; }
[ -f "$JDK/bin/javac.exe" ] || [ -x "$JDK/bin/javac" ] || { echo "no javac in $JDK (MEGLER_JDK)" >&2; exit 1; }
if [ -n "$APP_NAME" ] && [ ! -d "$APPS/$APP_NAME" ]; then
  echo "unknown test app: $APP_NAME" >&2
  exit 2
fi
m() { cygpath -m "$1"; }
mkdir -p "$OUT"

MARK="$ROOT/core/tests/app/hello/res/drawable/mark.png"
if [ ! -f "$MARK" ]; then
  python - "$(m "$MARK")" <<'EOF'
import struct, sys, zlib
rows = b''
for y in range(16):
    rows += b'\0'
    for x in range(16):
        if x in (0, 15) or y in (0, 15):
            rows += bytes((0, 0, 0, 0))
        elif x < 8:
            rows += bytes((255, 128, 0, 255))
        else:
            rows += bytes((0, 160, 64, 255))
def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)
png = bytes((137, 80, 78, 71, 13, 10, 26, 10)) + chunk(b'IHDR', struct.pack('>IIBBBBB', 16, 16, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b'')
open(sys.argv[1], 'wb').write(png)
EOF
fi

# Each app is built by a process of its own, MEGLER_JOBS at once (each in its own folder, build/guest/java/<name>.tmp); what
# each says is printed when it is done, in the apps' order, and the script fails if any failed.
build_app() {
  local app="$1" name
  name="$(basename "$app")"
  if [ -f "$app/built-by" ]; then
    echo "(the test app $name is built by $(head -1 "$app/built-by"))"
    return 0
  fi
  if [ -f "$app/splits" ]; then
    # An app in several APKs: a base and splits, bundled as an .apks and an .xapk (tools/build-split-app.py says how).
    if [ "$FORCE" = 0 ] && [ -f "$OUT/$name.xapk" ] && [ -z "$(find "$app" "$0" "$ROOT/tools/build-split-app.py" -newer "$OUT/$name.xapk" -type f -print -quit)" ]; then
      echo "build/guest/java/$name.apks and .xapk are newer than their sources"
      return 0
    fi
    CC=-
    [ -f "$NDKCC" ] && CC="$(m "$NDKCC")"
    if [ -d "$app/jni" ] && [ "$CC" = - ]; then
      echo "(no NDK at $NDK (MEGLER_NDK): the test app $name, which has native code, is not built)"
      rm -f "$OUT/$name.apks" "$OUT/$name.xapk" "$OUT/$name-base.apk"
      return 0
    fi
    python "$(m "$ROOT/tools/build-split-app.py")" "$(m "$app")" "$(m "$OUT")" "$(m "$BT")" "$(m "$JAR")" "$(m "$JDK")" "$CC" \
      || { rm -f "$OUT/$name.apks" "$OUT/$name.xapk" "$OUT/$name-base.apk"; echo "the split test app $name could not be built" >&2; exit 1; }
    return 0
  fi
  apk="$OUT/$name.apk"
  if [ "$FORCE" = 0 ] && [ -f "$apk" ] && [ -z "$(find "$app" "$0" -newer "$apk" -type f -print -quit)" ]; then
    echo "build/guest/java/$name.apk is newer than its sources"
    return 0
  fi
  if [ -d "$app/jni" ] && [ ! -f "$NDKCC" ]; then
    echo "(no NDK at $NDK (MEGLER_NDK): the test app $name, which has native code, is not built)"
    rm -f "$apk"
    return 0
  fi
  W="$OUT/$name.tmp"
  rm -rf "$W" && mkdir -p "$W/gen" "$W/classes" "$W/dex" "$W/lib"
  if [ -d "$app/jni" ]; then
    # The libraries first: a failure here should not leave an APK without them.
    NDKFLAGS=(--target=armv7a-linux-androideabi21 -mthumb -O2 -fPIC -shared -Wall -Wextra -Werror=implicit-function-declaration)
    DEPS=()
    for src in "$app"/jni/*_dep.c; do
      [ -f "$src" ] || continue
      lib="$(basename "$src" .c)"
      "$NDKCC" "${NDKFLAGS[@]}" "-Wl,-soname,lib$lib.so" -o "$(m "$W/lib/lib$lib.so")" "$(m "$src")" 2> "$W/ndk.log" \
        || { head -40 "$W/ndk.log" >&2; echo "the NDK failed for $name ($lib)" >&2; exit 1; }
      DEPS+=("-l$lib")
    done
    for src in "$app"/jni/*.c; do
      case "$src" in *_dep.c) continue ;; esac
      lib="$(basename "$src" .c)"
      # (EGL and OpenGL ES only where a library uses them: --as-needed leaves them out of the others' DT_NEEDED.)
      "$NDKCC" "${NDKFLAGS[@]}" "-Wl,-soname,lib$lib.so" -o "$(m "$W/lib/lib$lib.so")" "$(m "$src")" "-L$(m "$W/lib")" "${DEPS[@]}" -llog -landroid -ljnigraphics -ldl \
        -Wl,--as-needed -lEGL -lGLESv2 2> "$W/ndk.log" \
        || { head -40 "$W/ndk.log" >&2; echo "the NDK failed for $name ($lib)" >&2; exit 1; }
    done
  fi
  ASSETS=()
  [ -d "$app/assets" ] && ASSETS=(-A "$(m "$app/assets")")
  "$BT/aapt2.exe" compile --dir "$(m "$app/res")" -o "$(m "$W/res.zip")"
  # (aapt2 leaves PNGs as they are with --no-crunch-like care only when asked; a 16 x 16 one comes out a valid PNG either way.)
  "$BT/aapt2.exe" link -o "$(m "$W/base.apk")" -I "$(m "$JAR")" --manifest "$(m "$app/AndroidManifest.xml")" --java "$(m "$W/gen")" \
    --min-sdk-version 21 --target-sdk-version 28 "${ASSETS[@]}" "$(m "$W/res.zip")" 2>&1 | { grep -v "is compressed" || true; }
  # (android.jar has no java.lang.invoke.LambdaMetafactory, which javac wants to see before it will compile a lambda; the build tools carry it apart.)
  find "$app/src" "$W/gen" -name '*.java' | sed -E 's|^/([a-zA-Z])/|\1:/|; s|.*|"&"|' > "$W/sources.arg"
  BOOT="$(m "$JAR");$(m "$BT/core-lambda-stubs.jar")"
  if [ -d "$app/stubs" ]; then
    mkdir -p "$W/stubs"
    find "$app/stubs" -name '*.java' | sed -E 's|^/([a-zA-Z])/|\1:/|; s|.*|"&"|' > "$W/stubs.arg"
    "$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -bootclasspath "$(m "$JAR")" -d "$(m "$W/stubs")" "@$(m "$W/stubs.arg")" 2> "$W/javac.log" \
      || { grep -v '^Note:\|^warning:' "$W/javac.log" | head -40 >&2; echo "javac failed for $name's stubs" >&2; exit 1; }
    BOOT="$(m "$W/stubs");$BOOT"
  fi
  "$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -bootclasspath "$BOOT" -d "$(m "$W/classes")" "@$(m "$W/sources.arg")" 2> "$W/javac.log" \
    || { grep -v '^Note:\|^warning:' "$W/javac.log" | head -40 >&2; echo "javac failed for $name" >&2; exit 1; }
  (cd "$W/classes" && "$JDK/bin/jar" cf ../classes.jar .)
  "$JDK/bin/java" -cp "$(m "$BT/lib/d8.jar")" com.android.tools.r8.D8 --release --min-api 26 --lib "$(m "$JAR")" --output "$(m "$W/dex")" "$(m "$W/classes.jar")" 2> "$W/d8.log" \
    || { head -40 "$W/d8.log" >&2; echo "d8 failed for $name" >&2; exit 1; }
  MODULE=-
  if [ -d "$app/module-src" ]; then
    mkdir -p "$W/module-classes" "$W/module-dex"
    find "$app/module-src" -name '*.java' | sed -E 's|^/([a-zA-Z])/|\1:/|; s|.*|"&"|' > "$W/module-sources.arg"
    "$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -bootclasspath "$(m "$JAR")" -d "$(m "$W/module-classes")" "@$(m "$W/module-sources.arg")" 2> "$W/javac.log" \
      || { grep -v '^Note:\|^warning:' "$W/javac.log" | head -40 >&2; echo "javac failed for $name's module" >&2; exit 1; }
    (cd "$W/module-classes" && "$JDK/bin/jar" cf ../module.jar .)
    "$JDK/bin/java" -cp "$(m "$BT/lib/d8.jar")" com.android.tools.r8.D8 --release --min-api 26 --lib "$(m "$JAR")" --output "$(m "$W/module-dex")" "$(m "$W/module.jar")" 2> "$W/d8.log" \
      || { head -40 "$W/d8.log" >&2; echo "d8 failed for $name's module" >&2; exit 1; }
    MODULE="$(m "$W/module-dex/classes.dex")"
  fi
  LOADER=-
  if [ -d "$app/loader" ]; then
    # An APK of resources alone, a package of its own: what the app puts over the platform's resources with a ResourcesLoader.
    "$BT/aapt2.exe" compile --dir "$(m "$app/loader/res")" -o "$(m "$W/loader-res.zip")"
    "$BT/aapt2.exe" link -o "$(m "$W/loader.apk")" -I "$(m "$JAR")" --manifest "$(m "$app/loader/AndroidManifest.xml")" \
      --min-sdk-version 21 --target-sdk-version 28 "$(m "$W/loader-res.zip")" 2>&1 | { grep -v "is compressed" || true; }
    [ -f "$W/loader.apk" ] || { echo "aapt2 could not make $name's loader APK" >&2; exit 1; }
    LOADER="$(m "$W/loader.apk")"
  fi
  CARRIED=-
  CARRIEDDEX=-
  if [ -d "$app/carries" ]; then
    # A split APK of another app: a manifest that names that app and the split, linked with no resources, and code.
    mkdir -p "$W/carried-classes" "$W/carried-dex"
    "$BT/aapt2.exe" link -o "$(m "$W/carried.apk")" -I "$(m "$JAR")" --manifest "$(m "$app/carries/AndroidManifest.xml")" 2>&1 | { grep -v "is compressed" || true; }
    [ -f "$W/carried.apk" ] || { echo "aapt2 could not make the APK $name carries" >&2; exit 1; }
    find "$app/carries/src" -name '*.java' | sed -E 's|^/([a-zA-Z])/|\1:/|; s|.*|"&"|' > "$W/carried-sources.arg"
    "$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -bootclasspath "$(m "$JAR")" -d "$(m "$W/carried-classes")" "@$(m "$W/carried-sources.arg")" 2> "$W/javac.log" \
      || { grep -v '^Note:\|^warning:' "$W/javac.log" | head -40 >&2; echo "javac failed for the APK $name carries" >&2; exit 1; }
    (cd "$W/carried-classes" && "$JDK/bin/jar" cf ../carried.jar .)
    "$JDK/bin/java" -cp "$(m "$BT/lib/d8.jar")" com.android.tools.r8.D8 --release --min-api 26 --lib "$(m "$JAR")" --output "$(m "$W/carried-dex")" "$(m "$W/carried.jar")" 2> "$W/d8.log" \
      || { head -40 "$W/d8.log" >&2; echo "d8 failed for the APK $name carries" >&2; exit 1; }
    CARRIED="$(m "$W/carried.apk")"
    CARRIEDDEX="$(m "$W/carried-dex/classes.dex")"
  fi
  python - "$(m "$W/base.apk")" "$(m "$W/dex/classes.dex")" "$(m "$apk")" "$(m "$W/lib")" "$MODULE" "$LOADER" "$CARRIED" "$CARRIEDDEX" <<'EOF'
import os, shutil, sys, zipfile
base, dex, out, libs, module, loader, carried, carried_dex = sys.argv[1:9]
shutil.copyfile(base, out)
if carried != '-':
    with zipfile.ZipFile(carried, 'a', zipfile.ZIP_DEFLATED) as z:
        z.write(carried_dex, 'classes.dex')
with zipfile.ZipFile(out, 'a', zipfile.ZIP_DEFLATED) as z:
    z.write(dex, 'classes.dex')
    if loader != '-':
        z.write(loader, 'assets/loader.apk', zipfile.ZIP_STORED)
    if carried != '-':
        z.write(carried, 'assets/carried.apk', zipfile.ZIP_STORED)
    if module != '-':
        z.write(module, 'assets/module.dex')
        # 3 MB of a pattern that deflates well, byte i being (i * 31 + (i >> 12)) & 255: AssetManager.open inflates an
        # asset this large as it is read (core/framework-overlay/android/content/res/AssetManager.java), checked by the
        # data app's step big-asset.
        z.writestr('assets/big-deflated.bin', bytes(((i * 31 + (i >> 12)) & 255) for i in range(3 << 20)), zipfile.ZIP_DEFLATED)
    for name in sorted(os.listdir(libs)):
        z.write(os.path.join(libs, name), 'lib/armeabi-v7a/' + name)
EOF
  rm -rf "$W"
  echo "built build/guest/java/$name.apk ($(stat -c%s "$apk") bytes: $(python -c "import zipfile,sys; print(' '.join(sorted(zipfile.ZipFile(sys.argv[1]).namelist())))" "$(m "$apk")"))"
}
JOBS="${MEGLER_JOBS:-6}"
LOGS="$OUT/.build-logs"
rm -rf "$LOGS"
mkdir -p "$LOGS"
NAMES=()
RUNNING=0
# (Which apps' APKs are newer than their sources -- most of them, most times -- found in one pass over the sources and one
# over the APKs, and said so here, with no process of their own: this script and build-split-app.py are sources of each.)
declare -A FRESH=()
if [ "$FORCE" = 0 ]; then
  while read -r name; do FRESH[$name]=1; done < <(
    { find "$APPS" -type f -printf 'S %T@ %P\n'; find "$0" "$ROOT/tools/build-split-app.py" -printf 'T %T@ -\n'
      find "$OUT" -maxdepth 1 -type f \( -name '*.apk' -o -name '*.xapk' \) -printf 'O %T@ %f\n'; } |
    awk '$1 == "S" { split($3, p, "/"); if ($2 > src[p[1]]) src[p[1]] = $2 }
         $1 == "T" { if ($2 > tool) tool = $2 }
         $1 == "O" { out[$3] = $2 }
         END { for (a in src) { o = out[a ".apk"]; if (a ".xapk" in out) o = out[a ".xapk"]
                                if (o != "" && o > src[a] && o > tool) print a } }')
fi
for app in "$APPS"/*/; do
  name="${app%/}"
  name="${name##*/}"
  [ -z "$APP_NAME" ] || [ "$name" = "$APP_NAME" ] || continue
  NAMES+=("$name")
  if [ ! -f "$app/built-by" ] && [ -n "${FRESH[$name]:-}" ]; then
    if [ -f "$app/splits" ]; then
      echo "build/guest/java/$name.apks and .xapk are newer than their sources"
    else
      echo "build/guest/java/$name.apk is newer than its sources"
    fi > "$LOGS/$name.log"
    echo 0 > "$LOGS/$name.status"
    continue
  fi
  if [ "$RUNNING" -ge "$JOBS" ]; then
    wait -n 2> /dev/null || true
    RUNNING=$((RUNNING - 1))
  fi
  ( build_app "$app"; echo $? > "$LOGS/$name.status" ) > "$LOGS/$name.log" 2>&1 &
  RUNNING=$((RUNNING + 1))
done
wait
FAILED=0
for name in "${NAMES[@]}"; do
  cat "$LOGS/$name.log"
  [ "$(cat "$LOGS/$name.status" 2> /dev/null)" = 0 ] || FAILED=1
done
rm -rf "$LOGS"
exit $FAILED
