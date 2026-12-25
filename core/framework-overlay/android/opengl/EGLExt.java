// Overlay of core/framework/gen-src/android/opengl/EGLExt.java (tools/build-framework.sh), the stub genstubs.py made. It differs in
// eglPresentationTimeANDROID, which is the native EGL's (EGL14.meglerPresentationTime): the stub's answered true and did
// nothing. Where this EGL has no EGL_ANDROID_presentation_time the frame is shown when it is swapped, and the call is taken, as
// before. Everything else is the stub's.
package android.opengl;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class EGLExt {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final int EGL_CONTEXT_FLAGS_KHR = 12540;
    public static final int EGL_CONTEXT_MAJOR_VERSION_KHR = 12440;
    public static final int EGL_CONTEXT_MINOR_VERSION_KHR = 12539;
    public static final int EGL_NO_NATIVE_FENCE_FD_ANDROID = -1;
    public static final int EGL_OPENGL_ES3_BIT_KHR = 64;
    public static final int EGL_RECORDABLE_ANDROID = 12610;
    public static final int EGL_SYNC_NATIVE_FENCE_ANDROID = 12612;
    public static final int EGL_SYNC_NATIVE_FENCE_FD_ANDROID = 12613;
    public static final int EGL_SYNC_NATIVE_FENCE_SIGNALED_ANDROID = 12614;
    public EGLExt() {}
    public static android.hardware.SyncFence eglDupNativeFenceFDANDROID(android.opengl.EGLDisplay p0, android.opengl.EGLSync p1) { return null; }
    public static boolean eglPresentationTimeANDROID(android.opengl.EGLDisplay p0, android.opengl.EGLSurface p1, long p2) { return EGL14.meglerPresentationTime(p0, p1, p2); }
}
