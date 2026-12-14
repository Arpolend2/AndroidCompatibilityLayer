package android.os;

public final class SystemClock {
    private static final long started = System.nanoTime();
    public static long elapsedRealtime() { return (System.nanoTime() - started) / 1000000; }
    public static long uptimeMillis() { return elapsedRealtime(); }
}
