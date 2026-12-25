package megler;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import java.lang.reflect.Field;

public final class GoogleServicesVisibilityTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Field read = Manifest.class.getDeclaredField("sRead");
        read.setAccessible(true);
        read.setBoolean(null, true);
        Field self = ApplicationInfo.class.getDeclaredField("sSelf");
        self.setAccessible(true);
        self.set(null, new ApplicationInfo());
        PackageManager manager = PackageManager.self();
        String gms = GooglePackages.GMS;
        Intent service = new Intent("com.google.android.gms.TEST").setPackage(gms);

        MicroG.present = false;
        try {
            manager.getPackageInfo(gms, 0);
            throw new AssertionError("absent GMS package was reported");
        } catch (PackageManager.NameNotFoundException expected) { }
        try {
            manager.getApplicationInfo(gms, 0);
            throw new AssertionError("absent GMS application was reported");
        } catch (PackageManager.NameNotFoundException expected) { }
        try {
            manager.getPackageUid(gms, 0);
            throw new AssertionError("absent GMS UID was reported");
        } catch (PackageManager.NameNotFoundException expected) { }
        check(manager.queryIntentServices(service, 0).isEmpty(), "absent GMS service was reported");
        check(manager.queryIntentServices(new Intent("com.google.android.gms.TEST"), 0).isEmpty(),
              "implicit GMS service was reported without an APK");
        try {
            manager.getApplicationEnabledSetting(gms);
            throw new AssertionError("absent GMS enabled state was reported");
        } catch (IllegalArgumentException expected) { }

        MicroG.present = true;
        check(gms.equals(manager.getPackageInfo(gms, 0).packageName), "installed GMS package missing");
        check(gms.equals(manager.getApplicationInfo(gms, 0).packageName), "installed GMS application missing");
        check(manager.getPackageUid(gms, 0) == 10014, "installed GMS UID missing");
        check(manager.queryIntentServices(service, 0).size() == 1, "installed GMS service missing");
        System.out.println("Google services visibility OK");
    }
}
