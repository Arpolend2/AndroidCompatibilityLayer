package megler;

public final class Native {
    public static String packageName() { return "megler.test.resolved"; }
    public static String apkPath() { return "test.apk"; }
    public static void log(int priority, String tag, String message) { System.out.println(tag + ": " + message); }
}
