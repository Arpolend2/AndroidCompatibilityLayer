package android.os;

/** Deterministic delivery without adding handler allocations to the callback benchmark. */
public final class Handler {
    private final Looper looper;
    private static Runnable pending;
    public Handler(Looper looper) { this.looper = looper; }
    public boolean postDelayed(Runnable callback, long delay) {
        if (pending != null) throw new AssertionError("duplicate frame scheduled");
        pending = callback;
        return true;
    }
    public boolean hasCallbacks(Runnable callback) { return pending == callback; }
    public Looper getLooper() { return looper; }
    public static boolean hasFrame() { return pending != null; }
    public static void frame() {
        Runnable callback = pending;
        pending = null;
        if (callback == null) throw new AssertionError("no frame scheduled");
        callback.run();
    }
}
