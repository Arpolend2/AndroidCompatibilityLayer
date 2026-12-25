package android.graphics;

/**
 * A stream of frames from a producer (a Surface made on it: MediaCodec's video, lockCanvas drawing, an EGL window surface) to a
 * consumer. Megler keeps the frames in software: a back buffer the producer draws, and the front one the consumer (a TextureView)
 * shows. GL consumers latch the latest software frame into an external texture.
 */
public class SurfaceTexture {
    public interface OnFrameAvailableListener { void onFrameAvailable(SurfaceTexture t); }
    public interface OnSetFrameRateListener { void onSetFrameRate(SurfaceTexture t, float rate, int compat, int strategy); }
    public static class OutOfResourcesException extends Exception { public OutOfResourcesException() {} public OutOfResourcesException(String s) { super(s); } }
    private int mTex;
    private final Object mLock = new Object();
    private int mW, mH;
    private Bitmap mFront, mBack;
    /*
     * A native producer's frames (meglerPostRgba) take turns in three bitmaps, the oldest written: the one in front until the
     * last post may still be drawn. A view's list draws the front bitmap by reference, and the render thread draws the list
     * while the next frame comes: with two, the producer wrote its next frame into the bitmap a frame recorded a moment
     * before was still to draw (Facebook's feed video, its own decoder's YV12 pictures at 30 a second on an HP Elite x3,
     * 0.1.0.934: 18 frames in three minutes drawn so, said by the render thread's line). mThird is the oldest; null until it
     * is needed, and for good where a bitmap for it could not be had (mThirdRefused): two then, as before.
     */
    private Bitmap mThird;
    private boolean mThirdRefused;
    private Canvas mFrontCanvas, mBackCanvas;
    private boolean mLocked;
    private volatile boolean mReleased;
    private volatile long mTimestamp, mPostedAt;
    private long mLatchedTimestamp, mConsumer, mConsumerDisplay, mConsumerContext;
    private boolean mAttached, mHasLatched;
    private OnFrameAvailableListener mListener;
    private android.os.Handler mHandler;
    /** The TextureView showing this texture, told when a frame arrives. */
    public android.view.View meglerView;
    public SurfaceTexture(int texName) { this(texName, false); }
    public SurfaceTexture(int texName, boolean singleBufferMode) { mTex = texName; mAttached = true; }
    public SurfaceTexture(boolean singleBufferMode) { mTex = 0; }
    public void setOnFrameAvailableListener(OnFrameAvailableListener l) { setOnFrameAvailableListener(l, null); }
    public void setOnFrameAvailableListener(OnFrameAvailableListener l, android.os.Handler h) {
        mListener = l;
        mHandler = l == null ? null : h != null ? h : new android.os.Handler(android.os.Looper.myLooper() != null ? android.os.Looper.myLooper() : android.os.Looper.getMainLooper());
    }
    public void setOnSetFrameRateListener(OnSetFrameRateListener l, android.os.Handler h) {}
    public void setDefaultBufferSize(int w, int h) { synchronized (mLock) { mW = w; mH = h; } }
    /** The buffer size producers draw at (the consumer's size when it never set one). */
    public int[] meglerSize() { synchronized (mLock) { return new int[] { mW, mH }; } }
    public Canvas meglerLock(Rect dirty) {
        synchronized (mLock) {
            if (!lockBack(mW > 0 ? mW : 1, mH > 0 ? mH : 1, false)) return null;
            mBackCanvas.save();
            if (dirty != null) mBackCanvas.clipRect(dirty);
            return mBackCanvas;
        }
    }
    /*
     * The back buffer, w x h, locked for a producer (under mLock): with a canvas on it, or, for a frame written into it whole
     * (meglerPostRgba), with none. False when the texture is released. An OutOfMemoryError for the bitmap leaves it unlocked.
     */
    private boolean lockBack(int w, int h, boolean bare) {
        if (mReleased) return false;
        while (mLocked) { try { mLock.wait(); } catch (InterruptedException e) { return false; } if (mReleased) return false; }
        if (mBack == null || mBack.getWidth() != w || mBack.getHeight() != h) {
            if (mBackCanvas != null) mBackCanvas.meglerRelease();
            mBackCanvas = null;
            mBack = null;
            mBack = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        }
        if (bare) {
            // (What a canvas drew into it is in its pixels once the canvas lets go; the frame then replaces all of them.)
            if (mBackCanvas != null) mBackCanvas.meglerRelease();
            mBackCanvas = null;
        } else if (mBackCanvas == null) {
            // A bitmap supplied directly by a producer has no owned canvas yet.
            mBackCanvas = new Canvas(mBack);
        }
        mLocked = true;
        return true;
    }
    public void meglerPost(Canvas c) { meglerPost(c, System.nanoTime()); }
    public void meglerPost(Canvas c, long timestamp) {
        synchronized (mLock) {
            if (!mLocked) return;
            if (mReleased) {
                mLocked = false;
                releaseCanvases();
                mLock.notifyAll();
                return;
            }
            if (mBackCanvas != null) mBackCanvas.restore();
            Bitmap f = mFront; mFront = mBack; mBack = f;
            // The canvas belongs to its buffer. Creating another on every post
            // leaves competing GPU copies until GC and forces their pixels back
            // to CPU memory before the next drawing.
            Canvas fc = mFrontCanvas; mFrontCanvas = mBackCanvas; mBackCanvas = fc;
            if (mBack != null && (mBack.getWidth() != mFront.getWidth() || mBack.getHeight() != mFront.getHeight())) {
                if (mBackCanvas != null) mBackCanvas.meglerRelease();
                mBackCanvas = null;
                mBack = null;
            }
            mLocked = false; mTimestamp = timestamp; mPostedAt = meglerStamp(); mMeglerGpuAt = 0;
            mLock.notifyAll();
        }
        android.view.View v = meglerView;
        if (v != null) v.postInvalidate();
        OnFrameAvailableListener l = mListener; android.os.Handler h = mHandler;
        if (l != null && h != null) h.post(() -> l.onFrameAvailable(this));
    }
    public boolean meglerValid() { return !mReleased; }
    /** A new frame's stamp (under mLock): the time, and never one of a frame before, which a consumer tells frames apart by. */
    private long meglerStamp() {
        long now = System.nanoTime(), last = Math.max(mPostedAt, mMeglerGpuAt);
        return now > last ? now : last + 1;
    }
    private Bitmap mStage;
    private final Object mRgbaLock = new Object();
    /** A native producer's frame (core/src/drivers/mg_java_ndk.c's TextureView windows, ANativeWindow_lock): w x h RGBA at addr, bottom row first when flip. */
    public void meglerPostRgba(long addr, int w, int h, boolean flip) { meglerPostRgba(addr, w, h, flip, System.nanoTime()); }
    public void meglerPostRgba(long addr, int w, int h, boolean flip, long timestamp) {
        synchronized (mRgbaLock) { meglerPostRgbaLocked(addr, w, h, flip, timestamp); }
    }
    private void meglerPostRgbaLocked(long addr, int w, int h, boolean flip, long timestamp) {
        // A TextureView is opaque unless set otherwise, and Android then shows the producer's colours whatever their alpha: a
        // decoder's RGBA with alpha 0 would be a transparent picture here.
        android.view.View v = meglerView;
        boolean opaque = v instanceof android.view.TextureView && ((android.view.TextureView) v).isOpaque();
        if (!flip) {
            // Written into the oldest of the three buffers as it is: nothing staged, nothing drawn.
            mStage = null;
            Bitmap b;
            synchronized (mLock) {
                if (!lockBack(w, h, true)) return;
                if (mThird != null && (mThird.getWidth() != w || mThird.getHeight() != h)) mThird = null;
                if (mThird == null && mFront != null && !mThirdRefused) {
                    try { mThird = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888); } catch (OutOfMemoryError e) { mThirdRefused = true; }
                }
                // (The back buffer was in front until the last post: it waits a post more, and the oldest is written.)
                if (mThird != null) { Bitmap t = mThird; mThird = mBack; mBack = t; }
                b = mBack;
            }
            try { b.meglerSetRgba(addr, opaque); } finally { meglerPost(null, timestamp); }
            return;
        }
        if (mStage == null || mStage.getWidth() != w || mStage.getHeight() != h) mStage = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        mStage.meglerSetRgba(addr, opaque);
        Canvas c;
        synchronized (mLock) {
            if (!lockBack(w, h, false)) return;
            c = mBackCanvas;
            c.save();
        }
        try {
            c.save();
            c.scale(1, -1, w / 2f, h / 2f);
            c.drawColor(0, PorterDuff.Mode.CLEAR);
            c.drawBitmap(mStage, 0, 0, null);
            c.restore();
        } finally { meglerPost(c, timestamp); }
    }
    /** The latest frame (null before the first). */
    public Bitmap meglerFront() { synchronized (mLock) { return mFront; } }
    private native int meglerUpdateTexImage();
    private native int meglerAttachToGLContext(int tex);
    private native int meglerDetachFromGLContext();
    private native void meglerFreeConsumer();
    /**
     * The same, and when it came (its stamp, as getTimestamp) in stamp[0], read together: a TextureView tells its listener of
     * each new frame it draws by the stamp -- the bitmap alone does not say it, the buffers taking turns.
     */
    public Bitmap meglerFront(long[] stamp) { synchronized (mLock) { stamp[0] = mPostedAt; return mFront; } }
    public void updateTexImage() {
        synchronized (mLock) {
            if (mReleased || !mAttached || meglerUpdateTexImage() != 0)
                throw new IllegalStateException("cannot update SurfaceTexture on this GL context");
        }
    }
    public void releaseTexImage() {}
    public void detachFromGLContext() {
        synchronized (mLock) {
            if (mReleased || !mAttached || meglerDetachFromGLContext() != 0)
                throw new IllegalStateException("cannot detach SurfaceTexture from this GL context");
            mAttached = false;
            mTex = 0;
        }
    }
    public void attachToGLContext(int tex) {
        synchronized (mLock) {
            if (mReleased || mAttached || meglerAttachToGLContext(tex) != 0)
                throw new IllegalStateException("cannot attach SurfaceTexture to this GL context");
            mTex = tex;
            mAttached = true;
        }
    }
    public void getTransformMatrix(float[] m) {
        if (m == null || m.length != 16) throw new IllegalArgumentException("matrix must contain 16 elements");
        synchronized (mLock) {
            android.opengl.Matrix.setIdentityM(m, 0);
            if (mHasLatched) { m[5] = -1; m[13] = 1; }
        }
    }
    public long getTimestamp() { synchronized (mLock) { return mLatchedTimestamp; } }
    public int getDataSpace() { return 0; }
    public boolean isSingleBuffered() { return false; }
    public void release() {
        synchronized (mLock) {
            if (mReleased) return;
            mReleased = true;
            meglerFreeConsumer();
            // A producer may still be drawing into the locked canvas. Retire
            // it when posted, rather than freeing its native state underneath it.
            if (!mLocked) releaseCanvases();
            mLock.notifyAll();
        }
        // The shell's copy of its frames on the graphics processor let go too (a video's picture is a few MB): an app that
        // releases its texture itself, its TextureView still there, made a new one for each video, and kept them all.
        int gpu = meglerGpuIdGiven();
        if (gpu != 0) megler.Gfx.textureGone(gpu);
    }
    private void releaseCanvases() {
        if (mFrontCanvas != null) mFrontCanvas.meglerRelease();
        if (mBackCanvas != null) mBackCanvas.meglerRelease();
        mFrontCanvas = mBackCanvas = null;
    }
    public boolean isReleased() { return mReleased; }
    @Override protected void finalize() throws Throwable { try { release(); } finally { super.finalize(); } }
}
