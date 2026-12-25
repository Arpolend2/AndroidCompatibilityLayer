package megler;

public final class Native {
    private static volatile String packageName = "com.google.android.gms";
    public static void nativeLooperPrepare() {}
    public static boolean nativeLooperPoll() { return false; }
    public static void backgroundWorkChanged(boolean pending) {}
    public static boolean flag(String name) { return false; }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static int[] battery() { return new int[] {42, 100, 3, 0, 2, 3800, 250, 1}; }
    public static String batteryTechnology() { return "Li-ion"; }
    public static String packageName() { return packageName; }
    public static void setPackageName(String value) { packageName = value; }
}
