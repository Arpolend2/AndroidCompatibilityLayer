#!/bin/sh
set -eu
root="$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)"
out="${1:?Pass an isolated output directory}"
mkdir -p "$out"
moc "$root/aurora/native_text_input.h" -o "$out/moc_native_text_input.cpp"
g++ -std=c++11 -fPIC "$root/aurora/native_text_input.cpp" \
    "$root/aurora/tests/native_text_input_test.cpp" "$out/moc_native_text_input.cpp" \
    -o "$out/native-text-input-test" $(pkg-config --cflags --libs Qt5Quick Qt5Qml Qt5Gui Qt5Core)
QT_QPA_PLATFORM=minimal QT_QUICK_BACKEND=software "$out/native-text-input-test"
