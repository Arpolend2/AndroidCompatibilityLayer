#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
classes=build/ndef-host-test
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
mkdir -p "$classes"
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$classes" \
    core/framework-overlay/android/nfc/FormatException.java \
    core/framework-overlay/android/nfc/NdefMessage.java \
    core/framework-overlay/android/nfc/NdefRecord.java \
    core/tests/ndef/NdefTest.java
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" NdefTest
