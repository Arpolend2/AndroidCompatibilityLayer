#!/bin/sh
set -eu
root="$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)"
framework="${1:?Pass the compiled framework directory containing classes and stubs}"
out="${2:?Pass a new test output directory}"
if [ -e "$out" ]; then echo "Test output already exists: $out" >&2; exit 1; fi
mkdir -p "$out/src/android/util" "$out/classes"
printf '%s\n' 'package android.util; public final class Log { public static int i(String tag, String message) { return 0; } public static int w(String tag, String message, Throwable t) { return 0; } }' > "$out/src/android/util/Log.java"
javac -source 8 -target 8 -cp "$framework/classes:$framework/stubs" -d "$out/classes" \
    "$out/src/android/util/Log.java" "$root/core/tests/accessibility-semantics/stubs/androidx/appcompat/widget/Toolbar.java" \
    "$root/core/tests/accessibility-semantics/stubs/androidx/appcompat/widget/ActionMenuView.java" \
    "$root/core/tests/accessibility-semantics/stubs/com/bandcamp/android/root/Switcher.java" \
    "$root/core/tests/accessibility-semantics/stubs/com/bandcamp/android/home/widget/SwitcherButton.java" \
    "$root/core/tests/accessibility-semantics/stubs/com/google/android/material/bottomnavigation/BottomNavigationView.java" \
    "$root/core/tests/accessibility-semantics/ViewAccessibilityTest.java"
java -cp "$out/classes:$framework/classes:$framework/stubs" ViewAccessibilityTest
echo 'View accessibility test passed'
