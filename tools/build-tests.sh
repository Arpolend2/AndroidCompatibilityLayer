#!/usr/bin/env bash
# Builds and runs the core's tests.
#
#   tools/build-tests.sh <arm | linux64 | arm64 | win> [options] [-- extra arguments for mg_tests]
#
# The options every build takes (the runs of each are below):
#   --list            list the build's test jobs, with the names --only knows them by, and stop
#   --quick           the core's run alone (the job `core`): what a change of the core wants first
#   --only <jobs>     only these jobs, names with commas between them or the option given again: a job's
#                     own name or another of its names -- a Java test app's name runs every job of the app
#                     (`--only gl` runs gl and gl-readback), `java` all the Java apps, `devices` the win
#                     build's cameras, sensors, Bluetooth, Wi-Fi and speech
#   --groups <groups> only these groups of the core's tests in its runs (mg_tests.c's mg_tests_run: host,
#                     storage, net, zip, sqlite, media, guest, dvm, ... -- each named as its function without
#                     test_; MG_TESTS_ONLY), and with no --only, only the core's runs (core, libcore)
#   -j <n>            jobs at once (MEGLER_TEST_JOBS, else MEGLER_JOBS, else 6); -j 1 runs them one by one
#   --no-run          build, run nothing
#   --no-libcore      leave out the run on Android's libcore (and so the Java test apps)
#   --no-java         leave out the Java test apps (arm)
# A change is tested with what it touches (`--quick`, `--groups dvm`, `--only data`); the whole suite, no --only, is
# what a branch is merged on. MG_TESTS_TIMES=1 says each group's time in the core's runs.
#
#   tools/build-tests.sh arm
#       The 32-bit ARM build, in WSL with arm-linux-gnueabihf-gcc, run under
#       qemu-arm: the one that executes guest code. Thumb-2 and hard-float,
#       like the phone's build. Needs the guest libraries (tools/build-guest.sh).
#   tools/build-tests.sh linux64
#       The x86_64 build, in WSL with its own gcc, run there natively: Linux's
#       x86_64 ABI is Android's (System V, LP64), so this build runs the guest
#       libraries of x86_64 (tools/build-guest.sh x86_64, build/guest/x86_64)
#       as they are, as desktop Windows' core does (docs/DESKTOP.md) -- the
#       guest linker's ELF64 and RELA, the x86 patcher, System V's native calls
#       -- with gdb at hand. Run as the arm build is: the tests, again on
#       Android's libcore (build/android9/root-x86_64, with x86_64's natives).
#       Not the bundles, whose tests choose 32-bit ARM's splits and this build
#       keeps its own processor's (as arm64 below), nor the Java test apps,
#       whose native libraries are armeabi-v7a's. Objects go to
#       ~/megler-build-x64 (MEGLER_WSL_BUILD's folder with -x64 after its
#       name).
#   tools/build-tests.sh arm64
#       ARM64's, with no ARM64 machine: the same core and tests compiled by
#       clang for Android's own aarch64 ABI against the NDK's bionic
#       (MEGLER_NDK, r21e: the static libc.a of API 29 in its sysroot), linked
#       into one static program (build/tests-arm64/mg_tests) and run in WSL
#       under qemu-aarch64 with the POSIX host, on the arm64-v8a guest test
#       libraries (tools/build-guest.sh arm64-v8a): ELF64, the patcher's
#       thread-pointer reads (through the island, bionic's own TPIDR_EL0
#       being the host's here), svc traps, AAPCS64's native calls and faults;
#       then again on Android's libcore with arm64-v8a's natives
#       (build/android9/root-arm64-v8a). Not the bundles, whose tests choose
#       32-bit ARM's splits, nor the Java test apps. The program is copied to
#       ~/megler-build-arm64 (MEGLER_WSL_BUILD's folder with -arm64 after its
#       name). Needs qemu-aarch64 in WSL (qemu-user).
#   tools/build-tests.sh win
#       The x64 build with MSVC, run here: the Win32 host layer and everything
#       that needs no ARM code. And the shell's drawing for a Java app
#       (app/Megler/player/GfxHost.cpp: Direct2D, DirectWrite, WIC), which
#       is built into this test program and run as its --gfx-windows mode:
#       scenes drawn through megler_gfx_host, written to build/gfx-pictures as
#       PNG files (sheet.png has all of them) and checked, twice -- the second
#       time with every canvas copied to a WIC bitmap and back -- and a third
#       time with Android's own fonts where build/android9 has them. Each run ends
#       with its own line of checks and failures. The ARM build has no
#       Direct2D and says so. And where `tools/build-tests.sh arm` has left
#       its records of the Java test apps' drawing (build/gfx-records), each
#       is drawn again here, by the stand-in and by Direct2D:
#       build/gfx-pictures/app-hello-N.png and app-demos-N.png.
#       And the shell's storage host (app/Megler/player/StorageHost.cpp:
#       Windows.Storage), built in likewise and run as --storage-windows: the
#       tests of the phone's folders in an app's storage once more, with
#       Windows.Storage's own objects handing the handles over where the
#       stand-in did, on folders of build/tests-win/scratch-storage. A PC's
#       test program is no app container: what the broker refuses an app is
#       not found out here.
#       And the shell's decoders for a Java app's MediaCodec
#       (app/Megler/player/CodecHost.cpp: Media Foundation's decoder
#       transforms), built in likewise and run as --codec-windows: the core's
#       codec over this PC's own decoders, fed the data app's streams
#       (core/tests/app/data/assets) and checked against what they hold,
#       and timed on 720p and 1080p streams it makes into build/media-speed
#       (tools/media-test-streams.py --speed, where Python and ffmpeg are).
#       And the shell's cameras for a Java app's android.hardware.Camera
#       (app/Megler/player/CameraHost.cpp: Windows.Media.Capture), built in
#       likewise and run as --camera-windows: the PC's first camera opened
#       through the core's camera code and a few pictures taken, or, on a PC
#       without one, a line that says so.
#       And the shell's sensors for an app's SensorManager and ASensorManager
#       (app/Megler/player/SensorHost.cpp: Windows.Devices.Sensors), built in
#       likewise and run as --sensors-windows: the PC's sensors listed through
#       the core's and each read a moment, or, on a PC without them, a line
#       that says so.
#       And the shell's window (app/Megler/player/WindowHost.cpp), built in
#       likewise and run as --window-windows: made with no panel (a test
#       program has no XAML), its swap chains presented to and never shown,
#       on this PC's graphics processor -- each way an app's picture comes
#       counted as it comes, the first kept and said in the log with what its
#       Present said, the player told of it at once (what the player's busy
#       overlay goes by), and a picture whose Present is refused.
#       And the shell's Bluetooth for an app's android.bluetooth
#       (app/Megler/player/BluetoothHost.cpp: Windows.Devices.Bluetooth),
#       built in likewise and run as --bluetooth-windows: connections to
#       devices made up as Windows gives them (core/tests/
#       mg_bluetooth_windows.cpp: the phone's interfaces and no more, and
#       each way Windows has of not answering), then the PC's radio and a
#       passive scan of three seconds -- nothing connected to or paired
#       with -- or, on a PC without a radio, a line that says so.
#       And the shell's Wi-Fi for an app's WifiManager (app/Megler/player/
#       WifiHost.cpp: Windows.Devices.WiFi), built in likewise and run as
#       --wifi-windows: the PC's adapter, one scan and its networks, the
#       network it is connected to -- or, on a PC without Wi-Fi, a line that
#       says so.
#       And the shell's speech synthesis for an app's TextToSpeech
#       (app/Megler/player/SpeechHost.cpp: Windows.Media.SpeechSynthesis),
#       built in likewise and run as --speech-windows: this PC's voices, its
#       default one speaking the SSML Megler's engine makes -- at the usual
#       rate, at twice it, an octave up -- its sound, format and word marks
#       checked, and a long utterance stopped; or, on a PC without voices, a
#       line that says so.
#       And the Xbox build's client of the console's Device Portal
#       (app/Megler/shell/DevicePortal.cpp), built in likewise and run as
#       --portal-windows against tools/device-portal-mock.py, a portal of the
#       tests' own that answers as an Xbox's does (Basic authentication, the
#       CSRF token, an install as a form of files, its state, the list of the
#       packages, an uninstall), over TLS with a certificate made here by
#       openssl for another name (plain HTTP where there is no openssl), where
#       Python is.
#       And, in a program of its own (mg_shell_tests.exe, from
#       core/tests/mg_shell_windows.cpp), the shell's start and its copies:
#       shell/Files.cpp's copies past the cache and their mending, the log's
#       last words written out at once (ShellLog.cpp), the start's steps and
#       watch (Startup.cpp), the plan and the making of the copies of the
#       package's Google APKs after the window is shown (BundledApks.cpp), and
#       the package volume every package Megler installs goes to, the one
#       Megler itself is on (Placement.cpp: a memory card's or the phone's),
#       and which folders of the apps' APKs in the shared folder an installed
#       package reads and which go (SharedApks.cpp), and the phone's network
#       as an app's ConnectivityManager is told of it (player/
#       NetworkState.cpp: Windows' profiles, and this PC's own network).
#       And, in another (mg_report_tests.exe, tools/report-test.sh), the
#       compatibility reports (docs/REPORTS.md): their scrubbing, CNG's
#       encryption, the summary, the inbox's sample reports, and their
#       sending against a GitHub of the tests' own (tools/report-inbox-mock.py).
#
# The arm and win builds unpack bundles of split APKs as the shell does (mg_tests
# --bundles, core/tests/mg_bundle_tests.c): the test app `splits` as an .apks
# and an .xapk (build/guest/java, made by tools/build-test-app.sh), and the
# real bundles that are in build/bundles, which are not in the repository
# (BiP, MangaDex and Magnit: copied there from where they were downloaded;
# those missing are said and left out).
#
# The arm, arm64 and win builds run libxaac's decoder in the core on its own
# (mg_tests --xaac, core/tests/mg_codec_tests.c): xHE-AAC with MPEG-D DRC and
# AAC stereo, mono (in one channel) and 5.1 from core/tests/app/data/assets,
# the PCM the same to the bit with the DRC decoder's memory fitted to the
# stream and as libxaac estimates it, and that memory.
#
# The arm and arm64 builds run a Unity "game" through the Unity driver in a
# process of its own (mg_tests --unity, unity-test.apk of
# tools/build-guest.sh): the loader, the engine and a library that System.load
# loads through the driver's JNI, as Firebase's C++ SDK is loaded.
#
# The tests are run twice where Android 9's boot class path has been unpacked
# (build/android9/boot): once with the Dalvik runtime on its built-in
# java.lang, and once more, the whole of them, with the runtime on Android's
# own libcore from the folder tools/dvm-android-root.sh puts together -- under
# qemu-arm with libcore's native libraries, on the PC without. A process has
# one runtime, so these are two processes; each ends with its own line of
# checks and failures, and the script fails if either does. --no-libcore
# leaves the second run out.
#
# And, under qemu-arm, each of the Java test apps (core/tests/app) is started
# through megler_run on that same folder with the Java framework in it, a process
# for each: `hello` and `demos`, where a JDK and the Android SDK's build tools
# are there to build the framework and the apps (tools/build-framework.sh,
# tools/build-test-app.sh; said and left out where they are not), and
# `natives`, the one with a native library of its own, where there is an NDK
# as well to build that (said and left out where there is none), and `crash`,
# which ends on an exception nothing catches, and `splits`, an app in several
# APKs, twice: given as its .apks and as its .xapk, each unpacked as the shell
# unpacks it and started from its base and splits; and `gl`, OpenGL ES from Java (a
# GLSurfaceView, EGL14, EGL10) on a stand-in that draws -- twice: with a test
# shell that composes the window from the frames the core hands it, and with one
# that refuses them, the core composing. And `data`, a database through
# the framework's android.database.sqlite, twice, the second run on what the
# first left, where the core has SQLite in it (build/sqlite). And `webview`,
# Android's System WebView on pages of the app's own server, where the
# Android root carries the explicitly staged WebView test provider. And `camera`, the
# old android.hardware.Camera on a stand-in for the shell's cameras, twice: the
# second time with every camera refused. And `screen`, whose surface is resized
# and turned from the host's side (megler_set_surface), as a PC's window or a
# phone turned does it: its activities made again or told, the pictures at the
# new size. And `scroll`, a screen made as WhatsApp's first one is, scrolled to
# the cards below its ScrollView's edge, twice: the second time with the flag
# no-node-damage. And `gms-host`, which hosts a stand-in for Google's own Play
# services (`gms-own`, a bundle of a base and splits, as Play Store installs
# Google's own) and starts a service of theirs: their code is told it runs in
# its application's process; twice, the user allowing and then refusing their
# own use of the location, which their package context's attribution tag
# follows; and an activity of theirs, which reads their splits' resources; and
# a third time, short, their provider asked while the app's main thread is busy.
# And `bluetooth`, Bluetooth LE's central side as MeshCore's app uses it, on a
# stand-in for the shell's radio (core/tests/mg_bluetooth_standin.c). And
# `nfc`, NFC's tags and card emulation on a stand-in for the shell's controller
# (core/tests/mg_nfc_standin.c, docs/NFC.md). And
# `wifi`, WifiManager's scans as Google Play services' network location uses
# them, on a stand-in for the shell's Wi-Fi (core/tests/mg_wifi_standin.c). And
# `pickers`, the intents of Android's documents UI, photo picker and camera app
# answered by a stand-in for the shell's picker and camera (mg_java_tests.c,
# system_pick): the results, the picked files' provider and the package
# manager's answers. And `playclient` and `playstore`, Play Feature Delivery
# (docs/PLAY-FEATURE-DELIVERY.md): an app that asks the Play Store for a
# feature module as Play Core does, and a stand-in for the Play Store, run in
# turn over one data folder as a phone's two processes have a folder in common
# (ten runs, and three of the Play Store's confirmation of a session; mg_java_tests.c, run_playclient and run_playconfirm). And `lvlclient` with
# `playstore`, Google Play licensing (docs/PLAY-LICENSING.md): an app that
# checks its licence as the License Verification Library does, on a phone
# without the Play Store and on one with it, whose side the test plays; and
# the Play Store answering the checks it left, then the Play Store's start refused and the run it holds back (five runs;
# run_lvlclient).
# And `crossapp` with `plugin`,
# two apps that work together as Total Commander and its plug-ins do: the
# first asks for an activity of the second with a whole Intent, the second is
# started for it and reads it. And `procs`, an app's activities, services and
# receivers in two processes, twice: from its launcher, and started for another
# app's request for its activity in the other process, which it then runs as
# (megler.Processes). And `phoenix`, an app that restarts its own process as
# ProcessPhoenix does (Viber), three runs over one data folder as the shell
# starts it again (megler.Restarts). And `isoproc`, an isolated service bound as two
# instances, each a process of its own with its own copy of the app's native
# library, as Chrome's renderers are. Their pictures are written to
# build/java-pictures as BMP files. Each is then run
# once more with its calls of the shell's drawing recorded
# (build/gfx-records/<app>.rec), for the Windows build to draw again.
# --no-java leaves these out.
#
# The runs are jobs (tools/run-test-jobs.sh): a job is one process, or a few run in turn where one must find what
# another left (the data app's two runs, Play Feature Delivery's thirteen), with data folders no other job has; the
# jobs run -j at once, the longest first as the last run timed them, and each one's output is printed whole when it
# ends, under a line "=== <job>: <seconds>s" (", FAILED" where it failed), then a line for each job with its time. The
# script fails if any job does. A job is stopped and failed after MEGLER_TEST_TIMEOUT seconds (3600; 0: never) under WSL.
#
# The builds are incremental, and a fresh worktree's first one is no slower than it must be: the core in WSL is built by
# make with gcc's lists of what each file includes (an object again only when its source, a header of it or the flags
# changed), through ccache where WSL has it (sudo apt install ccache), whose cache every checkout shares; on Windows MSVC
# compiles only the files whose object is older than what they include (tools/msvc-stale.py) and links only when an
# object changed. The framework, the test apps (MEGLER_JOBS at once) and the guest libraries are built when their
# sources are newer, on this side, while WSL compiles the core; Android's root and the test apps' APKs are copied into
# WSL once for all the jobs.
#
# Objects go to ~/megler-build inside WSL (the Windows drive is slow from
# there) and to build/tests-win here. MEGLER_WSL_BUILD names another folder
# in WSL, as WSL's own shell reads it (quoted here, so that this shell leaves
# the ~ alone: MEGLER_WSL_BUILD='~/megler-build-two'): two checkouts
# building at once must not share one.
#
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WB="${MEGLER_WSL_BUILD:-}"
[ -n "$WB" ] || WB='~/megler-build'
MODE="${1:-arm}"
shift || true
RUN=1
LIBCORE=1
JAVA=1
LIST=0
QUICK=0
ONLY=()
TGROUPS=""
PAR="${MEGLER_TEST_JOBS:-${MEGLER_JOBS:-6}}"
EXTRA=()
while [ $# -gt 0 ]; do
  case "$1" in
    --no-run) RUN=0 ;;
    --no-libcore) LIBCORE=0 ;;
    --no-java) JAVA=0 ;;
    --only) shift; ONLY+=(${1//,/ }) ;;
    --only=*) v="${1#--only=}"; ONLY+=(${v//,/ }) ;;
    --quick) QUICK=1 ;;
    --groups) shift; TGROUPS="$1" ;;
    --groups=*) TGROUPS="${1#--groups=}" ;;
    -j|--jobs) shift; PAR="$1" ;;
    -j*) PAR="${1#-j}" ;;
    --jobs=*) PAR="${1#--jobs=}" ;;
    --list) LIST=1 ;;
    --) shift; EXTRA=("$@"); break ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
[ "$PAR" -ge 1 ] 2> /dev/null || { echo "-j wants a number: $PAR" >&2; exit 2; }
# --quick: the core's run alone, unless --only names the jobs. --groups alone: the core's runs, the second one too.
if [ ${#ONLY[@]} = 0 ]; then
  if [ "$QUICK" = 1 ]; then ONLY=(core)
  elif [ -n "$TGROUPS" ]; then ONLY=(core libcore)
  fi
fi
# MG_TESTS_ONLY (core/tests/mg_tests.c: only the groups --groups names) and MG_TESTS_SKIP (guest functions left uncalled)
# reach what WSL runs too.
if [ -n "$TGROUPS" ]; then export MG_TESTS_ONLY="$TGROUPS"; fi
for v in MG_TESTS_SKIP MG_TESTS_ONLY MG_TESTS_TIMES; do
  if [ -n "${!v:-}" ]; then export WSLENV="${WSLENV:+$WSLENV:}$v"; fi
done
# The runs, as jobs (tools/run-test-jobs.sh): a job is a list of steps, run in turn in a process of its own, its data
# folders its own; the jobs -j at once, the longest first. `job` begins one (its name, the further names --only knows
# it by, and what it is, for --list), `step` adds a command to it -- its failure fails the job, and the job goes on to
# its next step -- and `note` a line it prints. The steps are written for the shell that runs them (WSL's for the
# builds run under it).
JOB_NAMES=()
declare -A JOB_TAGS=() JOB_BODY=() JOB_WHAT=()
CUR_JOB=""
job() { CUR_JOB="$1"; JOB_NAMES+=("$1"); JOB_TAGS[$1]=" $1 ${2:-} "; JOB_WHAT[$1]="${3:-}"; JOB_BODY[$1]=""; }
step() { JOB_BODY[$CUR_JOB]+="( $1 ) || st=1"$'\n'; }
note() { JOB_BODY[$CUR_JOB]+="echo $(printf '%q' "$1")"$'\n'; }
named() { # <name>: --only names it, or names nothing
  local t
  [ ${#ONLY[@]} = 0 ] && return 0
  for t in "${ONLY[@]}"; do [[ "$1" == *" $t "* ]] && return 0; done
  return 1
}
selected() { named "${JOB_TAGS[$1]}"; }
# Whether the run wants the Java test apps (and so the framework and the apps built), and Android's root.
wants_java() {
  local t
  [ "$JAVA" = 1 ] || return 1
  [ ${#ONLY[@]} = 0 ] && return 0
  for t in "${ONLY[@]}"; do case "$t" in core|libcore|bundles|unity|gfx-windows) ;; *) return 0 ;; esac; done
  return 1
}
wants_root() { [ "$LIBCORE" = 1 ] && { wants_java || named " libcore "; }; }
list_jobs() {
  local n
  echo "the test jobs of tools/build-tests.sh $MODE (--only takes any of the names in the first two columns):"
  for n in "${JOB_NAMES[@]}"; do printf '  %-18s %-28s %s\n' "$n" "$(echo ${JOB_TAGS[$n]# $n })" "${JOB_WHAT[$n]}"; done
}
run_jobs() { # <the repository's folder, as the jobs' shell sees it> <a folder of the runs' own, as it sees it> <wsl | here>
  local where="$1" state="$2" how="$3" dir="$ROOT/build/tests-run-$MODE" n count=0
  rm -rf "$dir"
  mkdir -p "$dir"
  : > "$dir/jobs"
  for n in "${JOB_NAMES[@]}"; do
    selected "$n" || continue
    printf 'st=0\n%sexit $st\n' "${JOB_BODY[$n]}" > "$dir/$n.sh"
    echo "$n" >> "$dir/jobs"
    count=$((count + 1))
  done
  if [ "$count" = 0 ]; then
    echo "--only ${ONLY[*]} names no test job of this build (--list lists them)" >&2
    STATUS=1
    return
  fi
  if [ "$how" = wsl ]; then
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash "$where/tools/run-test-jobs.sh" "$where/build/tests-run-$MODE" "$PAR" "$state/run" || STATUS=1
  else
    bash "$ROOT/tools/run-test-jobs.sh" "$dir" "$PAR" "$state/run" || STATUS=1
  fi
}

# The core in WSL (the arm and linux64 builds): compiled by make from a makefile written here (<base>.mk, run by
# <base>.sh), an object compiled again only when its source, a header it includes (gcc -MMD lists them) or the flags
# changed, MEGLER_JOBS at once, and the program linked again only when an object changed. Through ccache where WSL has
# it (sudo apt install ccache; MEGLER_CCACHE=0 leaves it out): its cache (~/.cache/ccache, 1 GB at most unless
# CCACHE_MAXSIZE says otherwise) is every checkout's, so a new worktree's first build takes what another one compiled
# from the same sources -- the paths in the objects are the repository's own (-fdebug-prefix-map), wherever it is.
wsl_build() { # <base path, without its extension> <WSL build folder> <compiler> <flags> <link flags>
  local base="$1" out="$2" cc="$3" flags="$4" ldflags="$5" s o extra objs=()
  {
    printf '.DELETE_ON_ERROR:\n.SUFFIXES:\nO := $(OUT)/objs\nall: $(OUT)/mg_tests\n'
    printf 'CFLAGS := %s\n' "$flags"
    for s in "${SRCS[@]}" "${ZSRCS[@]}"; do
      o="\$(O)/${s//\//_}.o"
      extra=""
      case "$s" in core/third_party/*) extra=" -w" ;; esac
      printf '%s: %s $(O)/flags\n\t@$(CCACHE) %s $(CFLAGS)%s -MMD -MP -MF $(@:.o=.d) -c %s -o $@ && echo %s >> $(O)/compiled\n' "$o" "$s" "$cc" "$extra" "$s" "$s"
      objs+=("$o")
    done
    printf 'OBJS := %s\n' "${objs[*]}"
    printf '$(OUT)/mg_tests: $(OBJS) $(O)/flags\n\t@%s %s -o $@ $(OBJS) -lm -lpthread -ldl\n' "$cc" "$ldflags"
    printf -- '-include $(OBJS:.o=.d)\n'
  } > "$base.mk"
  cat > "$base.sh" <<EOF
set -e
OUT=$out
mkdir -p \$OUT/objs
cd "$WROOT"
# (The objects of the build before make's, which no list of their headers came with.)
rm -rf \$OUT/obj \$OUT/sqlite.flags
CCACHE=
if [ "${MEGLER_CCACHE:-1}" != 0 ] && command -v ccache > /dev/null; then
  CCACHE=ccache
  export CCACHE_NOHASHDIR=1 CCACHE_MAXSIZE=${CCACHE_MAXSIZE:-1G}
fi
# (The compiler and its flags, which no object remembers: when they change -- SQLite or not, the WebP decoder or not --
# everything is compiled again.)
FLAGS="$cc $flags"
[ "\$(cat \$OUT/objs/flags 2> /dev/null)" = "\$FLAGS" ] || echo "\$FLAGS" > \$OUT/objs/flags
rm -f \$OUT/objs/compiled
make -k -j${MEGLER_JOBS:-8} --no-print-directory -f "$WROOT/${base#$ROOT/}.mk" OUT="\$OUT" CCACHE="\$CCACHE"
echo "built \$OUT/mg_tests (\$(cat \$OUT/objs/compiled 2> /dev/null | wc -l) of ${#objs[@]} files compiled\${CCACHE:+, through ccache})"
EOF
}

# The Dalvik runtime's generated sources and its tests' DEX files (build/guest/armeabi-v7a/dvm).
[ "$LIST" = 1 ] || bash "$ROOT/tools/build-dvm-fixtures.sh"
[ -f "$ROOT/build/android9/boot/core-oj.dex" ] || LIBCORE=0
[ "$LIBCORE" = 1 ] || JAVA=0
STATUS=0
# SQLite is compiled into the core where its amalgamation is (build/sqlite/sqlite3.c, tools/sqlite-fetch.sh): core/src/sqlite/mg_sqlite3.c
# includes it. Without it the core builds as before and says, when an app asks for a database, that it has none.
SQLITE_GCC=""
SQLITE_CL=()
if [ -f "$ROOT/build/sqlite/sqlite3.c" ] && [ -f "$ROOT/build/sqlite/sqlite3.h" ]; then
  SQLITE_GCC="-DMG_HAVE_SQLITE=1 -Ibuild/sqlite"
  SQLITE_CL=(/DMG_HAVE_SQLITE=1 "/I$(cygpath -w "$ROOT/build/sqlite")")
else
  echo "(no build/sqlite/sqlite3.c: the core is built without SQLite, and the tests that need it are left out)"
fi
# libwebp's decoder likewise, where its sources are (build/webp/src, tools/webp-fetch.sh): core/src/webp/mg_webp_*.c each compile one
# of its files. Without it a WebP picture goes to the shell's decoder like any other, and the tests of the core's own are left out.
WEBP_GCC=""
WEBP_CL=()
if [ -f "$ROOT/build/webp/src/dec/webp_dec.c" ] && [ -f "$ROOT/build/webp/src/webp/decode.h" ]; then
  WEBP_GCC="-DMG_HAVE_WEBP=1 -Ibuild/webp"
  WEBP_CL=(/DMG_HAVE_WEBP=1 "/I$(cygpath -w "$ROOT/build/webp")")
else
  echo "(no build/webp/src: the core is built without its WebP decoder, and the tests that need it are left out)"
fi
INTEGRITY_GCC=""
INTEGRITY_CL=()
AGAIN="the tests again, the Dalvik runtime on Android's libcore (build/android9/root)"
mapfile -t SRCS < <(cd "$ROOT" && { find core/src -maxdepth 3 -name '*.c'; find core/tests -maxdepth 1 -name '*.c'; } | sort)
mapfile -t ZSRCS < <(cd "$ROOT" && find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)

if [ "$MODE" = arm ]; then
  WROOT="/mnt/${ROOT:1:1}${ROOT:2}"
  if [ "$LIST" = 0 ]; then
    # While WSL compiles the core, this side builds the rest in the background: the Java framework and the test apps (only
    # where the tools to build them are, and only when their sources are newer; the apps half MEGLER_JOBS at once, the
    # compilers having the other half), then Android's root; and the guest libraries, again when any of their sources is
    # newer than the first of them build-guest.sh makes (the system's libc.so, linker and libart.so among them, which it
    # builds and copies). What they say is printed after the core's build.
    SIDE="$ROOT/build/tests-side-arm"
    rm -rf "$SIDE"
    mkdir -p "$SIDE"
    {
      if [ "$RUN" = 1 ] && wants_java; then
        if ! { bash "$ROOT/tools/build-framework.sh" && MEGLER_JOBS=$(( ${MEGLER_JOBS:-6} > 3 ? ${MEGLER_JOBS:-6} / 2 : 2 )) bash "$ROOT/tools/build-test-app.sh"; }; then
          echo "(the Java framework or the test apps could not be built here: the Java apps are not run)"
          touch "$SIDE/no-java"
        fi
      fi
      if [ "$RUN" = 1 ] && wants_root; then bash "$ROOT/tools/dvm-android-root.sh" || touch "$SIDE/no-root"; fi
    } > "$SIDE/java.log" 2>&1 &
    SIDE_JAVA=$!
    {
      { [ -f "$ROOT/build/guest/armeabi-v7a/libt_basic.so" ] \
        && [ -f "$ROOT/build/guest/armeabi-v7a/libt_pristine.so" ] \
        && [ -z "$(find "$ROOT/core/tests/guest" "$ROOT/tools/libc-so.py" "$ROOT/tools/libc-calls.c" "$ROOT/tools/linker-calls.c" "$ROOT/tools/libart-calls.cpp" "$ROOT/tools/build-libc.sh" -type f -newer "$ROOT/build/guest/armeabi-v7a/libt_basic.so" -print -quit)" ]; } || bash "$ROOT/tools/build-guest.sh" > /dev/null
    } > "$SIDE/guest.log" 2>&1 &
    SIDE_GUEST=$!
    BUILT=1
    wsl_build "$ROOT/build/tests-arm" "$WB" arm-linux-gnueabihf-gcc \
      "-std=gnu11 -O1 -g -mthumb -march=armv7-a -mfpu=neon -mfloat-abi=hard -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation -Icore/third_party/zlib -Icore/third_party/libxaac -D_GNU_SOURCE $SQLITE_GCC $WEBP_GCC $INTEGRITY_GCC -fdebug-prefix-map=$WROOT=." \
      "-mthumb"
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -- bash "$WROOT/build/tests-arm.sh" || BUILT=0
    GUEST_OK=1
    wait "$SIDE_JAVA" || true
    wait "$SIDE_GUEST" || GUEST_OK=0
    cat "$SIDE/java.log" "$SIDE/guest.log"
    [ "$BUILT" = 1 ] || { echo "the core's build failed" >&2; exit 1; }
    [ "$GUEST_OK" = 1 ] || { echo "tools/build-guest.sh failed" >&2; exit 1; }
    [ ! -f "$SIDE/no-root" ] || { echo "tools/dvm-android-root.sh failed" >&2; exit 1; }
    [ ! -f "$SIDE/no-java" ] || JAVA=0
  fi
  if [ "$RUN" = 1 ]; then
    Q="qemu-arm -L /usr/arm-linux-gnueabihf $WB/mg_tests"
    G="'$WROOT/build/guest/armeabi-v7a'"
    DVMAPK="\$([ -f $WB/mg.apk ] && echo --dvm-apk $WB/mg.apk)"
    # (The layer's log is the program's standard error: a job's output is both, joined inside WSL, where lines stay whole.)
    job core "" "the tests, the Dalvik runtime on its built-in java.lang"
    step "rm -rf $WB/scratch && $Q $G $WB/scratch $DVMAPK ${EXTRA[*]:-}"
    if [ "$LIBCORE" = 1 ]; then
      job libcore "" "the tests again, the runtime on Android's libcore"
      note "$AGAIN"
      step "rm -rf $WB/scratch-libcore && $Q $G $WB/scratch-libcore --dvm-android $WB/android-root $DVMAPK ${EXTRA[*]:-}"
    fi
    # Bundles of split APKs, unpacked as the shell unpacks them.
    job bundles "" "bundles of split APKs unpacked"
    step "rm -rf $WB/scratch-bundles && $Q --bundles '$WROOT/build/guest/java' $WB/scratch-bundles '$WROOT/build/bundles'; s=\$?; rm -rf $WB/scratch-bundles; exit \$s"
    # libxaac's decoder on its own: the streams of the data app (xHE-AAC with DRC, AAC stereo, mono, 5.1).
    job xaac "" "libxaac's decoder on the data app's streams"
    step "$Q --xaac '$WROOT/core/tests/app/data/assets'"
    # The Unity "game" through the Unity driver (an app runs once in a process: a process of its own).
    job unity "" "the Unity test game"
    note "the Unity test game (build/guest/armeabi-v7a/unity-test.apk), through megler_run"
    step "rm -rf $WB/scratch-unity && $Q --unity '$WROOT/build/guest/armeabi-v7a/unity-test.apk' $WB/scratch-unity; s=\$?; rm -rf $WB/scratch-unity; exit \$s"
    # The shell's drawing (Direct2D, DirectWrite, WIC) is only in the Windows build: this one has the mode and says so.
    job gfx-windows "core" "the shell's drawing, which this build has not"
    step "$Q --gfx-windows -"
    if [ "$JAVA" = 1 ]; then
      # Each app's job runs in its own data folder (java-data-<job>), its runs in turn; the jobs at once.
      java_run() { # <app> <data folder name> [arguments after the data folder and the Android root]
        local app="$1" data="$2"; shift 2
        step "$Q --java $app $WB/$app.apk $WB/java-data-$data $WB/android-root $*"
      }
      PICS="'$WROOT/build/java-pictures'"
      for app in hello demos natives crash gc gl screen bluetooth nfc wifi pickers; do
        if [ ! -f "$ROOT/build/guest/java/$app.apk" ]; then
          echo "(the Java test app $app is not run: build/guest/java/$app.apk was not built -- its native library needs the NDK, see tools/build-test-app.sh)"
          continue
        fi
        job "$app" "java" "the Java test app $app"
        note "the Java test app $app (build/guest/java/$app.apk), through megler_run"
        step "rm -rf $WB/java-data-$app"
        java_run "$app" "$app" "$PICS"
        if [ "$app" = hello ]; then
          # And an upright surface, as a phone held upright gives an app that does not ask for landscape: the same app, the
          # same checks. On the data folder the first run left (`again`): the code the JIT compiled then is taken from its
          # caches in this process (dvm/mg_dvm_jit_cache.c), and the checks pass with it.
          note "the Java test app hello again, on an upright surface (720 x 1280 at 320 dpi), on the JIT's caches of its first run"
          java_run hello hello "'$WROOT/build/java-pictures-upright'" 0 720x1280@320 again
        fi
      done
      # Two apps that work together, as Total Commander and its plug-ins do: `crossapp`, the app that asks, with `plugin` among
      # the phone's apps (MG_JAVA_OTHER_APKS); then `plugin`, started as the shell starts an app for the activity another one
      # asked for, with the request the first run left in the data folder the two runs share (mg_java_tests.c: run_crossapp,
      # run_plugin).
      if [ -f "$ROOT/build/guest/java/crossapp.apk" ] && [ -f "$ROOT/build/guest/java/plugin.apk" ]; then
        job crossapp "plugin java" "two apps that work together"
        note "the Java test app crossapp (build/guest/java/crossapp.apk), through megler_run: the app plugin (build/guest/java/plugin.apk) is on the phone beside it"
        step "rm -rf $WB/java-data-crossapp && MG_JAVA_OTHER_APKS=$WB/plugin.apk $Q --java crossapp $WB/crossapp.apk $WB/java-data-crossapp $WB/android-root -"
        note "the Java test app plugin (build/guest/java/plugin.apk), through megler_run: started for the activity the app crossapp asked for"
        # (The request's file through $(echo ...): a ~ after the @ would stay a ~.)
        step "MG_JAVA_START_ACTIVITY=@\$(echo $WB/java-data-crossapp/launch-request.txt) $Q --java plugin $WB/plugin.apk $WB/java-data-crossapp $WB/android-root -"
      else
        echo "(the Java test apps crossapp and plugin are not run: they were not built, see tools/build-test-app.sh)"
      fi
      # An app's processes (`procs`), twice: from its launcher, in the package's own process, and started for another app's
      # request for an activity of its other process, which the app then runs as (mg_java_tests.c: run_procs).
      if [ -f "$ROOT/build/guest/java/procs.apk" ]; then
        job procs "java" "an app's processes"
        for how in launcher alias; do
          note "the Java test app procs (build/guest/java/procs.apk), through megler_run: started $([ "$how" = alias ] && echo "for another app's request, its intent reaching FarAlias" || echo "from its launcher")"
          step "rm -rf $WB/java-data-procs"
          java_run procs procs - 0 480x800@160 "$how"
        done
      fi
      # An app that restarts its own process as ProcessPhoenix does (`phoenix`, as Viber does), three runs over one data
      # folder as the shell starts the app again: from its launcher, for its activity of ":phoenix" its main process ended
      # with, and for the main activity that one started as it ended; then from the launcher past a record too old to take
      # (mg_java_tests.c: run_phoenix).
      if [ -f "$ROOT/build/guest/java/phoenix.apk" ]; then
        job phoenix "java" "an app that restarts its process"
        step "rm -rf $WB/java-data-phoenix"
        for run in first second third stale; do
          note "the Java test app phoenix (build/guest/java/phoenix.apk), through megler_run: run $run, the app restarting its process as ProcessPhoenix does"
          java_run phoenix phoenix - 0 480x800@160 "$run"
        done
      fi
      # Isolated processes (`isoproc`), as Chrome's renderers: an isolated service bound as two instances, each a process with
      # its own copy of the app's native library (mg_java_tests.c: run_isoproc).
      if [ -f "$ROOT/build/guest/java/isoproc.apk" ]; then
        job isoproc "java" "isolated processes"
        note "the Java test app isoproc (build/guest/java/isoproc.apk), through megler_run: isolated processes"
        step "rm -rf $WB/java-data-isoproc"
        java_run isoproc isoproc - 0 480x800@160
      fi
      # Optional real microG integration, including a conflicting client GMS class.
      # Fetch the pinned upstream APK with tools/microg-fetch.sh first.
      if [ -f "$ROOT/build/microg/GmsCore.apk" ] && [ -f "$ROOT/build/guest/java/microg.apk" ]; then
        job microg "java" "microG's GmsCore"
        step "rm -rf $WB/java-data-microg && MG_JAVA_GMS_APK=$WB/GmsCore.apk $Q --java microg $WB/microg.apk $WB/java-data-microg $WB/android-root -"
      fi
      # Google's own Play services as an app hosts them, in a stand-in of theirs (gms-own: no microG in it), a bundle of a base
      # and splits as Play Store installs Google's own (unpacked as the shell unpacks one, its splits theirs): their code is told
      # it runs in its application's process, its main one; and their own location requests get an attribution tag once the
      # user allows them it, and none where the user refuses it (`deny`), the user asked once (mg_java_tests.c, run_gms_host).
      if [ -f "$ROOT/build/guest/java/gms-own.apks" ] && [ -f "$ROOT/build/guest/java/gms-host.apk" ]; then
        job gms-host "gms-own java" "Google's own Play services hosted"
        for answer in allow deny busy; do
          # (The second run asks their provider while the main thread stands on a latch, the first while it waits for a monitor,
          # the third -- which ends there -- while it is busy: their Application is attached once a run, so one run cannot show
          # two of them. Main.askWhileMainStands, Main.askWhileMainBusy.)
          stands=; [ "$answer" = deny ] && stands="MG_TEST_GMS_MAIN_STANDS=1 "
          [ "$answer" = busy ] && stands="MG_TEST_GMS_MAIN_BUSY=1 "
          if [ "$answer" = busy ]; then
            note "the Java test app gms-host (build/guest/java/gms-host.apk), hosting the stand-in for Google's own Play services (gms-own.apks): their provider asked while the main thread is busy"
          else
            note "the Java test app gms-host (build/guest/java/gms-host.apk), hosting the stand-in for Google's own Play services (gms-own.apks): their own location, the user's answer $answer"
          fi
          step "rm -rf $WB/java-data-gms-host && ${stands}MG_JAVA_GMS_APK=$WB/gms-own.apks $Q --java gms-host $WB/gms-host.apk $WB/java-data-gms-host $WB/android-root - 0 480x800@160 $answer"
        done
      fi
      # The app in several APKs, from each of its bundles: unpacked as the shell unpacks one, for a screen of 320 dpi, and run.
      if [ -f "$ROOT/build/guest/java/splits.apks" ] || [ -f "$ROOT/build/guest/java/splits.xapk" ]; then
        job splits "java" "an app in several APKs"
      fi
      for bundle in apks xapk; do
        if [ ! -f "$ROOT/build/guest/java/splits.$bundle" ]; then
          echo "(the Java test app splits is not run from its .$bundle: build/guest/java/splits.$bundle was not built -- its native library needs the NDK)"
          continue
        fi
        note "the Java test app splits (build/guest/java/splits.$bundle), unpacked and run through megler_run"
        step "rm -rf $WB/java-data-splits && $Q --java splits $WB/splits.$bundle $WB/java-data-splits $WB/android-root $PICS 0 720x1280@320"
      done
      # An app with isolated splits (android:isolatedSplits), built as Chrome 158 is: its activity in a feature split, each
      # feature split loaded by a class loader of its own (mg_java_tests.c: run_isolated).
      if [ -f "$ROOT/build/guest/java/isolated.apks" ]; then
        job isolated "java" "isolated splits"
        note "the Java test app isolated (build/guest/java/isolated.apks), unpacked and run through megler_run: isolated splits"
        step "rm -rf $WB/java-data-isolated && $Q --java isolated $WB/isolated.apks $WB/java-data-isolated $WB/android-root - 0 480x800@160"
      fi
      # Play Feature Delivery: the app that asks the Play Store for a feature module (playclient) and the stand-in for the Play
      # Store (playstore), in turn over one data folder -- the client on a phone without the Play Store, then with one that
      # takes no request up, and started anew (`held`: the Play Store not started again for a while); the Play Store taking the
      # request up and adding the module's split; the client that lost the
      # split again (`lost`: an update without it) asking anew; the Play Store adding it again; the client that ran when it was
      # added (`running`: not given the split) taking it as SplitCompat's files; the client with the module, asking for a second; the Play Store handing that one over as a file; the client taking it (run_playclient).
      if [ -f "$ROOT/build/guest/java/playclient.apk" ] && [ -f "$ROOT/build/guest/java/playstore.apk" ]; then
        job play "playclient playstore java" "Play Feature Delivery"
        step "rm -rf $WB/java-data-play"
        for run in playclient:no-store playclient playclient:held playstore playclient:lost playstore playclient:running playclient playstore playclient playstore:confirm playclient:confirm playstore:confirmed; do
          app=${run%%:*}
          script=; [ "$run" != "$app" ] && script=${run#*:}
          note "the Java test app $app (build/guest/java/$app.apk), through megler_run: Play Feature Delivery, ${script:-on what the runs before it left}"
          step "$Q --java $app $WB/$app.apk $WB/java-data-play $WB/android-root - 0 480x800@160 $script"
        done
      fi
      # Google Play licensing: the app that checks its licence as Google's License Verification Library does (lvlclient) on a
      # phone without the Play Store, then on one with the stand-in Play Store among its apps -- whose side of the files the
      # test plays -- and that Play Store, its licensing service answering the checks the client left (run_lvlclient). Each
      # run has the other app among the phone's apps (MG_JAVA_OTHER_APKS), described as the shell describes it.
      if [ -f "$ROOT/build/guest/java/lvlclient.apk" ] && [ -f "$ROOT/build/guest/java/playstore.apk" ]; then
        job lvl "lvlclient playstore java" "Google Play licensing"
        step "rm -rf $WB/java-data-lvl"
        for run in lvlclient:no-store lvlclient playstore:licensing lvlclient:refused lvlclient:held; do
          app=${run%%:*}
          script=; [ "$run" != "$app" ] && script=${run#*:}
          other=
          [ "$app" = lvlclient ] && [ "$script" != no-store ] && other="MG_JAVA_OTHER_APKS=$WB/playstore.apk"
          [ "$app" = playstore ] && other="MG_JAVA_OTHER_APKS=$WB/lvlclient.apk"
          note "the Java test app $app (build/guest/java/$app.apk), through megler_run: Google Play licensing, ${script:-with the Play Store on the phone}"
          step "$other $Q --java $app $WB/$app.apk $WB/java-data-lvl $WB/android-root - 0 480x800@160 $script"
        done
      fi
      # The database app, twice: the second run on the data folder the first left, to find what it wrote. Only where the core has SQLite in it.
      if [ -n "$SQLITE_GCC" ] && [ -f "$ROOT/build/guest/java/data.apk" ]; then
        job data "java" "the database app"
        for run in 1 2; do
          note "the Java test app data (build/guest/java/data.apk), through megler_run: run $run on its database"
          CLEAN=""
          [ "$run" = 1 ] && CLEAN="rm -rf $WB/java-data-data &&"
          # The second run with the flags trace-net, trace-exceptions, trace-stacks, trace-cpu, trace-native-stacks, trace-profile, two trace-calls, a trace-calls-within- and a trace-files- on, which mg_java_tests.c finds the lines of; and dex-code-out, the app's DEX file viewed without its code.
          [ "$run" = 2 ] && CLEAN="mkdir -p $WB/java-data-data/flags && touch $WB/java-data-data/flags/trace-net $WB/java-data-data/flags/trace-exceptions $WB/java-data-data/flags/trace-stacks $WB/java-data-data/flags/trace-cpu $WB/java-data-data/flags/trace-native-stacks $WB/java-data-data/flags/trace-profile $WB/java-data-data/flags/trace-calls-android.media.session.PlaybackState $WB/java-data-data/flags/trace-calls-within-android.media.session.PlaybackState $WB/java-data-data/flags/trace-calls-megler.test.data.Bytes $WB/java-data-data/flags/trace-files-libjavacore $WB/java-data-data/flags/dex-code-out &&"
          step "$CLEAN $Q --java data $WB/data.apk $WB/java-data-data $WB/android-root $PICS 0 480x800@160 run:$run"
        done
      else
        echo "(the Java test app data is not run: the core was built without SQLite)"
      fi
      # The camera app: the old android.hardware.Camera on a stand-in for the shell's cameras (core/tests/mg_camera_standin.c),
      # its previews' pictures checked in the window; and once more with every camera refused, as Windows refuses Megler the
      # camera when the user has said no.
      if [ -f "$ROOT/build/guest/java/camera.apk" ]; then
        job camera "java" "the camera app"
        for run in 1 2; do
          SCRIPT=""
          [ "$run" = 2 ] && SCRIPT="denied"
          note "the Java test app camera (build/guest/java/camera.apk), through megler_run${SCRIPT:+, every camera refused}"
          step "rm -rf $WB/java-data-camera"
          java_run camera camera "$PICS" 0 480x800@160 $SCRIPT
        done
      fi
      # The GL app again with a shell that does not compose the window (gl_frame says no): the core reads the frames back and
      # composes the window itself, the way taken where EGL shares no textures; the same checks of the picture.
      if [ -f "$ROOT/build/guest/java/gl.apk" ]; then
        job gl-readback "gl java" "the GL app, the window composed by the core"
        note "the Java test app gl again, the window composed by the core (the shell takes no frames)"
        step "rm -rf $WB/java-data-gl-readback"
        java_run gl gl-readback "'$WROOT/build/java-pictures-readback'" 0 480x800@160 readback
      fi
      # And natives likewise: the EGL surfaces its native code makes on a SurfaceView, in a context of its own, read back.
      if [ -f "$ROOT/build/guest/java/natives.apk" ]; then
        job natives-readback "natives java" "the natives app, the window composed by the core"
        note "the Java test app natives again, the window composed by the core (the shell takes no frames)"
        step "rm -rf $WB/java-data-natives-readback"
        java_run natives natives-readback "'$WROOT/build/java-pictures-readback'" 0 480x800@160 readback
      fi
      # The scrolled screen made as WhatsApp's first one is, twice: the frames drawn by what the nodes changed, and by the
      # views' rectangles alone (the flag no-node-damage, which the test puts in its data folder).
      if [ -f "$ROOT/build/guest/java/scroll.apk" ]; then
        job scroll "java" "a scrolled screen"
        for how in node-damage no-node-damage; do
          note "the Java test app scroll (build/guest/java/scroll.apk), through megler_run: $how"
          step "rm -rf $WB/java-data-scroll"
          java_run scroll scroll "$PICS" 0 480x800@160 "$how"
        done
      fi
      # hello and demos once more, with every call each makes of the shell's drawing written to build/gfx-records/<app>.rec
      # (core/tests/mg_gfx_record.c): what `tools/build-tests.sh win` draws again with Direct2D and DirectWrite.
      mkdir -p "$ROOT/build/gfx-records"
      for app in hello demos; do
        [ -f "$ROOT/build/guest/java/$app.apk" ] || continue
        job "record-$app" "$app record java" "$app's drawing recorded for the win build"
        step "rm -rf $WB/java-data-record-$app && $Q --gfx-record $app $WB/$app.apk $WB/java-data-record-$app $WB/android-root $WB/$app.rec 2>/dev/null && cp $WB/$app.rec '$WROOT/build/gfx-records/$app.rec'"
      done
    fi
    [ "$LIST" = 1 ] && { list_jobs; exit 0; }
    # What the jobs read, put in WSL's own disk first (the Windows drive is slow from there, and ICU maps 24 MB of the root),
    # once for all of them: Android's root, as tools/dvm-android-root.sh made it (rsync: what it no longer has goes), and the
    # test apps' APKs.
    PREP="mkdir -p $WB"
    if wants_root; then
      PREP="$PREP && rsync -a --delete '$WROOT/build/android9/root/' $WB/android-root/"
    fi
    if [ "$JAVA" = 1 ] && wants_java; then
      PREP="$PREP && cp -u '$WROOT/build/guest/java/'*.apk '$WROOT/build/guest/java/'*.apks '$WROOT/build/guest/java/'*.xapk $WB/"
      [ -f "$ROOT/build/microg/GmsCore.apk" ] && PREP="$PREP && cp -u '$WROOT/build/microg/GmsCore.apk' $WB/GmsCore.apk"
    fi
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash -c "$PREP" || STATUS=1
    run_jobs "$WROOT" "$WB" wsl
  fi
elif [ "$MODE" = linux64 ]; then
  WROOT="/mnt/${ROOT:1:1}${ROOT:2}"
  WB="$WB-x64"
  if [ "$LIST" = 0 ]; then
    # x86_64's guest libraries again when any of their sources is newer than the first of them build-guest.sh makes (the
    # system's libraries among them).
    { [ -f "$ROOT/build/guest/x86_64/libt_basic.so" ] \
      && [ -z "$(find "$ROOT/core/tests/guest" "$ROOT/tools/libc-so.py" "$ROOT/tools/libc-calls.c" "$ROOT/tools/linker-calls.c" "$ROOT/tools/libart-calls.cpp" "$ROOT/tools/build-libc.sh" -type f -newer "$ROOT/build/guest/x86_64/libt_basic.so" -print -quit)" ]; } || bash "$ROOT/tools/build-guest.sh" x86_64 > /dev/null
    wsl_build "$ROOT/build/tests-linux64" "$WB" gcc \
      "-std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation -Icore/third_party/zlib -Icore/third_party/libxaac -D_GNU_SOURCE $SQLITE_GCC $WEBP_GCC $INTEGRITY_GCC -fdebug-prefix-map=$WROOT=." ""
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -- bash "$WROOT/build/tests-linux64.sh"
  fi
  if [ "$RUN" = 1 ]; then
    # (The Dalvik runtime's DEX fixtures are every ABI's: build-dvm-fixtures.sh keeps them beside armeabi-v7a's libraries.)
    DVM="--dvm '$WROOT/build/guest/armeabi-v7a/dvm'"
    job core "" "the tests, the Dalvik runtime on its built-in java.lang"
    step "rm -rf $WB/scratch && $WB/mg_tests '$WROOT/build/guest/x86_64' $WB/scratch $DVM ${EXTRA[*]:-}"
    job unity "" "Unity native library paths"
    step "rm -rf $WB/scratch-unity && $WB/mg_tests --unity '$WROOT/build/guest/x86_64/unity-test.apk' $WB/scratch-unity"
    if [ "$LIBCORE" = 1 ]; then
      job libcore "" "the tests again, the runtime on Android's libcore with x86_64's natives"
      note "$AGAIN, with x86_64's natives (build/android9/root-x86_64)"
      step "rm -rf $WB/scratch-libcore && $WB/mg_tests '$WROOT/build/guest/x86_64' $WB/scratch-libcore $DVM --dvm-android $WB/android-root ${EXTRA[*]:-}"
    fi
    [ "$LIST" = 1 ] && { list_jobs; exit 0; }
    # Android's root copied into WSL's own disk first: the Windows drive is slow from there, and ICU maps 24 MB of it.
    if wants_root; then
      bash "$ROOT/tools/dvm-android-root.sh" --abi x86_64
      MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash -c "mkdir -p $WB && rsync -a --delete '$WROOT/build/android9/root-x86_64/' $WB/android-root/" || STATUS=1
    fi
    run_jobs "$WROOT" "$WB" wsl
  fi
elif [ "$MODE" = arm64 ]; then
  NDK="${MEGLER_NDK:-/c/Users/User/Documents/android-ndk-r21e}"
  LLVM="${MEGLER_LLVM:-/c/Program Files/LLVM/bin}"
  SYSROOT="$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot"
  LIBDIR="$SYSROOT/usr/lib/aarch64-linux-android/29"
  BUILTINS="$(ls "$NDK"/toolchains/llvm/prebuilt/windows-x86_64/lib64/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a 2>/dev/null | head -1)"
  { [ -f "$LIBDIR/libc.a" ] && [ -f "$BUILTINS" ]; } || { echo "no static bionic or compiler-rt for aarch64 in $NDK (set MEGLER_NDK)" >&2; exit 1; }
  [ -x "$LLVM/clang.exe" ] || { echo "no clang in $LLVM (set MEGLER_LLVM)" >&2; exit 1; }
  { [ -f "$ROOT/build/guest/arm64-v8a/libt_basic.so" ] \
    && [ -z "$(find "$ROOT/core/tests/guest" "$ROOT/tools/libc-so.py" "$ROOT/tools/libc-calls.c" "$ROOT/tools/linker-calls.c" "$ROOT/tools/libart-calls.cpp" "$ROOT/tools/build-libc.sh" -type f -newer "$ROOT/build/guest/arm64-v8a/libt_basic.so" -print -quit)" ]; } || bash "$ROOT/tools/build-guest.sh" arm64-v8a > /dev/null
  if [ "$LIST" = 0 ]; then
    OUT="$ROOT/build/tests-arm64"
    mkdir -p "$OUT/obj"
    cd "$ROOT"
    # The linux64 build's flags, for Android's ABI; atomics inline (NDK r21e's compiler-rt has no __aarch64_ldadd4_acq_rel
    # and its kin, which clang's outline atomics call).
    FLAGS=(--target=aarch64-linux-android29 "--sysroot=$SYSROOT" -std=gnu11 -O1 -g -mno-outline-atomics -Wall -Wextra -Wno-unused-parameter
           -Wno-sign-compare -Wno-format-truncation -Icore/third_party/zlib -Icore/third_party/libxaac -D_GNU_SOURCE $SQLITE_GCC $WEBP_GCC $INTEGRITY_GCC)
    [ "$(cat "$OUT/obj/flags" 2>/dev/null)" = "${FLAGS[*]}" ] || rm -f "$OUT/obj/"*.o
    echo "${FLAGS[*]}" > "$OUT/obj/flags"
    newest_header="$(find core/include core/src core/tests \( -name '*.h' -o -name '*.inc' \) | xargs ls -t | head -1)"
    compile_arm64() {
      local src="$1" extra="$2" obj="$OUT/obj/$(echo "$1" | tr '/' '_').o"
      if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] || [ "$newest_header" -nt "$obj" ] \
         || { [ "$src" = core/src/sqlite/mg_sqlite3.c ] && [ -f build/sqlite/sqlite3.c ] && [ build/sqlite/sqlite3.c -nt "$obj" ]; }; then
        "$LLVM/clang.exe" "${FLAGS[@]}" $extra -c "$src" -o "$obj" 2> "$obj.log" || { cat "$obj.log" >&2; rm -f "$obj"; echo "FAILED: $src" >&2; return 1; }
      fi
    }
    for s in "${SRCS[@]}"; do
      compile_arm64 "$s" "" &
      while [ "$(jobs -r | wc -l)" -ge "${MEGLER_JOBS:-12}" ]; do sleep 0.1; done
    done
    for s in "${ZSRCS[@]}"; do
      compile_arm64 "$s" "-w" &
      while [ "$(jobs -r | wc -l)" -ge "${MEGLER_JOBS:-12}" ]; do sleep 0.1; done
    done
    wait
    for s in "${SRCS[@]}" "${ZSRCS[@]}"; do
      [ -f "$OUT/obj/$(echo "$s" | tr '/' '_').o" ] || { echo "not compiled: $s" >&2; exit 1; }
    done
    # One static program: bionic's static libc of API 29 (static bionic's dlopen loads nothing, and nothing here needs it:
    # the guest libraries are the core's own loader's). -nostdlib, as clang's own runtime libraries are not the NDK's.
    # (The objects are named in a response file: with libxaac's (core/src/xaac) the command line was longer than Windows
    # takes, "Argument list too long".)
    for o in "$OUT/obj/"*.o; do printf '"%s"\n' "$(cygpath -m "$o")"; done > "$OUT/objects.rsp"
    "$LLVM/clang.exe" --target=aarch64-linux-android29 "--sysroot=$SYSROOT" -static -nostdlib -fuse-ld=lld -Wl,-z,max-page-size=4096 \
      -o "$OUT/mg_tests" "$LIBDIR/crtbegin_static.o" "@$(cygpath -m "$OUT/objects.rsp")" \
      -Wl,--start-group "$LIBDIR/libm.a" "$LIBDIR/libdl.a" "$BUILTINS" "$LIBDIR/libc.a" -Wl,--end-group "$LIBDIR/crtend_android.o"
    echo "built $OUT/mg_tests"
  fi
  WROOT="/mnt/${ROOT:1:1}${ROOT:2}"
  WB="$WB-arm64"
  if [ "$RUN" = 1 ]; then
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -- bash -c "command -v qemu-aarch64 > /dev/null" \
      || { echo "no qemu-aarch64 in WSL (sudo apt install qemu-user)" >&2; exit 1; }
    DVM="--dvm '$WROOT/build/guest/armeabi-v7a/dvm'"
    job core "" "the tests, the Dalvik runtime on its built-in java.lang"
    step "rm -rf $WB/scratch && qemu-aarch64 $WB/mg_tests '$WROOT/build/guest/arm64-v8a' $WB/scratch $DVM ${EXTRA[*]:-}"
    job unity "" "the Unity test game"
    note "the Unity test game (build/guest/arm64-v8a/unity-test.apk), through megler_run"
    step "rm -rf $WB/scratch-unity && qemu-aarch64 $WB/mg_tests --unity '$WROOT/build/guest/arm64-v8a/unity-test.apk' $WB/scratch-unity; s=\$?; rm -rf $WB/scratch-unity; exit \$s"
    job xaac "" "libxaac's decoder on the data app's streams"
    step "qemu-aarch64 $WB/mg_tests --xaac '$WROOT/core/tests/app/data/assets'"
    if [ "$LIBCORE" = 1 ]; then
      job libcore "" "the tests again, the runtime on Android's libcore with arm64-v8a's natives"
      note "$AGAIN, with arm64-v8a's natives (build/android9/root-arm64-v8a)"
      step "rm -rf $WB/scratch-libcore && qemu-aarch64 $WB/mg_tests '$WROOT/build/guest/arm64-v8a' $WB/scratch-libcore $DVM --dvm-android $WB/android-root ${EXTRA[*]:-}"
    fi
    [ "$LIST" = 1 ] && { list_jobs; exit 0; }
    # The program, and Android's root, copied into WSL's own disk first: the Windows drive is slow from there, and ICU maps
    # 24 MB of the root.
    PREP="mkdir -p $WB && cp '$WROOT/build/tests-arm64/mg_tests' $WB/mg_tests"
    if wants_root; then
      bash "$ROOT/tools/dvm-android-root.sh" --abi arm64-v8a
      PREP="$PREP && rsync -a --delete '$WROOT/build/android9/root-arm64-v8a/' $WB/android-root/"
    fi
    MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash -c "$PREP" || STATUS=1
    run_jobs "$WROOT" "$WB" wsl
  fi
elif [ "$MODE" = win ]; then
  for cl in "/c/Program Files/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe "/c/Program Files (x86)/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe; do
    [ -f "$cl" ] && VC="${cl%/bin/Hostx64/x64/cl.exe}"
  done
  [ -n "${VC:-}" ] || { echo "no MSVC found" >&2; exit 1; }
  SDK="/c/Program Files (x86)/Windows Kits/10"
  SDKV="${MEGLER_SDK_VERSION:-10.0.22621.0}"
  w() { cygpath -w "$1"; }
  export INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$SDKV/ucrt");$(w "$SDK/Include/$SDKV/shared");$(w "$SDK/Include/$SDKV/um")"
  export LIB="$(w "$VC/lib/x64");$(w "$SDK/Lib/$SDKV/ucrt/x64");$(w "$SDK/Lib/$SDKV/um/x64")"
  export PATH="$VC/bin/Hostx64/x64:$PATH"
  export VSLANG=1033 MSYS2_ARG_CONV_EXCL="*"
  # (MEGLER_TESTS_OPT: the C compiler's optimisation, /O1 unless told; tools/dvm-bench.sh builds with /O2, as the app is
  # built, into a folder of its own named by MEGLER_TESTS_OUT.)
  OPT="${MEGLER_TESTS_OPT:-/O1}"
  # (MEGLER_JOBS: the compilers at once, as the other builds take it; a bare /MP is one for every processor, and this PC
  # turns itself off with all sixteen of its busy.)
  MP="/MP${MEGLER_JOBS:-}"
  OUT="${MEGLER_TESTS_OUT:-$ROOT/build/tests-win}"
  # (MEGLER_TESTS_XBOX_GRAPHICS=1: the Xbox's presentation compiled in, MG_TEST_XBOX_GRAPHICS (core/include/
  # megler_graphics_config.h), in a folder of its own, build/tests-win-xbox unless MEGLER_TESTS_OUT says another: what only
  # the Xbox's package has, tried on a PC.)
  XBOX_GFX=()
  if [ "${MEGLER_TESTS_XBOX_GRAPHICS:-0}" = 1 ]; then
    XBOX_GFX=(/DMG_TEST_XBOX_GRAPHICS=1)
    OUT="${MEGLER_TESTS_OUT:-$ROOT/build/tests-win-xbox}"
  fi
  if [ "$LIST" = 0 ]; then
  mkdir -p "$OUT"
  CL="$VC/bin/Hostx64/x64/cl.exe"
  COMPILED=0
  # Only what changed is compiled (tools/msvc-stale.py): a group's sources whose object is older than the source or than
  # anything it included (cl's /sourceDependencies lists that beside each object), or all of the group's when its
  # options or INCLUDE changed. A stale object is deleted before its source is compiled, and so is an object whose
  # source is gone: a file that no longer compiles fails the link instead of leaving its old object to be linked with
  # the others (whose structures may have changed since). Sources are named in a response file (with libxaac's
  # (core/src/xaac) the command line was longer than Windows takes, "Argument list too long").
  #   cl_group <object folder> <cl's arguments> -- <sources, Windows' paths>
  cl_group() {
    local dir="$1" args=() key=() a stale=()
    shift
    while [ "$1" != -- ]; do args+=("$1"); shift; done
    shift
    for a in "${args[@]}"; do case "$a" in /MP*) ;; *) key+=("$a") ;; esac; done
    mkdir -p "$dir"
    printf '%s\n' "$@" > "$dir/sources.txt"
    mapfile -t stale < <(python -I "$(w "$ROOT/tools/msvc-stale.py")" "$(w "$dir")" "$(w "$CL") ${key[*]} INCLUDE=$INCLUDE" "@$(w "$dir/sources.txt")")
    [ ${#stale[@]} = 0 ] && return 0
    printf '"%s"\n' "${stale[@]}" > "$dir/stale.rsp"
    "$CL" "${args[@]}" "/Fo$(w "$dir")\\" /sourceDependencies "$(w "$dir")\\" "@$(w "$dir/stale.rsp")" | grep -v -E '^[A-Za-z0-9_]+\.(c|cpp)$' || true
    COMPILED=$((COMPILED + ${#stale[@]}))
  }
  # (A program is linked again only when an object of it changed, or what it is linked from or with: its arguments, its
  # folders' objects, and LINK_EXTRA, what else the caller says it depends on.)
  #   link_if <program> <link's arguments>...
  link_if() {
    local exe="$1" record="$1.link" key dirs=() a
    shift
    for a in "$@"; do case "$a" in *'\*.obj') dirs+=("$(cygpath -u "${a%'\*.obj'}")") ;; esac; done
    key="$(printf '%s\n' "$@" "${LINK_EXTRA:-}"; ls "${dirs[@]}" | grep -i '\.obj$')"
    if [ -f "$exe" ] && [ "$(cat "$record" 2> /dev/null)" = "$key" ] \
       && [ -z "$(find "${dirs[@]}" -name '*.obj' -newer "$exe" -print -quit)" ]; then
      echo "($(basename "$exe") is newer than its objects: not linked again)"
      return 0
    fi
    rm -f "$exe" "$record"
    "$VC/bin/Hostx64/x64/link.exe" /nologo "$@" "/OUT:$(w "$exe")" || return 1
    printf '%s' "$key" > "$record"
  }
  # (The sources' Windows paths from one cygpath: a cygpath a file was ten seconds of a build that had nothing to compile.)
  mapfile -t CORE_W < <(cygpath -w "${SRCS[@]/#/$ROOT/}")
  mapfile -t ZALL < <(cygpath -w "${ZSRCS[@]/#/$ROOT/}")
  # (MG_GFX_WINDOWS, MG_STORAGE_WINDOWS, MG_CODEC_WINDOWS, MG_CAMERA_WINDOWS, MG_SENSORS_WINDOWS, MG_BLUETOOTH_WINDOWS,
  # MG_WIFI_WINDOWS, MG_SPEECH_WINDOWS, MG_PORTAL_WINDOWS, MG_WINDOW_WINDOWS, MG_ANGLE_WINDOWS: this build has the shell's
  # drawing, its storage host, its decoders, its cameras, its sensors, its Bluetooth, its Wi-Fi, its speech synthesis, the
  # Xbox build's Device Portal client and the shell's window in it, and loads ANGLE itself; mg_tests_main.c's --gfx-windows,
  # --storage-windows, --codec-windows, --camera-windows, --sensors-windows, --bluetooth-windows, --wifi-windows,
  # --speech-windows, --portal-windows, --window-windows and --angle-windows modes.)
  cl_group "$OUT/obj" /nologo /c "$OPT" /MT /W3 /std:c11 /utf-8 "$MP" /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS /DMG_GFX_WINDOWS /DMG_STORAGE_WINDOWS /DMG_CODEC_WINDOWS /DMG_CAMERA_WINDOWS /DMG_SENSORS_WINDOWS /DMG_BLUETOOTH_WINDOWS /DMG_WIFI_WINDOWS /DMG_SPEECH_WINDOWS /DMG_PORTAL_WINDOWS /DMG_WINDOW_WINDOWS /DMG_ANGLE_WINDOWS /DMG_DL_TESTS "${SQLITE_CL[@]}" "${WEBP_CL[@]}" ${INTEGRITY_CL[@]+"${INTEGRITY_CL[@]}"} ${XBOX_GFX[@]+"${XBOX_GFX[@]}"} \
    "/I$(w "$ROOT/core/third_party/zlib")" "/I$(w "$ROOT/core/third_party/libxaac")" -- "${CORE_W[@]}"
  cl_group "$OUT/zobj" /nologo /c /O1 /MT /w "$MP" /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS -- "${ZALL[@]}"
  # The shell's drawing itself, the very file the phone's package is built from (it is plain COM, no WinRT), and the few
  # lines that hand it to the tests: C++, with the shell's own flags.
  GFX_SRC=("$(w "$ROOT/app/Megler/player/GfxHost.cpp")" "$(w "$ROOT/core/tests/mg_gfx_windows.cpp")")
  GFX_FLAGS=(/nologo /c /MT /W3 /EHsc /GR /permissive- /std:c++20 /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS
             "/I$(w "$ROOT/app/Megler")" "/I$(w "$ROOT/core/include")" ${XBOX_GFX[@]+"${XBOX_GFX[@]}"})
  cl_group "$OUT/gfxobj" "${GFX_FLAGS[@]}" /O2 "$MP" -- "${GFX_SRC[@]}"
  for obj in GfxHost mg_gfx_windows; do
    [ -f "$OUT/gfxobj/$obj.obj" ] || { echo "compile failed: $obj.cpp" >&2; exit 1; }
  done
  # The same file against the headers of the SDK whose libraries the phone's package links (10.0.15063, Windows 10
  # Mobile's last): an interface that only a later Windows has would compile above and fail on the phone.
  OLD_SDK="${MEGLER_SDK_LIB:-10.0.15063.0}"
  if [ -f "$SDK/Include/$OLD_SDK/um/d2d1_1.h" ]; then
    INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$OLD_SDK/ucrt");$(w "$SDK/Include/$OLD_SDK/shared");$(w "$SDK/Include/$OLD_SDK/um")" \
      cl_group "$OUT/gfxobj-old" "${GFX_FLAGS[@]}" /Od -- "${GFX_SRC[0]}"
    [ -f "$OUT/gfxobj-old/GfxHost.obj" ] || { echo "GfxHost.cpp does not compile against the SDK $OLD_SDK headers" >&2; exit 1; }
    echo "GfxHost.cpp also compiles against the SDK $OLD_SDK headers"
  else
    echo "(no SDK $OLD_SDK headers here: GfxHost.cpp was not compiled against them)"
  fi
  # The shell's storage host too (app/Megler/player/StorageHost.cpp: Windows.Storage, through C++/WinRT), the very file
  # the phone's package is built from, with the shell's Strings.cpp and the few lines that hand it to the tests and stand
  # in for the rest of the shell (core/tests/mg_storage_windows.cpp). The shell's precompiled header is read as a plain
  # header here; the projection's headers are the SDK's own. Compiled as for an app container (WINAPI_FAMILY_APP), which
  # is what the phone's package is compiled as: the headers then show what an app may call and nothing else.
  # And the shell's decoders for a Java app's MediaCodec (app/Megler/player/CodecHost.cpp: Media Foundation's decoder
  # transforms), likewise, with the lines that hand them to the tests (core/tests/mg_codec_windows.cpp), and its reader of
  # whole files (player/MediaHost.cpp), for the files of sound alone a Java app's MediaPlayer and SoundPool hand it; the
  # shell's log they write to is mg_storage_windows.cpp's. And the shell's cameras (player/CameraHost.cpp:
  # Windows.Media.Capture), with the lines that hand them to the tests (core/tests/mg_camera_windows.cpp). And the shell's
  # sensors (player/SensorHost.cpp: Windows.Devices.Sensors), likewise (core/tests/mg_sensors_windows.cpp). And its
  # Bluetooth (player/BluetoothHost.cpp: Windows.Devices.Bluetooth), likewise (core/tests/mg_bluetooth_windows.cpp), and its
  # Wi-Fi (player/WifiHost.cpp: Windows.Devices.WiFi), likewise (core/tests/mg_wifi_windows.cpp), and its speech synthesis
  # (player/SpeechHost.cpp: Windows.Media.SpeechSynthesis), likewise (core/tests/mg_speech_windows.cpp). And the Xbox
  # build's Device Portal client (shell/DevicePortal.cpp: Windows.Web.Http), with the tests that drive it against the mock
  # portal (core/tests/mg_portal_windows.cpp); no package but the Xbox's has the client (tools/build-appx.sh --xbox).
  STORAGE_SRC=("$(w "$ROOT/app/Megler/player/StorageHost.cpp")" "$(w "$ROOT/app/Megler/shell/Strings.cpp")" "$(w "$ROOT/core/tests/mg_storage_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/CodecHost.cpp")" "$(w "$ROOT/core/tests/mg_codec_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/MediaHost.cpp")"
               "$(w "$ROOT/app/Megler/player/CameraHost.cpp")" "$(w "$ROOT/core/tests/mg_camera_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/SensorHost.cpp")" "$(w "$ROOT/core/tests/mg_sensors_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/BluetoothHost.cpp")" "$(w "$ROOT/core/tests/mg_bluetooth_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/WifiHost.cpp")" "$(w "$ROOT/core/tests/mg_wifi_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/SpeechHost.cpp")" "$(w "$ROOT/core/tests/mg_speech_windows.cpp")"
               "$(w "$ROOT/app/Megler/shell/DevicePortal.cpp")" "$(w "$ROOT/core/tests/mg_portal_windows.cpp")"
               "$(w "$ROOT/app/Megler/player/WindowHost.cpp")" "$(w "$ROOT/core/tests/mg_window_windows.cpp")")
  INCLUDE="$INCLUDE;$(w "$SDK/Include/$SDKV/winrt");$(w "$SDK/Include/$SDKV/cppwinrt")" \
    cl_group "$OUT/storageobj" "${GFX_FLAGS[@]}" /Zc:__cplusplus /bigobj /DWINAPI_FAMILY=WINAPI_FAMILY_APP /O1 "$MP" -- "${STORAGE_SRC[@]}"
  for obj in StorageHost Strings mg_storage_windows CodecHost mg_codec_windows MediaHost CameraHost mg_camera_windows SensorHost mg_sensors_windows BluetoothHost mg_bluetooth_windows WifiHost mg_wifi_windows SpeechHost mg_speech_windows DevicePortal mg_portal_windows WindowHost mg_window_windows; do
    [ -f "$OUT/storageobj/$obj.obj" ] || { echo "compile failed: $obj.cpp" >&2; exit 1; }
  done
  # The shell's start and its copies (shell/Files.cpp, ShellLog.cpp, Startup.cpp, BundledApks.cpp and Strings.cpp), the
  # Probe's TPM step through the Windows Runtime (shell/TpmHello.cpp: no Windows Hello key without its flag), the
  # package volume Megler installs onto (shell/Placement.cpp), the apps' APKs in the shared folder (shell/SharedApks.cpp),
  # the phone's picker and camera for an app without a user (player/PickerHost.cpp: its filters, its flags, its copies), and
  # an app's permissions as the shell keeps and decides them (player/PermissionRules.cpp, shell/Settings.cpp), the very
  # files the phone's package is built from, in a program of their own with the tests that drive them
  # (core/tests/mg_shell_windows.cpp): mg_tests.exe stands in for the shell's files and log, as its storage, codec and camera
  # tests want, and these want the real ones. Compiled as for an app container, as the storage host is (onecore.lib: an app's
  # VirtualAlloc is VirtualAllocFromApp).
  SHELL_SRC=("$(w "$ROOT/app/Megler/shell/Files.cpp")" "$(w "$ROOT/app/Megler/shell/Strings.cpp")" "$(w "$ROOT/app/Megler/shell/ShellLog.cpp")"
             "$(w "$ROOT/app/Megler/shell/Startup.cpp")" "$(w "$ROOT/app/Megler/shell/BundledApks.cpp")" "$(w "$ROOT/app/Megler/shell/Placement.cpp")"
             "$(w "$ROOT/app/Megler/shell/SharedApks.cpp")" "$(w "$ROOT/app/Megler/shell/Settings.cpp")" "$(w "$ROOT/app/Megler/player/PermissionRules.cpp")"
             "$(w "$ROOT/app/Megler/shell/Graphics.cpp")" "$(w "$ROOT/app/Megler/shell/Relaunch.cpp")"
             "$(w "$ROOT/app/Megler/player/PickerHost.cpp")" "$(w "$ROOT/app/Megler/player/NetworkState.cpp")" "$(w "$ROOT/app/Megler/shell/TpmHello.cpp")"
             "$(w "$ROOT/app/Megler/shell/Text.cpp")" "$(w "$ROOT/app/Megler/shell/HttpRange.cpp")" "$(w "$ROOT/app/Megler/shell/OwnDelta.cpp")"
             "$(w "$ROOT/app/Megler/player/WindowsVolume.cpp")" "$(w "$ROOT/core/tests/mg_shell_windows.cpp")")
  mkdir -p "$OUT/shellobj" "$OUT/shelltext"
  # (Megler's texts, which these files say theirs through: tools/strings-gen.py, docs/I18N.md. It writes the header only
  # when its contents change, so that what includes it is not compiled again for nothing.)
  python -I "$(w "$ROOT/tools/strings-gen.py")" "$(w "$OUT/shelltext/TextData.h")" > /dev/null || exit 1
  INCLUDE="$INCLUDE;$(w "$SDK/Include/$SDKV/winrt");$(w "$SDK/Include/$SDKV/cppwinrt")" \
    cl_group "$OUT/shellobj" "${GFX_FLAGS[@]}" /Zc:__cplusplus /bigobj /DWINAPI_FAMILY=WINAPI_FAMILY_APP /O1 "$MP" "/I$(w "$OUT/shelltext")" -- "${SHELL_SRC[@]}"
  for obj in Files Strings ShellLog Startup BundledApks Placement SharedApks Settings PermissionRules PickerHost Graphics Relaunch NetworkState TpmHello Text HttpRange OwnDelta WindowsVolume mg_shell_windows; do
    [ -f "$OUT/shellobj/$obj.obj" ] || { echo "compile failed: $obj.cpp" >&2; exit 1; }
  done
  echo "compiled $COMPILED files (the others' objects were up to date)"
  # (MEGLER_TESTS_MAP=1: a linker map beside it, mg_tests.map, which tools/dvm-bench.sh profile reads.)
  MAPOPT=()
  [ "${MEGLER_TESTS_MAP:-0}" = 1 ] && MAPOPT=("/MAP:$(w "$OUT/mg_tests.map")")
  # (MEGLER_TESTS_ORDER=<file>: the functions it names first in the program's code, in that order (link /ORDER). The
  # interpreter's speed moves by half when unrelated code before it shifts its loop's alignment; tools/dvm-bench.sh puts
  # `mg_dvm_interpret` first, so that what it measures is the change and not where the loop fell.)
  [ -n "${MEGLER_TESTS_ORDER:-}" ] && MAPOPT+=("/ORDER:@$(w "$MEGLER_TESTS_ORDER")")
  LINK_EXTRA="$([ -n "${MEGLER_TESTS_ORDER:-}" ] && cksum < "$MEGLER_TESTS_ORDER")" link_if "$OUT/mg_tests.exe" ${MAPOPT[@]+"${MAPOPT[@]}"} "$(w "$OUT/obj")\\*.obj" "$(w "$OUT/zobj")\\*.obj" "$(w "$OUT/gfxobj")\\*.obj" \
    "$(w "$OUT/storageobj")\\*.obj" bcrypt.lib synchronization.lib d2d1.lib d3d11.lib dwrite.lib ole32.lib oleaut32.lib ws2_32.lib iphlpapi.lib mfplat.lib mfreadwrite.lib mfuuid.lib || exit 1
  echo "built $OUT/mg_tests.exe"
  # Two DLLs beside mg_tests.exe that do not load, for its test of what mg_dl_open says then (MG_DL_TESTS,
  # test_dl_open_why): mg-dl-t1.dll imports a function of mg-dl-nowhere.dll, which is nowhere, and mg-dl-t2.dll one that
  # kernel32.dll has not got. Each imports that function alone (no C runtime, no entry point), through an import library
  # made from a .def of its own.
  DLT="$OUT/dltest"
  mkdir -p "$DLT"
  if [ ! -f "$OUT/mg-dl-t1.dll" ] || [ ! -f "$OUT/mg-dl-t2.dll" ]; then
    printf 'LIBRARY mg-dl-nowhere.dll\nEXPORTS\n  MeglerNowhere\n' > "$DLT/nowhere.def"
    printf 'LIBRARY KERNEL32.dll\nEXPORTS\n  MeglerNoSuchFunction\n' > "$DLT/k32.def"
    printf '__declspec(dllimport) int MeglerNowhere(void);\n__declspec(dllexport) int mg_dl_t1(void) { return MeglerNowhere(); }\n' > "$DLT/t1.c"
    printf '__declspec(dllimport) int MeglerNoSuchFunction(void);\n__declspec(dllexport) int mg_dl_t2(void) { return MeglerNoSuchFunction(); }\n' > "$DLT/t2.c"
    for t in t1:nowhere t2:k32; do
      src="${t%%:*}" imp="${t##*:}"
      "$VC/bin/Hostx64/x64/lib.exe" /nologo /machine:x64 "/def:$(w "$DLT/$imp.def")" "/out:$(w "$DLT/$imp.lib")" > /dev/null
      "$VC/bin/Hostx64/x64/cl.exe" /nologo /c /GS- "/Fo$(w "$DLT/$src.obj")" "$(w "$DLT/$src.c")" > /dev/null
      "$VC/bin/Hostx64/x64/link.exe" /nologo /DLL /NOENTRY /NODEFAULTLIB "/OUT:$(w "$OUT/mg-dl-$src.dll")" "$(w "$DLT/$src.obj")" \
        "$(w "$DLT/$imp.lib")" > /dev/null
      [ -f "$OUT/mg-dl-$src.dll" ] || { echo "mg-dl-$src.dll was not made" >&2; exit 1; }
    done
  fi
  link_if "$OUT/mg_shell_tests.exe" "$(w "$OUT/shellobj")\*.obj" "$(w "$OUT/zobj")\*.obj" bcrypt.lib ole32.lib oleaut32.lib onecore.lib mmdevapi.lib || exit 1
  echo "built $OUT/mg_shell_tests.exe"
  fi
  if [ "$RUN" = 1 ]; then
    # The runs, as jobs (see `job` above): each its own scratch folder, -j at once in this shell.
    q() { printf '%q ' "$@"; }
    T="$OUT/mg_tests.exe"
    APK="${MEGLER_TEST_APK:-$USERPROFILE/Downloads/Hollow_Knight_22.10.2022_LQ.apk}"
    DVM=(--dvm "$(w "$ROOT/build/guest/armeabi-v7a/dvm")")
    [ -f "$APK" ] && DVM+=(--dvm-apk "$APK")
    job core "" "the tests, the Dalvik runtime on its built-in java.lang"
    step "rm -rf $(q "$OUT/scratch") && $(q "$T" - "$(w "$OUT/scratch")" "${DVM[@]}" ${EXTRA[@]+"${EXTRA[@]}"})"
    if [ "$LIBCORE" = 1 ]; then
      job libcore "" "the tests again, the runtime on Android's libcore"
      note "$AGAIN"
      step "rm -rf $(q "$OUT/scratch-libcore") && $(q "$T" - "$(w "$OUT/scratch-libcore")" "${DVM[@]}" --dvm-android "$(w "$ROOT/build/android9/root")" ${EXTRA[@]+"${EXTRA[@]}"})"
    fi
    # The shell's drawing: its scenes on this machine's graphics processor, as PNG files in build/gfx-pictures (and in
    # memory without one, which its first line says); then, without the files, in memory by Direct2D's software
    # rasterizer, which is what a phone without a device for it draws with; in memory the way it would draw if Direct2D
    # refused the app's memory; and on WARP, Direct3D's software device, a second rasterizer of the graphics processor's
    # kind. And with Android's own fonts in place of the system's, as the phone's package has them, where they have been
    # taken out of the image (tools/android9-unpack.sh fonts). And the Java test apps' own drawing, as
    # `tools/build-tests.sh arm` recorded it under qemu: drawn again by the stand-in, which must give the recorded pictures
    # back pixel for pixel, and then by the shell's drawing, into build/gfx-pictures/app-<app>-N.png -- the app's views as a
    # phone's Direct2D and DirectWrite would draw them, laid out as the stand-in's measures of text had them laid out. (One
    # job: they write into one folder, which it empties first.)
    job gfx "replay" "the shell's drawing, and the Java test apps' recorded drawing drawn again"
    step "rm -rf $(q "$ROOT/build/gfx-pictures")"
    step "$(q "$T" --gfx-windows "$(w "$ROOT/build/gfx-pictures")")"
    for way in memory copy warp; do step "$(q "$T" --gfx-windows - "$way")"; done
    if [ -f "$ROOT/build/android9/root/fonts/Roboto-Regular.ttf" ]; then
      note "(with Android's own fonts)"
      step "MEGLER_GFX_FONTS=$(q "$(w "$ROOT/build/android9/root/fonts")") $(q "$T" --gfx-windows -)"
    fi
    for app in hello demos; do
      if [ -f "$ROOT/build/gfx-records/$app.rec" ]; then
        REC="$(w "$ROOT/build/gfx-records/$app.rec")"
        step "$(q "$T" --gfx-replay "$REC" - "app-$app" standin)"
        step "$(q "$T" --gfx-replay "$REC" "$(w "$ROOT/build/gfx-pictures")" "app-$app")"
        step "$(q "$T" --gfx-replay "$REC" - "app-$app" memory)"
      else
        note "(no record of the Java test app $app's drawing in build/gfx-records: tools/build-tests.sh arm makes one)"
      fi
    done
    # The shell's window (player/WindowHost.cpp) with no panel, on this PC's graphics processor: each way a picture of an
    # app's comes -- drawn by the shell's drawing, in memory, a game's frame in ANGLE's texture -- counted as it comes, the
    # first said in the log with what its Present said and the player told of it at once, which its busy overlay goes by;
    # and a picture whose Present is refused (the flag fail-present).
    job window "" "the shell's window, with no panel"
    step "$(q "$T" --window-windows)"
    # OpenGL ES 1 on ANGLE itself (core/tests/mg_angle_windows.c): Megler's own ANGLE for this PC (python tools/build-angle.py
    # --arch x64, build/angle/x64/dist), loaded and driven by the core's EGL as the package's is, at this PC's own feature level
    # and at 9_3 -- a Lumia 650's, where ANGLE draws OpenGL ES 1 with shaders of OpenGL ES 2's language
    # (angle/0004-gles1-feature-level-9.patch) -- Google Maps' legacy renderer's ways of drawing read back and checked, each
    # picture a BMP in build/tests-win/scratch-angle. Without that ANGLE, or with one built with other patches than angle/ has
    # now (its megler-patches.txt), it is said and left out.
    ANGLE_X64="$ROOT/build/angle/x64/dist"
    if [ ! -f "$ANGLE_X64/libGLESv2.dll" ]; then
      echo "(no ANGLE of Megler's own for this PC in build/angle/x64/dist -- python tools/build-angle.py --arch x64 makes it: OpenGL ES 1 on ANGLE was not run)"
    elif ! python -I - "$(w "$ROOT/angle")" "$(w "$ANGLE_X64/megler-patches.txt")" <<'PY'
import hashlib, os, sys
patches, record = sys.argv[1], sys.argv[2]
want = set()
for name in os.listdir(patches):
    if name.endswith(".patch"):
        with open(os.path.join(patches, name), "rb") as f:
            want.add("%s %s" % (hashlib.sha256(f.read()).hexdigest(), name))
try:
    with open(record, encoding="utf-8") as f:
        have = set(line.strip() for line in f if line.strip())
except OSError:
    have = set()
sys.exit(0 if want == have else 1)
PY
    then
      echo "(build/angle/x64/dist was not built with angle/ as it is now -- python tools/build-angle.py --arch x64 makes it again: OpenGL ES 1 on ANGLE was not run)"
    else
      job angle "" "OpenGL ES 1 on ANGLE, and an app set to Mesa where Mesa cannot be had"
      step "rm -rf $(q "$OUT/scratch-angle")"
      step "$(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle")")"
      step "$(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle")" 9_3)"
      # And with the uniforms' constant buffers mapped (angle/0011-uniforms-mapped-flag.patch, the flag angle-uniforms-mapped),
      # which is for a device without angle/0013's ring (so without it here): the same checks of every picture.
      step "rm -rf $(q "$OUT/scratch-angle-mapped")"
      step "MEGLER_ANGLE_NO_UNIFORM_RING=1 MEGLER_ANGLE_UNIFORMS_MAPPED=1 $(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-mapped")")"
      # The programs' uniforms in one ring of constants (angle/0013-default-uniforms-constant-buffer-ring.patch; a Qualcomm
      # driver's way, asked for here with the flag angle-uniform-ring): with the ring of 4 MB, with a ring of 1 KB begun
      # again every draw or two, and without the ring (the flag angle-no-uniform-ring), with every picture checked.
      step "rm -rf $(q "$OUT/scratch-angle-ring") $(q "$OUT/scratch-angle-ring1k") $(q "$OUT/scratch-angle-noring")"
      step "MEGLER_ANGLE_UNIFORM_RING=1 $(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-ring")")"
      step "MEGLER_ANGLE_UNIFORM_RING=1 MEGLER_ANGLE_UNIFORM_RING_KB=1 $(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-ring1k")")"
      step "MEGLER_ANGLE_NO_UNIFORM_RING=1 $(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-noring")")"
      # ANGLE's translated shaders kept with its programs (cacheCompiledShader, angle/0009-d3d-shader-cache.patch): compiled
      # in one context and loaded in the next, then at a start after, then with every entry of the cache damaged -- a process
      # each, one folder for each level.
      for level in own 9_3; do
        step "rm -rf $(q "$OUT/scratch-angle-cache-$level")"
        for mode in shader-cache shader-cache-again shader-cache-damaged; do
          step "$(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-cache-$level")" $mode $([ $level = 9_3 ] && echo 9_3))"
        done
      done
      # And an app set to Mesa's freedreno (Settings, Graphics) where Mesa cannot be had, a process each: its DLLs not in the
      # package, this PC's graphics processor no Adreno, its DLLs not loaded -- ANGLE instead, why said in one line, and the
      # scenes drawn on it as ever.
      for mesa in mesa-missing mesa mesa-any-gpu; do
        step "rm -rf $(q "$OUT/scratch-angle-$mesa") && $(q "$T" --angle-windows "$(w "$ANGLE_X64")" "$(w "$OUT/scratch-angle-$mesa")" "$mesa")"
      done
    fi
    # The shell's storage host: the storage's tests once more, with Windows.Storage's own objects handing the handles over
    # instead of the stand-in, on folders under a scratch folder of its own. And Windows' pictures of files there: of a PNG,
    # and of a second of video where ffmpeg is here to make one (MG_TEST_CLIP; without it the video's is left out, and said).
    job storage "" "the shell's storage host"
    step "rm -rf $(q "$OUT/scratch-storage")"
    step "if command -v ffmpeg > /dev/null 2>&1 && ffmpeg -loglevel error -y -f lavfi -i color=c=red:size=160x120:rate=10 -t 1 -pix_fmt yuv420p $(q "$(w "$OUT/clip.mp4")") < /dev/null; then export MG_TEST_CLIP=$(q "$(w "$OUT/clip.mp4")"); fi; $(q "$T" --storage-windows "$(w "$OUT/scratch-storage")")"
    # The shell's start and its copies: files copied past the cache and mended, the log's last words written out at once,
    # the start's steps and watch, the plan of the copies of the package's Google APKs and their making after the start.
    job shell "" "the shell's start and its copies (mg_shell_tests.exe)"
    step "rm -rf $(q "$OUT/scratch-shell") && $(q "$OUT/mg_shell_tests.exe" "$(w "$OUT/scratch-shell")")"
    # The compatibility reports (docs/REPORTS.md): their program of their own, against a GitHub of its own, what it sealed
    # checked with Python's cryptography (tools/report-test.sh; MEGLER_REPORTS_INBOX, an inbox checkout, adds the worker's
    # own checks).
    job report "" "the compatibility reports (tools/report-test.sh)"
    step "MEGLER_REPORT_TEST_OUT=$(q "$OUT/report-test") bash $(q "$ROOT/tools/report-test.sh")"
    # The shell's decoders: the core's codec for MediaCodec over Media Foundation's own decoder transforms, fed the data
    # app's streams (H.264 and H.265 with B-pictures, AAC, MP3) and checked against what they hold; and timed on longer
    # streams of 720p and 1080p, made once into build/media-speed where Python and ffmpeg are (they are not kept in the
    # repository). (Timed while other jobs run: the times say what this PC did then; nothing is checked against them.)
    SPEED=()
    if [ -f "$ROOT/build/media-speed/speed-avc-1080p.mgau" ] || python "$(w "$ROOT/tools/media-test-streams.py")" --speed "$(w "$ROOT/build/media-speed")" > /dev/null 2>&1; then
      SPEED=("$(w "$ROOT/build/media-speed")")
    else
      echo "(the streams to time the decoders by could not be made: tools/media-test-streams.py --speed needs Python and ffmpeg)"
    fi
    job codec "" "the shell's decoders over Media Foundation"
    step "rm -rf $(q "$OUT/scratch-codec") && $(q "$T" --codec-windows "$(w "$ROOT/core/tests/app/data/assets")" "$(w "$OUT/scratch-codec")" ${SPEED[@]+"${SPEED[@]}"})"
    # libxaac's decoder on its own, as on ARM.
    job xaac "" "libxaac's decoder on the data app's streams"
    step "$(q "$T" --xaac "$(w "$ROOT/core/tests/app/data/assets")")"
    # Bundles of split APKs, unpacked as the shell unpacks them: the test app's and the real ones in build/bundles.
    job bundles "" "bundles of split APKs unpacked"
    step "rm -rf $(q "$OUT/scratch-bundles") && $(q "$T" --bundles "$(w "$ROOT/build/guest/java")" "$(w "$OUT/scratch-bundles")" "$(w "$ROOT/build/bundles")"); s=\$?; rm -rf $(q "$OUT/scratch-bundles"); exit \$s"
    # The shell's cameras: the PC's first camera through the core's camera code, a few pictures taken; a PC without one says
    # so. Its sensors: what this PC has through the core's, each read a moment. Its Bluetooth: this PC's radio through the
    # core's, and a passive scan of three seconds (nothing connected to or paired with). Its Wi-Fi: one scan and the network
    # it is connected to. Its speech synthesis: this PC's default voice speaking SSML as Megler's engine makes it, its sound
    # and marks checked, and a long utterance stopped; what it said is kept in scratch-speech/speech.wav. A PC without one of
    # them says so.
    for dev in camera sensors bluetooth wifi speech; do
      job "$dev" "devices" "the shell's $dev on this PC's"
      step "rm -rf $(q "$OUT/scratch-$dev") && $(q "$T" "--$dev-windows" "$(w "$OUT/scratch-$dev")")"
    done
    # The Xbox build's Device Portal client, against a portal of the tests' own (tools/device-portal-mock.py) on a port of
    # its choosing on 127.0.0.1: over TLS with a certificate openssl makes here for another name, nothing vouching for it, as
    # the console's own is; the first two questions of the install's state answered 204, as another client's install
    # would be. Without Python it is said and left out.
    if command -v python > /dev/null; then
      PORTAL="$OUT/scratch-portal"
      job portal "" "the Xbox build's Device Portal client against a mock portal"
      step "$(cat <<EOF
rm -rf $(q "$PORTAL") && mkdir -p $(q "$PORTAL")
TLS=()
if command -v openssl > /dev/null &&
   openssl req -x509 -newkey rsa:2048 -nodes -keyout $(q "$(w "$PORTAL/key.pem")") -out $(q "$(w "$PORTAL/cert.pem")") -days 2 -subj /CN=xbox-mock.invalid > /dev/null 2>&1; then
  TLS=(--cert $(q "$(w "$PORTAL/cert.pem")") --key $(q "$(w "$PORTAL/key.pem")"))
else
  echo "(no openssl: the mock Device Portal answers over plain HTTP)"
fi
python -I $(q "$(w "$ROOT/tools/device-portal-mock.py")") --ready $(q "$(w "$PORTAL/ready")") --user portal-test --password mock-pw-1 \
  --received $(q "$(w "$PORTAL/received")") --busy-first 2 --log $(q "$(w "$PORTAL/mock.log")") \${TLS[@]+"\${TLS[@]}"} &
MOCK=\$!
for _ in \$(seq 100); do [ -f $(q "$PORTAL/ready") ] && break; sleep 0.1; done
s=0
if [ -f $(q "$PORTAL/ready") ]; then
  $(q "$T") --portal-windows "\$(tr -d '\r\n' < $(q "$PORTAL/ready"))" portal-test mock-pw-1 $(q "$(w "$PORTAL")" "$(w "$PORTAL/received")" "$(w "$PORTAL/mock.log")") || s=1
else
  echo "the mock Device Portal did not start (tools/device-portal-mock.py)" >&2
  s=1
fi
kill \$MOCK 2> /dev/null || true
wait \$MOCK 2> /dev/null || true
exit \$s
EOF
)"
    else
      echo "(no Python: the Xbox build's Device Portal client was not run against the mock portal)"
    fi
    [ "$LIST" = 1 ] && { list_jobs; exit 0; }
    wants_root && bash "$ROOT/tools/dvm-android-root.sh"
    run_jobs "$ROOT" "$OUT" here
  fi
else
  echo "usage: tools/build-tests.sh arm|linux64|arm64|win" >&2
  exit 2
fi
exit $STATUS
