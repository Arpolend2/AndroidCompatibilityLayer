#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -Werror=incompatible-pointer-types -ffunction-sections -fdata-sections \
    input_test.c -Wl,--gc-sections -o "$dir/input-test"
"$dir/input-test"
