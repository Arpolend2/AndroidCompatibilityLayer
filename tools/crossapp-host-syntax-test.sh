#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
echo '#define ACL_MANAGER_BUILD_VERSION "host-check"' > "$scratch/version.h"
g++ -std=c++17 -fPIC -fsyntax-only -include "$scratch/version.h" \
    $(pkg-config --cflags Qt5Core Qt5Quick Qt5Multimedia auroraapp runtime-manager-qt5) \
    -Iaurora -Icore/include aurora/main.cpp aurora/standalone_start.cpp \
    aurora/standalone_apk_export.cpp aurora/external_apk_receiver.cpp aurora/preview.cpp \
    aurora/library_app_index.cpp
gcc -fsyntax-only -Icore/include -Icore/src core/src/drivers/mg_java.c core/src/mg_api.c \
    core/src/bionic/mg_libc_io.c core/src/apk/mg_apk.c
