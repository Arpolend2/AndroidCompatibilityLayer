#!/usr/bin/env bash
# Builds, packs and signs the Megler app package.
#
#   tools/build-appx.sh [arm|x64|arm64|x86] [--rt] [--xbox] [--auto MODES] [--libcore] [--java] [--bitgapps ZIP] [--gms APK] [--play-store APK] [--microg APK] [--clean] [--no-pack]
#
#   arm        (default) the shipping package for Windows 10 Mobile, ARM32
#   --rt       with arm: the same package for desktop Windows 10 on 32-bit ARM
#              instead -- build 10.0.15035, the one such Windows there is, on
#              Windows RT's tablets (Surface RT, Surface 2) and on Lumias
#              (docs/RT.md): the phone's binaries and files, and its manifest
#              with one TargetDeviceFamily, Windows.Desktop from 10.0.15035.0,
#              in place of the phone's two from 15063; named
#              Megler_<version>_RT_ARM.appx (docs/RELEASES.md)
#   x64, arm64, x86
#              the package for desktop Windows 10 and 11 on that processor
#              (docs/DESKTOP.md), which runs Android code of that processor:
#              x86_64, arm64-v8a, x86. The core is an ELF of Android's ABI
#              beside Megler.exe (tools/build-desktop.sh <arch> app makes it
#              and Megler.exe's half of it); the Android root is that ABI's
#              (tools/dvm-android-root.sh --abi). arm64's is also the
#              package for Windows 10 Mobile's ARM64 builds (15254 on the
#              Lumia 950 and 950 XL): linked against SDK 15063's libraries,
#              whose manifest's Windows.Mobile from 15063 that phone takes.
#   --xbox     (tools/build-appx.sh x64 --xbox, and any other option x64's
#              takes) the package for an Xbox in Developer Mode
#              (docs/XBOX.md): x64's Megler, with the client of the console's
#              own Device Portal compiled in (MEGLER_XBOX: shell/DevicePortal.cpp),
#              through which it installs the apps' packages and its own
#              update, as DesktopMode_uwp's installer does on a console;
#              its manifest the Xbox's (the device family Windows.Xbox alone,
#              without the phone's text messages and call history, with
#              expandedResources: a game's share of the processor and the
#              graphics processor). Its objects
#              in build/appx-xbox-x64; the package
#              Megler_<version>_Xbox_x64.appx (docs/RELEASES.md). Its identity
#              and publisher are Megler's own, as on every other Windows.
#              MEGLER_XBOX_EDGE_IDENTITY=1 (with --xbox, for one's own builds
#              alone, never a release's: docs/XBOX.md, "Mouse support") gives
#              it Microsoft Edge's identity and Microsoft's publisher instead,
#              objects in obj-edge, the package Megler_<version>_Xbox-Edge_x64.appx
#              and its certificate Megler-Xbox-Edge.cer.
#   --auto MODES  an unattended on-device run at start-up (app/Megler/auto,
#              tools/phone.py auto): `probe` runs megler_probe, `selftest` runs
#              megler_selftest, or `probe,selftest`; `gfx` draws the scenes of
#              core/tests/mg_gfx_scenes.c with the shell's own Direct2D,
#              DirectWrite and WIC (player/GfxHost.cpp), checks them, and
#              leaves them in LocalState as shot-gfx-*.bmp; `storage` goes
#              through the phone's folders in an app's storage as an app
#              would (player/StorageHost.cpp, megler_storage_check), in a
#              folder of its own that it removes again; `net` goes through
#              the network as an app would (megler_net_check): a public name,
#              a connection to its port 80 and a HEAD request, the same
#              against a server of its own on loopback, a UDP round trip on
#              loopback, and the interfaces; `codec` runs the decoders a
#              Java app's MediaCodec has (player/CodecHost.cpp: Media
#              Foundation's transforms) through the tests of
#              core/tests/mg_codec_tests.c, on the data app's streams and on
#              streams made here to time them by (720p and 1080p H.264, 1080p
#              H.265; tools/media-test-streams.py, ffmpeg), all in the
#              package's folder `codec`; `play` opens the
#              library's game; `java` starts the packaged Java test app hello.apk, takes
#              its picture every five seconds, taps its button and presses
#              Back (it brings --java with it). Default: none -- the normal
#              app.
#   --libcore  the package also carries what Java runs on, as the folder
#              `android` (tools/dvm-android-root.sh puts it together: Android
#              9's libcore as six DEX files, its native libraries, ICU's
#              data, the time zones, and the Java framework where
#              tools/build-framework.sh has built it; 47 MB, which makes the
#              package some 20 MB larger; and Android's System WebView where
#              an explicitly fetched AOSP Chromium 128 test provider has been
#              staged, 188 MB more; this outdated provider is not suitable for
#              normal use). An app that
#              is Java alone can then
#              be started (megler_run finds the folder there), and the
#              Self-test runs the Dalvik runtime's tests on that libcore;
#              without it they run on the runtime's built-in java.lang and
#              a Java app is told what is missing.
#   --java     --libcore, and six Java test apps beside the demo
#              (hello, demos, gl, data, network and webview APKs, built by
#              tools/build-test-app.sh, with the Java framework
#              tools/build-framework.sh builds in the folder `android`): what
#              a phone needs to show a Java app's picture. The library offers
#              to add them while it is empty, as it offers the demo.
#   Xbox: build/gapps/x86_64/GApps-x64-core.zip where it is there and no --bitgapps is given (Visual Studio's Xbox
#              configuration passes none); the release's build gives --bitgapps.
#   --bitgapps ZIP  include the GMS, GSF and Play Store APKs from a locally
#              supplied BiTGApps archive in bitgapps/; implies --java. The
#              archive and its extracted APKs are not stored in the repository.
#              For every processor: the archive's GSF has no native code; its
#              GMS and Play Store are 32-bit ARM's, so a desktop package needs
#              --gms and --play-store of its own processor.
#   --gms APK, --play-store APK  with --bitgapps: these APKs of Google Play
#              services and Play Store take the place of the archive's (its
#              GSF stays), as bitgapps/PrebuiltGmsCore.apk and Phonesky.apk,
#              which the library offers. Not stored in the repository either.
#              Google Play services comes in a variant for each processor
#              (APKMirror: armeabi-v7a, arm64-v8a + armeabi-v7a, x86,
#              x86 + x86_64): the package's processor's is wanted -- the
#              arm64-v8a variant's armeabi-v7a code is 8 of its 40 libraries,
#              and the x86_64 variant's x86 code likewise. tools/bitgapps-check.py
#              refuses an APK whose native code is not wholly the package's
#              processor's (docs/PER-APP-PACKAGES.md, "Google's APKs for each
#              processor").
#   --microg APK  with --bitgapps: microG's Google Play services, as
#              bitgapps/MicroGGmsCore.apk, which the library publishes for
#              the apps set to microG (Settings, Google Services).
#   --capability NAME  a restricted capability more in the package's
#              manifest (rescap:Capability), for a test package: a phone's
#              legacy ID_CAP_* capability spelt with its first letter in
#              lower case (id_CAP_AUDIO_INTERNAL), which the schema's
#              camel-case pattern takes and which names the same capability
#              SID (DeriveCapabilitySidsFromName upper-cases the name). Not
#              in a release: whether a phone's deployment refuses a package
#              that asks for what its SecurityManager does not grant is not
#              known. Again for more than one. The apps' own packages keep
#              it (core/src/appx/mg_appx_manifest.c keeps a capability it
#              does not know).
#   --clean    recompile everything
#   --no-pack  stop after staging (no makeappx, no signing)
#
# The output: app/Megler/AppPackages/Megler_<version>_<ARCH>.appx (_RT_ARM
# with --rt), the certificate to trust (Megler.cer) beside it, the staged
# folder under build/appx-<arch>/stage (build/appx-arm for --rt too: the
# same objects), and the linker map kept as build/maps/Megler_<version>_<ARCH>.map
# (one for each package of a version, named as the package is).
#
# Why a script and not MSBuild (podium-w10m's and gecko-w10m's tools/build-appx.sh
# learned it first): MSBuild's appx signing fails here with APPX0107, so the
# compiler, linker, makepri, makeappx and signtool are called directly. cl.exe,
# not clang: C++/WinRT needs C++ exceptions and clang has no SEH on 32-bit ARM
# Windows.
#
# Headers (C++/WinRT included) come from SDK 10.0.22621.0, the newest with ARM32
# libraries; the libraries the executable links against come from SDK
# 10.0.15063.0, so it imports only api-sets a 1703 phone has.
#
# The C runtime is linked statically (/MT): Megler.exe then imports nothing but
# OS api-sets, d3d11 and dxgi, and needs neither the VCLibs framework nor
# app-local runtime DLLs of its own. (ANGLE's DLLs do need a runtime; see
# "ANGLE" below.)
#
# All of core/ is compiled in, as C11: core/src/**/*.c, core/tests/*.c but
# mg_tests_main.c (megler_selftest calls the tests), and core/third_party/zlib/*.c
# but its gz*.c. The lists are globbed on every run, since the core is still
# growing. Every object goes onto the link line, so a core file with an
# unresolved symbol fails the build here, not on the phone.
#
# Environment:
#   MEGLER_VC           MSVC toolset with ARM32 tools (newest under VS 2022)
#   MEGLER_SDK          Windows Kits 10
#   MEGLER_SDK_VERSION  SDK for headers and tools    (10.0.22621.0)
#   MEGLER_SDK_LIB      SDK the executable links against (10.0.15063.0)
#   MEGLER_JOBS         parallel compile jobs
#   MEGLER_ANGLE        where libEGL.dll, libGLESv2.dll and mozglue.dll are
#                          taken from (build/angle/dist, Megler's own ANGLE, where
#                          tools/build-angle.py has made it; else C:/rw-obj/dist/bin,
#                          gecko-w10m's build)
#   MEGLER_GLES         Windows 10 Mobile's package (arm, not --rt) carries ANGLE and
#                          Mesa's freedreno side by side, each app choosing at its start
#                          (Settings, Graphics; app/Megler/shell/Graphics.h), ANGLE where
#                          nothing is chosen. "mesa": Mesa where nothing is chosen
#                          (gles-default.txt), and no package without it; "angle":
#                          ANGLE alone, no Mesa (some 20 MB less, no Graphics setting)
#   MEGLER_MESA_XBOX    a folder with Mesa-UWP x64 DLLs and a LICENSES directory (Xbox only): Mesa D3D12 goes into the
#                          package only when this names one -- prebuilt binaries, never in a release's package
#   MEGLER_ARM64_RUNTIME_DLL  the ARM64 translator's DLL (tools/arm64-translation, x64 Desktop and Xbox): it, the ARM64
#                          core and its Android root go into the package only when this names one -- never in a release's
#   MEGLER_MESA         where Mesa's DLLs are (drivers/mesa-arm32, the repository's; or a Mesa build folder)
#   MEGLER_ANGLE_MAPS   ANGLE's linker maps (build/angle/maps for Megler's own;
#                          else <ANGLE>/../../third_party/angle)
#   MEGLER_ANGLE_DESKTOP  desktop Windows: where libEGL.dll and libGLESv2.dll of the
#                          processor are (build/angle/<arch>/dist: python
#                          tools/build-angle.py --arch <arch>)
#   MEGLER_GECKO        gecko-w10m's checkout, for its packaging scripts
#                          (../gecko-w10m)
#   MEGLER_LLVM         LLVM bin, for lld-link (C:/Program Files/LLVM/bin)
#   MEGLER_XBOX_EDGE_IDENTITY  1 with --xbox: Microsoft Edge's identity and Microsoft's publisher (docs/XBOX.md); never a
#                       release's package. MEGLER_PFX must then name a certificate of that publisher (made where it is not)
#   MEGLER_PFX          the certificate to sign with, and
#   MEGLER_PFX_PASSWORD its password (see "sign" below for the defaults)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP="$ROOT/app/Megler"
ARCH=arm
RT=0
CLEAN=0
PACK=1
XBOX=0
AUTO_PROBE=0
AUTO_SELFTEST=0
AUTO_PLAY=0
AUTO_JAVA=0
AUTO_GFX=0
AUTO_STORAGE=0
AUTO_NET=0
AUTO_CODEC=0
LIBCORE=0
JAVA=0
BITGAPPS=""
GMS_APK=""
PLAY_STORE_APK=""
MICROG_APK=""
EXTRA_CAPS=()
while [ $# -gt 0 ]; do
  arg="$1"; shift
  case "$arg" in
    arm|x64|arm64|x86) ARCH="$arg" ;;
    --xbox) XBOX=1 ;;
    --rt) RT=1 ;;
    --auto|--auto=*)
      if [ "$arg" = --auto ]; then
        [ $# -gt 0 ] || { echo "--auto needs probe, selftest or probe,selftest" >&2; exit 2; }
        modes="$1"; shift
      else
        modes="${arg#--auto=}"
      fi
      for mode in ${modes//,/ }; do
        case "$mode" in
          probe) AUTO_PROBE=1 ;;
          selftest) AUTO_SELFTEST=1 ;;
          play) AUTO_PLAY=1 ;;
          java) AUTO_JAVA=1 ;;
          gfx) AUTO_GFX=1 ;;
          storage) AUTO_STORAGE=1 ;;
          net) AUTO_NET=1 ;;
          codec) AUTO_CODEC=1 ;;
          none) ;;
          *) echo "unknown --auto mode: $mode (probe, selftest, gfx, storage, net, codec, play, java)" >&2; exit 2 ;;
        esac
      done ;;
    --libcore) LIBCORE=1 ;;
    --java) JAVA=1 ;;
    --bitgapps) [ $# -gt 0 ] || { echo "--bitgapps needs a ZIP path" >&2; exit 2; }; BITGAPPS="$1"; shift ;;
    --bitgapps=*) BITGAPPS="${arg#--bitgapps=}" ;;
    --gms) [ $# -gt 0 ] || { echo "--gms needs an APK path" >&2; exit 2; }; GMS_APK="$1"; shift ;;
    --microg) [ $# -gt 0 ] || { echo "--microg needs an APK path" >&2; exit 2; }; MICROG_APK="$1"; shift ;;
    --microg=*) MICROG_APK="${arg#--microg=}" ;;
    --gms=*) GMS_APK="${arg#--gms=}" ;;
    --play-store) [ $# -gt 0 ] || { echo "--play-store needs an APK path" >&2; exit 2; }; PLAY_STORE_APK="$1"; shift ;;
    --play-store=*) PLAY_STORE_APK="${arg#--play-store=}" ;;
    --capability) [ $# -gt 0 ] || { echo "--capability needs a name" >&2; exit 2; }; EXTRA_CAPS+=("$1"); shift ;;
    --capability=*) EXTRA_CAPS+=("${arg#--capability=}") ;;
    --clean) CLEAN=1 ;;
    --no-pack) PACK=0 ;;
    -h|--help) sed -n '2,53p' "$0"; exit 0 ;;
    *) echo "unknown argument: $arg" >&2; exit 2 ;;
  esac
done
# (An Xbox is an x64 machine: its Megler is x64's, with all else that x64's takes.)
if [ "$XBOX" = 1 ] && [ "$ARCH" != x64 ]; then echo "--xbox goes with x64" >&2; exit 2; fi
# Microsoft Edge's identity on an Xbox (docs/XBOX.md, "Mouse support"): asked for, never by default.
EDGE=0
case "${MEGLER_XBOX_EDGE_IDENTITY:-0}" in
  0|"") ;;
  1) EDGE=1 ;;
  *) echo "MEGLER_XBOX_EDGE_IDENTITY is 1 or nothing, not \"$MEGLER_XBOX_EDGE_IDENTITY\"" >&2; exit 2 ;;
esac
if [ "$EDGE" = 1 ]; then
  [ "$XBOX" = 1 ] || { echo "MEGLER_XBOX_EDGE_IDENTITY=1 goes with x64 --xbox" >&2; exit 2; }
  [ -n "${MEGLER_PFX:-}" ] || { echo "MEGLER_XBOX_EDGE_IDENTITY=1: set MEGLER_PFX to the certificate of its publisher (made there if it is not; never app/Megler/Megler.pfx): docs/XBOX.md" >&2; exit 2; }
  case "$(cygpath -u "$MEGLER_PFX")" in */app/Megler/Megler.pfx) echo "MEGLER_XBOX_EDGE_IDENTITY=1: MEGLER_PFX is Megler's own certificate, whose publisher is not this package's" >&2; exit 2 ;; esac
  echo "    MEGLER_XBOX_EDGE_IDENTITY=1: Microsoft Edge's identity and Microsoft's publisher -- a package for one's own Xbox, never a release's"
fi
ARM64_RUNTIME_DLL=""
if [ -n "${MEGLER_ARM64_RUNTIME_DLL:-}" ]; then
  [ "$ARCH" = x64 ] || { echo "MEGLER_ARM64_RUNTIME_DLL requires an x64 package" >&2; exit 2; }
  ARM64_RUNTIME_DLL="$(cygpath -u "$MEGLER_ARM64_RUNTIME_DLL")"
  [ -f "$ARM64_RUNTIME_DLL" ] || { echo "ARM64 runtime DLL not found: $ARM64_RUNTIME_DLL" >&2; exit 2; }
fi
# (Only when asked for: a DLL left in build/arm64-probe by an earlier build is not taken into a package of its own accord.)
AUTO_MODES=""
[ "$AUTO_PROBE" = 1 ] && AUTO_MODES="probe"
[ "$AUTO_SELFTEST" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}selftest"
[ "$AUTO_GFX" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}gfx"
[ "$AUTO_STORAGE" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}storage"
[ "$AUTO_NET" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}net"
[ "$AUTO_CODEC" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}codec"
[ "$AUTO_PLAY" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}play"
[ "$AUTO_JAVA" = 1 ] && AUTO_MODES="${AUTO_MODES:+$AUTO_MODES,}java"
# The self-test starts a small app of its own, and one app is all a start of Megler can run.
if [ "$AUTO_SELFTEST" = 1 ] && [ "$AUTO_PLAY" = 1 ]; then echo "--auto: selftest and play cannot go together" >&2; exit 2; fi
if [ "$AUTO_JAVA" = 1 ] && { [ "$AUTO_SELFTEST" = 1 ] || [ "$AUTO_PLAY" = 1 ]; }; then echo "--auto: java cannot go with selftest or play" >&2; exit 2; fi
# The Java test app is of no use without what it runs on.
if [ "$AUTO_JAVA" = 1 ]; then JAVA=1; fi
# (Windows RT's tablets are 32-bit ARM; the desktop packages of the other processors are Windows.Universal already.)
if [ "$RT" = 1 ] && [ "$ARCH" != arm ]; then echo "--rt goes with arm: desktop Windows on 32-bit ARM" >&2; exit 2; fi
# For the Xbox, the local Google Play APKs where they are there and no archive was passed (Visual Studio's Xbox build).
if [ "$XBOX" = 1 ] && [ -z "$BITGAPPS" ] && [ -f "$ROOT/build/gapps/x86_64/GApps-x64-core.zip" ]; then
  BITGAPPS="$ROOT/build/gapps/x86_64/GApps-x64-core.zip"
  echo "    Google's apps from $BITGAPPS (no --bitgapps given)"
fi
if [ -n "$BITGAPPS" ]; then
  [ -f "$BITGAPPS" ] || { echo "--bitgapps archive not found: $BITGAPPS" >&2; exit 2; }
  if [ ! -s "$ROOT/build/sqlite/sqlite3.c" ] || [ ! -s "$ROOT/build/sqlite/sqlite3.h" ]; then
    echo "Google Play requires SQLite. Run tools/sqlite-fetch.sh before building." >&2
    exit 2
  fi
  JAVA=1
fi
for apk in "$GMS_APK" "$PLAY_STORE_APK" "$MICROG_APK"; do
  [ -z "$apk" ] && continue
  [ -n "$BITGAPPS" ] || { echo "--gms, --play-store and --microg go with --bitgapps (whose GSF is used)" >&2; exit 2; }
  [ -f "$apk" ] || { echo "APK not found: $apk" >&2; exit 2; }
done
if [ "$JAVA" = 1 ]; then LIBCORE=1; fi

# MARK: Tools

if [ -z "${MEGLER_VC:-}" ]; then
  for cl in "/c/Program Files/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/arm/cl.exe; do
    [ -f "$cl" ] && MEGLER_VC="${cl%/bin/Hostx64/arm/cl.exe}"
  done
fi
VC="${MEGLER_VC:-}"
if [ -z "$VC" ] || [ ! -f "$VC/bin/Hostx64/arm/cl.exe" ]; then
  echo "No MSVC toolset with ARM32 tools (VS 2022 17.14 is the last to ship them); set MEGLER_VC." >&2
  exit 1
fi
SDK="${MEGLER_SDK:-/c/Program Files (x86)/Windows Kits/10}"
SDKV="${MEGLER_SDK_VERSION:-10.0.22621.0}"
# (Desktop Windows on x64 and x86: the SDK's own libraries, which every Windows 10 the package says it runs on has. ARM64:
# 15063's, as the phone's, for the ARM64 builds of Windows 10 Mobile (15254, the Lumia 950 and 950 XL) take the package
# too: what is linked against them is what 1703 has.)
case "$ARCH" in arm|arm64) SDKV_LIB="${MEGLER_SDK_LIB:-10.0.15063.0}" ;; *) SDKV_LIB="${MEGLER_SDK_LIB:-$SDKV}" ;; esac
SDKBIN="$SDK/bin/$SDKV/x64"
CL="$VC/bin/Hostx64/$ARCH/cl.exe"
LINK="$VC/bin/Hostx64/$ARCH/link.exe"
case "$ARCH" in
  arm) MACHINE=ARM; PKGARCH=arm; ABI=armeabi-v7a ;;
  x64) MACHINE=X64; PKGARCH=x64; ABI=x86_64 ;;
  arm64) MACHINE=ARM64; PKGARCH=arm64; ABI=arm64-v8a ;;
  x86) MACHINE=X86; PKGARCH=x86; ABI=x86 ;;
esac
DESKTOP=$([ "$ARCH" = arm ] && echo 0 || echo 1)
for tool in "$CL" "$LINK" "$SDKBIN/makeappx.exe" "$SDKBIN/makepri.exe"; do
  [ -f "$tool" ] || { echo "missing: $tool" >&2; exit 1; }
done
[ -d "$SDK/Lib/$SDKV_LIB/um/$ARCH" ] || { echo "missing: SDK $SDKV_LIB libraries for $ARCH" >&2; exit 1; }

w() { cygpath -w "$1"; }
# VS 2017's MSVC 14.16 (MEGLER_VC=.../2017/.../MSVC/14.16.*): no C++20 and no C11 _Static_assert. The shell is compiled
# as C++17 with the coroutines of /await, against C++/WinRT of SDK 10.0.19041 (MEGLER_CPPWINRT_SDK), whose base.h still
# takes <experimental/coroutine>; 10.0.22621's does not with this compiler. The core's C gets tools/vs2017/mg_vs2017.h.
VS2017=0
case "$(basename "$VC")" in 14.1[0-9].*) VS2017=1 ;; esac
CPPWINRT_SDKV="$SDKV"
if [ "$VS2017" = 1 ]; then
  CPPWINRT_SDKV="${MEGLER_CPPWINRT_SDK:-10.0.19041.0}"
  [ -f "$SDK/Include/$CPPWINRT_SDKV/cppwinrt/winrt/base.h" ] || { echo "VS 2017: no C++/WinRT in SDK $CPPWINRT_SDKV (MEGLER_CPPWINRT_SDK)" >&2; exit 1; }
fi
export INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$SDKV/ucrt");$(w "$SDK/Include/$SDKV/shared");$(w "$SDK/Include/$SDKV/um");$(w "$SDK/Include/$SDKV/winrt");$(w "$SDK/Include/$CPPWINRT_SDKV/cppwinrt")"
export LIB="$(w "$VC/lib/$ARCH");$(w "$SDK/Lib/$SDKV_LIB/ucrt/$ARCH");$(w "$SDK/Lib/$SDKV_LIB/um/$ARCH")"
# The cross compiler loads its helper DLLs (mspdb and friends) from the x64 host bin.
export PATH="$VC/bin/Hostx64/x64:$PATH"
# English diagnostics whatever the system language.
export VSLANG=1033
# msys2 would rewrite /switches as paths; every path below goes through cygpath.
export MSYS2_ARG_CONV_EXCL="*"

if [ -n "$ARM64_RUNTIME_DLL" ]; then
  ARM64_LAUNCH_ABI=$(awk '$1 == "#define" && $2 == "MEGLER_ARM64_LAUNCH_ABI" { print $3 }' "$ROOT/core/include/megler_arm64_runtime.h")
  if ! "$VC/bin/Hostx64/x64/dumpbin.exe" /nologo /exports "$(w "$ARM64_RUNTIME_DLL")" |
       awk -v entry="megler_arm64_execute_v$ARM64_LAUNCH_ABI" '{ sub(/\r$/, ""); if ($4 == entry) found = 1 } END { exit !found }'; then
    echo "ARM64 runtime DLL does not export the launch ABI $ARM64_LAUNCH_ABI: $ARM64_RUNTIME_DLL" >&2
    echo "Rebuild the megler-arm64-runtime target in Release and point MEGLER_ARM64_RUNTIME_DLL at the new DLL." >&2
    exit 1
  fi
fi

BUILD="$ROOT/build/appx-$ARCH"
# (The Xbox's in a folder of its own: its shell is compiled with MEGLER_XBOX, and has the portal's client.)
[ "$XBOX" = 1 ] && BUILD="$ROOT/build/appx-xbox-$ARCH"
if [ -n "${MEGLER_BUILD_DIR:-}" ]; then BUILD="$(cygpath -u "$MEGLER_BUILD_DIR")" || exit 1; fi
OBJ="$BUILD/obj"
# (Edge's identity is compiled into the shell and the core's appx half: objects of their own, never mixed with Megler's.)
[ "$EDGE" = 1 ] && OBJ="$BUILD/obj-edge"
STAGE="$BUILD/stage"
OUT="$APP/AppPackages"
[ "$CLEAN" = 1 ] && rm -rf "$OBJ"
mkdir -p "$OBJ" "$OUT"
JOBS="${MEGLER_JOBS:-$(nproc 2>/dev/null || echo 4)}"

echo "=== Megler for $([ "$XBOX" = 1 ] && echo "Xbox (Developer Mode)" || { [ "$DESKTOP" = 1 ] && echo "desktop Windows"; } || { [ "$RT" = 1 ] && echo "desktop Windows 10 on 32-bit ARM (Windows RT's tablets, build 15035)"; } || echo "Windows 10 Mobile"): $ARCH${AUTO_MODES:+, auto run: $AUTO_MODES} ==="
echo "    MSVC $(basename "$VC"), headers SDK $SDKV, libraries SDK $SDKV_LIB"

# MARK: Compile

COMMON=(/nologo /c /O2 /MT /utf-8 /Zi /FS
        /DWINAPI_FAMILY=WINAPI_FAMILY_APP /DWIN32 /D_WIN32 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN
        /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS /DNDEBUG)
[ "$ARCH" = arm ] && COMMON+=(/D_ARM_)
CXX=(/EHsc /GR /permissive- /Zc:__cplusplus)
CXXSTD=/std:c++20
[ "$VS2017" = 1 ] && CXXSTD="/std:c++17 /await /Zm400"

# newest_mtime <dir> <name pattern>...: the newest modification time among
# the matching files, so an edited header recompiles what may include it.
newest_mtime() {
  local dir="$1"; shift
  local args=() first=1
  for pattern in "$@"; do
    [ $first = 1 ] || args+=(-o)
    args+=(-name "$pattern")
    first=0
  done
  find "$dir" -type f \( "${args[@]}" \) -printf '%T@\n' 2>/dev/null | sort -n | tail -1 | cut -d. -f1
}

# compile_group <object dir> <newest dependency mtime> <flags...> -- <sources...>
# One cl invocation (parallel through /MP) for the sources of one directory
# whose object is missing or older than the source or the newest header.
compile_group() {
  local objdir="$1" depmtime="${2:-0}"; shift 2
  local flags=()
  while [ "$1" != "--" ]; do flags+=("$1"); shift; done
  shift
  stale_object() {
    local obj="$objdir/$(basename "${1%.*}").obj"
    [ ! -f "$obj" ] || [ "$1" -nt "$obj" ] || [ "$(stat -c %Y "$obj")" -lt "$depmtime" ]
  }
  local stale=()
  for src in "$@"; do
    if stale_object "$src"; then stale+=("$(w "$src")"); fi
  done
  [ ${#stale[@]} -eq 0 ] && return 0
  mkdir -p "$objdir"
  # A failed compile must not leave last time's object to be linked.
  for src in "$@"; do
    if stale_object "$src"; then rm -f "$objdir/$(basename "${src%.*}").obj"; fi
  done
  "$CL" "${COMMON[@]}" "/MP$JOBS" "${flags[@]}" "/Fo$(w "$objdir")\\" "/Fd$(w "$objdir")\\vc.pdb" "${stale[@]}" \
    | grep -v -E '^[A-Za-z0-9_+-]+\.(c|cpp)$' || true
  for src in "$@"; do
    [ -f "$objdir/$(basename "${src%.*}").obj" ] || { echo "compile failed: $src" >&2; exit 1; }
  done
  echo "    $(basename "$objdir"): ${#stale[@]} compiled"
}

# (tools/build-desktop.sh's folders: the Xbox's core is one of its own, with the Xbox's presentation compiled in.)
DESKTOP_OUT="$ROOT/build/desktop-$ARCH"
ARM64_CORE_OUT="$ROOT/build/desktop-arm64"
[ "$XBOX" = 1 ] && DESKTOP_OUT="$ROOT/build/desktop-xbox-$ARCH" && ARM64_CORE_OUT="$ROOT/build/desktop-xbox-arm64"
if [ "$DESKTOP" = 1 ]; then
  # The core as an ELF of the processor's Android ABI, and Megler.exe's half of it (docs/DESKTOP.md).
  echo "=== core (an ELF of Android's $ABI ABI) ==="
  bash "$ROOT/tools/build-dvm-fixtures.sh"
  MEGLER_APPX_XBOX="$XBOX" MEGLER_XBOX_EDGE_IDENTITY="$EDGE" bash "$ROOT/tools/build-desktop.sh" "$ARCH" app | sed 's/^/    /'
  [ -f "$DESKTOP_OUT/app/megler-core.so" ] || { echo "the core's ELF was not built" >&2; exit 1; }
  if [ -n "$ARM64_RUNTIME_DLL" ]; then
    echo "=== ARM64 core for translation ==="
    MEGLER_APPX_XBOX="$XBOX" bash "$ROOT/tools/build-desktop.sh" arm64 core | sed 's/^/    /'
    [ -f "$ARM64_CORE_OUT/app/megler-core.so" ] || { echo "the ARM64 core's ELF was not built" >&2; exit 1; }
  fi
else
echo "=== zlib ==="
ZLIB="$ROOT/core/third_party/zlib"
mapfile -t ZSRC < <(find "$ZLIB" -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)
compile_group "$OBJ/zlib" "$(newest_mtime "$ZLIB" '*.h')" /TC /w "/I$(w "$ZLIB")" -- "${ZSRC[@]}"

echo "=== core (C11) ==="
CORE="$ROOT/core/src"
TESTS="$ROOT/core/tests"
# One newest-header time for the core and its tests: they include each other
# (mg_diag.c the tests' header, the tests the core's).
CORE_HEADERS="$(newest_mtime "$ROOT/core" '*.h' '*.inc')"
CORE_FLAGS=(/TC /std:c11 /W3 "/I$(w "$ZLIB")" "/I$(w "$ROOT/core/third_party/libxaac")")
[ "$VS2017" = 1 ] && CORE_FLAGS=(/TC /W3 "/FI$(w "$ROOT/tools/vs2017/mg_vs2017.h")" "/I$(w "$ZLIB")" "/I$(w "$ROOT/core/third_party/libxaac")")
# SQLite is compiled into the core where its amalgamation is (build/sqlite/sqlite3.c: tools/sqlite-fetch.sh fetches it;
# core/src/sqlite/mg_sqlite3.c includes it). Without it the package is built all the same, and a Java app that asks for
# a database is told, once and in a sentence, that this build has none.
if [ -f "$ROOT/build/sqlite/sqlite3.c" ] && [ -f "$ROOT/build/sqlite/sqlite3.h" ]; then
  CORE_FLAGS+=(/DMG_HAVE_SQLITE=1 "/I$(w "$ROOT/build/sqlite")")
  echo "    with SQLite ($(cut -d, -f1 "$ROOT/build/sqlite/FROM" 2> /dev/null || echo "build/sqlite"))"
else
  echo "    WITHOUT SQLite: no build/sqlite/sqlite3.c (tools/sqlite-fetch.sh)"
fi
# libwebp's decoder likewise, where its sources are (build/webp/src: tools/webp-fetch.sh fetches them; core/src/webp/mg_webp_*.c
# each compile one of its files, in plain C). The phone's own picture decoder has no WebP, so without it an app's WebP pictures
# do not decode at all.
if [ -f "$ROOT/build/webp/src/dec/webp_dec.c" ] && [ -f "$ROOT/build/webp/src/webp/decode.h" ]; then
  CORE_FLAGS+=(/DMG_HAVE_WEBP=1 "/I$(w "$ROOT/build/webp")")
  echo "    with the WebP decoder ($(cut -d, -f1 "$ROOT/build/webp/FROM" 2> /dev/null || echo "build/webp"))"
else
  echo "    WITHOUT the WebP decoder: no build/webp/src (tools/webp-fetch.sh)"
fi
# The Dalvik runtime's generated sources and its tests' DEX files, before anything is compiled.
SQLITE_FEATURE=0
WEBP_FEATURE=0
[[ " ${CORE_FLAGS[*]} " == *" /DMG_HAVE_SQLITE=1 "* ]] && SQLITE_FEATURE=1
[[ " ${CORE_FLAGS[*]} " == *" /DMG_HAVE_WEBP=1 "* ]] && WEBP_FEATURE=1
python "$(w "$ROOT/tools/invalidate-core-features.py")" "$(w "$ROOT")" "$(w "$OBJ")" "$SQLITE_FEATURE" "$WEBP_FEATURE" 0
bash "$ROOT/tools/build-dvm-fixtures.sh"
mapfile -t CORE_DIRS < <(find "$CORE" -type f -name '*.c' -printf '%h\n' | sort -u)
for dir in "${CORE_DIRS[@]}"; do
  rel="${dir#$CORE}"; rel="${rel#/}"
  mapfile -t srcs < <(find "$dir" -maxdepth 1 -name '*.c' | sort)
  compile_group "$OBJ/core/${rel:-root}" "$CORE_HEADERS" "${CORE_FLAGS[@]}" -- "${srcs[@]}"
done
# The tests megler_selftest runs; mg_tests_main.c is the command-line program's
# main, and core/tests/guest is Android code (tools/build-guest.sh).
mapfile -t TEST_SRC < <(find "$TESTS" -maxdepth 1 -name '*.c' ! -name 'mg_tests_main.c' | sort)
compile_group "$OBJ/tests" "$CORE_HEADERS" "${CORE_FLAGS[@]}" -- "${TEST_SRC[@]}"
fi

echo "=== shell (C++/WinRT, C++20) ==="
# What the unattended run does (auto/AutoRun.cpp), as a header of its own: a
# change of modes recompiles what includes it and nothing else.
AUTO_CONFIG="$OBJ/auto-config"
mkdir -p "$AUTO_CONFIG"
AUTO_HEADER="$(printf '#define MEGLER_AUTO_PROBE %s\n#define MEGLER_AUTO_SELFTEST %s\n#define MEGLER_AUTO_PLAY %s\n#define MEGLER_AUTO_JAVA %s\n#define MEGLER_AUTO_GFX %s\n#define MEGLER_AUTO_STORAGE %s\n#define MEGLER_AUTO_NET %s\n#define MEGLER_AUTO_CODEC %s\n' "$AUTO_PROBE" "$AUTO_SELFTEST" "$AUTO_PLAY" "$AUTO_JAVA" "$AUTO_GFX" "$AUTO_STORAGE" "$AUTO_NET" "$AUTO_CODEC")"
if [ "$(cat "$AUTO_CONFIG/AutoConfig.h" 2>/dev/null)" != "$AUTO_HEADER" ]; then
  echo "$AUTO_HEADER" > "$AUTO_CONFIG/AutoConfig.h"
  rm -f "$OBJ/shell/AutoRun.obj"
fi
# The compatibility reports' public key and the bot's token, in a header of this build's own (tools/report-config.py, read
# by shell/ReportConfig.cpp; docs/REPORTS.md): MEGLER_REPORT_KEY=test|project, MEGLER_REPORT_TOKEN or build/report-token.txt.
# Never in the repository; a change recompiles the one file that reads it.
REPORT_BEFORE="$(cat "$AUTO_CONFIG/ReportBuild.h" 2> /dev/null || true)"
python "$(w "$ROOT/tools/report-config.py")" "$(w "$AUTO_CONFIG/ReportBuild.h")" || exit 1
[ "$(cat "$AUTO_CONFIG/ReportBuild.h")" != "$REPORT_BEFORE" ] && rm -f "$OBJ/shell/ReportConfig.obj"
# Megler's own texts in every language it has (tools/strings-gen.py, from app/Megler/strings/*.json: docs/I18N.md), in a
# header of this build's own that shell/Text.cpp alone includes: written only when a text changed, which compiles that one
# file again.
TEXT_BEFORE="$(stat -c %Y "$AUTO_CONFIG/TextData.h" 2> /dev/null || echo 0)"
python "$(w "$ROOT/tools/strings-gen.py")" "$(w "$AUTO_CONFIG/TextData.h")" || exit 1
[ "$(stat -c %Y "$AUTO_CONFIG/TextData.h")" != "$TEXT_BEFORE" ] && rm -f "$OBJ/shell/Text.obj"
# (shell/ReportText.cpp, the report screens' table before it, is gone: an object of it left in the folder goes too.)
rm -f "$OBJ/shell/ReportText.obj"
SHELL_FLAGS=("${CXX[@]}" $CXXSTD /W3 /bigobj "/I$(w "$APP")" "/I$(w "$ROOT/core/include")" "/I$(w "$AUTO_CONFIG")"
             "/Fp$(w "$OBJ/shell/pch.pch")")
# (Desktop: the shell loads the core's ELF before it calls it, shell/Platform.cpp. Xbox: it installs through the console's
# Device Portal, shell/AppPackage.cpp.)
[ "$DESKTOP" = 1 ] && SHELL_FLAGS+=(/DMG_ELF_HOST=1)
[ "$XBOX" = 1 ] && SHELL_FLAGS+=(/DMEGLER_XBOX=1)
[ "$EDGE" = 1 ] && SHELL_FLAGS+=(/DMEGLER_XBOX_EDGE_IDENTITY=1)
mkdir -p "$OBJ/shell"
[ "$(cat "$OBJ/shell/integrity-tools" 2> /dev/null)" = 0 ] || { rm -f "$OBJ/shell/pch.pch"; echo 0 > "$OBJ/shell/integrity-tools"; }
SHELL_HEADERS="$(newest_mtime "$APP" '*.h')"
MEGLER_H="$(newest_mtime "$ROOT/core/include" '*.h')"
[ "$MEGLER_H" -gt "$SHELL_HEADERS" ] && SHELL_HEADERS="$MEGLER_H"
if [ ! -f "$OBJ/shell/pch.pch" ] || [ "$APP/pch.h" -nt "$OBJ/shell/pch.pch" ]; then
  rm -f "$OBJ/shell/pch.pch"
  "$CL" "${COMMON[@]}" "${SHELL_FLAGS[@]}" /Yc"pch.h" "/Fo$(w "$OBJ/shell")\\pch.obj" \
    "/Fd$(w "$OBJ/shell")\\vc.pdb" "$(w "$APP/pch.cpp")" | grep -v '^pch.cpp$' || true
  [ -f "$OBJ/shell/pch.pch" ] || { echo "the precompiled header didn't build" >&2; exit 1; }
  find "$OBJ/shell" -name '*.obj' ! -name pch.obj -delete
  echo "    precompiled header"
fi
# The client of an Xbox's Device Portal (shell/DevicePortal.cpp) is the Xbox's package's alone: a phone's and a PC's Megler
# install through Windows's deployment engine and have not a word of it (an object of it left in the folder goes too).
SKIP_SHELL=(! -name DevicePortal.cpp)
if [ "$XBOX" = 1 ]; then SKIP_SHELL=(); else rm -f "$OBJ/shell/DevicePortal.obj"; fi
mapfile -t SHELL_SRC < <(find "$APP" -name '*.cpp' ! -name pch.cpp ! -name GfxHost.cpp "${SKIP_SHELL[@]}" ! -path '*/AppPackages/*' | sort)
# Shell file names are unique across its folders, so one object folder does.
compile_group "$OBJ/shell" "$SHELL_HEADERS" "${SHELL_FLAGS[@]}" /Yu"pch.h" -- "${SHELL_SRC[@]}"
# A Java app's drawing (player/GfxHost.cpp: Direct2D, DirectWrite, WIC) is plain COM with no WinRT in it and is also
# built into the core's test program on a PC (tools/build-tests.sh win): the one shell file compiled without the
# precompiled header, so that it cannot come to lean on what that brings in.
# (The Xbox's with MEGLER_XBOX as the rest of its shell: GfxHost.h's window callbacks are the Xbox's there,
# core/include/megler_graphics_config.h.)
GFX_XBOX=()
[ "$XBOX" = 1 ] && GFX_XBOX=(/DMEGLER_XBOX=1)
compile_group "$OBJ/gfx" "$SHELL_HEADERS" "${CXX[@]}" $CXXSTD /W3 "${GFX_XBOX[@]}" "/I$(w "$APP")" "/I$(w "$ROOT/core/include")" -- "$APP/player/GfxHost.cpp"

# MARK: Link

echo "=== link Megler.exe ==="
if [ "$DESKTOP" = 1 ]; then
  mapfile -t OBJS < <(find "$OBJ/shell" "$OBJ/gfx" "$DESKTOP_OUT/app/coff" -name '*.obj' | sort)
else
  mapfile -t OBJS < <(find "$OBJ/zlib" "$OBJ/core" "$OBJ/tests" "$OBJ/shell" "$OBJ/gfx" -name '*.obj' | sort)
fi
OBJS_W=()
for o in "${OBJS[@]}"; do OBJS_W+=("$(w "$o")"); done
rm -rf "$BUILD/link" && mkdir -p "$BUILD/link"
# WindowsApp.lib first, then OneCoreUAP.lib for what the static CRT and
# C++/WinRT's error path need beyond it (CreateFileW, the console api-set,
# GetErrorInfo -- podium-w10m and gecko-w10m link the same pair); the desktop
# umbrella libraries the CRT objects name are switched off, so everything
# resolves to api-sets and nothing to kernel32.dll by name. oleaut32.dll is the
# one exception: C++/WinRT reaches SysAllocString/SysFreeString/SysStringLen
# and Get/SetErrorInfo through it, on error paths only, and gecko-w10m met
# phones whose OS lacks it -- delay-loaded, it is resolved on first use, not at
# launch. XAudio2_9.dll likewise (an app's sound; player/AudioHost.cpp
# catches its failure to load), and Media Foundation's mfplat.dll and
# mfreadwrite.dll (an app's films, player/MediaHost.cpp; a Java app's
# MediaCodec, player/CodecHost.cpp), and Direct2D's
# d2d1.dll and DirectWrite's dwrite.dll (a Java app's drawing;
# player/GfxHost.cpp, which reaches WIC through CoCreateInstance and so names
# no third DLL), and MMDevAPI.dll (Windows' volume, player/WindowsVolume.cpp,
# ActivateAudioInterfaceAsync: in a phone's System32 too -- the Lumia 650's
# 10586 image has it and exports that -- but not asked for at launch all the
# same, and its failure to load caught). No /guard:cf: nothing here is built with it,
# and gecko-w10m found the guard's tables wrong for Thumb on these phones.
# The interpreter's loop first in the program's code: its speed moves by up to two thirds when unrelated code before it
# shifts the loop's head across a fetch window (docs/JAVA.md, the interpreter's speed). Pinned, a change elsewhere in the
# program cannot make Java apps slower or faster on the phone.
echo mg_dvm_interpret > "$BUILD/link/order.txt"
# (On the desktop the interpreter is in the core's ELF, which this link does not see.)
ORDER=("/ORDER:@$(w "$BUILD/link/order.txt")")
[ "$DESKTOP" = 1 ] && ORDER=()
if [ "$VS2017" = 1 ]; then
  # (VS 2017: the processor affinity its Concurrency Runtime asks for, tools/vs2017/mg_vs2017_link.c.)
  mkdir -p "$OBJ/vs2017"
  "$CL" "${COMMON[@]}" /TC /W3 "$(w "$ROOT/tools/vs2017/mg_vs2017_link.c")" "/Fo$(w "$OBJ/vs2017/mg_vs2017_link.obj")" > /dev/null ||
    { echo "compile failed: tools/vs2017/mg_vs2017_link.c" >&2; exit 1; }
  OBJS_W+=("$(w "$OBJ/vs2017/mg_vs2017_link.obj")")
fi
# (The objects are named in a response file: with libxaac's (core/src/xaac) the command line would be longer than
# Windows takes.)
for o in "${OBJS_W[@]}"; do printf '"%s"\n' "$o"; done > "$BUILD/link/objects.rsp"
"$LINK" /nologo "@$(w "$BUILD/link/objects.rsp")" "/OUT:$(w "$BUILD/link/Megler.exe")" "/PDB:$(w "$BUILD/link/Megler.pdb")" \
  "/MAP:$(w "$BUILD/link/Megler.map")" ${ORDER[@]+"${ORDER[@]}"} /DEBUG /OPT:REF /OPT:ICF /INCREMENTAL:NO \
  /APPCONTAINER /SUBSYSTEM:WINDOWS "/MACHINE:$MACHINE" /DYNAMICBASE /NXCOMPAT /MANIFEST:NO \
  WindowsApp.lib OneCoreUAP.lib d3d11.lib dxgi.lib mfplat.lib mfreadwrite.lib mfuuid.lib d2d1.lib dwrite.lib \
  /DELAYLOAD:oleaut32.dll /DELAYLOAD:xaudio2_9.dll /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll \
  /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll /DELAYLOAD:mmdevapi.dll delayimp.lib \
  /NODEFAULTLIB:kernel32.lib /NODEFAULTLIB:user32.lib /NODEFAULTLIB:advapi32.lib /NODEFAULTLIB:ole32.lib \
  /NODEFAULTLIB:oleaut32.lib /NODEFAULTLIB:shell32.lib /NODEFAULTLIB:gdi32.lib /NODEFAULTLIB:uuid.lib \
  /NODEFAULTLIB:runtimeobject.lib
echo "    $(stat -c%s "$BUILD/link/Megler.exe") bytes, ${#OBJS[@]} objects"
# dependents <image> [2]: the DLL names its import table asks the loader for
# when it is loaded -- or, with 2, those of its delay-load table, which are
# only asked for when a function of theirs is first called. (The dumper lists
# the one after the other, each under a heading; told apart by their order,
# not by the heading's wording, which follows the system's language.)
dependents() {
  "$LINK" /dump /dependents "$(w "$1")" | tr -d '\r' | awk -v want="${2:-1}" '
    /^    [A-Za-z0-9._-]+\.[dD][lL][lL]$/ { if (!inside) { block++; inside = 1 } if (block == want) print $1; next }
    /^$/ { next }
    { inside = 0 }'
}
# What the executable asks the loader for at launch: api-sets, d3d11 and dxgi,
# and nothing else -- anything more would have to exist on the phone by that
# name. bcrypt.dll does (the core's random numbers; gecko-w10m's mozglue.dll
# imports it by that name on the same phones). So do ws2_32.dll and
# iphlpapi.dll (the core's sockets, its resolver and the list of interfaces):
# there is no api-set for Winsock or the IP helper, and WindowsApp.lib itself,
# the app partition's library, imports them by these names; gecko-w10m's
# xul.dll imports both too.
mapfile -t DEPENDENTS < <(dependents "$BUILD/link/Megler.exe")
mapfile -t DELAYED < <(dependents "$BUILD/link/Megler.exe" 2)
ODD=()
for dll in "${DEPENDENTS[@]}"; do
  case "${dll,,}" in
    api-ms-win-*|ext-ms-win-*|d3d11.dll|dxgi.dll|bcrypt.dll|ws2_32.dll|iphlpapi.dll) ;;
    *) ODD+=("$dll") ;;
  esac
done
echo "    imports ${#DEPENDENTS[@]} DLLs by name${DELAYED[*]:+ (and, delay-loaded, ${DELAYED[*]})}${ODD[*]:+; WARNING, not known to be on a phone: ${ODD[*]}}"

# MARK: Stage

# A stage left over from the last build must really be gone: just-written
# files can be held open a moment (the antivirus), and rm -rf then leaves
# directories behind without failing.
for try in 1 2 3 4 5; do
  rm -rf "$STAGE" 2> /dev/null || true
  [ -e "$STAGE" ] || break
  sleep 2
done
[ -e "$STAGE" ] && { echo "cannot remove $STAGE" >&2; exit 1; }
mkdir -p "$STAGE/Assets"

# The build number: the version's fourth field. It only ever goes up --
# Windows installs only a strictly higher version over an installed one -- so
# app/Megler/build-number.txt is committed and never reset.
COUNTER="$APP/build-number.txt"
[ -f "$COUNTER" ] || echo 0 > "$COUNTER"
BUILDNO="$(( $(tr -cd '0-9' < "$COUNTER") + 1 ))"
echo "$BUILDNO" > "$COUNTER"
# The first three fields are the manifest's; its first ' Version=' is the
# Identity's.
BASE="$(grep -o ' Version="[0-9]*\.[0-9]*\.[0-9]*' "$APP/Package.appxmanifest" | head -1 | sed 's/.*"//')"
[ -n "$BASE" ] || BASE=0.1.0
VERSION="$BASE.$BUILDNO"
sed -e "/<Identity/,/\/>/ s/Version=\"[0-9.]*\"/Version=\"$VERSION\"/" \
    -e "/<Identity/,/\/>/ s/ProcessorArchitecture=\"[a-z0-9]*\"/ProcessorArchitecture=\"$PKGARCH\"/" \
    "$APP/Package.appxmanifest" > "$STAGE/AppxManifest.xml"
grep -q "Version=\"$VERSION\"" "$STAGE/AppxManifest.xml" || { echo "couldn't set the version in the manifest" >&2; exit 1; }
# --capability: each one a rescap:Capability more, before the first DeviceCapability, as the schema orders them (a name of
# the restricted capabilities' pattern only: [a-z][-_.A-Za-z0-9]+).
for cap in ${EXTRA_CAPS[@]+"${EXTRA_CAPS[@]}"}; do
  [[ "$cap" =~ ^[a-z][-_.A-Za-z0-9]{2,127}$ ]] || { echo "--capability $cap: not a restricted capability's name ([a-z][-_.A-Za-z0-9]+)" >&2; exit 2; }
  python - "$(w "$STAGE/AppxManifest.xml")" "$cap" <<'PY' || { echo "--capability $cap could not be put in the manifest" >&2; exit 1; }
import sys
path, cap = sys.argv[1], sys.argv[2]
xml = open(path, 'rb').read().decode('utf-8')
at = xml.find('<DeviceCapability')
if at < 0: at = xml.find('</Capabilities>')
if at < 0: sys.exit(1)
line = xml.rfind('\n', 0, at) + 1
xml = xml[:line] + '    <rescap:Capability Name="' + cap + '" />\n' + xml[line:]
open(path, 'wb').write(xml.encode('utf-8'))
PY
  echo "    the manifest asks for the restricted capability $cap too (--capability: a test package)"
done
# The Xbox's manifest: Megler's, for the device family Windows.Xbox alone (the console's Windows of 2020 and later, which every
# Xbox in Developer Mode has: Developer Mode keeps it up to date; and not a PC, whose package is the plain x64 one), without
# the capabilities of a phone's text messages and call history, which an Xbox has not got, and with expandedResources, which
# on an Xbox runs an app with a game's share of the processor and the graphics processor instead of an app's (the apps' own
# packages, made from this manifest on the console, keep it: core/src/appx/mg_appx_manifest.c keeps a capability it does
# not know).
if [ "$XBOX" = 1 ]; then
  python - "$(w "$STAGE/AppxManifest.xml")" "$EDGE" <<'PY' || { echo "the Xbox's manifest could not be made" >&2; exit 1; }
import re, sys
path = sys.argv[1]
text = open(path, encoding="utf-8").read()
# Megler's own identity and publisher, as every other package has them; Microsoft Edge's and Microsoft's only when asked
# for (MEGLER_XBOX_EDGE_IDENTITY=1, docs/XBOX.md): an Xbox gives a mouse's input to Edge alone.
if sys.argv[2] == "1":
    text, n = re.subn(r'(<Identity\b[^>]*?\sName=")Megler"', r'\1Microsoft.MicrosoftEdge.Megler"', text)
    assert n == 1, "Xbox package identity"
    text, n = re.subn(r'(<Identity\b[^>]*?\sPublisher=")[^"]*"', r'\g<1>CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US"', text)
    assert n == 1, "Xbox package publisher"
families = re.findall(r'^[ \t]*<TargetDeviceFamily [^>]*/>\r?\n', text, re.M)
assert families, "no TargetDeviceFamily"
text = text.replace(families[0], '    <TargetDeviceFamily Name="Windows.Universal" MinVersion="10.0.19041.0" MaxVersionTested="10.0.22621.0" />\n', 1)
for extra in families[1:]:
    text = text.replace(extra, "", 1)
text = text.replace("<!-- Windows 10 Mobile 1703 (Creators Update) and later. -->",
                    "<!-- An Xbox in Developer Mode (docs/XBOX.md). -->", 1)
for gone in (r'<uap:Capability Name="chat" />', r'<uap2:Capability Name="phoneCallHistoryPublic" />'):
    text, n = re.subn(r'^[ \t]*' + re.escape(gone) + r'\r?\n', "", text, flags=re.M)
    assert n == 1, gone
# (And the comment that spoke of them.)
text = re.sub(r"^[ \t]*<!-- The phone's text messages and calls.*?-->\r?\n", "", text, count=1, flags=re.M | re.S)
text, n = re.subn(r'(^[ \t]*<rescap:Capability Name="codeGeneration" />\r?\n)', r'\1    <rescap:Capability Name="expandedResources" />\n', text, flags=re.M)
assert n == 1, "codeGeneration"
text, n = re.subn(r'Description="[^"]*"', 'Description="Android apps on Xbox"', text, count=1)
assert n == 1, "Description"
# (Well formed still, or makepri says only that the manifest is "not found or invalid".)
import xml.etree.ElementTree
xml.etree.ElementTree.fromstring(text.encode("utf-8"))
open(path, "w", encoding="utf-8", newline="").write(text)
PY
  grep -q 'Name="Windows.Universal"' "$STAGE/AppxManifest.xml" || { echo "the Xbox's manifest has no Windows.Universal" >&2; exit 1; }
  if [ "$EDGE" = 1 ]; then
    grep -q 'Name="Microsoft.MicrosoftEdge.Megler"' "$STAGE/AppxManifest.xml" || { echo "the Xbox's manifest has not Edge's identity" >&2; exit 1; }
  elif grep -q 'MicrosoftEdge\|Microsoft Corporation' "$STAGE/AppxManifest.xml"; then
    echo "the Xbox's manifest has Microsoft's identity without MEGLER_XBOX_EDGE_IDENTITY=1" >&2; exit 1
  fi
fi
if [ "$RT" = 1 ]; then
  # Desktop Windows 10 on 32-bit ARM is build 15035 (docs/RT.md), whose deployment engine refuses a package none of whose
  # device families it is or starts by then -- the phone's are from 15063 (0x80073CFD, "the package requires OS version
  # 10.0.15063.0 or higher").
  # The rest of the manifest is in the schema 15035 knows, 14393's (the SDK's 10.0.14393.0 headers have it): uap, uap2
  # and uap3, mp, restricted capabilities, the publisher cache folder. Windows.Desktop alone: no phone takes this package,
  # and an app's own package made from it (core/src/appx/mg_appx_manifest.c) says the same.
  sed -i -e '/<TargetDeviceFamily Name="Windows.Mobile"/d' \
         -e 's|<TargetDeviceFamily Name="Windows.Universal" MinVersion="[0-9.]*"|<TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.15035.0"|' \
         -e 's|<!-- Windows 10 Mobile 1703 (Creators Update) and later. -->|<!-- Desktop Windows 10 on 32-bit ARM from build 15035: the Windows RT package, docs/RT.md. -->|' \
         "$STAGE/AppxManifest.xml"
  if [ "$(grep -c '<TargetDeviceFamily ' "$STAGE/AppxManifest.xml")" != 1 ] ||
     ! grep -q '<TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.15035.0"' "$STAGE/AppxManifest.xml"; then
    echo "--rt: the manifest's device family could not be made Windows.Desktop from 10.0.15035.0" >&2
    exit 1
  fi
  # (Well-formed still: makepri says no more than "manifest not found or invalid".)
  python -c "import sys, xml.dom.minidom; xml.dom.minidom.parse(sys.argv[1])" "$(w "$STAGE/AppxManifest.xml")" ||
    { echo "--rt: the manifest made is not well-formed XML" >&2; exit 1; }
fi
echo "=== stage: version $VERSION ($PKGARCH$([ "$RT" = 1 ] && echo ", Windows.Desktop from 10.0.15035.0")) ==="
# The package's name for its processor and Windows (docs/RELEASES.md): _ARM, _ARM64, _x64, _x86, _RT_ARM, _Xbox_x64.
case "$ARCH" in arm) ARCHNAME=ARM ;; arm64) ARCHNAME=ARM64 ;; *) ARCHNAME="$ARCH" ;; esac
# (A package for another Windows than the phone's or the PC's carries its Windows in its name: docs/RELEASES.md.)
[ "$XBOX" = 1 ] && ARCHNAME="Xbox_$ARCHNAME"
# (Edge's identity: a name of its own, so that no Megler takes it for the release's Xbox package, nor the other way round.)
[ "$EDGE" = 1 ] && ARCHNAME="Xbox-Edge_$ARCH"
# (_ARM is Windows 10 Mobile's alone: another Windows on 32-bit ARM says its own name, docs/RELEASES.md.)
[ "$RT" = 1 ] && ARCHNAME=RT_ARM
# The map of this very build, to put names to addresses in a log, and what it was built as: one for each package of a
# version, named as the package is (Megler_<version>_<ARCH>.map), for the compatibility reports' worker checks a
# crash's offsets against the map of the package that sent the report (megler-reports/inbox's tools/make-map-index.py;
# docs/REPORTS.md). (One Megler_<version>.map for them all kept the last processor's alone.)
mkdir -p "$ROOT/build/maps"
cp "$BUILD/link/Megler.map" "$ROOT/build/maps/Megler_${VERSION}_${ARCHNAME}.map"
echo "arch=$PKGARCH xbox=$XBOX auto=${AUTO_MODES:-none} java=$JAVA libcore=$LIBCORE$([ "$RT" = 1 ] && echo " rt=1")" > "$ROOT/build/maps/Megler_${VERSION}_${ARCHNAME}.txt"
echo "    map: build/maps/Megler_${VERSION}_${ARCHNAME}.map"

cp "$BUILD/link/Megler.exe" "$STAGE/"
if [ "$DESKTOP" = 1 ]; then
  cp "$DESKTOP_OUT/app/megler-core.so" "$STAGE/"
  echo "    megler-core.so: $(stat -c %s "$STAGE/megler-core.so") bytes, the core of Android's $ABI ABI"
fi
if [ -n "$ARM64_RUNTIME_DLL" ]; then
  cp "$ARM64_RUNTIME_DLL" "$STAGE/megler-arm64-runtime.dll"
  cp "$ARM64_CORE_OUT/app/megler-core.so" "$STAGE/megler-core-arm64.so"
  echo "    ARM64 translation preview: runtime DLL and ARM64 core staged"
fi
# The Android root of the package's ABI (tools/dvm-android-root.sh --abi).
ANDROID_ROOT="$ROOT/build/android9/root"
[ "$DESKTOP" = 1 ] && ANDROID_ROOT="$ROOT/build/android9/root-$ABI"
cp "$APP/Assets/"*.png "$STAGE/Assets/"
# Megler's own text is Roboto, Android's face, and its monospace Droid Sans Mono (ui/Theme.h): the Android root's fonts
# (tools/android9-unpack.sh fonts), where they are. Without them the shell's text is Segoe UI.
mkdir -p "$STAGE/fonts"
for f in Roboto-Regular.ttf Roboto-Medium.ttf Roboto-Bold.ttf DroidSansMono.ttf; do
  # (Or from the system image's fonts, which every ABI's root has: a desktop ABI's root may not be made yet.)
  if [ -f "$ANDROID_ROOT/fonts/$f" ]; then cp "$ANDROID_ROOT/fonts/$f" "$STAGE/fonts/"
  elif [ -f "$ROOT/build/android9/system/fonts/$f" ]; then cp "$ROOT/build/android9/system/fonts/$f" "$STAGE/fonts/"; fi
done
echo "    fonts: $(ls "$STAGE/fonts" | tr '\n' ' ')"

# The self-test's guest libraries: megler_selftest loads them from
# <package>/selftest (core/src/mg_diag.c).
GUEST="$ROOT/build/guest/$ABI"
# (The demo is 32-bit ARM code: a desktop package has none, and its library offers the Java test apps instead.)
DEMO="$ROOT/build/guest/demo/megler-demo.apk"
[ "$DESKTOP" = 1 ] && DEMO=""
# (Made here for the phone, again when any of their sources is newer than the first of them, as tools/build-tests.sh
# does: the Self-test calls what the sources have; a desktop package takes what tools/build-guest.sh made for its ABI, if
# anything.)
if [ "$DESKTOP" = 0 ] && { ! ls "$GUEST"/*.so > /dev/null 2>&1 || [ ! -f "$DEMO" ] || [ "$ROOT/core/tests/guest/t_demo.c" -nt "$DEMO" ] \
   || [ ! -f "$GUEST/libt_basic.so" ] || [ -n "$(find "$ROOT/core/tests/guest" -type f -newer "$GUEST/libt_basic.so" -print -quit)" ] \
   || [ ! -f "$GUEST/libt_jni.so" ] || [ "$ROOT/core/tests/guest/t_jni.c" -nt "$GUEST/libt_jni.so" ] \
   || [ ! -f "$GUEST/runtime/libt_ruser.so" ] \
   || [ ! -f "$GUEST/libt_svc_arm.so" ] || [ ! -f "$GUEST/libt_svc_diag.so" ] \
   || [ ! -f "$GUEST/libt_pristine.so" ] \
   || [ "$ROOT/core/tests/guest/t_svc.c" -nt "$GUEST/libt_svc.so" ] \
   || [ ! -f "$GUEST/libt_go.so" ] || [ "$ROOT/core/tests/guest/t_go.c" -nt "$GUEST/libt_go.so" ]; }; then
  echo "    building the guest test libraries (tools/build-guest.sh)"
  bash "$ROOT/tools/build-guest.sh" > "$BUILD/build-guest.log" 2>&1 || echo "    WARNING: tools/build-guest.sh failed (build/appx-$ARCH/build-guest.log)" >&2
fi
if ls "$GUEST"/*.so > /dev/null 2>&1; then
  mkdir -p "$STAGE/selftest"
  cp "$GUEST"/*.so "$STAGE/selftest/"
  # The runtime's libt_same.so and libt_ruser.so, in a folder of their own as on the PC (test_guest_kinds in core/tests/mg_tests.c).
  if [ -d "$GUEST/runtime" ]; then mkdir -p "$STAGE/selftest/runtime" && cp "$GUEST"/runtime/*.so "$STAGE/selftest/runtime/"; fi
  # The system's libc.so, which the tests load as an Android root's (test_system_libc), in system/ as on the PC.
  if ls "$GUEST"/system/*.so > /dev/null 2>&1; then mkdir -p "$STAGE/selftest/system" && cp "$GUEST"/system/*.so "$STAGE/selftest/system/"; fi
  # Every library tools/build-guest.sh made is where the Self-test looks for it: one left out fails on the phone alone.
  MISSING=""
  for f in $(cd "$GUEST" && find . -name '*.so' | sed 's|^\./||'); do [ -f "$STAGE/selftest/$f" ] || MISSING="$MISSING $f"; done
  [ -z "$MISSING" ] || { echo "the self-test's libraries left out of the package:$MISSING" >&2; exit 1; }
  # The Dalvik runtime's tests read their DEX files from selftest/dvm (tools/build-dvm-fixtures.sh made them).
  if [ -d "$GUEST/dvm" ]; then mkdir -p "$STAGE/selftest/dvm" && cp "$GUEST"/dvm/* "$STAGE/selftest/dvm/"; fi
  ls "$GUEST"/*.apk > /dev/null 2>&1 && cp "$GUEST"/*.apk "$STAGE/selftest/"
  echo "    selftest: $(ls "$STAGE/selftest" | tr '\n' ' ')"
else
  echo "    WARNING: no guest test libraries in build/guest/$ABI; the self-test will fail the tests that load them" >&2
fi
# (The DEX files are every ABI's, and tools/build-dvm-fixtures.sh keeps them beside 32-bit ARM's libraries: a desktop
# package without guest libraries of its own takes them from there, or the runtime's tests fail for want of them.)
if [ ! -d "$STAGE/selftest/dvm" ] && [ -d "$ROOT/build/guest/armeabi-v7a/dvm" ]; then
  mkdir -p "$STAGE/selftest/dvm" && cp "$ROOT/build/guest/armeabi-v7a/dvm/"* "$STAGE/selftest/dvm/"
  echo "    selftest: the Dalvik runtime's DEX files, $(ls "$STAGE/selftest/dvm" | wc -l) files"
fi
if [ "$JAVA" = 1 ]; then
  # The Java framework and the test apps, built where their sources are newer (a JDK and the Android SDK's build tools).
  # (With msys's conversion of paths, which this script turns off for its own tools: build-framework.sh hands Python
  # /c/... paths, and in a fresh checkout, where the framework is not built yet, Python was given C:\c\Users\....)
  { env -u MSYS2_ARG_CONV_EXCL bash "$ROOT/tools/build-framework.sh" && env -u MSYS2_ARG_CONV_EXCL bash "$ROOT/tools/build-test-app.sh"; } > "$BUILD/build-java.log" 2>&1 ||
    { echo "--java: the Java framework or the test apps could not be built (build/appx-$ARCH/build-java.log)" >&2; exit 1; }
fi
if [ "$LIBCORE" = 1 ]; then
  # The Android root, where megler_run looks for it (core/src/drivers/mg_java.c) and the runtime's tests do (core/tests/mg_tests.c).
  bash "$ROOT/tools/dvm-android-root.sh" --abi "$ABI" > /dev/null
  cp -r "$ANDROID_ROOT" "$STAGE/android"
  if [ -n "$ARM64_RUNTIME_DLL" ]; then
    bash "$ROOT/tools/dvm-android-root.sh" --abi arm64-v8a > /dev/null
    cp -r "$ROOT/build/android9/root-arm64-v8a" "$STAGE/android-arm64"
  fi
  echo "    android: Android 9's libcore$([ -f "$STAGE/android/framework/megler-framework.dex" ] && echo " and the Java framework"), $(find "$STAGE/android" -type f | wc -l) files, $(du -sk "$STAGE/android" | cut -f1) KB"
fi
if ls "$STAGE"/android*/framework/megler-framework*.dex > /dev/null 2>&1; then
  if grep -a -q -F -e 'Lmegler/IntegrityProfile;' -e 'Lmegler/KeyboxAttestation;' -e 'Lmegler/IntegrityTools;' "$STAGE"/android*/framework/megler-framework*.dex; then
    echo "stale framework contains removed components; rebuild the framework before packaging" >&2
    exit 1
  elif [ "$?" -ne 1 ]; then
    echo "failed to check the staged framework" >&2
    exit 1
  fi
fi
for oat in "$STAGE"/android*/framework/oat; do
  [ -d "$oat" ] || continue
  if grep -a -q -r -F -e 'Lmegler/IntegrityProfile;' -e 'Lmegler/KeyboxAttestation;' -e 'Lmegler/IntegrityTools;' "$oat"; then
    echo "stale framework image contains removed components; rebuild the image before packaging" >&2
    exit 1
  elif [ "$?" -ne 1 ]; then
    echo "failed to check the staged framework image" >&2
    exit 1
  fi
done
# What the auto run `codec` decodes (app/Megler/auto/AutoRun.cpp): the data app's streams, and streams to time the
# decoders by, made here with ffmpeg (they are not in the repository: 4 MB) -- without Python or ffmpeg, only the first.
if [ "$AUTO_CODEC" = 1 ]; then
  mkdir -p "$STAGE/codec"
  cp "$ROOT/core/tests/app/data/assets/"*.mgau "$STAGE/codec/"
  if ! python "$(w "$ROOT/tools/media-test-streams.py")" --speed "$(w "$STAGE/codec")" > "$BUILD/media-speed.log" 2>&1; then
    echo "    WARNING: the streams to time the decoders by could not be made (build/appx-$ARCH/media-speed.log): only the tests run" >&2
  fi
  echo "    codec: $(ls "$STAGE/codec" | tr '\n' ' ')"
fi
# The demo the library offers when it is empty (app/Megler/library/Library.cpp).
if [ -n "$DEMO" ] && [ -f "$DEMO" ]; then
  mkdir -p "$STAGE/demo"
  cp "$DEMO" "$STAGE/demo/"
  echo "    demo: megler-demo.apk"
fi
# The Java test apps beside it, which the library offers likewise and the auto run `java` starts.
if [ "$JAVA" = 1 ]; then
  mkdir -p "$STAGE/demo"
  for app in hello demos gl data network webview; do
    [ -f "$ROOT/build/guest/java/$app.apk" ] || { echo "--java: no build/guest/java/$app.apk" >&2; exit 1; }
    cp "$ROOT/build/guest/java/$app.apk" "$STAGE/demo/"
  done
  echo "    demo: hello.apk, demos.apk, gl.apk, data.apk, network.apk, webview.apk (Java)"
  # (Refused, not warned of: 0.1.0.880's x64, x86 and Xbox packages were made where build/android9/lib-<abi> was not
  # linked, with no libjavacore.so or libopenjdk.so, and every Java app on them ended at java.io.File's initialiser.)
  for need in framework/core-oj.dex framework/megler-framework.dex framework/framework-res.apk lib/libnativehelper.so lib/libjavacore.so lib/libopenjdk.so; do
    [ -f "$STAGE/android/$need" ] || { echo "--java: no android/$need in the package: no Java app would start (build/android9/lib-$ABI: tools/android9-natives.sh $ABI)" >&2; exit 1; }
  done
fi
# Android's own Settings (AOSP 9's, as Google's emulator image has it: tools/android9-unpack.sh settings), which Megler
# installs as an app of its own (app/Megler/ui/AndroidSettings.cpp): the phone's Android Settings, which apps open and the
# user opens from the Library, with Megler's framework answering its system calls.
if [ "$JAVA" = 1 ]; then
  SETTINGS_APK="$ROOT/build/android9/apps/android-settings.apk"
  if [ -f "$SETTINGS_APK" ]; then
    mkdir -p "$STAGE/platform-apps"
    cp "$SETTINGS_APK" "$STAGE/platform-apps/AndroidSettings.apk"
    echo "    platform-apps: AndroidSettings.apk ($(stat -c %s "$SETTINGS_APK") bytes, sha256 $(sha256sum "$SETTINGS_APK" | cut -d' ' -f1))"
  else
    echo "    WARNING: no build/android9/apps/android-settings.apk (tools/android9-unpack.sh settings): no Android Settings in the package" >&2
  fi
fi
if [ -n "$BITGAPPS" ]; then
  python "$(w "$ROOT/tools/bitgapps-extract.py")" "$(w "$BITGAPPS")" "$(w "$STAGE/bitgapps")"
  # The APKs given instead of the archive's, under the names the library offers them by.
  [ -n "$MICROG_APK" ] && { cp "$MICROG_APK" "$STAGE/bitgapps/MicroGGmsCore.apk" && echo "    microG: $(basename "$MICROG_APK"), for apps set to it"; }
  [ -n "$GMS_APK" ] && cp "$GMS_APK" "$STAGE/bitgapps/PrebuiltGmsCore.apk" &&
    echo "    instead: PrebuiltGmsCore.apk is $(basename "$GMS_APK") ($(stat -c %s "$GMS_APK") bytes, sha256 $(sha256sum "$GMS_APK" | cut -d' ' -f1))"
  [ -n "$PLAY_STORE_APK" ] && cp "$PLAY_STORE_APK" "$STAGE/bitgapps/Phonesky.apk" &&
    echo "    instead: Phonesky.apk is $(basename "$PLAY_STORE_APK") ($(stat -c %s "$PLAY_STORE_APK") bytes, sha256 $(sha256sum "$PLAY_STORE_APK" | cut -d' ' -f1))"
  # (Writable: cp makes the copy of a read-only APK read-only, and a stage registered as it is then has Megler's copies of it
  # read-only too, which it cannot write to compare them with it -- microG was not published, and no app had it.)
  chmod u+w "$STAGE"/bitgapps/*.apk
  # Each the app its name says, and of this processor: Megler runs its own processor's code alone, and Google Play services'
  # variant for arm64-v8a, which a phone's package once carried, has 8 of its 40 libraries for armeabi-v7a.
  python "$(w "$ROOT/tools/bitgapps-check.py")" "$ABI" "$(w "$STAGE/bitgapps")" ||
    { echo "--bitgapps: an APK above is not for $ABI: give that of $ABI (--gms, --play-store, --microg)" >&2; exit 1; }
  # Google's sign-in (Google Play services' MinuteMaid) is a web page in a WebView: the processor's System WebView must be
  # in the Android root. The test-only AOSP Chromium 128 build is not enabled or packaged by default.
  if [ ! -f "$STAGE/android/app/webview/webview.apk" ]; then
    echo "    WARNING: no WebView in the Android root: Google's sign-in cannot open (no maintained provider is configured)" >&2
    if [ "$PACK" = 1 ]; then echo "--bitgapps: refusing to pack Google's apps without a WebView to sign in with" >&2; exit 1; fi
  fi
fi

# MARK: ANGLE
#
# Android apps draw with OpenGL ES; ANGLE turns that into Direct3D 11, and
# the core opens it with LoadPackagedLibrary("libGLESv2.dll"/"libEGL.dll").
# The two DLLs are the ones gecko-w10m builds for these phones as part of
# Firefox, and they go through what gecko-w10m's tools/build-appx.sh does to
# its engine's DLLs before a phone will load and run them -- its own scripts,
# called by path, in its order:
#
#  1. mozglue.dll beside them: both import their allocator from it (malloc,
#     free, moz_xmalloc, operator delete). It needs nothing else of Gecko's.
#  2. The C runtime, app-local: msvcp140.dll and vcruntime140.dll are the UWP
#     (app container) builds out of the VCLibs framework package, under the
#     plain names the three DLLs import, with msvcp140's own import of
#     vcruntime140_app.dll rewritten to vcruntime140.dll -- a phone resolves
#     the _app names through the framework package, which this package
#     neither declares nor carries.
#  3. gen-apiset-shims.py: for every api-set name a binary in the package
#     imports, a forwarder DLL of that name to the DLL hosting the family on
#     the phone. Where the phone's api-set schema knows the name the file is
#     never opened; where it does not, the forwarder stands in. (Its
#     legacy-name layer -- kernel32.dll, ole32.dll and friends renamed and
#     forwarded, for 1607 phones that lack them -- stays off as in
#     gecko-w10m's own builds: 1709 has the real DLLs. GECKO_W10M_LEGACY_SHIMS=1
#     in the environment turns it on.)
#  4. strip-cfg.py: Control Flow Guard off in the three lld-linked DLLs; its
#     tables lack the Thumb bit and the guarded calls land in ARM state.
#  5. fix-thumb-pointers.py: link-time function pointers lld-link made
#     without the Thumb bit get it back.
#  6. patch-vcall-thunks.py, with ANGLE's linker maps: clang's 32-bit ARM
#     virtual-call thunks destroy r1, the first argument; each is rewritten to
#     use r12. Without it every glUniform* reaches the Direct3D backend with
#     its location replaced.
#
# d3dcompiler_47.dll, which libGLESv2.dll also imports, is the phone's own.
#
# Without any of the pieces the package is built all the same, with no ANGLE:
# the app then says "ANGLE missing" and nothing can draw.
# Whether the ANGLE in a folder has Megler's changes to it as angle/ has them now: tools/build-angle.py names the patches it
# built with, by SHA-256, in megler-patches.txt beside the DLLs; gecko-w10m's own ANGLE has none of them. A line that says
# which are in it, or a warning that says which are not: without angle/0004 OpenGL ES 1 does not draw on a graphics
# processor of feature level 9_x -- a Lumia 650's, most Lumias' -- and the core makes the app's version-1 contexts of
# version 2 there, which draw nothing (ndk/mg_egl.c, es1_drawn_here).
angle_patches_said() {
  python - "$(w "$ROOT/angle")" "$(w "$1")" "$2" <<'PY' || true
import hashlib, os, sys
patches, dist, how = sys.argv[1], sys.argv[2], sys.argv[3]
want = {}
for name in sorted(n for n in os.listdir(patches) if n.endswith(".patch")):
    with open(os.path.join(patches, name), "rb") as f:
        want[name] = hashlib.sha256(f.read()).hexdigest()
have = {}
try:
    with open(os.path.join(dist, "megler-patches.txt"), encoding="utf-8") as f:
        for line in f:
            digest, _, name = line.strip().partition(" ")
            if name:
                have[name] = digest
except OSError:
    pass
lacking = [n for n in want if have.get(n) != want[n]]
extra = [n for n in have if n not in want]
if not lacking and not extra:
    print("    Megler's changes to ANGLE in it: %s" % (", ".join(want) or "none in angle/"))
if lacking:
    print("    WARNING: this ANGLE lacks Megler's changes to it: %s -- %s" % (", ".join(lacking), how), file=sys.stderr)
    if "0004-gles1-feature-level-9.patch" in lacking:
        print("    WARNING: so OpenGL ES 1 does not draw on a graphics processor of feature level 9_x (a Lumia 650's): the app's "
              "version-1 contexts are made of version 2 there, and draw nothing", file=sys.stderr)
if extra:
    print("    WARNING: this ANGLE has changes angle/ no longer has: %s -- %s" % (", ".join(extra), how), file=sys.stderr)
PY
}

stage_angle() {
  # Megler's own ANGLE where tools/build-angle.py has made one (gecko-w10m's with Megler's changes, angle/*.patch), else
  # gecko-w10m's as its build left it.
  local own="$ROOT/build/angle/dist" angle maps_default
  if [ -z "${MEGLER_ANGLE:-}" ] && [ -f "$own/libGLESv2.dll" ]; then
    angle="$own"
    maps_default="$ROOT/build/angle/maps"
  else
    angle="${MEGLER_ANGLE:-/c/rw-obj/dist/bin}"
    maps_default="$angle/../../third_party/angle"
  fi
  local gecko="${MEGLER_GECKO:-$(dirname "$ROOT")/gecko-w10m}"
  local llvm="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}"
  local maps="${MEGLER_ANGLE_MAPS:-$maps_default}"
  local vclibs="/c/Program Files (x86)/Microsoft SDKs/Windows Kits/10/ExtensionSDKs/Microsoft.VCLibs/14.0/Appx/Retail/ARM/Microsoft.VCLibs.arm.14.00.appx"
  local dll script
  for dll in libEGL.dll libGLESv2.dll mozglue.dll; do
    [ -f "$angle/$dll" ] || { ANGLE_WHY="no $dll in $angle (MEGLER_ANGLE)"; return 1; }
  done
  for script in gen-apiset-shims.py strip-cfg.py fix-thumb-pointers.py patch-vcall-thunks.py; do
    [ -f "$gecko/tools/$script" ] || { ANGLE_WHY="no tools/$script in $gecko (MEGLER_GECKO)"; return 1; }
  done
  command -v python > /dev/null || { ANGLE_WHY="no python for gecko-w10m's scripts"; return 1; }
  [ -f "$llvm/lld-link.exe" ] || { ANGLE_WHY="no lld-link.exe in $llvm (MEGLER_LLVM)"; return 1; }
  [ -f "$vclibs" ] || { ANGLE_WHY="no VCLibs ARM package for the C runtime ($vclibs)"; return 1; }

  cp "$angle/libEGL.dll" "$angle/libGLESv2.dll" "$angle/mozglue.dll" "$STAGE/"
  # (2), as gecko-w10m's tools/build-appx.sh does it.
  python - "$(w "$vclibs")" "$(w "$STAGE")" <<'PY' || { ANGLE_WHY="the C runtime could not be taken out of the VCLibs package"; return 1; }
import re, sys, zipfile
package, stage = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(package) as z:
    names = {n.lower(): n for n in z.namelist()}
    for source, target in (("vcruntime140_app.dll", "vcruntime140.dll"), ("msvcp140_app.dll", "msvcp140.dll")):
        data = z.read(names[source])
        if target == "msvcp140.dll":
            # The name is stored as VCRUNTIME140_APP.dll; the field keeps its
            # length, NUL-padded.
            pattern = re.compile(rb"vcruntime140_app[.]dll", re.IGNORECASE)
            count = len(pattern.findall(data))
            assert count >= 1, "import name not found"
            data = pattern.sub(lambda m: b"vcruntime140.dll" + bytes(4), data)
            print("    msvcp140.dll: %d import name(s) rewritten to vcruntime140.dll" % count)
        open(stage + "\\" + target, "wb").write(data)
PY
  echo "    C runtime from VCLibs 14.00 ARM (UWP, app container), plain names only"
  # (3)
  python "$(w "$gecko/tools/gen-apiset-shims.py")" "$(w "$STAGE")" "$(w "$BUILD/shims")" "$(w "$CL")" "$(w "$llvm/lld-link.exe")" \
    "$(w "$SDK/Lib/$SDKV_LIB/um/arm")" || { ANGLE_WHY="gen-apiset-shims.py failed"; return 1; }
  # (4), (5)
  local targets=("$(w "$STAGE/libEGL.dll")" "$(w "$STAGE/libGLESv2.dll")" "$(w "$STAGE/mozglue.dll")")
  python "$(w "$gecko/tools/strip-cfg.py")" "${targets[@]}" | sed 's/^/    /' || { ANGLE_WHY="strip-cfg.py failed"; return 1; }
  python "$(w "$gecko/tools/fix-thumb-pointers.py")" "${targets[@]}" | sed 's/^/    /' || { ANGLE_WHY="fix-thumb-pointers.py failed"; return 1; }
  # (6)
  local name map
  for name in libGLESv2 libEGL; do
    map="$maps/${name}_gn/${name}.map"
    [ -f "$map" ] || { ANGLE_WHY="no linker map for $name.dll ($map; MEGLER_ANGLE_MAPS) -- its virtual-call thunks would stay broken"; return 1; }
    python "$(w "$gecko/tools/patch-vcall-thunks.py")" "$(w "$STAGE/$name.dll")" "$(w "$map")" | sed 's/^/    /' ||
      { ANGLE_WHY="patch-vcall-thunks.py failed on $name.dll"; return 1; }
  done
  # What the five DLLs ask the loader for must be in the package beside them,
  # or be one of the phone's own DLLs that gecko-w10m's packages load against
  # by these names. Anything else would fail LoadPackagedLibrary with error 126.
  local dll need missing="" system=""
  for dll in libEGL.dll libGLESv2.dll mozglue.dll msvcp140.dll vcruntime140.dll; do
    while IFS= read -r need; do
      [ -n "$need" ] || continue
      # (Case-blind: the import tables say KERNEL32.dll and MSVCP140.dll.)
      if [ -n "$(find "$STAGE" -maxdepth 1 -iname "$need" -print -quit)" ]; then continue; fi
      case "${need,,}" in
        kernel32.dll|ole32.dll|ntdll.dll|bcrypt.dll|d3d11.dll|dxgi.dll|d3dcompiler_47.dll)
          case " $system " in *" ${need,,} "*) ;; *) system="$system ${need,,}" ;; esac ;;
        *) missing="$missing $dll->$need" ;;
      esac
    done < <(dependents "$STAGE/$dll")
  done
  [ -z "$missing" ] || { ANGLE_WHY="imports with nothing to satisfy them:$missing"; return 1; }
  echo "    every import is in the package or the phone's own:$system"
  echo "    ANGLE from $angle: libEGL.dll, libGLESv2.dll, mozglue.dll, the C runtime and $(ls "$STAGE" | grep -c -i -E '^(api|ext)-ms-win-') api-set forwarders"
  angle_patches_said "$angle" "python tools/build-angle.py makes Megler's own (MEGLER_GECKO set; build/angle/dist, which this script takes first)"
}
if [ "$ARCH" = arm ]; then
  echo "=== ANGLE ==="
  ANGLE_WHY=""
  if ! stage_angle; then
    # Nothing half-staged: an ANGLE that loads and then misbehaves is worse
    # than none.
    rm -f "$STAGE"/libEGL.dll "$STAGE"/libGLESv2.dll "$STAGE"/mozglue.dll "$STAGE"/msvcp140.dll "$STAGE"/vcruntime140.dll \
          "$STAGE"/api-ms-win-*.dll "$STAGE"/ext-ms-win-*.dll
    echo "    WARNING: ANGLE is NOT in this package: $ANGLE_WHY" >&2
    echo "    WARNING: the app will say \"ANGLE missing\" and no Android app can draw" >&2
    if [ -n "$BITGAPPS" ] && [ "$PACK" = 1 ]; then
      echo "--bitgapps: refusing to pack an unusable app without ANGLE" >&2
      exit 1
    fi
  fi
fi

# Windows 10 Mobile's package: Mesa's freedreno over D3DKMT (OpenGLES-For-Windows-Phone, drivers/mesa-arm32/README.md) beside
# ANGLE, which an app set to it in Settings' Graphics draws with (app/Megler/shell/Graphics.h; the core's mg_egl.c, mesa_load,
# falls back to ANGLE where it cannot have it). Staged after ANGLE, whose api-set forwarders are made for ANGLE's DLLs alone.
# Its three DLLs link their C runtime in and import KERNEL32.dll, api-sets, d3d11.dll and each other alone. libEGL.dll and
# libGLESv2.dll are staged as libEGL_mesa.dll and libGLESv2_mesa.dll: ANGLE's have their names at the package's root, and a
# module loaded by a name stands for every DLL of that name in the process (ANGLE's libEGL.dll imports libGLESv2.dll); the two
# import libgallium_wgl.dll, which Windows finds beside them. Not in Windows RT's package (--rt), the desktop's or the Xbox's:
# freedreno drives a phone's Adreno through Windows 10 Mobile's kernel-mode graphics driver. In the ARM64 package, which
# Windows 10 Mobile's arm64 builds (the Lumia 950 and 950 XL) share with ARM64 PCs, Mesa's ARM64 build (drivers/mesa-arm64,
# tools/build-mesa-arm32.cmd arm64): the shell offers it on a phone alone (shell/AppPackage.cpp, mesaChoosable).
stage_mesa() {
  local mesa="${MEGLER_MESA:-$ROOT/drivers/mesa-$([ "$ARCH" = arm64 ] && echo arm64 || echo arm32)}" src dll need missing="" staged
  local -A from=([libEGL.dll]="src/egl" [libGLESv2.dll]="src/mesa/glapi/es2api" [libgallium_wgl.dll]="src/gallium/targets/wgl")
  local -A as=([libEGL.dll]="libEGL_mesa.dll" [libGLESv2.dll]="libGLESv2_mesa.dll" [libgallium_wgl.dll]="libgallium_wgl.dll")
  for dll in libEGL.dll libGLESv2.dll libgallium_wgl.dll; do
    src="$mesa/${from[$dll]}/$dll"
    [ -f "$src" ] || src="$mesa/$dll"
    [ -f "$src" ] || { MESA_WHY="no $dll in $mesa (MEGLER_MESA)"; return 1; }
    cp "$src" "$STAGE/${as[$dll]}"
  done
  for dll in libEGL.dll libGLESv2.dll libgallium_wgl.dll; do
    staged="${as[$dll]}"
    while IFS= read -r need; do
      [ -n "$need" ] || continue
      case "${need,,}" in
        kernel32.dll|libgallium_wgl.dll|d3d11.dll|dxgi.dll|api-ms-win-*|ext-ms-win-*) ;;
        *) missing="$missing $staged->$need" ;;
      esac
    done < <(dependents "$STAGE/$staged")
  done
  [ -z "$missing" ] || { MESA_WHY="imports with nothing to satisfy them:$missing"; return 1; }
  # Their licences go with them (MIT, BSD and the others ask that their notices go with every copy): drivers/mesa-arm32/
  # LICENSES, whatever folder the DLLs came from, as mesa-licenses\ at the package's root -- into an app's own package too
  # while it carries Mesa (app/Megler/shell/Graphics.h, mesaLicenses).
  [ -f "$ROOT/drivers/mesa-arm32/LICENSES/README.md" ] || { MESA_WHY="no drivers/mesa-arm32/LICENSES"; return 1; }
  mkdir -p "$STAGE/mesa-licenses"
  cp "$ROOT/drivers/mesa-arm32/LICENSES/"* "$STAGE/mesa-licenses/"
  echo "    Mesa (freedreno, D3DKMT) from $mesa: libEGL_mesa.dll, libGLESv2_mesa.dll, libgallium_wgl.dll ($(stat -c %s "$STAGE/libgallium_wgl.dll") bytes), beside ANGLE; its licences in mesa-licenses\\ ($(ls "$STAGE/mesa-licenses" | tr '\n' ' '))"
}
# Keep the Gallium D3D12 EGL and GLES names distinct from ANGLE.
stage_mesa_xbox() {
  local mesa="$1" dll details need
  local readobj="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}/llvm-readobj.exe"
  local -a files=(libEGL.dll libGLESv2.dll libgallium_wgl.dll)
  local -A names=([libEGL.dll]=libEGL_mesa.dll [libGLESv2.dll]=libGLESv2_mesa.dll)
  local -a licenses=("$mesa"/LICENSES/*)
  [ -f "${licenses[0]}" ] || { echo "Mesa Xbox: no licence files in $mesa/LICENSES" >&2; return 1; }
  local -a runtime=(dxil.dll dxcompiler.dll z-1.dll msvcp140_app.dll vcruntime140_app.dll vcruntime140_1_app.dll)
  for dll in "${runtime[@]}"; do
    [ ! -f "$mesa/$dll" ] || files+=("$dll")
  done
  for dll in "${files[@]}"; do
    [ -f "$mesa/$dll" ] || { echo "Mesa Xbox: missing $mesa/$dll" >&2; return 1; }
    details=$("$readobj" --file-headers --coff-imports "$(w "$mesa/$dll")") || return 1
    if ! grep -q 'Machine: IMAGE_FILE_MACHINE_AMD64' <<< "$details"; then
      echo "Mesa Xbox: $mesa/$dll is not x64" >&2
      return 1
    fi
    while IFS= read -r need; do
      case "${need,,}" in
        libgallium_wgl.dll|dxil.dll|dxcompiler.dll|z-1.dll|msvcp140_app.dll|vcruntime140_app.dll|vcruntime140_1_app.dll)
          if [ ! -f "$mesa/${need,,}" ]; then
            echo "Mesa Xbox: $dll requires $need in $mesa" >&2
            return 1
          fi ;;
      esac
    done < <(sed -n 's/^  Name: //p' <<< "$details" | tr -d '\r')
  done
  for dll in "${files[@]}"; do
    cp "$mesa/$dll" "$STAGE/${names[$dll]:-$dll}" || return 1
  done
  mkdir -p "$STAGE/mesa-licenses" || return 1
  cp "${licenses[@]}" "$STAGE/mesa-licenses/" || return 1
  echo "    Mesa D3D12 (experimental) from $mesa"
}

# (Nothing of a stage of before: each build stages them anew, or not at all.)
rm -f "$STAGE"/libEGL_mesa.dll "$STAGE"/libGLESv2_mesa.dll "$STAGE"/libgallium_wgl.dll "$STAGE"/gles-default.txt
rm -rf "$STAGE/mesa-licenses"
if { [ "$ARCH" = arm ] && [ "$RT" = 0 ]; } || [ "$ARCH" = arm64 ]; then
  case "${MEGLER_GLES:-}" in
    ""|mesa)
      echo "=== Mesa (beside ANGLE; each app chooses: Settings, Graphics) ==="
      MESA_WHY=""
      if ! stage_mesa; then
        rm -f "$STAGE"/libEGL_mesa.dll "$STAGE"/libGLESv2_mesa.dll "$STAGE"/libgallium_wgl.dll
        rm -rf "$STAGE/mesa-licenses"
        echo "    WARNING: Mesa is NOT in this package: $MESA_WHY (apps draw with ANGLE, and Settings have no Graphics)" >&2
        if [ "${MEGLER_GLES:-}" = mesa ] && [ "$PACK" = 1 ]; then echo "MEGLER_GLES=mesa: refusing to pack without Mesa" >&2; exit 1; fi
      elif [ "${MEGLER_GLES:-}" = mesa ]; then
        # The choice where an app and Megler have none: Mesa (app/Megler/shell/Graphics.h, packageDefault).
        printf 'mesa\r\n' > "$STAGE/gles-default.txt"
        echo "    Mesa where nothing is chosen (MEGLER_GLES=mesa: gles-default.txt)"
      fi
      ;;
    angle) echo "=== Mesa: left out (MEGLER_GLES=angle): ANGLE alone ===" ;;
    *) echo "MEGLER_GLES: \"$MEGLER_GLES\" is neither mesa nor angle" >&2; exit 2 ;;
  esac
elif [ "$XBOX" = 1 ]; then
  # (Only when asked for: prebuilt DLLs of another project's are not taken into a package because a folder is there.)
  if [ -n "${MEGLER_MESA_XBOX:-}" ]; then
    echo "=== Mesa D3D12 (Xbox experimental) ==="
    stage_mesa_xbox "$(cygpath -u "$MEGLER_MESA_XBOX")" || exit 1
  fi
elif [ -n "${MEGLER_GLES:-}" ]; then
  echo "    (MEGLER_GLES is for Windows 10 Mobile's package)"
fi

# On desktop Windows: Megler's own build of the same ANGLE for the processor (python tools/build-angle.py --arch <arch>), its
# C runtime linked in and no mozglue, so the two DLLs are all of it; d3dcompiler_47.dll is the system's. What they import
# must be api-sets, Direct3D's DLLs or each other: anything else would fail LoadPackagedLibrary. kernel32.dll and ole32.dll
# by name too: an Xbox has neither for an app, and an ANGLE linked with kernel32.lib (before 0.1.0.680) loaded for no app
# there.
stage_angle_desktop() {
  local angle="${MEGLER_ANGLE_DESKTOP:-$ROOT/build/angle/$ARCH/dist}" dll need missing=""
  for dll in libEGL.dll libGLESv2.dll; do
    [ -f "$angle/$dll" ] || { ANGLE_WHY="no $dll in $angle (python tools/build-angle.py --arch $ARCH, or MEGLER_ANGLE_DESKTOP)"; return 1; }
  done
  cp "$angle/libEGL.dll" "$angle/libGLESv2.dll" "$STAGE/"
  for dll in libEGL.dll libGLESv2.dll; do
    while IFS= read -r need; do
      [ -n "$need" ] || continue
      case "${need,,}" in
        libglesv2.dll|d3d11.dll|dxgi.dll|d3dcompiler_47.dll|api-ms-win-*|ext-ms-win-*) ;;
        *) missing="$missing $dll->$need" ;;
      esac
    done < <(dependents "$STAGE/$dll")
  done
  [ -z "$missing" ] || { ANGLE_WHY="imports that are not api-sets or Direct3D's:$missing (an ANGLE of before 0.1.0.680? python tools/build-angle.py --arch $ARCH)"; return 1; }
  echo "    ANGLE from $angle: libEGL.dll, libGLESv2.dll ($(stat -c %s "$STAGE/libGLESv2.dll") bytes), importing api-sets and Direct3D's DLLs alone"
  angle_patches_said "$angle" "python tools/build-angle.py --arch $ARCH makes it again"
}
if [ "$DESKTOP" = 1 ]; then
  echo "=== ANGLE ==="
  ANGLE_WHY=""
  if ! stage_angle_desktop; then
    rm -f "$STAGE"/libEGL.dll "$STAGE"/libGLESv2.dll
    echo "    WARNING: ANGLE is NOT in this package: $ANGLE_WHY" >&2
    echo "    WARNING: the app will say \"ANGLE missing\" and no Android app can draw with OpenGL ES" >&2
    # (As the phone's: a package that brings Google's apps is one to hand out.)
    if [ -n "$BITGAPPS" ] && [ "$PACK" = 1 ]; then
      echo "--bitgapps: refusing to pack an unusable app without ANGLE" >&2
      exit 1
    fi
  fi
fi

# ARM64: the unwind data of Megler.exe and ANGLE's DLLs in the form Windows 10 Mobile's ARM64 builds (15254) can unwind.
# MSVC's C runtime and C++ library for ARM64 mark the functions that sign their return address (pac_sign_lr, packed CR 2),
# which that Windows' unwinder refuses: no C++ exception there can be dispatched, and the first one Megler throws, caught
# or not, ends it (0.1.0.813 on the Lumia 950 XL, while making its screens). tools/arm64-unwind-1703.py writes them as the
# nops pacibsp and autibsp are on those processors, and makes those two instructions nops in the code as well, so that code
# and unwind data agree where the processor has pointer authentication (desktop ARM64, a Snapdragon X: 0.1.0.233 ended at
# its first C++ exception without it). It also makes the C
# runtime's `mrs Xt, CurrentEL` (its LSE atomics check) `movz Xt, #0`: that Windows does not emulate the read for user mode
# and ends the process (0.1.0.814: AIDA64 in libGLESv2.dll), and user mode is EL0 everywhere; any other read of a register
# user mode may not read stops the build.
if [ "$ARCH" = arm64 ]; then
  echo "=== unwind data for Windows 10 Mobile's ARM64 (tools/arm64-unwind-1703.py) ==="
  UNWIND_FILES=()
  for f in Megler.exe libEGL.dll libGLESv2.dll libEGL_mesa.dll libGLESv2_mesa.dll libgallium_wgl.dll; do
    [ -f "$STAGE/$f" ] && UNWIND_FILES+=("$(w "$STAGE/$f")")
  done
  UNWIND_SAID="$(python "$(w "$ROOT/tools/arm64-unwind-1703.py")" "${UNWIND_FILES[@]}")" ||
    { echo "the unwind data or a system register read could not be rewritten: the package would end on a Windows 10 Mobile ARM64 phone" >&2; exit 1; }
  printf '%s\n' "$UNWIND_SAID" | sed 's|^.*[\\/]||; s|^|    |'
fi

# resources.pri: every packaged XAML app carries one (gecko-w10m: older XAML
# runtimes aren't known to tolerate its absence). From the manifest and the
# assets alone.
PRITMP="$BUILD/pri"
rm -rf "$PRITMP" && mkdir -p "$PRITMP/Assets"
cp "$STAGE/AppxManifest.xml" "$PRITMP/" && cp "$STAGE/Assets/"* "$PRITMP/Assets/"
"$SDKBIN/makepri.exe" createconfig /cf "$(w "$PRITMP/priconfig.xml")" /dq en-US /pv 10.0.0 /o > /dev/null
"$SDKBIN/makepri.exe" new /pr "$(w "$PRITMP")" /cf "$(w "$PRITMP/priconfig.xml")" \
  /mn "$(w "$PRITMP/AppxManifest.xml")" /of "$(w "$STAGE/resources.pri")" /o > /dev/null
rm -rf "$PRITMP"

# The template of resources.pri for the package of one Android app (core/src/appx/mg_appx_pri.c, shell/AppPackage.cpp):
# the resource map is named after the package, which is not Megler's, and makepri is not on the phone. So one is made for
# a placeholder name of 50 characters (every app package's name has that length), and another for a name one character
# apart, which tells where in the schema checksum's data the name sits (tools/pri-tails.py); the phone puts the name in
# and corrects the checksum. appx-template\resources.txt says the placeholder and the two tails.
PRI_PLACEHOLDER="MeglerApp.00000000000000000000000000000000000000Xy"
PRI_PROBE="MeglerApp.10000000000000000000000000000000000000Xy"
make_pri() {  # <folder> <identity name> <out>
  rm -rf "$1" && mkdir -p "$1/Assets"
  tr -d '\r' < "$STAGE/AppxManifest.xml" | sed -e "/<Identity[[:space:]]*$/,/\/>/s/Name=\"[^\"]*\"/Name=\"$2\"/" > "$1/AppxManifest.xml"
  cp "$STAGE/Assets/"* "$1/Assets/"
  "$SDKBIN/makepri.exe" createconfig /cf "$(w "$1/priconfig.xml")" /dq en-US /pv 10.0.0 /o > /dev/null
  "$SDKBIN/makepri.exe" new /pr "$(w "$1")" /cf "$(w "$1/priconfig.xml")" /mn "$(w "$1/AppxManifest.xml")" /of "$(w "$3")" /o > /dev/null
}
mkdir -p "$STAGE/appx-template"
make_pri "$BUILD/pri-template" "$PRI_PLACEHOLDER" "$STAGE/appx-template/resources.pri"
make_pri "$BUILD/pri-probe" "$PRI_PROBE" "$BUILD/pri-probe.pri"
PRI_TAILS="$(python "$(w "$ROOT/tools/pri-tails.py")" "$(w "$STAGE/appx-template/resources.pri")" "$(w "$BUILD/pri-probe.pri")" "$PRI_PLACEHOLDER" 10)" ||
  { echo "the app packages' resources.pri template: the name's places in its checksum were not found" >&2; exit 1; }
printf 'placeholder=%s\r\ntail1=%s\r\ntail2=%s\r\n' "$PRI_PLACEHOLDER" ${PRI_TAILS} > "$STAGE/appx-template/resources.txt"
rm -rf "$BUILD/pri-template" "$BUILD/pri-probe" "$BUILD/pri-probe.pri"
echo "    appx-template: resources.pri for app packages, the name's tails $PRI_TAILS"
echo "    staged $(find "$STAGE" -type f | wc -l) files, $(du -sk "$STAGE" | cut -f1) KB"

if [ "$PACK" = 1 ]; then
  # (ARCHNAME: the stage's, above.)
  PKG="$OUT/Megler_${VERSION}_${ARCHNAME}.appx"
  # MEGLER_FROM_RELEASE=<a released Megler ARM .appx>: what this build could not make here, taken finished
  # from that package -- ANGLE (libEGL.dll, libGLESv2.dll and mozglue.dll as the phone needs them, already through the
  # steps of "ANGLE" above), the app-local C runtime, the api-set forwarders, Google's apps (bitgapps/) and the
  # platform's apps (platform-apps/) -- each only where the stage has no file of that name. For a PC without
  # gecko-w10m's object directory (tools/build-angle.py needs it) or the Google apps' ZIP.
  if [ -n "${MEGLER_FROM_RELEASE:-}" ]; then
    [ -f "$MEGLER_FROM_RELEASE" ] || { echo "MEGLER_FROM_RELEASE: no such package: $MEGLER_FROM_RELEASE" >&2; exit 1; }
    echo "=== from $(basename "$MEGLER_FROM_RELEASE") ==="
    taken=0
    while IFS= read -r f; do
      case "$f" in
        libEGL.dll|libGLESv2.dll|mozglue.dll|msvcp140.dll|vcruntime140.dll|api-ms-win-*.dll|bitgapps/*.apk|platform-apps/*.apk) ;;
        *) continue ;;
      esac
      [ -e "$STAGE/$f" ] && continue
      mkdir -p "$STAGE/$(dirname "$f")"
      unzip -p "$MEGLER_FROM_RELEASE" "$f" > "$STAGE/$f" && taken=$((taken + 1))
    done < <(unzip -Z1 "$MEGLER_FROM_RELEASE" | tr -d '\r')
    echo "    $taken files taken"
  fi
  echo "=== pack ==="
  rm -f "$PKG"
  "$SDKBIN/makeappx.exe" pack /d "$(w "$STAGE")" /p "$(w "$PKG")" /o /nv > /dev/null
  echo "=== sign ==="
  # The signer's subject must be the manifest's Publisher (CN=Computershik, as
  # podium-w10m's and gecko-w10m's packages), and a phone installs only what a
  # certificate it trusts signed. So a certificate the user's phones already
  # trust is preferred to a new one: Megler's own if there is one, then
  # Podium's, then Gecko's; only without any of them is a new self-signed one
  # made (tools/sign-appx.ps1), as app/Megler/Megler.pfx.
  SIBLINGS="$(dirname "$ROOT")"
  CERT="${MEGLER_PFX:-}"
  PASSWORD="${MEGLER_PFX_PASSWORD:-}"
  if [ -z "$CERT" ]; then
    if [ -f "$APP/Megler.pfx" ]; then
      CERT="$APP/Megler.pfx"; : "${PASSWORD:=megler}"
    elif [ -f "$SIBLINGS/podium-w10m/app/PodiumW10m/Podium.pfx" ]; then
      CERT="$SIBLINGS/podium-w10m/app/PodiumW10m/Podium.pfx"; : "${PASSWORD:=podium_w10m}"
    elif [ -f "$SIBLINGS/gecko-w10m/app/GeckoW10m/Gecko.pfx" ]; then
      CERT="$SIBLINGS/gecko-w10m/app/GeckoW10m/Gecko.pfx"; : "${PASSWORD:=gecko_w10m}"
    else
      CERT="$APP/Megler.pfx"
    fi
  fi
  : "${PASSWORD:=megler}"
  echo "    certificate: $CERT"
  PUBLISHER="$(tr -d '\r' < "$STAGE/AppxManifest.xml" | sed -n '/<Identity/,/\/>/ s/.*Publisher="\([^"]*\)".*/\1/p' | head -1)"
  # Through PowerShell: msys2 hands its children an empty TEMP, and signtool
  # needs one to repack an appx (tools/sign-appx.ps1 explains).
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(w "$ROOT/tools/sign-appx.ps1")" \
    -Package "$(w "$PKG")" -Certificate "$(w "$CERT")" -Password "$PASSWORD" -Subject "$PUBLISHER" \
    -CerOut "$(w "$OUT/$([ "$EDGE" = 1 ] && echo Megler-Xbox-Edge.cer || echo Megler.cer)")" -SdkBin "$(w "$SDKBIN")"
  echo
  echo "PACKAGE: $PKG ($(( $(stat -c%s "$PKG") / 1024 )) KB)"
fi
