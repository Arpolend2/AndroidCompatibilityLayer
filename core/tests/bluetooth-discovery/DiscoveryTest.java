import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanResult;
import android.content.Intent;
import android.os.Handler;
import megler.Broadcasts;

public final class DiscoveryTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static long count(String action) {
        return Broadcasts.events.stream().filter(i -> action.equals(i.getAction())).count();
    }
    public static void main(String[] args) {
        BluetoothAdapter adapter = BluetoothAdapter.getDefaultAdapter();
        check(adapter.startDiscovery() && adapter.startDiscovery(), "start");
        check(adapter.isDiscovering() && BluetoothLeScanner.starts == 1, "duplicate start");
        check(count(BluetoothAdapter.ACTION_DISCOVERY_STARTED) == 1, "started broadcast");
        ScanCallback first = BluetoothLeScanner.active;
        BluetoothDevice device = BluetoothDevice.meglerOf(1, BluetoothDevice.ADDRESS_TYPE_PUBLIC);
        ScanResult result = new ScanResult(device, null, -50, 0);
        first.onScanResult(0, result);
        first.onScanResult(0, result);
        check(count(BluetoothDevice.ACTION_FOUND) == 1, "deduplicate");
        Intent found = Broadcasts.events.get(Broadcasts.events.size() - 1);
        check(found.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE) == device, "device");
        check(found.getShortExtra(BluetoothDevice.EXTRA_RSSI, (short) 0) == -50, "rssi");
        check(adapter.cancelDiscovery() && !adapter.isDiscovering(), "cancel");
        first.onScanResult(0, result);
        check(count(BluetoothDevice.ACTION_FOUND) == 1, "late result");
        check(count(BluetoothAdapter.ACTION_DISCOVERY_FINISHED) == 1, "finished once");
        check(adapter.startDiscovery(), "restart");
        Handler.delayed.get(0).run();
        check(adapter.isDiscovering(), "old timeout");
        Handler.delayed.get(1).run();
        check(!adapter.isDiscovering() && count(BluetoothAdapter.ACTION_DISCOVERY_FINISHED) == 2, "timeout");
        check(adapter.startDiscovery(), "start before scan failure");
        BluetoothLeScanner.active.onScanFailed(1);
        check(!adapter.isDiscovering() && count(BluetoothAdapter.ACTION_DISCOVERY_FINISHED) == 3, "scan failure");
        long started = count(BluetoothAdapter.ACTION_DISCOVERY_STARTED);
        BluetoothLeScanner.throwOnStart = true;
        try {
            adapter.startDiscovery();
            throw new AssertionError("start failure not propagated");
        } catch (IllegalStateException expected) {
            check(!adapter.isDiscovering(), "failed start cleared");
            check(count(BluetoothAdapter.ACTION_DISCOVERY_STARTED) == started, "failed start not broadcast");
        }
        BluetoothLeScanner.throwOnStart = false;
        check(adapter.startDiscovery(), "start before radio off");
        megler.Bluetooth.radio = 1;
        BluetoothAdapter.meglerState(megler.Bluetooth.radio);
        check(!adapter.isDiscovering() && count(BluetoothAdapter.ACTION_DISCOVERY_FINISHED) == 4, "radio off");
        megler.Bluetooth.allowed = false;
        try {
            adapter.startDiscovery();
            throw new AssertionError("permission not enforced");
        } catch (SecurityException expected) {}
        System.out.println("Bluetooth discovery host tests passed");
    }
}
