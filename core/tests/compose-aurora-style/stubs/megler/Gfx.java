package megler;

public final class Gfx {
    public static int[] lastLayerPaint;
    private static long nextNode = 1;

    public static long rnNew() { return nextNode++; }
    public static void rnFree(long node) {}
    public static long cvRecord(int width, int height) { return 0; }
    public static long cvEndRecord(long canvas) { return 0; }
    public static void rnEnd(long node, long canvas) {}
    public static void rnDiscard(long node) {}
    public static void cvDrawNode(long canvas, long node) {}
    public static void rnDefer(long node, boolean recording) {}
    public static long rnBytes(long node) { return 0; }
    public static void rnSet(long node, float[] f, int[] i, float[] path, int[] paint) {
        lastLayerPaint = paint == null ? null : paint.clone();
    }
}
