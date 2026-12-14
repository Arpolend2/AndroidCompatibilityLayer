#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
classes=build/nfc-tag-host-test
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
mkdir -p "$classes"
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$classes" \
    core/tests/nfc-tag/android/util/Log.java \
    core/tests/nfc-tag/android/os/SystemClock.java \
    core/tests/nfc-tag/megler/Nfc.java \
    core/framework-overlay/android/nfc/FormatException.java \
    core/framework-overlay/android/nfc/NdefMessage.java \
    core/framework-overlay/android/nfc/NdefRecord.java \
    core/framework-overlay/android/nfc/Tag.java \
    core/tests/nfc-tag/TagTest.java
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" TagTest
