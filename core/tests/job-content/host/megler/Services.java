package megler;

import android.app.Service;
import android.content.ComponentName;
import android.content.ContentProvider;
import android.database.ContentObserver;
import android.net.Uri;

public final class Services {
    public static Service service;
    public static Runnable onRegister;
    public static int sharedNotifications;

    public static Service service(ComponentName component) { return service; }
    public static boolean registerSharedMicrogObserver(Uri uri, boolean descendants, ContentObserver observer) {
        if (onRegister != null) onRegister.run();
        return false;
    }
    public static void unregisterSharedMicrogObserver(ContentObserver observer) {}
    public static boolean isSharedMicrogAuthority(Uri uri) {
        return uri != null && "com.google.shared-fixture".equals(uri.getAuthority());
    }
    public static void notifySharedMicrogChange(Uri uri, ContentObserver observer) { sharedNotifications++; }
    public static ContentProvider sharedMicrogProvider(String authority) { return null; }
    public static boolean sharedMicrogRequired() { return false; }
    public static java.io.OutputStream openSharedMicrogOutputStream(Uri uri, String mode) throws java.io.FileNotFoundException {
        throw new java.io.FileNotFoundException("No shared filesystem in job fixture");
    }
}
