package megler;

public final class Native {
    public static float density() { return 1f; }
    public static int screenDpi() { return 160; }
    public static boolean nativeUiEnabled() { return true; }
    public static boolean platformApp() { return true; }
    private static int screenWidth = 800, screenHeight = 300;
    public static int screenWidth() { return screenWidth; }
    public static int screenHeight() { return screenHeight; }
    public static void setScreenSize(int width, int height) { screenWidth = width; screenHeight = height; }
    public static String packageName() { return "test"; }
    public static String dataDir() { return "/tmp"; }
    public static byte[] appsFile(String name) { return null; }
    public static String apkPath() { return ""; }
    public static String[] splitPaths() { return new String[0]; }
    public static int[] isolatedSplitGraph() { return null; }
    public static boolean isolatedSplitLoaded(int split, ClassLoader loader) { return false; }
    public static boolean nightMode() { return false; }
    public static int accentColor() { return 0xff0063b1; }
    public static int auroraBackgroundColor() { return 0xffffffff; }
    public static boolean traceViewsFlag, diagnosticCapture;
    public static boolean flag(String name) { return traceViewsFlag && "trace-views".equals(name); }
    public static boolean diagnosticCaptureEnabled() { return diagnosticCapture; }
    public static boolean acceptUiRequests;
    public static int lastUiOperation, lastUiId;
    public static String lastUiPayload;
    public static boolean uiRequest(int operation, int id, String payload) {
        lastUiOperation = operation;
        lastUiId = id;
        lastUiPayload = payload;
        return acceptUiRequests;
    }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static void log(int priority, String tag, String message) { System.out.println(tag + ": " + message); }
    public static void nativeLooperPrepare() {}
    public static java.nio.ByteBuffer mapApkFile(int apk, String path) { return null; }
    public static byte[] readApkFile(int apk, String path) { return null; }
}
