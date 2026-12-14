// A stand-in for the core's natives (core/src/drivers/mg_java_wifi.c), for WifiStateTest on a desktop JVM.
package megler;

public final class WifiNative {
    public static final int NONE = 0, ON = 1, OFF = 2, DENIED = 3, UNKNOWN = 4;
    public static final int M_COUNT = 0, M_TIME = 1, M_SIZE = 2;
    public static final int I_SSID_SIZE = 0, I_RSSI = 1, I_FREQUENCY = 2, I_SECURITY = 3, I_PHY = 4, I_ADHOC = 5, I_RX_MBPS = 6, I_TX_MBPS = 7,
            I_STRIDE = 8;
    public static final int AUTH_UNKNOWN = 0, AUTH_OPEN = 1, AUTH_SHARED_KEY = 2, AUTH_WPA = 3, AUTH_WPA_PSK = 4, AUTH_RSNA = 5, AUTH_RSNA_PSK = 6,
            AUTH_WPA3 = 7, AUTH_WPA3_SAE = 8, AUTH_OWE = 9, AUTH_OTHER = 10;
    public static final int CIPHER_UNKNOWN = 0, CIPHER_NONE = 1, CIPHER_WEP = 2, CIPHER_TKIP = 3, CIPHER_CCMP = 4, CIPHER_GCMP = 5;
    public static final int PHY_UNKNOWN = 0, PHY_FHSS = 1, PHY_DSSS = 2, PHY_IR = 3, PHY_OFDM = 4, PHY_HRDSSS = 5, PHY_ERP = 6, PHY_HT = 7, PHY_VHT = 8,
            PHY_DMG = 9, PHY_HE = 10, PHY_EHT = 11;
    public static final int JOIN_OK = 0, JOIN_DENIED = 1, JOIN_BAD_PASSWORD = 2, JOIN_NOT_HEARD = 3, JOIN_TIMEOUT = 4, JOIN_FAILED = 5;
    public static volatile int stateValue = ON;
    private WifiNative() {}
    public static int state(boolean ask) { return stateValue; }
    public static Object[] scan(long[] meta) { return null; }
    public static Object[] connection(long[] meta) { return null; }
    public static int join(byte[] ssid, String password) { return JOIN_FAILED; }
    public static boolean power(boolean on) { stateValue = on ? ON : OFF; return true; }
}
