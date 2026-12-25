#!/bin/sh
set -eu
cd "$(dirname "$0")"
if ! grep -Fq 'N("ANativeWindow_setBuffersDataSpace", g_nw_set_dataspace)' ../../src/ndk/mg_ndk.c; then
    echo "ANativeWindow_setBuffersDataSpace is not registered" >&2
    exit 1
fi
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    window_test.c -Wl,--gc-sections -pthread -lm -o "$dir/window-test"
"$dir/window-test"
