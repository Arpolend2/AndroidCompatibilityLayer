package android.util;

public class Log {
    public static int count;
    public static String first, last;
    public static int i(String tag, String message) { if (count++ == 0) first = message; last = message; return 0; }
    public static int d(String tag, String message) { return 0; }
}
