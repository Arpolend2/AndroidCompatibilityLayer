#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
dex=${1:-build/shared-libraries/android.test.base.dex}
test -f "$dex"
mkdir -p build/process-library-host-test
cc -w -O0 -std=gnu11 -D_GNU_SOURCE -DMEGLER_NO_EMBEDDED_TESTS \
    -ffunction-sections -fdata-sections -Icore/include -Icore/src \
    -Icore/third_party/zlib -Iaurora/sqlite \
    tools/process-shared-libraries-test.c \
    $(find core/src -name '*.c') \
    $(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c') \
    -Wl,--gc-sections -lm -pthread -ldl \
    -o build/process-library-host-test/process_test
build/process-library-host-test/process_test "$dex"
