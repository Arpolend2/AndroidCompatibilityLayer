#!/usr/bin/env bash
# Packs Megler for Android (docs/ANDROID.md) without Gradle: one APK for each ABI, build/android/MeglerDroid-<abi>.apk,
# holding everything Megler needs on the phone -- the shell's resources (aapt2) and Java (javac, then d8 for Android 4.4's
# Dalvik), the ABI's native library built by tools/build-android.sh lib <abi> (stripped of its debugging information; the
# unstripped one stays beside it for symbols), the Android root Java apps run on (libcore, the framework, fonts, ICU and
# Chromium's WebView: assets/root/, unpacked by the phone's Megler at its first start, Library.unpackRoot) and the
# self-test's guest code -- aligned and signed. One APK an ABI, as the root's libraries are the ABI's: an APK of all four
# would carry four roots.
#
#   tools/build-android-apk.sh [<abi>...] [--no-webview] [--no-root] [--no-google] [--bitgapps ZIP] [--gms APK]
#                              [--play-store APK] [--microg APK] [--no-settings] [--no-demo] [--debuggable] [--release]
#
#   <abi>          armeabi-v7a, arm64-v8a, x86, x86_64: the ABIs named (else every one whose library is built and whose
#                  root is there)
#   --no-webview   the root without app/webview, Chromium's WebView (some 85 MB): for apps that show no web pages
#   --no-root      without the root: only apps of native code run (a build to try the core quickly)
#   --debuggable   android:debuggable: `adb shell run-as org.megler.droid` reads and writes Megler's files on the phone --
#                  an app's megler.log, its flags (files/apps/<package>/data/flags) -- for looking into an app there. Not
#                  for a build to hand out: anyone with the phone over USB could then read every app's data
#
# And the apps Megler's Windows package brings (tools/build-appx.sh: bitgapps, platform-apps, demo), in assets/bundled/,
# which the phone's Megler puts in place at its first start (Library.installBundled): Google Play services, Google Play
# Store and Android's Settings added to its library, Google Services Framework and microG's Google Play services kept as
# the services the apps are given (PlayerActivity: Google's own, or microG's where an app is set to them), and the demos.
# Google's APKs are not in the repository:
#   --bitgapps ZIP     a BiTGApps archive: its Google Services Framework (no native code: one for every ABI), and its
#                      Google Play services and Play Store where no others are given (32-bit ARM's)
#   --gms APK          Google Play services of the ABI's own variant (tools/bitgapps-check.py refuses another's)
#   --play-store APK   Google Play Store;  --microg APK  microG's Google Play services
#   MEGLER_GOOGLE_APKS a folder laid out as <abi>/com.google.android.gms_*.apk, universal/com.android.vending_*.apk and
#                      universal/microG-GmsCore_*.apk, for those not given (~/Downloads/megler-google-apks);
#                      MEGLER_BITGAPPS the archive where --bitgapps is not given (the newest ~/Downloads/BiTGApps-*.zip)
#   --no-google        none of them;  --no-settings  without Android's Settings (<roots>/apps/android-settings.apk,
#                      tools/android9-unpack.sh settings);  --no-demo  without the demos (build/guest/demo, build/guest/java)
#
# The roots: <roots>/root for armeabi-v7a, <roots>/root-<abi> for the others (tools/dvm-android-root.sh [--abi <abi>]),
# where <roots> is MEGLER_ANDROID_ROOTS, else build/android9 of this checkout, else of the repository's main checkout (a
# worktree has none of its own).
#
# Signed with build/android/megler-debug.keystore, made here the first time, unless MEGLER_ANDROID_KEYSTORE names another
# (MEGLER_ANDROID_KEYPASS its password, MEGLER_ANDROID_KEYALIAS its key).
#
# Environment:
#   MEGLER_ANDROID_SDK   an SDK with build-tools 29.0.3 and platforms/android-30 (C:\Users\User\Documents)
#   MEGLER_JDK           a JDK 8 or later (C:\Program Files\Java\jdk1.8.0_202)
#   MEGLER_LLVM          LLVM's bin, for llvm-strip (C:\Program Files\LLVM\bin)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ABIS=()
RELEASE=0
WEBVIEW=1
WITH_ROOT=1
GOOGLE=1
SETTINGS=1
DEMO=1
DEBUGGABLE=0
BITGAPPS="${MEGLER_BITGAPPS:-}"
GMS_APK=""
PLAY_STORE_APK=""
MICROG_APK=""
while [ $# -gt 0 ]; do
  a="$1"
  shift
  case "$a" in
    --release) RELEASE=1 ;;
    --no-webview) WEBVIEW=0 ;;
    --no-root) WITH_ROOT=0 ;;
    --no-google) GOOGLE=0 ;;
    --no-settings) SETTINGS=0 ;;
    --no-demo) DEMO=0 ;;
    --debuggable) DEBUGGABLE=1 ;;
    --bitgapps|--gms|--play-store|--microg)
      [ $# -gt 0 ] || { echo "$a needs a path" >&2; exit 2; }
      case "$a" in --bitgapps) BITGAPPS="$1" ;; --gms) GMS_APK="$1" ;; --play-store) PLAY_STORE_APK="$1" ;; --microg) MICROG_APK="$1" ;; esac
      shift ;;
    armeabi-v7a|arm64-v8a|x86|x86_64) ABIS+=("$a") ;;
    *) echo "unknown argument: $a" >&2; exit 2 ;;
  esac
done
GOOGLE_APKS="${MEGLER_GOOGLE_APKS:-$HOME/Downloads/megler-google-apks}"
if [ "$GOOGLE" = 1 ] && [ -z "$BITGAPPS" ]; then
  BITGAPPS="$(ls -t "$HOME"/Downloads/BiTGApps-*.zip 2>/dev/null | head -1 || true)"
fi
# The first file of a pattern, or nothing.
first() { local f; for f in "$@"; do if [ -f "$f" ]; then echo "$f"; return 0; fi; done; return 0; }

# Where the roots are.
ROOTS="${MEGLER_ANDROID_ROOTS:-}"
if [ -z "$ROOTS" ]; then
  ROOTS="$ROOT/build/android9"
  if [ ! -d "$ROOTS" ]; then
    MAIN="$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)"
    if [ -n "$MAIN" ] && [ -d "$MAIN/../build/android9" ]; then ROOTS="$(cd "$MAIN/../build/android9" && pwd)"; fi
  fi
fi
root_of() { if [ "$1" = armeabi-v7a ]; then echo "$ROOTS/root"; else echo "$ROOTS/root-$1"; fi; }

if [ ${#ABIS[@]} = 0 ]; then
  for a in armeabi-v7a arm64-v8a x86 x86_64; do
    [ -f "$ROOT/build/android/$a/libmegler.so" ] || continue
    if [ "$WITH_ROOT" = 1 ] && [ ! -d "$(root_of "$a")/framework" ]; then
      echo "  ($a: its library is built, its root is not -- $(root_of "$a"): left out)"
      continue
    fi
    ABIS+=("$a")
  done
fi
[ ${#ABIS[@]} -gt 0 ] || { echo "nothing to pack: tools/build-android.sh lib <abi>, and the ABI's root (tools/dvm-android-root.sh)" >&2; exit 1; }
for a in "${ABIS[@]}"; do
  [ -f "$ROOT/build/android/$a/libmegler.so" ] || { echo "no library for $a: tools/build-android.sh lib $a" >&2; exit 1; }
  if [ "$WITH_ROOT" = 1 ] && [ ! -d "$(root_of "$a")/framework" ]; then
    echo "no Android root for $a at $(root_of "$a"): tools/dvm-android-root.sh$([ "$a" = armeabi-v7a ] || echo " --abi $a"), MEGLER_ANDROID_ROOTS, or --no-root" >&2
    exit 1
  fi
done

SDK="${MEGLER_ANDROID_SDK:-/c/Users/User/Documents}"
BT="$SDK/build-tools/${MEGLER_ANDROID_BUILD_TOOLS:-29.0.3}"
JAR="$SDK/platforms/${MEGLER_ANDROID_PLATFORM:-android-30}/android.jar"
JDK="${MEGLER_JDK:-/c/Program Files/Java/jdk1.8.0_202}"
LLVM="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}"
for f in "$BT/aapt2.exe" "$BT/zipalign.exe" "$BT/lib/d8.jar" "$BT/lib/apksigner.jar" "$JAR" "$JDK/bin/javac.exe"; do
  [ -f "$f" ] || { echo "missing: $f (set MEGLER_ANDROID_SDK / MEGLER_JDK)" >&2; exit 1; }
done
m() { cygpath -m "$1"; }

APP="$ROOT/app/MeglerDroid"
OUT="$ROOT/build/android/apk"
rm -rf "$OUT"
mkdir -p "$OUT/res" "$OUT/gen" "$OUT/classes" "$OUT/dex"
VERSION_NAME="$(sed -n 's/.*android:versionName="\([^"]*\)".*/\1/p' "$APP/AndroidManifest.xml" | head -1)"
# (The version code: the core's build number when there is one, so that each build installs over the last.)
VERSION_CODE="$(cat "$ROOT/app/Megler/build-number.txt" 2>/dev/null | tr -dc 0-9 || true)"
[ -n "$VERSION_CODE" ] || VERSION_CODE=1

# Resources, and R.java for the Java: once, for every ABI's APK.
"$BT/aapt2.exe" compile --dir "$(m "$APP/res")" -o "$(m "$OUT/res/res.zip")"
"$BT/aapt2.exe" link -I "$(m "$JAR")" --manifest "$(m "$APP/AndroidManifest.xml")" -o "$(m "$OUT/resources.apk")" \
  --java "$(m "$OUT/gen")" --min-sdk-version 19 --target-sdk-version 23 --version-code "$VERSION_CODE" --version-name "$VERSION_NAME" --replace-version \
  $([ "$DEBUGGABLE" = 1 ] && echo --debug-mode) --auto-add-overlay "$(m "$OUT/res/res.zip")"

# The Java: as Java 7 for Android 4.4's Dalvik, against Android 11's API (each newer call is behind a check of the device's).
mapfile -t JAVA < <(find "$APP/java" "$OUT/gen" -name '*.java')
JW=()
for j in "${JAVA[@]}"; do JW+=("$(m "$j")"); done
"$JDK/bin/javac.exe" -encoding UTF-8 -source 1.7 -target 1.7 -bootclasspath "$(m "$JAR")" -Xlint:-options -d "$(m "$OUT/classes")" "${JW[@]}"
mapfile -t CLASSES < <(find "$OUT/classes" -name '*.class')
CW=()
for c in "${CLASSES[@]}"; do CW+=("$(m "$c")"); done
"$JDK/bin/java.exe" -cp "$(m "$BT/lib/d8.jar")" com.android.tools.r8.D8 --release --min-api 19 --lib "$(m "$JAR")" --output "$(m "$OUT/dex")" "${CW[@]}"

KS="${MEGLER_ANDROID_KEYSTORE:-$ROOT/build/android/megler-debug.keystore}"
PASS="${MEGLER_ANDROID_KEYPASS:-android}"
ALIAS="${MEGLER_ANDROID_KEYALIAS:-megler}"
if [ ! -f "$KS" ]; then
  [ "$RELEASE" = 0 ] || { echo "a release is signed with a key of its own: set MEGLER_ANDROID_KEYSTORE" >&2; exit 1; }
  "$JDK/bin/keytool.exe" -genkeypair -keystore "$(m "$KS")" -storepass "$PASS" -keypass "$PASS" -alias "$ALIAS" -keyalg RSA -keysize 2048 \
    -validity 10000 -dname "CN=Megler debug" > /dev/null
  echo "made a debug key: $KS"
fi

# The self-test's guest libraries and DEX files, as the Windows package has them in selftest/ (core/src/mg_diag.c): the
# ABI's in assets/selftest/<abi>, the Dalvik runtime's DEX files in assets/selftest/dvm; the phone's Self-test unpacks them
# (PlayerActivity.selfTest). From build/guest (tools/build-guest.sh <abi>, tools/build-dvm-fixtures.sh), or
# MEGLER_GUEST_ROOT; an ABI without them goes without, and its Self-test runs what needs no guest code.
GUEST_ROOT="${MEGLER_GUEST_ROOT:-$ROOT/build/guest}"

for a in "${ABIS[@]}"; do
  echo "== $a"
  W="$OUT/$a"
  mkdir -p "$W/lib/$a" "$W/selftest"
  "$LLVM/llvm-strip.exe" --strip-debug -o "$(m "$W/lib/$a/libmegler.so")" "$(m "$ROOT/build/android/$a/libmegler.so")"
  G="$GUEST_ROOT/$a"
  if [ -f "$G/libt_basic.so" ]; then
    D="$W/selftest/$a"
    mkdir -p "$D"
    cp "$G"/*.so "$D/"
    # (Every file of these two: system/ has the linker beside libc.so and libart.so, a file of no .so -- without it the
    # app's maps had no line of the linker, t_linker_real.)
    for sub in runtime system; do
      if [ -d "$G/$sub" ]; then mkdir -p "$D/$sub"; cp "$G/$sub"/* "$D/$sub/"; fi
    done
    if ls "$G"/*.apk > /dev/null 2>&1; then cp "$G"/*.apk "$D/"; fi
  else
    echo "  (no guest test libraries for $a in $GUEST_ROOT: its Self-test runs without them)"
  fi
  if [ -d "$GUEST_ROOT/armeabi-v7a/dvm" ]; then mkdir -p "$W/selftest/dvm"; cp "$GUEST_ROOT/armeabi-v7a/dvm/"* "$W/selftest/dvm/"; fi
  RFROM=""
  [ "$WITH_ROOT" = 0 ] || RFROM="$(m "$(root_of "$a")")"

  # What Megler brings besides (assets/bundled): Google's apps, Android's Settings, the demos.
  B="$W/bundled"
  mkdir -p "$B"
  if [ "$GOOGLE" = 1 ]; then
    GG="$W/google"
    mkdir -p "$GG"
    if [ -n "$BITGAPPS" ]; then
      [ -f "$BITGAPPS" ] || { echo "no BiTGApps archive at $BITGAPPS" >&2; exit 1; }
      python -I "$(m "$ROOT/tools/bitgapps-extract.py")" "$(m "$BITGAPPS")" "$(m "$GG")"
    fi
    gms="${GMS_APK:-$(first "$GOOGLE_APKS/$a"/com.google.android.gms_*.apk)}"
    store="${PLAY_STORE_APK:-$(first "$GOOGLE_APKS"/universal/com.android.vending_*.apk)}"
    microg="${MICROG_APK:-$(first "$GOOGLE_APKS"/universal/microG-GmsCore_*.apk)}"
    [ -n "$gms" ] && cp "$gms" "$GG/PrebuiltGmsCore.apk" && echo "  Google Play services: $(basename "$gms")"
    [ -n "$store" ] && cp "$store" "$GG/Phonesky.apk" && echo "  Google Play Store: $(basename "$store")"
    [ -n "$microg" ] && cp "$microg" "$GG/MicroGGmsCore.apk" && echo "  microG: $(basename "$microg")"
    chmod u+w "$GG"/*.apk 2> /dev/null || true
    if ls "$GG"/*.apk > /dev/null 2>&1; then
      # (Each the app its name says, and of this ABI: Megler runs its own processor's code alone.)
      python -I "$(m "$ROOT/tools/bitgapps-check.py")" "$a" "$(m "$GG")" ||
        { echo "an APK above is not for $a: give that of $a (--gms, --play-store, --microg; MEGLER_GOOGLE_APKS)" >&2; exit 1; }
      [ -f "$GG/GoogleServicesFramework.apk" ] && { mkdir -p "$B/services/gsf"; mv "$GG/GoogleServicesFramework.apk" "$B/services/gsf/"; }
      [ -f "$GG/MicroGGmsCore.apk" ] && { mkdir -p "$B/services/microg"; mv "$GG/MicroGGmsCore.apk" "$B/services/microg/GmsCore.apk"; }
      mkdir -p "$B/apps"
      for g in PrebuiltGmsCore Phonesky; do [ -f "$GG/$g.apk" ] && mv "$GG/$g.apk" "$B/apps/"; done
      [ -f "$B/services/gsf/GoogleServicesFramework.apk" ] || echo "  WARNING: no Google Services Framework (--bitgapps): Google's apps will not sign in" >&2
    else
      echo "  WARNING: no Google APKs (--bitgapps, --gms, --play-store, --microg, MEGLER_GOOGLE_APKS): none in the APK" >&2
    fi
    rm -rf "$GG"
    if [ "$WITH_ROOT" = 1 ] && [ "$WEBVIEW" = 0 ]; then
      echo "  WARNING: Google's sign-in is a web page in a WebView, and this root has none (--no-webview)" >&2
    fi
  fi
  if [ "$SETTINGS" = 1 ]; then
    S_APK="$ROOTS/apps/android-settings.apk"
    if [ -f "$S_APK" ]; then mkdir -p "$B/apps"; cp "$S_APK" "$B/apps/AndroidSettings.apk"; echo "  Android Settings: $(stat -c %s "$S_APK") bytes"
    else echo "  WARNING: no $S_APK (tools/android9-unpack.sh settings): no Android Settings" >&2; fi
  fi
  if [ "$DEMO" = 1 ]; then
    mkdir -p "$B/apps"
    DEMO_APK="$GUEST_ROOT/demo/megler-demo.apk"
    [ "$a" = armeabi-v7a ] || DEMO_APK="$GUEST_ROOT/demo/$a/megler-demo.apk"
    [ -f "$DEMO_APK" ] && cp "$DEMO_APK" "$B/apps/megler-demo.apk"
    # (The Java demos: this checkout's, else the main checkout's, as the roots are.)
    JAVA_APPS="$GUEST_ROOT/java"
    [ -d "$JAVA_APPS" ] || JAVA_APPS="$ROOTS/../guest/java"
    for d in hello demos gl data network webview; do [ -f "$JAVA_APPS/$d.apk" ] && cp "$JAVA_APPS/$d.apk" "$B/apps/demo-$d.apk"; done
    echo "  demos: $(cd "$B/apps" && ls megler-demo.apk demo-*.apk 2> /dev/null | tr '\n' ' ')"
  fi

  # classes.dex, lib/<abi>, assets/selftest and assets/root into the APK aapt2 made.
  cp "$OUT/resources.apk" "$W/unsigned.apk"
  # (The framework this checkout built, tools/build-framework.sh, in the root's place: a worktree's own changes to it.)
  FW=""
  [ -f "$ROOT/build/framework/megler-framework.dex" ] && FW="$(m "$ROOT/build/framework")"
  python -I - "$(m "$W/unsigned.apk")" "$(m "$OUT/dex/classes.dex")" "$(m "$W/lib")" "$(m "$W/selftest")" "$RFROM" "$WEBVIEW" "$a" "$(m "$B")" "$FW" <<'PY'
import hashlib, os, sys, zipfile
apk, dex, libs, selftest, root, webview, abi, bundled, framework = sys.argv[1:10]
webview = webview == "1"
# What is compressed already is stored as it is: the phone unpacks the root faster.
stored = (".apk", ".jar", ".png", ".webp", ".ttf", ".otf", ".ttc", ".zip", ".gz")
def files(top):
    for base, dirs, names in os.walk(top):
        dirs.sort()
        rel = os.path.relpath(base, top).replace(os.sep, "/")
        for n in sorted(names):
            yield os.path.join(base, n), (n if rel == "." else rel + "/" + n)
with zipfile.ZipFile(apk, "a", zipfile.ZIP_DEFLATED, allowZip64=False) as z:
    z.write(dex, "classes.dex")
    for path, name in files(libs):
        z.write(path, "lib/" + name)
    for path, name in files(selftest):
        z.write(path, "assets/selftest/" + name)
    # (Stored: an APK is compressed already, and the phone copies it out at the speed of its storage.)
    for path, name in files(bundled):
        z.write(path, "assets/bundled/" + name, zipfile.ZIP_STORED)
        print("  bundled: %s (%d MB)" % (name, os.path.getsize(path) >> 20))
    if root:
        digest = hashlib.sha1()
        n = size = 0
        for path, name in files(root):
            if not webview and (name.startswith("app/webview/")):
                continue
            if name == "megler-root.txt":
                continue
            if framework and name.startswith("framework/") and os.path.isfile(os.path.join(framework, name[len("framework/"):])):
                path = os.path.join(framework, name[len("framework/"):])
            st = os.stat(path)
            digest.update(("%s %d %d\n" % (name, st.st_size, int(st.st_mtime))).encode("utf-8"))
            z.write(path, "assets/root/" + name, zipfile.ZIP_STORED if name.lower().endswith(stored) else zipfile.ZIP_DEFLATED)
            n += 1
            size += st.st_size
        # Which root this is: the phone unpacks it again where its copy says another (Library.rootCurrent).
        z.writestr("assets/root/megler-root.txt", "abi=%s\nwebview=%d\nfiles=%d\nid=%s\n" % (abi, webview, n, digest.hexdigest()))
        print("  root: %d files, %d MB%s" % (n, size >> 20, "" if webview else " (no WebView)"))
PY
  "$BT/zipalign.exe" -p -f 4 "$(m "$W/unsigned.apk")" "$(m "$W/aligned.apk")"
  rm -f "$W/unsigned.apk"
  APK="$ROOT/build/android/MeglerDroid-$a.apk"
  "$JDK/bin/java.exe" -jar "$(m "$BT/lib/apksigner.jar")" sign --ks "$(m "$KS")" --ks-pass "pass:$PASS" --ks-key-alias "$ALIAS" \
    --min-sdk-version 19 --out "$(m "$APK")" "$(m "$W/aligned.apk")"
  "$JDK/bin/java.exe" -jar "$(m "$BT/lib/apksigner.jar")" verify --min-sdk-version 19 "$(m "$APK")"
  rm -f "$W/aligned.apk"
  rm -rf "$B"
  echo "built $APK ($(( $(stat -c %s "$APK") >> 20 )) MB; version $VERSION_NAME ($VERSION_CODE))"
done
# (The APK of all ABIs together that an earlier version of this script made: gone, as it carried no root.)
rm -f "$ROOT/build/android/MeglerDroid.apk"
