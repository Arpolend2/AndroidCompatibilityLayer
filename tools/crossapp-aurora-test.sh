#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cflags="$(pkg-config --cflags Qt5Core Qt5Gui Qt5DBus)"
libs="$(pkg-config --libs Qt5Core Qt5Gui Qt5DBus)"
moc aurora/standalone_start.h -o "$scratch/start-moc.cpp"
moc aurora/tests/standalone_start_mock/RuntimeManager/IntentsInvoker -o "$scratch/invoker-moc.cpp"
g++ -std=c++17 -fPIC $cflags -Iaurora/tests/standalone_start_mock \
    aurora/tests/standalone_start_test.cpp aurora/standalone_start.cpp \
    "$scratch/start-moc.cpp" "$scratch/invoker-moc.cpp" $libs -o "$scratch/start-test"
"$scratch/start-test"
moc aurora/standalone_apk_export.h -o "$scratch/export-moc.cpp"
moc aurora/external_apk_install.h -o "$scratch/install-moc.cpp"
moc aurora/install_request_prepare.h -o "$scratch/prepare-moc.cpp"
moc aurora/tests/standalone_apk_export_test.cpp -o "$scratch/standalone_apk_export_test.moc"
g++ -std=c++17 -fPIC $cflags -I"$scratch" aurora/tests/standalone_apk_export_test.cpp \
    aurora/standalone_apk_export.cpp aurora/library_app_index.cpp aurora/standalone_app_mapping.cpp \
    aurora/external_apk_install.cpp aurora/external_apk_path.cpp aurora/install_request_candidate.cpp \
    aurora/install_request_prepare.cpp aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp \
    "$scratch/export-moc.cpp" "$scratch/install-moc.cpp" "$scratch/prepare-moc.cpp" \
    $libs -pthread -o "$scratch/export-test"
QT_QPA_PLATFORM=minimal TMPDIR=/dev/shm dbus-run-session -- "$scratch/export-test"
moc aurora/diagnostic_log.h -o "$scratch/log-moc.cpp"
g++ -std=c++17 -fPIC -D_GNU_SOURCE $cflags aurora/tests/error_log_test.cpp aurora/error_log.cpp \
    aurora/memory_log_bus.cpp aurora/diagnostic_log.cpp "$scratch/log-moc.cpp" \
    $libs -pthread -o "$scratch/log-test"
TMPDIR=/dev/shm dbus-run-session -- "$scratch/log-test"
