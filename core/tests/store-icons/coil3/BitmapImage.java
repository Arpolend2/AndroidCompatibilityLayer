package coil3;

import android.graphics.Bitmap;

public final class BitmapImage implements Image {
    private final Bitmap bitmap;
    private final boolean shareable;
    public BitmapImage(Bitmap bitmap, boolean shareable) { this.bitmap = bitmap; this.shareable = shareable; }
    public Bitmap getBitmap() { return bitmap; }
    public boolean isShareable() { return shareable; }
}
