package megler;

/** Approximate text metrics for host-side layout tests; no native renderer is loaded. */
public final class Gfx {
    public static void auroraSeed(int color) {}
    public static long bmNew(int width, int height) { return 1; }
    public static void bmFree(long bitmap) {}
    public static long cvNew(long bitmap) { return 0; }
    public static float txMeasure(String text, int start, int end, int[] paint, long face) { return (end - start) * 8; }
    public static float txMetrics(int[] paint, long face, float[] metrics) {
        metrics[0] = -14; metrics[1] = -12; metrics[2] = 4; metrics[3] = 5; metrics[4] = 0;
        return 17;
    }
    public static int txBreak(String text, int start, int end, float width, int[] paint, long face, boolean backwards) {
        return Math.min(end - start, Math.max(0, (int) (width / 8)));
    }
    public static long tfDefault() { return 0; }
}
