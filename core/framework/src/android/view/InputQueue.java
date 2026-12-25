package android.view;

/**
 * A window's input given to native code (Window.takeInputQueue): its native object is the core's AInputQueue
 * (core/src/ndk/mg_ndk.c), which NativeActivity hands its native code (onInputQueueCreated). The window's touches and keys are
 * put into it instead of being dispatched to its views (meglerSend, from megler.DecorView); a key native code finishes
 * unhandled goes on to the window's callback, the activity, as Android's ViewRootImpl hands it to the next stage
 * (meglerUnhandledKey, from the core).
 */
public final class InputQueue {
    public interface Callback { void onInputQueueCreated(InputQueue q); void onInputQueueDestroyed(InputQueue q); }
    public interface FinishedInputEventCallback { void onFinishedInputEvent(Object token, boolean handled); }

    private long mPtr;
    private final Window mWindow;

    private static native long nativeInit(InputQueue owner);
    private static native void nativeDispose(long ptr);
    private static native void nativeEvent(long ptr, int[] values, float[] axes);
    private static final int AXES = 32, POINTERS = 10;

    public InputQueue() { this(null); }
    public InputQueue(Window window) {
        mWindow = window;
        mPtr = nativeInit(this);
    }

    public void dispose() { dispose(false); }
    public void dispose(boolean finalized) {
        long ptr = mPtr;
        if (ptr != 0) {
            mPtr = 0;
            nativeDispose(ptr);
        }
    }
    public long getNativePtr() { return mPtr; }

    public void sendInputEvent(InputEvent event, Object token, boolean predispatch,
                               FinishedInputEventCallback callback) {
        boolean handled = meglerSend(event);
        if (callback != null) callback.onFinishedInputEvent(token, handled);
    }

    public boolean meglerSend(InputEvent event) {
        long ptr = mPtr;
        if (ptr == 0) return false;
        if (event instanceof KeyEvent) {
            KeyEvent key = (KeyEvent) event;
            if (key.getAction() != KeyEvent.ACTION_DOWN && key.getAction() != KeyEvent.ACTION_UP) return true;
            int[] values = {
                1, key.getAction(), key.getSource(), key.getDeviceId(), key.getMetaState(), key.getFlags(),
                key.getKeyCode(), key.getScanCode(), key.getRepeatCount(), 0, 0, 0, 0,
                (int) Math.max(0, Math.min(Integer.MAX_VALUE, key.getEventTime() - key.getDownTime()))
            };
            nativeEvent(ptr, values, null);
            return true;
        }
        if (!(event instanceof MotionEvent)) return false;
        MotionEvent motion = (MotionEvent) event;
        int pointerCount = Math.min(motion.getPointerCount(), POINTERS);
        if (pointerCount == 0) return false;
        int[] values = new int[14 + 2 * pointerCount];
        values[0] = 0;
        values[1] = motion.getAction();
        values[2] = motion.getSource();
        values[3] = motion.getDeviceId();
        values[4] = motion.getMetaState();
        values[5] = motion.getFlags();
        values[9] = motion.getButtonState();
        values[10] = motion.getActionButton();
        values[11] = motion.getEdgeFlags();
        values[12] = pointerCount;
        values[13] = (int) Math.max(0, Math.min(Integer.MAX_VALUE, motion.getEventTime() - motion.getDownTime()));
        float[] axes = new float[pointerCount * AXES];
        for (int i = 0; i < pointerCount; i++) {
            values[14 + i] = motion.getPointerId(i);
            values[14 + pointerCount + i] = motion.getToolType(i);
            for (int axis = 0; axis < AXES; axis++) axes[i * AXES + axis] = motion.getAxisValue(axis, i);
        }
        nativeEvent(ptr, values, axes);
        return true;
    }

    private void meglerUnhandledKey(final int keyCode, final boolean down) {
        final Window window = mWindow;
        if (window == null) return;
        megler.ViewRoot.mainHandler().post(() -> {
            Window.Callback callback = window.getCallback();
            if (callback == null || window.isDestroyed()) return;
            long time = android.os.SystemClock.uptimeMillis();
            callback.dispatchKeyEvent(new KeyEvent(time, time,
                    down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, keyCode, 0));
        });
    }
}
