package megler;

import java.util.ArrayList;

public final class Native {
    public static final ArrayList<String> events = new ArrayList<>();
    public static Runnable observer;
    public static String packageName() { return "test.app"; }
    public static void activityFrame(int generation, boolean forward) {
        events.add(forward ? "capture" : "invalidate");
        if (forward && observer != null) observer.run();
    }
    public static void activityFrameStep(int generation, int transition) {
        events.add(transition == 1 ? "capture" : transition == 2 ? "missing" :
                   transition < 0 ? "pop:" + (-transition) : "invalidate");
        if (transition == 1 && observer != null) observer.run();
    }
    public static float density() { return 1f; }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static void nativeLooperPrepare() {}
    public static int screenWidth() { return 800; }
    public static int screenHeight() { return 600; }
    public static boolean flag(String name) { return false; }
    public static boolean checkPartial() { return false; }
    public static void frameMark(int phase, int pixels) {}
    public static void systemBars(int bars) {}
}
