package android.view;

import android.os.BadParcelableException;
import android.os.Parcel;
import android.os.Parcelable;

/** A pointer event from the driver or from an application. */
public final class MotionEvent extends InputEvent {
    public static final int ACTION_DOWN = 0, ACTION_UP = 1, ACTION_MOVE = 2, ACTION_CANCEL = 3, ACTION_OUTSIDE = 4, ACTION_POINTER_DOWN = 5,
        ACTION_POINTER_UP = 6, ACTION_HOVER_MOVE = 7, ACTION_SCROLL = 8, ACTION_HOVER_ENTER = 9, ACTION_HOVER_EXIT = 10, ACTION_BUTTON_PRESS = 11,
        ACTION_BUTTON_RELEASE = 12, ACTION_MASK = 0xff, ACTION_POINTER_INDEX_MASK = 0xff00, ACTION_POINTER_INDEX_SHIFT = 8, ACTION_POINTER_ID_MASK = 0xff00,
        ACTION_POINTER_ID_SHIFT = 8, ACTION_POINTER_1_DOWN = 5, ACTION_POINTER_2_DOWN = 0x105, ACTION_POINTER_1_UP = 6, ACTION_POINTER_2_UP = 0x106;
    public static final int AXIS_X = 0, AXIS_Y = 1, AXIS_PRESSURE = 2, AXIS_SIZE = 3, AXIS_VSCROLL = 9, AXIS_HSCROLL = 10, AXIS_Z = 11, AXIS_RX = 12,
        AXIS_RY = 13, AXIS_RZ = 14, AXIS_HAT_X = 15, AXIS_HAT_Y = 16, AXIS_LTRIGGER = 17, AXIS_RTRIGGER = 18, AXIS_GAS = 22, AXIS_BRAKE = 23;
    public static final int BUTTON_PRIMARY = 1, BUTTON_SECONDARY = 2, BUTTON_TERTIARY = 4, BUTTON_BACK = 8, BUTTON_FORWARD = 16;
    public static final int TOOL_TYPE_UNKNOWN = 0, TOOL_TYPE_FINGER = 1, TOOL_TYPE_STYLUS = 2, TOOL_TYPE_MOUSE = 3;
    public static final int EDGE_TOP = 1, EDGE_BOTTOM = 2, EDGE_LEFT = 4, EDGE_RIGHT = 8, FLAG_WINDOW_IS_OBSCURED = 1;

    private int action, count, source = InputDevice.SOURCE_TOUCHSCREEN, buttonState, flags, edgeFlags, metaState;
    private int deviceId = 1, displayId, classification, actionButton;
    private float xPrecision = 1f, yPrecision = 1f;
    private int[] ids;
    private int[] tools;
    // Internal coordinate records are never mutated after publication, so copies and history can share them.
    private PointerCoords[] axes, haxes;
    private float[] xs, ys;             /* in the receiving view's coordinates */
    private float[] rxs, rys;           /* on the screen */
    private boolean sharedRaw;
    private long downTime, eventTime;
    /*
     * The samples a batched move gathered before its current one, oldest first (getHistorySize, getHistorical*): hcount of
     * them, each `count` pointers wide (hxs[sample * count + pointer]), in the receiving view's coordinates and on the
     * screen, and their times. Megler's driver batches the moves that come between two frames into one event, as Android
     * does (megler.AppRunner.touch), and VelocityTracker reads every sample. At most MAX_HISTORY, the oldest dropped.
     */
    private static final int MAX_HISTORY = 256;
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_FACTORY = new java.util.concurrent.atomic.AtomicBoolean();
    private int hcount;
    private long[] htimes;
    private float[] hxs, hys, hrxs, hrys;

    private MotionEvent() {}
    /** Megler's driver: a whole event at once, in screen coordinates. */
    public static MotionEvent meglerObtain(long downTime, long eventTime, int action, int count, int[] ids, float[] xs, float[] ys) {
        MotionEvent e = new MotionEvent();
        e.downTime = downTime; e.eventTime = eventTime; e.action = action; e.count = count; e.ids = ids; e.xs = xs; e.ys = ys;
        e.rxs = xs.clone(); e.rys = ys.clone();
        return e;
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, float x, float y, int metaState) {
        return obtain(downTime, eventTime, action, x, y, 1f, 1f, metaState, 1f, 1f, 0, 0);
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, float x, float y, float pressure, float size, int metaState, float xPrecision, float yPrecision, int deviceId, int edgeFlags) {
        return obtain(downTime, eventTime, action, x, y, pressure, size, metaState, xPrecision, yPrecision,
                deviceId, edgeFlags, InputDevice.SOURCE_UNKNOWN, 0);
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, float x, float y, float pressure, float size,
            int metaState, float xPrecision, float yPrecision, int deviceId, int edgeFlags, int source, int displayId) {
        PointerProperties props = new PointerProperties();
        props.id = 0;
        PointerCoords coords = new PointerCoords();
        coords.x = x; coords.y = y; coords.pressure = pressure; coords.size = size;
        return obtain(downTime, eventTime, action, 1, new PointerProperties[] { props }, new PointerCoords[] { coords },
                metaState, 0, xPrecision, yPrecision, deviceId, edgeFlags, source, displayId, 0, CLASSIFICATION_NONE);
    }
    @Deprecated public static MotionEvent obtain(long downTime, long eventTime, int action, int pointerCount,
            float x, float y, float pressure, float size, int metaState, float xPrecision, float yPrecision, int deviceId, int edgeFlags) {
        return obtain(downTime, eventTime, action, x, y, pressure, size, metaState, xPrecision, yPrecision, deviceId, edgeFlags);
    }
    @Deprecated public static MotionEvent obtain(long downTime, long eventTime, int action, int pointerCount,
            int[] ids, PointerCoords[] coords, int metaState, float xPrecision, float yPrecision, int deviceId, int edgeFlags,
            int source, int flags) {
        if (pointerCount < 1 || ids == null || ids.length < pointerCount)
            throw new IllegalArgumentException("Invalid MotionEvent pointer IDs");
        PointerProperties[] props = PointerProperties.createArray(pointerCount);
        for (int i = 0; i < pointerCount; i++) {
            props[i].id = ids[i]; props[i].toolType = TOOL_TYPE_FINGER;
        }
        return obtain(downTime, eventTime, action, pointerCount, props, coords, metaState, 0, xPrecision, yPrecision,
                deviceId, edgeFlags, source, flags);
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, int pointerCount, PointerProperties[] props, PointerCoords[] coords, int metaState, int buttonState, float xPrecision, float yPrecision, int deviceId, int edgeFlags, int source, int flags) {
        return obtain(downTime, eventTime, action, pointerCount, props, coords, metaState, buttonState, xPrecision, yPrecision,
                deviceId, edgeFlags, source, 0, flags, CLASSIFICATION_NONE);
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, int pointerCount,
            PointerProperties[] props, PointerCoords[] coords, int metaState, int buttonState, float xPrecision, float yPrecision,
            int deviceId, int edgeFlags, int source, int displayId, int flags) {
        return obtain(downTime, eventTime, action, pointerCount, props, coords, metaState, buttonState, xPrecision, yPrecision,
                deviceId, edgeFlags, source, displayId, flags, CLASSIFICATION_NONE);
    }
    public static MotionEvent obtain(long downTime, long eventTime, int action, int pointerCount,
            PointerProperties[] props, PointerCoords[] coords, int metaState, int buttonState, float xPrecision, float yPrecision,
            int deviceId, int edgeFlags, int source, int displayId, int flags, int classification) {
        if (pointerCount < 1 || props == null || coords == null || props.length < pointerCount || coords.length < pointerCount)
            throw new IllegalArgumentException("Invalid MotionEvent pointer arrays");
        int[] ids = new int[pointerCount]; float[] x = new float[pointerCount], y = new float[pointerCount];
        int[] tools = new int[pointerCount];
        PointerCoords[] axes = new PointerCoords[pointerCount];
        for (int i = 0; i < pointerCount; i++) {
            if (props[i] == null || coords[i] == null) throw new IllegalArgumentException("Missing MotionEvent pointer at " + i);
            ids[i] = props[i].id; tools[i] = props[i].toolType; x[i] = coords[i].x; y[i] = coords[i].y;
            axes[i] = new PointerCoords(coords[i]);
        }
        MotionEvent e = meglerObtain(downTime, eventTime, action, pointerCount, ids, x, y);
        e.source = source; e.buttonState = buttonState; e.metaState = metaState; e.flags = flags;
        e.deviceId = deviceId; e.edgeFlags = edgeFlags; e.displayId = displayId; e.classification = classification;
        e.xPrecision = xPrecision; e.yPrecision = yPrecision; e.tools = tools; e.axes = axes;
        if (REPORTED_FACTORY.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL input: created a pointer event with Android metadata");
        return e;
    }
    public static MotionEvent obtain(MotionEvent o) {
        MotionEvent e = obtainNoHistory(o);
        if (o.hcount > 0) {
            int n = o.hcount * o.count;
            e.hcount = o.hcount;
            e.htimes = java.util.Arrays.copyOf(o.htimes, o.hcount);
            e.hxs = java.util.Arrays.copyOf(o.hxs, n); e.hys = java.util.Arrays.copyOf(o.hys, n);
            e.hrxs = java.util.Arrays.copyOf(o.hrxs, n); e.hrys = java.util.Arrays.copyOf(o.hrys, n);
            if (o.haxes != null) e.haxes = java.util.Arrays.copyOf(o.haxes, n);
        }
        return e;
    }
    public static MotionEvent obtainNoHistory(MotionEvent o) {
        MotionEvent e = new MotionEvent();
        e.copyState(o);
        e.count = o.count; e.ids = o.ids.clone(); e.xs = o.xs.clone(); e.ys = o.ys.clone();
        e.rxs = o.rxs.clone(); e.rys = o.rys.clone();
        e.tools = o.tools; e.axes = o.axes == null ? null : o.axes.clone();
        return e;
    }
    private void copyState(MotionEvent o) {
        downTime = o.downTime; eventTime = o.eventTime; action = o.action;
        source = o.source; buttonState = o.buttonState; flags = o.flags; metaState = o.metaState;
        edgeFlags = o.edgeFlags; deviceId = o.deviceId; displayId = o.displayId; classification = o.classification;
        actionButton = o.actionButton; xPrecision = o.xPrecision; yPrecision = o.yPrecision;
    }
    public final MotionEvent copy() { return obtain(this); }
    public final void recycle() {}
    public final int getAction() { return action; }
    public final int getActionMasked() { return action & ACTION_MASK; }
    public final int getActionIndex() { return (action & ACTION_POINTER_INDEX_MASK) >> ACTION_POINTER_INDEX_SHIFT; }
    public final void setAction(int a) { action = a; }
    public final int getPointerCount() { return count; }
    public final int getPointerId(int i) { return ids[i]; }
    public int getPointerIdBits() {
        int bits = 0;
        for (int i = 0; i < count; i++) bits |= 1 << ids[i];
        return bits;
    }
    public final int findPointerIndex(int id) { for (int i = 0; i < count; i++) if (ids[i] == id) return i; return -1; }
    public final float getX() { return xs[0]; }
    public final float getY() { return ys[0]; }
    public final float getX(int i) { return xs[i]; }
    public final float getY(int i) { return ys[i]; }
    public final float getRawX() { return rxs[0]; }
    public final float getRawY() { return rys[0]; }
    public float getRawX(int i) { return rxs[i]; }
    public float getRawY(int i) { return rys[i]; }
    public final float getPressure() { return getPressure(0); }
    public final float getPressure(int i) { return getAxisValue(AXIS_PRESSURE, i); }
    public final float getSize() { return getSize(0); }
    public final float getSize(int i) { return getAxisValue(AXIS_SIZE, i); }
    public final float getTouchMajor() { return getTouchMajor(0); }
    public final float getTouchMajor(int i) { return getAxisValue(AXIS_TOUCH_MAJOR, i); }
    public final float getTouchMinor() { return getTouchMinor(0); }
    public final float getTouchMinor(int i) { return getAxisValue(AXIS_TOUCH_MINOR, i); }
    public final float getToolMajor() { return getToolMajor(0); }
    public final float getToolMinor() { return getToolMinor(0); }
    public final float getOrientation() { return getOrientation(0); }
    public final float getOrientation(int i) { return getAxisValue(AXIS_ORIENTATION, i); }
    public final float getXPrecision() { return xPrecision; }
    public final float getYPrecision() { return yPrecision; }
    public final float getAxisValue(int axis) { return getAxisValue(axis, 0); }
    public final float getAxisValue(int axis, int i) {
        if (axis == AXIS_X) return getX(i);
        if (axis == AXIS_Y) return getY(i);
        PointerCoords.checkAxis(axis);
        return axis(axes == null ? null : axes[i], axis, false);
    }
    private float axis(PointerCoords coords, int axis, boolean historical) {
        if (coords != null) return coords.getAxisValue(axis);
        switch (axis) {
            case AXIS_PRESSURE: return historical || getActionMasked() != ACTION_UP ? 1f : 0f;
            case AXIS_SIZE: return 0.1f;
            case AXIS_TOUCH_MAJOR: case AXIS_TOUCH_MINOR: case AXIS_TOOL_MAJOR: case AXIS_TOOL_MINOR: return 10f;
            default: return 0f;
        }
    }
    private void copyCoords(PointerCoords coords, PointerCoords out, float x, float y, boolean historical) {
        if (coords != null) out.copyFrom(coords);
        else {
            out.clear();
            out.pressure = axis(null, AXIS_PRESSURE, historical); out.size = 0.1f;
            out.touchMajor = out.touchMinor = out.toolMajor = out.toolMinor = 10f;
        }
        out.x = x; out.y = y;
    }
    public final void getPointerCoords(int i, PointerCoords out) {
        copyCoords(axes == null ? null : axes[i], out, xs[i], ys[i], false);
    }
    public final void getPointerProperties(int i, PointerProperties out) { out.id = ids[i]; out.toolType = getToolType(i); }
    public final int getToolType(int i) { return tools == null ? TOOL_TYPE_FINGER : tools[i]; }
    public final int getButtonState() { return buttonState; }
    public final void setButtonState(int b) { buttonState = b; }
    public final int getActionButton() { return actionButton; }
    public final int getHistorySize() { return hcount; }
    public final float getHistoricalX(int h) { return getHistoricalX(0, h); }
    public final float getHistoricalY(int h) { return getHistoricalY(0, h); }
    /* (A sample out of range is the current one, as these were before there was a history: Android's throws.) */
    public final float getHistoricalX(int p, int h) { return h >= 0 && h < hcount ? hxs[h * count + p] : getX(p); }
    public final float getHistoricalY(int p, int h) { return h >= 0 && h < hcount ? hys[h * count + p] : getY(p); }
    public final float getHistoricalAxisValue(int axis, int p, int h) {
        if (axis == AXIS_X) return getHistoricalX(p, h);
        if (axis == AXIS_Y) return getHistoricalY(p, h);
        PointerCoords.checkAxis(axis);
        if (h < 0 || h >= hcount) return getAxisValue(axis, p);
        return axis(haxes == null ? null : haxes[h * count + p], axis, true);
    }
    public final float getHistoricalAxisValue(int axis, int h) { return getHistoricalAxisValue(axis, 0, h); }
    public final float getHistoricalPressure(int p, int h) { return getHistoricalAxisValue(AXIS_PRESSURE, p, h); }
    public final float getHistoricalPressure(int h) { return getHistoricalPressure(0, h); }
    public final long getHistoricalEventTime(int h) { return h >= 0 && h < hcount ? htimes[h] : eventTime; }
    public final long getHistoricalEventTimeNanos(int h) { return getHistoricalEventTime(h) * 1000000L; }
    public final void getHistoricalPointerCoords(int p, int h, PointerCoords out) {
        if (h < 0 || h >= hcount) getPointerCoords(p, out);
        else copyCoords(haxes == null ? null : haxes[h * count + p], out, getHistoricalX(p, h), getHistoricalY(p, h), true);
    }
    /* Megler: a sample's place on the screen, for VelocityTracker, which goes by the screen. */
    final float meglerHistoricalRawX(int p, int h) { return h >= 0 && h < hcount ? hrxs[h * count + p] : getRawX(p); }
    final float meglerHistoricalRawY(int p, int h) { return h >= 0 && h < hcount ? hrys[h * count + p] : getRawY(p); }

    /** Android's: the current sample into the history, and pointer 0 at (x, y) of this event's coordinates the current. */
    public final void addBatch(long eventTime, float x, float y, float pressure, float size, int metaState) {
        saveSample();
        detachRaw();
        float dx = rxs[0] - xs[0], dy = rys[0] - ys[0];
        xs[0] = x; ys[0] = y; rxs[0] = x + dx; rys[0] = y + dy;
        PointerCoords coords = new PointerCoords();
        copyCoords(axes == null ? null : axes[0], coords, x, y, false);
        coords.pressure = pressure; coords.size = size;
        if (axes == null) axes = new PointerCoords[count];
        axes[0] = coords;
        this.eventTime = eventTime;
        this.metaState |= metaState;
    }
    /** Android's: the current sample into the history, and every pointer where `coords` says the current. */
    public final void addBatch(long eventTime, PointerCoords[] coords, int metaState) {
        if (coords == null || coords.length < count) throw new IllegalArgumentException("Invalid MotionEvent batch coordinates");
        PointerCoords[] next = new PointerCoords[count];
        for (int i = 0; i < count; i++) {
            if (coords[i] == null) throw new IllegalArgumentException("Missing MotionEvent batch pointer at " + i);
            next[i] = new PointerCoords(coords[i]);
        }
        saveSample();
        detachRaw();
        for (int i = 0; i < count; i++) {
            float dx = rxs[i] - xs[i], dy = rys[i] - ys[i];
            xs[i] = next[i].x; ys[i] = next[i].y; rxs[i] = xs[i] + dx; rys[i] = ys[i] + dy;
        }
        axes = next;
        this.eventTime = eventTime;
        this.metaState |= metaState;
    }
    /** Android's: another move of the same pointers, its samples after this one's; false (nothing added) for anything else. */
    public final boolean addBatch(MotionEvent e) {
        if (e == null || e == this || (action != ACTION_MOVE && action != ACTION_HOVER_MOVE)
                || e.action != action || e.count != count || e.source != source || e.deviceId != deviceId
                || e.displayId != displayId || e.flags != flags || e.classification != classification) return false;
        for (int i = 0; i < count; i++) if (e.ids[i] != ids[i] || e.getToolType(i) != getToolType(i)) return false;
        for (int h = 0; h < e.hcount; h++) {
            int offset = h * count;
            addSample(e.htimes[h], e.hrxs, e.hrys, offset);
            axes = e.haxes == null ? null : java.util.Arrays.copyOfRange(e.haxes, offset, offset + count);
        }
        addSample(e.eventTime, e.rxs, e.rys, 0);
        axes = e.axes == null ? null : e.axes.clone();
        metaState |= e.metaState;
        return true;
    }
    /** Megler's driver: one more sample of a batched move, its pointers -- the same ones, in the same order -- at (sx, sy) on the screen. */
    public final void meglerAddSample(long eventTime, float[] sx, float[] sy) { addSample(eventTime, sx, sy, 0); }
    /** Megler's driver: whether this event's pointers are the first n of `pointerIds`, in that order. */
    public final boolean meglerSamePointers(int[] pointerIds, int n) {
        if (n != count) return false;
        for (int i = 0; i < n; i++) if (ids[i] != pointerIds[i]) return false;
        return true;
    }
    /*
     * Save the current sample before updating coordinates, without temporary pointer arrays.
     */
    private void saveSample() {
        int n = count;
        if (hcount == MAX_HISTORY) {
            System.arraycopy(htimes, 1, htimes, 0, hcount - 1);
            System.arraycopy(hxs, n, hxs, 0, (hcount - 1) * n); System.arraycopy(hys, n, hys, 0, (hcount - 1) * n);
            System.arraycopy(hrxs, n, hrxs, 0, (hcount - 1) * n); System.arraycopy(hrys, n, hrys, 0, (hcount - 1) * n);
            if (haxes != null) System.arraycopy(haxes, n, haxes, 0, (hcount - 1) * n);
            hcount--;
        }
        if (htimes == null || hcount == htimes.length) {
            int cap = htimes == null ? 4 : Math.min(MAX_HISTORY, htimes.length * 2);
            htimes = htimes == null ? new long[cap] : java.util.Arrays.copyOf(htimes, cap);
            hxs = hxs == null ? new float[cap * n] : java.util.Arrays.copyOf(hxs, cap * n);
            hys = hys == null ? new float[cap * n] : java.util.Arrays.copyOf(hys, cap * n);
            hrxs = hrxs == null ? new float[cap * n] : java.util.Arrays.copyOf(hrxs, cap * n);
            hrys = hrys == null ? new float[cap * n] : java.util.Arrays.copyOf(hrys, cap * n);
            if (haxes != null) haxes = java.util.Arrays.copyOf(haxes, cap * n);
        }
        int at = hcount * n;
        htimes[hcount] = eventTime;
        System.arraycopy(xs, 0, hxs, at, n); System.arraycopy(ys, 0, hys, at, n);
        System.arraycopy(rxs, 0, hrxs, at, n); System.arraycopy(rys, 0, hrys, at, n);
        if (axes != null) {
            if (haxes == null) haxes = new PointerCoords[htimes.length * n];
            System.arraycopy(axes, 0, haxes, at, n);
        } else if (haxes != null) java.util.Arrays.fill(haxes, at, at + n, null);
        hcount++;
    }
    private void addSample(long t, float[] nx, float[] ny, int offset) {
        saveSample();
        detachRaw();
        int n = count;
        for (int i = 0; i < n; i++) {
            float dx = rxs[i] - xs[i], dy = rys[i] - ys[i];
            rxs[i] = nx[offset + i]; rys[i] = ny[offset + i]; xs[i] = nx[offset + i] - dx; ys[i] = ny[offset + i] - dy;
        }
        eventTime = t;
    }
    private void detachRaw() {
        if (sharedRaw) {
            rxs = rxs.clone(); rys = rys.clone();
            sharedRaw = false;
        }
    }
    public final long getDownTime() { return downTime; }
    public final void setDownTime(long t) { downTime = t; }
    public final long getEventTime() { return eventTime; }
    public final long getEventTimeNanos() { return eventTime * 1000000L; }
    public final int getSource() { return source; }
    public final void setSource(int s) { source = s; }
    public final boolean isFromSource(int s) { return (source & s) == s; }
    public final int getMetaState() { return metaState; }
    public final int getFlags() { return flags; }
    public final int getEdgeFlags() { return edgeFlags; }
    public final void setEdgeFlags(int f) { edgeFlags = f; }
    public final int getDeviceId() { return deviceId; }
    public final InputDevice getDevice() { return InputDevice.getDevice(deviceId); }
    public final int getDisplayId() { return displayId; }
    public final void offsetLocation(float dx, float dy) {
        if (dx == 0 && dy == 0) return;
        for (int i = 0; i < count; i++) { xs[i] += dx; ys[i] += dy; }
        for (int i = 0, n = hcount * count; i < n; i++) { hxs[i] += dx; hys[i] += dy; }
    }
    public final void setLocation(float x, float y) { offsetLocation(x - xs[0], y - ys[0]); }
    public final void transform(android.graphics.Matrix m) {
        float[] p = new float[2];
        for (int i = 0; i < count; i++) { p[0] = xs[i]; p[1] = ys[i]; m.mapPoints(p); xs[i] = p[0]; ys[i] = p[1]; }
        for (int i = 0, n = hcount * count; i < n; i++) { p[0] = hxs[i]; p[1] = hys[i]; m.mapPoints(p); hxs[i] = p[0]; hys[i] = p[1]; }
    }
    public final void applyTransform(android.graphics.Matrix m) { transform(m); }
    /** Megler: a game controller's sticks, triggers and hat (megler.AppRunner): ACTION_MOVE of SOURCE_JOYSTICK from `deviceId`. */
    public static MotionEvent meglerJoystick(int deviceId, int[] axisIds, float[] values, int n) {
        long t = android.os.SystemClock.uptimeMillis();
        PointerProperties props = new PointerProperties();
        props.id = 0;
        props.toolType = TOOL_TYPE_UNKNOWN;
        PointerCoords coords = new PointerCoords();
        for (int i = 0; i < n; i++) coords.setAxisValue(axisIds[i], values[i]);
        return obtain(t, t, ACTION_MOVE, 1, new PointerProperties[] { props }, new PointerCoords[] { coords },
                0, 0, 1f, 1f, deviceId, 0, InputDevice.SOURCE_JOYSTICK, 0);
    }
    /** Megler: a mouse wheel or trackpad scroll. */
    public static MotionEvent meglerScroll(float x, float y, float v, float h) {
        return meglerScroll(android.os.SystemClock.uptimeMillis(), x, y, v, h, 0);
    }
    public static MotionEvent meglerScroll(long time, float x, float y, float v, float h, int metaState) {
        return meglerMouse(time, ACTION_SCROLL, x, y, v, h, metaState);
    }

    public static MotionEvent meglerHover(long time, int action, float x, float y, int metaState) {
        return meglerMouse(time, action, x, y, 0, 0, metaState);
    }

    public static MotionEvent meglerMouseButtons(long downTime, long eventTime, int action, float x, float y,
            int buttonState, int actionButton, int metaState) {
        PointerProperties props = new PointerProperties();
        props.id = 0;
        props.toolType = TOOL_TYPE_MOUSE;
        PointerCoords coords = new PointerCoords();
        coords.x = x;
        coords.y = y;
        coords.pressure = buttonState == 0 ? 0f : 1f;
        coords.size = 0.1f;
        MotionEvent event = obtain(downTime, eventTime, action, 1, new PointerProperties[] { props },
                new PointerCoords[] { coords }, metaState, buttonState, 1f, 1f, 0, 0,
                InputDevice.SOURCE_MOUSE, 0);
        event.setActionButton(actionButton);
        return event;
    }

    private static MotionEvent meglerMouse(long time, int action, float x, float y, float v, float h, int metaState) {
        PointerProperties props = new PointerProperties();
        props.id = 0; props.toolType = TOOL_TYPE_MOUSE;
        PointerCoords coords = new PointerCoords();
        coords.x = x; coords.y = y;
        if (action == ACTION_SCROLL) {
            coords.pressure = 1f; coords.size = 0.1f;
            coords.setAxisValue(AXIS_VSCROLL, v); coords.setAxisValue(AXIS_HSCROLL, h);
        }
        return obtain(time, time, action, 1, new PointerProperties[] { props }, new PointerCoords[] { coords },
                metaState, 0, 1f, 1f, 0, 0, InputDevice.SOURCE_MOUSE, 0);
    }
    /** A copy holding only the pointers in idBits, its action recast for them (ViewGroup's split touches). */
    public final MotionEvent split(int idBits) {
        int n = 0;
        for (int i = 0; i < count; i++) if ((idBits & (1 << ids[i])) != 0) n++;
        MotionEvent e = new MotionEvent();
        e.copyState(this);
        e.count = n; e.ids = new int[n]; e.xs = new float[n]; e.ys = new float[n];
        if (tools != null) e.tools = new int[n];
        if (axes != null) e.axes = new PointerCoords[n];
        boolean all = n == count && n > 0;
        if (all) {
            // Screen coordinates are unchanged by dispatch; detach if either event later batches input.
            e.rxs = rxs; e.rys = rys; e.sharedRaw = sharedRaw = true;
        } else { e.rxs = new float[n]; e.rys = new float[n]; }
        int k = 0, newIndex = -1, am = getActionMasked(), ai = getActionIndex();
        for (int i = 0; i < count; i++) if ((idBits & (1 << ids[i])) != 0) {
            if (i == ai) newIndex = k;
            e.ids[k] = ids[i]; e.xs[k] = xs[i]; e.ys[k] = ys[i];
            if (!all) { e.rxs[k] = rxs[i]; e.rys[k] = rys[i]; }
            if (e.tools != null) e.tools[k] = tools[i];
            if (e.axes != null) e.axes[k] = axes[i];
            k++;
        }
        if (hcount > 0 && n > 0) {
            e.hcount = hcount;
            e.htimes = java.util.Arrays.copyOf(htimes, hcount);
            e.hxs = new float[hcount * n]; e.hys = new float[hcount * n]; e.hrxs = new float[hcount * n]; e.hrys = new float[hcount * n];
            if (haxes != null) e.haxes = new PointerCoords[hcount * n];
            for (int h = 0; h < hcount; h++) {
                int j = 0;
                for (int i = 0; i < count; i++) if ((idBits & (1 << ids[i])) != 0) {
                    e.hxs[h * n + j] = hxs[h * count + i]; e.hys[h * n + j] = hys[h * count + i];
                    if (e.haxes != null) e.haxes[h * n + j] = haxes[h * count + i];
                    e.hrxs[h * n + j] = hrxs[h * count + i]; e.hrys[h * n + j] = hrys[h * count + i]; j++;
                }
            }
        }
        if (am == ACTION_POINTER_DOWN || am == ACTION_POINTER_UP) {
            if (newIndex < 0) e.action = ACTION_MOVE;
            else if (n == 1) e.action = am == ACTION_POINTER_DOWN ? ACTION_DOWN : ACTION_UP;
            else e.action = am | (newIndex << ACTION_POINTER_INDEX_SHIFT);
        }
        return e;
    }
    public final boolean isButtonPressed(int b) { return b != 0 && (buttonState & b) == b; }
    public static String actionToString(int a) {
        switch (a & ACTION_MASK) { case ACTION_DOWN: return "ACTION_DOWN"; case ACTION_UP: return "ACTION_UP"; case ACTION_MOVE: return "ACTION_MOVE"; case ACTION_CANCEL: return "ACTION_CANCEL";
        case ACTION_POINTER_DOWN: return "ACTION_POINTER_DOWN(" + ((a & ACTION_POINTER_INDEX_MASK) >> 8) + ")"; case ACTION_POINTER_UP: return "ACTION_POINTER_UP(" + ((a & ACTION_POINTER_INDEX_MASK) >> 8) + ")"; }
        return Integer.toString(a);
    }
    @Override public String toString() { return "MotionEvent { action=" + actionToString(action) + ", x=" + xs[0] + ", y=" + ys[0] + ", pointers=" + count + " }"; }
    public static final class PointerCoords {
        public float x, y, pressure, size, touchMajor, touchMinor, toolMajor, toolMinor, orientation;
        private static final int AXIS_COUNT = 64;
        private float[] otherAxes;
        public PointerCoords() {}
        public PointerCoords(PointerCoords o) { copyFrom(o); }
        public void copyFrom(PointerCoords o) {
            x = o.x; y = o.y; pressure = o.pressure; size = o.size;
            touchMajor = o.touchMajor; touchMinor = o.touchMinor; toolMajor = o.toolMajor; toolMinor = o.toolMinor;
            orientation = o.orientation; relativeX = o.relativeX; relativeY = o.relativeY; isResampled = o.isResampled;
            otherAxes = o.otherAxes == null ? null : o.otherAxes.clone();
        }
        public void clear() {
            x = y = pressure = size = touchMajor = touchMinor = toolMajor = toolMinor = orientation = relativeX = relativeY = 0;
            otherAxes = null;
            isResampled = false;
        }
        public float getAxisValue(int a) {
            switch (a) {
                case AXIS_X: return x;
                case AXIS_Y: return y;
                case AXIS_PRESSURE: return pressure;
                case AXIS_SIZE: return size;
                case AXIS_TOUCH_MAJOR: return touchMajor;
                case AXIS_TOUCH_MINOR: return touchMinor;
                case AXIS_TOOL_MAJOR: return toolMajor;
                case AXIS_TOOL_MINOR: return toolMinor;
                case AXIS_ORIENTATION: return orientation;
                case AXIS_RELATIVE_X: return relativeX;
                case AXIS_RELATIVE_Y: return relativeY;
                default:
                    checkAxis(a);
                    return otherAxes == null ? 0f : otherAxes[a];
            }
        }
        public void setAxisValue(int a, float v) {
            switch (a) {
                case AXIS_X: x = v; break;
                case AXIS_Y: y = v; break;
                case AXIS_PRESSURE: pressure = v; break;
                case AXIS_SIZE: size = v; break;
                case AXIS_TOUCH_MAJOR: touchMajor = v; break;
                case AXIS_TOUCH_MINOR: touchMinor = v; break;
                case AXIS_TOOL_MAJOR: toolMajor = v; break;
                case AXIS_TOOL_MINOR: toolMinor = v; break;
                case AXIS_ORIENTATION: orientation = v; break;
                case AXIS_RELATIVE_X: relativeX = v; break;
                case AXIS_RELATIVE_Y: relativeY = v; break;
                default:
                    checkAxis(a);
                    if (otherAxes == null) otherAxes = new float[AXIS_COUNT];
                    otherAxes[a] = v;
            }
        }
        private static void checkAxis(int axis) {
            if (axis < 0 || axis >= AXIS_COUNT) throw new IllegalArgumentException("Invalid MotionEvent axis: " + axis);
        }
        // ---- generated by tools/compat/fillmembers.py (PointerCoords): the platform's members this class does not write (signatures only)
        public boolean isResampled;
        public float relativeX;
        public float relativeY;
        public static PointerCoords[] createArray(int size) {
            PointerCoords[] values = new PointerCoords[size];
            for (int i = 0; i < size; i++) values[i] = new PointerCoords();
            return values;
        }
        public boolean isResampled() { return isResampled; }
        // ---- end of generated members (PointerCoords)
    }
    public static final class PointerProperties {
        public int id = INVALID_POINTER_ID, toolType;
        public PointerProperties() {}
        public PointerProperties(PointerProperties o) { copyFrom(o); }
        public void copyFrom(PointerProperties o) { id = o.id; toolType = o.toolType; }
        public void clear() { id = -1; toolType = 0; }
        // ---- generated by tools/compat/fillmembers.py (PointerProperties): the platform's members this class does not write (signatures only)
        public static PointerProperties[] createArray(int size) {
            PointerProperties[] values = new PointerProperties[size];
            for (int i = 0; i < size; i++) values[i] = new PointerProperties();
            return values;
        }
        // ---- end of generated members (PointerProperties)
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int ACTION_POINTER_3_DOWN = 517;
    public static final int ACTION_POINTER_3_UP = 518;
    public static final int AXIS_DISTANCE = 24;
    public static final int AXIS_GENERIC_1 = 32;
    public static final int AXIS_GENERIC_10 = 41;
    public static final int AXIS_GENERIC_11 = 42;
    public static final int AXIS_GENERIC_12 = 43;
    public static final int AXIS_GENERIC_13 = 44;
    public static final int AXIS_GENERIC_14 = 45;
    public static final int AXIS_GENERIC_15 = 46;
    public static final int AXIS_GENERIC_16 = 47;
    public static final int AXIS_GENERIC_2 = 33;
    public static final int AXIS_GENERIC_3 = 34;
    public static final int AXIS_GENERIC_4 = 35;
    public static final int AXIS_GENERIC_5 = 36;
    public static final int AXIS_GENERIC_6 = 37;
    public static final int AXIS_GENERIC_7 = 38;
    public static final int AXIS_GENERIC_8 = 39;
    public static final int AXIS_GENERIC_9 = 40;
    public static final int AXIS_GESTURE_PINCH_SCALE_FACTOR = 52;
    public static final int AXIS_GESTURE_SCROLL_X_DISTANCE = 50;
    public static final int AXIS_GESTURE_SCROLL_Y_DISTANCE = 51;
    public static final int AXIS_GESTURE_SWIPE_FINGER_COUNT = 53;
    public static final int AXIS_GESTURE_X_OFFSET = 48;
    public static final int AXIS_GESTURE_Y_OFFSET = 49;
    public static final int AXIS_ORIENTATION = 8;
    public static final int AXIS_RELATIVE_X = 27;
    public static final int AXIS_RELATIVE_Y = 28;
    public static final int AXIS_RUDDER = 20;
    public static final int AXIS_SCROLL = 26;
    public static final int AXIS_THROTTLE = 19;
    public static final int AXIS_TILT = 25;
    public static final int AXIS_TOOL_MAJOR = 6;
    public static final int AXIS_TOOL_MINOR = 7;
    public static final int AXIS_TOUCH_MAJOR = 4;
    public static final int AXIS_TOUCH_MINOR = 5;
    public static final int AXIS_WHEEL = 21;
    public static final int BUTTON_STYLUS_PRIMARY = 32;
    public static final int BUTTON_STYLUS_SECONDARY = 64;
    public static final int CLASSIFICATION_AMBIGUOUS_GESTURE = 1;
    public static final int CLASSIFICATION_DEEP_PRESS = 2;
    public static final int CLASSIFICATION_MULTI_FINGER_SWIPE = 4;
    public static final int CLASSIFICATION_NONE = 0;
    public static final int CLASSIFICATION_PINCH = 5;
    public static final int CLASSIFICATION_TWO_FINGER_SWIPE = 3;
    public static final Parcelable.Creator<MotionEvent> CREATOR = new Parcelable.Creator<MotionEvent>() {
        @Override public MotionEvent createFromParcel(Parcel in) {
            if (in.readInt() != PARCEL_TOKEN_MOTION_EVENT) throw new BadParcelableException("Expected a MotionEvent");
            return createFromParcelBody(in);
        }
        @Override public MotionEvent[] newArray(int size) { return new MotionEvent[size]; }
    };
    public static final int FLAG_CANCELED = 32;
    public static final int FLAG_HOVER_EXIT_PENDING = 4;
    public static final int FLAG_INJECTED_FROM_ACCESSIBILITY_TOOL = 4096;
    public static final int FLAG_IS_ACCESSIBILITY_EVENT = 2048;
    public static final int FLAG_IS_GENERATED_GESTURE = 8;
    public static final int FLAG_NO_FOCUS_CHANGE = 64;
    public static final int FLAG_SUPPORTS_DIRECTIONAL_ORIENTATION = 256;
    public static final int FLAG_SUPPORTS_ORIENTATION = 128;
    public static final int FLAG_TAINTED = -2147483648;
    public static final int FLAG_TARGET_ACCESSIBILITY_FOCUS = 1073741824;
    public static final int FLAG_WINDOW_IS_PARTIALLY_OBSCURED = 2;
    public static final int INVALID_POINTER_ID = -1;
    public static final int TOOL_TYPE_ERASER = 4;
    public static final int TOOL_TYPE_PALM = 5;
    private static final String[] AXIS_NAMES = { "AXIS_X", "AXIS_Y", "AXIS_PRESSURE", "AXIS_SIZE", "AXIS_TOUCH_MAJOR", "AXIS_TOUCH_MINOR", "AXIS_TOOL_MAJOR",
            "AXIS_TOOL_MINOR", "AXIS_ORIENTATION", "AXIS_VSCROLL", "AXIS_HSCROLL", "AXIS_Z", "AXIS_RX", "AXIS_RY", "AXIS_RZ", "AXIS_HAT_X", "AXIS_HAT_Y",
            "AXIS_LTRIGGER", "AXIS_RTRIGGER", "AXIS_THROTTLE", "AXIS_RUDDER", "AXIS_WHEEL", "AXIS_GAS", "AXIS_BRAKE", "AXIS_DISTANCE", "AXIS_TILT",
            "AXIS_SCROLL", "AXIS_RELATIVE_X", "AXIS_RELATIVE_Y" };
    public static int axisFromString(String s) {
        if (s == null) return -1;
        if (s.startsWith("AXIS_GENERIC_")) { try { int n = Integer.parseInt(s.substring(13)); return n >= 1 && n <= 16 ? 31 + n : -1; } catch (NumberFormatException e) { return -1; } }
        for (int i = 0; i < AXIS_NAMES.length; i++) if (AXIS_NAMES[i].equals(s)) return i;
        try { return Integer.parseInt(s); } catch (NumberFormatException e) { return -1; }
    }
    public static java.lang.String axisToString(int p0) { return null; }
    public static java.lang.String buttonStateToString(int p0) { return null; }
    public static java.lang.String classificationToString(int p0) { return null; }
    public static MotionEvent createFromParcelBody(Parcel in) {
        Object value = in.readValue(null);
        if (!(value instanceof MotionEvent)) throw new BadParcelableException("Missing MotionEvent data");
        reportRestoredFromParcel();
        return ((MotionEvent) value).parcelCopy();
    }
    public static android.graphics.Matrix createRotateMatrix(int p0, int p1, int p2) { return null; }
    public static java.lang.String toolTypeToString(int p0) { return null; }
    public void cancel() { action = ACTION_CANCEL; flags |= FLAG_CANCELED; }
    public MotionEvent clampNoHistory(float left, float top, float right, float bottom) {
        MotionEvent copy = obtainNoHistory(this);
        for (int p = 0; p < count; p++) {
            float x = Math.max(left, Math.min(right, xs[p]));
            float y = Math.max(top, Math.min(bottom, ys[p]));
            copy.xs[p] = x; copy.ys[p] = y;
            copy.rxs[p] += x - xs[p]; copy.rys[p] += y - ys[p];
        }
        return copy;
    }
    public int getClassification() { return classification; }
    public float getHistoricalOrientation(int h) { return getHistoricalOrientation(0, h); }
    public float getHistoricalOrientation(int p, int h) { return getHistoricalAxisValue(AXIS_ORIENTATION, p, h); }
    public float getHistoricalSize(int h) { return getHistoricalSize(0, h); }
    public float getHistoricalSize(int p, int h) { return getHistoricalAxisValue(AXIS_SIZE, p, h); }
    public float getHistoricalToolMajor(int h) { return getHistoricalToolMajor(0, h); }
    public float getHistoricalToolMajor(int p, int h) { return getHistoricalAxisValue(AXIS_TOOL_MAJOR, p, h); }
    public float getHistoricalToolMinor(int h) { return getHistoricalToolMinor(0, h); }
    public float getHistoricalToolMinor(int p, int h) { return getHistoricalAxisValue(AXIS_TOOL_MINOR, p, h); }
    public float getHistoricalTouchMajor(int h) { return getHistoricalTouchMajor(0, h); }
    public float getHistoricalTouchMajor(int p, int h) { return getHistoricalAxisValue(AXIS_TOUCH_MAJOR, p, h); }
    public float getHistoricalTouchMinor(int h) { return getHistoricalTouchMinor(0, h); }
    public float getHistoricalTouchMinor(int p, int h) { return getHistoricalAxisValue(AXIS_TOUCH_MINOR, p, h); }
    public int getId() { return 0; }
    public int getSurfaceRotation() { return 0; }
    public float getToolMajor(int p) { return getAxisValue(AXIS_TOOL_MAJOR, p); }
    public float getToolMinor(int p) { return getAxisValue(AXIS_TOOL_MINOR, p); }
    public float getXCursorPosition() { return 0f; }
    public float getXDispatchLocation(int p0) { return 0f; }
    public float getYCursorPosition() { return 0f; }
    public float getYDispatchLocation(int p0) { return 0f; }
    public boolean isHoverEvent() {
        int masked = getActionMasked();
        return masked == ACTION_HOVER_ENTER || masked == ACTION_HOVER_MOVE || masked == ACTION_HOVER_EXIT;
    }
    public boolean isHoverExitPending() { return (megler.Fill.get(meglerFill, "HoverExitPending") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "HoverExitPending") : false); }
    public boolean isInjectedFromAccessibilityService() { return false; }
    public boolean isInjectedFromAccessibilityTool() { return false; }
    public boolean isStylusPointer() { return false; }
    public boolean isSynthesizedTouchpadGesture() { return false; }
    public boolean isTainted() { return (megler.Fill.get(meglerFill, "Tainted") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "Tainted") : false); }
    public boolean isTargetAccessibilityFocus() { return (megler.Fill.get(meglerFill, "TargetAccessibilityFocus") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "TargetAccessibilityFocus") : false); }
    public boolean isTouchEvent() {
        if (!isFromSource(InputDevice.SOURCE_CLASS_POINTER)) return false;
        switch (getActionMasked()) {
            case ACTION_DOWN: case ACTION_UP: case ACTION_MOVE: case ACTION_CANCEL: case ACTION_OUTSIDE:
            case ACTION_POINTER_DOWN: case ACTION_POINTER_UP: return true;
            default: return false;
        }
    }
    public boolean isWithinBoundsNoHistory(float left, float top, float right, float bottom) {
        for (int p = 0; p < count; p++)
            if (!(xs[p] >= left && xs[p] <= right && ys[p] >= top && ys[p] <= bottom)) return false;
        return true;
    }
    public void scale(float p0) {}
    public void setActionButton(int button) { actionButton = button; }
    public void setDisplayId(int display) { displayId = display; }
    public void setHoverExitPending(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "HoverExitPending", Boolean.valueOf(p0)); }
    public void setTainted(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "Tainted", Boolean.valueOf(p0)); }
    public void setTargetAccessibilityFocus(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "TargetAccessibilityFocus", Boolean.valueOf(p0)); }
    private MotionEvent parcelCopy() {
        MotionEvent copy = obtain(this);
        if (meglerFill != null) copy.meglerFill = new java.util.HashMap<>(meglerFill);
        return copy;
    }
    @Override public void writeToParcel(Parcel out, int flags) {
        out.writeInt(PARCEL_TOKEN_MOTION_EVENT);
        out.writeValue(parcelCopy());
    }
    // ---- end of generated members
}
