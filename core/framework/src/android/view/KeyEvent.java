package android.view;

import android.os.BadParcelableException;
import android.os.Parcel;
import android.os.Parcelable;

/**
 * A key: a hardware keyboard's, a game controller's button, the phone's Back and media keys, or one the app or an input method
 * made. As Android's: the device it came from (the virtual keyboard's for one made without), its meta state as Android
 * normalises and compares it (hasModifiers), its repeat count and flags, and what it types through the device's key map
 * (KeyCharacterMap). copy() answered the event itself and obtain() null, and Ctrl held (META_CTRL_ON | META_CTRL_LEFT_ON) did
 * not match hasModifiers(META_CTRL_ON).
 */
public class KeyEvent extends InputEvent {
    public interface Callback { boolean onKeyDown(int code, KeyEvent e); boolean onKeyUp(int code, KeyEvent e); boolean onKeyLongPress(int code, KeyEvent e); boolean onKeyMultiple(int code, int n, KeyEvent e); }
    public static final int ACTION_DOWN = 0, ACTION_UP = 1, ACTION_MULTIPLE = 2, FLAG_SOFT_KEYBOARD = 2, FLAG_KEEP_TOUCH_MODE = 4, FLAG_EDITOR_ACTION = 16;
    public static final int META_SHIFT_ON = 1, META_ALT_ON = 2, META_SYM_ON = 4, META_CTRL_ON = 0x1000, META_META_ON = 0x10000, META_SHIFT_LEFT_ON = 64, META_SHIFT_RIGHT_ON = 128;
    public static final int KEYCODE_UNKNOWN = 0, KEYCODE_SOFT_LEFT = 1, KEYCODE_SOFT_RIGHT = 2, KEYCODE_HOME = 3, KEYCODE_BACK = 4, KEYCODE_CALL = 5,
        KEYCODE_ENDCALL = 6, KEYCODE_0 = 7, KEYCODE_1 = 8, KEYCODE_2 = 9, KEYCODE_3 = 10, KEYCODE_4 = 11, KEYCODE_5 = 12, KEYCODE_6 = 13, KEYCODE_7 = 14,
        KEYCODE_8 = 15, KEYCODE_9 = 16, KEYCODE_STAR = 17, KEYCODE_POUND = 18, KEYCODE_DPAD_UP = 19, KEYCODE_DPAD_DOWN = 20, KEYCODE_DPAD_LEFT = 21,
        KEYCODE_DPAD_RIGHT = 22, KEYCODE_DPAD_CENTER = 23, KEYCODE_VOLUME_UP = 24, KEYCODE_VOLUME_DOWN = 25, KEYCODE_POWER = 26, KEYCODE_CAMERA = 27,
        KEYCODE_CLEAR = 28, KEYCODE_A = 29, KEYCODE_B = 30, KEYCODE_C = 31, KEYCODE_D = 32, KEYCODE_E = 33, KEYCODE_F = 34, KEYCODE_G = 35, KEYCODE_H = 36,
        KEYCODE_I = 37, KEYCODE_J = 38, KEYCODE_K = 39, KEYCODE_L = 40, KEYCODE_M = 41, KEYCODE_N = 42, KEYCODE_O = 43, KEYCODE_P = 44, KEYCODE_Q = 45,
        KEYCODE_R = 46, KEYCODE_S = 47, KEYCODE_T = 48, KEYCODE_U = 49, KEYCODE_V = 50, KEYCODE_W = 51, KEYCODE_X = 52, KEYCODE_Y = 53, KEYCODE_Z = 54,
        KEYCODE_COMMA = 55, KEYCODE_PERIOD = 56, KEYCODE_ALT_LEFT = 57, KEYCODE_ALT_RIGHT = 58, KEYCODE_SHIFT_LEFT = 59, KEYCODE_SHIFT_RIGHT = 60,
        KEYCODE_TAB = 61, KEYCODE_SPACE = 62, KEYCODE_SYM = 63, KEYCODE_EXPLORER = 64, KEYCODE_ENVELOPE = 65, KEYCODE_ENTER = 66, KEYCODE_DEL = 67,
        KEYCODE_GRAVE = 68, KEYCODE_MINUS = 69, KEYCODE_EQUALS = 70, KEYCODE_LEFT_BRACKET = 71, KEYCODE_RIGHT_BRACKET = 72, KEYCODE_BACKSLASH = 73,
        KEYCODE_SEMICOLON = 74, KEYCODE_APOSTROPHE = 75, KEYCODE_SLASH = 76, KEYCODE_AT = 77, KEYCODE_NUM = 78, KEYCODE_HEADSETHOOK = 79, KEYCODE_FOCUS = 80,
        KEYCODE_PLUS = 81, KEYCODE_MENU = 82, KEYCODE_NOTIFICATION = 83, KEYCODE_SEARCH = 84, KEYCODE_MEDIA_PLAY_PAUSE = 85, KEYCODE_MEDIA_STOP = 86,
        KEYCODE_MEDIA_NEXT = 87, KEYCODE_MEDIA_PREVIOUS = 88, KEYCODE_MEDIA_REWIND = 89, KEYCODE_MEDIA_FAST_FORWARD = 90, KEYCODE_MUTE = 91, KEYCODE_PAGE_UP = 92,
        KEYCODE_PAGE_DOWN = 93, KEYCODE_PICTSYMBOLS = 94, KEYCODE_SWITCH_CHARSET = 95, KEYCODE_BUTTON_A = 96, KEYCODE_BUTTON_B = 97, KEYCODE_BUTTON_C = 98,
        KEYCODE_BUTTON_X = 99, KEYCODE_BUTTON_Y = 100, KEYCODE_BUTTON_Z = 101, KEYCODE_BUTTON_L1 = 102, KEYCODE_BUTTON_R1 = 103, KEYCODE_BUTTON_L2 = 104,
        KEYCODE_BUTTON_R2 = 105, KEYCODE_BUTTON_THUMBL = 106, KEYCODE_BUTTON_THUMBR = 107, KEYCODE_BUTTON_START = 108, KEYCODE_BUTTON_SELECT = 109,
        KEYCODE_BUTTON_MODE = 110, KEYCODE_ESCAPE = 111, KEYCODE_FORWARD_DEL = 112, KEYCODE_CTRL_LEFT = 113, KEYCODE_CTRL_RIGHT = 114, KEYCODE_CAPS_LOCK = 115,
        KEYCODE_SCROLL_LOCK = 116, KEYCODE_META_LEFT = 117, KEYCODE_META_RIGHT = 118, KEYCODE_FUNCTION = 119, KEYCODE_SYSRQ = 120, KEYCODE_BREAK = 121,
        KEYCODE_MOVE_HOME = 122, KEYCODE_MOVE_END = 123, KEYCODE_INSERT = 124, KEYCODE_FORWARD = 125, KEYCODE_MEDIA_PLAY = 126, KEYCODE_MEDIA_PAUSE = 127,
        KEYCODE_F1 = 131, KEYCODE_F2 = 132, KEYCODE_F3 = 133, KEYCODE_F4 = 134, KEYCODE_F5 = 135, KEYCODE_F6 = 136, KEYCODE_F7 = 137, KEYCODE_F8 = 138,
        KEYCODE_F9 = 139, KEYCODE_F10 = 140, KEYCODE_F11 = 141, KEYCODE_F12 = 142, KEYCODE_NUM_LOCK = 143, KEYCODE_NUMPAD_0 = 144, KEYCODE_NUMPAD_1 = 145,
        KEYCODE_NUMPAD_2 = 146, KEYCODE_NUMPAD_3 = 147, KEYCODE_NUMPAD_4 = 148, KEYCODE_NUMPAD_5 = 149, KEYCODE_NUMPAD_6 = 150, KEYCODE_NUMPAD_7 = 151,
        KEYCODE_NUMPAD_8 = 152, KEYCODE_NUMPAD_9 = 153, KEYCODE_NUMPAD_DIVIDE = 154, KEYCODE_NUMPAD_MULTIPLY = 155, KEYCODE_NUMPAD_SUBTRACT = 156,
        KEYCODE_NUMPAD_ADD = 157, KEYCODE_NUMPAD_DOT = 158, KEYCODE_NUMPAD_COMMA = 159, KEYCODE_NUMPAD_ENTER = 160, KEYCODE_NUMPAD_EQUALS = 161,
        KEYCODE_NUMPAD_LEFT_PAREN = 162, KEYCODE_NUMPAD_RIGHT_PAREN = 163, KEYCODE_VOLUME_MUTE = 164, KEYCODE_INFO = 165, KEYCODE_BUTTON_1 = 188,
        KEYCODE_BUTTON_16 = 203, KEYCODE_SETTINGS = 176, KEYCODE_APP_SWITCH = 187, KEYCODE_BUTTON_2 = 189;
    public static final int FLAG_WOKE_HERE = 1, FLAG_FROM_SYSTEM = 8, FLAG_VIRTUAL_HARD_KEY = 64, FLAG_LONG_PRESS = 128, FLAG_CANCELED = 32, FLAG_CANCELED_LONG_PRESS = 256,
        FLAG_TRACKING = 512, FLAG_FALLBACK = 1024, META_ALT_LEFT_ON = 16, META_ALT_RIGHT_ON = 32, META_SYM_ON_ = 4, META_FUNCTION_ON = 8, META_CTRL_LEFT_ON = 0x2000,
        META_CTRL_RIGHT_ON = 0x4000, META_META_LEFT_ON = 0x20000, META_META_RIGHT_ON = 0x40000, META_CAPS_LOCK_ON = 0x100000, META_NUM_LOCK_ON = 0x200000,
        META_SCROLL_LOCK_ON = 0x400000, META_ALT_MASK = 50, META_CTRL_MASK = 0x7000, META_META_MASK = 0x70000, META_SHIFT_MASK = 193;
    /* Android's masks of the meta state: the modifiers, the locks, both, and what no modifier may hold. */
    private static final int META_MODIFIER_MASK = 0x770ff, META_LOCK_MASK = 0x700000, META_ALL_MASK = META_MODIFIER_MASK | META_LOCK_MASK,
        META_SYNTHETIC_MASK = 0xf00, META_INVALID_MODIFIER_MASK = META_LOCK_MASK | META_SYNTHETIC_MASK;
    public static class DispatcherState {
        private int mDownKeyCode; private Object mDownTarget; private final android.util.SparseIntArray mActiveLongPresses = new android.util.SparseIntArray();
        public void reset() { mDownKeyCode = 0; mDownTarget = null; mActiveLongPresses.clear(); }
        public void reset(Object target) { if (mDownTarget == target) { mDownKeyCode = 0; mDownTarget = null; } }
        public void startTracking(KeyEvent e, Object target) { if (e.getAction() != ACTION_DOWN) throw new IllegalArgumentException("Can only start tracking on a down event"); mDownKeyCode = e.getKeyCode(); mDownTarget = target; }
        public boolean isTracking(KeyEvent e) { return mDownKeyCode == e.getKeyCode(); }
        public void performedLongPress(KeyEvent e) { mActiveLongPresses.put(e.getKeyCode(), 1); }
        public void handleUpEvent(KeyEvent e) {
            int code = e.getKeyCode();
            int idx = mActiveLongPresses.indexOfKey(code);
            if (idx >= 0) { e.mFlags |= FLAG_CANCELED | FLAG_CANCELED_LONG_PRESS; mActiveLongPresses.removeAt(idx); }
            if (mDownKeyCode == code) { e.mFlags |= FLAG_TRACKING; mDownKeyCode = 0; mDownTarget = null; }
        }
    }
    private int action, repeat, source;
    private final int code, meta;
    private int mDeviceId = KeyCharacterMap.VIRTUAL_KEYBOARD, mScanCode, mDisplayId;
    private int mId = nextId();
    private static int sNextId;
    private static synchronized int nextId() { return ++sNextId; }
    int mFlags;
    private long downTime, eventTime;
    private final String chars;
    public KeyEvent(int action, int code) { this(0, 0, action, code, 0, 0); }
    public KeyEvent(long down, long time, int action, int code, int repeat) { this(down, time, action, code, repeat, 0); }
    public KeyEvent(long down, long time, int action, int code, int repeat, int meta) { this(down, time, action, code, repeat, meta, InputDevice.SOURCE_KEYBOARD, null); }
    public KeyEvent(long down, long time, int action, int code, int repeat, int meta, int deviceId, int scancode) { this(down, time, action, code, repeat, meta, InputDevice.SOURCE_KEYBOARD, null); mDeviceId = deviceId; mScanCode = scancode; }
    public KeyEvent(long down, long time, int action, int code, int repeat, int meta, int deviceId, int scancode, int flags) { this(down, time, action, code, repeat, meta, deviceId, scancode); mFlags = flags; }
    public KeyEvent(long down, long time, int action, int code, int repeat, int meta, int deviceId, int scancode, int flags, int source) { this(down, time, action, code, repeat, meta, source, null); mDeviceId = deviceId; mScanCode = scancode; mFlags = flags; }
    public KeyEvent(KeyEvent o) {
        this(o.downTime, o.eventTime, o.action, o.code, o.repeat, o.meta, o.source, o.chars);
        mDeviceId = o.mDeviceId; mScanCode = o.mScanCode; mFlags = o.mFlags;
        mDisplayId = o.mDisplayId; mId = o.mId;
    }
    @Deprecated public KeyEvent(KeyEvent o, long eventTime, int newRepeat) { this(o); this.eventTime = eventTime; repeat = newRepeat; }
    public KeyEvent(long down, String chars, int device, int flags) {
        this(down, down, ACTION_MULTIPLE, KEYCODE_UNKNOWN, 0, 0, InputDevice.SOURCE_KEYBOARD, chars);
        mDeviceId = device; mFlags = flags;
    }
    private KeyEvent(long down, long time, int action, int code, int repeat, int meta, int source, String chars) {
        this.downTime = down; this.eventTime = time; this.action = action; this.code = code; this.repeat = repeat; this.meta = meta; this.source = source; this.chars = chars;
        this.mDeviceId = KeyCharacterMap.VIRTUAL_KEYBOARD;
    }
    /** Android's: a key event of every field given. */
    public static KeyEvent obtain(long downTime, long eventTime, int action, int code, int repeat, int metaState, int deviceId, int scancode, int flags,
            int source, int displayId, String characters) {
        KeyEvent e = new KeyEvent(downTime, eventTime, action, code, repeat, metaState, source, characters);
        e.mDeviceId = deviceId; e.mScanCode = scancode; e.mFlags = flags; e.mDisplayId = displayId;
        return e;
    }
    public static KeyEvent obtain(long downTime, long eventTime, int action, int code, int repeat, int metaState, int deviceId, int scancode, int flags,
            int source, String characters) {
        return obtain(downTime, eventTime, action, code, repeat, metaState, deviceId, scancode, flags, source, 0, characters);
    }
    public static KeyEvent obtain(KeyEvent o) { return new KeyEvent(o); }
    public KeyEvent copy() { return new KeyEvent(this); }
    public void recycle() {}
    public void recycleIfNeededAfterDispatch() {}

    public final int getAction() { return action; }
    public final int getKeyCode() { return code; }
    public final int getRepeatCount() { return repeat; }
    public final int getMetaState() { return meta; }
    /** The modifiers held (Shift, Alt, Ctrl, Meta, Sym, Function), the left and right ones said generally too, without the locks. */
    public final int getModifiers() { return normalizeMetaState(meta) & META_MODIFIER_MASK; }
    public final long getDownTime() { return downTime; }
    public final long getEventTime() { return eventTime; }
    public final long getEventTimeNanos() { return eventTime * 1000000L; }
    public final int getSource() { return source; }
    public void setSource(int s) { source = s; }
    public final int getDeviceId() { return mDeviceId; }
    public final int getFlags() { return mFlags; }
    public void setFlags(int f) { mFlags = f; }
    /** Android's (hidden): the event's times. */
    public void setTime(long downTime, long eventTime) { this.downTime = downTime; this.eventTime = eventTime; }
    public final int getScanCode() { return mScanCode; }
    public final InputDevice getDevice() { return InputDevice.getDevice(mDeviceId); }
    public final String getCharacters() { return chars; }
    public int getDisplayId() { return mDisplayId; }
    public void setDisplayId(int d) { mDisplayId = d; }
    public final int getDisplayIdMegler() { return mDisplayId; }
    public int getId() { return mId; }
    @Deprecated public int getKeyboardDevice() { return mDeviceId; }
    public boolean isDown() { return action == ACTION_DOWN; }
    public final boolean isShiftPressed() { return (getModifiers() & META_SHIFT_ON) != 0; }
    public final boolean isAltPressed() { return (getModifiers() & META_ALT_ON) != 0; }
    public final boolean isCtrlPressed() { return (getModifiers() & META_CTRL_ON) != 0; }
    public final boolean isMetaPressed() { return (getModifiers() & META_META_ON) != 0; }
    public final boolean isFunctionPressed() { return (getModifiers() & META_FUNCTION_ON) != 0; }
    public final boolean isSymPressed() { return (getModifiers() & META_SYM_ON) != 0; }
    public final boolean isCapsLockOn() { return (normalizeMetaState(meta) & META_CAPS_LOCK_ON) != 0; }
    public final boolean isNumLockOn() { return (normalizeMetaState(meta) & META_NUM_LOCK_ON) != 0; }
    public boolean isScrollLockOn() { return (meta & META_SCROLL_LOCK_ON) != 0; }
    public final boolean isLongPress() { return (mFlags & FLAG_LONG_PRESS) != 0; }
    public final boolean isCanceled() { return (mFlags & FLAG_CANCELED) != 0; }
    /** Android's (hidden): FLAG_CANCELED set. */
    public void cancel() { mFlags |= FLAG_CANCELED; }
    public final boolean isTracking() { return (mFlags & FLAG_TRACKING) != 0; }
    public final void startTracking() { mFlags |= FLAG_START_TRACKING; }
    static final int FLAG_START_TRACKING = 0x40000000;
    public boolean isTainted() { return (mFlags & FLAG_TAINTED) != 0; }
    public void setTainted(boolean t) { mFlags = t ? mFlags | FLAG_TAINTED : mFlags & ~FLAG_TAINTED; }
    /** As Android's: exactly these modifiers held, a general one (META_SHIFT_ON) matching either side's, a side's only that side. */
    public final boolean hasModifiers(int m) { return metaStateHasModifiers(meta, m); }
    public final boolean hasNoModifiers() { return metaStateHasNoModifiers(meta); }
    public boolean isPrintingKey() { return getKeyCharacterMap().isPrintingKey(code); }
    public final boolean isSystem() { return isSystemKey(code); }
    public boolean isWakeKey() { return isWakeKey(code); }
    public static boolean isConfirmKey(int c) { return c == KEYCODE_DPAD_CENTER || c == KEYCODE_ENTER || c == KEYCODE_SPACE || c == KEYCODE_NUMPAD_ENTER; }
    public static boolean isMediaSessionKey(int c) {
        switch (c) {
            case KEYCODE_MEDIA_PLAY: case KEYCODE_MEDIA_PAUSE: case KEYCODE_MEDIA_PLAY_PAUSE: case KEYCODE_MUTE: case KEYCODE_HEADSETHOOK: case KEYCODE_MEDIA_STOP:
            case KEYCODE_MEDIA_NEXT: case KEYCODE_MEDIA_PREVIOUS: case KEYCODE_MEDIA_REWIND: case KEYCODE_MEDIA_RECORD: case KEYCODE_MEDIA_FAST_FORWARD: return true;
            default: return false;
        }
    }
    public static boolean metaStateHasNoModifiers(int m) { return (normalizeMetaState(m) & META_MODIFIER_MASK) == 0; }
    public static boolean metaStateHasModifiers(int m, int modifiers) {
        if ((modifiers & META_INVALID_MODIFIER_MASK) != 0)
            throw new IllegalArgumentException("modifiers must not contain META_CAPS_LOCK_ON, META_NUM_LOCK_ON, META_SCROLL_LOCK_ON, META_CAP_LOCKED, META_ALT_LOCKED, META_SYM_LOCKED, or META_SELECTING");
        m = normalizeMetaState(m) & META_MODIFIER_MASK;
        m = filterSides(m, modifiers, META_SHIFT_ON, META_SHIFT_LEFT_ON, META_SHIFT_RIGHT_ON);
        m = filterSides(m, modifiers, META_ALT_ON, META_ALT_LEFT_ON, META_ALT_RIGHT_ON);
        m = filterSides(m, modifiers, META_CTRL_ON, META_CTRL_LEFT_ON, META_CTRL_RIGHT_ON);
        m = filterSides(m, modifiers, META_META_ON, META_META_LEFT_ON, META_META_RIGHT_ON);
        return m == modifiers;
    }
    private static int filterSides(int m, int modifiers, int basic, int left, int right) {
        boolean wantBasic = (modifiers & basic) != 0, wantSide = (modifiers & (left | right)) != 0;
        if (wantBasic) {
            if (wantSide) throw new IllegalArgumentException("modifiers must not contain " + metaStateToString(basic) + " combined with " + metaStateToString(left) + " or " + metaStateToString(right));
            return m & ~(left | right);
        }
        return wantSide ? m & ~basic : m;
    }
    /** As Android's: a side's modifier says the general one too, a lock its state, and nothing else is kept. */
    public static int normalizeMetaState(int m) {
        if ((m & (META_SHIFT_LEFT_ON | META_SHIFT_RIGHT_ON)) != 0) m |= META_SHIFT_ON;
        if ((m & (META_ALT_LEFT_ON | META_ALT_RIGHT_ON)) != 0) m |= META_ALT_ON;
        if ((m & (META_CTRL_LEFT_ON | META_CTRL_RIGHT_ON)) != 0) m |= META_CTRL_ON;
        if ((m & (META_META_LEFT_ON | META_META_RIGHT_ON)) != 0) m |= META_META_ON;
        if ((m & META_CAP_LOCKED) != 0) m |= META_CAPS_LOCK_ON;
        if ((m & META_ALT_LOCKED) != 0) m |= META_ALT_ON;
        if ((m & META_SYM_LOCKED) != 0) m |= META_SYM_ON;
        return m & META_ALL_MASK;
    }
    public static int getModifierMetaStateMask() { return META_MODIFIER_MASK; }
    public static KeyEvent changeAction(KeyEvent e, int action) { KeyEvent k = new KeyEvent(e); k.action = action; return k; }
    public static KeyEvent changeTimeRepeat(KeyEvent e, long time, int repeat) { KeyEvent k = new KeyEvent(e); k.eventTime = time; k.repeat = repeat; return k; }
    public static KeyEvent changeTimeRepeat(KeyEvent e, long time, int repeat, int flags) { KeyEvent k = changeTimeRepeat(e, time, repeat); k.mFlags = flags; return k; }
    public static KeyEvent changeFlags(KeyEvent e, int flags) { KeyEvent k = new KeyEvent(e); k.mFlags = flags; return k; }
    @Deprecated public final boolean dispatch(Callback receiver) { return dispatch(receiver, null, null); }
    /** As KeyEvent.dispatch: to the receiver's onKeyDown/onKeyUp, keeping track of downs for long presses and canceled ups. */
    public final boolean dispatch(Callback receiver, DispatcherState state, Object target) {
        switch (action) {
        case ACTION_DOWN: {
            mFlags &= ~FLAG_START_TRACKING;
            boolean res = receiver.onKeyDown(code, this);
            if (state != null) {
                if (res && repeat == 0 && (mFlags & FLAG_START_TRACKING) != 0) state.startTracking(this, target);
                else if (isLongPress() && state.isTracking(this)) { if (receiver.onKeyLongPress(code, this)) { state.performedLongPress(this); res = true; } }
            }
            return res;
        }
        case ACTION_UP:
            if (state != null) state.handleUpEvent(this);
            return receiver.onKeyUp(code, this);
        case ACTION_MULTIPLE: {
            int count = repeat;
            if (receiver.onKeyMultiple(code, count, this)) return true;
            if (code == KEYCODE_UNKNOWN) return false;
            action = ACTION_DOWN; repeat = 0;
            boolean handled = receiver.onKeyDown(code, this);
            if (handled) { action = ACTION_UP; receiver.onKeyUp(code, this); }
            action = ACTION_MULTIPLE; repeat = count;
            return handled;
        }
        }
        return false;
    }
    public static boolean isGamepadButton(int c) { return c >= KEYCODE_BUTTON_A && c <= KEYCODE_BUTTON_MODE || c >= KEYCODE_BUTTON_1 && c <= KEYCODE_BUTTON_16; }
    public static boolean isModifierKey(int c) {
        switch (c) {
            case KEYCODE_SHIFT_LEFT: case KEYCODE_SHIFT_RIGHT: case KEYCODE_ALT_LEFT: case KEYCODE_ALT_RIGHT: case KEYCODE_CTRL_LEFT: case KEYCODE_CTRL_RIGHT:
            case KEYCODE_META_LEFT: case KEYCODE_META_RIGHT: case KEYCODE_SYM: case KEYCODE_NUM: case KEYCODE_FUNCTION: return true;
            default: return false;
        }
    }
    public static boolean isAltKey(int k) { return k == KEYCODE_ALT_LEFT || k == KEYCODE_ALT_RIGHT; }
    public static boolean isMetaKey(int k) { return k == KEYCODE_META_LEFT || k == KEYCODE_META_RIGHT; }
    public static boolean isSystemKey(int k) {
        switch (k) {
        case 82: case 2: case 3: case 4: case 5: case 6: case 24: case 25: case 164: case 91: case 26: case 79: case 126: case 127: case 85: case 86:
        case 87: case 88: case 89: case 130: case 90: case 27: case 80: case 84: case 220: case 221: case 222: case 280: case 281: case 282: case 283: return true;
        default: return false;
        }
    }
    public static boolean isWakeKey(int k) { return k == 27 || k == 82 || k == 225 || k == 224 || (k >= 265 && k <= 267); }
    // ---- what the key types: the device's key map (KeyCharacterMap)
    public KeyCharacterMap getKeyCharacterMap() { return KeyCharacterMap.load(mDeviceId); }
    public int getUnicodeChar() { return getUnicodeChar(meta); }
    public int getUnicodeChar(int m) { return getKeyCharacterMap().get(code, m); }
    public char getDisplayLabel() { return getKeyCharacterMap().getDisplayLabel(code); }
    public char getNumber() { return getKeyCharacterMap().getNumber(code); }
    public char getMatch(char[] chars) { return getMatch(chars, 0); }
    public char getMatch(char[] chars, int m) { return getKeyCharacterMap().getMatch(code, chars, m); }
    @Deprecated public boolean getKeyData(KeyCharacterMap.KeyData d) { return getKeyCharacterMap().getKeyData(code, d); }
    public static int getDeadChar(int accent, int c) { return KeyCharacterMap.getDeadChar(accent, c); }
    // ---- names
    public static int getMaxKeyCode() { return LAST_KEYCODE; }
    private static String[] sNames;
    private static synchronized String[] names() {
        if (sNames != null) return sNames;
        String[] n = new String[LAST_KEYCODE + 1];
        for (java.lang.reflect.Field f : KeyEvent.class.getFields()) {
            if (!f.getName().startsWith("KEYCODE_") || f.getType() != int.class) continue;
            try {
                int v = f.getInt(null);
                if (v >= 0 && v < n.length && n[v] == null) n[v] = f.getName();
            } catch (IllegalAccessException e) {
                throw new AssertionError(e);
            }
        }
        return sNames = n;
    }
    public static String keyCodeToString(int c) {
        String[] n = names();
        return c >= 0 && c < n.length && n[c] != null ? n[c] : Integer.toString(c);
    }
    public static int keyCodeFromString(String s) {
        if (s == null) return KEYCODE_UNKNOWN;
        String name = s.startsWith("KEYCODE_") ? s : "KEYCODE_" + s;
        String[] n = names();
        for (int i = 0; i < n.length; i++) if (name.equals(n[i])) return i;
        try { int v = Integer.parseInt(s); return v >= 0 && v <= getMaxKeyCode() ? v : KEYCODE_UNKNOWN; } catch (NumberFormatException e) { return KEYCODE_UNKNOWN; }
    }
    public static String actionToString(int a) {
        switch (a) { case ACTION_DOWN: return "ACTION_DOWN"; case ACTION_UP: return "ACTION_UP"; case ACTION_MULTIPLE: return "ACTION_MULTIPLE"; default: return Integer.toString(a); }
    }
    private static final String[] META_NAMES = { "META_SHIFT_ON", "META_ALT_ON", "META_SYM_ON", "META_FUNCTION_ON", "META_ALT_LEFT_ON", "META_ALT_RIGHT_ON",
        "META_SHIFT_LEFT_ON", "META_SHIFT_RIGHT_ON", "META_CAP_LOCKED", "META_ALT_LOCKED", "META_SYM_LOCKED", "0x00000800", "META_CTRL_ON",
        "META_CTRL_LEFT_ON", "META_CTRL_RIGHT_ON", "0x00008000", "META_META_ON", "META_META_LEFT_ON", "META_META_RIGHT_ON", "0x00080000",
        "META_CAPS_LOCK_ON", "META_NUM_LOCK_ON", "META_SCROLL_LOCK_ON" };
    public static String metaStateToString(int m) {
        if (m == 0) return "0";
        StringBuilder b = new StringBuilder();
        for (int i = 0; m != 0; i++) {
            int bit = m & 1;
            m >>>= 1;
            if (bit == 0) continue;
            if (b.length() > 0) b.append('|');
            b.append(i < META_NAMES.length ? META_NAMES[i] : String.format("0x%08x", 1 << i));
        }
        return b.toString();
    }
    @Override public String toString() {
        return "KeyEvent { action=" + actionToString(action) + ", keyCode=" + keyCodeToString(code) + ", scanCode=" + mScanCode
            + (chars != null ? ", characters=\"" + chars + "\"" : "") + ", metaState=" + metaStateToString(meta) + ", flags=0x" + Integer.toHexString(mFlags)
            + ", repeatCount=" + repeat + ", eventTime=" + eventTime + ", downTime=" + downTime + ", deviceId=" + mDeviceId + ", source=0x"
            + Integer.toHexString(source) + ", displayId=" + mDisplayId + " }";
    }
    public static final Parcelable.Creator<KeyEvent> CREATOR = new Parcelable.Creator<KeyEvent>() {
        @Override public KeyEvent createFromParcel(Parcel in) {
            if (in.readInt() != PARCEL_TOKEN_KEY_EVENT) throw new BadParcelableException("Expected a KeyEvent");
            return createFromParcelBody(in);
        }
        @Override public KeyEvent[] newArray(int size) { return new KeyEvent[size]; }
    };

    public static final int FLAG_IS_ACCESSIBILITY_EVENT = 2048;
    public static final int FLAG_LONG_SWIPE = 2048;
    public static final int FLAG_PREDISPATCH = 536870912;
    public static final int FLAG_TAINTED = -2147483648;
    public static final int KEYCODE_11 = 227;
    public static final int KEYCODE_12 = 228;
    public static final int KEYCODE_3D_MODE = 206;
    public static final int KEYCODE_ALL_APPS = 284;
    public static final int KEYCODE_ASSIST = 219;
    public static final int KEYCODE_AVR_INPUT = 182;
    public static final int KEYCODE_AVR_POWER = 181;
    public static final int KEYCODE_BOOKMARK = 174;
    public static final int KEYCODE_BRIGHTNESS_DOWN = 220;
    public static final int KEYCODE_BRIGHTNESS_UP = 221;
    public static final int KEYCODE_BUTTON_10 = 197;
    public static final int KEYCODE_BUTTON_11 = 198;
    public static final int KEYCODE_BUTTON_12 = 199;
    public static final int KEYCODE_BUTTON_13 = 200;
    public static final int KEYCODE_BUTTON_14 = 201;
    public static final int KEYCODE_BUTTON_15 = 202;
    public static final int KEYCODE_BUTTON_3 = 190;
    public static final int KEYCODE_BUTTON_4 = 191;
    public static final int KEYCODE_BUTTON_5 = 192;
    public static final int KEYCODE_BUTTON_6 = 193;
    public static final int KEYCODE_BUTTON_7 = 194;
    public static final int KEYCODE_BUTTON_8 = 195;
    public static final int KEYCODE_BUTTON_9 = 196;
    public static final int KEYCODE_CALCULATOR = 210;
    public static final int KEYCODE_CALENDAR = 208;
    public static final int KEYCODE_CAPTIONS = 175;
    public static final int KEYCODE_CHANNEL_DOWN = 167;
    public static final int KEYCODE_CHANNEL_UP = 166;
    public static final int KEYCODE_CLOSE = 321;
    public static final int KEYCODE_CONTACTS = 207;
    public static final int KEYCODE_COPY = 278;
    public static final int KEYCODE_CUT = 277;
    public static final int KEYCODE_DEMO_APP_1 = 301;
    public static final int KEYCODE_DEMO_APP_2 = 302;
    public static final int KEYCODE_DEMO_APP_3 = 303;
    public static final int KEYCODE_DEMO_APP_4 = 304;
    public static final int KEYCODE_DICTATE = 319;
    public static final int KEYCODE_DO_NOT_DISTURB = 322;
    public static final int KEYCODE_DPAD_DOWN_LEFT = 269;
    public static final int KEYCODE_DPAD_DOWN_RIGHT = 271;
    public static final int KEYCODE_DPAD_UP_LEFT = 268;
    public static final int KEYCODE_DPAD_UP_RIGHT = 270;
    public static final int KEYCODE_DVR = 173;
    public static final int KEYCODE_EISU = 212;
    public static final int KEYCODE_EMOJI_PICKER = 317;
    public static final int KEYCODE_F13 = 326;
    public static final int KEYCODE_F14 = 327;
    public static final int KEYCODE_F15 = 328;
    public static final int KEYCODE_F16 = 329;
    public static final int KEYCODE_F17 = 330;
    public static final int KEYCODE_F18 = 331;
    public static final int KEYCODE_F19 = 332;
    public static final int KEYCODE_F20 = 333;
    public static final int KEYCODE_F21 = 334;
    public static final int KEYCODE_F22 = 335;
    public static final int KEYCODE_F23 = 336;
    public static final int KEYCODE_F24 = 337;
    public static final int KEYCODE_FEATURED_APP_1 = 297;
    public static final int KEYCODE_FEATURED_APP_2 = 298;
    public static final int KEYCODE_FEATURED_APP_3 = 299;
    public static final int KEYCODE_FEATURED_APP_4 = 300;
    public static final int KEYCODE_FULLSCREEN = 325;
    public static final int KEYCODE_GUIDE = 172;
    public static final int KEYCODE_HELP = 259;
    public static final int KEYCODE_HENKAN = 214;
    public static final int KEYCODE_KANA = 218;
    public static final int KEYCODE_KATAKANA_HIRAGANA = 215;
    public static final int KEYCODE_KEYBOARD_BACKLIGHT_DOWN = 305;
    public static final int KEYCODE_KEYBOARD_BACKLIGHT_TOGGLE = 307;
    public static final int KEYCODE_KEYBOARD_BACKLIGHT_UP = 306;
    public static final int KEYCODE_LANGUAGE_SWITCH = 204;
    public static final int KEYCODE_LAST_CHANNEL = 229;
    public static final int KEYCODE_LOCK = 324;
    public static final int KEYCODE_MACRO_1 = 313;
    public static final int KEYCODE_MACRO_2 = 314;
    public static final int KEYCODE_MACRO_3 = 315;
    public static final int KEYCODE_MACRO_4 = 316;
    public static final int KEYCODE_MANNER_MODE = 205;
    public static final int KEYCODE_MEDIA_AUDIO_TRACK = 222;
    public static final int KEYCODE_MEDIA_CLOSE = 128;
    public static final int KEYCODE_MEDIA_EJECT = 129;
    public static final int KEYCODE_MEDIA_RECORD = 130;
    public static final int KEYCODE_MEDIA_SKIP_BACKWARD = 273;
    public static final int KEYCODE_MEDIA_SKIP_FORWARD = 272;
    public static final int KEYCODE_MEDIA_STEP_BACKWARD = 275;
    public static final int KEYCODE_MEDIA_STEP_FORWARD = 274;
    public static final int KEYCODE_MEDIA_TOP_MENU = 226;
    public static final int KEYCODE_MUHENKAN = 213;
    public static final int KEYCODE_MUSIC = 209;
    public static final int KEYCODE_NAVIGATE_IN = 262;
    public static final int KEYCODE_NAVIGATE_NEXT = 261;
    public static final int KEYCODE_NAVIGATE_OUT = 263;
    public static final int KEYCODE_NAVIGATE_PREVIOUS = 260;
    public static final int KEYCODE_NEW = 320;
    public static final int KEYCODE_PAIRING = 225;
    public static final int KEYCODE_PASTE = 279;
    public static final int KEYCODE_PRINT = 323;
    public static final int KEYCODE_PROFILE_SWITCH = 288;
    public static final int KEYCODE_PROG_BLUE = 186;
    public static final int KEYCODE_PROG_GREEN = 184;
    public static final int KEYCODE_PROG_RED = 183;
    public static final int KEYCODE_PROG_YELLOW = 185;
    public static final int KEYCODE_RECENT_APPS = 312;
    public static final int KEYCODE_REFRESH = 285;
    public static final int KEYCODE_RO = 217;
    public static final int KEYCODE_SCREENSHOT = 318;
    public static final int KEYCODE_SLEEP = 223;
    public static final int KEYCODE_SOFT_SLEEP = 276;
    public static final int KEYCODE_STB_INPUT = 180;
    public static final int KEYCODE_STB_POWER = 179;
    public static final int KEYCODE_STEM_1 = 265;
    public static final int KEYCODE_STEM_2 = 266;
    public static final int KEYCODE_STEM_3 = 267;
    public static final int KEYCODE_STEM_PRIMARY = 264;
    public static final int KEYCODE_STYLUS_BUTTON_PRIMARY = 308;
    public static final int KEYCODE_STYLUS_BUTTON_SECONDARY = 309;
    public static final int KEYCODE_STYLUS_BUTTON_TAIL = 311;
    public static final int KEYCODE_STYLUS_BUTTON_TERTIARY = 310;
    public static final int KEYCODE_SYSTEM_NAVIGATION_DOWN = 281;
    public static final int KEYCODE_SYSTEM_NAVIGATION_LEFT = 282;
    public static final int KEYCODE_SYSTEM_NAVIGATION_RIGHT = 283;
    public static final int KEYCODE_SYSTEM_NAVIGATION_UP = 280;
    public static final int KEYCODE_THUMBS_DOWN = 287;
    public static final int KEYCODE_THUMBS_UP = 286;
    public static final int KEYCODE_TV = 170;
    public static final int KEYCODE_TV_ANTENNA_CABLE = 242;
    public static final int KEYCODE_TV_AUDIO_DESCRIPTION = 252;
    public static final int KEYCODE_TV_AUDIO_DESCRIPTION_MIX_DOWN = 254;
    public static final int KEYCODE_TV_AUDIO_DESCRIPTION_MIX_UP = 253;
    public static final int KEYCODE_TV_CONTENTS_MENU = 256;
    public static final int KEYCODE_TV_DATA_SERVICE = 230;
    public static final int KEYCODE_TV_INPUT = 178;
    public static final int KEYCODE_TV_INPUT_COMPONENT_1 = 249;
    public static final int KEYCODE_TV_INPUT_COMPONENT_2 = 250;
    public static final int KEYCODE_TV_INPUT_COMPOSITE_1 = 247;
    public static final int KEYCODE_TV_INPUT_COMPOSITE_2 = 248;
    public static final int KEYCODE_TV_INPUT_HDMI_1 = 243;
    public static final int KEYCODE_TV_INPUT_HDMI_2 = 244;
    public static final int KEYCODE_TV_INPUT_HDMI_3 = 245;
    public static final int KEYCODE_TV_INPUT_HDMI_4 = 246;
    public static final int KEYCODE_TV_INPUT_VGA_1 = 251;
    public static final int KEYCODE_TV_MEDIA_CONTEXT_MENU = 257;
    public static final int KEYCODE_TV_NETWORK = 241;
    public static final int KEYCODE_TV_NUMBER_ENTRY = 234;
    public static final int KEYCODE_TV_POWER = 177;
    public static final int KEYCODE_TV_RADIO_SERVICE = 232;
    public static final int KEYCODE_TV_SATELLITE = 237;
    public static final int KEYCODE_TV_SATELLITE_BS = 238;
    public static final int KEYCODE_TV_SATELLITE_CS = 239;
    public static final int KEYCODE_TV_SATELLITE_SERVICE = 240;
    public static final int KEYCODE_TV_TELETEXT = 233;
    public static final int KEYCODE_TV_TERRESTRIAL_ANALOG = 235;
    public static final int KEYCODE_TV_TERRESTRIAL_DIGITAL = 236;
    public static final int KEYCODE_TV_TIMER_PROGRAMMING = 258;
    public static final int KEYCODE_TV_ZOOM_MODE = 255;
    public static final int KEYCODE_VIDEO_APP_1 = 289;
    public static final int KEYCODE_VIDEO_APP_2 = 290;
    public static final int KEYCODE_VIDEO_APP_3 = 291;
    public static final int KEYCODE_VIDEO_APP_4 = 292;
    public static final int KEYCODE_VIDEO_APP_5 = 293;
    public static final int KEYCODE_VIDEO_APP_6 = 294;
    public static final int KEYCODE_VIDEO_APP_7 = 295;
    public static final int KEYCODE_VIDEO_APP_8 = 296;
    public static final int KEYCODE_VOICE_ASSIST = 231;
    public static final int KEYCODE_WAKEUP = 224;
    public static final int KEYCODE_WINDOW = 171;
    public static final int KEYCODE_YEN = 216;
    public static final int KEYCODE_ZENKAKU_HANKAKU = 211;
    public static final int KEYCODE_ZOOM_IN = 168;
    public static final int KEYCODE_ZOOM_OUT = 169;
    public static final int LAST_KEYCODE = 337;
    public static final int MAX_KEYCODE = 84;
    public static final int META_ALT_LOCKED = 512;
    public static final int META_CAP_LOCKED = 256;
    public static final int META_SELECTING = 2048;
    public static final int META_SYM_LOCKED = 1024;
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static KeyEvent createFromParcelBody(Parcel in) {
        Object value = in.readValue(null);
        if (!(value instanceof KeyEvent)) throw new BadParcelableException("Missing KeyEvent data");
        reportRestoredFromParcel();
        return new KeyEvent((KeyEvent) value);
    }
    public static boolean isVisibleBackgroundUserAllowedKey(int p0) { return false; }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(PARCEL_TOKEN_KEY_EVENT);
        out.writeValue(new KeyEvent(this));
    }
    // ---- end of generated members
}
