import android.net.wifi.WifiManager;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/* WifiManager's radio state over the shell's (upstream Megler 72169941): run against a stand-in megler.WifiNative. */
public final class WifiStateTest {
    private static int failures;
    private static void check(boolean ok, String what) {
        if (!ok) { failures++; System.out.println("FAIL: " + what); }
    }

    public static void main(String[] args) throws Exception {
        WifiManager wm = new WifiManager(null, null);
        megler.WifiNative.stateValue = megler.WifiNative.OFF;
        megler.Wifi.forget();
        check(wm.getWifiState() == WifiManager.WIFI_STATE_DISABLED, "off radio is DISABLED: " + wm.getWifiState());
        check(!wm.isWifiEnabled(), "off radio is not enabled");

        megler.WifiNative.stateValue = megler.WifiNative.ON;
        megler.Wifi.forget();
        check(wm.getWifiState() == WifiManager.WIFI_STATE_ENABLED, "on radio is ENABLED");
        check(wm.isWifiEnabled(), "on radio is enabled");

        java.lang.reflect.Method ssid = WifiManager.class.getDeclaredMethod("meglerSsid", String.class);
        ssid.setAccessible(true);
        check(Arrays.equals((byte[]) ssid.invoke(null, "\"Caf\u00e9\""), "Caf\u00e9".getBytes(StandardCharsets.UTF_8)), "quoted SSID");
        check(Arrays.equals((byte[]) ssid.invoke(null, "414243"), new byte[] {'A', 'B', 'C'}), "hex SSID");
        check(Arrays.equals((byte[]) ssid.invoke(null, "abcz"), "abcz".getBytes(StandardCharsets.UTF_8)), "plain SSID");
        check(ssid.invoke(null, "") == null, "empty SSID");

        if (failures != 0) System.exit(1);
        System.out.println("WifiStateTest: all passed");
    }
}
