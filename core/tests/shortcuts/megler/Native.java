package megler;

public final class Native {
    public static String packageName() { return "test.app"; }
    public static void log(int priority, String tag, String message) { System.err.println(tag + ": " + message); }
    public static void nativeLooperPrepare() {}
    public static boolean nativeLooperPoll() { return false; }
    public static int[] pollInput() { return null; }
    public static long uptimeNanos() { return System.nanoTime(); }
}
