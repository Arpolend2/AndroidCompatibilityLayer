package megler.test.data;

/**
 * The data app's Application. While it is created, a thread of its own asks for the process's Application as Tuya Smart's
 * library loader asks on a worker thread while its Application starts (ThingLibraryLoader.getContext): Android's hidden
 * ActivityThread.currentActivityThread() and its field mInitialApplication, and currentApplication(), by reflection. Main's
 * step "activity-thread-application" looks at what it found. And in attachBaseContext, as Mir Pay's protection library asks
 * from there through JNI: ActivityThread's mBoundApplication, its info (the package's LoadedApk) and that one's mClassLoader,
 * mApplication and mPackageName, and the base context's mPackageInfo, as Alipay's quinox reads it (Main's step
 * "activity-thread-bound-application"); and its mInitialApplication,
 * currentApplication() and mAllApplications, which have no Application yet there on Android (Mir Pay's protection checks
 * the field is null before it puts its own Application in it), and getSystemContext(), which is there all along
 * (Main's step "activity-thread-application").
 */
public class DataApplication extends android.app.Application {
    /** What the thread found while onCreate ran. */
    static volatile String seenInOnCreate = "not run";
    /** What attachBaseContext found: the LoadedApk, its class loader, its Application and package then. */
    static volatile Object boundInfo;
    static volatile String seenInAttach = "not run";
    /** The base context's mPackageInfo in attachBaseContext, read as Alipay's quinox reads it (or what reading it threw). */
    static volatile Object packageInfoInAttach;
    /** What ActivityThread said of the process's Application in attachBaseContext. */
    static volatile String applicationInAttach = "not run";

    @Override
    protected void attachBaseContext(android.content.Context base) {
        super.attachBaseContext(base);
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Object thread = at.getMethod("currentActivityThread").invoke(null);
            java.lang.reflect.Field bound = at.getDeclaredField("mBoundApplication");
            bound.setAccessible(true);
            Object data = bound.get(thread);
            java.lang.reflect.Field info = data.getClass().getDeclaredField("info");
            info.setAccessible(true);
            Object apk = info.get(data);
            Class<?> la = Class.forName("android.app.LoadedApk");
            java.lang.reflect.Field loader = la.getDeclaredField("mClassLoader"), app = la.getDeclaredField("mApplication"), pkg = la.getDeclaredField("mPackageName");
            loader.setAccessible(true);
            app.setAccessible(true);
            pkg.setAccessible(true);
            boundInfo = apk;
            seenInAttach = data.getClass().getName() + " loader " + (loader.get(apk) == DataApplication.class.getClassLoader()) + " application " + app.get(apk)
                    + " package " + pkg.get(apk);
        } catch (Throwable e) {
            seenInAttach = String.valueOf(e);
        }
        try {
            java.lang.reflect.Field pi = base.getClass().getDeclaredField("mPackageInfo");
            pi.setAccessible(true);
            packageInfoInAttach = pi.get(base);
        } catch (Throwable e) {
            packageInfoInAttach = e;
        }
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Object thread = at.getMethod("currentActivityThread").invoke(null);
            java.lang.reflect.Field initial = at.getDeclaredField("mInitialApplication"), all = at.getDeclaredField("mAllApplications");
            initial.setAccessible(true);
            all.setAccessible(true);
            applicationInAttach = "field " + initial.get(thread) + " current " + at.getMethod("currentApplication").invoke(null) + " all "
                    + ((java.util.List<?>) all.get(thread)).contains(this) + " system " + (at.getMethod("getSystemContext").invoke(thread) != null);
        } catch (Throwable e) {
            applicationInAttach = String.valueOf(e);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        final String[] seen = { "not seen" };
        final android.app.Application self = this;
        Thread t = new Thread(() -> {
            try {
                Class<?> at = Class.forName("android.app.ActivityThread");
                Object thread = at.getMethod("currentActivityThread").invoke(null);
                java.lang.reflect.Field f = at.getDeclaredField("mInitialApplication");
                f.setAccessible(true);
                Object field = f.get(thread);
                Object current = at.getMethod("currentApplication").invoke(null);
                seen[0] = "field " + (field == self) + " current " + (current == self);
            } catch (Throwable e) {
                seen[0] = String.valueOf(e);
            }
        }, "DataApplication-probe");
        t.start();
        try {
            t.join(10000);
        } catch (InterruptedException e) {
            seen[0] = String.valueOf(e);
        }
        seenInOnCreate = seen[0];
    }
}
