#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -Werror=incompatible-pointer-types -ffunction-sections -fdata-sections \
    known_test.c -Wl,--gc-sections -o "$dir/known-test"
"$dir/known-test"
