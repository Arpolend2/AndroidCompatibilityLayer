package android.util;

public final class Log {
    public static String lastMessage;
    public static int i(String tag, String message) {
        lastMessage = message;
        return 0;
    }
}
