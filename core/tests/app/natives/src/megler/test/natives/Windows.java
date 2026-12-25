package megler.test.natives;

import android.view.Surface;

/** The class whose native methods are in libwindows.so (jni/windows.c): native code on SurfaceViews' surfaces. */
final class Windows {
    static {
        System.loadLibrary("windows");
    }

    private Windows() {}

    /** The EGL view's surfaceChanged: its window, handed to the renderer (started the first time) when it is a new one. What was found. */
    static native String surfaceChanged(Surface surface, int width, int height);
    /** The EGL view's surfaceDestroyed: the library lets go of the window; the renderer finds out at its next swap. */
    static native void surfaceDestroyed();
    /** How far the renderer has come (jni/windows.c says what each number means). */
    static native int phase();
    /** The renderer ends; waited for. */
    static native void stop();
    /** The lock view's surface drawn in software, in quarters of four colours. What the buffer was. */
    static native String lockPaint(Surface surface);
    /** Its window's dataspace set to BT.709 and read back (ANativeWindow_setBuffersDataSpace, found by dlsym). What each gave. */
    static native String dataSpace(Surface surface);
    /** The size of native code's window of a surface (ANativeWindow_fromSurface), or "no window". */
    static native String windowSize(Surface surface);
    /** A TextureView's surface drawn in software, in quarters of the same colours. What the buffer was. */
    static native String textureLock(Surface surface);
    /** `frames` more frames posted to that surface, as textureLock posts one, one after another; what each lock and post said. */
    static native String texturePost(Surface surface, int frames);
    /** The same drawn once with EGL on the calling thread. What the surface was. */
    static native String textureEgl(Surface surface);
    /** Its EGL surface destroyed by the calling thread while another thread has it current and then draws on it. What each step gave. */
    static native String textureEglElsewhere(Surface surface);
    /** StackTest's: the surface under (0) or over (1) handed to a render thread of its own, started for it; the window's format, -1 when it has one already. */
    static native int stackWindow(int over, Surface surface);
    /** The frames that render thread has swapped. */
    static native int stackFrames(int over);
    /** Both render threads end; waited for. */
    static native void stackStop();
    /** EGL14's display and context in native code, as Rive's renderer has them: a pbuffer of its own, the context current on it. What each step gave. */
    static native String egl14Native(long display, long context);
    /** Native code's current context (eglGetCurrentContext), 0 for none. */
    static native long currentContext();
    /** The context made current by native code on no surface. */
    static native boolean makeCurrent(long display, long context);
    /** EGL14's window surface drawn blue and swapped by native code. What each step gave. */
    static native String egl14Swap(long display, long surface, long context);
}
