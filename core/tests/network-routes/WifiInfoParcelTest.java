import android.net.wifi.WifiInfo;
import android.os.BadParcelableException;
import android.os.Parcel;

public final class WifiInfoParcelTest {
    public static void main(String[] args) {
        WifiInfo info = WifiInfo.meglerAssociated(0x04030201);
        Parcel p = Parcel.obtain();
        try {
            info.writeToParcel(p, 0);
            p.setDataPosition(0);
            WifiInfo restored = WifiInfo.CREATOR.createFromParcel(p);
            if (restored != info || restored.getIpAddress() != 0x04030201 ||
                    !"<unknown ssid>".equals(restored.getSSID()) || restored.getRssi() != -127)
                throw new AssertionError("Wi-Fi link information was not retained");
            if (WifiInfo.CREATOR.newArray(2).length != 2) throw new AssertionError("creator array");
            p.setDataPosition(0);
            p.writeValue("wrong type");
            p.setDataPosition(0);
            try {
                WifiInfo.CREATOR.createFromParcel(p);
                throw new AssertionError("invalid value accepted");
            } catch (BadParcelableException expected) {}
        } finally {
            p.recycle();
        }
    }
}
