package megler;

public final class Bluetooth {
    public static final int RADIO_NONE = 0, RADIO_ON = 2;
    public static int radio = RADIO_ON;
    public static boolean allowed = true;
    public static int state() { return radio; }
    public static void ensure() {}
    public static void enforce(String permission, String action) {
        if (!allowed) throw new SecurityException(action);
    }
    public static String name() { return "test"; }
    public static long address(String address) { return 1; }
    public static String text(long address) { return String.format("%012X", address); }
    public static long[] bonded() { return new long[0]; }
    public static long[] connected() { return new long[0]; }
    public static boolean settings() { return false; }
    public static void radioOn() {}
}
