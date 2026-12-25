#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
: "${ACL_TEST_OUTPUT_DIR:?Set ACL_TEST_OUTPUT_DIR to an isolated test output directory}"
mkdir -p "$ACL_TEST_OUTPUT_DIR/framework" "$ACL_TEST_OUTPUT_DIR/fixture" "$ACL_TEST_OUTPUT_DIR/empty"
javac -encoding UTF-8 -sourcepath "$ACL_TEST_OUTPUT_DIR/empty" -cp "$ACL_FRAMEWORK_CLASSPATH" \
    -d "$ACL_TEST_OUTPUT_DIR/framework" core/framework-overlay/android/content/pm/PackageManager.java
javac -encoding UTF-8 -sourcepath "$ACL_TEST_OUTPUT_DIR/empty" \
    -cp "$ACL_TEST_OUTPUT_DIR/framework:$ACL_FRAMEWORK_CLASSPATH" -d "$ACL_TEST_OUTPUT_DIR/fixture" \
    core/tests/google-services/host/megler/Native.java \
    core/tests/google-services/host/megler/MicroG.java \
    core/tests/google-services/GoogleServicesVisibilityTest.java
java -cp "$ACL_TEST_OUTPUT_DIR/fixture:$ACL_TEST_OUTPUT_DIR/framework:$ACL_FRAMEWORK_CLASSPATH" \
    megler.GoogleServicesVisibilityTest
