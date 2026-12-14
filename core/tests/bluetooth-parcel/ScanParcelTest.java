import android.bluetooth.BluetoothDevice;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanSettings;
import android.os.BadParcelableException;
import android.os.Parcel;
import android.os.ParcelUuid;

public final class ScanParcelTest {
    private static void require(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void checkFilter() {
        ParcelUuid service = ParcelUuid.fromString("0000180d-0000-1000-8000-00805f9b34fb");
        ParcelUuid mask = ParcelUuid.fromString("ffffffff-ffff-ffff-ffff-ffffffffffff");
        byte[] serviceData = { 12, 34 };
        ScanFilter filter = new ScanFilter.Builder().setDeviceName("Sensor")
            .setDeviceAddress("01:23:45:67:89:AB", BluetoothDevice.ADDRESS_TYPE_RANDOM, new byte[16])
            .setServiceUuid(service, mask).setServiceSolicitationUuid(service, mask)
            .setServiceData(service, serviceData, new byte[] { -1, 0 })
            .setManufacturerData(90, new byte[] { 57 }, new byte[] { -1 })
            .setAdvertisingDataTypeWithData(22, new byte[] { 45 }, new byte[] { -1 }).build();
        Parcel parcel = Parcel.obtain();
        try {
            filter.writeToParcel(parcel, 0);
            parcel.setDataPosition(0);
            ScanFilter first = ScanFilter.CREATOR.createFromParcel(parcel);
            require(filter.equals(first) && first != filter, "scan filter lost criteria");
            serviceData[0] = 0;
            first.getIrk()[0] = 42;
            first.getManufacturerDataMask()[0] = 0;
            parcel.setDataPosition(0);
            ScanFilter second = ScanFilter.CREATOR.createFromParcel(parcel);
            require(second.getServiceData()[0] == 12 && second.getIrk()[0] == 0 &&
                second.getManufacturerDataMask()[0] == -1, "scan filter snapshot shares mutable arrays");
            parcel.setDataPosition(0);
            parcel.writeValue("not a scan filter");
            parcel.setDataPosition(0);
            try {
                ScanFilter.CREATOR.createFromParcel(parcel);
                throw new AssertionError("wrong parcel type was accepted");
            } catch (BadParcelableException expected) {}
        } finally {
            parcel.recycle();
        }
    }

    private static void checkSettings() {
        ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
            .setCallbackType(ScanSettings.CALLBACK_TYPE_FIRST_MATCH)
            .setScanResultType(ScanSettings.SCAN_RESULT_TYPE_ABBREVIATED).setReportDelay(5000000000L)
            .setMatchMode(ScanSettings.MATCH_MODE_STICKY).setNumOfMatches(ScanSettings.MATCH_NUM_ONE_ADVERTISEMENT)
            .setLegacy(false).setPhy(2).setRssiThreshold(-72).setScanType(ScanSettings.SCAN_TYPE_PASSIVE).build();
        Parcel parcel = Parcel.obtain();
        try {
            settings.writeToParcel(parcel, 0);
            parcel.setDataPosition(0);
            ScanSettings decoded = ScanSettings.CREATOR.createFromParcel(parcel);
            require(decoded.getScanMode() == settings.getScanMode() &&
                decoded.getCallbackType() == settings.getCallbackType() &&
                decoded.getScanResultType() == settings.getScanResultType() &&
                decoded.getReportDelayMillis() == settings.getReportDelayMillis() &&
                decoded.getMatchMode() == settings.getMatchMode() && decoded.getNumOfMatches() == settings.getNumOfMatches() &&
                !decoded.getLegacy() && decoded.getPhy() == 2 && decoded.getRssiThreshold() == -72 &&
                decoded.getScanType() == ScanSettings.SCAN_TYPE_PASSIVE, "scan settings lost values");
            parcel.setDataSize(parcel.dataSize() - 1);
            parcel.setDataPosition(0);
            try {
                ScanSettings.CREATOR.createFromParcel(parcel);
                throw new AssertionError("truncated settings were accepted");
            } catch (BadParcelableException expected) {}
        } finally {
            parcel.recycle();
        }
    }

    public static void main(String[] args) {
        checkFilter();
        checkSettings();
    }
}
