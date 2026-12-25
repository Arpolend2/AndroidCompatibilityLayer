#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
classes=build/intent-filter-parcel-host-test
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
mkdir -p "$classes"
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$classes" \
    core/framework/src/android/content/IntentFilter.java \
    core/framework-overlay/android/content/IntentFilterWire.java \
    core/framework-overlay/android/os/PatternMatcher.java \
    core/tests/intent-filter/IntentFilterParcelTest.java \
    core/tests/intent-filter/IntentFilterIteratorsTest.java
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" IntentFilterParcelTest
java -cp "$classes:$ACL_FRAMEWORK_CLASSPATH" IntentFilterIteratorsTest
