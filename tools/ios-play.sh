#!/bin/bash
# Runs an APK in Megler on the device on USB, nobody touching it, and brings back what it showed, inside WSL:
#   bash tools/ios-play.sh [--build] APK_FILE_NAME [SECONDS [STEP...]]
#
# --build builds and installs the package first (tools/build-ios.sh --install). Then: the flags autorun (the APK, by
# its file name in /var/mobile/Media/Megler) and shots are set, Megler is ended if it runs and opened again (uiopen
# megler://), and after SECONDS (default 40) its log and the frames it wrote (flag shots: at 3, 6, 10, ... seconds) are
# copied to build/play/ and Megler is ended.
#
# Each STEP is a flag of the player's script (MGPlayerViewController.m), set for this run only: px-S-X-Y (a tap at X,Y of
# the app's surface at second S), key-S-C (Android's key C), text-S-WORD (WORD typed, "_" for a space), turn-S-R (the
# device turned to UIInterfaceOrientation R), answer-S-B (the question up answered with its button B). Each brings a
# shot two seconds later (shot-tap-S.png, shot-key-S.png, shot-text-S.png; shot-turn-S.png three seconds after).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ "${1:-}" = --build ]; then
  bash "$ROOT/tools/build-ios.sh" --install
  shift
fi
APK="${1:?the file name of the APK in /var/mobile/Media/Megler}"
SECONDS_TO_RUN="${2:-40}"
shift 2 2>/dev/null || shift $#
STEPS=""
for s in "$@"; do
  case "$s" in
    px-*|key-*|text-*|turn-*|answer-*|pick-*|uishot-*) STEPS="$STEPS $s" ;;
    *) echo "not a step: $s (px-S-X-Y, key-S-C or text-S-WORD)"; exit 1 ;;
  esac
done
. "$ROOT/tools/ios-device.sh"
OUT="$ROOT/build/play"
rm -rf "$OUT"
mkdir -p "$OUT/shots"
D=/var/mobile/Library/Megler
# The steps of a run before are taken away; the marker dates the crash reports this run made.
dev_ssh "killall Megler 2>/dev/null; sleep 1; mkdir -p $D/flags && rm -rf $D/shots $D/flags/px-* $D/flags/key-* $D/flags/text-* $D/flags/turn-* $D/flags/answer-* $D/flags/pick-* $D/flags/uishot-* && cd $D/flags && touch shots $STEPS && printf '%s' '$APK' > autorun && touch /tmp/megler-play-start && chown -R mobile:mobile $D && uiopen megler://"
sleep "$SECONDS_TO_RUN"
dev_ssh "killall Megler 2>/dev/null; sleep 1; rm -f $D/flags/px-* $D/flags/key-* $D/flags/text-* $D/flags/turn-* $D/flags/answer-* $D/flags/pick-* $D/flags/uishot-*; true"
dev_get "$D/megler.log" "$OUT/megler.log" || true
for f in $(dev_ssh "ls $D/shots 2>/dev/null" || true); do dev_get "$D/shots/$f" "$OUT/shots/$f"; done
dev_ssh "find /var/mobile/Library/Logs/CrashReporter/ -maxdepth 1 -iname '*megler*' -newer /tmp/megler-play-start 2>/dev/null" > "$OUT/crashes.txt" || true
echo "log: build/play/megler.log ($(wc -l < "$OUT/megler.log" 2>/dev/null || echo 0) lines), shots: $(ls "$OUT/shots" | wc -l), crash reports of this run: $(wc -l < "$OUT/crashes.txt")"
