#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
classes=build/bluetooth-discovery-host-test
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
mkdir -p "$classes"
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$classes" \
    core/framework-overlay/android/bluetooth/BluetoothAdapter.java \
    $(find core/tests/bluetooth-discovery -name '*.java')
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" DiscoveryTest
