#!/bin/sh
set -eu
root="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
out="${1:?Pass an isolated output directory}"
mkdir -p "$out"
gcc -std=gnu11 -ffunction-sections -fdata-sections -I"$root/core/include" -I"$root/core/src" \
    "$root/core/tests/native-text/native_text_queue_test.c" -Wl,--gc-sections -pthread -o "$out/native-text-queue-test"
"$out/native-text-queue-test"
