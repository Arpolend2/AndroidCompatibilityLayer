#!/usr/bin/env bash
# Builds the Java framework an app with an Activity runs on: android.* written
# in Java on top of libcore, with its native side in megler.* classes that the
# core answers (core/src/drivers/mg_java*.c).
#
#   tools/build-framework.sh [--force]
#
# The sources are the framework's own (core/framework: src, gen-src, and stubs
# to compile against; core/framework/NOTICE says where it came from), with the
# overlay on top (core/framework-overlay): a file there replaces the file of the
# same path under src or gen-src, and a path that is in neither is added. Each
# overlay file says at its top why it differs.
#
# A second kind of overlay file adds to a class without replacing its file:
# X.java.members holds members -- methods, fields -- that are put into the
# original's X.java (or the overlay's own, if it has one) just before the
# closing brace of the file's last, outermost class. It is for the platform's
# public members that the original's class does not have and an app calls: a
# NoSuchMethodError where Android has a method. Copying a file of two thousand
# lines to add three would hide what was added; this way the overlay holds only
# that. The file begins with comment lines that say what is added and why.
#
# A third kind takes a file of the original's away: X.java.removed, whose
# lines are comments that say why, means the original's X.java (under src or
# gen-src) is not compiled at all. It is for a class of the original's that
# has no place beside what the overlay brings in its stead: the WebView's own
# glue classes, which the WebView's APK carries, and the original's helpers of
# a WebView over WKWebView, which the overlay's android.webkit does not use.
#
# javac, then d8, with what this PC has. The generated files of gen-src are
# kept as they are; nothing regenerates them here.
#
#   out: build/framework/megler-framework.dex   (tools/dvm-android-root.sh puts
#        it in the Android root as framework/megler-framework.dex), and
#        megler-framework-classes2.dex and on where the framework has outgrown
#        one DEX file (65536 methods, fields or types)
#
# A verified content-addressed DEX bundle is reused unless --force is given.
# Nothing is downloaded.
#
#   MEGLER_JDK          a JDK's folder (C:\Program Files\Java\jdk1.8.0_202)
#   MEGLER_ANDROID_SDK  an Android SDK with build-tools 29.0.3 and
#                          platforms/android-29 (the user's Documents folder)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW="$ROOT/core/framework"
JDK="${MEGLER_JDK:-/c/Program Files/Java/jdk1.8.0_202}"
SDK="${MEGLER_ANDROID_SDK:-$USERPROFILE/Documents}"
BUILD_TOOLS="${MEGLER_BUILD_TOOLS_VERSION:-29.0.3}"
PLATFORM="${MEGLER_ANDROID_PLATFORM:-android-29}"
D8="$SDK/build-tools/$BUILD_TOOLS/lib/d8.jar"
LIB="$SDK/platforms/$PLATFORM/android.jar"
OVERLAY="$ROOT/core/framework-overlay"
OUT="$ROOT/build/framework"
DEX="$OUT/megler-framework.dex"
CACHE="$OUT/.cache"
FORCE=0
[ "${1:-}" = --force ] && FORCE=1
[ "$#" -le 1 ] && { [ "$#" = 0 ] || [ "$FORCE" = 1 ]; } || { echo "Usage: $0 [--force]" >&2; exit 2; }
[ -x "$JDK/bin/javac" ] || [ -f "$JDK/bin/javac.exe" ] || { echo "no javac in $JDK (MEGLER_JDK)" >&2; exit 1; }
[ -f "$D8" ] && [ -f "$LIB" ] || { echo "no build-tools/$BUILD_TOOLS/lib/d8.jar or platforms/$PLATFORM/android.jar in $SDK (MEGLER_ANDROID_SDK)" >&2; exit 1; }

mkdir -p "$OUT"
LOCK="$OUT/.framework-build-lock"
mkdir "$LOCK" 2>/dev/null || { echo "Framework build already running or lock remains: $LOCK" >&2; exit 1; }
WORK="$(mktemp -d "$OUT/.framework-work-XXXXXXXX")"
trap 'rm -rf "$WORK"; rmdir "$LOCK"' EXIT
mkdir -p "$WORK/stubs" "$WORK/classes" "$WORK/dex"
# javac is a Windows program: it is given the lists as files, with drive letters and forward slashes.
m() { cygpath -m "$1"; }
cache() { python "$ROOT/tools/framework-cache.py" "$@"; }
key() {
  cache key "$(m "$ROOT")" "$(m "$JDK")" "$(m "$D8")" "$(m "$LIB")" \
    "$(m "$SDK/build-tools/$BUILD_TOOLS/dexdump.exe")" "$(m "$SDK/build-tools/$BUILD_TOOLS/dexdump")" \
    "$(m "$SDK/platforms/android-35/android.jar")" "$(m "$SDK/platforms/android-29/android.jar")"
}
check_finals() {
  local dir="$1" dexdump sdkjar
  dexdump="$SDK/build-tools/$BUILD_TOOLS/dexdump.exe"; [ -x "$dexdump" ] || dexdump="${dexdump%.exe}"
  sdkjar="$SDK/platforms/android-35/android.jar"; [ -f "$sdkjar" ] || sdkjar="$SDK/platforms/android-29/android.jar"
  if [ -x "$dexdump" ] && [ -f "$sdkjar" ]; then
    "${MEGLER_PYTHON:-python}" -I "$ROOT/tools/framework-finals.py" "$dexdump" "$sdkjar" "$dir"/megler-framework*.dex > "$OUT/finals.txt" ||
      { cat "$OUT/finals.txt"; echo "the framework makes final what Android leaves open (tools/framework-finals.py)" >&2; return 1; }
  else
    echo "framework final-method check skipped: dexdump or Android SDK jar unavailable" >&2
  fi
}
START=$SECONDS
KEY="$(key)"
echo "framework timing: fingerprint=$((SECONDS - START))s"

START=$SECONDS
python "$ROOT/tools/framework-sources.py" "$(m "$FW")" "$(m "$OVERLAY")" "$(m "$OUT")"
echo "framework timing: sources=$((SECONDS - START))s"
if [ "$FORCE" = 0 ]; then
  START=$SECONDS
  status=0
  cache restore "$(m "$CACHE")" "$KEY" "$(m "$WORK")" || status=$?
  if [ "$status" = 0 ]; then
    check_finals "$WORK"
    [ "$KEY" = "$(key)" ] || { echo "Framework inputs changed during cache restore" >&2; exit 1; }
    cache install "$(m "$WORK")" "$(m "$OUT")"
    echo "framework timing: cache_restore=$((SECONDS - START))s"
    exit 0
  fi
  [ "$status" = 1 ] || exit "$status"
fi

START=$SECONDS
"$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -d "$(m "$WORK/stubs")" "@$(m "$OUT/stubs.arg")" 2> "$OUT/javac-stubs.log" \
  || { grep -v '^Note:\|^warning:' "$OUT/javac-stubs.log" | head -40 >&2; echo "javac failed on the stubs" >&2; exit 1; }
echo "framework timing: javac_stubs=$((SECONDS - START))s"
START=$SECONDS
"$JDK/bin/javac" -nowarn -source 8 -target 8 -encoding UTF-8 -Xmaxerrs 200 -cp "$(m "$WORK/stubs")" -d "$(m "$WORK/classes")" "@$(m "$OUT/sources.arg")" 2> "$OUT/javac.log" \
  || { grep -v '^Note:\|^warning:' "$OUT/javac.log" | head -60 >&2; echo "javac failed (build/framework/javac.log)" >&2; exit 1; }
echo "framework timing: javac_classes=$((SECONDS - START))s"
START=$SECONDS
(cd "$WORK/classes" && "$JDK/bin/jar" cf ../classes.jar .)
echo "framework timing: jar=$((SECONDS - START))s"
echo "framework: $(find "$WORK/classes" -name '*.class' | wc -l) classes compiled"
# The methods that are signatures alone, for the runtime to say when an app first calls one (tools/list-stubs.py).
START=$SECONDS
python "$ROOT/tools/list-stubs.py" "$(m "$WORK/classes")" "$(m "$OUT/sources.txt")" "$(m "$FW")" "$(m "$OVERLAY")" "$(m "$WORK/megler-stubs.txt")" \
  || { echo "tools/list-stubs.py failed" >&2; exit 1; }
echo "framework timing: list_stubs=$((SECONDS - START))s"
# --min-api 26 as the original: interfaces keep their default and static methods; lambdas become classes.
START=$SECONDS
"$JDK/bin/java" -cp "$(m "$D8")" com.android.tools.r8.D8 --release --min-api 26 --lib "$(m "$LIB")" --output "$(m "$WORK/dex")" "$(m "$WORK/classes.jar")" 2> "$OUT/d8.log" \
  || { head -40 "$OUT/d8.log" >&2; echo "d8 failed (build/framework/d8.log)" >&2; exit 1; }
echo "framework timing: d8=$((SECONDS - START))s"
# A DEX file holds 65536 methods, fields and types of each kind at most, and d8 writes another once the framework has
# more (65514 methods in the first, 2026-11-08): the first is megler-framework.dex, the others megler-framework-
# classes2.dex and on beside it, which the runtime adds after it (core/src/drivers/mg_java.c, add_framework_parts) --
# none left of a build that wrote more of them.
mv "$WORK/dex/classes.dex" "$WORK/megler-framework.dex"
PARTS=1
while [ -f "$WORK/dex/classes$((PARTS + 1)).dex" ]; do
  PARTS=$((PARTS + 1))
  mv "$WORK/dex/classes$PARTS.dex" "$WORK/megler-framework-classes$PARTS.dex"
done
START=$SECONDS
[ "$KEY" = "$(key)" ] || { echo "Framework inputs changed during build; refusing to publish" >&2; exit 1; }
check_finals "$WORK"
[ "$KEY" = "$(key)" ] || { echo "Framework inputs changed during final-method check; refusing to publish" >&2; exit 1; }
cache publish "$(m "$CACHE")" "$KEY" "$(m "$WORK")" "$(m "$OUT")"
echo "framework timing: publish=$((SECONDS - START))s"
MORE=""
if [ "$PARTS" = 2 ]; then
  MORE=" and a second DEX file of it (megler-framework-classes2.dex, $(( $(stat -c%s "$OUT/megler-framework-classes2.dex") / 1024 )) KB)"
elif [ "$PARTS" -gt 2 ]; then
  MORE=" and $((PARTS - 1)) more DEX files of it (megler-framework-classes2.dex to classes$PARTS.dex, $(( $(cat "$OUT"/megler-framework-classes*.dex | wc -c) / 1024 )) KB)"
fi
echo "built build/framework/megler-framework.dex ($(( $(stat -c%s "$DEX") / 1024 )) KB)$MORE"
