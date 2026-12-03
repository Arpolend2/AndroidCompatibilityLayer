package android.view;
public final class InputDevice {
    public static final int SOURCE_TOUCHSCREEN = 0x1002, SOURCE_MOUSE = 0x2002;
    public static InputDevice getDevice(int id) { throw new AssertionError("unexpected device lookup"); }
}
