package android.util;

public final class Log {
    public static int i(String tag, String message) { return 0; }
    public static int w(String tag, String message) { System.err.println(tag + ": " + message); return 0; }
    public static int w(String tag, String message, Throwable failure) {
        System.err.println(tag + ": " + message + ": " + failure);
        return 0;
    }
}
