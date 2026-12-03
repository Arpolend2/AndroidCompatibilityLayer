#!/bin/sh
set -eu

if [ "$#" -ne 1 ]; then
    echo "Usage: sh tools/preview-cover-test.sh <build-dir>" >&2
    exit 2
fi

build_dir=$(CDPATH= cd -- "$1" && pwd)
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)

"$build_dir/android_compatibility_layer_preview_cover_media_test"
QT_QPA_PLATFORM=minimal QT_QUICK_BACKEND=software \
    "$build_dir/android_compatibility_layer_preview_cover_qml_test" "$source_dir/qml/Preview.qml"
QT_QPA_PLATFORM=minimal dbus-run-session -- sh -c \
    'export DBUS_SYSTEM_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"; exec "$@"' sh \
    "$build_dir/android_compatibility_layer_preview_cover_runtime_test"
