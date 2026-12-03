package android.view;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.media.MediaCodec;
import android.media.MediaFormat;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

public class TestSurfaceVideoPost {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void set(Object object, String field, Object value) throws Exception {
        Field f = object.getClass().getDeclaredField(field);
        f.setAccessible(true);
        f.set(object, value);
    }

    private static Object get(Object object, String field) throws Exception {
        Field f = object.getClass().getDeclaredField(field);
        f.setAccessible(true);
        return f.get(object);
    }

    private static Method method(Class<?> cls, String name, Class<?>... types) throws Exception {
        Method m = cls.getDeclaredMethod(name, types);
        m.setAccessible(true);
        return m;
    }

    public static void main(String[] args) throws Exception {
        Field f = sun.misc.Unsafe.class.getDeclaredField("theUnsafe");
        f.setAccessible(true);
        SurfaceView view = (SurfaceView) ((sun.misc.Unsafe) f.get(null)).allocateInstance(SurfaceView.class);
        set(view, "mLock", new Object());
        set(view, "mCreated", true);
        set(view, "mSurfaceW", 16);
        set(view, "mSurfaceH", 16);
        Method lock = method(SurfaceView.class, "lock", android.graphics.Rect.class);
        Method post = method(SurfaceView.class, "post", Canvas.class);
        Surface surface = new Surface();
        surface.meglerView = view;
        surface.mProducer = new Surface.Producer() {
            public Canvas lock(android.graphics.Rect dirty) {
                try { return (Canvas) lock.invoke(view, dirty); } catch (ReflectiveOperationException e) { throw new AssertionError(e); }
            }
            public void post(Canvas canvas) {
                try { post.invoke(view, canvas); } catch (ReflectiveOperationException e) { throw new AssertionError(e); }
            }
            public boolean valid() { return true; }
        };
        set(view, "mSurface", surface);

        MediaCodec codec = MediaCodec.createDecoderByType("video/avc");
        codec.configure(MediaFormat.createVideoFormat("video/avc", 16, 8), surface, (android.media.MediaCrypto) null, 0);
        Class<?> outClass = Class.forName("android.media.MediaCodec$Out");
        java.lang.reflect.Constructor<?> constructor = outClass.getDeclaredConstructor();
        constructor.setAccessible(true);
        Object output = constructor.newInstance();
        Method draw = method(MediaCodec.class, "draw", outClass, long.class);
        megler.MediaCodecNative.inspectFrame = true;
        for (int i = 1; i <= 3; i++) {
            set(output, "frame", (long) i);
            draw.invoke(codec, output, 0L);
            if (i == 1) check(megler.MediaCodecNative.beforeRender == 0xff000000,
                              "new frame is opaque before any native pixels are written");
            check(((Bitmap) get(view, "mFront")).pixel == i, "video front " + i);
        }
        check(Canvas.copies == 0, "video frames must not copy the previous surface");
        check(Canvas.videoDrawMarked && megler.MediaCodecNative.videoDrawDepth == 0, "video draw marker scoped to drawBitmap");
        check(Canvas.clears == 0, "opaque video covering the owned surface skips its clear");
        check(Canvas.created == 2 && Canvas.released == 0, "video reuses one canvas per surface buffer");

        Canvas ordinary = surface.lockCanvas(null);
        check(Canvas.copies == 1 && ordinary.bitmap.pixel == 3, "ordinary lock must receive the latest frame");
        ordinary.drawColor(42);
        surface.unlockCanvasAndPost(ordinary);
        check(Canvas.copies == 2, "ordinary post keeps the next buffer in sync");
        ordinary = surface.lockCanvas(null);
        check(ordinary.bitmap.pixel == 42 && Canvas.copies == 2, "ordinary subsequent lock keeps content");
        surface.unlockCanvasAndPost(ordinary);
        check(Canvas.created == 2 && Canvas.released == 0, "ordinary and video locks reuse both canvases");

        codec.setVideoScalingMode(MediaCodec.VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING);
        set(output, "frame", 4L);
        int copies = Canvas.copies;
        draw.invoke(codec, output, 0L);
        check(Canvas.copies == copies && ((Bitmap) get(view, "mFront")).pixel == 4, "cropped video post");
        check(Canvas.clears == 1, "cropped video covering the owned surface skips its clear");
        check(Canvas.lastDestination.left == -8 && Canvas.lastDestination.top == 0 &&
              Canvas.lastDestination.right == 24 && Canvas.lastDestination.bottom == 16, "crop geometry");

        Surface other = new Surface();
        other.meglerView = view;
        Bitmap fallback = Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888);
        int[] fallbackCalls = new int[2];
        other.mProducer = new Surface.Producer() {
            public Canvas lock(android.graphics.Rect dirty) { fallbackCalls[0]++; return new Canvas(fallback); }
            public void post(Canvas canvas) { fallbackCalls[1]++; }
            public boolean valid() { return true; }
        };
        codec.setOutputSurface(other);
        set(output, "frame", 5L);
        int clears = Canvas.clears;
        draw.invoke(codec, output, 0L);
        check(fallbackCalls[0] == 1 && fallbackCalls[1] == 1 && fallback.pixel == 5,
              "unrelated producer uses its own canvas");
        check(Canvas.clears == clears + 1, "unrelated producer keeps its clear");
        Canvas.failBitmap = true;
        try {
            draw.invoke(codec, output, 0L);
            throw new AssertionError("drawing should fail");
        } catch (java.lang.reflect.InvocationTargetException e) {
            check(e.getCause() instanceof IllegalStateException, "drawing propagates failures");
        } finally { Canvas.failBitmap = false; }
        check(megler.MediaCodecNative.videoDrawDepth == 0, "video draw marker cleared after failure");
        codec.setOutputSurface(surface);
        set(view, "mSurfaceW", 32);
        ordinary = surface.lockCanvas(null);
        check(ordinary.bitmap.getWidth() == 32 && ordinary.bitmap.pixel == 4, "resize copies latest front");
        surface.unlockCanvasAndPost(ordinary);
        ordinary = surface.lockCanvas(null);
        surface.unlockCanvasAndPost(ordinary);

        Bitmap external = Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888);
        external.pixel = 7;
        int released = Canvas.released;
        check(view.meglerPostBitmap(external), "external bitmap post");
        check(Canvas.released == released + 2, "external bitmap retires both owned canvases");
        ordinary = surface.lockCanvas(null);
        check(ordinary.bitmap.pixel == 7, "external frame copied on ordinary lock");
        surface.unlockCanvasAndPost(ordinary);
        set(view, "mCreated", false);
        check(view.meglerLockVideoCanvas() == null, "destroyed surface cannot be locked");
        set(view, "mCreated", true);
        set(output, "frame", 6L);
        draw.invoke(codec, output, 0L);
        check(((Bitmap) get(view, "mFront")).pixel == 6, "video after surface recreation");
        ordinary = surface.lockCanvas(null);
        check(ordinary.bitmap.pixel == 6, "ordinary lock after recreation");
        surface.unlockCanvasAndPost(ordinary);
        android.util.Log.count = 0;
        Method log = method(MediaCodec.class, "logVideoMetrics", String.class);
        log.invoke(null, "first\nsecond");
        check(android.util.Log.count == 2 && "first".equals(android.util.Log.first) &&
              "second".equals(android.util.Log.last), "slow metrics are logged as separate records");
        System.out.println("Surface video post checks passed");
    }
}
