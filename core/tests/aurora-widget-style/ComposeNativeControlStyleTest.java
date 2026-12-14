package megler;

import android.view.accessibility.AccessibilityNodeInfo;

public final class ComposeNativeControlStyleTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        ComposeNativeControlStyle.Control toggle = ComposeNativeControlStyle.classify(
                "android.widget.Switch", true, true, true, -1, 0, 0, 0, 52, 32, false);
        check(toggle != null && toggle.kind == Gfx.CONTROL_SWITCH
                && (toggle.flags & (Gfx.CONTROL_ENABLED | Gfx.CONTROL_CHECKED))
                == (Gfx.CONTROL_ENABLED | Gfx.CONTROL_CHECKED), "Compose switch state");

        ComposeNativeControlStyle.Control checkbox = ComposeNativeControlStyle.classify(
                "android.widget.CheckBox", false, true, false, -1, 0, 0, 0, 24, 24, false);
        check(checkbox != null && checkbox.kind == Gfx.CONTROL_CHECKBOX
                && (checkbox.flags & Gfx.CONTROL_ENABLED) == 0
                && (checkbox.flags & Gfx.CONTROL_CHECKED) == 0, "Compose checkbox state");

        ComposeNativeControlStyle.Control radio = ComposeNativeControlStyle.classify(
                "android.widget.RadioButton", true, true, false, -1, 0, 0, 0, 24, 24, false);
        check(radio != null && radio.kind == Gfx.CONTROL_RADIO
                && (radio.flags & Gfx.CONTROL_CHECKED) == 0, "Compose radio state");

        ComposeNativeControlStyle.Control slider = ComposeNativeControlStyle.classify(
                "android.widget.SeekBar", true, false, false,
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, -10f, 30f, 10f, 240, 32, true);
        check(slider != null && slider.kind == Gfx.CONTROL_SLIDER
                && slider.value == 0.5f && (slider.flags & Gfx.CONTROL_RTL) != 0,
                "Compose slider range and direction");

        ComposeNativeControlStyle.Control linear = ComposeNativeControlStyle.classify(
                "android.widget.ProgressBar", true, false, false,
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0f, 100f, 25f, 240, 4, false);
        check(linear != null && linear.kind == Gfx.CONTROL_WIDGET_PROGRESS
                && linear.value == 0.25f, "Compose linear progress");

        ComposeNativeControlStyle.Control circle = ComposeNativeControlStyle.classify(
                "android.widget.ProgressBar", true, false, false,
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0f, 100f, 25f, 48, 48, false);
        check(circle != null && circle.kind == Gfx.CONTROL_WIDGET_PROGRESS_CIRCLE,
                "Compose circular progress");

        ComposeNativeControlStyle.Control indeterminate = ComposeNativeControlStyle.classify(
                "android.widget.ProgressBar", true, false, false,
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INDETERMINATE, 0f, 0f, 0f, 48, 48, false);
        check(indeterminate != null && indeterminate.kind == Gfx.CONTROL_WIDGET_BUSY,
                "Compose circular indeterminate progress");
        ComposeNativeControlStyle.Control indeterminateLinear = ComposeNativeControlStyle.classify(
                "android.widget.ProgressBar", true, false, false, -1, 0, 0, 0, 240, 4, false);
        check(indeterminateLinear != null && indeterminateLinear.kind == Gfx.CONTROL_WIDGET_PROGRESS
                && (indeterminateLinear.flags & Gfx.CONTROL_ACTIVE) != 0,
                "Compose linear indeterminate progress");

        check(ComposeNativeControlStyle.classify("android.widget.Button", true, false,
                false, -1, 0, 0, 0, 120, 48, false) == null, "Compose button remains untouched");
        check(ComposeNativeControlStyle.classify("android.widget.SeekBar", true, false,
                false, -1, 0, 0, 0, 200, 32, false) == null, "range-less slider remains untouched");
        check(ComposeNativeControlStyle.classify("android.widget.ProgressBar", true, false,
                false, AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 2f, 2f, 2f,
                200, 4, false) == null, "invalid progress range remains untouched");
        System.out.println("ComposeNativeControlStyleTest passed");
    }
}
