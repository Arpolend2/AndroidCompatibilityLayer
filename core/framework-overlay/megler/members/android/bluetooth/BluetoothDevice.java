/*
 * Megler: Android 9's hidden BluetoothDevice.setAlias(String), returning boolean, which Megler's BluetoothDevice cannot
 * declare beside Android 12's public setAlias(String) returning int (Java tells methods apart by their parameters alone);
 * the runtime takes it from this class for a call of that signature (mg_dvm_class.c, "methods a boot class lacks": the
 * framework's DEX files are boot files too). Android's own Settings (AOSP 9) renames a paired device so (its device
 * details' rename: CachedBluetoothDevice.setName), and ended there on the NoSuchMethodError.
 *
 * Windows lets no app rename a device it is paired with (its name is the device's or the user's, in Windows' own
 * settings), so the alias is Megler's, as Android's is its Bluetooth stack's: kept for every app in the shared store
 * (megler.Bluetooth.setAlias), and what getAlias and getAliasName answer from then on in every app of Megler's.
 */
package megler.members.android.bluetooth;

public final class BluetoothDevice {
    private BluetoothDevice() {}

    public static boolean setAlias(android.bluetooth.BluetoothDevice device, String alias) {
        megler.Bluetooth.enforce("android.permission.BLUETOOTH_CONNECT", "BluetoothDevice.setAlias");
        return megler.Bluetooth.setAlias(device.getAddress(), alias);
    }
}
