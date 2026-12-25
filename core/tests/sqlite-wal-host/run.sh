#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT HUP INT TERM
cc ../microg-binder-boundary/sqlite-wal-fixture.c -lsqlite3 -o "$dir/fixture"
cc -D_GNU_SOURCE -DMG_HAVE_SQLITE=1 -std=gnu11 -ffunction-sections -fdata-sections \
    wal_test.c ../../src/sqlite/mg_sqlite.c ../../src/host/mg_host_posix.c \
    ../../src/host/mg_host_common.c ../../src/mg_base.c \
    -Wl,--gc-sections -lsqlite3 -pthread -ldl -lm -o "$dir/wal-test"
"$dir/fixture" "$dir/probe.db"
"$dir/fixture" "$dir/write.db"
"$dir/fixture" "$dir/fail.db"
test -s "$dir/probe.db-wal"
before="$(sha256sum "$dir/probe.db" "$dir/probe.db-wal")"
before_fail="$(sha256sum "$dir/fail.db" "$dir/fail.db-wal")"
"$dir/wal-test" "$dir/probe.db" "$dir/write.db" "$dir/fail.db"
test -s "$dir/probe.db-wal"
test "$before" = "$(sha256sum "$dir/probe.db" "$dir/probe.db-wal")"
test "$before_fail" = "$(sha256sum "$dir/fail.db" "$dir/fail.db-wal")"
test ! -e "$dir/write.db-wal"
