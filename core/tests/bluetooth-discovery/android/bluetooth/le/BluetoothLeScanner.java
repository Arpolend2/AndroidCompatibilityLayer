package android.bluetooth.le;

import android.bluetooth.BluetoothAdapter;
import java.util.List;

public final class BluetoothLeScanner {
    public static ScanCallback active;
    public static int starts, stops;
    public static boolean throwOnStart;
    public BluetoothLeScanner(BluetoothAdapter adapter) {}
    public void startScan(List<ScanFilter> filters, ScanSettings settings, ScanCallback callback) {
        if (throwOnStart) throw new IllegalStateException("radio changed");
        active = callback;
        starts++;
    }
    public void stopScan(ScanCallback callback) {
        if (active == callback) active = null;
        stops++;
    }
    public static void meglerRadioOff() { active = null; }
}
