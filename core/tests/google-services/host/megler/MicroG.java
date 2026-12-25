package megler;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.ServiceInfo;
import java.util.ArrayList;
import java.util.List;

public final class MicroG {
    public static boolean present;
    public static boolean installed() { return present; }
    public static PackageInfo packageInfo(String pkg) { return packageInfoBasic(pkg); }
    public static PackageInfo packageInfoBasic(String pkg) {
        if (!present || !GooglePackages.GMS.equals(pkg)) return null;
        PackageInfo info = new PackageInfo();
        info.packageName = pkg;
        info.applicationInfo = new ApplicationInfo();
        info.applicationInfo.packageName = pkg;
        info.applicationInfo.uid = 10014;
        return info;
    }
    public static List<ServiceInfo> query(Intent intent, int flags) {
        List<ServiceInfo> result = new ArrayList<>();
        if (present && GooglePackages.GMS.equals(intent.getPackage())) {
            ServiceInfo service = new ServiceInfo();
            service.packageName = GooglePackages.GMS;
            result.add(service);
        }
        return result;
    }
}
