package megler;

/** What Megler's runtime does for the framework: logging, the app's files and assets, the screen, input, the host's keyboard and clipboard. */
public final class Native {
    private Native() {}
    public static native void log(int priority, String tag, String msg);
    public static native byte[] readAsset(String path);
    public static native String[] listAssets(String dir);
    public static native long assetFd(String path);          // fd << 40 | offset; -1 when compressed or missing
    public static native long[] assetDeflated(String path);  // { fd, offset, deflated size } of an asset the APK deflates; null otherwise
    /** The oldest of the phone's text messages and calls the app has not taken, as a String[1] (megler.Phone reads it), or null. */
    public static native String[] pollPhone();
    public static native long assetLength(String path);
    /** A file in one of the APKs: 0 the app's, 1 the platform's resources (framework-res), 2.. the app's split APKs. */
    public static native byte[] readApkFile(int apk, String path);
    /** The APK's resources.arsc cut down to the resources of no language and of these languages; whole if it cannot be. */
    public static native byte[] readApkResourceTable(int apk, String[] languages);
    public static native long apkFileFd(int apk, String path);
    public static native long apkFileLength(int apk, String path);
    public static native String apkPath();
    /** The app's shared libraries (org.apache.http.legacy...) for its class loader, ahead of its APK, or null where they are
     *  already the app's (Megler's runtime: one namespace). */
    public static native String appLibraryPaths();
    /** Whether Android's own runtime (ART) runs the app's Java (the flag art), Megler's not. */
    public static native boolean art();
    /** The app's split APKs (a Google Play install: libraries, resources, asset packs), in the order they were given. */
    public static native String[] splitPaths();
    /** Null for a shared class path; otherwise (isFeature, parent index) pairs in splitPaths order. */
    public static native int[] isolatedSplitGraph();
    public static native boolean isolatedSplitLoaded(int split, ClassLoader loader);
    /** The NDK looper of this thread: made with the Java one, and its callbacks run between messages. */
    public static native void nativeLooperPrepare();
    public static native boolean nativeLooperPoll();
    /** Class.getClassLoader for the app's own classes. */
    public static native void setAppClassLoader(ClassLoader loader);
    public static native String dataDir();
    public static native String externalDir();
    public static native String packageName();
    public static native int lockSharedPreference(java.io.RandomAccessFile file);
    public static native long memoryInUse();
    public static native int screenWidth();
    public static native int screenHeight();
    public static native long screenSurfaceSequence();
    public static native void screenSurfaceApplied(long sequence);
    public static native float density();
    /** The surface's own density in dpi, whatever Display size says; and Display size's (0: the surface's own). */
    public static native int screenDpi();
    public static native void setDensityDpi(int dpi);
    public static native void startGL(Object view, Object renderer, int esVersion);
    public static native void requestRender();
    public static native void setContentView(Object view);
    public static native boolean gamepadConnected();
    public static native boolean requestGamepad();
    public static native int[] pollInput();                  // packed touch events, or null
    public static native String[] pollText();                // typed text, deletes and actions from the keyboard
    public static native void showKeyboard(boolean show, int inputType, int imeOptions);
    public static native void setClipboard(String text);
    public static native String getClipboard();
    public static native void share(String text);
    public static native void setOrientation(int androidOrientation);
    public static native int[] insets();
    public static native boolean nightMode();                // the phone is in dark mode                     // left, top, right, bottom of the screen the app must keep clear
    public static native void vibrate(long ms);
    /** Whether the screen is to stay on while the app runs (megler.h, megler_display_host.keep_awake; megler.PhoneSettings). */
    public static native void keepScreenAwake(boolean awake);
    public static native void openUrl(String url);
    public static native void exit();
    /** The class scope of the service (Google Play services hosted here) whose thread threw it, else 0 (core: mg_java.c). */
    public static native int thrownInService(Throwable t);
    public static native long uptimeNanos();
}
