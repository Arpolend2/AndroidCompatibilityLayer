package megler;

import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.content.pm.SigningInfo;
import android.content.res.AssetManager;
import android.content.res.Resources;

/** Package queries only: never create a classloader or dispatch components from this archive. */
public final class VendingCompanion {
    private VendingCompanion() {}
    private static final String APK = Native.companionApk();
    private static PackageInfo archive;
    private static Signature[] signers;
    private static Resources resources;

    public static boolean mounted(String pkg) {
        return APK != null && GooglePackages.VENDING.equals(pkg);
    }

    private static synchronized PackageInfo archive() throws PackageManager.NameNotFoundException {
        if (archive == null) {
            PackageInfo info = ArchiveInfo.read(APK, PackageManager.GET_META_DATA);
            if (info == null || !GooglePackages.VENDING.equals(info.packageName))
                throw new PackageManager.NameNotFoundException("Invalid microG Companion archive: " + APK);
            info.applicationInfo.uid = 10101; // The existing Vending package UID.
            info.applicationInfo.flags |= ApplicationInfo.FLAG_INSTALLED;
            archive = info;
            android.util.Log.i("Megler", "microG Companion package ready: " + info.versionCode);
        }
        return archive;
    }

    public static ApplicationInfo applicationInfo(int flags) throws PackageManager.NameNotFoundException {
        ApplicationInfo source = archive().applicationInfo;
        ApplicationInfo app = new ApplicationInfo(source);
        app.metaData = (flags & PackageManager.GET_META_DATA) != 0 && source.metaData != null
            ? new android.os.Bundle(source.metaData) : null;
        return app;
    }

    private static synchronized Signature[] signers() {
        if (signers == null) {
            byte[][] certs = ApkSigner.certificates(APK);
            signers = new Signature[certs.length];
            for (int i = 0; i < certs.length; i++) signers[i] = new Signature(certs[i]);
        }
        return signers.clone();
    }

    public static PackageInfo packageInfo(int flags) throws PackageManager.NameNotFoundException {
        PackageInfo source = archive();
        PackageInfo result = new PackageInfo();
        result.packageName = source.packageName;
        result.versionName = source.versionName;
        result.versionCode = source.versionCode;
        result.installLocation = source.installLocation;
        result.applicationInfo = applicationInfo(flags);
        result.signatures = (flags & PackageManager.GET_SIGNATURES) != 0 ? signers() : null;
        result.signingInfo = (flags & PackageManager.GET_SIGNING_CERTIFICATES) != 0 ? new SigningInfo(signers()) : null;
        return result;
    }

    public static synchronized Resources resources() throws PackageManager.NameNotFoundException {
        if (resources == null) {
            archive();
            resources = new Resources(AssetManager.meglerForPackage(APK, GooglePackages.VENDING));
        }
        return resources;
    }
}
