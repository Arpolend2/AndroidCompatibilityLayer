#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
out=$(mktemp -d)
trap 'rm -f "$out/surface_gpu_swap_test"; rmdir "$out"' EXIT
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    "$root/core/tests/surface-gpu-swap/surface_gpu_swap_test.c" \
    -Wl,--gc-sections -pthread -lm -o "$out/surface_gpu_swap_test"
"$out/surface_gpu_swap_test"
