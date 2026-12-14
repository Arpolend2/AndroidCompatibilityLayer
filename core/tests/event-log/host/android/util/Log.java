package android.util;

public final class Log {
    public static String last;
    public static int calls;

    public static int i(String tag, String message) {
        last = tag + ": " + message;
        return ++calls;
    }
}
