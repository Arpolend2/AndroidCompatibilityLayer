#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
printf 'test APK' > "$scratch/base.apk"
cc -w -O0 -std=gnu11 -D_GNU_SOURCE -DMEGLER_NO_EMBEDDED_TESTS \
    -ffunction-sections -fdata-sections -Icore/include -Icore/src \
    -Icore/third_party/zlib -Iaurora/sqlite tools/crossapp-native-test.c \
    $(find core/src -name '*.c' ! -path 'core/src/apk/mg_apk.c') \
    $(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c') \
    -Wl,--gc-sections -lm -pthread -ldl -o "$scratch/native-test"
"$scratch/native-test" "$scratch" "$scratch/base.apk"
