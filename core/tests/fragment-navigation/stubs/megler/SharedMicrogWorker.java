package megler;

public final class SharedMicrogWorker {
    public static long frameChannel() { return 0; }
    public static long frameGeneration(long channel) { return 0; }
    public static boolean frameOwnedBy(android.app.Activity activity, long channel, long generation) { return false; }
    public static boolean isActive() { return false; }
    public static void suppressFrames() {}
    public static boolean permitFrame(long channel, long generation) { return false; }
}
