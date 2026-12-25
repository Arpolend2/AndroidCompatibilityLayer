#!/bin/bash
# Builds the core's tests for iOS and runs them on the device on USB, inside WSL:
#   bash tools/ios-run-tests.sh [-- extra arguments for mg_tests]
#
# The program and the guest test libraries (tools/build-guest.sh, run on
# Windows) go to /var/mobile/megler-tests; the tests run there as root, as
# Megler's own process will run its apps, and print to the terminal.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${MEGLER_IOS_BUILD:-$HOME/megler-ios-build}"
EXTRA=()
while [ $# -gt 0 ]; do
  case "$1" in
    --) shift; EXTRA=("$@"); break ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
bash "$ROOT/tools/ios-build-tests.inner.sh" "$ROOT" "$OUT"
. "$ROOT/tools/ios-device.sh"
[ -f "$ROOT/build/guest/armeabi-v7a/libt_basic.so" ] || { echo "no guest libraries: run tools/build-guest.sh on Windows first" >&2; exit 1; }
dev_ssh 'rm -rf /var/mobile/megler-tests/scratch /var/mobile/megler-tests/guest; mkdir -p /var/mobile/megler-tests/guest'
dev_put "$OUT/mg_tests" /var/mobile/megler-tests/mg_tests
# The guest libraries with their folders (runtime/, system/: the system's libc.so, libart.so and linker, tools/build-libc.sh).
(cd "$ROOT/build/guest/armeabi-v7a" && tar -cf - .) | dev_ssh 'tar -C /var/mobile/megler-tests/guest -xf -'
dev_ssh "cd /var/mobile/megler-tests && ./mg_tests guest scratch ${EXTRA[*]:-} 2>&1"
