package megler.test.natives;

import android.content.Context;
import android.graphics.SurfaceTexture;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.TextureView;
import android.view.ViewGroup;
import android.widget.LinearLayout;

/**
 * Native code on two SurfaceViews and a TextureView side by side (Windows, jni/windows.c): on the left one a render thread of
 * the library's own draws with EGL on the window ANativeWindow_fromSurface gave for its surface; the middle one is drawn in
 * software through ANativeWindow_lock each time its surface changes; the TextureView's texture is drawn through a Surface made
 * on it, in software when it is there and once with EGL after the first tap. The renderer's progress (Windows.phase) is said in
 * the log with where the views are; the test (core/tests/mg_java_tests.c, run_natives) looks at the window's picture and taps,
 * and each tap takes the next step: after phase 1 the EGL view's surface is given a fixed size of half the view's (the same
 * window, resized: the renderer's surface follows at its next swap), after phase 2 the view is taken out of the window (its
 * surface destroyed while the renderer swaps), after phase 3 it is put back (a new surface, a new window).
 */
final class WindowTest {
    private static final String T = "NativesWindow";
    private final Handler main = new Handler(Looper.getMainLooper());
    private final LinearLayout row;
    private final SurfaceView eglView, lockView;
    private final TextureView textureView;
    private Surface textureSurface;
    private int said, acted, fullWidth, fullHeight, textureUpdates;
    private boolean texturePosted;
    private boolean ended;
    /** What the tap after the last step does (Main: StackTest's views added). */
    Runnable afterLast;

    WindowTest(Context c) {
        row = new LinearLayout(c);
        row.setOrientation(LinearLayout.HORIZONTAL);
        eglView = new SurfaceView(c);
        lockView = new SurfaceView(c);
        eglView.getHolder().addCallback(new SurfaceHolder.Callback() {
            public void surfaceCreated(SurfaceHolder h) { Log.i(T, "surface-created"); }
            public void surfaceChanged(SurfaceHolder h, int format, int w, int ht) {
                Log.i(T, "surface-changed " + w + "x" + ht + " " + Windows.surfaceChanged(h.getSurface(), w, ht));
            }
            public void surfaceDestroyed(SurfaceHolder h) {
                Windows.surfaceDestroyed();
                Log.i(T, "surface-destroyed");
            }
        });
        lockView.getHolder().addCallback(new SurfaceHolder.Callback() {
            public void surfaceCreated(SurfaceHolder h) {}
            public void surfaceChanged(SurfaceHolder h, int format, int w, int ht) {
                Log.i(T, "lock " + w + "x" + ht + " " + Windows.lockPaint(h.getSurface()));
                Log.i(T, "dataspace " + Windows.dataSpace(h.getSurface()));
                /* A Surface on a child of the view's SurfaceControl, as GeckoView draws (issue #71): native code's window of it
                   is the view's. */
                Surface child = new Surface(new android.view.SurfaceControl.Builder().setParent(lockView.getSurfaceControl()).setName("child").build());
                Log.i(T, "child-window " + w + "x" + ht + " " + Windows.windowSize(child) + " valid=" + child.isValid());
                /* A control of no parent, a Surface on it handed out, and the control put under the view's afterwards, as
                   Facebook's full-screen video does (GrootControlSurfaceView): no window before the reparent is applied, the
                   view's once it is, none when the control is taken out again. */
                android.view.SurfaceControl loose = new android.view.SurfaceControl.Builder().setName("loose").setBufferSize(0, 0).build();
                Surface late = new Surface(loose);
                String before = Windows.windowSize(late);
                android.view.SurfaceControl.Transaction t = new android.view.SurfaceControl.Transaction().reparent(loose, lockView.getSurfaceControl());
                String unapplied = Windows.windowSize(late);
                t.apply();
                t.close();
                String applied = Windows.windowSize(late);
                new android.view.SurfaceControl.Transaction().reparent(loose, null).apply();
                Log.i(T, "reparent-window " + w + "x" + ht + " before=" + before + " unapplied=" + unapplied + " applied=" + applied + " detached="
                         + Windows.windowSize(late));
            }
            public void surfaceDestroyed(SurfaceHolder h) {}
        });
        textureView = new TextureView(c);
        textureView.setSurfaceTextureListener(new TextureView.SurfaceTextureListener() {
            public void onSurfaceTextureAvailable(SurfaceTexture t, int w, int h) {
                textureSurface = new Surface(t);
                Log.i(T, "texture-lock " + w + "x" + h + " " + Windows.textureLock(textureSurface));
                /* The frame the texture keeps is the size the producer asked for, not the view's. */
                try {
                    android.graphics.Bitmap f = (android.graphics.Bitmap) t.getClass().getMethod("meglerFront").invoke(t);
                    Log.i(T, "texture-front " + (f == null ? "none" : f.getWidth() + "x" + f.getHeight()));
                } catch (ReflectiveOperationException e) {
                    Log.i(T, "texture-front " + e);
                }
            }
            public void onSurfaceTextureSizeChanged(SurfaceTexture t, int w, int h) {}
            public boolean onSurfaceTextureDestroyed(SurfaceTexture t) { return true; }
            /*
             * Told of each new frame the view draws, as Android's TextureView tells it at each draw that took one. After the
             * first frame was drawn, three more are posted before the view draws again -- the texture's three bitmaps taking
             * turns, the one in front then is the one it drew -- and the listener is to hear of them at that draw (Facebook's
             * feed video, whose views drew at half its producer's rate, heard of none for seconds: 0.1.0.934).
             */
            public void onSurfaceTextureUpdated(SurfaceTexture t) {
                textureUpdates++;
                Log.i(T, "texture-updated " + textureUpdates + (texturePosted ? " after-posts" : "") + (acted > 0 ? " tapped" : ""));
                if (textureUpdates == 1 && textureSurface != null)
                    main.post(() -> {
                        String posts = Windows.texturePost(textureSurface, 3);
                        texturePosted = true;
                        Log.i(T, "texture-posts " + posts);
                    });
            }
        });
        row.addView(eglView, weighted());
        row.addView(lockView, weighted());
        row.addView(textureView, weighted());
        main.postDelayed(this::poll, 100);
    }

    private static LinearLayout.LayoutParams weighted() { return new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1); }

    ViewGroup view() { return row; }

    private static String where(android.view.View v) {
        int[] at = new int[2];
        v.getLocationOnScreen(at);
        return at[0] + "," + at[1] + "," + v.getWidth() + "x" + v.getHeight();
    }

    private void poll() {
        if (ended) return;
        int phase = Windows.phase();
        if (phase > said) {
            said = phase;
            Log.i(T, "phase " + phase + " egl=" + (eglView.getParent() != null ? where(eglView) : "gone") + " lock=" + where(lockView) + " texture=" + where(textureView));
        }
        main.postDelayed(this::poll, 100);
    }

    /** The test's tap: the step after the phase last said. */
    void tapped() {
        if (acted >= said) return;
        acted = said;
        Log.i(T, "tapped after phase " + acted);
        if (acted == 1) {
            if (textureSurface != null) Log.i(T, "egl14 " + egl14(textureSurface));
            if (textureSurface != null) Log.i(T, "texture-egl-elsewhere " + Windows.textureEglElsewhere(textureSurface));
            if (textureSurface != null) Log.i(T, "texture-egl " + Windows.textureEgl(textureSurface));
            fullWidth = eglView.getWidth();
            fullHeight = eglView.getHeight();
            eglView.getHolder().setFixedSize(fullWidth / 2, fullHeight / 2);
        } else if (acted == 2) {
            row.removeView(eglView);
        } else if (acted == 3) {
            row.addView(eglView, 0, weighted());
        } else if (acted == 4 && afterLast != null) {
            afterLast.run();
        }
    }

    /*
     * EGL14 and native code on one EGL, as on Android, where EGL14's handles are libEGL's (Rive's renderer, Spotify's Wrapped
     * cards, works so): the display, a configuration (Rive's: OpenGL ES 2, pbuffer and window, 8 bits a channel, no depth, 8
     * bits of stencil) and a context made through EGL14, their getNativeHandle() given to native code, which makes a pbuffer of
     * its own for the context by its EGL_CONFIG_ID and makes it current there (Windows.egl14Native). Then which context is
     * current, asked from each side of the other's eglMakeCurrent. Then a window surface made through EGL14 on the
     * TextureView's Surface, drawn blue and swapped by native code, and the texture's frame looked at; EGLExt's presentation
     * time taken for it. "ok" when every step did as on Android.
     */
    private String egl14(Surface surface) {
        android.opengl.EGLDisplay d = android.opengl.EGL14.eglGetDisplay(android.opengl.EGL14.EGL_DEFAULT_DISPLAY);
        int[] version = new int[2];
        boolean init = android.opengl.EGL14.eglInitialize(d, version, 0, version, 1);
        int[] attribs = { android.opengl.EGL14.EGL_RENDERABLE_TYPE, android.opengl.EGL14.EGL_OPENGL_ES2_BIT, android.opengl.EGL14.EGL_SURFACE_TYPE,
            android.opengl.EGL14.EGL_PBUFFER_BIT | android.opengl.EGL14.EGL_WINDOW_BIT, android.opengl.EGL14.EGL_RED_SIZE, 8, android.opengl.EGL14.EGL_GREEN_SIZE, 8,
            android.opengl.EGL14.EGL_BLUE_SIZE, 8, android.opengl.EGL14.EGL_ALPHA_SIZE, 8, android.opengl.EGL14.EGL_DEPTH_SIZE, 0,
            android.opengl.EGL14.EGL_STENCIL_SIZE, 8, android.opengl.EGL14.EGL_NONE };
        android.opengl.EGLConfig[] configs = new android.opengl.EGLConfig[1];
        int[] n = new int[1];
        boolean chose = android.opengl.EGL14.eglChooseConfig(d, attribs, 0, configs, 0, 1, n, 0) && n[0] == 1 && configs[0] != null;
        if (!init || !chose) return "FAILED init=" + init + " chose=" + chose + " error=0x" + Integer.toHexString(android.opengl.EGL14.eglGetError());
        android.opengl.EGLContext ctx = android.opengl.EGL14.eglCreateContext(d, configs[0], android.opengl.EGL14.EGL_NO_CONTEXT,
            new int[] { android.opengl.EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, android.opengl.EGL14.EGL_NONE }, 0);
        String inNative = Windows.egl14Native(d.getNativeHandle(), ctx.getNativeHandle());
        // Java's current context, seen by native code; native code's, seen by Java.
        android.opengl.EGLSurface pb = android.opengl.EGL14.eglCreatePbufferSurface(d, configs[0], new int[] { android.opengl.EGL14.EGL_WIDTH, 4,
            android.opengl.EGL14.EGL_HEIGHT, 4, android.opengl.EGL14.EGL_NONE }, 0);
        boolean javaMade = android.opengl.EGL14.eglMakeCurrent(d, pb, pb, ctx);
        boolean nativeSees = Windows.currentContext() == ctx.getNativeHandle();
        android.opengl.EGL14.eglMakeCurrent(d, android.opengl.EGL14.EGL_NO_SURFACE, android.opengl.EGL14.EGL_NO_SURFACE, android.opengl.EGL14.EGL_NO_CONTEXT);
        boolean nativeMade = Windows.makeCurrent(d.getNativeHandle(), ctx.getNativeHandle());
        boolean javaSees = android.opengl.EGL14.eglGetCurrentContext().equals(ctx) && android.opengl.EGL14.eglGetCurrentDisplay().equals(d);
        android.opengl.EGL14.eglMakeCurrent(d, android.opengl.EGL14.EGL_NO_SURFACE, android.opengl.EGL14.EGL_NO_SURFACE, android.opengl.EGL14.EGL_NO_CONTEXT);
        android.opengl.EGL14.eglDestroySurface(d, pb);
        // A window surface of EGL14's, drawn and swapped by native code: its frame reaches the texture.
        android.opengl.EGLSurface win = android.opengl.EGL14.eglCreateWindowSurface(d, configs[0], surface, new int[] { android.opengl.EGL14.EGL_NONE }, 0);
        boolean presented = win != android.opengl.EGL14.EGL_NO_SURFACE && android.opengl.EGLExt.eglPresentationTimeANDROID(d, win, 16_666_667L);
        String swapped = win == android.opengl.EGL14.EGL_NO_SURFACE ? "no surface, error=0x" + Integer.toHexString(android.opengl.EGL14.eglGetError())
            : Windows.egl14Swap(d.getNativeHandle(), win.getNativeHandle(), ctx.getNativeHandle());
        String frame = frameColour();
        if (win != android.opengl.EGL14.EGL_NO_SURFACE) android.opengl.EGL14.eglDestroySurface(d, win);
        android.opengl.EGL14.eglDestroyContext(d, ctx);
        boolean ok = inNative.contains("queried=1 config=1 pbuffer=1 made=1 same=1 released=1") && javaMade && nativeSees && nativeMade && javaSees
            && presented && swapped.contains("made=1 swapped=1") && frame.equals("#0000ff");
        return (ok ? "ok" : "FAILED") + " native=[" + inNative + "] java-made=" + javaMade + " native-sees=" + nativeSees + " native-made=" + nativeMade
            + " java-sees=" + javaSees + " presented=" + presented + " swap=[" + swapped + "] frame=" + frame;
    }

    /** The middle pixel of the frame the TextureView's texture keeps now (SurfaceTexture.meglerFront), as #rrggbb. */
    private String frameColour() {
        try {
            SurfaceTexture t = textureView.getSurfaceTexture();
            android.graphics.Bitmap f = t == null ? null : (android.graphics.Bitmap) t.getClass().getMethod("meglerFront").invoke(t);
            return f == null ? "none" : String.format("#%06x", f.getPixel(f.getWidth() / 2, f.getHeight() / 2) & 0xFFFFFF);
        } catch (ReflectiveOperationException e) {
            return e.toString();
        }
    }

    void end() {
        ended = true;
        Windows.stop();
        Log.i(T, "stopped");
    }
}
