#!/bin/sh
set -eu
root="$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)"
out="${1:?Pass a new test output directory}"
if [ -e "$out" ]; then echo "Test output already exists: $out" >&2; exit 1; fi
mkdir -p "$out/src/android/graphics" "$out/src/android/os" "$out/src/android/util" "$out/src/android/view/accessibility" "$out/src/android/view" "$out/classes"
printf '%s\n' 'package android; public final class R { public static final class id { public static final int accessibilityActionImeEnter = 0x01020054; } }' > "$out/src/android/R.java"
printf '%s\n' 'package android.os; public interface Parcelable { interface Creator {} }' > "$out/src/android/os/Parcelable.java"
printf '%s\n' 'package android.os; public interface IBinder {}' > "$out/src/android/os/IBinder.java"
printf '%s\n' 'package android.os; public class Parcel {}' > "$out/src/android/os/Parcel.java"
printf '%s\n' 'package android.os; public class Bundle extends java.util.HashMap<String,Object> { public Bundle() {} public Bundle(Bundle other) { super(other); } public void putString(String k, String v) { put(k,v); } public String getString(String k) { return (String)get(k); } }' > "$out/src/android/os/Bundle.java"
printf '%s\n' 'package android.graphics; public class Rect { public int left,top,right,bottom; public Rect() {} public Rect(int l,int t,int r,int b) { left=l;top=t;right=r;bottom=b; } public Rect(Rect r) { set(r); } public void set(Rect r) { left=r.left;top=r.top;right=r.right;bottom=r.bottom; } public void setEmpty() { left=top=right=bottom=0; } }' > "$out/src/android/graphics/Rect.java"
printf '%s\n' 'package android.graphics; public class Region {}' > "$out/src/android/graphics/Region.java"
for type in ArraySet LongArray Size; do
    printf 'package android.util; public class %s {}\n' "$type" > "$out/src/android/util/$type.java"
done
printf '%s\n' 'package android.view.accessibility; public class AccessibilityWindowInfo {}' > "$out/src/android/view/accessibility/AccessibilityWindowInfo.java"
printf '%s\n' 'package android.view; import android.view.accessibility.*; public class View { private final int id; public AccessibilityNodeProvider provider; public View(int id) { this.id=id; } public int getAccessibilityViewId() { return id; } public AccessibilityNodeProvider getAccessibilityNodeProvider() { return provider; } public AccessibilityNodeInfo createAccessibilityNodeInfo() { return AccessibilityNodeInfo.obtain(this); } public boolean performAccessibilityAction(int action, android.os.Bundle args) { return false; } }' > "$out/src/android/view/View.java"
find "$out/src" -name '*.java' -print > "$out/sources"
printf '%s\n' "$root/core/framework/src/android/view/accessibility/AccessibilityNodeProvider.java" "$root/core/framework-overlay/android/view/accessibility/AccessibilityNodeInfo.java" "$root/core/tests/accessibility-semantics/NodeInfoTest.java" >> "$out/sources"
javac -source 8 -target 8 -d "$out/classes" @"$out/sources"
java -cp "$out/classes" NodeInfoTest
