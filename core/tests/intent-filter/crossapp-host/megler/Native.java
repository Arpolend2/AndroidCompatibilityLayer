package megler;

public final class Native {
    public static String currentPackage = "example.caller";
    public static String apps, activities, services, launchedPackage, launchedActivity;
    public static boolean acceptLaunch = true;
    public static String packageName() { return currentPackage; }
    public static boolean platformApp() { return false; }
    public static String appsList() { return apps; }
    public static byte[] appActivities(String pkg) {
        return activities == null ? null : activities.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    }
    public static byte[] appServices(String pkg) {
        return services == null ? null : services.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    }
    public static String dataDir() { return MicroG.SHARED; }
    public static String apkPath() { return "/data/app/" + currentPackage + "-1/base.apk"; }
    public static String[] splitPaths() { return null; }
    public static int[] isolatedSplitGraph() { return null; }
    public static String[] appSplits(String pkg) { return null; }
    public static String externalDir() { return MicroG.SHARED; }
    public static byte[] appResIcon(String pkg, int id) { return null; }
    public static byte[] appIcon(String pkg) { return null; }
    public static boolean launchApp(String pkg, String activity) {
        launchedPackage = pkg;
        launchedActivity = activity;
        return acceptLaunch;
    }
    public static int splitCount() { return 0; }
    public static boolean flag(String name) { throw new AssertionError("Unexpected flag lookup"); }
    public static int backgroundApp(String pkg, String request, int what) {
        throw new AssertionError("Unexpected background app request");
    }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static void nativeLooperPrepare() {}
    public static byte[] readApkFile(int apk, String path) { return null; }
    public static void log(int priority, String tag, String message) {}
}
