package megler;

public final class Native {
    public static String packageName() { return "test.app"; }
    public static String gmsPackage() { return null; }
    public static String companionApk() { return ""; }
    public static String apkPath() { return "test.apk"; }
    public static String appsList() { return ""; }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static void log(int priority, String tag, String message) { }
}
