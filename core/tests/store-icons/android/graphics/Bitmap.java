package android.graphics;

import java.util.concurrent.CountDownLatch;

public final class Bitmap {
    public enum Config { ARGB_8888 }
    private final int width, height;
    private final int[] pixels;
    private int density;
    private int generation;
    private boolean recycled;
    public boolean unreadable;
    public CountDownLatch pixelReadStarted, continuePixelRead;

    private Bitmap(int[] pixels, int width, int height) {
        this.pixels = pixels.clone();
        this.width = width;
        this.height = height;
    }
    public static Bitmap createBitmap(int[] pixels, int width, int height, Config config) {
        return new Bitmap(pixels, width, height);
    }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
    public int getDensity() { return density; }
    public int getGenerationId() { return generation; }
    public void setDensity(int density) { this.density = density; }
    public boolean isRecycled() { return recycled; }
    public void recycle() { recycled = true; }
    public void getPixels(int[] out, int offset, int stride, int x, int y, int w, int h) {
        if (unreadable || recycled) throw new IllegalStateException("unreadable");
        if (pixelReadStarted != null) pixelReadStarted.countDown();
        if (continuePixelRead != null) {
            try {
                continuePixelRead.await();
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
                throw new IllegalStateException(interrupted);
            }
        }
        for (int row = 0; row < h; row++)
            System.arraycopy(pixels, (y + row) * width + x, out, offset + row * stride, w);
    }
    public int[] pixels() { return pixels.clone(); }
    public void setPixel(int x, int y, int value) { pixels[y * width + x] = value; generation++; }
}
