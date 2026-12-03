package android.os;

public class Handler {
    public static Runnable pending;
    private final Looper looper;
    public Handler(Looper looper) { this.looper = looper; }
    public Looper getLooper() { return looper; }
    public boolean post(Runnable runnable) { runnable.run(); return true; }
    public boolean postDelayed(Runnable runnable, long delay) {
        if (pending != null) throw new AssertionError("unexpected pending callback");
        pending = runnable;
        return true;
    }
    public static void runPending() {
        Runnable task = pending;
        pending = null;
        if (task == null) throw new AssertionError("missing pending callback");
        task.run();
    }
}
