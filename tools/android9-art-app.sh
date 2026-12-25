#!/bin/bash
# Runs one of Megler's Java test apps (core/tests/app/<app>) on ART instead of Megler's own runtime, in WSL under qemu-arm
# (docs/ART-PLAN.md, milestone 3): the flag `art` in the app's data folder, ART's libraries and libcore's jars in the test
# Android root (lib-art: the root's lib has Megler's own stand-in libart.so).
#
#   tools/android9-art-app.sh <app> [more of mg_tests --java's arguments]     (from Git Bash)
#
# Before it: tools/build-tests.sh arm (the apps, the Android root and mg_tests in WSL), tools/android9-art.sh (ART) and
# tools/android9-art-run.sh once (it makes libcore's jars in build/android9/root-art).
#
#   MEGLER_WSL_BUILD    where tools/build-tests.sh built (~/megler-build)
#   MEGLER_QEMU_CPU     cortex-a7, as the phones are
#   MEGLER_ART_FLAGS    more of Megler's flags for the run, by name (as "trace-stacks trace-native-stacks")
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
APP="${1:?the test app, as core/tests/app names it (hello)}"; shift
A9=build/android9
CPU="${MEGLER_QEMU_CPU:-cortex-a7}"
WB="${MEGLER_WSL_BUILD:-~/megler-build}"
WB="\$HOME${WB#\~}"
for f in libart.so libdexfile.so libopenjdkjvm.so; do [ -f "$A9/lib-art/$f" ] || { echo "no $A9/lib-art/$f: run tools/android9-art.sh" >&2; exit 1; }; done
[ -f "$A9/root-art/framework/core-oj.jar" ] || { echo "no $A9/root-art/framework/core-oj.jar: run tools/android9-art-run.sh once" >&2; exit 1; }
w() { echo "/mnt/$(echo "${1:1:1}" | tr A-Z a-z)${1:2}"; }
R="$(w "$ROOT")"
echo "=== $APP on ART, under qemu-arm ($CPU) ==="
# (The extra flags' paths made here: wsl.exe hands its command line to a shell of its own first, which would take a
# variable of the loop's own for one of its, empty.)
# The two apps that work together run as tools/build-tests.sh runs them: crossapp with plugin among the phone's apps, then
# plugin in crossapp's data folder, started for the activity crossapp asked for (its launch-request.txt).
DATA="$WB/java-data-art-$APP"
ENVS=""
FRESH=1
case "$APP" in
  crossapp) ENVS="MG_JAVA_OTHER_APKS=$WB/plugin.apk" ;;
  plugin) DATA="$WB/java-data-art-crossapp"; FRESH=0; ENVS="MG_JAVA_START_ACTIVITY=@$DATA/launch-request.txt" ;;
esac
# (MEGLER_ART_KEEP=1: on the data folder an earlier run left, as phoenix's runs are: phoenix - 0 480x800@160 first, then
# second, third and stale with MEGLER_ART_KEEP=1.)
[ "${MEGLER_ART_KEEP:-0}" = 1 ] && FRESH=0
EXTRA_FLAGS=""
for f in ${MEGLER_ART_FLAGS:-}; do EXTRA_FLAGS="$EXTRA_FLAGS $DATA/flags/$f"; done
MSYS_NO_PATHCONV=1 wsl.exe -- bash -c "set -e
  [ -f $WB/$APP.apk ] || { echo 'no $WB/$APP.apk: run tools/build-tests.sh arm'; exit 1; }
  mkdir -p $WB/android-root/framework/art $WB/android-root/lib-art
  cp -u '$R/$A9/lib-art/'*.so $WB/android-root/lib-art/
  cp -u '$R/$A9/root-art/framework/'*.jar $WB/android-root/framework/art/
  if [ $FRESH = 1 ]; then rm -rf $DATA; fi
  mkdir -p $DATA/flags && touch $DATA/flags/art $EXTRA_FLAGS
  cd $WB && $ENVS qemu-arm -cpu $CPU -L /usr/arm-linux-gnueabihf $WB/mg_tests --java $APP $WB/$APP.apk $DATA $WB/android-root - $*" \
  2>&1 | tee "$A9/art-app-$APP.log"
