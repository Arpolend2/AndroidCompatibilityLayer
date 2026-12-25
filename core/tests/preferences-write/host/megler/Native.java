package megler;

import java.io.IOException;
import java.io.RandomAccessFile;

public final class Native {
    public static String packageName() { return "prefs.fixture"; }
    public static void log(int priority, String tag, String message) { System.err.println(tag + ": " + message); }
    public static void nativeLooperPrepare() {}
    public static boolean nativeLooperPoll() { return false; }
    public static long uptimeNanos() { return System.nanoTime(); }

    public static int lockSharedPreference(RandomAccessFile file) throws IOException {
        file.getChannel().lock(0, 1, false);
        return 0;
    }
}
