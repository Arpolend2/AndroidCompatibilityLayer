// Overlay of core/framework/src/android/view/SurfaceView.java (tools/build-framework.sh).
// It differs in when the view clears its area of the window -- "punches the hole" through which a surface under the window
// shows: only once there is something under it to see, as Android's does. Two statements of onDraw. And in that the
// surface has its size when surfaceCreated is called, so that a canvas can be had in it (sizeChanged).
//
// Why. Android's SurfaceView clears its area only when mDrawFinished is set, which happens when the surface's first frame
// has been drawn, and not at all while the surface is placed above the window. Until then the views behind it in the
// window are seen through it. The original cleared from the start for every GLSurfaceView, and for any SurfaceView that
// had no frame yet. AIDA64's main screen has a GLSurfaceView over the whole content area (720 x 1182), which it uses to ask
// the GPU its name; its renderer never starts here (OpenGL from Java is not there yet), so it never draws -- and the list
// of pages behind it, laid out and answering taps, was wiped from the window by the hole. Here the hole is cleared when an
// EGL surface is made on the view (meglerSetGL), the first moment the framework knows the surface will be drawn, and never
// for a software surface: its frames are drawn into the window where it stands. The size: Android's surface has its
// size before surfaceCreated is called, and lockCanvas works there; the original set it after, and a canvas asked for in
// surfaceCreated was null (a frame drawn there was never drawn). And, for the window the core composes of the views and the
// frames of EGL surfaces (core/src/drivers/mg_java_gl.c): the view says where its hole is each time it draws it
// (EGLNative.place), and that its surface is gone when it is (EGLNative.forget, where the original hid every view's) -- said
// for every surface, EGL or not, since native code's windows of it (ANativeWindow_fromSurface) are no longer valid from then on.
// And a frame that is a whole bitmap already, which the camera's preview posts (android.hardware.Camera, the overlay's):
// meglerPostBitmap makes it the front buffer as it is, without drawing it into a canvas of the surface's, which on the
// graphics processor would cost a canvas's read-back for every picture; meglerDrawSurface scales it to the view as it does any frame.
// meglerFrameDrawn says whether the window has drawn the last one, so that a camera faster than the window skips pictures
// the window would never show.
// And the surface's place among the window's views, as Android orders a SurfaceView's surface (its sublayer): under the
// window (the default), under it but over those (setZOrderMediaOverlay), or over it (setZOrderOnTop) -- where it makes no
// hole, and where a format with alpha (PixelFormat.TRANSLUCENT, TRANSPARENT, RGBA_8888) lets the views under it be seen
// where its frame is clear. Said with its place (EGLNative.place's flags). Why: a surface on top was not shown at all, its
// view drawing neither its hole nor its place; HERE WeGo's whole interface is Flutter's view, a transparent SurfaceView on
// top of its map's (FlutterActivity's TransparencyMode.transparent), and only the map was seen, the taps going to the
// interface no one saw (package 681). And hidden (setVisibility other than VISIBLE), the surface is destroyed and made
// again when shown, as Android's is.
// Everything else is the original's, unchanged.
// And MediaCodec's pictures decoded on the graphics processor (meglerGpuId, meglerGpuFrame): the surface has an id the shell
// keeps them under, as a TextureView's texture has, and meglerDrawSurface draws the newest from there (Canvas.meglerDrawTexture),
// scaled to the view or cropped to it as the codec's scaling mode says, where the shell lays it under the views as it
// does a TextureView's. The codec drew each picture read back into a bitmap into this surface's canvas, and the window
// drew that canvas's bitmap, read back and sent up again: three 1920x1080 copies through the memory a picture, and
// YouTube's 1080p video, a SurfaceView's, was shown at four pictures a second (0.1.0.707, HP Elite x3).
package android.view;

import android.content.Context;
import android.graphics.*;
import android.util.AttributeSet;
import java.util.ArrayList;

/**
 * A surface under the window. For GL (GLSurfaceView) the view clears its area of the window so the render thread's frame shows
 * through; for software drawing lockCanvas gives a canvas on the view's buffer, and each posted frame is drawn in its place.
 * surfaceCreated / surfaceChanged come once the view has a size; surfaceDestroyed when it leaves the window.
 */
public class SurfaceView extends View {
    private final ArrayList<SurfaceHolder.Callback> mCallbacks = new ArrayList<>();
    private final Surface mSurface = new Surface();
    private final Object mLock = new Object();
    private Bitmap mFront, mBack;
    private Canvas mFrontCanvas, mBackCanvas;
    private boolean mCreated, mLocked, mFixed, mHasFrame, mDrawn = true;
    private boolean mLockedVideo, mBackNeedsCopy;
    private int mFixedW, mFixedH, mFormat = PixelFormat.OPAQUE, mSurfaceW, mSurfaceH;
    /** Android's sublayer of the surface: -2 under the window (APPLICATION_MEDIA_SUBLAYER), -1 a media overlay, 1 on top. */
    private int mSubLayer = -2;
    /* MediaCodec's pictures on the graphics processor (meglerGpuFrame): the id the shell keeps them under, when the newest came
       (0: the newest frame is a bitmap, or none), its size, and the codec's scaling mode. */
    private int mGpuId;
    private volatile long mGpuAt;
    private volatile int mGpuW, mGpuH, mGpuScaling;
    private final Paint mClear = new Paint(), mBlit = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final SurfaceHolder mHolder = new SurfaceHolder() {
        public void addCallback(Callback c) { synchronized (mCallbacks) { if (!mCallbacks.contains(c)) mCallbacks.add(c); } }
        public void removeCallback(Callback c) { synchronized (mCallbacks) { mCallbacks.remove(c); } }
        public boolean isCreating() { return false; }
        public void setType(int t) {}
        public void setFixedSize(int w, int h) { mFixed = true; mFixedW = w; mFixedH = h; post(() -> sizeChanged()); }
        public void setSizeFromLayout() { mFixed = false; post(() -> sizeChanged()); }
        public void setFormat(int f) { if (f != mFormat) { mFormat = f; if (mGL) invalidate(); } }
        public void setKeepScreenOn(boolean b) { SurfaceView.this.setKeepScreenOn(b); }
        public Canvas lockCanvas() { return lock(null); }
        public Canvas lockCanvas(Rect dirty) { return lock(dirty); }
        public void unlockCanvasAndPost(Canvas c) { post(c); }
        public Rect getSurfaceFrame() { return new Rect(0, 0, mSurfaceW, mSurfaceH); }
        public Surface getSurface() { return mSurface; }
    };
    public SurfaceView(Context c) { this(c, null); }
    public SurfaceView(Context c, AttributeSet a) { this(c, a, 0); }
    public SurfaceView(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public SurfaceView(Context c, AttributeSet a, int s, int r) {
        super(c, a, s, r);
        setWillNotDraw(false);
        mClear.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.CLEAR));
        mSurface.meglerView = this;
        mSurface.mProducer = new Surface.Producer() {
            public Canvas lock(Rect d) { return SurfaceView.this.lock(d); }
            public void post(Canvas c) { SurfaceView.this.post(c); }
            public boolean valid() { return mCreated; }
        };
    }
    public SurfaceHolder getHolder() { return mHolder; }
    private volatile boolean mGL;
    /** The size an EGL window surface on this view gets: the fixed size, else the view's. */
    public int[] meglerSurfaceSize() { int w = mSurfaceW > 0 ? mSurfaceW : getWidth(), h = mSurfaceH > 0 ? mSurfaceH : getHeight(); return new int[] { w > 0 ? w : megler.Native.screenWidth(), h > 0 ? h : megler.Native.screenHeight() }; }
    /** EGL draws on this view: it keeps its area clear for the frame under the window. */
    public void meglerSetGL(boolean gl) {
        mGL = gl;
        // The hole itself changes on the view's thread, with the view invalidated there: set from EGL's thread, a frame
        // drawn in part between the two would draw a hole the dirty region did not have (or the other way round).
        // A recreated EGL surface needs its layer placed again, even if the hole did not change.
        post(() -> { if (mGLHole != mGL || mGL) { mGLHole = mGL; invalidate(); } });
    }
    /** What onDraw draws by: mGL as the view's own thread last took it (meglerSetGL). */
    private boolean mGLHole;
    private long mScreenSequence;
    protected void meglerScreenSequenceChanged(long sequence) {}
    public void setZOrderOnTop(boolean onTop) { meglerSubLayer(onTop ? 1 : -2); }
    public void setZOrderMediaOverlay(boolean o) { meglerSubLayer(o ? -1 : -2); }
    public boolean isZOrderedOnTop() { return mSubLayer > 0; }
    private void meglerSubLayer(int s) { if (s != mSubLayer) { mSubLayer = s; if (mGL) invalidate(); } }
    /** How the frames go with the views (EGLNative.place): over them, with their alpha, over the other surfaces under them. */
    private int meglerPlaceFlags() {
        return (mSubLayer > 0 ? megler.EGLNative.PLACE_ABOVE : 0) | (mSubLayer == -1 ? megler.EGLNative.PLACE_OVERLAY : 0)
               | (PixelFormat.formatHasAlpha(mFormat) ? megler.EGLNative.PLACE_TRANSLUCENT : 0);
    }
    /** Hidden, the surface is destroyed; shown again, it is made again (Android's setVisibility, through updateSurface). */
    @Override public void setVisibility(int v) {
        boolean was = getVisibility() == VISIBLE;
        super.setVisibility(v);
        if (was && v != VISIBLE) destroy();
        else if (!was && v == VISIBLE && getWidth() > 0) post(this::sizeChanged);
    }
    public void setSecure(boolean s) {}
    /* The control of the view's surface: one, which names the view (a child of it, and a Surface on either, is the view's). */
    private SurfaceControl mControl;
    public synchronized SurfaceControl getSurfaceControl() {
        if (mControl == null) { mControl = new SurfaceControl(); mControl.meglerView = this; }
        return mControl;
    }
    public void setChildSurfacePackage(SurfaceControlViewHost.SurfacePackage p) {}
    public android.os.IBinder getHostToken() { return null; }
    @Override protected void onMeasure(int ws, int hs) {
        int w = mFixed ? resolveSizeAndState(mFixedW, ws, 0) : getDefaultSize(0, ws);
        int h = mFixed ? resolveSizeAndState(mFixedH, hs, 0) : getDefaultSize(0, hs);
        setMeasuredDimension(w, h);
    }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { super.onSizeChanged(w, h, ow, oh); sizeChanged(); }
    /** The surface follows the view's frame, as Android's window does it, whatever the subclass does with onSizeChanged
     *  (cocos2d-x's GLSurfaceView does not call up). */
    @Override public void layout(int l, int t, int r, int b) {
        super.layout(l, t, r, b);
        int w = mFixed ? mFixedW : r - l, h = mFixed ? mFixedH : b - t;
        if (w > 0 && h > 0 && (!mCreated || w != mSurfaceW || h != mSurfaceH)) post(this::sizeChanged);
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); if (getWidth() > 0 && getHeight() > 0) post(this::sizeChanged); }
    @Override protected void onDetachedFromWindow() { destroy(); super.onDetachedFromWindow(); }
    @Override protected void onWindowVisibilityChanged(int v) { super.onWindowVisibilityChanged(v); if (v != VISIBLE) destroy(); else if (getWidth() > 0) post(this::sizeChanged); }
    private ArrayList<SurfaceHolder.Callback> callbacks() { synchronized (mCallbacks) { return new ArrayList<>(mCallbacks); } }
    private void sizeChanged() {
        if (!isAttachedToWindow() || getVisibility() != VISIBLE) return;
        int w = mFixed ? mFixedW : getWidth(), h = mFixed ? mFixedH : getHeight();
        if (w <= 0 || h <= 0) return;
        boolean created = false, changed = w != mSurfaceW || h != mSurfaceH;
        mSurfaceW = w; mSurfaceH = h;
        if (!mCreated) { mCreated = true; created = true; mSurface.meglerRevive(); android.util.Log.d("SurfaceView", getClass().getName() + ": surface created " + w + "x" + h + ", " + callbacks().size() + " callbacks"); for (SurfaceHolder.Callback c : callbacks()) c.surfaceCreated(mHolder); }
        if (created || changed) {
            for (SurfaceHolder.Callback c : callbacks()) c.surfaceChanged(mHolder, mFormat, w, h);
            for (SurfaceHolder.Callback c : callbacks()) if (c instanceof SurfaceHolder.Callback2) ((SurfaceHolder.Callback2) c).surfaceRedrawNeeded(mHolder);
        }
    }
    private void destroy() {
        if (!mCreated) return;
        for (SurfaceHolder.Callback c : callbacks()) c.surfaceDestroyed(mHolder);
        // Told whether or not EGL drew on it: the windows native code has of the surface go with it (core/src/drivers/mg_java_ndk.c).
        mGL = mGLHole = false;
        megler.EGLNative.forget(this);
        // The shell's copy of MediaCodec's pictures for the surface let go (a 1080p picture is some 8 MB there).
        int gpu;
        synchronized (mLock) { gpu = mGpuId; mGpuId = 0; mGpuAt = 0; }
        if (gpu != 0) megler.Gfx.textureGone(gpu);
        synchronized (mLock) { mCreated = false; mHasFrame = false; mLock.notifyAll(); }
    }
    /** Software drawing: a canvas on the back buffer (kept from the last frame, as Android's is). */
    private Canvas lock(Rect dirty) { return lock(dirty, false); }
    public boolean meglerOwnsSurface(Surface surface) { return mSurface == surface; }
    /** MediaCodec clears and redraws the whole surface, so it does not need the previous frame copied into its canvas. */
    public Canvas meglerLockVideoCanvas() { return lock(null, true); }
    private Canvas lock(Rect dirty, boolean video) {
        synchronized (mLock) {
            if (!mCreated) return null;
            while (mLocked) { try { mLock.wait(); } catch (InterruptedException e) { return null; } if (!mCreated) return null; }
            int w = mSurfaceW, h = mSurfaceH;
            if (w <= 0 || h <= 0) return null;
            if (mBack == null || mBack.getWidth() != w || mBack.getHeight() != h) {
                if (mBackCanvas != null) mBackCanvas.meglerRelease();
                mBack = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
                mBackCanvas = null;
                mBackNeedsCopy = mFront != null;
            }
            if (mBackCanvas == null) mBackCanvas = new Canvas(mBack);
            if (mBackNeedsCopy && !video) { mBackCanvas.drawBitmap(mFront, 0, 0, null); mBackNeedsCopy = false; }
            mLocked = true;
            mLockedVideo = video;
            int save = mBackCanvas.save();
            if (dirty != null) { mBackCanvas.clipRect(dirty); }
            mSaveMegler = save;
            return mBackCanvas;
        }
    }
    private int mSaveMegler;
    private void post(Canvas c) {
        synchronized (mLock) {
            if (!mLocked) throw new IllegalStateException("Surface was not locked");
            mBackCanvas.restoreToCount(mSaveMegler);
            // swap: the posted buffer becomes the front, the next lock draws on a copy of it
            Bitmap f = mFront;
            mFront = mBack;
            Canvas fc = mFrontCanvas;
            mFrontCanvas = mBackCanvas;
            mBackCanvas = fc;
            if (f != null && f.getWidth() == mFront.getWidth() && f.getHeight() == mFront.getHeight()) {
                mBack = f;
                mBackNeedsCopy = mLockedVideo;
                if (!mBackNeedsCopy) {
                    if (mBackCanvas == null) mBackCanvas = new Canvas(mBack);
                    mBackCanvas.drawBitmap(mFront, 0, 0, null);
                }
            } else { mBack = null; if (mBackCanvas != null) mBackCanvas.meglerRelease(); mBackCanvas = null; mBackNeedsCopy = false; }
            mHasFrame = true;
            mGpuAt = 0;
            mLocked = false;
            mLock.notifyAll();
        }
        postInvalidate();
    }
    /**
     * A frame that is a whole bitmap (the camera's preview): the front buffer from now on, drawn scaled to the view; the
     * next lockCanvas starts from a copy of it. The producer must not write into it again while it is the front. False when
     * there is no surface, or a canvas of it is locked.
     */
    public boolean meglerPostBitmap(Bitmap b) {
        synchronized (mLock) {
            if (!mCreated || mLocked || b == null) return false;
            mFront = b;
            if (mFrontCanvas != null) mFrontCanvas.meglerRelease();
            mFrontCanvas = null;
            if (mBackCanvas != null) mBackCanvas.meglerRelease();
            mBack = null;
            mBackCanvas = null;
            mBackNeedsCopy = false;
            mHasFrame = true;
            mGpuAt = 0;
            mDrawn = false;
        }
        postInvalidate();
        return true;
    }
    /**
     * The id the shell keeps MediaCodec's pictures for this surface under, decoded on the graphics processor (as a TextureView's
     * texture's, SurfaceTexture.meglerGpuId); 0 while there is no surface, or EGL draws on it.
     */
    public int meglerGpuId() {
        synchronized (mLock) {
            if (!mCreated || mGL) return 0;
            if (mGpuId == 0) mGpuId = android.graphics.SurfaceTexture.meglerNewGpuId();
            return mGpuId;
        }
    }
    /**
     * A picture of the id, w x h, is the shell's now: the surface's newest frame, drawn scaled to the view (cropped to it with
     * VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING). `shown`: the shell has composed the window with it already, the video
     * lying under the views, and the view is not drawn again for it.
     */
    public void meglerGpuFrame(int w, int h, int scaling, boolean shown) {
        mGpuW = w;
        mGpuH = h;
        mGpuScaling = scaling;
        mGpuAt = System.nanoTime();
        if (!shown) postInvalidate();
    }
    /** Whether the window has drawn the last frame posted as a bitmap (true when none waits). */
    public boolean meglerFrameDrawn() { synchronized (mLock) { return mDrawn || !mCreated; } }
    @Override final void meglerDrawSurface(Canvas c) {
        int gpu = mGpuId;
        if (gpu != 0 && mGpuAt != 0 && !mGLHole) {
            int w = getWidth(), h = getHeight(), vw = mGpuW, vh = mGpuH;
            if (mGpuScaling == android.media.MediaCodec.VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING && vw > 0 && vh > 0) {
                float sc = Math.max((float) w / vw, (float) h / vh), sw = vw * sc, sh = vh * sc;
                int save = c.save();
                c.clipRect(0, 0, w, h);
                c.meglerDrawTexture(gpu, (w - sw) / 2, (h - sh) / 2, (w + sw) / 2, (h + sh) / 2, 255);
                c.restoreToCount(save);
            } else {
                c.meglerDrawTexture(gpu, 0, 0, w, h, 255);
            }
            synchronized (mLock) { mDrawn = true; }
            return;
        }
        synchronized (mLock) {
            if (mHasFrame && mFront != null && !mGLHole) {
                if (mFront.getWidth() == getWidth() && mFront.getHeight() == getHeight()) c.drawBitmap(mFront, 0, 0, mBlit);
                else c.drawBitmap(mFront, null, new Rect(0, 0, getWidth(), getHeight()), mBlit);
                mDrawn = true;
                return;
            }
        }
        // A surface EGL draws on under the window lets what is under it show through (the frame is there, under it). One that
        // nothing has drawn yet -- a GLSurfaceView whose renderer never started, a software one before its first frame -- is no
        // hole, as on Android: the views behind it are seen. One on top of the window makes no hole: its frame is over the views.
        if (mGLHole) {
            int width = mFixed ? mFixedW : getWidth(), height = mFixed ? mFixedH : getHeight();
            if (mCreated && width == mSurfaceW && height == mSurfaceH) {
                long sequence = megler.Screen.appliedSurfaceSequence();
                if (sequence != mScreenSequence) {
                    mScreenSequence = sequence;
                    meglerScreenSequenceChanged(sequence);
                }
            } else {
                invalidate();
            }
            if (mSubLayer < 0) c.drawRect(0, 0, getWidth(), getHeight(), mClear);
            // And the core is told where it is, as this picture of the views has it, and how: the frame goes there.
            getLocationOnScreen(mPlace);
            megler.EGLNative.place(this, mPlace[0], mPlace[1], getWidth(), getHeight(), meglerPlaceFlags());
        }
    }
    private final int[] mPlace = new int[2];
    @Override public boolean gatherTransparentRegion(Region r) { return true; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int SURFACE_LIFECYCLE_DEFAULT = 0;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_ATTACHMENT = 2;
    public static final int SURFACE_LIFECYCLE_FOLLOWS_VISIBILITY = 1;
    public void applyTransactionToFrame(android.view.SurfaceControl.Transaction p0) {}
    public void clearChildSurfacePackage() {}
    public android.view.SurfaceControlViewHost.SurfacePackage getChildSurfacePackage() { return null; }
    public int getCompositionOrder() { return (megler.Fill.get(meglerFill, "CompositionOrder") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "CompositionOrder") : 0); }
    public float getCornerRadius() { return (megler.Fill.get(meglerFill, "CornerRadius") instanceof Float ? (Float) megler.Fill.get(meglerFill, "CornerRadius") : 0f); }
    public java.lang.String getName() { return null; }
    public android.view.SurfaceControl getRenderingSurfaceControl() { return null; }
    public android.graphics.Rect getSurfaceRenderPosition() { return null; }
    public boolean isFixedSize() { return false; }
    public void onInitializeAccessibilityNodeInfoInternal(android.view.accessibility.AccessibilityNodeInfo p0) {}
    protected void onProvideStructure(android.view.ViewStructure p0, int p1, int p2) {}
    protected boolean onSetAlpha(int p0) { return false; }
    protected void onSetSurfacePositionAndScale(android.view.SurfaceControl.Transaction p0, android.view.SurfaceControl p1, int p2, int p3, float p4, float p5) {}
    public void requestUpdateSurfacePositionAndScale() {}
    public void setCompositionOrder(int p0) { meglerFill = megler.Fill.put(meglerFill, "CompositionOrder", Integer.valueOf(p0)); }
    public void setCornerRadius(float p0) { meglerFill = megler.Fill.put(meglerFill, "CornerRadius", Float.valueOf(p0)); }
    public void setDesiredHdrHeadroom(float p0) {}
    public void setEnableSurfaceClipping(boolean p0) {}
    public void setResizeBackgroundColor(int p0) {}
    public void setResizeBackgroundColor(android.view.SurfaceControl.Transaction p0, int p1) {}
    public void setSurfaceLifecycle(int p0) {}
    public void setUseAlpha() {}
    public boolean setZOrderedOnTop(boolean p0, boolean p1) { return false; }
    public void surfaceCreated(android.view.SurfaceControl.Transaction p0) {}
    public void surfaceDestroyed() {}
    public void surfaceReplaced(android.view.SurfaceControl.Transaction p0) {}
    public void syncNextFrame(java.util.function.Consumer p0) {}
    protected void updateSurface() {}
    public void vriDrawStarted(boolean p0) {}
    // ---- end of generated members
}
