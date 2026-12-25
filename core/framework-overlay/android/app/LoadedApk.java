// Overlay of core/framework/gen-src/android/app/LoadedApk.java (tools/build-framework.sh), which was the platform's name
// alone (an abstract class with nothing in it). Android's LoadedApk is what the process knows of the app's package: its
// directories, its class loader, its Resources and its Application. ActivityThread's mBoundApplication.info holds it from
// the start of the process (handleBindApplication), and code reads it there by reflection or through JNI. Mir Pay's
// protection library (libgp.so) does in its JNI_OnLoad, from the Application's attachBaseContext: the class loader from
// ActivityThread.currentActivityThread().mBoundApplication.info.mClassLoader, then the package's directories and name from
// mAppDir, mPackageName and mDataDir. The field mBoundApplication was not there (NoSuchFieldError, cleared by the library),
// it had no class loader, and JNI_OnLoad answered -1206 (0.1.0.766). megler.AppRunner binds the package
// (ActivityThread.meglerBind) once the app's class loader and component factory are made, before its Application is, with
// what Megler has: ApplicationInfo.self()'s directories, the PathClassLoader over the APK and its splits (mDefaultClassLoader)
// and the one the component factory made of it (mClassLoader), the base context's Resources; the Application once it is made
// (as makeApplication keeps it, after it is attached: Mir Pay's attachBaseContext finds none there, as on Android).
// What the app puts in these fields stays there for whoever reads them; Megler's own code keeps taking the class loader from
// megler.AppRunner. makeApplication, the receivers' and services' dispatchers and the split loader are not here.
package android.app;

import android.content.pm.ApplicationInfo;
import android.content.res.AssetManager;
import android.content.res.Resources;
import java.io.File;

/** The app's package as its process knows it (Android's hidden LoadedApk): ActivityThread.mBoundApplication.info. */
public final class LoadedApk {
    private final ActivityThread mActivityThread;
    final String mPackageName;
    private ApplicationInfo mApplicationInfo;
    private String mAppDir;
    private String mResDir;
    private String[] mLegacyOverlayDirs;
    private String[] mOverlayPaths;
    private String mDataDir;
    private String mLibDir;
    private File mDataDirFile;
    private File mDeviceProtectedDataDirFile;
    private File mCredentialProtectedDataDirFile;
    private final ClassLoader mBaseClassLoader;
    private ClassLoader mDefaultClassLoader;
    private final boolean mSecurityViolation;
    private final boolean mIncludeCode;
    private final boolean mRegisterPackage;
    private final android.view.DisplayAdjustments mDisplayAdjustments = new android.view.DisplayAdjustments();
    Resources mResources;
    private ClassLoader mClassLoader;
    private Application mApplication;
    private String[] mSplitNames;
    private String[] mSplitAppDirs;
    private String[] mSplitResDirs;
    private String[] mSplitClassLoaderNames;
    private AppComponentFactory mAppComponentFactory;
    private final Object mLock = new Object();

    /** Megler: the app's own package, as ActivityThread.getPackageInfoNoCheck makes it for handleBindApplication. */
    LoadedApk(ActivityThread thread, ApplicationInfo ai, ClassLoader defaultLoader, ClassLoader loader, AppComponentFactory factory, Resources res) {
        mActivityThread = thread;
        mPackageName = ai.packageName;
        mBaseClassLoader = null;
        mSecurityViolation = false;
        mIncludeCode = true;
        mRegisterPackage = false;
        setApplicationInfo(ai);
        mDefaultClassLoader = defaultLoader;
        mClassLoader = loader;
        mAppComponentFactory = factory;
        mResources = res;
    }

    /* As Android's: the directories of the package the process runs (its own uid: the APK itself, not a public copy). */
    private void setApplicationInfo(ApplicationInfo ai) {
        mApplicationInfo = ai;
        mAppDir = ai.sourceDir;
        mResDir = ai.sourceDir;
        mLegacyOverlayDirs = ai.resourceDirs;
        mDataDir = ai.dataDir;
        mLibDir = ai.nativeLibraryDir;
        mDataDirFile = ai.dataDir != null ? new File(ai.dataDir) : null;
        mDeviceProtectedDataDirFile = ai.deviceProtectedDataDir != null ? new File(ai.deviceProtectedDataDir) : null;
        mCredentialProtectedDataDirFile = ai.credentialProtectedDataDir != null ? new File(ai.credentialProtectedDataDir) : null;
        mSplitNames = ai.splitNames;
        mSplitAppDirs = ai.splitSourceDirs;
        mSplitResDirs = ai.splitSourceDirs;
    }

    /** Megler: the Application made for the package (megler.AppRunner), as makeApplication keeps it. */
    void meglerApplicationMade(Application app) { if (mApplication == null) mApplication = app; }

    Application getApplication() { return mApplication; }
    public String getPackageName() { return mPackageName; }
    public ApplicationInfo getApplicationInfo() { return mApplicationInfo; }
    public int getTargetSdkVersion() { return mApplicationInfo.targetSdkVersion; }
    public AppComponentFactory getAppFactory() { return mAppComponentFactory; }
    public boolean isSecurityViolation() { return mSecurityViolation; }
    public ClassLoader getClassLoader() { synchronized (mLock) { return mClassLoader != null ? mClassLoader : mDefaultClassLoader; } }
    public String getAppDir() { return mAppDir; }
    public String getLibDir() { return mLibDir; }
    public String getResDir() { return mResDir; }
    public String[] getSplitAppDirs() { return mSplitAppDirs; }
    public String[] getSplitResDirs() { return mSplitResDirs; }
    public String[] getOverlayDirs() { return mLegacyOverlayDirs; }
    public String[] getOverlayPaths() { return mOverlayPaths; }
    public String getDataDir() { return mDataDir; }
    public File getDataDirFile() { return mDataDirFile; }
    public File getDeviceProtectedDataDirFile() { return mDeviceProtectedDataDirFile; }
    public File getCredentialProtectedDataDirFile() { return mCredentialProtectedDataDirFile; }
    public AssetManager getAssets() { return getResources().getAssets(); }
    public Resources getResources() { return mResources; }
    public ClassLoader getSplitClassLoader(String splitName) throws android.content.pm.PackageManager.NameNotFoundException {
        return splitName == null ? getClassLoader() : megler.Splits.classLoader(splitName);
    }
    public android.view.DisplayAdjustments getDisplayAdjustments() { return mDisplayAdjustments; }
    @Override public String toString() { return "LoadedApk{" + Integer.toHexString(System.identityHashCode(this)) + " " + mPackageName + "}"; }
}
