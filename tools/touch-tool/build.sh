#!/usr/bin/env bash
# Builds Touch Tool (tools/touch-tool), ARM32, into build/touch-tool/TouchTool_arm.appx, signed with Megler's certificate.
#   MEGLER_VC=".../MSVC/14.16.27023" tools/touch-tool/build.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../.." && pwd)"
VC="${MEGLER_VC:?set MEGLER_VC to an MSVC with ARM32 tools}"
SDK="/c/Program Files (x86)/Windows Kits/10"; SDKV=10.0.22621.0; LIBV=10.0.15063.0; WINRT=10.0.19041.0
SDKBIN="$SDK/bin/$SDKV/x64"; CL="$VC/bin/Hostx64/arm/cl.exe"; LINK="$VC/bin/Hostx64/arm/link.exe"
w() { cygpath -w "$1"; }
export INCLUDE="$(w "$VC/include");$(w "$SDK/Include/$SDKV/ucrt");$(w "$SDK/Include/$SDKV/shared");$(w "$SDK/Include/$SDKV/um");$(w "$SDK/Include/$SDKV/winrt");$(w "$SDK/Include/$WINRT/cppwinrt")"
export LIB="$(w "$VC/lib/arm");$(w "$SDK/Lib/$LIBV/ucrt/arm");$(w "$SDK/Lib/$LIBV/um/arm")"
export PATH="$VC/bin/Hostx64/x64:$PATH" VSLANG=1033 MSYS2_ARG_CONV_EXCL="*"
OUT="$ROOT/build/touch-tool"; STAGE="$OUT/stage"
rm -rf "$STAGE"; mkdir -p "$STAGE/Assets"
"$CL" /nologo /c /O2 /MT /utf-8 /EHsc /GR /permissive- /std:c++17 /await /Zm400 /DWINAPI_FAMILY=WINAPI_FAMILY_APP \
  /DUNICODE /D_UNICODE /D_ARM_ /DNDEBUG "$(w "$HERE/main.cpp")" "/Fo$(w "$OUT/main.obj")" > "$OUT/cl.log" || { cat "$OUT/cl.log"; exit 1; }
# (VS 2017's Concurrency Runtime asks for the process affinity, which apps have not: tools/vs2017/mg_vs2017_link.c.)
"$CL" /nologo /c /O2 /MT /DWINAPI_FAMILY=WINAPI_FAMILY_APP /D_ARM_ /TC "$(w "$ROOT/tools/vs2017/mg_vs2017_link.c")" "/Fo$(w "$OUT/vs2017.obj")" > /dev/null
"$LINK" /nologo "$(w "$OUT/main.obj")" "$(w "$OUT/vs2017.obj")" "/OUT:$(w "$STAGE/TouchTool.exe")" /APPCONTAINER /SUBSYSTEM:WINDOWS /MACHINE:ARM \
  /DYNAMICBASE /NXCOMPAT /MANIFEST:NO /OPT:REF WindowsApp.lib OneCoreUAP.lib ws2_32.lib \
  /NODEFAULTLIB:kernel32.lib /NODEFAULTLIB:user32.lib /NODEFAULTLIB:ole32.lib /NODEFAULTLIB:runtimeobject.lib > "$OUT/link.log" || { cat "$OUT/link.log"; exit 1; }
cp "$HERE/AppxManifest.xml" "$STAGE/"
cp "$ROOT/app/Megler/Assets/"*.png "$STAGE/Assets/"
PKG="$OUT/TouchTool_arm.appx"; rm -f "$PKG"
"$SDKBIN/makeappx.exe" pack /d "$(w "$STAGE")" /p "$(w "$PKG")" /o /nv > /dev/null
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(w "$ROOT/tools/sign-appx.ps1")" -Package "$(w "$PKG")" \
  -Certificate "$(w "$ROOT/app/Megler/Megler.pfx")" -Password megler -Subject "CN=Computershik" \
  -CerOut "$(w "$OUT/TouchTool.cer")" -SdkBin "$(w "$SDKBIN")"
echo "PACKAGE: $PKG"
