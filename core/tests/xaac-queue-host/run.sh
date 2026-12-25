#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    queue_test.c -Wl,--gc-sections -pthread -lm -o "$dir/queue-test"
"$dir/queue-test"
