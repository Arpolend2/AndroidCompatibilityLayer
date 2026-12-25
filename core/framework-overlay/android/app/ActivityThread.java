// Overlay of core/framework/src/android/app/ActivityThread.java (tools/build-framework.sh). It differs in
// currentProcessName, which is the process of the code that asks, as Application.getProcessName (overlaid) says why.
// And in Android's hidden fields that hold the process's ActivityThread and Application, which apps read by reflection as
// well as the methods: sCurrentActivityThread, mInitialApplication and mAllApplications. The Application is put in them once
// megler.AppRunner has made and attached it, before its content providers and onCreate, and currentApplication and getApplication
// answer from mInitialApplication, as Android's do. Tuya Smart's library loader (ThingLibraryLoader.getContext) takes its
// Context from currentActivityThread()'s mInitialApplication, on a worker thread while the Application starts: the field
// was not there (NoSuchFieldException), it had no Context, and the thread ended with "context is null" (0.1.0.673). In
// attachBaseContext the field is null, as on Android: Mir Pay's protection checks this before putting its own Application there.
// getSystemContext and getConfiguration answer from the bound context meanwhile.
// And in mInstrumentation, Android's hidden field of the process's Instrumentation, with getInstrumentation: the one that
// makes the app's Application and activities and calls their lifecycle (android.app.Instrumentation, overlaid, says how),
// which an app replaces with its own by reflection. TikTok Lite from Google Play (its "mini" app) does, while its
// Application is attached: the field was not there (NoSuchFieldException: mInstrumentation, 0.1.0.699), and its own was
// never in place.
// Everything else is the original's, unchanged.
// And getPackageManager, the package manager's hidden interface as AppGlobals gives it, which an app of the platform's own
// (Android's Settings) calls.
// And in mBoundApplication (AppBindData) and mPackages, which hold the package's LoadedApk (overlaid) from the moment the
// process is bound, before the Application is made, with peekPackageInfo and getPackageInfoNoCheck answering from them:
// Mir Pay's protection library reads mBoundApplication.info.mClassLoader through JNI in its JNI_OnLoad, from
// attachBaseContext, and without the field its JNI_OnLoad answered -1206 (0.1.0.766).
// Set early too (meglerBound), Android's hidden record of what the process was bound to (AppBindData, its LoadedApk in `info`),
// set before the app's component factory is made, as handleBindApplication sets it: Google Play's PairIP
// (com.pairip.InitContextProvider) makes the app's Context from it with ContextImpl.createAppContext, by reflection, in the
// factory's static initialiser, before the Application exists. The field was not there (NoSuchFieldException), and
// PairIP's startup program ran with no Context (DevCheck, Knowunity; issue 20).
package android.app;

/** The hidden ActivityThread apps reach by reflection for the process's Application (ActivityThread.currentApplication() and
 *  friends): one per process, answering from what AppRunner set up. */
public final class ActivityThread {
    /* Megler: the platform's own Instrumentation, which mInstrumentation holds until an app puts another there. */
    private static final Instrumentation sPlatformInstrumentation = new Instrumentation();
    /** Android's: the process's ActivityThread, which apps read as a field too (currentActivityThread gives it). */
    private static volatile ActivityThread sCurrentActivityThread = new ActivityThread();
    /** The process's Application, published once attached (meglerApplicationAttached). */
    volatile Application mInitialApplication;
    /** Android's: the Applications made in the process. */
    final java.util.ArrayList<Application> mAllApplications = new java.util.ArrayList<>();
    /** Android's: the process's Instrumentation, which the app's Application and activities are made and called through.
     *  An app may put its own here; whoever makes or calls one takes what is here at that moment (meglerInstrumentation). */
    volatile Instrumentation mInstrumentation = sPlatformInstrumentation;
    /** Android's: what the process was bound to run (handleBindApplication), the package's LoadedApk in its info; set by
     *  meglerBind before the app's Application is made. */
    AppBindData mBoundApplication;
    /** Android's: the LoadedApk of each package the process has code of, by package name (here the app's own). */
    final android.util.ArrayMap<String, java.lang.ref.WeakReference<LoadedApk>> mPackages = new android.util.ArrayMap<>();
    /** Android's: the same for packages only the resources of which it has (none here). */
    final android.util.ArrayMap<String, java.lang.ref.WeakReference<LoadedApk>> mResourcePackages = new android.util.ArrayMap<>();
    /* Megler: the base context the app's Application is attached to (meglerBind), whose Application.mLoadedApk is the package's. */
    private android.content.Context mBoundContext;

    /** Android's: what handleBindApplication was given and made for the process. Megler fills what it has (meglerBind). */
    static final class AppBindData {
        AppBindData() {}
        LoadedApk info;
        String processName;
        android.content.pm.ApplicationInfo appInfo;
        java.util.List<android.content.pm.ProviderInfo> providers;
        android.content.ComponentName instrumentationName;
        android.os.Bundle instrumentationArgs;
        int debugMode;
        boolean enableBinderTracking;
        boolean trackAllocation;
        boolean restrictedBackupMode;
        boolean persistent;
        android.content.res.Configuration config;
        String buildSerial;
        ProfilerInfo initProfilerInfo;
        long[] disabledCompatChanges;
        long startRequestedElapsedTime;
        long startRequestedUptime;
        @Override public String toString() { return "AppBindData{appInfo=" + appInfo + "}"; }
    }

    /**
     * Megler: the process is bound to the app's package, as Android's handleBindApplication binds it before the Application is
     * made: mBoundApplication with the package's LoadedApk (its directories, the class loader before and after the component
     * factory, the base context's Resources), in mPackages too. megler.AppRunner calls it once its class loader and factory
     * are made.
     */
    public static void meglerBind(android.content.pm.ApplicationInfo ai, String processName, ClassLoader defaultLoader, ClassLoader loader, AppComponentFactory factory,
            android.content.Context base, java.util.List<android.content.pm.ProviderInfo> providers) {
        ActivityThread t = sCurrentActivityThread;
        android.content.res.Resources res = null;
        try { res = base.getResources(); } catch (RuntimeException e) { android.util.Log.w("Megler", "the package's Resources for its LoadedApk: " + e); }
        LoadedApk info = new LoadedApk(t, ai, defaultLoader, loader, factory, res);
        AppBindData data = new AppBindData();
        data.info = info;
        data.processName = processName;
        data.appInfo = ai;
        data.providers = providers;
        data.config = res != null ? res.getConfiguration() : null;
        data.buildSerial = android.os.Build.UNKNOWN;
        data.startRequestedElapsedTime = android.os.SystemClock.elapsedRealtime();
        data.startRequestedUptime = android.os.SystemClock.uptimeMillis();
        synchronized (t.mPackages) { t.mPackages.put(ai.packageName, new java.lang.ref.WeakReference<>(info)); }
        t.mBoundContext = base;
        t.mBoundApplication = data;
    }
    /** Megler: the providers mBoundApplication holds now, which megler.AppRunner installs once the Application is made and
     *  attached, as handleBindApplication does: the app may have changed them meanwhile. */
    public static java.util.List<android.content.pm.ProviderInfo> meglerBoundProviders() {
        AppBindData data = sCurrentActivityThread.mBoundApplication;
        return data != null ? data.providers : null;
    }
    /** Android's, which apps call by reflection and JNI (Mir Pay's protection asks for it from its attachBaseContext): the
     *  providers given, made and attached in `context`'s package (megler.AppRunner). */
    private void installContentProviders(android.content.Context context, java.util.List<android.content.pm.ProviderInfo> providers) {
        if (providers != null) megler.AppRunner.installProviders(context, providers);
    }
    /** Publish the attached Application before the providers and onCreate. */
    public static void meglerApplicationAttached(Application app) {
        ActivityThread t = sCurrentActivityThread;
        AppBindData data = t.mBoundApplication;
        if (data != null && data.info != null) data.info.meglerApplicationMade(app);
        synchronized (t.mAllApplications) {
            if (!t.mAllApplications.contains(app)) t.mAllApplications.add(app);
        }
        t.mInitialApplication = app;
    }
    /** Megler: the package's LoadedApk the process is bound to (mBoundApplication.info), null before it is bound. */
    public static LoadedApk meglerPackageInfo() {
        AppBindData data = sCurrentActivityThread.mBoundApplication;
        return data != null ? data.info : null;
    }
    /** Megler: the LoadedApk of the package `base` is the base context of (Application.attach's mLoadedApk), null for another. */
    static LoadedApk meglerPackageInfoOf(android.content.Context base) {
        ActivityThread t = sCurrentActivityThread;
        AppBindData data = t.mBoundApplication;
        return data != null && base != null && base == t.mBoundContext ? data.info : null;
    }
    /** Android's: the LoadedApk of a package the process has code of (here the app's own, else null). */
    public final LoadedApk peekPackageInfo(String packageName, boolean includeCode) {
        java.lang.ref.WeakReference<LoadedApk> ref;
        synchronized (mPackages) { ref = (includeCode ? mPackages : mResourcePackages).get(packageName); }
        return ref != null ? ref.get() : null;
    }
    /** Android's: the LoadedApk for an ApplicationInfo; the process's own package is the one it has (no other is made here). */
    public final LoadedApk getPackageInfoNoCheck(android.content.pm.ApplicationInfo ai) { return ai != null ? peekPackageInfo(ai.packageName, true) : null; }
    /**
     * Megler: the process bound early, before the app's component factory is made, as handleBindApplication sets
     * mBoundApplication first thing: Google Play's PairIP (com.pairip.InitContextProvider) makes the app's Context from it
     * with ContextImpl.createAppContext, by reflection, in the factory's static initialiser, before the Application exists
     * (DevCheck, Knowunity; issue 20). Its LoadedApk has the class loader of the APK alone; meglerBind gives the whole one.
     */
    public static void meglerBound(android.content.pm.ApplicationInfo ai, String processName, ClassLoader loader) {
        ActivityThread t = sCurrentActivityThread;
        LoadedApk info = new LoadedApk(t, ai, loader, loader, null, null);
        AppBindData data = new AppBindData();
        data.info = info;
        data.processName = processName;
        data.appInfo = ai;
        synchronized (t.mPackages) { t.mPackages.put(ai.packageName, new java.lang.ref.WeakReference<>(info)); }
        t.mBoundApplication = data;
    }

    public static ActivityThread currentActivityThread() { return sCurrentActivityThread; }
    public static Application currentApplication() { ActivityThread t = sCurrentActivityThread; return t != null ? t.mInitialApplication : null; }
    /** The package manager's hidden interface, as AppGlobals.getPackageManager gives it (an app of the platform's own has it). */
    public static android.content.pm.IPackageManager getPackageManager() { return android.app.AppGlobals.getPackageManager(); }
    /* (Android's answers from mBoundApplication, which is there before the Application is: in its attachBaseContext too.) */
    public static String currentPackageName() {
        ActivityThread t = sCurrentActivityThread;
        AppBindData data = t != null ? t.mBoundApplication : null;
        if (data != null && data.appInfo != null) return data.appInfo.packageName;
        Application a = currentApplication();
        return a != null ? a.getPackageName() : null;
    }
    public static String currentOpPackageName() { return currentPackageName(); }
    /* As Application.getProcessName (overlaid): the process of the code that asks, a class scope's for code of one, the own
       scope's (megler.Processes.own) for the app's. */
    public static String currentProcessName() { return megler.Processes.current(); }
    public static boolean isSystem() { return false; }

    public Application getApplication() { return mInitialApplication; }
    public Instrumentation getInstrumentation() { return mInstrumentation; }
    /** Megler: the Instrumentation the app's components are made and called through now: what mInstrumentation holds, the
     *  app's own if it has put one there (the platform's, should it have left the field empty). */
    public static Instrumentation meglerInstrumentation() {
        ActivityThread t = sCurrentActivityThread;
        Instrumentation i = t != null ? t.mInstrumentation : null;
        return i != null ? i : sPlatformInstrumentation;
    }
    /** Megler: the platform's own, for what is another process's on Android and no business of the app's Instrumentation:
     *  the activities of Google Play services hosted here, and Megler's screens of Android's Settings. */
    public static Instrumentation meglerPlatformInstrumentation() { return sPlatformInstrumentation; }
    public String getProcessName() { return currentProcessName(); }
    /* (The Application once there is one, the process's base context before: an Android process has its system context all along.) */
    public android.content.Context getSystemContext() { Application a = mInitialApplication; return a != null ? a : mBoundContext; }
    public android.os.Looper getLooper() { return android.os.Looper.getMainLooper(); }
    public android.os.Handler getHandler() { return new android.os.Handler(android.os.Looper.getMainLooper()); }
    public android.content.res.Configuration getConfiguration() { android.content.Context c = getSystemContext(); return c != null ? c.getResources().getConfiguration() : new android.content.res.Configuration(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static final boolean DEBUG_BROADCAST = false;
    public static final boolean DEBUG_CONFIGURATION = false;
    public static final boolean DEBUG_MEMORY_TRIM = false;
    public static final boolean DEBUG_ORDER = false;
    public static final long INVALID_PROC_STATE_SEQ = -1L;
    public static final java.lang.String PROC_START_SEQ_IDENT = "seq=";
    public static final int SERVICE_DONE_EXECUTING_ANON = 0;
    public static final int SERVICE_DONE_EXECUTING_REBIND = 3;
    public static final int SERVICE_DONE_EXECUTING_START = 1;
    public static final int SERVICE_DONE_EXECUTING_STOP = 2;
    public static final int SERVICE_DONE_EXECUTING_UNBIND = 4;
    public static final java.lang.String TAG = "ActivityThread";
    public static android.app.ActivityThread createSystemActivityThreadForTesting() { return null; }
    public static android.content.AttributionSource currentAttributionSource() { return null; }
    public static android.content.Context currentSystemContext() { return null; }
    public static void dumpBitmapsProto(android.util.proto.ProtoOutputStream p0, int p1, java.lang.String p2, java.lang.String p3) {}
    public static void dumpMemInfoTable(android.util.proto.ProtoOutputStream p0, android.os.Debug.MemoryInfo p1, boolean p2, boolean p3, long p4, long p5, long p6, long p7, long p8, long p9) {}
    public static void dumpMemInfoTable(java.io.PrintWriter p0, android.os.Debug.MemoryInfo p1, boolean p2, boolean p3, boolean p4, boolean p5, int p6, java.lang.String p7, long p8, long p9, long p10, long p11, long p12, long p13) {}
    public static android.content.Intent getIntentBeingBroadcast() { return null; }
    public static void initializeMainlineModules() {}
    public static boolean isProtectedBroadcast(android.content.Intent p0) { return false; }
    public static boolean isProtectedComponent(android.content.pm.ActivityInfo p0) { return false; }
    public static boolean isProtectedComponent(android.content.pm.ServiceInfo p0) { return false; }
    public static void main(java.lang.String[] p0) {}
    public static android.app.ActivityThread systemMain() { return null; }
    public static void throwIfNotInstrumenting() {}
    public static void updateHttpProxy(android.content.Context p0) {}
    public void addConfigurationChangedListener(java.util.concurrent.Executor p0, java.util.function.Consumer p1) {}
    public void applyConfigurationToResources(android.content.res.Configuration p0) {}
    public java.util.ArrayList collectComponentCallbacks(boolean p0) { return new java.util.ArrayList(); }
    public void countLaunchingActivities(int p0) {}
    public android.content.Context createDisplayContextIfNeeded(android.content.Context p0, android.app.ActivityThread.ReceiverData p1) { return null; }
    public android.content.Context createSystemUiContextForTesting(int p0) { return null; }
    public java.util.Map getActivitiesToBeDestroyed() { return new java.util.HashMap(); }
    public android.app.Activity getActivity(android.os.IBinder p0) { return null; }
    public android.app.ActivityThread.ActivityClientRecord getActivityClient(android.os.IBinder p0) { return null; }
    public java.util.concurrent.Executor getExecutor() { return null; }
    public android.app.Activity getLastCreatedActivity() { return null; }
    public java.lang.String getProfileFilePath() { return null; }
    public android.content.Context getSystemUiContext() { return null; }
    public android.content.Context getSystemUiContext(int p0) { return null; }
    public android.content.Context getSystemUiContextNoCreate() { return null; }
    public void handleActivityConfigurationChanged(android.app.ActivityThread.ActivityClientRecord p0, android.content.res.Configuration p1, int p2, android.window.ActivityWindowInfo p3) {}
    public void handleApplicationInfoChanged(android.content.pm.ApplicationInfo p0) {}
    public void handleAttachSplashScreenView(android.app.ActivityThread.ActivityClientRecord p0, android.window.SplashScreenView.SplashScreenViewParcelable p1, android.view.SurfaceControl p2) {}
    public void handleConfigurationChanged(android.content.res.Configuration p0, int p1) {}
    public void handleDestroyActivity(android.app.ActivityThread.ActivityClientRecord p0, boolean p1, boolean p2, java.lang.String p3) {}
    public void handleInstallProvider(android.content.pm.ProviderInfo p0) {}
    public void handleNewIntent(android.app.ActivityThread.ActivityClientRecord p0, java.util.List p1) {}
    public void handlePictureInPictureRequested(android.app.ActivityThread.ActivityClientRecord p0) {}
    public void handlePictureInPictureStateChanged(android.app.ActivityThread.ActivityClientRecord p0, android.app.PictureInPictureUiState p1) {}
    public void handleRelaunchActivityLocally(android.os.IBinder p0) {}
    public void handleResumeActivity(android.app.ActivityThread.ActivityClientRecord p0, boolean p1, boolean p2, boolean p3, java.lang.String p4) {}
    public void handleSendResult(android.app.ActivityThread.ActivityClientRecord p0, java.util.List p1, java.lang.String p2) {}
    public void handleSystemApplicationInfoChanged(android.content.pm.ApplicationInfo p0) {}
    public void handleTopResumedActivityChanged(android.app.ActivityThread.ActivityClientRecord p0, boolean p1, java.lang.String p2) {}
    public void handleTranslucentConversionComplete(android.os.IBinder p0, boolean p1) {}
    public void handleWindowContextWindowRemoval(android.os.IBinder p0) {}
    public void installSystemApplicationInfo(android.content.pm.ApplicationInfo p0, java.lang.ClassLoader p1) {}
    public void installSystemProviders(java.util.List p0) {}
    public boolean isHandleSplashScreenExit(android.os.IBinder p0) { return false; }
    public boolean isInDensityCompatMode() { return false; }
    public boolean isProfiling() { return false; }
    public void onNewSceneTransitionInfo(android.os.IBinder p0, android.app.ActivityOptions.SceneTransitionInfo p1) {}
    public void performRestartActivity(android.app.ActivityThread.ActivityClientRecord p0, boolean p1) {}
    public boolean performResumeActivity(android.app.ActivityThread.ActivityClientRecord p0, boolean p1, java.lang.String p2) { return false; }
    public void registerSplashScreenManager(android.window.SplashScreen.SplashScreenManagerGlobal p0) {}
    public void removeConfigurationChangedListener(java.util.function.Consumer p0) {}
    public void reportRefresh(android.app.ActivityThread.ActivityClientRecord p0) {}
    public void reportRelaunch(android.app.ActivityThread.ActivityClientRecord p0) {}
    public android.content.pm.ActivityInfo resolveActivityInfo(android.content.Intent p0) { return null; }
    public void sendActivityResult(android.os.IBinder p0, java.lang.String p1, int p2, int p3, android.content.Intent p4) {}
    public void stopProfiling() {}
    public void updatePendingActivityConfiguration(android.os.IBinder p0, android.content.res.Configuration p1) {}
    public void updatePendingConfiguration(android.content.res.Configuration p0) {}
    public void updateProcessState(int p0, boolean p1) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class ActivityClientRecord {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public android.os.IBinder assistToken;
        public android.os.IBinder initialCallerInfoAccessToken;
        public boolean isForward;
        public android.os.IBinder mTaskFragmentToken;
        public android.app.LoadedApk packageInfo;
        public android.os.IBinder shareableActivityToken;
        public android.os.IBinder token;
        public ActivityClientRecord() {}
        public android.window.ActivityWindowInfo getActivityWindowInfo() { return (android.window.ActivityWindowInfo) meglerProps.get("ActivityWindowInfo"); }
        public int getLifecycleState() { return (meglerProps.get("LifecycleState") instanceof Integer ? (Integer) meglerProps.get("LifecycleState") : 0); }
        public java.lang.String getStateString() { return (java.lang.String) meglerProps.get("StateString"); }
        public boolean isPersistable() { return (meglerProps.get("Persistable") instanceof Boolean ? (Boolean) meglerProps.get("Persistable") : false); }
        public boolean isVisibleFromServer() { return (meglerProps.get("VisibleFromServer") instanceof Boolean ? (Boolean) meglerProps.get("VisibleFromServer") : false); }
        public void setState(int p0) { meglerProps.put("State", Integer.valueOf(p0)); }
    }
    public static final class ReceiverData extends android.content.BroadcastReceiver.PendingResult {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public ReceiverData(android.content.Intent p0, int p1, java.lang.String p2, android.os.Bundle p3, boolean p4, boolean p5, boolean p6, android.os.IBinder p7, int p8, int p9, java.lang.String p10) { super(); }
        ReceiverData() { this((android.content.Intent) null, (int) 0, (java.lang.String) null, (android.os.Bundle) null, (boolean) false, (boolean) false, (boolean) false, (android.os.IBinder) null, (int) 0, (int) 0, (java.lang.String) null); }
    }
    // ---- end of generated nested classes
}
