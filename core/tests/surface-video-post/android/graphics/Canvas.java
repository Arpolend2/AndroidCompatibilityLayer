package android.graphics;

public class Canvas {
    public static int copies;
    public static int created, released;
    public static int clears;
    public static boolean videoDrawMarked;
    public static boolean failBitmap;
    public static Rect lastDestination;
    public final Bitmap bitmap;
    public Canvas(Bitmap bitmap) { this.bitmap = bitmap; created++; }
    public void meglerRelease() { released++; }
    public int getWidth() { return bitmap.getWidth(); }
    public int getHeight() { return bitmap.getHeight(); }
    public int save() { return 1; }
    public void restoreToCount(int count) {}
    public boolean clipRect(Rect rect) { return true; }
    public void drawColor(int color) { clears++; bitmap.pixel = color; }
    public void drawBitmap(Bitmap source, float x, float y, Paint paint) { copies++; bitmap.pixel = source.pixel; }
    public void drawBitmap(Bitmap source, Rect src, Rect dst, Paint paint) {
        videoDrawMarked = megler.MediaCodecNative.videoDrawDepth > 0;
        if (failBitmap) throw new IllegalStateException("test draw failure");
        lastDestination = dst; bitmap.pixel = source.pixel;
    }
}
