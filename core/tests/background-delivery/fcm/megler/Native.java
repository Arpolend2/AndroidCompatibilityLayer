package megler;

public final class Native {
    private static String packageName = "com.google.android.gms";
    public static String packageName() { return packageName; }
    public static void setPackageName(String value) { packageName = value; }
    public static int[] battery() { throw new UnsupportedOperationException("No battery in this fixture"); }
    public static String batteryTechnology() { throw new UnsupportedOperationException("No battery in this fixture"); }
    public static String[] dnsServers() { throw new UnsupportedOperationException("No resolver in this fixture"); }
}
