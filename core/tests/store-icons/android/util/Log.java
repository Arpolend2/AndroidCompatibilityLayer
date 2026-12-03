package android.util;

public final class Log {
    public static final StringBuilder output = new StringBuilder();
    public static synchronized int i(String tag, String message) { output.append(message).append('\n'); return 0; }
    public static synchronized int w(String tag, String message) { output.append(message).append('\n'); return 0; }
    public static synchronized int e(String tag, String message) { output.append(message).append('\n'); return 0; }
}
