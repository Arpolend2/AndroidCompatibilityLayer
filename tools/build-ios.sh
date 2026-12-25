#!/bin/bash
# Builds Megler.app and its Cydia package, inside WSL:
#   bash tools/build-ios.sh [--install]
#
# The core (core/src, to AAPCS) and the shell (app/ios, Objective-C, the way
# iOS expects) are compiled here (tools/ios-env.sh says how each, docs/IOS-ABI.md
# why), linked into one armv7 program for iOS 6, signed with ldid with
# tools/ios.entitlements, and put with the guest libraries of the
# self-test into packages/megler_<version>_iphoneos-arm.deb. --install puts the
# package on the device on USB (tools/ios-device.sh) and installs it with dpkg.
#
# The build number (app/ios/build-number.txt) grows with each package, so that
# dpkg and SpringBoard take every package for a new one.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${MEGLER_IOS_BUILD:-$HOME/megler-ios-build}/app"
INSTALL=0
[ "${1:-}" = --install ] && INSTALL=1
cd "$ROOT"
. tools/ios-env.sh
mkdir -p "$OUT/obj" "$ROOT/packages"
SQL=""
[ -f build/sqlite/sqlite3.c ] && SQL="-DMG_HAVE_SQLITE=1 -Ibuild/sqlite"
WEBP=""
[ -f build/webp/src/dec/webp_dec.c ] && WEBP="-DMG_HAVE_WEBP=1 -Ibuild/webp"
FLAGS_NOW="$CORE_CFLAGS $SQL $WEBP"
[ "$(cat "$OUT/flags" 2>/dev/null)" = "$FLAGS_NOW" ] || rm -f "$OUT"/obj/*.o
echo "$FLAGS_NOW" > "$OUT/flags"

SHELL_CFLAGS="-target armv7-apple-ios6.0 -isysroot $SDK $ARMV7 -fobjc-arc -Icore/include -Wall -Wno-unused-parameter -Wno-deprecated-declarations -D_FORTIFY_SOURCE=0 -O1 -g"

compile() {
  local src="$1" kind="$2" obj="$OUT/obj/$(echo "$1" | tr '/' '_').o"
  if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] \
     || [ -n "$(find core/include core/src app/ios \( -name '*.h' -o -name '*.inc' \) -newer "$obj" -print -quit)" ]; then
    case "$kind" in
      asm) "$CC" $ASM_FLAGS -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; } ;;
      sys) "$CC" $SYS_CFLAGS -O1 -g -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; } ;;
      shell) "$CC" $SHELL_CFLAGS -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; } ;;
      *) "$CC" $CORE_CFLAGS $SQL $WEBP -O2 -g -Icore/third_party/zlib -Icore/third_party/libxaac $3 -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log"; return 1; } ;;
    esac
    grep -v -e "unused function 'load_class_desc'" -e 'load_class_desc(const char' "$obj.log" | grep -q 'warning\|error' && cat "$obj.log" || true
  fi
  return 0
}
export -f compile
export OUT CC CORE_CFLAGS SYS_CFLAGS ASM_FLAGS SHELL_CFLAGS SQL WEBP

SRCS_CORE=$(find core/src -maxdepth 3 -name '*.c' ! -path 'core/src/host/darwin/*' | sort)
# The tests megler_selftest runs; mg_tests_main.c is the command-line program's main.
SRCS_TESTS=$(find core/tests -maxdepth 1 -name '*.c' ! -name 'mg_tests_main.c' | sort)
SRCS_Z=$(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)
SRCS_SYS=$(find core/src/host/darwin -name '*.c' | sort)
SRCS_ASM=$(find core/src/host/darwin app/ios -name '*.S' | sort)
SRCS_SHELL=$(find app/ios -name '*.m' | sort)
FAIL=0
printf '%s\n' $SRCS_CORE $SRCS_TESTS | xargs -P "$JOBS" -I{} bash -c 'compile {} core ""' || FAIL=1
printf '%s\n' $SRCS_Z | xargs -P "$JOBS" -I{} bash -c 'compile {} core "-w"' || FAIL=1
printf '%s\n' $SRCS_SYS | xargs -P "$JOBS" -I{} bash -c 'compile {} sys ""' || FAIL=1
printf '%s\n' $SRCS_ASM | xargs -P "$JOBS" -I{} bash -c 'compile {} asm ""' || FAIL=1
printf '%s\n' $SRCS_SHELL | xargs -P "$JOBS" -I{} bash -c 'compile {} shell ""' || FAIL=1
[ "$FAIL" = 0 ] || { echo "compile failed"; exit 1; }
# Only the objects of this build's sources: one left by a file since removed would be linked in too.
OBJS=()
for src in $SRCS_CORE $SRCS_TESTS $SRCS_Z $SRCS_SYS $SRCS_ASM $SRCS_SHELL; do OBJS+=("$OUT/obj/$(echo "$src" | tr '/' '_').o"); done

BUILD=$(( $(cat app/ios/build-number.txt 2>/dev/null || echo 0) + 1 ))
APP="$OUT/stage/Applications/Megler.app"
rm -rf "$OUT/stage"
mkdir -p "$APP/selftest/runtime" "$OUT/stage/DEBIAN"
rm -f "$APP/Megler"
"$CC" $LD_FLAGS -o "$APP/Megler" "${OBJS[@]}" \
  -framework UIKit -framework Foundation -framework QuartzCore -framework CoreGraphics -framework OpenGLES \
  -framework AudioToolbox -framework AVFoundation -framework CoreText -framework ImageIO -framework MobileCoreServices -framework CoreLocation -framework MediaPlayer \
  -framework CoreMedia -framework CoreVideo -framework CoreMotion \
  -Wl,-U,'_OBJC_CLASS_$_NSObject' -Wl,-U,'_OBJC_METACLASS_$_NSObject' 2>&1 | sed 's/ld: warning/\nld: warning/g' \
  | grep -v -e 'built for newer iOS version' -e 'built for iOS Simulator' -e 'building for iOS 6.0.0 is deprecated' -e '^ld: warning: *$' -e '^\s*$' || true
[ -f "$APP/Megler" ] || { echo "link failed"; exit 1; }
python3 tools/ios-check-imports.py "$APP/Megler" "$TC/nm"
"$LDID" -S"$ROOT/tools/ios.entitlements" "$APP/Megler"
# The setuid helper that puts the apps Megler makes of APKs in /Applications (app/ios-helper/megler-helper.c).
"$CC" $LD_FLAGS $ARMV7 -O1 -Wall -o "$APP/megler-helper" app/ios-helper/megler-helper.c 2>&1 | sed 's/ld: warning/\nld: warning/g' \
  | grep -v -e 'built for newer iOS version' -e 'built for iOS Simulator' -e 'building for iOS 6.0.0 is deprecated' -e '^ld: warning: *$' -e '^\s*$' || true
[ -f "$APP/megler-helper" ] || { echo "the helper did not link"; exit 1; }
"$LDID" -S "$APP/megler-helper"

sed "s/@BUILD@/$BUILD/" app/ios/Info.plist > "$APP/Info.plist"
python3 tools/ios-make-icons.py "$APP"
cp build/guest/armeabi-v7a/*.so "$APP/selftest/" 2>/dev/null || echo "(no guest libraries: the self-test in the app will say so; tools/build-guest.sh makes them)"
cp build/guest/armeabi-v7a/runtime/*.so "$APP/selftest/runtime/" 2>/dev/null || true
cp build/guest/armeabi-v7a/native-test.apk "$APP/selftest/" 2>/dev/null || true
[ -f build/guest/demo/megler-demo.apk ] && cp build/guest/demo/megler-demo.apk "$APP/megler-demo.apk"

sed "s/@BUILD@/$BUILD/" app/ios/control > "$OUT/stage/DEBIAN/control"
cp app/ios/postinst "$OUT/stage/DEBIAN/postinst"
cp app/ios/prerm "$OUT/stage/DEBIAN/prerm"
chmod 755 "$OUT/stage/DEBIAN/postinst" "$OUT/stage/DEBIAN/prerm" "$APP/Megler"
chmod 4755 "$APP/megler-helper"
find "$OUT/stage" -type d -exec chmod 755 {} +
DEB="megler_0.1.0-${BUILD}_iphoneos-arm.deb"
# gzip: the dpkg of iOS 6's Cydia reads nothing newer.
dpkg-deb -Zgzip --root-owner-group -b "$OUT/stage" "$ROOT/packages/$DEB" > /dev/null
echo "$BUILD" > app/ios/build-number.txt
echo "built packages/$DEB ($(du -h "$ROOT/packages/$DEB" | cut -f1))"

if [ "$INSTALL" = 1 ]; then
  . tools/ios-device.sh
  dev_put "$ROOT/packages/$DEB" /tmp/megler.deb
  dev_ssh "dpkg -i /tmp/megler.deb && rm /tmp/megler.deb"
  echo "installed $DEB"
fi
