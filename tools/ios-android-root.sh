#!/bin/bash
# Puts the Android root -- what an app written in Java runs on: Android 9's libcore, Megler's framework, the platform's
# resources, ICU's data, the time zones, the fonts -- on the device, inside WSL:
#   bash tools/ios-android-root.sh [FROM]
#
# FROM is a root as tools/dvm-android-root.sh puts one together for the phones (build/android9/root when none is named:
# Android 9's files out of Google's emulator image, libcore's natives built for ARMv7, the same 32-bit ARM code here),
# with its framework (framework/megler-framework*.dex, platform-framework*.dex). Where tools/build-framework.sh has
# built one since (build/framework/megler-framework*.dex), that is put in its place. Android's
# WebView (app/webview, 83 MB, Chromium in several processes) is left out: an iPad 2 has 512 MB. It goes to
# /var/mobile/Library/Megler/android, where the app looks for it (app/ios/MGPlayerViewController.m).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FROM="${1:-$ROOT/build/android9/root}"
STAGE="${MEGLER_IOS_BUILD:-$HOME/megler-ios-build}/android-root"
[ -f "$FROM/framework/megler-framework.dex" ] || [ -f "$ROOT/build/framework/megler-framework.dex" ] \
  || { echo "no framework/megler-framework.dex in $FROM, and none built here (tools/build-framework.sh)" >&2; exit 1; }
rm -rf "$STAGE"
mkdir -p "$STAGE"
(cd "$FROM" && tar -cf - --exclude=./app .) | (cd "$STAGE" && tar -xf -)
if ls "$ROOT"/build/framework/megler-framework*.dex > /dev/null 2>&1; then
  rm -f "$STAGE"/framework/megler-framework*.dex
  cp "$ROOT"/build/framework/megler-framework*.dex "$STAGE/framework/"
  echo "android root: the framework built by tools/build-framework.sh ($(ls "$ROOT"/build/framework/megler-framework*.dex | wc -l) DEX files)"
fi
echo "android root: $(du -sh "$STAGE" | cut -f1) to the device"
. "$ROOT/tools/ios-device.sh"
(cd "$STAGE" && tar -cf - .) | dev_ssh 'rm -rf /var/mobile/Library/Megler/android && mkdir -p /var/mobile/Library/Megler/android && tar -C /var/mobile/Library/Megler/android -xf - && chown -R mobile:mobile /var/mobile/Library/Megler/android && du -sh /var/mobile/Library/Megler/android'
