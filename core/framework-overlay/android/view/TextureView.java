// Overlay of core/framework/src/android/view/TextureView.java (tools/build-framework.sh). It differs in the frames an app
// makes in its texture with OpenGL ES: they stay on the graphics processor, the shell keeping each under the texture's id
// (SurfaceTexture.meglerGpuId), and draw() has the shell draw the newest there (Canvas.meglerDrawTexture), where every frame
// was read back into the memory, drawn into a bitmap of the texture's and uploaded again to be drawn. Released with the view,
// the texture's id is let go (Gfx.textureGone). getBitmap(Bitmap) draws such a frame into the bitmap there too, scaled.
// And each hand-over of its texture is said in the log (meglerSay: available, destroyed, set by the app). Its texture's life
// is Android's (TextureView.getTextureLayer, releaseSurfaceTexture, setSurfaceTexture): onSurfaceTextureAvailable is said
// only of a texture the view made itself; one the listener keeps when the view is detached (onSurfaceTextureDestroyed
// false) is the view's no more, and the view makes a new one when it is shown again unless the app gives it back with
// setSurfaceTexture -- which says nothing, and releases the texture the view had. Everything else is the original's,
// unchanged.
package android.view;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;

/**
 * A view showing a SurfaceTexture's frames (video players, camera previews, GL renderers that draw off-screen). The texture is
 * made once the view is attached and sized; each frame posted to it redraws the view, scaled to its bounds and then transformed
 * by setTransform, as Android composites the layer.
 */
public class TextureView extends View {
    public interface SurfaceTextureListener {
        void onSurfaceTextureAvailable(SurfaceTexture t, int w, int h);
        void onSurfaceTextureSizeChanged(SurfaceTexture t, int w, int h);
        boolean onSurfaceTextureDestroyed(SurfaceTexture t);
        void onSurfaceTextureUpdated(SurfaceTexture t);
    }
    private SurfaceTexture mTexture;
    private SurfaceTextureListener mListener;
    private boolean mOpaque = true, mAvailable;
    private final Matrix mMatrix = new Matrix();
    private Paint mLayerPaint;
    private final Paint mPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
    /*
     * The stamp of the frame in memory the view last drew (SurfaceTexture.meglerFront's), 0 for none: the listener hears of each
     * new one the view draws, as Android's TextureView tells it at each draw that took a new frame. It went by the bitmap,
     * and the texture's buffers take turns: two frames between two draws left the same bitmap in front, and the listener heard
     * nothing -- every time, where the view drew at half the producer's rate (Facebook's feed video at 30 pictures a second,
     * its views drawn 14 to 30 times a second, ART, 0.1.0.934), and an app that counts the frames shown took its video for
     * stopped. Read with the frame, under the texture's lock.
     */
    private long mShownStamp;
    private final long[] mStamp = new long[1];
    /*
     * Every 5 s while the view draws, a line of what its drawing was (MeglerMedia): how often it drew, how many of those drew a
     * new frame (the listener told of each), drew the frame before again, or had none to draw (what is behind it shows), and
     * how often the app set its alpha below 1 or its visibility -- a video that goes and comes back shows there whether the
     * view had nothing to draw or the app hid it.
     */
    private int mDraws, mNewDraws, mSameDraws, mEmptyDraws, mAlphaDrops, mVisibilitySets;
    private long mStatsAt;
    @Override public void setAlpha(float a) { if (a < 1f && getAlpha() >= 1f) mAlphaDrops++; super.setAlpha(a); }
    @Override public void setVisibility(int v) { if (v != getVisibility()) mVisibilitySets++; super.setVisibility(v); }
    private void meglerDrawn(int how) {
        mDraws++;
        if (how > 0) mNewDraws++;
        else if (how == 0) mSameDraws++;
        else mEmptyDraws++;
        long now = android.os.SystemClock.uptimeMillis();
        if (mStatsAt == 0) mStatsAt = now;
        if (now - mStatsAt < 5000) return;
        meglerSay(String.format(java.util.Locale.ROOT, "%.1f s: drawn %d times, %d with a new frame (the listener told of each), %d with the frame before, %d with "
            + "none; its alpha set below 1 %d times (%.2f now), its visibility set %d times (%s now)", (now - mStatsAt) / 1000.0, mDraws, mNewDraws, mSameDraws,
            mEmptyDraws, mAlphaDrops, getAlpha(), mVisibilitySets, getVisibility() == VISIBLE ? "visible" : getVisibility() == INVISIBLE ? "invisible" : "gone"));
        mStatsAt = now;
        mDraws = mNewDraws = mSameDraws = mEmptyDraws = mAlphaDrops = mVisibilitySets = 0;
    }
    private Surface mCanvasSurface;
    public TextureView(android.content.Context c) { super(c); }
    public TextureView(android.content.Context c, android.util.AttributeSet a) { super(c, a); }
    public TextureView(android.content.Context c, android.util.AttributeSet a, int s) { super(c, a, s); }
    public TextureView(android.content.Context c, android.util.AttributeSet a, int s, int r) { super(c, a, s, r); }

    /*
     * Each hand-over of the view's texture said in the log (MeglerMedia): available to the listener (made now or kept), destroyed
     * (released, or kept as the listener asked), set by the app. A player that waits for a surface (TikTok Lite's feed plays
     * a clip only once its TextureView's texture is there) shows there whether it was given one. At most 2000 lines a run.
     */
    private static final java.util.concurrent.atomic.AtomicInteger sMeglerSaid = new java.util.concurrent.atomic.AtomicInteger();
    private void meglerSay(String what) {
        if (sMeglerSaid.incrementAndGet() > 2000) return;
        android.util.Log.i("MeglerMedia", getClass().getName() + "@" + Integer.toHexString(System.identityHashCode(this)) + " (" + getWidth() + "x" + getHeight()
            + (isAttachedToWindow() ? ", attached" : ", not attached") + (getVisibility() == VISIBLE ? "" : ", not visible") + "): " + what);
    }
    private static String meglerName(SurfaceTexture t) { return t == null ? "none" : "@" + Integer.toHexString(System.identityHashCode(t)); }
    public SurfaceTexture getSurfaceTexture() { return mTexture; }
    public void setSurfaceTexture(SurfaceTexture t) {
        if (t == null) throw new NullPointerException("surfaceTexture must not be null");
        if (t == mTexture) return;
        if (t.isReleased()) throw new IllegalArgumentException("Cannot setSurfaceTexture to a released SurfaceTexture");
        meglerSay("texture " + meglerName(t) + " set by the app, in place of " + meglerName(mTexture) + (mTexture != null ? ", which is released" : ""));
        // (As Android's: the texture the view had is released -- the view's own, or one the app set before.)
        if (mTexture != null) {
            SurfaceTexture old = mTexture;
            if (old.meglerView == this) old.meglerView = null;
            old.release();
        }
        mTexture = t; t.meglerView = this;
        if (getWidth() > 0 && getHeight() > 0) t.setDefaultBufferSize(getWidth(), getHeight());
        mAvailable = isAttachedToWindow() && getWidth() > 0;
        invalidate();
    }
    public SurfaceTextureListener getSurfaceTextureListener() { return mListener; }
    public void setSurfaceTextureListener(SurfaceTextureListener l) { mListener = l; }
    public boolean isAvailable() { return mTexture != null && mAvailable; }
    public boolean isOpaque() { return mOpaque; }
    public void setOpaque(boolean o) { mOpaque = o; invalidate(); }
    public void setTransform(Matrix m) {
        // (A transform the app sets, said where it changes: a player that fits or crops its video by it shows there what it
        // asked for. At most 20 a view: an app that animates its video's transform sets one each frame.)
        if (m == null ? !mMatrix.isIdentity() : !m.equals(mMatrix)) {
            if (mTransformsSaid++ < 20) meglerSay("its transform set by the app: " + (m == null || m.isIdentity() ? "none" : m.toShortString()));
        }
        if (m == null) mMatrix.reset(); else mMatrix.set(m);
        invalidate();
    }
    private int mTransformsSaid, mDrawsSaid;
    private int mSaidFrameW, mSaidFrameH, mSaidViewW, mSaidViewH;
    private boolean mSaidTransformed;
    /*
     * What the view draws, said where it changes (at most 50 a view): the frame's size, its own, and whether a transform is
     * on it -- a frame of another shape than the view's is stretched to it (as Android's TextureView stretches it), which a
     * player avoids by sizing the view or setting a transform; a video shown squashed shows there which of those it had.
     */
    private void meglerDrawsSaid(int fw, int fh) {
        int vw = getWidth(), vh = getHeight();
        boolean transformed = !mMatrix.isIdentity();
        if (fw == mSaidFrameW && fh == mSaidFrameH && vw == mSaidViewW && vh == mSaidViewH && transformed == mSaidTransformed) return;
        mSaidFrameW = fw; mSaidFrameH = fh; mSaidViewW = vw; mSaidViewH = vh; mSaidTransformed = transformed;
        if (mDrawsSaid++ >= 50 || fw <= 0 || fh <= 0 || vw <= 0 || vh <= 0) return;
        float frame = (float) fw / fh, view = (float) vw / vh;
        boolean stretched = Math.abs(frame / view - 1f) > 0.02f;
        meglerSay("draws frames of " + fw + "x" + fh + " into itself, " + vw + "x" + vh + (transformed ? ", under the transform " + mMatrix.toShortString() : "")
            + (stretched ? String.format(java.util.Locale.ROOT, "; the frame's shape (%.3f) is not the view's (%.3f)%s", frame, view,
                transformed ? "" : ": it is stretched to the view") : ""));
    }
    public Matrix getTransform(Matrix m) { if (m == null) m = new Matrix(); m.set(mMatrix); return m; }
    public void setLayerPaint(Paint p) { mLayerPaint = p; invalidate(); }
    public void setLayerType(int type, Paint p) { mLayerPaint = p; }
    public int getLayerType() { return LAYER_TYPE_HARDWARE; }
    public void buildLayer() {}
    public CharSequence getAccessibilityClassName() { return TextureView.class.getName(); }

    private void ensureTexture() {
        int w = getWidth(), h = getHeight();
        if (!isAttachedToWindow() || w <= 0 || h <= 0) return;
        boolean made = mTexture == null;
        if (made) { mTexture = new SurfaceTexture(false); mTexture.meglerView = this; }
        if (!mAvailable) {
            mAvailable = true;
            int[] sz = mTexture.meglerSize();
            if (sz[0] <= 0 || sz[1] <= 0) mTexture.setDefaultBufferSize(w, h);
            // Only a texture the view made now is told to the listener, as Android's getTextureLayer tells it: one the app set
            // (setSurfaceTexture: a texture its listener kept when the view was detached, given back) is the app's already.
            // Told again, TikTok Lite's TextureViewHolder ran its feed's waiting commands at every view the feed attached
            // again -- a clip's play or prerender, at a swipe, out of turn (0.1.0.917: the next clip never played).
            meglerSay("texture " + meglerName(mTexture) + (made ? " made, available to " + (mListener != null ? "its listener, a " + mListener.getClass().getName() : "no listener")
                : " the app set shown again (its listener not told, as on Android)"));
            if (made && mListener != null) mListener.onSurfaceTextureAvailable(mTexture, w, h);
        }
    }
    private long mShownGpu;
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); post(this::ensureTexture); }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (mTexture != null && mAvailable) {
            mTexture.setDefaultBufferSize(w, h);
            if (mListener != null) mListener.onSurfaceTextureSizeChanged(mTexture, w, h);
        } else post(this::ensureTexture);
    }
    @Override protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (mTexture != null) {
            // As Android's releaseSurfaceTexture: the listener told, the texture released if it says so, and the view's no more
            // either way -- a texture the listener keeps is the app's, to give back with setSurfaceTexture.
            SurfaceTexture t = mTexture;
            mAvailable = false;
            boolean release = mListener == null || mListener.onSurfaceTextureDestroyed(t);
            meglerSay("detached: texture " + meglerName(t) + (release ? " destroyed and released" : " destroyed, kept by the app as its listener asked"));
            if (mTexture == t) mTexture = null;
            if (release) {
                // (The shell's copy of its frames on the graphics processor let go with it.)
                int gpu = t.meglerGpuIdGiven();
                if (gpu != 0) megler.Gfx.textureGone(gpu);
                t.release(); t.meglerView = null;
            } else if (t.meglerView == this) {
                t.meglerView = null;
            }
        }
        if (mCanvasSurface != null) { mCanvasSurface.release(); mCanvasSurface = null; }
        mShownStamp = 0;
    }
    @Override public void draw(Canvas c) {
        super.draw(c);
        SurfaceTexture t = mTexture;
        if (t != null && t.meglerGpuNewest()) {
            // A frame on the graphics processor: drawn by the shell from its copy, scaled to the view and transformed as a bitmap's.
            // The listener hears of each new one, as of each bitmap (a video decoded on the graphics processor is a frame each
            // time; the bitmap's stamp, which this went by, stays as it was).
            boolean fresh = mShownGpu != t.meglerGpuAt();
            if (fresh) { mShownGpu = t.meglerGpuAt(); if (mListener != null) mListener.onSurfaceTextureUpdated(t); }
            meglerDrawn(fresh ? 1 : 0);
            meglerDrawsSaid(t.meglerGpuWidth(), t.meglerGpuHeight());
            int save = c.save();
            c.concat(mMatrix);
            Paint p = mLayerPaint != null ? mLayerPaint : mPaint;
            c.meglerDrawTexture(t.meglerGpuIdGiven(), 0, 0, getWidth(), getHeight(), p != null ? p.getAlpha() : 255);
            c.restoreToCount(save);
            return;
        }
        Bitmap f = t != null ? t.meglerFront(mStamp) : null;
        if (f == null) meglerDrawn(-1);
        if (f != null) {
            boolean fresh = mStamp[0] != mShownStamp;
            if (fresh) { mShownStamp = mStamp[0]; if (mListener != null) mListener.onSurfaceTextureUpdated(t); }
            meglerDrawn(fresh ? 1 : 0);
            meglerDrawsSaid(f.getWidth(), f.getHeight());
            int save = c.save();
            c.concat(mMatrix);
            Paint p = mLayerPaint != null ? mLayerPaint : mPaint;
            c.drawBitmap(f, null, new Rect(0, 0, getWidth(), getHeight()), p);
            c.restoreToCount(save);
        }
    }
    /**
     * A frame the shell has shown already, under the views (SurfaceTexture.meglerGpuFrame, shown): the view is not drawn
     * again, and its listener is told on the main thread as draw() would tell it, once for the newest of the frames that
     * came meanwhile.
     */
    public void meglerFrameShown() {
        if (mUpdatePosted) return;
        mUpdatePosted = true;
        post(mUpdated);
    }
    private volatile boolean mUpdatePosted;
    private final Runnable mUpdated = () -> {
        mUpdatePosted = false;
        SurfaceTexture t = mTexture;
        if (t == null || mShownGpu == t.meglerGpuAt()) return;
        mShownGpu = t.meglerGpuAt();
        if (mListener != null) mListener.onSurfaceTextureUpdated(t);
    };
    public Bitmap getBitmap() { return getWidth() > 0 && getHeight() > 0 ? getBitmap(getWidth(), getHeight()) : null; }
    public Bitmap getBitmap(int w, int h) { return isAvailable() && w > 0 && h > 0 ? getBitmap(Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)) : null; }
    public Bitmap getBitmap(Bitmap b) {
        SurfaceTexture t = mTexture;
        if (b != null && t != null && t.meglerGpuNewest()) {
            // A frame on the graphics processor (a video decoded there): drawn into the bitmap there, scaled, as draw() draws
            // it into the view; only the bitmap's own pixels are read when the app reads them. Through the texture's front
            // bitmap it was read back whole and drawn again from memory: YouTube's ambient mode asks for a small bitmap of
            // its 1080p video three times a second, and each cost a 1920x1080 read-back and upload (some 200 ms), the window
            // shown four times a second (0.1.0.704, HP Elite x3).
            Canvas c = new Canvas(b);
            c.drawColor(0, android.graphics.PorterDuff.Mode.CLEAR);
            c.meglerDrawTexture(t.meglerGpuIdGiven(), 0, 0, b.getWidth(), b.getHeight(), 255);
            return b;
        }
        Bitmap f = t != null ? t.meglerFront() : null;
        if (b != null && f != null) { Canvas c = new Canvas(b); c.drawBitmap(f, null, new Rect(0, 0, b.getWidth(), b.getHeight()), mPaint); }
        return b;
    }
    public Canvas lockCanvas() { return lockCanvas(null); }
    public Canvas lockCanvas(Rect dirty) {
        if (!isAvailable()) return null;
        if (mCanvasSurface == null) mCanvasSurface = new Surface(mTexture);
        return mCanvasSurface.lockCanvas(dirty);
    }
    public void unlockCanvasAndPost(Canvas c) { if (mCanvasSurface != null) mCanvasSurface.unlockCanvasAndPost(c); }
}
