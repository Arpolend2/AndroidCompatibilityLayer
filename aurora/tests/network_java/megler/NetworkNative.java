package megler;

public final class NetworkNative {
    private static volatile long current;
    public static volatile String[] link;
    public static void publish(int snapshot, int id) { current = ((long) id << 32) | snapshot; }
    public static int state() { return (int) current; }
    public static long snapshot() { return current; }
    public static String[] linkInfo(int netId) { return netId == (int) (current >>> 32) ? link : null; }
}
