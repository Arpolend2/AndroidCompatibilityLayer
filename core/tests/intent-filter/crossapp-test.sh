#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
: "${ACL_FRAMEWORK_CLASSPATH:?Set ACL_FRAMEWORK_CLASSPATH to compiled framework classes and stubs}"
: "${ACL_TEST_OUTPUT_DIR:?Set ACL_TEST_OUTPUT_DIR to an isolated test output directory}"
mkdir -p "$ACL_TEST_OUTPUT_DIR"
shared="$(mktemp -d)"
trap 'rm -rf "$shared"' EXIT HUP INT TERM
javac -encoding UTF-8 -cp "$ACL_FRAMEWORK_CLASSPATH" -d "$ACL_TEST_OUTPUT_DIR" \
    core/tests/intent-filter/crossapp-host/megler/Native.java \
    core/tests/intent-filter/crossapp-host/megler/MicroG.java \
    core/tests/intent-filter/crossapp-host/megler/AppRunner.java \
    core/tests/intent-filter/crossapp-host/megler/Resolver.java \
    core/tests/intent-filter/crossapp-host/android/app/Activity.java \
    core/tests/parcel-serializable/host/dalvik/system/VMStack.java \
    core/framework/src/android/os/Bundle.java \
    core/framework/src/android/content/IntentFilter.java \
    core/framework-overlay/android/content/IntentFilterWire.java \
    core/framework-overlay/android/content/Intent.java \
    core/framework/src/android/net/Uri.java \
    core/framework-overlay/android/os/PatternMatcher.java \
    core/framework-overlay/android/os/Parcel.java \
    core/framework-overlay/android/os/ParcelFileDescriptor.java \
    core/framework-overlay/megler/Flat.java \
    core/framework/src/megler/Manifest.java \
    core/framework/src/megler/ActivityIntentMatch.java \
    core/framework/src/megler/IntentMatch.java \
    core/framework/src/megler/ApkSigner.java \
    core/framework-overlay/megler/Parcels.java \
    core/framework-overlay/megler/PhoneApps.java \
    core/framework-overlay/megler/PlaySplits.java \
    core/framework-overlay/megler/HostedApps.java \
    core/framework-overlay/megler/AppResults.java \
    core/tests/intent-filter/CrossAppLaunchIntentTest.java \
    core/tests/intent-filter/CrossAppResultCancellationTest.java \
    core/tests/intent-filter/CrossAppBundleObjectTest.java \
    core/tests/microg-binder-boundary/BinderBundleBridgeTest.java \
    core/tests/intent-filter/HostedAppsTest.java \
    core/tests/intent-filter/HostedActivityTest.java
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" megler.CrossAppLaunchIntentTest "$shared"
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" megler.CrossAppResultCancellationTest
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" megler.CrossAppBundleObjectTest
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" megler.HostedAppsTest
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" megler.HostedActivityTest
java -cp "$ACL_TEST_OUTPUT_DIR:$ACL_FRAMEWORK_CLASSPATH" BinderBundleBridgeTest
