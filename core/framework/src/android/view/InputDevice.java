package android.view;

/**
 * An input device, as Android lists them: the virtual keyboard (-1, always there), the touch screen (1), and what the shell
 * says is there -- a hardware keyboard, a mouse, game controllers (megler_input_device: their ids, names, vendor and product
 * ids) -- read from the core (megler.Native.inputDevices) at the first question and again whenever the shell says the list
 * changed (meglerDevicesChanged, from megler.AppRunner), InputManager's listeners told what was added, removed or changed.
 * (Upstream Megler c74d76c3 and 071aca6b.)
 * There was the touch screen alone, and a game asking for a gamepad (getDeviceIds, getSources & SOURCE_GAMEPAD) found none.
 */
public final class InputDevice {
    public static final int SOURCE_CLASS_BUTTON = 1, SOURCE_CLASS_POINTER = 2, SOURCE_CLASS_JOYSTICK = 16, SOURCE_KEYBOARD = 0x101, SOURCE_DPAD = 0x201,
        SOURCE_GAMEPAD = 0x401, SOURCE_TOUCHSCREEN = 0x1002, SOURCE_MOUSE = 0x2002, SOURCE_STYLUS = 0x4002, SOURCE_TOUCHPAD = 0x100008,
        SOURCE_JOYSTICK = 0x1000010, SOURCE_ANY = 0xffffff00, KEYBOARD_TYPE_NONE = 0, KEYBOARD_TYPE_ALPHABETIC = 2;
    public static final android.os.Parcelable.Creator CREATOR = megler.Parcels.kept(android.view.InputDevice.class);
    public static final int KEYBOARD_TYPE_NON_ALPHABETIC = 1;
    public static final int MOTION_RANGE_ORIENTATION = 8;
    public static final int MOTION_RANGE_PRESSURE = 2;
    public static final int MOTION_RANGE_SIZE = 3;
    public static final int MOTION_RANGE_TOOL_MAJOR = 6;
    public static final int MOTION_RANGE_TOOL_MINOR = 7;
    public static final int MOTION_RANGE_TOUCH_MAJOR = 4;
    public static final int MOTION_RANGE_TOUCH_MINOR = 5;
    public static final int MOTION_RANGE_X = 0;
    public static final int MOTION_RANGE_Y = 1;
    public static final int SOURCE_BLUETOOTH_STYLUS = 49154;
    public static final int SOURCE_CLASS_MASK = 255;
    public static final int SOURCE_CLASS_NONE = 0;
    public static final int SOURCE_CLASS_POSITION = 8;
    public static final int SOURCE_CLASS_TRACKBALL = 4;
    public static final int SOURCE_HDMI = 33554433;
    public static final int SOURCE_MOUSE_RELATIVE = 131076;
    public static final int SOURCE_ROTARY_ENCODER = 4194304;
    public static final int SOURCE_SENSOR = 67108864;
    public static final int SOURCE_TOUCH_NAVIGATION = 2097152;
    public static final int SOURCE_TRACKBALL = 65540;
    public static final int SOURCE_UNKNOWN = 0;

    /* Device ids: the virtual keyboard's is Android's (KeyCharacterMap.VIRTUAL_KEYBOARD); the shell's from 2 (megler.h). */
    static final int MEGLER_VIRTUAL_KEYBOARD = KeyCharacterMap.VIRTUAL_KEYBOARD, MEGLER_TOUCHSCREEN = 1;
    /* The shell's kinds (megler.h, MEGLER_DEVICE_*). */
    private static final int KIND_KEYBOARD = 1, KIND_MOUSE = 2, KIND_GAMEPAD = 3;
    /* A gamepad's sources: its buttons (a keyboard's and a gamepad's), its sticks (a joystick's). */
    private static final int GAMEPAD_SOURCES = SOURCE_KEYBOARD | SOURCE_GAMEPAD | SOURCE_JOYSTICK;
    private static final int[] GAMEPAD_KEYS = { KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
        KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
        KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR, KeyEvent.KEYCODE_BUTTON_START, KeyEvent.KEYCODE_BUTTON_SELECT,
        KeyEvent.KEYCODE_BUTTON_MODE, KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.KEYCODE_DPAD_LEFT,
        KeyEvent.KEYCODE_DPAD_RIGHT };

    private final int id, kind, vendorId, productId, sources, keyboardType;
    private final String name, descriptor;
    private int controllerNumber, generation;
    private boolean enabled = true;

    private InputDevice(int id, int kind, String name, int vendorId, int productId) {
        this.id = id; this.kind = kind; this.name = name; this.vendorId = vendorId; this.productId = productId;
        switch (kind) {
            case KIND_KEYBOARD: sources = SOURCE_KEYBOARD; keyboardType = KEYBOARD_TYPE_ALPHABETIC; break;
            case KIND_MOUSE: sources = SOURCE_MOUSE; keyboardType = KEYBOARD_TYPE_NONE; break;
            case KIND_GAMEPAD: sources = GAMEPAD_SOURCES; keyboardType = KEYBOARD_TYPE_NON_ALPHABETIC; break;
            default:
                if (id == MEGLER_VIRTUAL_KEYBOARD) { sources = SOURCE_KEYBOARD; keyboardType = KEYBOARD_TYPE_ALPHABETIC; }
                else { sources = SOURCE_TOUCHSCREEN; keyboardType = KEYBOARD_TYPE_NONE; }
        }
        // (A stable name for the same device across runs, as Android's is a hash of what identifies it.)
        descriptor = id == MEGLER_TOUCHSCREEN ? "megler-touch" : id == MEGLER_VIRTUAL_KEYBOARD ? "megler-virtual-keyboard"
            : "megler-" + kind + "-" + Integer.toHexString(vendorId) + "-" + Integer.toHexString(productId) + "-" + Integer.toHexString(name.hashCode())
              + (kind == KIND_GAMEPAD ? "-" + id : "");
    }

    // ---- the devices there are
    private static final Object sLock = new Object();
    private static java.util.TreeMap<Integer, InputDevice> sDevices;
    private static String sListed;

    private static java.util.TreeMap<Integer, InputDevice> devices() {
        synchronized (sLock) {
            if (sDevices == null) sDevices = parse(listed(), null);
            return sDevices;
        }
    }
    private static String listed() {
        try { String s = megler.Native.inputDevices(); return s != null ? s : ""; } catch (Throwable t) { return ""; }
    }
    /* The list the core gives ("id kind vendor product name" a line, tab-separated), the devices of `was` kept where the same. */
    static java.util.TreeMap<Integer, InputDevice> parse(String text, java.util.TreeMap<Integer, InputDevice> was) {
        java.util.TreeMap<Integer, InputDevice> m = new java.util.TreeMap<>();
        m.put(MEGLER_VIRTUAL_KEYBOARD, was != null && was.containsKey(MEGLER_VIRTUAL_KEYBOARD) ? was.get(MEGLER_VIRTUAL_KEYBOARD)
            : new InputDevice(MEGLER_VIRTUAL_KEYBOARD, 0, "Virtual Keyboard", 0, 0));
        m.put(MEGLER_TOUCHSCREEN, was != null && was.containsKey(MEGLER_TOUCHSCREEN) ? was.get(MEGLER_TOUCHSCREEN)
            : new InputDevice(MEGLER_TOUCHSCREEN, 0, "touchscreen", 0, 0));
        sListed = text == null ? "" : text;
        int controllers = 0;
        for (String line : sListed.split("\n")) {
            String[] f = line.split("\t", 5);
            if (f.length < 5) continue;
            try {
                int id = Integer.parseInt(f[0]), kind = Integer.parseInt(f[1]), vendor = Integer.parseInt(f[2]), product = Integer.parseInt(f[3]);
                if (id < 2 || kind < KIND_KEYBOARD || kind > KIND_GAMEPAD) continue;
                InputDevice old = was != null ? was.get(id) : null;
                int number = kind == KIND_GAMEPAD ? ++controllers : 0;
                // (A device whose controller number changed is a new object: meglerDevicesChanged tells it as changed.)
                InputDevice d = old != null && old.kind == kind && old.vendorId == vendor && old.productId == product && old.name.equals(f[4])
                    && old.controllerNumber == number ? old : new InputDevice(id, kind, f[4], vendor, product);
                // Controllers numbered from 1 in the order they came, as Android's InputManagerService gives them.
                d.controllerNumber = number;
                m.put(id, d);
            } catch (NumberFormatException e) {
            }
        }
        return m;
    }
    /**
     * Megler: the shell's devices changed (an EV_DEVICES event, megler.AppRunner): the list is read again, and InputManager's
     * listeners hear which were added, removed or changed, as Android's InputManager tells them.
     */
    public static void meglerDevicesChanged() {
        java.util.TreeMap<Integer, InputDevice> was, now;
        synchronized (sLock) {
            String text = listed();
            was = sDevices;
            if (was != null && text.equals(sListed)) return;
            now = parse(text, was);
            sDevices = now;
        }
        if (was == null) return;
        for (Integer id : now.keySet()) {
            InputDevice o = was.get(id);
            if (o == null) android.hardware.input.InputManager.meglerTell(0, id);
            else if (o != now.get(id) || o.controllerNumber != now.get(id).controllerNumber) {
                now.get(id).generation = o.generation + 1;
                android.hardware.input.InputManager.meglerTell(2, id);
            }
        }
        for (Integer id : was.keySet()) if (!now.containsKey(id)) android.hardware.input.InputManager.meglerTell(1, id);
    }
    /** Megler: whether a device of that id is listed now. */
    public static boolean meglerHas(int id) { return devices().containsKey(id); }

    public static InputDevice getDevice(int id) { return devices().get(id); }
    public static int[] getDeviceIds() {
        java.util.TreeMap<Integer, InputDevice> m = devices();
        int[] ids = new int[m.size()];
        int i = 0;
        for (Integer id : m.keySet()) ids[i++] = id;
        return ids;
    }
    /** Android's (hidden): the device of that descriptor, or null. */
    static InputDevice byDescriptor(String descriptor) {
        for (InputDevice d : devices().values()) if (d.descriptor.equals(descriptor)) return d;
        return null;
    }

    // ---- one device
    public int getId() { return id; }
    public String getName() { return name; }
    public String getDescriptor() { return descriptor; }
    public int getSources() {
        if ((sources & SOURCE_GAMEPAD) == SOURCE_GAMEPAD) megler.Native.requestGamepad();
        return sources;
    }
    public int getKeyboardType() { return keyboardType; }
    public boolean isVirtual() { return id < 0; }
    /** The shell's devices are a keyboard, a mouse or a controller plugged in or paired: external, as Android has a USB or Bluetooth one. */
    public boolean isExternal() { return kind != 0; }
    public boolean isFullKeyboard() { return (sources & SOURCE_KEYBOARD) == SOURCE_KEYBOARD && keyboardType == KEYBOARD_TYPE_ALPHABETIC; }
    public boolean isEnabled() { return enabled; }
    public void enable() { enabled = true; }
    public void disable() { enabled = false; }
    public int getVendorId() { return vendorId; }
    public int getProductId() { return productId; }
    public int getControllerNumber() { return controllerNumber; }
    public int getGeneration() { return generation; }
    public boolean supportsSource(int s) { return (sources & s) == s; }
    public int describeContents() { return 0; }
    public int getAssociatedDisplayId() { return -1; }
    /** USB or Bluetooth: Android's bus types are Linux's (BUS_USB 3); unknown (0) for the built-in ones. */
    public int getDeviceBus() { return kind != 0 ? 3 : 0; }
    public KeyCharacterMap getKeyCharacterMap() { return id == MEGLER_TOUCHSCREEN ? null : KeyCharacterMap.load(id); }
    public boolean hasMicrophone() { return false; }
    public boolean isPhysicalDevice() { return id >= 0; }

    /** The keys the device has: the virtual and a hardware keyboard's from the key map; a gamepad's buttons; the touch screen Back. */
    public boolean[] hasKeys(int... keys) {
        if (kind == KIND_KEYBOARD || id == MEGLER_VIRTUAL_KEYBOARD) return KeyCharacterMap.deviceHasKeys(keys);
        boolean[] has = new boolean[keys.length];
        for (int i = 0; i < keys.length; i++) has[i] = hasKey(keys[i]);
        return has;
    }
    boolean hasKey(int code) {
        if (kind == KIND_GAMEPAD) { for (int k : GAMEPAD_KEYS) if (k == code) return true; return false; }
        if (kind == KIND_KEYBOARD || id == MEGLER_VIRTUAL_KEYBOARD) return KeyCharacterMap.deviceHasKeys(new int[] { code })[0];
        return id == MEGLER_TOUCHSCREEN && code == KeyEvent.KEYCODE_BACK;
    }

    /** Its axes: the touch screen's and the mouse's are the screen's pixels; a gamepad's sticks and hat -1 to 1, its triggers 0 to 1. */
    public java.util.List<MotionRange> getMotionRanges() {
        java.util.ArrayList<MotionRange> l = new java.util.ArrayList<>();
        if (kind == KIND_GAMEPAD) {
            for (int a : new int[] { MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_HAT_X,
                     MotionEvent.AXIS_HAT_Y, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_BRAKE, MotionEvent.AXIS_GAS })
                l.add(getMotionRange(a, SOURCE_JOYSTICK));
            return l;
        }
        int s = kind == KIND_MOUSE ? SOURCE_MOUSE : SOURCE_TOUCHSCREEN;
        if ((sources & s) != s) return l;
        for (int a : kind == KIND_MOUSE ? new int[] { MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_PRESSURE, MotionEvent.AXIS_VSCROLL, MotionEvent.AXIS_HSCROLL }
                                        : new int[] { MotionEvent.AXIS_X, MotionEvent.AXIS_Y }) {
            MotionRange r = getMotionRange(a, s);
            if (r != null) l.add(r);
        }
        return l;
    }
    public MotionRange getMotionRange(int axis) {
        for (int s : new int[] { SOURCE_TOUCHSCREEN, SOURCE_MOUSE, SOURCE_JOYSTICK }) {
            if ((sources & s) != s) continue;
            MotionRange r = getMotionRange(axis, s);
            if (r != null) return r;
        }
        return null;
    }
    public MotionRange getMotionRange(int axis, int source) {
        if ((sources & source) != source) return null;
        if (source == SOURCE_JOYSTICK && kind == KIND_GAMEPAD) {
            switch (axis) {
                case MotionEvent.AXIS_X: case MotionEvent.AXIS_Y: case MotionEvent.AXIS_Z: case MotionEvent.AXIS_RZ:
                    return new MotionRange(axis, source, -1f, 1f, 0.1f, 0.01f, 0f);
                case MotionEvent.AXIS_HAT_X: case MotionEvent.AXIS_HAT_Y:
                    return new MotionRange(axis, source, -1f, 1f, 0f, 0f, 0f);
                case MotionEvent.AXIS_LTRIGGER: case MotionEvent.AXIS_RTRIGGER: case MotionEvent.AXIS_BRAKE: case MotionEvent.AXIS_GAS:
                    return new MotionRange(axis, source, 0f, 1f, 0f, 0.01f, 0f);
            }
            return null;
        }
        if (source == SOURCE_TOUCHSCREEN || source == SOURCE_MOUSE) {
            if (axis == MotionEvent.AXIS_X) return new MotionRange(axis, source, 0, megler.Native.screenWidth() - 1);
            if (axis == MotionEvent.AXIS_Y) return new MotionRange(axis, source, 0, megler.Native.screenHeight() - 1);
            if (axis == MotionEvent.AXIS_PRESSURE) return new MotionRange(axis, source, 0, 1);
            if (source == SOURCE_TOUCHSCREEN && axis == MotionEvent.AXIS_SIZE) return new MotionRange(axis, source, 0, 1);
            if (source == SOURCE_MOUSE && (axis == MotionEvent.AXIS_VSCROLL || axis == MotionEvent.AXIS_HSCROLL)) return new MotionRange(axis, source, -1, 1, 0, 0, 0);
        }
        return null;
    }
    /** The phone's vibrator for the touch screen; none for a keyboard, a mouse or a controller, whose rumble is not passed on. */
    public android.os.Vibrator getVibrator() { return id == MEGLER_TOUCHSCREEN || id == MEGLER_VIRTUAL_KEYBOARD ? new android.os.Vibrator() : NO_VIBRATOR; }
    private static final android.os.Vibrator NO_VIBRATOR = new android.os.Vibrator() {
        @Override public boolean hasVibrator() { return false; }
        @Override public void vibrate(long ms) {}
        @Override public void vibrate(long[] pattern, int repeat) {}
        @Override public void vibrate(android.os.VibrationEffect e) {}
        @Override public void cancel() {}
    };
    @Override public String toString() {
        return "Input Device " + id + ": " + name + "\n  Descriptor: " + descriptor + "\n  Generation: " + generation + "\n  Location: "
            + (isExternal() ? "external" : "built-in") + "\n  Keyboard Type: " + (keyboardType == KEYBOARD_TYPE_ALPHABETIC ? "alphabetic"
            : keyboardType == KEYBOARD_TYPE_NON_ALPHABETIC ? "non-alphabetic" : "none") + "\n  Sources: 0x" + Integer.toHexString(sources) + "\n";
    }

    public static final class MotionRange {
        private final int mAxis, mSource; private final float mMin, mMax, mFlat, mFuzz, mResolution;
        MotionRange(int axis, int source, float min, float max) { this(axis, source, min, max, 0f, 0f, 0f); }
        MotionRange(int axis, int source, float min, float max, float flat, float fuzz, float resolution) {
            mAxis = axis; mSource = source; mMin = min; mMax = max; mFlat = flat; mFuzz = fuzz; mResolution = resolution;
        }
        public int getAxis() { return mAxis; }
        public int getSource() { return mSource; }
        public boolean isFromSource(int source) { return (mSource & source) == source; }
        public float getMin() { return mMin; }
        public float getMax() { return mMax; }
        public float getRange() { return mMax - mMin; }
        public float getFlat() { return mFlat; }
        public float getFuzz() { return mFuzz; }
        public float getResolution() { return mResolution; }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public android.hardware.BatteryState getBatteryState() { return null; }
    public java.lang.String getBluetoothAddress() { return null; }
    public android.hardware.input.HostUsiVersion getHostUsiVersion() { return null; }
    public int getKeyCodeForKeyLocation(int p0) { return 0; }
    public java.lang.String getKeyboardLanguageTag() { return null; }
    public java.lang.String getKeyboardLayoutType() { return null; }
    public android.hardware.lights.LightsManager getLightsManager() { return null; }
    public android.hardware.SensorManager getSensorManager() { return null; }
    public android.os.VibratorManager getVibratorManager() { return null; }
    public android.view.InputDevice.ViewBehavior getViewBehavior() { return null; }
    public boolean hasBattery() { return false; }
    public boolean hasSensor() { return false; }
    public void writeToParcel(android.os.Parcel p0, int p1) { megler.Parcels.write(p0, this); }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public Builder() {}
        public android.view.InputDevice.Builder addMotionRange(int p0, int p1, float p2, float p3, float p4, float p5, float p6) { return this; }
        public android.view.InputDevice build() { return null; }
        public android.view.InputDevice.Builder setAssociatedDisplayId(int p0) { meglerProps.put("AssociatedDisplayId", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setControllerNumber(int p0) { meglerProps.put("ControllerNumber", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setDescriptor(java.lang.String p0) { meglerProps.put("Descriptor", p0); return this; }
        public android.view.InputDevice.Builder setDeviceBus(int p0) { meglerProps.put("DeviceBus", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setEnabled(boolean p0) { meglerProps.put("Enabled", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setExternal(boolean p0) { meglerProps.put("External", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setGeneration(int p0) { meglerProps.put("Generation", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setHasBattery(boolean p0) { meglerProps.put("HasBattery", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setHasMicrophone(boolean p0) { meglerProps.put("HasMicrophone", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setHasSensor(boolean p0) { meglerProps.put("HasSensor", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setHasVibrator(boolean p0) { meglerProps.put("HasVibrator", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setId(int p0) { meglerProps.put("Id", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setIsVirtualDevice(boolean p0) { meglerProps.put("IsVirtualDevice", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setKeyCharacterMap(android.view.KeyCharacterMap p0) { meglerProps.put("KeyCharacterMap", p0); return this; }
        public android.view.InputDevice.Builder setKeyboardLanguageTag(java.lang.String p0) { meglerProps.put("KeyboardLanguageTag", p0); return this; }
        public android.view.InputDevice.Builder setKeyboardLayoutType(java.lang.String p0) { meglerProps.put("KeyboardLayoutType", p0); return this; }
        public android.view.InputDevice.Builder setKeyboardType(int p0) { meglerProps.put("KeyboardType", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setName(java.lang.String p0) { meglerProps.put("Name", p0); return this; }
        public android.view.InputDevice.Builder setProductId(int p0) { meglerProps.put("ProductId", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setShouldSmoothScroll(boolean p0) { meglerProps.put("ShouldSmoothScroll", Boolean.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setSources(int p0) { meglerProps.put("Sources", Integer.valueOf(p0)); return this; }
        public android.view.InputDevice.Builder setUsiVersion(android.hardware.input.HostUsiVersion p0) { meglerProps.put("UsiVersion", p0); return this; }
        public android.view.InputDevice.Builder setVendorId(int p0) { meglerProps.put("VendorId", Integer.valueOf(p0)); return this; }
    }
    public static final class ViewBehavior {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public ViewBehavior(android.view.InputDevice p0) {}
        public boolean shouldSmoothScroll(int p0, int p1) { return false; }
        ViewBehavior() { this((android.view.InputDevice) null); }
    }
    // ---- end of generated nested classes
}
