#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
classes=build/surface-control-host-test
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
mkdir -p "$classes"
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$classes" \
    core/framework/src/android/view/Surface.java \
    core/framework/src/android/view/SurfaceControl.java \
    $(find core/tests/surface-control -name '*.java')
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" android.view.SurfaceControlTest
