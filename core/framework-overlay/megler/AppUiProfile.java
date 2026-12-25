package megler;

import android.graphics.Canvas;
import android.view.View;

import java.lang.reflect.Method;
import java.util.HashMap;

/**
 * Native replacements for one application's own widgets, which the generic rules cannot recognise: a profile names the
 * app's classes and what Aurora element each one is. A profile is pinned to the package and its versionCode, as obfuscated
 * class names and resource ids change between versions; another version keeps Android's drawing.
 *
 * A replaced view's Android background drawable is not drawn at all: the native control is recorded in its place, and the
 * view keeps its touches, clicks, state and accessibility, so the app's own logic still runs.
 */
public final class AppUiProfile {
    private AppUiProfile() {}

    static final int NONE = 0, CHECKBOX = 1, CHECKBOX_TEXT = 2;
    private static final int UNKNOWN = 0, ACTIVE = 1, INACTIVE = 2;
    private static final int STATE_CHECKED = 16842912; // android.R.attr.state_checked

    private static int sState = UNKNOWN;
    private static String sName;
    private static HashMap<String, Integer> sRules;
    private static int[] sKeepIds = new int[0];
    private static final HashMap<Class<?>, Integer> sKinds = new HashMap<>();
    private static final HashMap<Class<?>, Method> sBoxAlign = new HashMap<>();
    private static boolean sCheckboxLogged, sTextLogged;

    /** For the app's process: the profile for the running package and version, if there is one. */
    private static void resolve() {
        String pkg = null;
        int version = 0;
        try { pkg = Manifest.packageName; version = Manifest.versionCode; }
        catch (LinkageError ignored) {}
        activate(pkg, version);
    }

    /** Package-private for tests: choose the profile for a package and version. */
    static boolean activate(String pkg, int version) {
        sKinds.clear();
        sRules = null;
        sKeepIds = new int[0];
        sName = null;
        sCheckboxLogged = sTextLogged = false;
        if ("ru.fourpda.client".equals(pkg)) {
            if (version == 10943) {
                HashMap<String, Integer> rules = new HashMap<>();
                rules.put("ru.fourpda.client.Widgets$CheckboxView", CHECKBOX);
                rules.put("ru.fourpda.client.Widgets$CheckboxTextView", CHECKBOX_TEXT);
                sRules = rules;
                // its expand/collapse arrow is a CheckboxView too (drawable 0x7f0500ac): not a checkbox, kept Android
                sKeepIds = new int[] { 0x7f0600d8 };
                sName = "ru.fourpda.client 1.9.43";
            } else {
                android.util.Log.i("AuroraStyle", "ACL aurora-style: app profile skipped: " + pkg + " versionCode " + version
                        + " is not the profiled 10943");
            }
        }
        sState = sRules != null ? ACTIVE : INACTIVE;
        if (sRules != null)
            android.util.Log.i("AuroraStyle", "ACL aurora-style: app profile active: " + sName + ", " + sRules.size() + " widget classes");
        return sRules != null;
    }

    /** For tests: forget the chosen profile. */
    static void reset() { sState = UNKNOWN; sKinds.clear(); sRules = null; }

    static int kind(View v) { return kindFor(v.getClass(), v.getId()); }

    static int kindFor(Class<?> type, int id) {
        if (sState == UNKNOWN) resolve();
        if (sState != ACTIVE) return NONE;
        Integer kind = sKinds.get(type);
        if (kind == null) {
            Integer rule = sRules.get(type.getName());
            kind = rule != null ? rule : NONE;
            sKinds.put(type, kind);
        }
        if (kind != NONE) for (int keep : sKeepIds) if (id == keep) return NONE;
        return kind;
    }

    private static boolean checked(View v) {
        for (int state : v.getDrawableState()) if (state == STATE_CHECKED) return true;
        return false;
    }

    /** The checkbox's box at the view's end (box_align 1) or its start (0): CheckboxTextView's getBoxAlign. */
    private static boolean boxAtEnd(View v) {
        Class<?> type = v.getClass();
        Method m = sBoxAlign.get(type);
        if (m == null && !sBoxAlign.containsKey(type)) {
            try { m = type.getMethod("getBoxAlign"); }
            catch (ReflectiveOperationException | RuntimeException ignored) { m = null; }
            sBoxAlign.put(type, m);
        }
        if (m != null) {
            try { return ((Integer) m.invoke(v)) == 1; }
            catch (ReflectiveOperationException | RuntimeException ignored) {}
        }
        return v.getPaddingRight() > v.getPaddingLeft();
    }

    /** Where the native checkbox goes in the view: {left, top, size}, or null when the view has no room for it. */
    static float[] box(int kind, int width, int height, float density, boolean atEnd) {
        if (width <= 0 || height <= 0) return null;
        if (kind == CHECKBOX) {
            float size = Math.min(Math.min(width, height), 32 * density);
            return new float[] { (width - size) / 2f, (height - size) / 2f, size };
        }
        if (kind == CHECKBOX_TEXT) {
            // where the app's box bitmap was: 24 dp, at the start or end, centred vertically
            float size = Math.min(Math.min(width, height), 24 * density);
            return new float[] { atEnd ? width - size : 0, (height - size) / 2f, size };
        }
        return null;
    }

    /**
     * View.drawBackground: true when the view's background was replaced by a native control and must not be drawn; false
     * keeps Android's background (no profile, not a profiled widget, or no native canvas).
     */
    public static boolean drawBackground(View v, Canvas c) {
        if (sState == INACTIVE) return false;
        int kind = kind(v);
        if (kind == NONE || !NativeUi.enabled()) return false;
        float[] box = box(kind, v.getWidth(), v.getHeight(), v.getResources().getDisplayMetrics().density,
                kind == CHECKBOX_TEXT && boxAtEnd(v));
        if (box == null) return false;
        boolean on = checked(v);
        int flags = (v.isEnabled() ? Gfx.CONTROL_ENABLED : 0) | (v.isPressed() ? Gfx.CONTROL_ACTIVE : 0) |
                (on ? Gfx.CONTROL_CHECKED : 0);
        if (!c.drawAuroraNativeControl(Gfx.CONTROL_CHECKBOX, box[0], box[1], box[2], box[2], on ? 1 : 0, 0, flags, 0))
            return false;
        if (kind == CHECKBOX && !sCheckboxLogged) {
            sCheckboxLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: app profile checkbox native drawn: " + v.getClass().getName());
        } else if (kind == CHECKBOX_TEXT && !sTextLogged) {
            sTextLogged = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: app profile checkbox text native drawn: " + v.getClass().getName());
        }
        return true;
    }
}
