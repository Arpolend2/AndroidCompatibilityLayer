package megler;

import android.graphics.Canvas;
import android.graphics.Rect;
import android.util.Log;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.HashMap;

/** Records conservative Compose control markers while preserving Compose drawing and input. */
final class ComposeNativeControlStyle {
    private static final String DRAW_SCOPE = "androidx.compose.ui.node.LayoutNodeDrawScope";
    private static final int UNKNOWN_RANGE = -1;
    private static final float GEOMETRY_TOLERANCE_PX = 1f;
    private static boolean installed, markerLogged, fallbackLogged;
    private static Method original;
    private static final HashMap<Class<?>, HashMap<String, Method>> METHODS = new HashMap<>();

    static final class Control {
        final int kind, flags;
        final float value;

        Control(int kind, int flags, float value) {
            this.kind = kind;
            this.flags = flags;
            this.value = value;
        }
    }

    private ComposeNativeControlStyle() {}

    static void install(ClassLoader loader) {
        if (installed) return;
        Class<?> type;
        try {
            type = Class.forName(DRAW_SCOPE, false, loader);
        } catch (ClassNotFoundException | LinkageError absent) {
            Log.w("AuroraStyle", "ACL aurora-style: Compose control hook unavailable: draw scope class missing or unloadable");
            return;
        }
        Method draw = null;
        for (Method candidate : type.getDeclaredMethods()) {
            if (candidate.getName().startsWith("drawDirect-") && candidate.getParameterTypes().length == 5) {
                if (draw != null) {
                    Log.w("AuroraStyle", "ACL aurora-style: Compose control hook unavailable: ambiguous draw method");
                    return;
                }
                draw = candidate;
            }
        }
        if (draw == null) {
            Log.w("AuroraStyle", "ACL aurora-style: Compose control hook unavailable: draw method missing");
            return;
        }
        try {
            Method callback = ComposeNativeControlStyle.class.getDeclaredMethod("callback", Object[].class);
            original = Hooks.hook0(new Object(), draw, callback);
            if (original == null) {
                Log.w("AuroraStyle", "ACL aurora-style: Compose control hook unavailable: hook registration failed");
                return;
            }
            original.setAccessible(true);
            installed = true;
            Log.i("AuroraStyle", "ACL aurora-style: Compose control draw hook ready");
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            if (!Hooks.unhook0(draw))
                Log.e("AuroraStyle", "ACL aurora-style: Compose control hook cleanup failed");
            Log.w("AuroraStyle", "ACL aurora-style: Compose control hook unavailable", failure);
        }
    }

    private static Method method(Object target, String prefix, int count) throws ReflectiveOperationException {
        HashMap<String, Method> cached = METHODS.get(target.getClass());
        if (cached == null) {
            cached = new HashMap<>();
            METHODS.put(target.getClass(), cached);
        }
        String key = prefix + "/" + count;
        Method result = cached.get(key);
        if (result != null) return result;
        for (Method candidate : target.getClass().getMethods()) {
            if ((candidate.getName().equals(prefix) || candidate.getName().startsWith(prefix + "$")
                    || candidate.getName().startsWith(prefix + "-"))
                    && candidate.getParameterTypes().length == count) {
                if (result != null) throw new NoSuchMethodException("ambiguous " + prefix);
                result = candidate;
            }
        }
        if (result == null) throw new NoSuchMethodException(target.getClass().getName() + "." + prefix);
        result.setAccessible(true);
        cached.put(key, result);
        return result;
    }

    private static Object call(Object target, String name, Object... args) throws ReflectiveOperationException {
        return method(target, name, args.length).invoke(target, args);
    }

    private static Object invokeOriginal(Object[] arguments) throws Throwable {
        try {
            return original.invoke(arguments[0], arguments[1], arguments[2], arguments[3],
                    arguments[4], arguments[5]);
        } catch (InvocationTargetException failure) {
            throw failure.getCause();
        }
    }

    private static Object callback(Object[] arguments) throws Throwable {
        boolean recorded = false;
        try {
            recorded = begin(arguments);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            if (!fallbackLogged) {
                fallbackLogged = true;
                Log.w("AuroraStyle", "ACL aurora-style: Compose control Android fallback", failure);
            }
        }
        try {
            return invokeOriginal(arguments);
        } finally {
            if (recorded) end(arguments[1]);
        }
    }

    private static boolean begin(Object[] arguments) throws ReflectiveOperationException {
        Object scope = arguments[0];
        Object canvas = arguments[1];
        long packedSize = ((Number) arguments[2]).longValue();
        Object coordinator = arguments[3];
        int width = (int) (packedSize >> 32);
        int height = (int) packedSize;
        if (width <= 0 || height <= 0) return false;

        Object layoutNode = call(coordinator, "getLayoutNode");
        if (layoutNode == null || call(layoutNode, "getOuterCoordinator$ui_release") != coordinator
                || !Boolean.TRUE.equals(call(layoutNode, "isPlaced"))) return false;
        int semanticsId = ((Number) call(layoutNode, "getSemanticsId")).intValue();
        Object owner = call(layoutNode, "getOwner$ui_release");
        if (!(owner instanceof View)) return false;
        View host = (View) owner;
        AccessibilityNodeProvider provider = host.getAccessibilityNodeProvider();
        if (provider == null) return false;
        AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(semanticsId);
        if (info == null || !info.isVisibleToUser()) return false;
        long source = info.getSourceNodeId();
        if (AccessibilityNodeInfo.getAccessibilityViewId(source) != host.getAccessibilityViewId()
                || AccessibilityNodeInfo.getVirtualDescendantId(source) != semanticsId) return false;
        Rect bounds = new Rect();
        info.getBoundsInScreen(bounds);
        if (bounds.isEmpty() || Math.abs(bounds.width() - width) > GEOMETRY_TOLERANCE_PX
                || Math.abs(bounds.height() - height) > GEOMETRY_TOLERANCE_PX) return false;
        Rect visible = new Rect();
        if (!host.getGlobalVisibleRect(visible) || !visible.contains(bounds)) return false;
        CharSequence text = info.getText(), description = info.getContentDescription();
        if ((text != null && text.length() != 0) || (description != null && description.length() != 0))
            return false;

        AccessibilityNodeInfo.RangeInfo range = info.getRangeInfo();
        Control control = classify(info.getClassName() == null ? "" : info.getClassName().toString(),
                info.isEnabled(), info.isCheckable(), info.isChecked(),
                range == null ? UNKNOWN_RANGE : range.getType(),
                range == null ? 0 : range.getMin(), range == null ? 0 : range.getMax(),
                range == null ? 0 : range.getCurrent(), width, height,
                host.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL);
        if (control == null) return false;
        float density = host.getResources().getDisplayMetrics().density;
        if (density <= 0 || !Float.isFinite(density)) return false;
        float value = control.kind == Gfx.CONTROL_WIDGET_BUSY ? height / density : control.value;
        Object composeCanvas = canvas;
        Canvas androidCanvas = (Canvas) call(composeCanvas, "getInternalCanvas");
        if (androidCanvas == null || !androidCanvas.beginAuroraNativeFallback(
                control.kind, 0, 0, width, height, value, secondary(control.kind), control.flags, 0)) return false;
        if (!markerLogged) {
            markerLogged = true;
            Log.i("AuroraStyle", "ACL aurora-style: Compose control marker recorded");
        }
        return true;
    }

    /** Busy indicators carry their opacity as secondary value; Aurora accepts only a fully visible one. */
    static float secondary(int kind) {
        return kind == Gfx.CONTROL_WIDGET_BUSY ? 1 : 0;
    }

    static boolean hookInstalled() {
        return installed;
    }

    static Control classify(String className, boolean enabled, boolean checkable, boolean checked,
                            int rangeType, float min, float max, float current,
                            int width, int height, boolean rtl) {
        int flags = (enabled ? Gfx.CONTROL_ENABLED : 0) | (rtl ? Gfx.CONTROL_RTL : 0);
        if (checkable) {
            if ("android.widget.Switch".equals(className)) {
                return new Control(Gfx.CONTROL_SWITCH, flags | (checked ? Gfx.CONTROL_CHECKED : 0), 0);
            }
            if ("android.widget.CheckBox".equals(className)) {
                return new Control(Gfx.CONTROL_CHECKBOX, flags | (checked ? Gfx.CONTROL_CHECKED : 0), 0);
            }
            if ("android.widget.RadioButton".equals(className)) {
                return new Control(Gfx.CONTROL_RADIO, flags | (checked ? Gfx.CONTROL_CHECKED : 0), 0);
            }
            return null;
        }
        if (!"android.widget.SeekBar".equals(className) && !"android.widget.ProgressBar".equals(className))
            return null;
        if (rangeType == UNKNOWN_RANGE
                || rangeType == AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INDETERMINATE) {
            if (!"android.widget.ProgressBar".equals(className)) return null;
            if (width > height)
                return new Control(Gfx.CONTROL_WIDGET_PROGRESS, flags | Gfx.CONTROL_ACTIVE, 0);
            return new Control(Gfx.CONTROL_WIDGET_BUSY, flags, height);
        }
        if (!Float.isFinite(min) || !Float.isFinite(max) || !Float.isFinite(current) || max <= min)
            return null;
        float value = Math.max(0, Math.min(1, (current - min) / (max - min)));
        if ("android.widget.SeekBar".equals(className))
            return new Control(Gfx.CONTROL_SLIDER, flags, value);
        if (Math.abs(width - height) <= GEOMETRY_TOLERANCE_PX)
            return new Control(Gfx.CONTROL_WIDGET_PROGRESS_CIRCLE, flags, value);
        return new Control(Gfx.CONTROL_WIDGET_PROGRESS, flags, value);
    }

    private static void end(Object composeCanvas) {
        try {
            Canvas androidCanvas = (Canvas) call(composeCanvas, "getInternalCanvas");
            if (androidCanvas != null) androidCanvas.endAuroraNativeFallback();
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            Log.e("AuroraStyle", "ACL aurora-style: Compose control fallback close failed", failure);
        }
    }
}
