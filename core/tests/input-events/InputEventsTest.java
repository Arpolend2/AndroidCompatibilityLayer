import android.hardware.input.InputManager;
import android.os.BadParcelableException;
import android.os.Parcel;
import android.view.InputDevice;
import android.view.InputEvent;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.MotionEvent.PointerCoords;
import android.view.MotionEvent.PointerProperties;

public final class InputEventsTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void rejected(Runnable callback, String message) {
        try {
            callback.run();
        } catch (IllegalArgumentException expected) {
            return;
        }
        throw new AssertionError(message);
    }

    private static void keys() {
        KeyEvent original = KeyEvent.obtain(10, 20, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_A, 2,
                KeyEvent.META_SHIFT_LEFT_ON | KeyEvent.META_NUM_LOCK_ON, 47, 81, KeyEvent.FLAG_LONG_PRESS,
                InputDevice.SOURCE_GAMEPAD, 3, "input");
        KeyEvent clone = original.copy();
        clone.setTainted(true);
        clone.setDisplayId(4);
        clone.setSource(InputDevice.SOURCE_KEYBOARD);
        clone.setTime(11, 21);
        require(original != clone && !original.isTainted() && original.getDisplayId() == 3 &&
                original.getSource() == InputDevice.SOURCE_GAMEPAD && original.getEventTime() == 20,
                "key copy shares mutable state");
        KeyEvent modified = KeyEvent.changeTimeRepeat(KeyEvent.changeAction(original, KeyEvent.ACTION_UP), 30, 0,
                KeyEvent.FLAG_CANCELED);
        require(modified.getDeviceId() == 47 && modified.getScanCode() == 81 && modified.getDisplayId() == 3 &&
                modified.getId() == original.getId() && "input".equals(modified.getCharacters()) &&
                modified.getEventTime() == 30 && modified.getRepeatCount() == 0 &&
                modified.getAction() == KeyEvent.ACTION_UP && modified.isCanceled(), "transformed key lost metadata");
        require(original.hasModifiers(KeyEvent.META_SHIFT_ON) && original.hasModifiers(KeyEvent.META_SHIFT_LEFT_ON) &&
                !original.hasModifiers(KeyEvent.META_SHIFT_RIGHT_ON) && original.getUnicodeChar() == 'A',
                "directional modifier or lock handling");
        rejected(() -> original.hasModifiers(KeyEvent.META_SHIFT_ON | KeyEvent.META_SHIFT_LEFT_ON), "ambiguous modifier accepted");
        require("KEYCODE_BUTTON_A".equals(KeyEvent.keyCodeToString(KeyEvent.KEYCODE_BUTTON_A)) &&
                KeyEvent.keyCodeFromString("BUTTON_A") == KeyEvent.KEYCODE_BUTTON_A &&
                "8000".equals(KeyEvent.keyCodeToString(8000)), "key name conversion");
        KeyEvent generated = new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK);
        require(generated.getDeviceId() == KeyCharacterMap.VIRTUAL_KEYBOARD && generated.getDevice() != null &&
                generated.getDevice().isVirtual() && generated.getDevice().supportsSource(InputDevice.SOURCE_KEYBOARD) &&
                original.getDevice() == null, "key events do not identify their devices");
        InputManager devices = new InputManager();
        int[] codes = { KeyEvent.KEYCODE_A, KeyEvent.KEYCODE_BUTTON_X };
        boolean[] available = devices.deviceHasKeys(codes);
        require(available[0] && !available[1] && !devices.deviceHasKeys(1, codes)[0] &&
                devices.getInputDeviceByDescriptor(generated.getDevice().getDescriptor()).getId() == generated.getDeviceId(),
                "virtual key device is not queryable independently of touch");
        require(java.util.Arrays.equals(available, devices.deviceHasKeys(-1, codes)) &&
                !devices.deviceHasKeys(Integer.MAX_VALUE, codes)[0] &&
                devices.deviceHasKeys(-1, new int[0]).length == 0,
                "aggregate key query mishandles the virtual keyboard or an unknown device");
        KeyCharacterMap map = generated.getKeyCharacterMap();
        KeyEvent[] events = map.getEvents("a!?+*# ".toCharArray());
        StringBuilder text = new StringBuilder();
        int shiftDown = 0, shiftUp = 0;
        for (KeyEvent event : events) {
            if (event.getKeyCode() == KeyEvent.KEYCODE_SHIFT_LEFT) {
                if (event.isDown()) shiftDown++; else shiftUp++;
            } else if (event.isDown()) text.append((char) event.getUnicodeChar());
            require(event.getDeviceId() == KeyCharacterMap.VIRTUAL_KEYBOARD, "keyboard event device changed");
        }
        require("a!?+*# ".contentEquals(text) && shiftDown > 0 && shiftDown == shiftUp &&
                map.getEvents(new char[] { '\u0416' }) == null, "virtual keyboard produced incorrect text");
        require(map.get(KeyEvent.KEYCODE_NUMPAD_3, 0) == 0 &&
                map.get(KeyEvent.KEYCODE_NUMPAD_3, KeyEvent.META_NUM_LOCK_ON) == '3', "Num Lock mapping");
    }

    private static void pointerEvents() {
        PointerProperties[] props = PointerProperties.createArray(2);
        PointerCoords[] coords = PointerCoords.createArray(2);
        props[0].id = 2; props[0].toolType = MotionEvent.TOOL_TYPE_MOUSE;
        props[1].id = 5; props[1].toolType = MotionEvent.TOOL_TYPE_STYLUS;
        coords[0].x = 10; coords[0].y = 20;
        coords[1].x = 30; coords[1].y = 40; coords[1].pressure = 0.25f; coords[1].orientation = 0.5f;
        coords[1].setAxisValue(63, 8);
        int buttons = MotionEvent.BUTTON_PRIMARY | MotionEvent.BUTTON_SECONDARY;
        MotionEvent pointer = MotionEvent.obtain(1, 2, MotionEvent.ACTION_HOVER_MOVE, 2, props, coords,
                KeyEvent.META_SHIFT_ON, buttons, 0.5f, 0.25f, 31, MotionEvent.EDGE_LEFT,
                InputDevice.SOURCE_STYLUS, 4, MotionEvent.FLAG_IS_GENERATED_GESTURE, MotionEvent.CLASSIFICATION_DEEP_PRESS);
        pointer.setActionButton(MotionEvent.BUTTON_SECONDARY);
        props[1].toolType = MotionEvent.TOOL_TYPE_UNKNOWN;
        coords[1].setAxisValue(63, 9);
        coords[1].pressure = 0.75f;
        require(pointer.isHoverEvent() && pointer.getDeviceId() == 31 && pointer.getDisplayId() == 4 &&
                pointer.getClassification() == MotionEvent.CLASSIFICATION_DEEP_PRESS &&
                pointer.getEdgeFlags() == MotionEvent.EDGE_LEFT && pointer.getXPrecision() == 0.5f &&
                pointer.getYPrecision() == 0.25f && pointer.getActionButton() == MotionEvent.BUTTON_SECONDARY &&
                pointer.isButtonPressed(buttons) && !pointer.isButtonPressed(buttons | MotionEvent.BUTTON_FORWARD),
                "Android 14 factory lost event metadata");
        require(pointer.getAxisValue(63, 1) == 8f && pointer.getToolType(1) == MotionEvent.TOOL_TYPE_STYLUS &&
                pointer.getPressure(1) == 0.25f, "factory didn't snapshot the pointers");
        coords[1].x = 50;
        pointer.addBatch(3, coords, KeyEvent.META_CTRL_ON);
        MotionEvent single = pointer.split(1 << 5);
        PointerCoords out = new PointerCoords();
        single.getHistoricalPointerCoords(0, 0, out);
        require(single.getPointerId(0) == 5 && single.getX() == 50 && single.getHistorySize() == 1 && out.x == 30 &&
                out.getAxisValue(63) == 8 && out.pressure == 0.25f && out.orientation == 0.5f &&
                single.getAxisValue(63) == 9 && single.getPressure() == 0.75f &&
                single.getMetaState() == (KeyEvent.META_SHIFT_ON | KeyEvent.META_CTRL_ON),
                "batch or split lost a pointer's current or historical axes");
        out.setAxisValue(63, 99);
        require(single.copy().getHistoricalAxisValue(63, 0) == 8 &&
                MotionEvent.obtainNoHistory(single).getHistorySize() == 0, "pointer copies did not isolate history");
        MotionEvent join = MotionEvent.obtainNoHistory(single);
        require(join.addBatch(single) && join.getHistoricalAxisValue(63, 0) == 9 &&
                join.getHistoricalAxisValue(63, 1) == 8 && !join.addBatch(join), "merging event samples lost axes");
        MotionEvent plain = MotionEvent.obtain(1, 2, MotionEvent.ACTION_DOWN, 3f, 4f, 0.5f, 2f, 0, 1f, 1f, 7, 0);
        require(plain.getSize() == 2f && plain.getPressure() == 0.5f &&
                plain.getToolType(0) == MotionEvent.TOOL_TYPE_UNKNOWN, "single-pointer overload ignored its axes");
        rejected(() -> coords[0].setAxisValue(64, 1), "axis 64 accepted");
        rejected(() -> pointer.addBatch(4, new PointerCoords[] { coords[0] }, 0), "invalid batch accepted");
    }

    private static void driverTouch() {
        MotionEvent touch = MotionEvent.meglerObtain(1, 2, MotionEvent.ACTION_MOVE, 1,
                new int[] { 0 }, new float[] { 10 }, new float[] { 13 });
        MotionEvent split = touch.split(1);
        split.offsetLocation(3, 0);
        split.meglerAddSample(3, new float[] { 20 }, new float[] { 13 });
        require(touch.getRawX() == 10 && split.getRawX() == 20 && split.getX() == 23 &&
                split.getHistoricalX(0) == 13 && split.getHistoricalPressure(0) == 1 &&
                split.getSource() == InputDevice.SOURCE_TOUCHSCREEN && split.getToolType(0) == MotionEvent.TOOL_TYPE_FINGER &&
                split.isTouchEvent(),
                "raw-coordinate copy-on-write or touch defaults changed");
        MotionEvent clamped = split.clampNoHistory(0, 0, 20, 20);
        require(!split.isWithinBoundsNoHistory(0, 0, 20, 20) && clamped.isWithinBoundsNoHistory(0, 0, 20, 20) &&
                clamped.getRawX() == 17 && clamped.getHistorySize() == 0 && split.getRawX() == 20,
                "clamping mutated original coordinates or retained history");
        MotionEvent scroll = MotionEvent.meglerScroll(7, 9, -2f, 3f);
        require(scroll.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE &&
                scroll.getAxisValue(MotionEvent.AXIS_VSCROLL) == -2f &&
                scroll.getAxisValue(MotionEvent.AXIS_HSCROLL) == 3f, "scroll axes or tool were discarded");
        MotionEvent mouse = MotionEvent.meglerMouseButtons(4, 5, MotionEvent.ACTION_BUTTON_PRESS, 13, 27,
                MotionEvent.BUTTON_SECONDARY, MotionEvent.BUTTON_SECONDARY, KeyEvent.META_SHIFT_ON);
        require(mouse.getDownTime() == 4 && mouse.getEventTime() == 5 && mouse.getActionMasked() == MotionEvent.ACTION_BUTTON_PRESS &&
                mouse.getSource() == InputDevice.SOURCE_MOUSE && mouse.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE &&
                mouse.getButtonState() == MotionEvent.BUTTON_SECONDARY &&
                mouse.getActionButton() == MotionEvent.BUTTON_SECONDARY && mouse.getMetaState() == KeyEvent.META_SHIFT_ON &&
                mouse.getX() == 13 && mouse.getY() == 27, "mouse button factory lost Android event metadata");
    }

    private static void eventParcels() {
        KeyEvent key = KeyEvent.obtain(10, 20, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_A, 2, KeyEvent.META_SHIFT_ON,
                47, 81, KeyEvent.FLAG_LONG_PRESS, InputDevice.SOURCE_KEYBOARD, 3, "input");
        key.setTainted(true);
        MotionEvent motion = MotionEvent.meglerObtain(1, 2, MotionEvent.ACTION_MOVE, 1,
                new int[] { 4 }, new float[] { 10 }, new float[] { 13 });
        motion.offsetLocation(3, -1);
        motion.meglerAddSample(3, new float[] { 20 }, new float[] { 16 });
        motion.setDisplayId(5);
        motion.setTainted(true);

        Parcel p = Parcel.obtain();
        try {
            key.writeToParcel(p, 0);
            int motionPosition = p.dataPosition();
            motion.writeToParcel(p, 0);
            p.writeInt(71);
            motion.offsetLocation(9, 9);
            motion.setTainted(false);
            key.setTime(30, 40);
            key.setFlags(0);

            p.setDataPosition(0);
            KeyEvent savedKey = KeyEvent.CREATOR.createFromParcel(p);
            require(savedKey.getEventTime() == 20 && savedKey.isLongPress() && savedKey.isTainted() &&
                    savedKey.getRepeatCount() == 2 && savedKey.getDeviceId() == 47 && savedKey.getScanCode() == 81 &&
                    savedKey.getDisplayId() == 3 && "input".equals(savedKey.getCharacters()),
                    "KeyEvent creator aliased the writer or lost key metadata");
            MotionEvent savedMotion = (MotionEvent) InputEvent.CREATOR.createFromParcel(p);
            require(savedMotion.getDisplayId() == 5 && savedMotion.isTainted() && savedMotion.getPointerId(0) == 4 &&
                    savedMotion.getHistoricalX(0) == 13 && savedMotion.getHistorySize() == 1 &&
                    savedMotion.getX() == 23 && savedMotion.getRawX() == 20 && p.readInt() == 71,
                    "MotionEvent creator lost history, coordinates or the next value");

            savedMotion.setTainted(false);
            savedMotion.setLocation(0, 0);
            p.setDataPosition(motionPosition);
            MotionEvent reread = MotionEvent.CREATOR.createFromParcel(p);
            require(reread.isTainted() && reread.getX() == 23 && reread.getRawX() == 20,
                    "changing one decoded event mutated the parcel snapshot");
            p.setDataPosition(motionPosition);
            try {
                KeyEvent.CREATOR.createFromParcel(p);
                throw new AssertionError("KeyEvent creator accepted a motion event");
            } catch (BadParcelableException expected) {}
            p.setDataPosition(0);
            p.writeInt(71);
            p.setDataPosition(0);
            try {
                InputEvent.CREATOR.createFromParcel(p);
                throw new AssertionError("InputEvent creator accepted an unknown tag");
            } catch (BadParcelableException expected) {}
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) {
        keys();
        pointerEvents();
        driverTouch();
        eventParcels();
        System.out.println("Input events: key copies/modifiers/text, pointer metadata, axes/history, touch, scroll and local parcels");
    }
}
