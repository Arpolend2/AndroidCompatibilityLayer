// For the compiler only (tools/build-test-app.sh, stubs/): BluetoothDevice as the test calls it, with Android 9's hidden
// setAlias(String), which returns boolean, as Android's own Settings (AOSP 9) renames a paired device with it. Not in the
// APK: the platform's class is the framework's, which has Android 12's setAlias, returning int, in its place, and the
// runtime takes Android 9's from megler.members.android.bluetooth.BluetoothDevice (mg_dvm_class.c, boot_member).
package android.bluetooth;

import android.content.Context;
import android.os.Parcel;
import android.os.Parcelable;

public final class BluetoothDevice implements Parcelable {
    public static final String ACTION_FOUND = "android.bluetooth.device.action.FOUND";
    public static final String ACTION_BOND_STATE_CHANGED = "android.bluetooth.device.action.BOND_STATE_CHANGED";
    public static final String ACTION_PAIRING_REQUEST = "android.bluetooth.device.action.PAIRING_REQUEST";
    public static final String EXTRA_DEVICE = "android.bluetooth.device.extra.DEVICE";
    public static final String EXTRA_NAME = "android.bluetooth.device.extra.NAME";
    public static final String EXTRA_RSSI = "android.bluetooth.device.extra.RSSI";
    public static final String EXTRA_BOND_STATE = "android.bluetooth.device.extra.BOND_STATE";
    public static final String EXTRA_PREVIOUS_BOND_STATE = "android.bluetooth.device.extra.PREVIOUS_BOND_STATE";
    public static final String EXTRA_PAIRING_VARIANT = "android.bluetooth.device.extra.PAIRING_VARIANT";
    public static final int BOND_NONE = 10, BOND_BONDING = 11, BOND_BONDED = 12;
    public static final int TRANSPORT_AUTO = 0, TRANSPORT_BREDR = 1, TRANSPORT_LE = 2;
    BluetoothDevice() {}
    public String getAddress() { return null; }
    public String getName() { return null; }
    public String getAlias() { return null; }
    public boolean setAlias(String alias) { return false; }
    public int getBondState() { return 0; }
    public boolean createBond() { return false; }
    public boolean setPin(byte[] pin) { return false; }
    public BluetoothGatt connectGatt(Context context, boolean autoConnect, BluetoothGattCallback callback) { return null; }
    public BluetoothGatt connectGatt(Context context, boolean autoConnect, BluetoothGattCallback callback, int transport) { return null; }
    public int describeContents() { return 0; }
    public void writeToParcel(Parcel out, int flags) {}
}
