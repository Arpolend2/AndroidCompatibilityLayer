#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
scratch="$(mktemp -d)"
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$scratch" \
    core/tests/display/host/megler/Native.java \
    core/framework-overlay/megler/Parcels.java \
    core/framework-overlay/android/hardware/display/DisplayManager.java \
    core/framework-overlay/android/view/Display.java \
    core/tests/display/DisplayCategoryTest.java
java -cp "$scratch:$ACL_FRAMEWORK_CLASSPATH" DisplayCategoryTest
