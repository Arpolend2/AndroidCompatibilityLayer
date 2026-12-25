package megler.test.data;

import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;

import java.lang.reflect.Method;

/**
 * The steps "motion-event-obtain", "key-event-api" and "input-devices": what an app makes and reads of MotionEvent, KeyEvent,
 * KeyCharacterMap and InputDevice by itself, as Android answers it (issue #94: Google Play Store made its mouse events with
 * MotionEvent's sixteen-argument obtain, a stub that answered null). Each returns what did not hold, "" when all did. The
 * members newer than the SDK this app is compiled against (API 29), and the hidden ones, by reflection.
 */
final class InputEvents {
    private InputEvents() {}

    private static void check(StringBuilder bad, boolean held, String what) {
        if (!held) bad.append(bad.length() > 0 ? "; " : "").append(what);
    }

    private static MotionEvent.PointerProperties props(int id, int tool) {
        MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        p.id = id;
        p.toolType = tool;
        return p;
    }

    private static MotionEvent.PointerCoords coords(float x, float y, float pressure) {
        MotionEvent.PointerCoords c = new MotionEvent.PointerCoords();
        c.x = x;
        c.y = y;
        c.pressure = pressure;
        return c;
    }

    static String motion() throws Exception {
        StringBuilder bad = new StringBuilder();
        MotionEvent.PointerProperties[] pp = { props(0, MotionEvent.TOOL_TYPE_MOUSE), props(3, MotionEvent.TOOL_TYPE_FINGER) };
        MotionEvent.PointerCoords[] pc = { coords(10, 20, 0.5f), coords(30, 40, 1f) };
        pc[0].setAxisValue(MotionEvent.AXIS_VSCROLL, 1f);
        pc[1].setAxisValue(MotionEvent.AXIS_HAT_X, -1f);
        // Android 14's sixteen arguments, as Play Store calls it: display 0, flags 0, classification DEEP_PRESS (2).
        Method sixteen = MotionEvent.class.getMethod("obtain", long.class, long.class, int.class, int.class, MotionEvent.PointerProperties[].class,
                MotionEvent.PointerCoords[].class, int.class, int.class, float.class, float.class, int.class, int.class, int.class, int.class, int.class, int.class);
        MotionEvent e = (MotionEvent) sixteen.invoke(null, 100L, 120L, MotionEvent.ACTION_HOVER_MOVE, 2, pp, pc, 0, MotionEvent.BUTTON_SECONDARY, 1f, 1f, 7, 0,
                InputDevice.SOURCE_MOUSE, 0, 0, 2);
        check(bad, e != null, "obtain(16 arguments) gave null");
        if (e == null) return bad.toString();
        check(bad, e.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE && e.getPointerCount() == 2 && e.getPointerId(1) == 3, "16: action or pointers " + e);
        check(bad, e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE && e.getToolType(1) == MotionEvent.TOOL_TYPE_FINGER, "16: tool types");
        check(bad, e.getAxisValue(MotionEvent.AXIS_VSCROLL, 0) == 1f && e.getAxisValue(MotionEvent.AXIS_HAT_X, 1) == -1f, "16: axes");
        check(bad, e.getPressure(0) == 0.5f && e.getX(1) == 30f && e.getY(1) == 40f, "16: pressure or place");
        check(bad, e.getDeviceId() == 7 && e.getSource() == InputDevice.SOURCE_MOUSE && e.getButtonState() == MotionEvent.BUTTON_SECONDARY, "16: device, source, buttons");
        check(bad, e.getClassification() == 2 && e.getDownTime() == 100L && e.getEventTime() == 120L, "16: classification or times");
        MotionEvent copy = MotionEvent.obtain(e);
        check(bad, copy.getAxisValue(MotionEvent.AXIS_HAT_X, 1) == -1f && copy.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE && copy.getDeviceId() == 7, "copy: axes, tools, device");
        MotionEvent.PointerCoords out = new MotionEvent.PointerCoords();
        e.getPointerCoords(1, out);
        check(bad, out.x == 30f && out.getAxisValue(MotionEvent.AXIS_HAT_X) == -1f, "getPointerCoords");
        // The hidden fifteen (no classification), the fourteen of API 14 and the deprecated one by pointer ids.
        Method fifteen = MotionEvent.class.getMethod("obtain", long.class, long.class, int.class, int.class, MotionEvent.PointerProperties[].class,
                MotionEvent.PointerCoords[].class, int.class, int.class, float.class, float.class, int.class, int.class, int.class, int.class, int.class);
        MotionEvent f = (MotionEvent) fifteen.invoke(null, 1L, 2L, MotionEvent.ACTION_DOWN, 1, pp, pc, 0, 0, 1f, 1f, 0, 0, InputDevice.SOURCE_TOUCHSCREEN, 0, 0);
        check(bad, f != null && f.getPointerCount() == 1, "obtain(15 arguments)");
        MotionEvent g = MotionEvent.obtain(1L, 2L, MotionEvent.ACTION_DOWN, 1, new int[] { 5 }, pc, 0, 1f, 1f, 0, 0, InputDevice.SOURCE_TOUCHSCREEN, 0);
        check(bad, g != null && g.getPointerId(0) == 5 && g.getToolType(0) == MotionEvent.TOOL_TYPE_FINGER, "obtain(pointer ids)");
        // One made at a place: of no known source or tool, as on Android.
        MotionEvent h = MotionEvent.obtain(1L, 2L, MotionEvent.ACTION_DOWN, 5f, 6f, 0);
        check(bad, h.getSource() == InputDevice.SOURCE_UNKNOWN && h.getToolType(0) == MotionEvent.TOOL_TYPE_UNKNOWN && h.getPressure() == 1f, "obtain(x, y): source "
              + h.getSource() + " tool " + h.getToolType(0));
        try {
            MotionEvent.obtain(1L, 2L, MotionEvent.ACTION_DOWN, 0, new MotionEvent.PointerProperties[0], new MotionEvent.PointerCoords[0], 0, 0, 1f, 1f, 0, 0, 0, 0);
            check(bad, false, "no pointers taken");
        } catch (IllegalArgumentException expected) {
        }
        try {
            out.setAxisValue(64, 1f);
            check(bad, false, "axis 64 taken");
        } catch (IllegalArgumentException expected) {
        }
        check(bad, new MotionEvent.PointerProperties().id == MotionEvent.INVALID_POINTER_ID, "PointerProperties' id");
        check(bad, "AXIS_HAT_X".equals(MotionEvent.axisToString(MotionEvent.AXIS_HAT_X)) && MotionEvent.axisFromString("AXIS_GAS") == MotionEvent.AXIS_GAS,
              "axis names");
        check(bad, "ACTION_HOVER_MOVE".equals(MotionEvent.actionToString(MotionEvent.ACTION_HOVER_MOVE)), "action names");
        Method buttons = MotionEvent.class.getMethod("buttonStateToString", int.class);
        check(bad, "BUTTON_PRIMARY|BUTTON_SECONDARY".equals(buttons.invoke(null, 3)), "button names: " + buttons.invoke(null, 3));
        return bad.toString();
    }

    static String keys() throws Exception {
        StringBuilder bad = new StringBuilder();
        KeyEvent ctrl = new KeyEvent(1L, 2L, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_C, 0, KeyEvent.META_CTRL_ON | KeyEvent.META_CTRL_LEFT_ON);
        check(bad, ctrl.hasModifiers(KeyEvent.META_CTRL_ON) && !ctrl.hasNoModifiers() && ctrl.isCtrlPressed(), "Ctrl held: hasModifiers(META_CTRL_ON)");
        check(bad, ctrl.hasModifiers(KeyEvent.META_CTRL_LEFT_ON) && !ctrl.hasModifiers(KeyEvent.META_CTRL_RIGHT_ON), "Ctrl held: its side");
        check(bad, ctrl.getDeviceId() == KeyCharacterMap.VIRTUAL_KEYBOARD, "a key of no device: " + ctrl.getDeviceId());
        check(bad, KeyEvent.normalizeMetaState(KeyEvent.META_SHIFT_LEFT_ON) == (KeyEvent.META_SHIFT_LEFT_ON | KeyEvent.META_SHIFT_ON), "normalizeMetaState");
        KeyEvent one = new KeyEvent(1L, 2L, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_1, 0, KeyEvent.META_SHIFT_ON);
        check(bad, one.getUnicodeChar() == '!' && one.getUnicodeChar(0) == '1' && one.getNumber() == '1', "Shift+1: " + one.getUnicodeChar());
        KeyEvent a = new KeyEvent(1L, 2L, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_A, 0, KeyEvent.META_CAPS_LOCK_ON);
        check(bad, a.getUnicodeChar() == 'A' && a.getDisplayLabel() == 'A' && a.isCapsLockOn(), "Caps Lock A");
        check(bad, new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_SLASH).getUnicodeChar(KeyEvent.META_SHIFT_ON) == '?', "Shift+/");
        check(bad, "KEYCODE_BUTTON_A".equals(KeyEvent.keyCodeToString(KeyEvent.KEYCODE_BUTTON_A)) && KeyEvent.keyCodeFromString("BUTTON_A") == KeyEvent.KEYCODE_BUTTON_A,
              "key names: " + KeyEvent.keyCodeToString(KeyEvent.KEYCODE_BUTTON_A));
        Object metaNames = KeyEvent.class.getMethod("metaStateToString", int.class).invoke(null, KeyEvent.META_SHIFT_ON | KeyEvent.META_CTRL_ON);
        check(bad, "META_SHIFT_ON|META_CTRL_ON".equals(metaNames), "meta names: " + metaNames);
        check(bad, KeyEvent.isGamepadButton(KeyEvent.KEYCODE_BUTTON_1) && KeyEvent.isModifierKey(KeyEvent.KEYCODE_META_LEFT), "isGamepadButton, isModifierKey");
        Method obtain = KeyEvent.class.getMethod("obtain", long.class, long.class, int.class, int.class, int.class, int.class, int.class, int.class, int.class,
                int.class, String.class);
        KeyEvent made = (KeyEvent) obtain.invoke(null, 5L, 6L, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BUTTON_B, 0, 0, 16, 0, 0, InputDevice.SOURCE_GAMEPAD, null);
        check(bad, made != null && made.getDeviceId() == 16 && made.getSource() == InputDevice.SOURCE_GAMEPAD, "KeyEvent.obtain");
        KeyEvent copy = (KeyEvent) KeyEvent.class.getMethod("copy").invoke(made);
        check(bad, copy != made && copy != null && copy.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B && copy.getDeviceId() == 16, "copy() is not the event itself");
        KeyEvent[] typed = KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD).getEvents("Hi".toCharArray());
        check(bad, typed != null && typed.length == 6 && typed[0].getKeyCode() == KeyEvent.KEYCODE_SHIFT_LEFT && typed[1].getKeyCode() == KeyEvent.KEYCODE_H
              && typed[1].isShiftPressed() && typed[4].getKeyCode() == KeyEvent.KEYCODE_I, "getEvents(\"Hi\")");
        KeyEvent kp = new KeyEvent(1L, 2L, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_NUMPAD_5, 0, 0);
        check(bad, kp.getUnicodeChar() == 0 && kp.getUnicodeChar(KeyEvent.META_NUM_LOCK_ON) == '5', "the number pad needs Num Lock");
        return bad.toString();
    }

    static String devices() {
        StringBuilder bad = new StringBuilder();
        java.util.List<Integer> ids = new java.util.ArrayList<>();
        for (int id : InputDevice.getDeviceIds()) ids.add(id);
        check(bad, ids.contains(KeyCharacterMap.VIRTUAL_KEYBOARD) && ids.contains(1), "the virtual keyboard and the touch screen: " + ids);
        InputDevice v = InputDevice.getDevice(KeyCharacterMap.VIRTUAL_KEYBOARD);
        check(bad, v != null && v.isVirtual() && v.supportsSource(InputDevice.SOURCE_KEYBOARD) && v.getKeyboardType() == InputDevice.KEYBOARD_TYPE_ALPHABETIC,
              "the virtual keyboard");
        InputDevice t = InputDevice.getDevice(1);
        check(bad, t != null && t.supportsSource(InputDevice.SOURCE_TOUCHSCREEN) && t.getMotionRange(MotionEvent.AXIS_X) != null, "the touch screen");
        check(bad, InputDevice.getDevice(0) == null, "a device 0");
        return bad.toString();
    }
}
