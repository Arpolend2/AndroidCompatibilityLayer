package megler;

public final class Native {
    public static int[] snapshot = { Connectivity.NONE, Connectivity.WIFI, 0, 0, 100 };
    public static int[] network() { return snapshot.clone(); }
    public static String[] dnsServers() { return null; }
    public static String cellular() { return ""; }
    public static final java.util.List<String> logs = new java.util.ArrayList<>();
    public static void log(int priority, String tag, String message) { logs.add(tag + ": " + message); }
}
