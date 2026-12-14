package megler;

public final class Native {
    public static void nativeLooperPrepare() {}
    public static boolean nativeLooperPoll() { return false; }
    public static int[] pollInput() { return null; }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static String packageName() { return "megler.test.looper"; }
}
