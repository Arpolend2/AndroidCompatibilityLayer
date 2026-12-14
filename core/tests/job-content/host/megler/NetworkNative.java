package megler;

public final class NetworkNative {
    public static int snapshot;
    public static int state() { return snapshot; }
    public static long snapshot() { return (100L << 32) | snapshot; }
    public static String[] linkInfo(int netId) { return null; }
}
