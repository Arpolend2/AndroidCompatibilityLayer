package megler;

public final class Native {
    public static final java.util.concurrent.BlockingQueue<String> webViewCalls = new java.util.concurrent.LinkedBlockingQueue<>();
    public static final java.util.concurrent.BlockingQueue<String> webViewReplies = new java.util.concurrent.LinkedBlockingQueue<>();
    public static boolean acceptUiRequest;
    public static boolean nativeUi = true;
    public static boolean nativeUiEnabled() { return nativeUi; }
    public static byte[] appsFile(String name) { return null; }
    public static int profileFlags = -1;
    public static boolean webViewAvailable() { return true; }
    public static String webViewProfileRequest(String request) { return "{\"ok\":true,\"value\":true}"; }
    public static String webViewEngineVersion() { return "123.4.5678.90"; }
    public static int webViewProfile(int id) { return profileFlags; }
    public static String webViewWaitCall(int timeoutMs) {
        try { return webViewCalls.poll(timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS); }
        catch (InterruptedException failure) { Thread.currentThread().interrupt(); }
        return null;
    }
    public static void webViewReplyCall(int id, String reply) { webViewReplies.add(id + "\n" + reply); }
    public static int uiOperation, uiId;
    public static int webViewOpenId;
    public static String webViewOpenPayload;
    public static String uiPayload;
    public static boolean uiRequest(int operation, int id, String payload) {
        if (operation == 9) { webViewOpenId = id; webViewOpenPayload = payload; }
        uiOperation = operation;
        uiId = id;
        uiPayload = payload;
        return acceptUiRequest;
    }
    public static byte[] testPlatformXml;
    public static String packageName() { return "test.package"; }
    public static boolean platformApp() { return false; }
    public static String dataDir() { return "/tmp/test-package"; }
    public static int lockSharedPreference(java.io.RandomAccessFile file) throws java.io.IOException {
        try {
            return file.getChannel().tryLock() == null ? 16 : 0;
        } catch (java.nio.channels.OverlappingFileLockException busy) {
            return 16;
        }
    }
    public static String appsList() { return "MEGLER_INSTALL_STATUS_V1\n"; }
    public static boolean installApk(String path, String name) { return false; }
    public static boolean uninstallApp(String packageName) { return false; }
    public static byte[] appInstall(String name) { return null; }
    public static boolean acknowledgeInstall(String name) { return true; }
    public static boolean installActivityBegin() { return true; }
    public static void installActivityEnd() {}
    public static boolean notificationTracked(String tag, int id, String title, String text,
                                               int flags, int max, int progress, boolean indeterminate) {
        return true;
    }
    public static String apkPath() { return null; }
    public static String[] splitPaths() { return null; }
    public static int[] isolatedSplitGraph() { return null; }
    public static boolean isolatedSplitLoaded(int split, ClassLoader loader) { return false; }
    public static float density() { return 1f; }
    public static int screenDpi() { return 160; }
    public static int screenWidth() { return 800; }
    public static int screenHeight() { return 400; }
    public static boolean deviceNightMode;
    public static int activeThemeBackground = 0xffc7d9eb;
    public static boolean nightMode() { return deviceNightMode; }
    public static int accentColor() { return 0xff0063b1; }
    public static int themeBackgroundColor() { return activeThemeBackground; }
    public static int[] nativeMaterialColors;
    public static int[] materialYouColors() { return nativeMaterialColors; }
    public static int auroraBackgroundColor() {
        if (nightMode()) return 0xff000000;
        int color = themeBackgroundColor();
        return (color >>> 24) == 0xff ? color : 0xffffffff;
    }
    public static int auroraBackgroundColor(boolean dark) { return auroraBackgroundColor(); }
    public static int paletteTone(int seed, int palette, int tone) {
        return 0xff000000 | (palette << 16) | (tone << 8) | 0x5a;
    }
    public static long testUptimeNanos = -1;
    public static long uptimeNanos() { return testUptimeNanos < 0 ? System.nanoTime() : testUptimeNanos; }
    public static int exits;
    public static void exit() { exits++; }
    public static void vibrate(long duration) {}
    public static void setOrientation(int requested) {}
    public static void threadNice(int nice) {}
    public static void log(int priority, String tag, String message) { System.out.println(tag + ": " + message); }
    public static void nativeLooperPrepare() {}
    public static boolean keyboardShown;
    public static void showKeyboard(boolean show, int inputType, int imeOptions) { keyboardShown = show; }
    public static void showKeyboardAgain(int inputType, int imeOptions) { keyboardShown = true; }
    public static String[] pollText() { return null; }
    public static boolean nativeLooperPoll() { return false; }
    public static boolean flag(String name) { return "no-view-lists".equals(name); }
    public static void frameMark(int phase, int redrawn) {}
    public static void systemBars(int bars) {}
    public static boolean checkPartial() { return false; }
    public static void activityFrameStep(int generation, int transition) {}
    public static void vibrate(int duration) {}
    public static java.nio.ByteBuffer mapApkFile(int apk, String path) { return null; }
    public static byte[] readApkFile(int apk, String path) { return apk == 1 ? testPlatformXml : null; }
    public static int splitCount() { return 0; }
    public static byte[] readApkResourceTable(int apk, String[] languages) { return null; }
    public static long apkFileLength(int apk, String path) { return -1; }
    public static long apkFileFd(int apk, String path) { return 0; }
}
