#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
: "${ACL_TEST_OUTPUT_DIR:?Set ACL_TEST_OUTPUT_DIR to a test output directory}"
mkdir -p "$ACL_TEST_OUTPUT_DIR"
javac -source 8 -target 8 -encoding UTF-8 -sourcepath "$ACL_TEST_OUTPUT_DIR" \
    -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$ACL_TEST_OUTPUT_DIR" \
    core/framework-overlay/android/view/SurfaceView.java \
    core/tests/surface-video-post/android/view/TestSurfaceGlRecreation.java
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" android.view.TestSurfaceGlRecreation
