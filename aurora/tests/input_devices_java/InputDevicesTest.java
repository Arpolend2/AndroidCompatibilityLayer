import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/* The shell's device list (megler_input_device lines) as Android's InputDevice list: upstream Megler c74d76c3/071aca6b. */
public final class InputDevicesTest {
    private static int failures;
    private static void check(boolean ok, String what) {
        if (!ok) { failures++; System.out.println("FAIL: " + what); }
    }

    @SuppressWarnings("unchecked")
    public static void main(String[] args) throws Exception {
        java.lang.reflect.Method parse = InputDevice.class.getDeclaredMethod("parse", String.class, java.util.TreeMap.class);
        parse.setAccessible(true);
        String listed = "2\t1\t0\t0\tKvadra Keyboard\n3\t2\t0\t0\tTouchpad\n16\t3\t1118\t736\tXbox Wireless Controller\n"
            + "17\t3\t1356\t2508\tDualShock 4\nbad line\n1\t3\t0\t0\ttouch id is reserved\n";
        java.util.TreeMap<Integer, InputDevice> m = (java.util.TreeMap<Integer, InputDevice>) parse.invoke(null, listed, null);
        check(m.keySet().toString().equals("[-1, 1, 2, 3, 16, 17]"), "ids " + m.keySet());

        InputDevice virt = m.get(-1), touch = m.get(1), kbd = m.get(2), mouse = m.get(3), pad = m.get(16), pad2 = m.get(17);
        check(virt.isVirtual() && !virt.isExternal() && virt.supportsSource(InputDevice.SOURCE_KEYBOARD), "virtual keyboard");
        check(touch.supportsSource(InputDevice.SOURCE_TOUCHSCREEN) && touch.hasKeys(KeyEvent.KEYCODE_BACK)[0], "touch screen");
        check(kbd.isFullKeyboard() && kbd.isExternal() && "Kvadra Keyboard".equals(kbd.getName()), "keyboard");
        check(mouse.supportsSource(InputDevice.SOURCE_MOUSE) && !mouse.supportsSource(InputDevice.SOURCE_KEYBOARD), "mouse");

        check(pad.supportsSource(InputDevice.SOURCE_GAMEPAD) && pad.supportsSource(InputDevice.SOURCE_JOYSTICK), "gamepad sources");
        check(pad.getVendorId() == 1118 && pad.getProductId() == 736, "gamepad ids");
        check(pad.getControllerNumber() == 1 && pad2.getControllerNumber() == 2, "controller numbers");
        check(pad.getKeyboardType() == InputDevice.KEYBOARD_TYPE_NON_ALPHABETIC && !pad.isFullKeyboard(), "gamepad keyboard type");
        boolean[] keys = pad.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_A);
        check(keys[0] && keys[1] && !keys[2], "gamepad keys");
        InputDevice.MotionRange x = pad.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK);
        InputDevice.MotionRange lt = pad.getMotionRange(MotionEvent.AXIS_LTRIGGER, InputDevice.SOURCE_JOYSTICK);
        check(x != null && x.getMin() == -1f && x.getMax() == 1f && x.getFlat() > 0, "stick range");
        check(lt != null && lt.getMin() == 0f && lt.getMax() == 1f, "trigger range");
        check(pad.getMotionRanges().size() == 10, "gamepad ranges " + pad.getMotionRanges().size());
        check(!pad.getVibrator().hasVibrator(), "gamepad rumble is not claimed");
        check(!pad.getDescriptor().equals(pad2.getDescriptor()), "distinct descriptors");

        java.util.TreeMap<Integer, InputDevice> again = (java.util.TreeMap<Integer, InputDevice>) parse.invoke(null,
            "2\t1\t0\t0\tKvadra Keyboard\n17\t3\t1356\t2508\tDualShock 4\n", m);
        check(again.get(2) == kbd, "unchanged device kept");
        check(!again.containsKey(16) && again.get(17).getControllerNumber() == 1, "controllers renumbered after removal");
        check(again.get(17) != pad2 && pad2.getControllerNumber() == 2, "renumbered controller is a changed device");

        if (failures != 0) { System.out.println(failures + " failure(s)"); System.exit(1); }
        System.out.println("InputDevicesTest OK");
    }
}
