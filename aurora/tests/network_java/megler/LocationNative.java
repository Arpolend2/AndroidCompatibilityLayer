package megler;

/* Test stand-in for the core's location natives: the phone's location is off, so Wi-Fi identity stays hidden (megler.Wifi.refusal). */
public final class LocationNative {
    public static final int NONE = 0, ON = 1, OFF = 2, DENIED = 3, UNKNOWN = 4;
    public static final int SATELLITES = 0, NETWORK = 1, SET_BY_HAND = 2;
    public static final int HAS_ALTITUDE = 1, HAS_ALTITUDE_ACCURACY = 2, HAS_SPEED = 4, HAS_BEARING = 8;
    public static volatile int accessValue = OFF;
    private LocationNative() {}
    public static int access(boolean ask) { return accessValue; }
    public static boolean start(int intervalMs) { return false; }
    public static void stop() {}
    public static double[] last() { return null; }
}
