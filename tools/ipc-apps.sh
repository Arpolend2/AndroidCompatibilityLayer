#!/bin/bash
# Two apps' processes and the channel between them (megler.Ipc, docs/MICROG.md "A process of their own"), under qemu-arm in
# WSL: the test app ipchost started first, with the flag ipc-host-scan (it takes up the channels made for it, which no shell
# asks it to here), then ipcclient, which binds ipchost's service over a channel (the flag ipc-bind-megler.test.ipchost) and
# checks Binder's ways between two processes, the host's end last. Both on one data folder, as two packages of Megler's
# share the publisher's folder. The result is ipcclient's line "IpcClient: PASS".
#
#   tools/ipc-apps.sh [art]     (from Git Bash; after tools/build-tests.sh arm, which builds the apps and mg_tests in WSL)
#
#   MEGLER_WSL_BUILD    where tools/build-tests.sh built (~/megler-build)
#   art                 both apps on ART (the root's lib-art and root-art, as tools/android9-art-app.sh has them)
set -uo pipefail
if [ -z "${WSL_DISTRO_NAME:-}" ]; then
  # (On Windows: this script again, in WSL, with the repository's path and the build folder.)
  ROOT="$(cd "$(dirname "$0")/.." && pwd)"
  w() { echo "/mnt/$(echo "${1:1:1}" | tr A-Z a-z)${1:2}"; }
  WB="${MEGLER_WSL_BUILD:-~/megler-build}"
  OUT="$ROOT/build/ipc-apps${1:+-$1}.log"
  MSYS_NO_PATHCONV=1 wsl.exe -- bash "$(w "$ROOT")/tools/ipc-apps.sh" "$(w "$ROOT")" "$WB" "${1:-}" > "$OUT" 2>&1
  grep -a -E "IpcClient: |IpcHost: |MeglerIpc: |client exit|host exit" "$OUT" | cut -c1-240
  grep -aq "IpcClient: PASS" "$OUT" && { echo "ipc-apps: PASS ($OUT)"; exit 0; }
  echo "ipc-apps: FAIL ($OUT)"
  exit 1
fi
R="$1"
WB="$2"
# (wsl.exe's own shell may have made "~/..." the home's path already)
case "$WB" in "~"*) WB="$HOME${WB#\~}" ;; esac
ART="${3:-}"
for a in ipchost ipcclient; do cp -u "$R/build/guest/java/$a.apk" "$WB/" || exit 1; done
if [ "$ART" = art ]; then
  mkdir -p "$WB/android-root/lib-art" "$WB/android-root/framework/art"
  cp -u "$R/build/android9/lib-art/"*.so "$WB/android-root/lib-art/"
  cp -u "$R/build/android9/root-art/framework/"*.jar "$WB/android-root/framework/art/"
fi
DATA="$WB/java-data-ipc$ART"
rm -rf "$DATA"; mkdir -p "$DATA/flags"
touch "$DATA/flags/ipc-host-scan" "$DATA/flags/ipc-bind-megler.test.ipchost"
[ "$ART" = art ] && touch "$DATA/flags/art"
cd "$WB"
timeout 600 qemu-arm -cpu cortex-a7 -L /usr/arm-linux-gnueabihf "$WB/mg_tests" --java app "$WB/ipchost.apk" "$DATA" "$WB/android-root" - 0 480x800@160 wait:240000 > "$WB/ipc-host$ART.log" 2>&1 &
host=$!
sleep 3
timeout 600 qemu-arm -cpu cortex-a7 -L /usr/arm-linux-gnueabihf "$WB/mg_tests" --java app "$WB/ipcclient.apk" "$DATA" "$WB/android-root" - 0 480x800@160 wait:150000 > "$WB/ipc-client$ART.log" 2>&1
echo "client exit $?"
kill $host 2>/dev/null; wait $host
echo "host exit $?"
echo '==== host'; cat "$WB/ipc-host$ART.log"
echo '==== client'; cat "$WB/ipc-client$ART.log"
rm -rf "$DATA"
