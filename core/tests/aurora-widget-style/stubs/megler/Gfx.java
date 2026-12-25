package megler;

/** Deterministic font metrics for isolated widget layout tests; not a rendering backend. */
public final class Gfx {
    private Gfx() {}
    public static boolean failBitmapCompression;
    public static int compressedWidth, compressedHeight;
    public static int bitmapVersion;
    public static int drawnColor, drawnTint, drawnPaths;
    public static long bmNew(int width, int height) { compressedWidth = width; compressedHeight = height; return 2; }
    public static long bmCopy(long bitmap, int x, int y, int width, int height, float[] matrix, boolean filter) {
        compressedWidth = Math.round(width * matrix[0]); compressedHeight = Math.round(height * matrix[4]); return 3;
    }
    public static void bmFree(long bitmap) {}
    public static void bmErase(long bitmap, int color) { bitmapVersion++; }
    public static long cvNew(long bitmap) { return 1; }
    public static void cvFree(long canvas) {}
    public static boolean cvNativeControl(long canvas, int kind, float x, float y, float width,
                                          float height, float value, float secondary, int flags, int color) {
        return true;
    }
    public static int cvSave(long canvas) { return 1; }
    public static int cvSaveLayerMode(long canvas, float l, float t, float r, float b, int alpha, int mode) { return 1; }
    public static void cvRestoreTo(long canvas, int count) {}
    public static void cvMatrix(long canvas, float[] matrix, boolean set) {}
    public static boolean cvClipRect(long canvas, float l, float t, float r, float b, int op) { return true; }
    public static void cvDrawBitmap(long canvas, long bitmap, float sl, float st, float sr, float sb,
                                    float dl, float dt, float dr, float db, int[] paint) {
        drawnColor = paint == null ? 0 : paint[0];
    }
    public static void cvDrawPath(long canvas, float[] path, int n, int fill, int[] paint, long shader) {
        drawnColor = paint[0];
        drawnTint = paint[17];
        drawnPaths++;
    }
    public static byte[] bmCompress(long bitmap, int format, int quality) {
        if (failBitmapCompression) return null;
        byte[] png = java.util.Base64.getDecoder().decode(
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGP4DwQACfsD/fteaysAAAAASUVORK5CYII=");
        byte[] result = java.util.Arrays.copyOf(png, png.length + 1);
        result[png.length] = (byte) (bitmapVersion + (drawnColor >>> 24) + drawnTint);
        return result;
    }
    public static void auroraSeed(int color) {}
    public static long bmDecode(byte[] data, int offset, int length, int sample, int[] size, boolean boundsOnly) {
        size[0] = 176;
        size[1] = 64;
        return 2;
    }
    public static float txMetrics(int[] paint, long face, float[] out) {
        out[0] = -12; out[1] = -10; out[2] = 3; out[3] = 4; out[4] = 0;
        return 16;
    }
    public static float txMeasure(String text, int start, int end, int[] paint, long face) {
        return (end - start) * 5;
    }
    public static int txBreak(String text, int start, int end, float width, int[] paint, long face, boolean words) {
        return Math.max(0, Math.min(end - start, (int) (width / 5)));
    }
    public static void txWidths(String text, int start, int end, int[] paint, long face, float[] out) {
        for (int i = 0; i < end - start && i < out.length; i++) out[i] = 5;
    }
    public static long tfDefault() { return 1; }
    public static long tfCreate(String family, int style) { return 1; }
    public static long tfDerive(long face, int style, int weight) { return 1; }
    public static int tfWeight(long face) { return 400; }
}
