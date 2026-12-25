package android.os;
public class Handler {
    private final java.util.ArrayDeque<Runnable> tasks = new java.util.ArrayDeque<>();
    private final Looper looper;
    public Handler(Looper looper) { this.looper = looper; }
    public Looper getLooper() { return looper; }
    public boolean post(Runnable task) { tasks.add(task); return true; }
    public void runAll() { while (!tasks.isEmpty()) tasks.remove().run(); }
}
