#!/usr/bin/env bash
# Builds and runs the compatibility reports' tests on this PC (docs/REPORTS.md): core/tests/mg_report_windows.cpp with the
# shell's own files (app/Megler/shell/Report*.cpp and what they use: the very files Megler.exe is built from) and the core's
# zlib, for x64 with MSVC, compiled as for an app container; then runs it against a GitHub of its own
# (tools/report-inbox-mock.py), and checks what it sealed with Python's cryptography (tools/report-check.py).
#
#   tools/report-test.sh [--log FILE]... [--check-log FILE]...   -> build/report-test (the program, its scratch folder,
#                                                                   what Python checked)
#
# --log: real logs to scrub as well (the prefilters checked against every rule on every line, and the worker's own
# scrubber compared where megler-reports/inbox's worker is found: MEGLER_REPORTS_INBOX, its checkout), and to check as the
# worker checks a log; --check-log: real logs to check alone (quick). tools/build-tests.sh win runs the same program. A
# small build: one compiler at a time (MEGLER_JOBS), no heavy lock needed.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${MEGLER_REPORT_TEST_OUT:-$ROOT/build/report-test}"
LOGS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --log) LOGS+=(--log "$2"); shift 2 ;;
    --check-log) LOGS+=(--check-log "$2"); shift 2 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done
for cl in "/c/Program Files/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe "/c/Program Files (x86)/Microsoft Visual Studio/2022/"*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe; do
  [ -f "$cl" ] && VC="${cl%/bin/Hostx64/x64/cl.exe}"
done
[ -n "${VC:-}" ] || { echo "no MSVC found" >&2; exit 1; }
SDK="/c/Program Files (x86)/Windows Kits/10"
SDKV="${MEGLER_SDK_VERSION:-10.0.22621.0}"
w() { cygpath -w "$1"; }
export INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$SDKV/ucrt");$(w "$SDK/Include/$SDKV/shared");$(w "$SDK/Include/$SDKV/um");$(w "$SDK/Include/$SDKV/winrt");$(w "$SDK/Include/$SDKV/cppwinrt")"
export LIB="$(w "$VC/lib/x64");$(w "$SDK/Lib/$SDKV/ucrt/x64");$(w "$SDK/Lib/$SDKV/um/x64")"
export PATH="$VC/bin/Hostx64/x64:$PATH"
export VSLANG=1033 MSYS2_ARG_CONV_EXCL="*"
CL="$VC/bin/Hostx64/x64/cl.exe"

mkdir -p "$OUT/obj" "$OUT/zobj"
if [ ! -f "$OUT/zobj/deflate.obj" ]; then
  mapfile -t ZSRC < <(find "$ROOT/core/third_party/zlib" -maxdepth 1 -name '*.c' ! -name 'gz*.c' | sort)
  ZW=()
  for s in "${ZSRC[@]}"; do ZW+=("$(w "$s")"); done
  "$CL" /nologo /c /O2 /MT /w "/Fo$(w "$OUT/zobj")\\" "${ZW[@]}" | grep -v -E '^[A-Za-z0-9_]+\.c$' || true
fi
# Megler's texts (tools/strings-gen.py, docs/I18N.md), in a header of this program's own: shell/Text.cpp compiled again
# when a text changed.
mkdir -p "$OUT/text"
python -I "$(w "$ROOT/tools/strings-gen.py")" "$(w "$OUT/text/TextData.h")" > /dev/null || exit 1
[ -f "$OUT/obj/Text.obj" ] && [ "$OUT/text/TextData.h" -nt "$OUT/obj/Text.obj" ] && rm -f "$OUT/obj/Text.obj"
rm -f "$OUT/obj/ReportText.obj" # (shell/ReportText.cpp is gone: Text.cpp has its texts)
REPORT_FILES=(ReportJson ReportCrypto ReportScrub ReportFacts ReportPackage ReportLogCheck ReportQueue ReportKey Text ReportConfig Files Strings ShellLog Settings ZipWriter)
# (A file is compiled again when it, or any of the shell's headers, is newer than its object: the precompiled header alone
# takes a while for each.)
HEADERS_AT="$(find "$ROOT/app/Megler/shell" "$ROOT/app/Megler/pch.h" -name '*.h' -printf '%T@\n' | sort -n | tail -1)"
SRC=()
for f in "${REPORT_FILES[@]}" mg_report_windows; do
  src="$ROOT/app/Megler/shell/$f.cpp"
  [ "$f" = mg_report_windows ] && src="$ROOT/core/tests/mg_report_windows.cpp"
  obj="$OUT/obj/$f.obj"
  if [ -f "$obj" ] && [ "$obj" -nt "$src" ] && [ "$(stat -c %Y "$obj")" -ge "${HEADERS_AT%.*}" ]; then continue; fi
  rm -f "$obj"
  SRC+=("$(w "$src")")
done
if [ ${#SRC[@]} -gt 0 ]; then
  # (MEGLER_JOBS: the compilers at once; one unless told, as a small build of its own.)
  "$CL" /nologo /c /O2 /MT /W3 /EHsc /GR /permissive- /std:c++20 /Zc:__cplusplus /bigobj /utf-8 "/MP${MEGLER_JOBS:-1}" \
    /DWINAPI_FAMILY=WINAPI_FAMILY_APP /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS \
    "/I$(w "$ROOT/app/Megler")" "/I$(w "$ROOT/core/include")" "/I$(w "$OUT/text")" "/Fo$(w "$OUT/obj")\\" "${SRC[@]}" | grep -v -E '^[A-Za-z0-9_.-]+\.cpp$' || true
fi
for f in "${REPORT_FILES[@]}" mg_report_windows; do
  [ -f "$OUT/obj/$f.obj" ] || { echo "compile failed: $f" >&2; exit 1; }
done
"$VC/bin/Hostx64/x64/link.exe" /nologo "/OUT:$(w "$OUT/mg_report_tests.exe")" "$(w "$OUT/obj")\\*.obj" "$(w "$OUT/zobj")\\*.obj" \
  bcrypt.lib ole32.lib oleaut32.lib onecore.lib
echo "built $OUT/mg_report_tests.exe"

STATUS=0
# A build's configuration as tools/build-appx.sh writes it (tools/report-config.py): a made-up token, the TEST key, read
# back through shell/ReportConfig.cpp compiled against that header.
CONFIG="$OUT/config"
rm -rf "$CONFIG"
mkdir -p "$CONFIG/obj"
FAKE_TOKEN="made-up-token-$(date +%s)-for-a-test"
MEGLER_REPORT_TOKEN="$FAKE_TOKEN" MEGLER_REPORT_KEY=test python -I "$(w "$ROOT/tools/report-config.py")" "$(w "$CONFIG/ReportBuild.h")"
if grep -q "$FAKE_TOKEN" "$CONFIG/ReportBuild.h"; then echo "the token is in ReportBuild.h as text" >&2; STATUS=1; fi
"$CL" /nologo /c /O1 /MT /W3 /EHsc /GR /permissive- /std:c++20 /Zc:__cplusplus /bigobj /utf-8 /DWINAPI_FAMILY=WINAPI_FAMILY_APP \
  /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS "/I$(w "$ROOT/app/Megler")" "/I$(w "$CONFIG")" \
  "/Fo$(w "$CONFIG/obj")\\" "$(w "$ROOT/app/Megler/shell/ReportConfig.cpp")" "$(w "$ROOT/core/tests/mg_report_config_windows.cpp")" \
  | grep -v -E '^[A-Za-z0-9_.-]+\.cpp$' || true
"$VC/bin/Hostx64/x64/link.exe" /nologo "/OUT:$(w "$CONFIG/mg_report_config_tests.exe")" "$(w "$CONFIG/obj")\\*.obj" "$(w "$OUT/obj")\\ReportCrypto.obj" \
  "$(w "$OUT/obj")\\Strings.obj" bcrypt.lib ole32.lib oleaut32.lib onecore.lib > /dev/null || STATUS=1
"$CONFIG/mg_report_config_tests.exe" "$FAKE_TOKEN" test 3072 || STATUS=1

# The test key and the sample report: megler-reports/inbox's fixtures, of which app/Megler/reports/fixtures is Megler's copy.
FIXTURES="$ROOT/app/Megler/reports/fixtures"
MOCK="$OUT/mock"
rm -rf "$MOCK"
mkdir -p "$MOCK"
TOKEN="mock-token-$(date +%s)-not-real"
python -I "$(w "$ROOT/tools/report-inbox-mock.py")" --ready "$(w "$MOCK/ready")" --token "$TOKEN" --log "$(w "$MOCK/mock.log")" &
MOCK_PID=$!
for _ in $(seq 1 50); do [ -f "$MOCK/ready" ] && break; sleep 0.1; done
ARGS=(--fixtures "$(w "$FIXTURES")" --out "$(w "$OUT/check")")
if [ -f "$MOCK/ready" ]; then
  ARGS+=(--mock "$(tr -d '\r\n' < "$MOCK/ready")" --token "$TOKEN")
else
  echo "the mock GitHub did not start (tools/report-inbox-mock.py)" >&2
  STATUS=1
fi
for ((i = 0; i < ${#LOGS[@]}; i += 2)); do ARGS+=("${LOGS[i]}" "$(w "${LOGS[i + 1]}")"); done
rm -rf "$OUT/check"
"$OUT/mg_report_tests.exe" "$(w "$OUT/scratch")" "$(w "$ROOT/app/Megler/reports")" "${ARGS[@]}" || STATUS=1
kill "$MOCK_PID" 2> /dev/null || true
wait "$MOCK_PID" 2> /dev/null || true
# (Not -I: the cryptography package may be the user's own, which -I leaves out. It reads nothing but this run's own output.)
CHECK=(python "$(w "$ROOT/tools/report-check.py")" "$(w "$OUT/check")" "$(w "$FIXTURES")")
INBOX="${MEGLER_REPORTS_INBOX:-}"
[ -n "$INBOX" ] && CHECK+=(--worker "$(w "$INBOX")")
"${CHECK[@]}" || STATUS=1
exit $STATUS
