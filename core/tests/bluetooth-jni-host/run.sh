#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    bluetooth_test.c -Wl,--gc-sections -o "$dir/bluetooth-test"
"$dir/bluetooth-test"
