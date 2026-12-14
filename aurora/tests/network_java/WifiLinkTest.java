import android.net.DhcpInfo;
import android.net.wifi.SupplicantState;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.telephony.TelephonyManager;
import megler.NetworkNative;

public final class WifiLinkTest {
    private static void require(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }

    public static void main(String[] args) {
        WifiManager wifi = new WifiManager(null, null);
        TelephonyManager phone = new TelephonyManager();
        NetworkNative.publish(3, 100);
        require(wifi.getCurrentNetwork().getNetId() == 100, "legacy shell keeps its Wi-Fi network");

        NetworkNative.link = new String[] {"wlan-test", "1492", null, null, "fe80::100/64", "192.0.2.7/25"};
        NetworkNative.publish(2 | 4, 201);
        WifiInfo associated = wifi.getConnectionInfo();
        DhcpInfo dhcp = wifi.getDhcpInfo();
        require(wifi.getCurrentNetwork().getNetId() == 201 && associated.getSupplicantState() == SupplicantState.COMPLETED
                && associated.getIpAddress() == 0x070200c0 && dhcp.ipAddress == associated.getIpAddress()
                && dhcp.netmask == 0x80ffffff && dhcp.leaseDuration == 0, "Wi-Fi IP and prefix come from the active interface");
        require(associated.getFrequency() == -1 && associated.getLinkSpeed() == -1, "unknown radio measurements stay unknown");
        require(phone.getDataState() == TelephonyManager.DATA_DISCONNECTED, "Wi-Fi is not cellular");

        NetworkNative.publish(2 | 8, 202);
        WifiInfo disconnected = wifi.getConnectionInfo();
        require(wifi.getCurrentNetwork() == null && disconnected.getSupplicantState() == SupplicantState.DISCONNECTED
                && disconnected.getBSSID() == null && disconnected.getIpAddress() == 0 && disconnected.getNetworkId() == -1
                && wifi.getDhcpInfo().ipAddress == 0, "no stale Wi-Fi information after handover");
        require(phone.getDataState() == TelephonyManager.DATA_CONNECTED, "active cellular link does not require validated internet");

        NetworkNative.publish(2 | 4, 203);
        NetworkNative.link = null;
        require(wifi.getCurrentNetwork().getNetId() == 203 && wifi.getConnectionInfo().getIpAddress() == 0,
                "never infer an address from an unrelated interface");
        NetworkNative.publish(0, 0);
        require(wifi.getCurrentNetwork() == null && wifi.getConnectionInfo().getSupplicantState() == SupplicantState.DISCONNECTED
                && phone.getDataState() == TelephonyManager.DATA_DISCONNECTED, "unknown link is not a connection");
        System.out.println("Wi-Fi/cellular: active address, unknown measurements, handover and withdrawn link");
    }
}
