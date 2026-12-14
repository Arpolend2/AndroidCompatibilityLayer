import android.bluetooth.BluetoothDevice;
import android.os.Parcel;

public final class AddressParcelTest {
    private static void require(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void check(String address, int type) {
        BluetoothDevice.BluetoothAddress original = new BluetoothDevice.BluetoothAddress(address, type);
        require(java.util.Objects.equals(address, original.getAddress()) && original.getAddressType() == type, "constructor lost values");
        Parcel p = Parcel.obtain();
        try {
            original.writeToParcel(p, 0);
            p.setDataPosition(0);
            require(java.util.Objects.equals(address, p.readString()) && p.readInt() == type, "wrong parcel field layout");
            p.setDataPosition(0);
            BluetoothDevice.BluetoothAddress copy = BluetoothDevice.BluetoothAddress.CREATOR.createFromParcel(p);
            require(copy != original && java.util.Objects.equals(address, copy.getAddress()) &&
                copy.getAddressType() == type, "parcel lost values");
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) {
        check("01:23:45:67:89:AB", BluetoothDevice.ADDRESS_TYPE_RANDOM);
        check(null, BluetoothDevice.ADDRESS_TYPE_UNKNOWN);
        require(BluetoothDevice.BluetoothAddress.CREATOR.newArray(3).length == 3, "creator array");
    }
}
