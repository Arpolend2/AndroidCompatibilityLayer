#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -f "$out/audio_test"; rmdir "$out"' EXIT
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    "$root/core/tests/audio-native/audio_test.c" \
    "$root/core/src/ndk/mg_audio.c" "$root/core/src/ndk/mg_opensles.c" \
    "$root/core/src/host/mg_host_posix.c" \
    -Wl,--gc-sections -Wl,--wrap=mg_thread_start -pthread -lm -o "$out/audio_test"
"$out/audio_test"
