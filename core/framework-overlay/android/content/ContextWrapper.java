// Overlay of core/framework/src/android/content/ContextWrapper.java (tools/build-framework.sh). It differs in the
// broadcasts with a result receiver, with options or a user (sendOrderedBroadcast, sendOrderedBroadcastAsUser,
// sendBroadcast with a permission and options, sendBroadcastAsUser): each is passed on to the context it wraps, as
// Android's wrapper passes it, where the original's did nothing -- an Activity or an Application is a wrapper, and Play
// Store's broadcast to its own receivers, with a result receiver, reached none (package 543). Everything else is the
// original's.
// It differs too in the hidden members with a user (bindServiceAsUser, registerReceiverAsUser, startActivityAsUser,
// startServiceAsUser, createPackageContextAsUser...): the phone has one user, so each is the member without one, where the
// original's did nothing and said false or null. Android's own Settings (AOSP 9, which Megler's package carries) binds its
// suggestions' service and opens its screens as the current user.
// And bindIsolatedService is passed on to the context it wraps (megler.ContextImpl: Chrome's renderers), where the original's
// said false.
package android.content;

import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.os.Looper;
import java.io.File;

public class ContextWrapper extends Context {
    /** @hide */ @Override public int getThemeResId() { return b().getThemeResId(); }
    Context mBase;
    public ContextWrapper(Context base) { mBase = base; }
    protected void attachBaseContext(Context base) {
        if (mBase != null) throw new IllegalStateException("Base context already set");
        mBase = base;
    }
    public Context getBaseContext() { return mBase; }
    private Context b() { if (mBase == null) throw new IllegalStateException("ContextWrapper with no base context: " + getClass().getName()); return mBase; }
    @Override public AssetManager getAssets() { return b().getAssets(); }
    @Override public Resources getResources() { return b().getResources(); }
    @Override public PackageManager getPackageManager() { return b().getPackageManager(); }
    @Override public ContentResolver getContentResolver() { return b().getContentResolver(); }
    @Override public Looper getMainLooper() { return b().getMainLooper(); }
    @Override public Context getApplicationContext() { return b().getApplicationContext(); }
    @Override public void setTheme(int resid) { b().setTheme(resid); }
    @Override public Resources.Theme getTheme() { return b().getTheme(); }
    @Override public ClassLoader getClassLoader() { return b().getClassLoader(); }
    @Override public String getPackageName() { return b().getPackageName(); }
    @Override public ApplicationInfo getApplicationInfo() { return b().getApplicationInfo(); }
    @Override public String getPackageResourcePath() { return b().getPackageResourcePath(); }
    @Override public String getPackageCodePath() { return b().getPackageCodePath(); }
    @Override public SharedPreferences getSharedPreferences(String name, int mode) { return b().getSharedPreferences(name, mode); }
    @Override public Object getSystemService(String name) { return b().getSystemService(name); }
    @Override public String getSystemServiceName(Class<?> c) { return b().getSystemServiceName(c); }
    @Override public File getFilesDir() { return b().getFilesDir(); }
    @Override public File getCacheDir() { return b().getCacheDir(); }
    @Override public File getDataDir() { return b().getDataDir(); }
    @Override public boolean isDeviceProtectedStorage() { return b().isDeviceProtectedStorage(); }
    @Override public boolean isCredentialProtectedStorage() { return b().isCredentialProtectedStorage(); }
    @Override public Context createDeviceProtectedStorageContext() { return b().createDeviceProtectedStorageContext(); }
    @Override public Context createCredentialProtectedStorageContext() { return b().createCredentialProtectedStorageContext(); }
    @Override public File getDir(String name, int mode) { return b().getDir(name, mode); }
    @Override public File getExternalFilesDir(String type) { return b().getExternalFilesDir(type); }
    @Override public void startActivity(Intent intent) { b().startActivity(intent); }
    @Override public void startActivity(Intent intent, android.os.Bundle o) { b().startActivity(intent, o); }
    @Override public void sendBroadcast(Intent intent) { b().sendBroadcast(intent); }
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f) { return megler.Broadcasts.register(this, r, f); }
    @Override public void unregisterReceiver(BroadcastReceiver r) { b().unregisterReceiver(r); }
    @Override public ComponentName startService(Intent s) { return b().startService(s); }
    @Override public boolean stopService(Intent s) { return b().stopService(s); }
    @Override public boolean bindService(Intent s, ServiceConnection c, int flags) { return b().bindService(s, c, flags); }
    @Override public void unbindService(ServiceConnection c) { b().unbindService(c); }
    @Override public int checkPermission(String p, int pid, int uid) { return b().checkPermission(p, pid, uid); }
    @Override public Context createPackageContext(String pkg, int flags) throws PackageManager.NameNotFoundException { return b().createPackageContext(pkg, flags); }
    @Override public Context createConfigurationContext(Configuration c) { return b().createConfigurationContext(c); }
    /* As Android's, the base's: a context of the device (the phone's own, 0, here). The stub answered null, and CameraX (1.4),
       which takes the camera service from a device context, said it could not connect to the camera: Sberbank's QR scanner,
       its permission granted (Megler 782, HP Elite x3). */
    @Override public Context createDeviceContext(int deviceId) { return b().createDeviceContext(deviceId); }
    @Override public int getDeviceId() { return b().getDeviceId(); }
    /* As Android's, the base's: its attribution source (never null: megler.ContextImpl's), and its preferences by file and
       their file. The stubs answered null, to Chrome, Play Store and Google's libraries in 47 other apps (2026-11-23). */
    @Override public AttributionSource getAttributionSource() { return b().getAttributionSource(); }
    @Override public SharedPreferences getSharedPreferences(File file, int mode) { return b().getSharedPreferences(file, mode); }
    @Override public File getSharedPreferencesPath(String name) { return b().getSharedPreferencesPath(name); }
    @Override public void registerComponentCallbacks(ComponentCallbacks c) { b().registerComponentCallbacks(c); }
    @Override public void unregisterComponentCallbacks(ComponentCallbacks c) { b().unregisterComponentCallbacks(c); }
    @Override public File getDatabasePath(String name) { return b().getDatabasePath(name); }
    @Override public java.util.concurrent.Executor getMainExecutor() { return b().getMainExecutor(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public java.util.List mCallbacksRegisteredToSuper;
    public boolean bindIsolatedService(android.content.Intent p0, int p1, java.lang.String p2, java.util.concurrent.Executor p3, android.content.ServiceConnection p4) {
        return b().bindIsolatedService(p0, p1, p2, p3, p4);
    }
    public boolean bindService(android.content.Intent p0, android.content.Context.BindServiceFlags p1, java.util.concurrent.Executor p2, android.content.ServiceConnection p3) { return false; }
    public boolean bindService(android.content.Intent p0, android.content.ServiceConnection p1, android.content.Context.BindServiceFlags p2) { return false; }
    public boolean bindServiceAsUser(android.content.Intent p0, android.content.ServiceConnection p1, int p2, android.os.Handler p3, android.os.UserHandle p4) {
        return bindService(p0, p1, p2);
    }
    public boolean bindServiceAsUser(android.content.Intent p0, android.content.ServiceConnection p1, int p2, android.os.UserHandle p3) {
        return bindService(p0, p1, p2);
    }
    public boolean bindServiceAsUser(android.content.Intent p0, android.content.ServiceConnection p1, android.content.Context.BindServiceFlags p2, android.os.Handler p3, android.os.UserHandle p4) { return false; }
    public boolean bindServiceAsUser(android.content.Intent p0, android.content.ServiceConnection p1, android.content.Context.BindServiceFlags p2, android.os.UserHandle p3) { return false; }
    public boolean canLoadUnsafeResources() { return false; }
    public boolean canStartActivityForResult() { return false; }
    public int checkCallingOrSelfUriPermission(android.net.Uri p0, int p1) { return 0; }
    public int[] checkCallingOrSelfUriPermissions(java.util.List p0, int p1) { return null; }
    public int[] checkCallingUriPermissions(java.util.List p0, int p1) { return null; }
    public int checkContentUriPermissionFull(android.net.Uri p0, int p1, int p2, int p3) { return 0; }
    public int checkPermission(java.lang.String p0, int p1, int p2, android.os.IBinder p3) { return 0; }
    public int checkUriPermission(android.net.Uri p0, int p1, int p2, int p3, android.os.IBinder p4) { return 0; }
    public int checkUriPermission(android.net.Uri p0, java.lang.String p1, java.lang.String p2, int p3, int p4, int p5) { return 0; }
    public int[] checkUriPermissions(java.util.List p0, int p1, int p2, int p3) { return null; }
    public void clearWallpaper() {}
    public void closeSystemDialogs() {}
    public android.content.Context createApplicationContext(android.content.pm.ApplicationInfo p0, int p1) { return null; }
    public android.content.Context createContextAsUser(android.os.UserHandle p0, int p1) {
        return this;
    }
    public android.content.Context createContextForSdkInSandbox(android.content.pm.ApplicationInfo p0, int p1) { return null; }
    public android.content.Context createPackageContextAsUser(java.lang.String p0, int p1, android.os.UserHandle p2) {
        try { return createPackageContext(p0, p1); } catch (android.content.pm.PackageManager.NameNotFoundException e) { return null; }
    }
    public android.content.Context createTokenContext(android.os.IBinder p0, android.view.Display p1) { return null; }
    public void enforceCallingOrSelfUriPermission(android.net.Uri p0, int p1, java.lang.String p2) {}
    public void enforceCallingPermission(java.lang.String p0, java.lang.String p1) {}
    public void enforceCallingUriPermission(android.net.Uri p0, int p1, java.lang.String p2) {}
    public void enforceUriPermission(android.net.Uri p0, int p1, int p2, int p3, java.lang.String p4) {}
    public void enforceUriPermission(android.net.Uri p0, java.lang.String p1, java.lang.String p2, int p3, int p4, int p5, java.lang.String p6) {}
    public android.os.IBinder getActivityToken() { return null; }
    public int getAssociatedDisplayId() { return 0; }
    public android.view.autofill.AutofillManager.AutofillClient getAutofillClient() { return (android.view.autofill.AutofillManager.AutofillClient) megler.Fill.get(meglerFill, "AutofillClient"); }
    public android.content.ContentCaptureOptions getContentCaptureOptions() { return (android.content.ContentCaptureOptions) megler.Fill.get(meglerFill, "ContentCaptureOptions"); }
    public java.io.File getCrateDir(java.lang.String p0) { return null; }
    public android.view.Display getDisplayNoVerify() { return null; }
    public android.os.Handler getMainThreadHandler() { return null; }
    public int getNextAutofillId() { return 0; }
    public android.content.ContextParams getParams() { return null; }
    public int getPermissionRequestState(java.lang.String p0) { return 0; }
    public java.io.File getPreloadsFileCache() { return null; }
    public android.os.IBinder getProcessToken() { return null; }
    public java.util.List getRegisteredIntentFilters(android.content.BroadcastReceiver p0) { return new java.util.ArrayList(); }
    public android.app.IServiceConnection getServiceDispatcher(android.content.ServiceConnection p0, android.os.Handler p1, long p2) { return null; }
    public android.os.UserHandle getUser() { return null; }
    public android.graphics.drawable.Drawable getWallpaper() { return (android.graphics.drawable.Drawable) megler.Fill.get(meglerFill, "Wallpaper"); }
    public int getWallpaperDesiredMinimumHeight() { return 0; }
    public int getWallpaperDesiredMinimumWidth() { return 0; }
    public android.os.IBinder getWindowContextToken() { return null; }
    public boolean isConfigurationContext() { return false; }
    public android.graphics.drawable.Drawable peekWallpaper() { return null; }
    public void rebindService(android.content.ServiceConnection p0, android.content.Context.BindServiceFlags p1) {}
    public void registerDeviceIdChangeListener(java.util.concurrent.Executor p0, java.util.function.IntConsumer p1) {}
    public android.content.Intent registerReceiverAsUser(android.content.BroadcastReceiver p0, android.os.UserHandle p1, android.content.IntentFilter p2, java.lang.String p3, android.os.Handler p4) {
        return registerReceiver(p0, p2, p3, p4);
    }
    public android.content.Intent registerReceiverAsUser(android.content.BroadcastReceiver p0, android.os.UserHandle p1, android.content.IntentFilter p2, java.lang.String p3, android.os.Handler p4, int p5) {
        return registerReceiver(p0, p2, p3, p4, p5);
    }
    public android.content.Intent registerReceiverForAllUsers(android.content.BroadcastReceiver p0, android.content.IntentFilter p1, java.lang.String p2, android.os.Handler p3) { return null; }
    public android.content.Intent registerReceiverForAllUsers(android.content.BroadcastReceiver p0, android.content.IntentFilter p1, java.lang.String p2, android.os.Handler p3, int p4) { return null; }
    public void reloadSharedPreferences() {}
    public void removeStickyBroadcast(android.content.Intent p0) {}
    public void removeStickyBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1) {}
    public void revokeSelfPermissionsOnKill(java.util.Collection p0) {}
    public void revokeUriPermission(java.lang.String p0, android.net.Uri p1, int p2) {}
    @Override public void sendBroadcast(android.content.Intent p0, java.lang.String p1, int p2) { b().sendBroadcast(p0, p1, p2); }
    @Override public void sendBroadcast(android.content.Intent p0, java.lang.String p1, android.os.Bundle p2) { b().sendBroadcast(p0, p1, p2); }
    @Override public void sendBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1) { b().sendBroadcastAsUser(p0, p1); }
    @Override public void sendBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2) { b().sendBroadcastAsUser(p0, p1, p2); }
    @Override public void sendBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2, int p3) { b().sendBroadcastAsUser(p0, p1, p2, p3); }
    @Override public void sendBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2, android.os.Bundle p3) { b().sendBroadcastAsUser(p0, p1, p2, p3); }
    public void sendBroadcastAsUserMultiplePermissions(android.content.Intent p0, android.os.UserHandle p1, java.lang.String[] p2) {}
    public void sendBroadcastMultiplePermissions(android.content.Intent p0, java.lang.String[] p1) {}
    public void sendBroadcastMultiplePermissions(android.content.Intent p0, java.lang.String[] p1, android.os.Bundle p2) {}
    public void sendBroadcastMultiplePermissions(android.content.Intent p0, java.lang.String[] p1, java.lang.String[] p2, java.lang.String[] p3, android.app.BroadcastOptions p4) {}
    @Override public void sendOrderedBroadcast(android.content.Intent p0, int p1, java.lang.String p2, java.lang.String p3, android.content.BroadcastReceiver p4, android.os.Handler p5, java.lang.String p6, android.os.Bundle p7, android.os.Bundle p8) { b().sendOrderedBroadcast(p0, p1, p2, p3, p4, p5, p6, p7, p8); }
    @Override public void sendOrderedBroadcast(android.content.Intent p0, java.lang.String p1, int p2, android.content.BroadcastReceiver p3, android.os.Handler p4, int p5, java.lang.String p6, android.os.Bundle p7) { b().sendOrderedBroadcast(p0, p1, p2, p3, p4, p5, p6, p7); }
    @Override public void sendOrderedBroadcast(android.content.Intent p0, java.lang.String p1, android.content.BroadcastReceiver p2, android.os.Handler p3, int p4, java.lang.String p5, android.os.Bundle p6) { b().sendOrderedBroadcast(p0, p1, p2, p3, p4, p5, p6); }
    @Override public void sendOrderedBroadcast(android.content.Intent p0, java.lang.String p1, android.os.Bundle p2) { b().sendOrderedBroadcast(p0, p1, p2); }
    @Override public void sendOrderedBroadcast(android.content.Intent p0, java.lang.String p1, android.os.Bundle p2, android.content.BroadcastReceiver p3, android.os.Handler p4, int p5, java.lang.String p6, android.os.Bundle p7) { b().sendOrderedBroadcast(p0, p1, p2, p3, p4, p5, p6, p7); }
    @Override public void sendOrderedBroadcast(android.content.Intent p0, java.lang.String p1, java.lang.String p2, android.content.BroadcastReceiver p3, android.os.Handler p4, int p5, java.lang.String p6, android.os.Bundle p7) { b().sendOrderedBroadcast(p0, p1, p2, p3, p4, p5, p6, p7); }
    @Override public void sendOrderedBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2, int p3, android.content.BroadcastReceiver p4, android.os.Handler p5, int p6, java.lang.String p7, android.os.Bundle p8) { b().sendOrderedBroadcastAsUser(p0, p1, p2, p3, p4, p5, p6, p7, p8); }
    @Override public void sendOrderedBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2, int p3, android.os.Bundle p4, android.content.BroadcastReceiver p5, android.os.Handler p6, int p7, java.lang.String p8, android.os.Bundle p9) { b().sendOrderedBroadcastAsUser(p0, p1, p2, p3, p4, p5, p6, p7, p8, p9); }
    @Override public void sendOrderedBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, java.lang.String p2, android.content.BroadcastReceiver p3, android.os.Handler p4, int p5, java.lang.String p6, android.os.Bundle p7) { b().sendOrderedBroadcastAsUser(p0, p1, p2, p3, p4, p5, p6, p7); }
    public void sendOrderedBroadcastAsUserMultiplePermissions(android.content.Intent p0, android.os.UserHandle p1, java.lang.String[] p2, int p3, android.os.Bundle p4, android.content.BroadcastReceiver p5, android.os.Handler p6, int p7, java.lang.String p8, android.os.Bundle p9) { megler.Broadcasts.rejectSharedOrdered(p0); }
    public void sendOrderedBroadcastMultiplePermissions(android.content.Intent p0, java.lang.String[] p1, java.lang.String p2, android.content.BroadcastReceiver p3, android.os.Handler p4, int p5, java.lang.String p6, android.os.Bundle p7, android.os.Bundle p8) { megler.Broadcasts.rejectSharedOrdered(p0); }
    public void sendOrderedBroadcastMultiplePermissions(android.content.Intent p0, java.lang.String[] p1, java.lang.String[] p2, java.lang.String p3, android.content.BroadcastReceiver p4, android.os.Handler p5, int p6, java.lang.String p7, android.os.Bundle p8, android.os.Bundle p9) { megler.Broadcasts.rejectSharedOrdered(p0); }
    public void sendStickyBroadcast(android.content.Intent p0, android.os.Bundle p1) {}
    public void sendStickyBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1) {}
    public void sendStickyBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, android.os.Bundle p2) {}
    public void sendStickyOrderedBroadcast(android.content.Intent p0, android.content.BroadcastReceiver p1, android.os.Handler p2, int p3, java.lang.String p4, android.os.Bundle p5) {}
    public void sendStickyOrderedBroadcastAsUser(android.content.Intent p0, android.os.UserHandle p1, android.content.BroadcastReceiver p2, android.os.Handler p3, int p4, java.lang.String p5, android.os.Bundle p6) {}
    public void setAutofillClient(android.view.autofill.AutofillManager.AutofillClient p0) { meglerFill = megler.Fill.put(meglerFill, "AutofillClient", p0); }
    public void setContentCaptureOptions(android.content.ContentCaptureOptions p0) { meglerFill = megler.Fill.put(meglerFill, "ContentCaptureOptions", p0); }
    public void setWallpaper(android.graphics.Bitmap p0) { meglerFill = megler.Fill.put(meglerFill, "Wallpaper", p0); }
    public void setWallpaper(java.io.InputStream p0) { meglerFill = megler.Fill.put(meglerFill, "Wallpaper", p0); }
    public int startActivitiesAsUser(android.content.Intent[] p0, android.os.Bundle p1, android.os.UserHandle p2) {
        startActivities(p0, p1); return 0;
    }
    public void startActivityAsUser(android.content.Intent p0, android.os.Bundle p1, android.os.UserHandle p2) {
        startActivity(p0, p1);
    }
    public void startActivityAsUser(android.content.Intent p0, android.os.UserHandle p1) {
        startActivity(p0);
    }
    public void startActivityForResult(java.lang.String p0, android.content.Intent p1, int p2, android.os.Bundle p3) {}
    public android.content.ComponentName startForegroundServiceAsUser(android.content.Intent p0, android.os.UserHandle p1) {
        return startForegroundService(p0);
    }
    public boolean startInstrumentation(android.content.ComponentName p0, java.lang.String p1, android.os.Bundle p2) { return false; }
    public void startIntentSender(android.content.IntentSender p0, android.content.Intent p1, int p2, int p3, int p4) {}
    public void startIntentSender(android.content.IntentSender p0, android.content.Intent p1, int p2, int p3, int p4, android.os.Bundle p5) {}
    public android.content.ComponentName startServiceAsUser(android.content.Intent p0, android.os.UserHandle p1) {
        return startService(p0);
    }
    public boolean stopServiceAsUser(android.content.Intent p0, android.os.UserHandle p1) {
        return stopService(p0);
    }
    public void unregisterDeviceIdChangeListener(java.util.function.IntConsumer p0) {}
    public void updateDeviceId(int p0) {}
    public void updateServiceBindings(java.util.List p0) {}
    public void updateServiceGroup(android.content.ServiceConnection p0, int p1, int p2) {}
    // ---- end of generated members
}
