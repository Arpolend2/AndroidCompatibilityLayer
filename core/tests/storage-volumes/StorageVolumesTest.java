import android.app.NotificationManager;
import android.content.Context;
import android.content.ContextWrapper;
import android.net.ConnectivityManager;
import android.os.Environment;
import android.os.Parcel;
import android.os.UserHandle;
import android.os.storage.DiskInfo;
import android.os.storage.StorageManager;
import android.os.storage.VolumeInfo;
import android.telephony.TelephonyManager;
import android.view.accessibility.AccessibilityManager;
import java.util.List;

public final class StorageVolumesTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        StorageManager storage = new StorageManager();
        NotificationManager notifications = new NotificationManager();
        ConnectivityManager connectivity = new ConnectivityManager();
        TelephonyManager telephony = new TelephonyManager();
        AccessibilityManager accessibility = new AccessibilityManager();
        Context context = new ContextWrapper(null) {
            @Override public Object getSystemService(String name) {
                switch (name) {
                    case STORAGE_SERVICE: return storage;
                    case NOTIFICATION_SERVICE: return notifications;
                    case CONNECTIVITY_SERVICE: return connectivity;
                    case TELEPHONY_SERVICE: return telephony;
                    case ACCESSIBILITY_SERVICE: return accessibility;
                    default: return null;
                }
            }
        };
        check(StorageManager.from(context) == storage, "hidden accessor uses the context's own manager");
        check(NotificationManager.from(context) == notifications && ConnectivityManager.from(context) == connectivity
                && TelephonyManager.from(context) == telephony && AccessibilityManager.getInstance(context) == accessibility,
                "other hidden accessors use the context's own manager");

        List<VolumeInfo> volumes = storage.getVolumes();
        check(volumes.size() == 2 && storage.getDisks().isEmpty() && storage.findDiskById("usb") == null,
                "private and emulated storage, no fabricated disk");
        VolumeInfo internal = volumes.get(0);
        VolumeInfo shared = volumes.get(1);
        check(internal.type == VolumeInfo.TYPE_PRIVATE && internal.isMountedWritable()
                && internal.getPath().equals(Environment.getDataDirectory()), "private /data volume");
        int user = UserHandle.myUserId();
        check(shared.type == VolumeInfo.TYPE_EMULATED && shared.disk == null && shared.isPrimary()
                && shared.isVisibleForUser(user) && !shared.isVisibleForUser(user + 1)
                && shared.getPathForUser(user).equals(storage.getPrimaryStorageVolume().getDirectory())
                && shared.getInternalPathForUser(user).equals(Environment.getExternalStorageDirectory()),
                "emulated volume matches the existing guest storage path");
        check(storage.getWritablePrivateVolumes().equals(java.util.Collections.singletonList(internal))
                && shared.equals(storage.findVolumeById(shared.id)) && storage.findVolumeById("unknown") == null,
                "hidden queries identify the same volumes");
        shared.state = VolumeInfo.STATE_UNMOUNTED;
        check(storage.findVolumeById(shared.id).isMountedWritable(), "new queries return fresh descriptors");

        DiskInfo disk = new DiskInfo("usb", DiskInfo.FLAG_USB);
        VolumeInfo publicVolume = new VolumeInfo("public", VolumeInfo.TYPE_PUBLIC, disk, null);
        check("USB drive".equals(storage.getBestVolumeDescription(publicVolume))
                && VolumeInfo.getDescriptionComparator().compare(publicVolume, internal) > 0,
                "disk fallback description and description ordering");
        Parcel parcel = Parcel.obtain();
        try {
            publicVolume.writeToParcel(parcel, 0);
            parcel.setDataPosition(0);
            VolumeInfo restored = VolumeInfo.CREATOR.createFromParcel(parcel);
            check(publicVolume.equals(restored) && restored.disk.isUsb() && !restored.disk.isSd(), "volume and disk parcel");
        } finally {
            parcel.recycle();
        }
    }
}
