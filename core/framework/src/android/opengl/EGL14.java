package android.opengl;

/**
 * EGL 1.4 for Java as Android has it: a thin layer over the native EGL (core/src/drivers/mg_java_gl.c, "EGL14"), whose handles
 * are its own -- an object's getNativeHandle() is the handle native code would have, and a handle native code made is one EGL14
 * takes. A window surface is native code's window surface on the Surface's window (ANativeWindow_fromSurface's): a Surface, a
 * SurfaceView, a SurfaceHolder or a SurfaceTexture, as on Android. EGL10 (javax.microedition.khronos.egl, MeglerEGL) and
 * GLSurfaceView are Megler's own, over megler.EGLNative; their contexts and pbuffers are the native EGL's too, so that EGL14's
 * eglGetCurrentContext in a renderer gives the GLSurfaceView's context.
 */
public class EGL14 {
    public static final int EGL_ALPHA_MASK_SIZE = 12350;
    public static final int EGL_ALPHA_SIZE = 12321;
    public static final int EGL_BACK_BUFFER = 12420;
    public static final int EGL_BAD_ACCESS = 12290;
    public static final int EGL_BAD_ALLOC = 12291;
    public static final int EGL_BAD_ATTRIBUTE = 12292;
    public static final int EGL_BAD_CONFIG = 12293;
    public static final int EGL_BAD_CONTEXT = 12294;
    public static final int EGL_BAD_CURRENT_SURFACE = 12295;
    public static final int EGL_BAD_DISPLAY = 12296;
    public static final int EGL_BAD_MATCH = 12297;
    public static final int EGL_BAD_NATIVE_PIXMAP = 12298;
    public static final int EGL_BAD_NATIVE_WINDOW = 12299;
    public static final int EGL_BAD_PARAMETER = 12300;
    public static final int EGL_BAD_SURFACE = 12301;
    public static final int EGL_BIND_TO_TEXTURE_RGB = 12345;
    public static final int EGL_BIND_TO_TEXTURE_RGBA = 12346;
    public static final int EGL_BLUE_SIZE = 12322;
    public static final int EGL_BUFFER_DESTROYED = 12437;
    public static final int EGL_BUFFER_PRESERVED = 12436;
    public static final int EGL_BUFFER_SIZE = 12320;
    public static final int EGL_CLIENT_APIS = 12429;
    public static final int EGL_COLOR_BUFFER_TYPE = 12351;
    public static final int EGL_CONFIG_CAVEAT = 12327;
    public static final int EGL_CONFIG_ID = 12328;
    public static final int EGL_CONFORMANT = 12354;
    public static final int EGL_CONTEXT_CLIENT_TYPE = 12439;
    public static final int EGL_CONTEXT_CLIENT_VERSION = 12440;
    public static final int EGL_CONTEXT_LOST = 12302;
    public static final int EGL_CORE_NATIVE_ENGINE = 12379;
    public static final int EGL_DEFAULT_DISPLAY = 0;
    public static final int EGL_DEPTH_SIZE = 12325;
    public static final int EGL_DISPLAY_SCALING = 10000;
    public static final int EGL_DRAW = 12377;
    public static final int EGL_EXTENSIONS = 12373;
    public static final int EGL_FALSE = 0;
    public static final int EGL_GREEN_SIZE = 12323;
    public static final int EGL_HEIGHT = 12374;
    public static final int EGL_HORIZONTAL_RESOLUTION = 12432;
    public static final int EGL_LARGEST_PBUFFER = 12376;
    public static final int EGL_LEVEL = 12329;
    public static final int EGL_LUMINANCE_BUFFER = 12431;
    public static final int EGL_LUMINANCE_SIZE = 12349;
    public static final int EGL_MATCH_NATIVE_PIXMAP = 12353;
    public static final int EGL_MAX_PBUFFER_HEIGHT = 12330;
    public static final int EGL_MAX_PBUFFER_PIXELS = 12331;
    public static final int EGL_MAX_PBUFFER_WIDTH = 12332;
    public static final int EGL_MAX_SWAP_INTERVAL = 12348;
    public static final int EGL_MIN_SWAP_INTERVAL = 12347;
    public static final int EGL_MIPMAP_LEVEL = 12419;
    public static final int EGL_MIPMAP_TEXTURE = 12418;
    public static final int EGL_MULTISAMPLE_RESOLVE = 12441;
    public static final int EGL_MULTISAMPLE_RESOLVE_BOX = 12443;
    public static final int EGL_MULTISAMPLE_RESOLVE_BOX_BIT = 512;
    public static final int EGL_MULTISAMPLE_RESOLVE_DEFAULT = 12442;
    public static final int EGL_NATIVE_RENDERABLE = 12333;
    public static final int EGL_NATIVE_VISUAL_ID = 12334;
    public static final int EGL_NATIVE_VISUAL_TYPE = 12335;
    public static final int EGL_NONE = 12344;
    public static final int EGL_NON_CONFORMANT_CONFIG = 12369;
    public static final int EGL_NOT_INITIALIZED = 12289;
    public static final int EGL_NO_TEXTURE = 12380;
    public static final int EGL_OPENGL_API = 12450;
    public static final int EGL_OPENGL_BIT = 8;
    public static final int EGL_OPENGL_ES2_BIT = 4;
    public static final int EGL_OPENGL_ES_API = 12448;
    public static final int EGL_OPENGL_ES_BIT = 1;
    public static final int EGL_OPENVG_API = 12449;
    public static final int EGL_OPENVG_BIT = 2;
    public static final int EGL_OPENVG_IMAGE = 12438;
    public static final int EGL_PBUFFER_BIT = 1;
    public static final int EGL_PIXEL_ASPECT_RATIO = 12434;
    public static final int EGL_PIXMAP_BIT = 2;
    public static final int EGL_READ = 12378;
    public static final int EGL_RED_SIZE = 12324;
    public static final int EGL_RENDERABLE_TYPE = 12352;
    public static final int EGL_RENDER_BUFFER = 12422;
    public static final int EGL_RGB_BUFFER = 12430;
    public static final int EGL_SAMPLES = 12337;
    public static final int EGL_SAMPLE_BUFFERS = 12338;
    public static final int EGL_SINGLE_BUFFER = 12421;
    public static final int EGL_SLOW_CONFIG = 12368;
    public static final int EGL_STENCIL_SIZE = 12326;
    public static final int EGL_SUCCESS = 12288;
    public static final int EGL_SURFACE_TYPE = 12339;
    public static final int EGL_SWAP_BEHAVIOR = 12435;
    public static final int EGL_SWAP_BEHAVIOR_PRESERVED_BIT = 1024;
    public static final int EGL_TEXTURE_2D = 12383;
    public static final int EGL_TEXTURE_FORMAT = 12416;
    public static final int EGL_TEXTURE_RGB = 12381;
    public static final int EGL_TEXTURE_RGBA = 12382;
    public static final int EGL_TEXTURE_TARGET = 12417;
    public static final int EGL_TRANSPARENT_BLUE_VALUE = 12341;
    public static final int EGL_TRANSPARENT_GREEN_VALUE = 12342;
    public static final int EGL_TRANSPARENT_RED_VALUE = 12343;
    public static final int EGL_TRANSPARENT_RGB = 12370;
    public static final int EGL_TRANSPARENT_TYPE = 12340;
    public static final int EGL_TRUE = 1;
    public static final int EGL_VENDOR = 12371;
    public static final int EGL_VERSION = 12372;
    public static final int EGL_VERTICAL_RESOLUTION = 12433;
    public static final int EGL_VG_ALPHA_FORMAT = 12424;
    public static final int EGL_VG_ALPHA_FORMAT_NONPRE = 12427;
    public static final int EGL_VG_ALPHA_FORMAT_PRE = 12428;
    public static final int EGL_VG_ALPHA_FORMAT_PRE_BIT = 64;
    public static final int EGL_VG_COLORSPACE = 12423;
    public static final int EGL_VG_COLORSPACE_LINEAR = 12426;
    public static final int EGL_VG_COLORSPACE_LINEAR_BIT = 32;
    public static final int EGL_VG_COLORSPACE_sRGB = 12425;
    public static final int EGL_WIDTH = 12375;
    public static final int EGL_WINDOW_BIT = 4;

    public static final EGLContext EGL_NO_CONTEXT = new EGLContext(0);
    public static final EGLDisplay EGL_NO_DISPLAY = new EGLDisplay(0);
    public static final EGLSurface EGL_NO_SURFACE = new EGLSurface(0);

    public EGL14() {}

    private static native int nGetError();
    private static native long nGetDisplay();
    private static native boolean nInitialize(long dpy, int[] version);
    private static native boolean nTerminate(long dpy);
    private static native String nQueryString(long dpy, int name);
    private static native boolean nGetConfigs(long dpy, long[] configs, int size, int[] num);
    private static native boolean nChooseConfig(long dpy, int[] attribs, long[] configs, int size, int[] num);
    private static native boolean nGetConfigAttrib(long dpy, long config, int attr, int[] value);
    private static native long nCreateWindowSurface(long dpy, long config, Object surface, int[] attribs);
    private static native long nCreatePbufferSurface(long dpy, long config, int[] attribs);
    private static native boolean nDestroySurface(long dpy, long surface);
    private static native boolean nQuerySurface(long dpy, long surface, int attr, int[] value);
    private static native boolean nBindAPI(int api);
    private static native int nQueryAPI();
    private static native boolean nWaitClient();
    private static native boolean nReleaseThread();
    private static native boolean nSurfaceAttrib(long dpy, long surface, int attr, int value);
    private static native boolean nBindTexImage(long dpy, long surface, int buffer);
    private static native boolean nReleaseTexImage(long dpy, long surface, int buffer);
    private static native boolean nSwapInterval(long dpy, int interval);
    private static native long nCreateContext(long dpy, long config, long share, int[] attribs);
    private static native boolean nDestroyContext(long dpy, long context);
    private static native boolean nMakeCurrent(long dpy, long draw, long read, long context);
    private static native long nGetCurrentContext();
    private static native long nGetCurrentSurface(int which);
    private static native long nGetCurrentDisplay();
    private static native boolean nQueryContext(long dpy, long context, int attr, int[] value);
    private static native boolean nWaitGL();
    private static native boolean nWaitNative(int engine);
    private static native boolean nSwapBuffers(long dpy, long surface);
    private static native boolean nPresentationTime(long dpy, long surface, long nanoseconds);

    private static long h(EGLObjectHandle o) { return o == null ? 0 : o.getNativeHandle(); }
    private static EGLDisplay display(long h) { return h == 0 ? EGL_NO_DISPLAY : new EGLDisplay(h); }
    private static EGLContext context(long h) { return h == 0 ? EGL_NO_CONTEXT : new EGLContext(h); }
    private static EGLSurface surface(long h) { return h == 0 ? EGL_NO_SURFACE : new EGLSurface(h); }

    /* Android's own checks of the arrays it is given, in its words. */
    private static void need(boolean ok, String what) { if (!ok) throw new IllegalArgumentException(what); }
    /* An attribute list from its offset on, which must end with EGL_NONE (null: none at all). */
    private static int[] attribs(int[] a, int off) {
        if (a == null) return null;
        need(off >= 0, "offset < 0");
        need(off <= a.length, "length - offset < 0");
        int n = -1;
        for (int i = off; i < a.length; i += 2) if (a[i] == EGL_NONE) { n = i - off + 1; break; }
        need(n > 0, "attrib_list must contain EGL_NONE!");
        int[] r = new int[n];
        System.arraycopy(a, off, r, 0, n);
        return r;
    }
    private static void one(int[] value, int off, int v) {
        need(value != null, "value == null");
        need(off >= 0 && off < value.length, "length - offset < 1 < needed");
        value[off] = v;
    }

    public static int eglGetError() { return nGetError(); }
    public static EGLDisplay eglGetDisplay(int id) { return display(nGetDisplay()); }
    public static EGLDisplay eglGetDisplay(long id) {
        if (id != (int) id) throw new UnsupportedOperationException("eglGetDisplay");
        return eglGetDisplay((int) id);
    }
    public static boolean eglInitialize(EGLDisplay dpy, int[] major, int majorOff, int[] minor, int minorOff) {
        int[] v = new int[2];
        boolean ok = nInitialize(h(dpy), v);
        if (ok && major != null) one(major, majorOff, v[0]);
        if (ok && minor != null) one(minor, minorOff, v[1]);
        return ok;
    }
    public static boolean eglTerminate(EGLDisplay dpy) { return nTerminate(h(dpy)); }
    public static String eglQueryString(EGLDisplay dpy, int name) { return nQueryString(h(dpy), name); }
    private static void configsOut(long[] got, EGLConfig[] configs, int off, int[] num, int numOff, int[] n) {
        if (configs != null) for (int i = 0; i < n[0] && i < got.length; i++) configs[off + i] = got[i] == 0 ? null : new EGLConfig(got[i]);
        one(num, numOff, n[0]);
    }
    public static boolean eglGetConfigs(EGLDisplay dpy, EGLConfig[] configs, int off, int size, int[] num, int numOff) {
        if (configs != null) need(off >= 0 && configs.length - off >= size, "length - configsOffset < configSize < needed");
        long[] got = configs != null ? new long[Math.max(0, size)] : null;
        int[] n = new int[1];
        boolean ok = nGetConfigs(h(dpy), got, configs != null ? size : 0, n);
        if (ok) configsOut(got == null ? new long[0] : got, configs, off, num, numOff, n);
        return ok;
    }
    public static boolean eglChooseConfig(EGLDisplay dpy, int[] attribs, int attribsOff, EGLConfig[] configs, int off, int size, int[] num, int numOff) {
        if (configs != null) need(off >= 0 && configs.length - off >= size, "length - configsOffset < configSize < needed");
        long[] got = configs != null ? new long[Math.max(0, size)] : null;
        int[] n = new int[1];
        boolean ok = nChooseConfig(h(dpy), attribs(attribs, attribsOff), got, configs != null ? size : 0, n);
        if (ok) configsOut(got == null ? new long[0] : got, configs, off, num, numOff, n);
        return ok;
    }
    public static boolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig cfg, int attr, int[] value, int off) {
        int[] v = new int[1];
        boolean ok = nGetConfigAttrib(h(dpy), h(cfg), attr, v);
        if (ok) one(value, off, v[0]);
        return ok;
    }
    /* The Surface a window is: Android takes a Surface, a SurfaceView, a SurfaceHolder or a SurfaceTexture. */
    private static android.view.Surface surfaceOf(Object win) {
        if (win instanceof android.view.Surface) return (android.view.Surface) win;
        if (win instanceof android.view.SurfaceView) return ((android.view.SurfaceView) win).getHolder().getSurface();
        if (win instanceof android.view.SurfaceHolder) return ((android.view.SurfaceHolder) win).getSurface();
        if (win instanceof android.graphics.SurfaceTexture) return new android.view.Surface((android.graphics.SurfaceTexture) win);
        throw new UnsupportedOperationException("eglCreateWindowSurface() can only be called with an instance of Surface, SurfaceView, SurfaceTexture or SurfaceHolder at the moment, this will be fixed later.");
    }
    public static EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig cfg, Object win, int[] attribs, int off) {
        return surface(nCreateWindowSurface(h(dpy), h(cfg), surfaceOf(win), attribs(attribs, off)));
    }
    public static EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig cfg, int[] attribs, int off) {
        return surface(nCreatePbufferSurface(h(dpy), h(cfg), attribs(attribs, off)));
    }
    public static EGLSurface eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig cfg, int pixmap, int[] attribs, int off) {
        throw new UnsupportedOperationException("eglCreatePixmapSurface");
    }
    public static EGLSurface eglCreatePbufferFromClientBuffer(EGLDisplay dpy, int type, int buffer, EGLConfig cfg, int[] attribs, int off) { return EGL_NO_SURFACE; }
    public static EGLSurface eglCreatePbufferFromClientBuffer(EGLDisplay dpy, int type, long buffer, EGLConfig cfg, int[] attribs, int off) { return EGL_NO_SURFACE; }
    public static boolean eglDestroySurface(EGLDisplay dpy, EGLSurface s) { return nDestroySurface(h(dpy), h(s)); }
    public static boolean eglQuerySurface(EGLDisplay dpy, EGLSurface s, int attr, int[] value, int off) {
        int[] v = new int[1];
        boolean ok = nQuerySurface(h(dpy), h(s), attr, v);
        if (ok) one(value, off, v[0]);
        return ok;
    }
    public static boolean eglBindAPI(int api) { return nBindAPI(api); }
    public static int eglQueryAPI() { return nQueryAPI(); }
    public static boolean eglWaitClient() { return nWaitClient(); }
    public static boolean eglReleaseThread() { return nReleaseThread(); }
    public static boolean eglSurfaceAttrib(EGLDisplay dpy, EGLSurface s, int attr, int value) { return nSurfaceAttrib(h(dpy), h(s), attr, value); }
    public static boolean eglBindTexImage(EGLDisplay dpy, EGLSurface s, int buffer) { return nBindTexImage(h(dpy), h(s), buffer); }
    public static boolean eglReleaseTexImage(EGLDisplay dpy, EGLSurface s, int buffer) { return nReleaseTexImage(h(dpy), h(s), buffer); }
    public static boolean eglSwapInterval(EGLDisplay dpy, int interval) { return nSwapInterval(h(dpy), interval); }
    public static EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig cfg, EGLContext share, int[] attribs, int off) {
        return context(nCreateContext(h(dpy), h(cfg), h(share), attribs(attribs, off)));
    }
    public static boolean eglDestroyContext(EGLDisplay dpy, EGLContext c) { return nDestroyContext(h(dpy), h(c)); }
    public static boolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext c) { return nMakeCurrent(h(dpy), h(draw), h(read), h(c)); }
    public static EGLContext eglGetCurrentContext() { return context(nGetCurrentContext()); }
    public static EGLSurface eglGetCurrentSurface(int which) { return surface(nGetCurrentSurface(which)); }
    public static EGLDisplay eglGetCurrentDisplay() { return display(nGetCurrentDisplay()); }
    public static boolean eglQueryContext(EGLDisplay dpy, EGLContext c, int attr, int[] value, int off) {
        int[] v = new int[1];
        boolean ok = nQueryContext(h(dpy), h(c), attr, v);
        if (ok) one(value, off, v[0]);
        return ok;
    }
    public static boolean eglWaitGL() { return nWaitGL(); }
    public static boolean eglWaitNative(int engine) { return nWaitNative(engine); }
    public static boolean eglSwapBuffers(EGLDisplay dpy, EGLSurface s) { return nSwapBuffers(h(dpy), h(s)); }
    public static boolean eglCopyBuffers(EGLDisplay dpy, EGLSurface s, int target) { throw new UnsupportedOperationException("eglCopyBuffers"); }

    /** EGLExt.eglPresentationTimeANDROID's (the framework's overlay of EGLExt). */
    static boolean meglerPresentationTime(EGLDisplay dpy, EGLSurface s, long nanoseconds) { return nPresentationTime(h(dpy), h(s), nanoseconds); }
}
