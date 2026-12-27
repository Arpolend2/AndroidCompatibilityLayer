// Overlay of core/framework/src/megler/AppRunner.java (tools/build-framework.sh). It differs in one thing:
// startActivity with FLAG_ACTIVITY_CLEAR_TOP for an activity already in the stack does what Android does. The activities
// above it go; then, when its launch mode is standard and the intent has no FLAG_ACTIVITY_SINGLE_TOP, it is finished too
// and started again with the new intent, and otherwise the intent comes to it through onNewIntent. The original kept the
// old one, gave it the intent by setIntent alone, and called its onActivityResult(-1, RESULT_CANCELED, null), which
// Android never does. Instagram's signed-out screen, started again so, took that for its flow cancelled and finished,
// and with no activity left the app ended (status 0). The activity is found by its class, as Android compares
// realActivity: one started through an <activity-alias> is found by an intent that names the activity itself, where the
// original compared the names they were started as. An activity of launch mode singleTask or singleInstance already in
// the stack is brought back so too, with or without the flag, as Android brings back the one in its task (the original
// made another).
//
// And in one more: a media key from the phone (its media controls: the lock screen's and the volume flyout's play and
// pause) goes to the app's active media session first, as Android hands it to the session rather than to the window
// (android.media.session.MediaSession.meglerMediaKey); an app with none gets it as any other key.
//
// And an intent to install an APK (ACTION_INSTALL_PACKAGE, or ACTION_VIEW of an APK, naming no activity) goes to Megler's
// installer first (megler.Installs), as Android hands it to its package installer, rather than to an activity of the app's
// that takes the content or file scheme. And an intent for an activity of another app the phone has goes to the shell,
// which starts that app (megler.PhoneApps). Started for a result, its result comes back to the caller as the caller is in
// front again (megler.AppResults): Play Store hears so that microG's sign-in, in microG's app, added the account. And an
// implicit intent with data -- a link, an address, a file of a type -- is resolved as Android resolves it, among the app's
// activities and the other apps' (megler.Resolver): a web link to the apps approved for its domain, else to the default
// browser; "Open with" where several take it.
//
// And the app's components are made by the factory its manifest names (android:appComponentFactory), as Android 9's
// ActivityThread makes them: the factory is made with the app's class loader and asked for the class loader first
// (instantiateClassLoader), then for the Application, the content providers, the activities, and the services and receivers
// (megler.Services, megler.Broadcasts). They had been made from their classes directly. Facebook's factory puts its own
// class loaders in place when asked for the class loader, and holds back each component until the code it loads after the
// start is there (most of its classes are in a second DEX file it unpacks itself); made directly, its first activity was
// not found yet and the app ended at once (ClassNotFoundException: com.facebook.katana.activity.FbMainTabActivity).
//
// And the screens of Android's Settings an app opens -- the accounts, the app's info -- are Megler's own (megler.SystemScreens),
// shown on top of the app as Android shows the Settings app's: they had opened nothing.
//
// And Android's location settings (android.settings.LOCATION_SOURCE_SETTINGS: an app's "turn the location on", after it was
// told the location is off) open Windows' page of them (ms-settings:privacy-location), where the phone's location is switched
// on; a caller that asked for a result hears RESULT_CANCELED once it is in front again, as from Android's Settings' Back. They
// had opened nothing. Android's screens of the phone's lock (SET_NEW_PASSWORD, the security settings, enrolling a fingerprint)
// open Windows' sign-in options (ms-settings:signinoptions) so.
//
// And the app's network security configuration is put in place before its Application is made, where Android 9's
// handleBindApplication does it (android.security.net.config.NetworkSecurityConfigProvider says why): the authorities its
// XML names, Ozon's Russian Trusted Root CA among them, are trusted by TLS.
//
// And the screen's changes (megler.Screen: the shell resized or turned the app's surface, EV_SURFACE): each activity on the
// screen meets the new configuration at once, the others as they come back (ensureConfiguration), as Android's
// ActivityRecord.ensureActivityConfiguration has it -- one that does not take all that changed is made again in its place,
// at its place in the stack, with its saved state and its retained object, and brought back to where it was in its
// lifecycle (relaunch, as ActivityThread.handleRelaunchActivity; Activity.recreate goes the same way, where it made the new
// one on top of the stack, resumed, whatever the old one had been, and dropped what it retained). And how the activity in
// front wants the screen held -- its android:screenOrientation or setRequestedOrientation, "behind" and an activity that
// does not fill the screen leaving it to the one below -- is told to the shell as it changes (updateOrientation).
//
// And Android's screens about the Bluetooth radio an app starts (BluetoothAdapter.ACTION_REQUEST_ENABLE, the Bluetooth
// settings) are the phone's Bluetooth settings, the request's result RESULT_OK once the radio is on (megler.Bluetooth).
//
// And the Application, once made and attached, is put in ActivityThread's fields (mInitialApplication, mAllApplications:
// ActivityThread.meglerApplicationAttached) before its providers and its onCreate, as Android's handleBindApplication puts
// it there: code that reads them by reflection on another thread while the Application starts finds it, and code in its
// attachBaseContext finds them empty, as on Android (android/app/ActivityThread.java says who).
//
// And an intent for the phone's home screen (ACTION_MAIN with CATEGORY_HOME) sends the app to the back, as the launcher
// coming in front does on Android (isHome): Facebook's Back goes home so on Facebook Lite's sign-in screen and Messenger's
// first-run screen, and found no home.
//
// And Activity.finishAffinity finishes the activities of the caller's task affinity at once, none of them resumed on the
// way, and stops at one of another affinity (finishAffinity): it finished them one by one, each the top in its turn, and
// the one under each was resumed before it went too.
//
// And an activity whose onCreate throws is taken off the stack at once and never stopped or destroyed, the one below
// resumed (launch): one of Google Play services', which the app outlives, was destroyed later with no onCreate behind it.
//
// And each activity knows the package that started it (Activity.getReferrer): the app's own, or the system's for the one the
// shell starts for the user's tap on the app's tile (SHELL_REFERRER); one made again in its place keeps it (relaunch).
// And the intents for Android's documents UI, gallery, photo picker and camera app (ACTION_GET_CONTENT, ACTION_OPEN_DOCUMENT,
// ACTION_PICK of pictures, MediaStore.ACTION_PICK_IMAGES, ACTION_IMAGE_CAPTURE, ACTION_VIDEO_CAPTURE, the camera app's own) go
// to Windows' picker and camera (megler.Pickers), before the activities of the app's own and of others: they threw
// ActivityNotFoundException. Their answer comes as an event of the shell's (deliver, phase 12) and goes to the activity that
// asked once the app is in front again (hostPause), to the one made again in its place where it was (relaunch); and the
// provider of what was picked is the app's from its start (run).
//
// And the app runs as the Android process its manifest names for the activity it is started for (run, megler.Processes.own):
// the Google app's launcher activity is in ":googleapp", whose Application builds that process's object graph; told the
// package's own process, it built that one and GoogleAppActivity ended its start with "Cannot cast tdd to bkxw". An activity
// of another of the app's processes is made in that process's class scope, with its Application (make), as its services are.
//
// And Android's sound picker (RingtoneManager.ACTION_RINGTONE_PICKER) is Megler's (megler.RingtonePicker), over the app,
// its answer the caller's result: it threw ActivityNotFoundException, and WhatsApp ended at its "Notification tone".
//
// And an app that loads its splits in isolation (android:isolatedSplits, megler.Splits) has the base alone in its class loader,
// as Android's LoadedApk makes it; an activity or a content provider its feature split declares is made by the split's class
// loader and given the split's context, as ActivityThread makes them. Chrome 158's browser is in its split "chrome".
//
// And the activities a text-to-speech engine has, which apps start to check for voices (ACTION_CHECK_TTS_DATA and the
// like), are answered by Megler's engine (megler.Speech.request), where they ended in ActivityNotFoundException.
//
// Everything else is the original's, unchanged.
package megler;

import android.app.Activity;
import android.app.AppComponentFactory;
import android.app.Application;
import android.content.*;
import android.content.pm.ProviderInfo;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import java.util.ArrayList;

/**
 * Runs the app as ActivityThread would: the Application (with its content providers first), then the launcher activity, then the
 * main looper; activities started later go on a stack and come back off it as they finish. Input from Megler is delivered here.
 */
public final class AppRunner {
    private static final ArrayList<Activity> sStack = new ArrayList<>();
    /*
     * The screens of Android's permission controller (its package's, by action alone): the permissions and the apps that
     * hold them, an app's permissions, those of an app that wants to review them. Android's own Settings (AOSP 9) opens
     * them from Apps & notifications' "App permissions", an app's App info and Location's "App-level permissions", and ended
     * on the ActivityNotFoundException: Megler has none of them (the app's permissions are the shell's, in its App
     * Permissions), and they are the system's as the screens of android.settings.* are.
     */
    private static final java.util.Set<String> PERMISSION_SCREENS = new java.util.HashSet<>(java.util.Arrays.asList(
        "android.intent.action.MANAGE_PERMISSIONS", "android.intent.action.MANAGE_APP_PERMISSIONS", "android.intent.action.MANAGE_PERMISSION_APPS",
        "android.intent.action.REVIEW_PERMISSIONS", "android.intent.action.REVIEW_PERMISSION_USAGE", "android.intent.action.MANAGE_PERMISSION_USAGE"));
    /*
     * Android's screens where the phone's lock is set (DevicePolicyManager.ACTION_SET_NEW_PASSWORD, Settings' security page)
     * and its fingerprints or face enrolled: Windows' sign-in options, where the phone's PIN and Windows Hello are set up --
     * the lock KeyguardManager tells of (megler.Biometrics). Sberbank Online's "set up a screen lock" before SberPay asks for
     * SET_NEW_PASSWORD, which ended on ActivityNotFoundException; its security settings opened nothing.
     */
    private static final java.util.Set<String> LOCK_SCREENS = new java.util.HashSet<>(java.util.Arrays.asList(
        "android.app.action.SET_NEW_PASSWORD", "android.settings.SECURITY_SETTINGS", "android.settings.BIOMETRIC_ENROLL",
        "android.settings.FINGERPRINT_ENROLL", "android.settings.FACE_ENROLL"));
    private static Application sApp;
    private static Handler sHandler;
    private static final int[] ids = new int[16];
    private static final float[] xs = new float[16], ys = new float[16];
    private static int down;
    private static long downTime;
    private static boolean sPausedByHost;

    private static ClassLoader sLoader;
    /** The app's class loader, as Android gives every app: a PathClassLoader over its APK and splits. Its classes say they come from
     *  it (Class.getClassLoader), and resources in the APKs are found through it. */
    public static ClassLoader classLoader() { return sLoader != null ? sLoader : AppRunner.class.getClassLoader(); }
    private static void installClassLoader() {
        boolean isolated = Splits.isolated();
        try {
            String libraries = Native.appLibraryPaths();
            StringBuilder path = new StringBuilder(libraries != null ? libraries + java.io.File.pathSeparatorChar : "").append(Native.apkPath());
            String[] splits = Native.splitPaths();
            // (none of the splits for an app that loads them in isolation: each feature split has a loader of its own, Splits)
            if (splits != null && !Splits.isolated()) for (String sp : splits) path.append(java.io.File.pathSeparatorChar).append(sp);
            sLoader = (ClassLoader) Class.forName("dalvik.system.PathClassLoader").getConstructor(String.class, String.class, ClassLoader.class)
                    .newInstance(path.toString(), android.content.pm.ApplicationInfo.self().nativeLibraryDir, AppRunner.class.getClassLoader());
            Native.setAppClassLoader(sLoader);
            Thread.currentThread().setContextClassLoader(sLoader);
        } catch (Throwable t) {
            if (isolated) throw new IllegalStateException("Cannot create the isolated app's base class loader", t);
            android.util.Log.w("Megler", "the app's class loader: " + t);
        }
    }

    private static AppComponentFactory sFactory = AppComponentFactory.DEFAULT;
    /** The factory the app's components are made by: its manifest's android:appComponentFactory, else the platform's. */
    public static AppComponentFactory componentFactory() { return sFactory; }
    /**
     * As LoadedApk makes the app's class loader: the manifest's factory made with the app's own class loader, and asked for the
     * class loader the app is to have (instantiateClassLoader), which is then the one the app's contexts give.
     */
    private static void installComponentFactory() {
        String name = Manifest.appComponentFactory;
        if (name == null) return;
        try {
            AppComponentFactory f = (AppComponentFactory) Class.forName(name, true, classLoader()).getDeclaredConstructor().newInstance();
            ClassLoader cl = f.instantiateClassLoader(classLoader(), android.content.pm.ApplicationInfo.self());
            sFactory = f;
            if (cl != null && cl != sLoader) {
                sLoader = cl;
                Thread.currentThread().setContextClassLoader(cl);
            }
            android.util.Log.i("Megler", "the app's components are made by its factory " + name);
        } catch (Throwable t) {
            android.util.Log.w("Megler", "the app's component factory " + name + " could not be made; the platform's makes them", t);
        }
    }

    public static void run(String activityClass, String applicationClass) throws Exception {
        sHeadless = activityClass == null;
        SharedMicrogWorker.prepareIfEnabled(sHeadless);
        SharedMicrogClientStartup.prepareIfEnabled();
        try {
            runApplication(activityClass, applicationClass);
        } catch (Exception | Error failure) {
            try { SharedMicrogClientStartup.close(); }
            catch (Exception | Error closeError) { failure.addSuppressed(closeError); }
            throw failure;
        }
        SharedMicrogClientStartup.close();
    }

    private static void runApplication(String activityClass, String applicationClass) throws Exception {
        // Watched from here, Application.onCreate and all: an app that stays on "starting" says in the log where its main thread is.
        Native.mainStarted();
        android.webkit.MimeTypeMap.meglerInstallDefault();
        KeyStoreProvider.install();
        Looper.prepareMainLooper();
        SharedMicrogClientStartup.startIfEnabled();
        sHandler = new Handler(Looper.getMainLooper());
        /* as RuntimeInit: every exception nothing caught is logged before any handler has it (its LoggingHandler, the pre-handler
           Thread.dispatchUncaughtException calls first), as the handler an app sets may end the process without a word -- Weather
           Channel's (Taboola's, under Chromium's) calls System.exit(0); and there is always a default handler (apps wrap it and
           call through). Android's kills the app; this one lets the thread end, as Megler did before. */
        UncaughtLogger uncaught = new UncaughtLogger();
        try { Thread.class.getMethod("setUncaughtExceptionPreHandler", Thread.UncaughtExceptionHandler.class).invoke(null, uncaught.logging); }
        catch (ReflectiveOperationException e) { android.util.Log.w("Megler", "no pre-handler for uncaught exceptions: " + e); }
        if (Thread.getDefaultUncaughtExceptionHandler() == null) Thread.setDefaultUncaughtExceptionHandler(uncaught);
        // As RuntimeInit.commonInit: the system property http.agent, the user agent HttpURLConnection and apps' own clients send.
        // It was not set, and TikTok 37's start read it and ended on its null (NetWorkInjectImpl.getUserAgentString).
        if (System.getProperty("http.agent") == null) System.setProperty("http.agent", defaultUserAgent());
        Manifest.read();
        Broadcasts.startNetworkUpdates(sHandler);
        // The app's targetSdkVersion told to the runtime, as handleBindApplication tells it: libcore's compatibility checks
        // read it, and it was 10000 (in development) for every app -- WeChat 6.7.3's Tinker calls Runtime.loadLibrary(String,
        // ClassLoader), which libcore refuses only above 24, and the app ended at its start.
        dalvik.system.VMRuntime.getRuntime().setTargetSdkVersion(Manifest.targetSdk);
        // And its heap's growth limit, as handleBindApplication has it: clamped without largeHeap (Native.heapBound).
        Native.heapBound(Manifest.largeHeap);
        // (the languages and the animator scale Android's Settings set for every app, before any of its code: megler.Look)
        Look.started();
        // (the locale's formats made beside the start, as the zygote has them made on Android: megler.Preload)
        Preload.started();
        // (Display size's density, as Android's window manager gives it to every app: megler.PhoneSettings)
        PhoneSettings.started();
        Screen.started();
        // The process the app runs as, named before any of its code runs (megler.Processes.started): the one the manifest names
        // for the activity it is started for -- the one another app asked for, else its launcher activity -- as Android starts
        // that process for it. The Google app's launcher activity is in ":googleapp", and its Application builds the object
        // graph of the process it is told it runs in.
        // Or, started again because its process ended with activities still to come (megler.Restarts: ProcessPhoenix's way), the
        // process of the first of them, which it starts in place of its launcher activity.
        Restarts.Again again = Restarts.take();
        String request = again != null ? null : Native.requestedActivity();
        // (Google Play services in a process of their own, megler.Ipc: a channel another app's process made to this one is
        // taken up at once, before the Application is made -- the other app waits for that, and each of its calls waits here
        // for what it needs; and an app that uses them asks for their process at once, which is there by the app's first ask.)
        if (request != null && request.startsWith(BACKGROUND + Ipc.MARKER)) Ipc.requested(request.substring(BACKGROUND.length()));
        // (and channels made for this process that no shell asks it to take up: the tests' two processes)
        Ipc.scanIfAsked();
        Ipc.warmGms();
        Manifest.Component first = again != null ? again.first : request != null && !relayed(request) ? askedFor(request) : null;
        Processes.started(first != null ? first : Manifest.activity(activityClass));
        installClassLoader();
        ClassLoader pathLoader = classLoader();
        // (the flag cronet-netlog: Cronet's own network log of an app that carries Cronet, hooked before any of its code runs)
        CronetNetLog.install(classLoader());
        MapsNetworkDiagnostics.install(classLoader());
        // Bound to the app, as handleBindApplication first sets mBoundApplication: what PairIP's factory reads (ActivityThread).
        android.app.ActivityThread.meglerBound(android.content.pm.ApplicationInfo.self(), Processes.current(), pathLoader);
        installComponentFactory();
        if (!sHeadless) ComposeNavigation.install(classLoader());
        boolean nativeUi = !sHeadless && NativeUi.enabled();
        if (nativeUi) AuroraStoreIcons.install(classLoader());
        if (nativeUi) SwitchCompatStyle.install(classLoader());
        if (nativeUi) ProgressIndicatorStyle.install(classLoader());
        if (nativeUi) ComposeNativeControlStyle.install(classLoader());
        ContextImpl base = ContextImpl.app();
        // The process is bound to the package as Android's handleBindApplication binds it, before the Application is made:
        // ActivityThread.mBoundApplication and its LoadedApk, which code reads by reflection and JNI (android.app.LoadedApk).
        android.app.ActivityThread.meglerBind(android.content.pm.ApplicationInfo.self(), Processes.current(), pathLoader, classLoader(), sFactory, base, providerInfos());
        // (and the base context has that LoadedApk in mPackageInfo, as Android's ContextImpl of the package has: megler.ContextImpl)
        ContextImpl.packageBound(android.app.ActivityThread.meglerPackageInfo());
        // As Android's handleBindApplication, before the app's code can make anything of TLS: the user's folder of authorities
        // for conscrypt's TrustedCertificateStore (AndroidCAStore's "user:" aliases, megler.UserCerts), and the app's network
        // security configuration.
        UserCerts.bind();
        android.security.net.config.NetworkSecurityConfigProvider.install(base);
        // The security providers are as a fresh process of the app's has them: its other processes, each with a list of its
        // own here, begin with them so (megler.Processes.providersReady).
        Processes.providersReady();
        String appCls = applicationClass != null ? applicationClass : Manifest.applicationClass;
        Native.startStep(1);
        Application app = makeApplication(appCls, base);
        android.app.ActivityThread.meglerApplicationAttached(app);
        installProviders(app);
        // (and the provider of the files picked or taken for the app, megler.Pickers: links to them kept from an earlier run work)
        Pickers.install();
        Looper.setInputSink(AppRunner::deliver);
        applyInsets();
        Native.startStep(2);
        android.app.ActivityThread.meglerInstrumentation().callApplicationOnCreate(app);
        Native.startStep(3);
        synchronized (sCreatedLock) { sCreated = true; sCreatedLock.notifyAll(); }
        Nfc.appStarted();
        SharedMicrogWorker.startIfEnabled(app);
        PersistentAlarms.restore();
        SharedMicrogClientStartup.applicationReady();
        Syncs.started();
        Installs.sweep(app);
        if (sHeadless) {
            android.util.Log.i("Megler", "headless application started");
            StandaloneBackgroundDelivery.started();
            Looper.loop();
            return;
        }
        Manifest.Component launcher = Manifest.activity(activityClass);
        Intent main = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        // started through the launcher's alias, the activity's component is the alias (Android compares that, not the class, when
        // the app later starts the target by name: LinkedIn's MainActivity starts a new one of itself and finishes)
        Manifest.Component entry = Manifest.launcher();
        String startedAs = entry != null && "activity-alias".equals(entry.kind) && activityClass.equals(entry.parentActivity) ? entry.name : activityClass;
        main.setComponent(new ComponentName(Native.packageName(), startedAs));
        main.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        // Started again for the activities its process ended with (megler.Restarts): those, with the intents they had, in the
        // order they were asked for, the last on top; the launcher's only should none of them be made. Another app's request
        // that came meanwhile comes after them.
        if (again != null) {
            final int launched = sLaunched;
            for (Intent i : again.intents(classLoader())) {
                try { startActivity(app, i, -1, null); }
                catch (RuntimeException e) { android.util.Log.w("Megler", "an activity the app is started again for was not started: " + i, e); }
            }
            sHandler.post(() -> {
                if (sLaunched != launched) return;
                android.util.Log.w("Megler", "none of the activities the app was started again for was made: it starts as from its launcher");
                try { launch(activityClass, main, null, -1, launcher, null, SHELL_REFERRER); }
                catch (RuntimeException e) { throw e; }
                catch (Exception e) { throw new RuntimeException(e); }
            });
            final String later = Native.requestedActivity();
            if (later != null) sHandler.post(() -> startRequested(later));
            Looper.loop();
            return;
        }
        // Started because another app asked for one of its activities (megler_start_activity before the app ran): that activity
        // is the app's first, with the intent the other app wrote, as Android starts the process for it -- not the launcher
        // activity and then it. Total Commander wakes its plug-ins by their LoadingActivity, and each opened with its main screen
        // as well. A request for nothing this app exports, or for an activity that was not made, leaves the start the launcher's:
        // startActivity makes the activity from the main loop, so the launcher's turn comes there too, after it. (The request
        // was taken before the Application was made, which runs in that activity's process; one that came while it was made
        // is taken now, as before, and its activity runs in its own process's scope where that is another.)
        if (request == null) request = Native.requestedActivity();
        // Started out of sight for another app's request (MEGLER_BACKGROUND_PREFIX: the shell started this package in the
        // background, megler_system_host.background_app): as Android starts a process for a service another app binds, no
        // activity -- the request alone is taken up, from the main loop, and nothing is shown. (docs/PLAY-LICENSING.md)
        if (request != null && request.startsWith(BACKGROUND) && relayed(request.substring(BACKGROUND.length()))) {
            final String alone = request.substring(BACKGROUND.length());
            sBackground = true;
            android.util.Log.i("Megler", "started in the background for another app's request (" + alone + "): no activity is started");
            sHandler.post(() -> startRequested(alone));
            Looper.loop();
            return;
        }
        // (An app's requests for its feature modules, or its licence checks, which the Play Store is started for, are no
        // activity: taken up from the main loop after the launcher's activity, as they were before, megler.PlaySplits and
        // megler.PlayLicensing.)
        if (request != null && relayed(request)) {
            final String splits = request;
            sHandler.post(() -> startRequested(splits));
            request = null;
        }
        Intent asked = request == null ? null : requested(request);
        if (asked != null) {
            final int launched = sLaunched;
            AppResults.requested(asked.getComponent().getClassName());
            try { startActivity(app, asked, -1, null); }
            catch (RuntimeException e) { android.util.Log.w("Megler", "the activity another app asked for was not started; the app starts as from its launcher", e); }
            sHandler.post(() -> {
                if (sLaunched != launched) return;
                try { launch(activityClass, main, null, -1, launcher, null, SHELL_REFERRER); }
                catch (RuntimeException e) { throw e; }
                catch (Exception e) { throw new RuntimeException(e); }
            });
        } else {
            launch(activityClass, main, null, -1, launcher, null, SHELL_REFERRER);
        }
        Looper.loop();
    }
    public static Application application() { return sApp; }
    private static Thread sApplicationCreator;
    private static Application makeApplication(String className, Context base) throws ReflectiveOperationException {
        Application app;
        sApplicationCreator = Thread.currentThread();
        try {
            app = android.app.ActivityThread.meglerInstrumentation().newApplication(
                classLoader(), className != null ? className : Application.class.getName(), base);
        } catch (ClassNotFoundException e) {
            if (sApp != null) throw e;
            android.util.Log.w("Megler", "no application class " + className);
            app = new Application();
            processApplication(app);
            app.meglerAttach(base);
        } finally {
            sApplicationCreator = null;
        }
        if (sApp != app) processApplication(app);
        return app;
    }
    /* The Application's onCreate returned: what another app's call into this process waits for (awaitCreated). */
    private static final Object sCreatedLock = new Object();
    private static boolean sCreated;
    /** Whether the Application's onCreate has returned, waited for up to `ms` (megler.Ipc: a call of another app's process that
        came before it, which on Android would wait for the process's start). */
    public static boolean awaitCreated(long ms) {
        long until = android.os.SystemClock.uptimeMillis() + ms;
        synchronized (sCreatedLock) {
            while (!sCreated) {
                long left = until - android.os.SystemClock.uptimeMillis();
                if (left <= 0) return false;
                try { sCreatedLock.wait(left); }
                catch (InterruptedException e) { Thread.currentThread().interrupt(); return sCreated; }
            }
            return true;
        }
    }
    /** The process's Application from now on, for Megler: here, Application and the contexts. (ActivityThread has it once it is
     *  attached, as Android's: meglerApplicationAttached.) */
    private static void processApplication(Application app) {
        sApp = java.util.Objects.requireNonNull(app, "Instrumentation returned no Application");
        Application.meglerSet(app);
        ContextImpl.setApplication(app);
    }
    /** Publish the initial Application before attachBaseContext, not applications made later by guest code. */
    public static void applicationMade(Application app) {
        if (Thread.currentThread() == sApplicationCreator && sApp == null) processApplication(app);
    }
    /* Android's LoggingHandler: FATAL EXCEPTION, the thread, the process and the stack. A thread of Google Play services' ends
       alone, as GmsCore's own process would on Android: as the pre-handler runs before any other, it gives the thread a handler
       of its own that says so and goes no further. MicroG's default one (ServiceCrashes) did that, but an app's handler made
       default later sits over it: Weather Channel's Taboola handler called System.exit(0) when a thread of GmsCore's crashed. */
    static final class UncaughtLogging implements Thread.UncaughtExceptionHandler {
        volatile Throwable logged;
        public void uncaughtException(Thread t, Throwable e) {
            // (a thread of one of the app's other processes that called exit on it: the process ended, and so does the thread)
            if (e instanceof Processes.Exited && t != Looper.getMainLooper().getThread()) {
                t.setUncaughtExceptionHandler(PROCESS_EXITED);
                return;
            }
            int scope;
            if (t != Looper.getMainLooper().getThread() && (scope = Native.thrownInService(e)) != 0) {
                // (a thread of another of the app's processes: that process ends alone, as on Android)
                Processes.endForUncaught(scope, t.getName());
                t.setUncaughtExceptionHandler(SERVICE_THREAD_ENDS);
                return;
            }
            logged = e;
            android.util.Log.e("AndroidRuntime", "FATAL EXCEPTION: " + t.getName() + "\nProcess: " + Processes.own() + ", PID: " + android.os.Process.myPid(), e);
        }
    }
    static final Thread.UncaughtExceptionHandler PROCESS_EXITED = (t, e) ->
        android.util.Log.i("Megler", "thread " + t.getName() + " ended: " + e.getMessage());
    /* (And one of the app's other processes, which has a pid of its own, ends with it, as on Android: Processes.endForUncaught.) */
    static final Thread.UncaughtExceptionHandler SERVICE_THREAD_ENDS = (t, e) -> {
        int scope = Native.thrownInService(e);
        boolean ends = Processes.ownPid(scope);
        android.util.Log.e("Megler", Processes.threadsOf(scope) + " thread " + t.getName() + " ended with an uncaught exception; "
            + (ends ? "its process ends with it, as on Android" : "on Android its process would, and the app goes on"), e);
        if (ends) Processes.endForUncaught(scope, t.getName());
    };
    static final class UncaughtLogger implements Thread.UncaughtExceptionHandler {
        final UncaughtLogging logging = new UncaughtLogging();
        public void uncaughtException(Thread t, Throwable e) {
            if (logging.logged != e) logging.uncaughtException(t, e);   // as KillApplicationHandler's ensureLogging
            if (t == Looper.getMainLooper().getThread()) { if (e instanceof RuntimeException) throw (RuntimeException) e; if (e instanceof Error) throw (Error) e; throw new RuntimeException(e); }
        }
    }

    /**
     * The app's content providers as Android's handleBindApplication is given them (ActivityThread's mBoundApplication.providers,
     * ActivityThread.meglerBind): higher initOrder first (Reddit builds its object graph in one that the startup initializers then
     * wait for), the rest in manifest order, each described as installProvider has it.
     */
    private static java.util.List<ProviderInfo> providerInfos() {
        java.util.ArrayList<Manifest.Component> ordered = new java.util.ArrayList<>(Manifest.providers);
        java.util.Collections.sort(ordered, (x, y) -> Integer.compare(y.initOrder, x.initOrder));
        java.util.ArrayList<ProviderInfo> list = new java.util.ArrayList<>();
        for (Manifest.Component p : ordered) {
            ProviderInfo info = new ProviderInfo();
            info.name = p.name; info.authority = p.authorities; info.packageName = Native.packageName(); info.exported = p.exported; info.metaData = p.metaData; info.grantUriPermissions = p.grantUriPermissions;
            info.splitName = p.split;
            info.initOrder = p.initOrder;
            info.applicationInfo = android.content.pm.ApplicationInfo.self();
            // As the manifest says them: android:readPermission and writePermission, else android:permission for both
            // (Android's SearchIndexablesProvider refuses to start without READ_SEARCH_INDEXABLES there).
            info.readPermission = p.readPermission != null ? p.readPermission : p.permission;
            info.writePermission = p.writePermission != null ? p.writePermission : p.permission;
            list.add(info);
        }
        return list;
    }

    /*
     * As handleBindApplication, once the Application is made and attached: the providers mBoundApplication holds then, which
     * the app may have changed meanwhile. An app whose classes a protection loads only later takes them out in its
     * attachBaseContext and installs them itself, through ActivityThread.installContentProviders, once its classes are there
     * (Mir Pay's protection asks for that method from its attachBaseContext).
     */
    private static void installProviders(Application app) {
        java.util.List<ProviderInfo> list = android.app.ActivityThread.meglerBoundProviders();
        if (list != null && !list.isEmpty()) installProviders(app, new java.util.ArrayList<>(list));
    }

    /**
     * As ActivityThread.installContentProviders: each provider made by the app's component factory and attached, in the
     * order given. One of an isolated split's is made by the split's class loader, on the split's context, as installProvider
     * makes it; one the manifest does not name, by the context's class loader.
     */
    public static void installProviders(Context context, java.util.List<ProviderInfo> providers) {
        for (ProviderInfo info : providers) {
            if (info == null || info.name == null) continue;
            Manifest.Component p = null;
            for (Manifest.Component c : Manifest.providers) if (info.name.equals(c.name)) { p = c; break; }
            if (p != null && !p.enabled) continue;
            try {
                ContentProvider cp = sFactory.instantiateProvider(p != null ? Splits.loaderOf(p) : context.getClassLoader(), info.name);
                cp.attachInfo(p != null ? Splits.contextOf(context, p) : context, info);
                ContentResolver.register(info.authority, cp);
            } catch (Throwable t) {
                android.util.Log.w("Megler", "content provider " + info.name + " did not start", t);
            }
        }
    }

    // ---- activities
    public static int stackSize() { return sStack.size(); }
    public static Activity top() { return sStack.isEmpty() ? null : sStack.get(sStack.size() - 1); }
    /** The activity at `i` in the stack, the lowest 0. */
    public static Activity activityAt(int i) { return sStack.get(i); }
    /** Whether `a` is above `b` in the stack (megler.ViewRoot puts an activity's window under those of the ones above it). */
    public static boolean isAbove(Activity a, Activity b) {
        int ia = sStack.indexOf(a), ib = sStack.indexOf(b);
        return ia >= 0 && ib >= 0 && ia > ib;
    }
    /**
     * Activity.isTaskRoot, as Android answers it: the lowest activity of the task that is not finishing (the lowest of all
     * when every one is). Not "started by none": Instagram's launcher activity starts its main activity and finishes, and
     * the main activity, root then, finishes itself in onCreate unless it is ("is not the root").
     */
    public static boolean isRoot(Activity a) {
        for (Activity b : sStack) if (!b.isFinishing()) return b == a;
        return !sStack.isEmpty() && sStack.get(0) == a;
    }
    public static CharSequence appLabel(Context c) {
        // (An activity of another package that runs here, megler.HostedApps: that app's label, not this one's number read in
        // its resources.)
        CharSequence hosted = HostedApps.label(c);
        if (hosted != null) return hosted;
        try { if (Manifest.appLabel != 0) return c.getResources().getText(Manifest.appLabel); } catch (Exception e) {}
        return Native.packageName();
    }
    /*
     * Who starts the activity the shell starts for the user's tap on the app's tile, as Activity.getReferrer says it. On
     * Android that is the launcher, an app of its own; here it is Windows' Start, which is no Android package, and the
     * platform's own name stands for it, a package every app can see (PackageManager answers for "android").
     */
    static final String SHELL_REFERRER = "android";
    /* The activities made so far (launch): run() tells by it whether the activity another app asked for was. */
    private static int sLaunched;

    static Activity launch(String cls, Intent intent, Activity caller, int request, Manifest.Component info) throws Exception {
        return launch(cls, intent, caller, request, info, null, null);
    }
    /**
     * An activity made and started; `state` the one a recreated activity saved, given to onCreate and to onRestoreInstanceState;
     * `referrer` the package that started it where that is not the app (Activity.getReferrer).
     */
    static Activity launch(String cls, Intent intent, Activity caller, int request, Manifest.Component info, Bundle state, String referrer) throws Exception {
        return launch(cls, intent, caller, request, info, state, referrer, caller, 0, 0);
    }
    private static Activity launch(String cls, Intent intent, Activity caller, int request, Manifest.Component info,
                                   Bundle state, String referrer, Activity source, long channel, long generation) throws Exception {
        return launch(cls, intent, caller, request, info, state, referrer, source, channel, generation, null);
    }
    private static Activity launch(String cls, Intent intent, Activity caller, int request, Manifest.Component info,
                                   Bundle state, String referrer, Activity source, long channel, long generation,
                                   ComponentName externalCaller) throws Exception {
        android.util.Log.d("Megler", "launch " + cls);
        // (The first activity launched, for the processor's profile's startup line: said once.)
        if (sLaunched == 0) Native.startStep(4);
        Activity prev = top();
        Activity a = make(cls, intent, caller, request, info);
        sLaunched++;
        if (externalCaller != null) a.meglerSetExternalCaller(externalCaller);
        SharedMicrogWorker.activityCreated(a, source, channel, generation);
        if (referrer != null) a.meglerSetReferrer(referrer);
        final boolean prevResumed = prev != null && prev.isResumedMegler();
        if (prevResumed) prev.meglerPause();
        sStack.add(a);
        if (sExitQueued) {
            sHandler.removeCallbacks(sExitIfEmpty);
            sExitQueued = false;
        }
        try {
            a.meglerCreate(state);
        } catch (RuntimeException | Error e) {
            /*
             * Its onCreate threw: on Android the app's process ends. Here the app goes on where the activity was Google Play
             * services' (startActivity says it failed); one of the app's own ends it still, as the exception goes on. Either
             * way the activity is taken off the stack at once, finished, any window it opened closed, and the one below
             * resumed as it was: it never was created, and is never stopped or destroyed -- Google Play services' help screen
             * failed in its layout so (a resource of theirs missing, 0.1.0.686), was finished, and its destruction at the next
             * idle ended in their lifecycle's "State must be at least 'CREATED' to be moved to 'DESTROYED'".
             */
            sStack.remove(a);
            a.meglerMarkFinished();
            ViewRoot.closeAll(a);
            if (prevResumed && top() == prev && !prev.isFinishing()) prev.meglerResume();
            updateOrientation();
            throw e;
        }
        if (!a.isFinishing()) { a.meglerStart(); if (state != null) a.meglerRestoreState(state); a.meglerPostCreate(state); a.meglerResume(); }
        if (prev != null && !a.isFinishing()) {
            final Activity p = prev;
            // the one below stops once the new one covers it (a translucent or floating window leaves it visible, as Android's
            // ActivityInfo.isTranslucentOrFloating): TikTok Lite's consent, a translucent activity, took its feed's window away,
            // and the screen behind it was black, then all black once its own view had gone (package 619)
            if (!a.getWindow().isFloating() && !a.getWindow().meglerIsTranslucent()) p.meglerStop();
        }
        updateOrientation();
        return a;
    }
    /** An activity made by whoever makes it, and attached; not created yet. */
    private static Activity make(String cls, Intent intent, Activity caller, int request, Manifest.Component info) throws Exception {
        Activity hosted = HostedApps.newActivity(cls, intent, caller, request, info);
        if (hosted != null) return hosted;
        // Megler's screens of Android's Settings are the system's, not the app's: its factory does not make them. Google Play
        // services' activities hosted here are GmsCore's, made in its scope on its context with its Application (MicroG).
        // And an activity of another app whose services run here is that package's, made the same way (megler.HostedApps):
        // another process's on Android, which the app's Instrumentation is not asked for or told of (Activity.meglerOtherProcess).
        // The app's own are made by the process's Instrumentation (ActivityThread.mInstrumentation: the platform's asks the
        // app's component factory, as before; an app's own may make another class for the name, as TikTok Lite's "mini" app
        // does). The other two are other processes' on Android: the app's Instrumentation neither makes them nor is called
        // at the steps of their life (Activity.meglerOtherProcess).
        boolean gms = MicroG.hosts(info), screen = SystemScreens.isScreen(cls);
        // An activity the manifest puts in another process than the one the app runs as (megler.Processes.own) is made in that
        // process's class scope, on a context of that process and with its Application (megler.Processes), as its services
        // are; the app's Instrumentation, the own process's, is not asked for it or called at the steps of its life. The
        // Google app's ":googleapp" opens Gemini's screens in ":search", whose Application builds that process's object graph.
        // Its intent's objects are made again by that scope's classes, as a Parcel between two processes makes them.
        Processes.Scope process = gms || screen || info == null ? null : Processes.ofActivity(info);
        if (process != null) {
            Activity a = (Activity) process.classLoader().loadClass(cls).getDeclaredConstructor().newInstance();
            a.meglerOtherProcess();
            a.meglerAttach(process.activityBase(), process.application(), Processes.forLoader(intent, process.classLoader()), info, caller, request);
            return a;
        }
        // An activity of an isolated split's is made by the split's class loader and has the split's context as its base, as
        // ActivityThread.performLaunchActivity makes it on ContextImpl.createActivityContext (megler.Splits).
        Activity a = screen ? (Activity) Class.forName(cls).newInstance()
                : gms ? MicroG.newActivity(cls) : android.app.ActivityThread.meglerInstrumentation().newActivity(Splits.loaderOf(info), cls, intent);
        if (gms || screen) a.meglerOtherProcess();
        Context base = gms ? MicroG.activityBase() : screen ? ContextImpl.forActivity() : Splits.contextOf(ContextImpl.forActivity(), info);
        a.meglerAttach(base, gms ? MicroG.activityApplication() : sApp, intent, info, caller, request);
        return a;
    }

    /* Where a relaunched activity is brought: started, its window not shown yet (whoever asked goes on: a result, then resume);
       resumed; resumed and paused again (on the screen under a translucent or floating one); stopped. */
    static final int TO_STARTED = 0, TO_RESUMED = 1, TO_PAUSED = 2, TO_STOPPED = 3;

    /*
     * An activity made again in its place, as ActivityThread.handleRelaunchActivity does it for a configuration change it does
     * not take (changes: what changed) and for Activity.recreate (0): the old one paused, stopped, its state saved -- its views'
     * with it (Activity.onSaveInstanceState) -- what it retains kept (onRetainNonConfigurationInstance: androidx's
     * ViewModels), and destroyed, isChangingConfigurations true all the while; the same component (its manifest's, not the
     * class the app's component factory made of it; its target, for one started through an <activity-alias>, the intent
     * keeping the alias) made again with the same intent at the same place in the stack, given the state in onCreate and
     * onRestoreInstanceState and the retained object in getLastNonConfigurationInstance, and brought to `to`. Activities that
     * started others for a result are the callers of those still; the new one is.
     */
    static Activity relaunch(Activity a, int changes, int to) {
        int idx = sStack.indexOf(a);
        if (idx < 0) return a;
        Manifest.Component info = a.meglerInfo();
        String cls = info == null ? a.getClass().getName() : "activity-alias".equals(info.kind) && info.parentActivity != null ? info.parentActivity : info.name;
        android.util.Log.i("Megler", "relaunch " + a.getClass().getName() + " as " + a.getComponentName().getClassName()
                           + (changes != 0 ? " for the configuration changes 0x" + Integer.toHexString(changes) : ""));
        a.meglerChanging(changes);
        if (a.isResumedMegler()) a.meglerPause();
        a.meglerStop();
        Bundle state = a.meglerSaveState();
        Object retained = a.meglerRetain();
        a.meglerDestroy();
        Activity n;
        try { n = make(cls, a.getIntent(), a.meglerCaller(), a.meglerRequestCode(), info); }
        catch (Exception e) { sStack.remove(idx); exitWhenLast(); throw new RuntimeException(e); }
        SharedMicrogWorker.activityReplaced(a, n);
        n.meglerSetExternalCaller(a.meglerExternalCaller());
        if (sWorkerSignInActivity == a) sWorkerSignInActivity = n;
        if (sClientSignIn != null && sClientSignIn.caller == a) sClientSignIn.caller = n;
        if (sClientAccountUi != null && sClientAccountUi.caller == a) sClientAccountUi.caller = n;
        n.meglerSetReferrer(a.meglerReferrer());
        n.meglerSetRetained(retained);
        sStack.set(idx, n);
        for (Activity o : sStack) if (o.meglerCaller() == a) o.meglerSetCaller(n);
        AppResults.replaced(a, n);
        Pickers.replaced(a, n);
        n.meglerCreate(state);
        if (!n.isFinishing()) {
            n.meglerStart();
            n.meglerRestoreState(state);
            n.meglerPostCreate(state);
            if (to == TO_RESUMED || to == TO_PAUSED) n.meglerResume();
            if (to == TO_PAUSED) n.meglerPause();
            else if (to == TO_STOPPED) n.meglerStop();
        }
        updateOrientation();
        return n;
    }

    /*
     * An activity on the screen, or coming back to it, meets the screen's configuration (megler.Screen), as Android's
     * ActivityRecord.ensureActivityConfiguration: what changed of the screen since it last met it is a relaunch (to `to`)
     * when it does not take all of it and a size it crosses is one its resources are made for (Screen.relaunchFor); heard
     * through onConfigurationChanged when it takes all of it; else only kept, its views laid out again all the same. The
     * activity in its place after it: itself, or the one made again.
     */
    static Activity ensureConfiguration(Activity a, int to) {
        /* (the system's configuration, as Android compares it: a language the app set in its own resources is no change) */
        android.content.res.Configuration was = a.meglerSystemConfig(), now = Screen.system();
        if (was == null || a.isFinishing() || a.isDestroyed()) return a;
        /* Developer options' Don't keep activities (megler.PhoneSettings): one that was stopped comes back made again from the
           state it saved, as Android, which destroyed it as it stopped, makes it then. */
        if (!a.meglerStarted() && PhoneSettings.dontKeepActivities()) {
            android.util.Log.i("Megler", "Don't keep activities: " + a.getClass().getName() + " made again from its saved state as it comes back");
            return relaunch(a, 0, to);
        }
        int changes = Screen.changes(was, now);
        if (changes == 0) return a;
        int handled = a.meglerHandledChanges();
        if ((Screen.relaunchFor(changes, was, now) & ~handled) != 0) return relaunch(a, changes, to);
        a.meglerConfigurationChanged(Screen.configuration(), (changes & ~handled) == 0);
        return a;
    }

    /** The screen was resized or turned (megler.Screen): each activity on the screen meets it now, the lowest first; one that is stopped, as it comes back. */
    static void screenChanged() {
        for (Activity a : new ArrayList<>(sStack)) {
            if (a.isFinishing() || !a.meglerStarted() || !sStack.contains(a)) continue;
            ensureConfiguration(a, a.isResumedMegler() ? TO_RESUMED : TO_PAUSED);
        }
    }

    /* What the shell was last told the app wants of the screen; -2: nothing yet. */
    private static int sOrientation = -2;
    /** The orientation told again, auto-rotate having changed (megler.PhoneSettings). */
    static void reorient() {
        sOrientation = -2;
        updateOrientation();
    }
    /*
     * How the activity in front wants the screen held, told to the shell when it changes (Native.setOrientation, Android's
     * SCREEN_ORIENTATION_*): the top activity's android:screenOrientation or setRequestedOrientation, as Android's window
     * manager takes it -- "behind" (3), and an activity that does not fill the screen and asks for nothing (a translucent or
     * floating one), leave it to the one below. With no activity, nothing is asked (-1).
     */
    public static void updateOrientation() {
        int want = -1;
        for (int i = sStack.size() - 1; i >= 0; i--) {
            Activity a = sStack.get(i);
            if (a.isFinishing()) continue;
            int o = a.getRequestedOrientation();
            if (o == 3) continue;
            if (o == -1 && (a.getWindow().isFloating() || a.getWindow().meglerIsTranslucent())) continue;
            want = o;
            break;
        }
        // (as Android's window manager holds it with auto-rotate off: megler.PhoneSettings)
        want = PhoneSettings.orientationFor(want);
        if (want == sOrientation) return;
        sOrientation = want;
        Native.setOrientation(want);
    }
    /**
     * An activity run inside another, as android.app.LocalActivityManager runs one (a TabActivity's tab, an ActivityGroup's
     * child): made by the app's factory and attached as AppRunner.launch does, its group its parent, and not on the stack --
     * its group is. Null when the app has no such activity. Its lifecycle is the manager's to move.
     */
    public static Activity makeChild(Activity parent, Intent intent) throws Exception {
        Manifest.Component info = Manifest.resolve(intent);
        if (info == null) {
            android.util.Log.w("Megler", "no activity for the child " + intent);
            return null;
        }
        // (An <activity-alias> runs the activity it names, as launch does.)
        String cls = "activity-alias".equals(info.kind) && info.parentActivity != null ? info.parentActivity : info.name;
        android.util.Log.d("Megler", "child " + cls + " of " + parent.getClass().getName());
        Activity a = android.app.ActivityThread.meglerInstrumentation().newActivity(Splits.loaderOf(info), cls, intent);
        a.meglerSetParent(parent);
        a.meglerAttach(Splits.contextOf(ContextImpl.forActivity(), info), sApp, intent, info, null, -1);
        return a;
    }
    /** The component an activity was started as: its class, or the alias it was reached through. */
    private static String startedAs(Activity a) {
        Intent i = a.getIntent();
        return i != null && i.getComponent() != null ? i.getComponent().getClassName() : a.getClass().getName();
    }
    /**
     * An activity another app asked this one for (megler_start_activity: microG's sign-in, which Play Store's AccountManager
     * asks for), from the main loop: started as Android starts an intent that names a component of this app -- if the
     * manifest has the activity and exports it, as Android requires of a component another app starts.
     */
    public static void startRequested(String request) {
        // (a request another app's process started this one for out of sight: taken up as any, the process shown or not)
        if (request != null && request.startsWith(BACKGROUND)) request = request.substring(BACKGROUND.length());
        // (not an activity, but an app's requests for its feature modules or its licence checks, in the Play Store:
        // megler.PlaySplits, megler.PlayLicensing)
        if (PlaySplits.requested(request) || PlayLicensing.requested(request)) return;
        // (a channel another app's process made to this one: megler.Ipc)
        if (Ipc.requested(request)) return;
        Intent i = requested(request);
        if (i == null) return;
        AppResults.requested(i.getComponent().getClassName());
        startActivity(sApp != null ? sApp : ContextImpl.app(), i, -1, null);
    }
    /*
     * The intent of another app's request: the one it wrote for the activity when the request names its file
     * (megler.PhoneApps.asked: its action, data, type, categories, flags and extras, which Total Commander's Wi-Fi plug-in
     * has the files to send in), else the plain one for the class; null, with a line in the log, for an activity the manifest
     * does not have or does not export.
     */
    /* The activity of the manifest another app's request names ("<class>" or "<class>~<its intent's file>"), where the app
       exports it (as requested below starts it); null otherwise. Read before the request's intent is. */
    /* Whether another app's request is no activity's name but the word that an app has requests for the Play Store -- its
       feature modules (megler.PlaySplits) or its licence checks (megler.PlayLicensing). */
    /** RuntimeInit.getDefaultUserAgent: "Dalvik/2.1.0 (Linux; U; Android 14; Pixel Build/AP1A)", of the phone Build says. */
    static String defaultUserAgent() {
        StringBuilder b = new StringBuilder(64).append("Dalvik/").append(System.getProperty("java.vm.version", "2.1.0")).append(" (Linux; U; Android ");
        String release = android.os.Build.VERSION.RELEASE;
        b.append(release != null && !release.isEmpty() ? release : "1.0");
        String model = android.os.Build.MODEL;
        if ("REL".equals(android.os.Build.VERSION.CODENAME) && model != null && !model.isEmpty()) b.append("; ").append(model);
        String id = android.os.Build.ID;
        if (id != null && !id.isEmpty()) b.append(" Build/").append(id);
        return b.append(')').toString();
    }

    /** megler.h's MEGLER_BACKGROUND_PREFIX: what the shell puts before a request it started this package out of sight for. */
    static final String BACKGROUND = "megler.background:";
    /** This process was started out of sight for another app's request, and has no activity of its own (run). */
    private static volatile boolean sBackground;
    /** Whether this process was started out of sight for another app's request (megler.PlayLicensing, megler.PlaySplits). */
    public static boolean startedInBackground() { return sBackground; }

    private static boolean relayed(String request) {
        return request.startsWith(PlaySplits.MARKER) || request.startsWith(PlayLicensing.MARKER) || request.startsWith(Ipc.MARKER);
    }
    private static Manifest.Component askedFor(String request) {
        int at = request.indexOf('~');
        Manifest.Component c = Manifest.activity(at < 0 ? request : request.substring(0, at));
        return c != null && c.exported ? c : null;
    }
    private static Intent requested(String request) {
        Object[] asked = PhoneApps.asked(request, classLoader());
        String cls = (String) asked[0];
        // (the component the intent reached: the activity, or an <activity-alias> of it, whose android:exported is the one
        // Android looks at)
        Manifest.Component c = Manifest.activity(((Intent) asked[1]).getComponent().getClassName());
        if (c == null || !c.exported) {
            android.util.Log.w("Megler", "another app asked for " + cls + ", which this app " + (c == null ? "does not have" : "does not export"));
            return null;
        }
        Intent i = ((Intent) asked[1]).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        // (what the intent is like, not what it says: its data and extras are the user's)
        Bundle extras = i.getExtras();
        android.util.Log.i("Megler", "another app asked for " + cls + (request.length() == cls.length() ? "" : " with its intent: action " + i.getAction()
            + ", type " + i.getType() + ", " + (i.getData() == null ? "no" : i.getData().getScheme() + ":") + " data, flags 0x" + Integer.toHexString(i.getFlags())
            + ", " + (extras == null ? 0 : extras.size()) + " extra(s)"));
        return i;
    }

    static void startSharedMicrogActivity(Intent i, long channel, long generation) {
        startSharedMicrogActivity(i, channel, generation, null, null);
    }

    private static Activity sWorkerSignInActivity;
    private static SharedMicrogSignIn.Completion sWorkerSignInResult;
    private static ClientSignIn sClientSignIn;
    private static ClientAccountUi sClientAccountUi;

    private static final class ClientAccountUi {
        Activity caller;
        final int request;
        ClientAccountUi(Activity caller, int request) { this.caller = caller; this.request = request; }

        void finish(int code, Bundle result) {
            if (sClientAccountUi != this) return;
            sClientAccountUi = null;
            if (caller.isFinishing() || caller.isDestroyed()) return;
            Intent data = null;
            if (code == 0 && result != null) {
                data = new Intent();
                String name = result.getString(android.accounts.AccountManager.KEY_ACCOUNT_NAME);
                String type = result.getString(android.accounts.AccountManager.KEY_ACCOUNT_TYPE);
                if (name != null) data.putExtra(android.accounts.AccountManager.KEY_ACCOUNT_NAME, name);
                if (type != null) data.putExtra(android.accounts.AccountManager.KEY_ACCOUNT_TYPE, type);
            }
            caller.meglerActivityResult(request, code == 0 ? Activity.RESULT_OK : Activity.RESULT_CANCELED, data);
        }
    }

    private static final class ClientSignIn {
        Activity caller;
        final int request;
        ClientSignIn(Activity caller, int request) { this.caller = caller; this.request = request; }

        void finish(int code, Intent result) {
            if (sClientSignIn != this) return;
            sClientSignIn = null;
            if (!caller.isFinishing() && !caller.isDestroyed()) caller.meglerActivityResult(request, code, result);
        }
    }

    static void startSharedMicrogActivity(Intent i, long channel, long generation, ComponentName caller,
                                         SharedMicrogSignIn.Completion completion) {
        startSharedMicrogActivity(i, channel, generation, caller, completion, null);
    }

    static void startSharedMicrogActivity(Intent i, long channel, long generation, ComponentName caller,
                                         SharedMicrogSignIn.Completion completion,
                                         java.util.function.Consumer<Boolean> launchedCallback) {
        Manifest.Component resolved = Manifest.resolve(i);
        if (resolved == null) {
            String systemScreen = SystemScreens.screenFor(i);
            if (systemScreen != null) resolved = SystemScreens.component(systemScreen);
        }
        final Manifest.Component component = resolved;
        if (component == null) throw new IllegalArgumentException("Shared microG activity not found");
        if (completion != null && (!SharedMicrogSignIn.SCREEN.equals(component.name) || !component.exported ||
                component.permission != null && !component.permission.isEmpty() || !MicroG.enabled(component)))
            throw new SecurityException("Google Sign-In activity is unavailable or private");
        final Intent intent = new Intent(i);
        if (intent.getComponent() == null) intent.setComponent(new ComponentName(Native.packageName(), component.name));
        final String cls = "activity-alias".equals(component.kind) && component.parentActivity != null ? component.parentActivity : component.name;
        if (!sHandler.post(() -> {
            if (!SharedMicrogWorker.activateOnMain(channel, generation)) {
                if (completion != null) completion.finish(Activity.RESULT_CANCELED, null);
                if (launchedCallback != null) launchedCallback.accept(false);
                return;
            }
            try {
                Activity launched = launch(cls, intent, null, -1, component, null, null, null, channel, generation, caller);
                if (completion != null) {
                    sWorkerSignInActivity = launched;
                    sWorkerSignInResult = completion;
                }
                if (launchedCallback != null) launchedCallback.accept(true);
            }
            catch (Throwable t) {
                if (completion == null) {
                    android.util.Log.e("Megler", "starting shared microG activity failed", t);
                    SharedMicrogWorker.dismissUi(channel, generation);
                } else {
                    android.util.Log.w("ACL", "Could not launch shared Google Sign-In activity");
                    completion.finish(Activity.RESULT_CANCELED, null);
                }
                if (launchedCallback != null) launchedCallback.accept(false);
            }
        })) throw new IllegalStateException("Shared microG activity could not be scheduled");
    }

    static boolean postSharedMicrog(Runnable action) {
        return sHandler != null && sHandler.post(action);
    }
    /** Context.startActivity: an activity of the app's own, or something the host can open (a web page, mail, the store). */
    public static void startActivity(Context from, Intent i, int request, Bundle opts) {
        if (SharedMicrogIdentity.isClient() && SharedMicrogAccounts.isAccountUiIntent(i)) {
            if (!(from instanceof Activity) || request < 0)
                throw new ActivityNotFoundException("Shared microG account screens require startActivityForResult");
            Activity caller = (Activity) from;
            String token = SharedMicrogAccounts.accountUiToken(i);
            if (token == null) throw new SecurityException("Invalid shared microG account screen request");
            if (!sHandler.post(() -> {
                if (caller.isFinishing() || caller.isDestroyed()) return;
                if (sClientAccountUi != null) {
                    caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null);
                    return;
                }
                ClientAccountUi pending = new ClientAccountUi(caller, request);
                sClientAccountUi = pending;
                try {
                    Services.startSharedMicrogAccountUi(token, new android.accounts.IAccountAuthenticatorResponse.Stub() {
                        @Override public void onResult(Bundle result) {
                            if (!sHandler.post(() -> pending.finish(0, result)))
                                android.util.Log.w("ACL", "Shared microG account result could not be scheduled");
                        }
                        @Override public void onRequestContinued() { }
                        @Override public void onError(int code, String message) {
                            if (!sHandler.post(() -> pending.finish(code, null)))
                                android.util.Log.w("ACL", "Shared microG account error could not be scheduled");
                        }
                    });
                } catch (android.os.RemoteException | RuntimeException failure) {
                    android.util.Log.w("ACL", "Shared microG account screen request failed");
                    pending.finish(android.accounts.AccountManager.ERROR_CODE_REMOTE_EXCEPTION, null);
                }
            })) throw new IllegalStateException("Shared microG account screen could not be scheduled");
            return;
        }
        if (request < 0 && StorePhoenix.request(i)) return;
        // FLAG_ACTIVITY_FORWARD_RESULT: the activity started takes this one's place as its caller's, as on Android -- its result
        // goes to whoever started this one, which gives its own up. GmsCore's UnpackingRedirectActivity starts the sign-in so,
        // and finishes.
        if ((i.getFlags() & Intent.FLAG_ACTIVITY_FORWARD_RESULT) != 0 && request < 0 && from instanceof Activity && ((Activity) from).meglerCaller() != null) {
            Activity a = (Activity) from;
            Activity caller = a.meglerCaller();
            int forwarded = a.meglerRequestCode();
            a.meglerForwardedResult();
            startActivity(caller, new Intent(i).setFlags(i.getFlags() & ~Intent.FLAG_ACTIVITY_FORWARD_RESULT), forwarded, opts);
            return;
        }
        // An APK to install (a file manager's, a browser's download, an app store's).
        // An app to uninstall (ACTION_DELETE of package:<name>), likewise: Megler asks the user.
        if (megler.Installs.isUninstall(i)) {
            android.util.Log.d("Megler", "startActivity " + i + " -> Megler's uninstaller");
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            megler.Installs.uninstall(i.getData().getSchemeSpecificPart(), (code, message) -> {
                if (request >= 0 && caller != null)
                    sHandler.post(() -> caller.meglerActivityResult(request,
                        code == 0 ? Activity.RESULT_OK : Activity.RESULT_CANCELED, null));
            });
            return;
        }
        if (megler.Installs.isInstall(from, i)) {
            android.util.Log.d("Megler", "startActivity " + i + " -> Megler's installer");
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            if (megler.Installs.hasInstallStatusProtocol()) {
                megler.Installs.installWithOutcome(from, i, (code, message) -> {
                    if (request >= 0 && caller != null)
                        sHandler.post(() -> caller.meglerActivityResult(request, code == 0 ? Activity.RESULT_OK : Activity.RESULT_CANCELED, null));
                });
            } else {
                megler.Installs.install(from, i);
                if (request >= 0 && caller != null) sHandler.post(() -> caller.meglerActivityResult(request, Activity.RESULT_OK, null));
            }
            return;
        }
        // Android's documents UI, gallery, photo picker and camera app (megler.Pickers): Windows' picker and camera, the result to
        // the caller once it is in front again. Before the app's own activities, as on Android, where these are the system's
        // (an app that takes GET_CONTENT itself, a file manager, asks the system's when it wants a file); and before Google
        // Play services', whose own photo picker an app may name.
        if (Pickers.start(from instanceof Activity ? (Activity) from : top(), i, request)) return;
        if (SharedMicrogIdentity.isClient() && SharedMicrogSignIn.targets(i)) {
            if (!(from instanceof Activity) || request < 0)
                throw new ActivityNotFoundException("Shared Google Sign-In requires startActivityForResult");
            Activity caller = (Activity) from;
            Intent intent = new Intent(i);
            if (!sHandler.post(() -> {
                if (caller.isFinishing() || caller.isDestroyed()) return;
                if (sClientSignIn != null) {
                    caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null);
                    return;
                }
                ClientSignIn pending = new ClientSignIn(caller, request);
                sClientSignIn = pending;
                try { Services.startSharedMicrogSignIn(intent, caller.getClass().getClassLoader(), pending::finish); }
                catch (RuntimeException failure) {
                    android.util.Log.w("ACL", "Shared Google Sign-In request failed");
                    pending.finish(Activity.RESULT_CANCELED, null);
                }
            })) throw new IllegalStateException("Google Sign-In could not be scheduled");
            return;
        }
        // An activity of Google Play services, which this app hosts (megler.MicroG.activity): it runs here, in GmsCore's class
        // scope and with its context, as GmsCore's services do -- its sign-in hands its screens objects of this process.
        final Manifest.Component hosted = MicroG.activity(i);
        if (hosted != null) {
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            final Activity source = ViewRoot.activityOf(from);
            // Its extras in GmsCore's class scope, as a Parcel between two processes makes them (megler.Processes.forLoader):
            // Spotify's SignInHubActivity (play-services-auth, the app's classes) handed GmsCore's sign-in its own
            // SignInConfiguration, which GmsCore cast to its class of that name: ClassCastException, and the sign-in never came.
            final Intent intent = Processes.forLoader(new Intent(i), MicroG.gmsLoader());
            if (intent.getComponent() == null) intent.setComponent(new ComponentName(GooglePackages.GMS, hosted.name));
            final String cls = "activity-alias".equals(hosted.kind) && hosted.parentActivity != null ? hosted.parentActivity : hosted.name;
            android.util.Log.d("Megler", "startActivity " + i + " -> Google Play services' " + cls + ", here");
            sHandler.post(() -> {
                try { launch(cls, intent, caller, request, hosted, null, null, source, 0, 0); }
                catch (Throwable t) { android.util.Log.e("Megler", "starting " + cls + " failed", t); }
            });
            return;
        }
        final Manifest.Component plugged = HostedApps.activity(from, i);
        if (plugged != null) {
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            final Activity source = ViewRoot.activityOf(from);
            final Intent intent = HostedApps.intentFor(plugged, i);
            final String cls = "activity-alias".equals(plugged.kind) && plugged.parentActivity != null ? plugged.parentActivity : plugged.name;
            android.util.Log.i("Megler", "hosted apps: " + intent.getComponent().getPackageName() + "/" + cls + " opens inside " + Native.packageName());
            if (!sHandler.post(() -> {
                try { launch(cls, intent, caller, request, plugged, null, null, source, 0, 0); }
                catch (Throwable t) { android.util.Log.e("Megler", "hosted apps: starting " + cls + " failed", t); }
            })) throw new ActivityNotFoundException("Hosted activity could not be scheduled");
            return;
        }
        // An activity of another app the phone has (a launcher's tap, an app opening another): the shell starts that app
        // (megler.PhoneApps), as Android starts another app's activity in its own process. Asked for a result, the caller
        // has it when it is in front again (megler.AppResults).
        String[] other = megler.PhoneApps.target(i);
        if (other != null) {
            if (request >= 0 && !AppResults.await(from instanceof Activity ? (Activity) from : top(), request, other[0], other[1])) {
                android.util.Log.w("ACL", "ACL interapp: activity result channel unavailable");
                throw new ActivityNotFoundException("Cannot receive a result from " + other[0]);
            }
            try {
                if (!megler.PhoneApps.start(i))
                    throw new ActivityNotFoundException("Could not resolve " + other[0]);
            } catch (RuntimeException | Error failure) {
                if (request >= 0) AppResults.cancelAwait();
                throw failure;
            }
            return;
        }
        // Android's screens about the Bluetooth radio (BluetoothAdapter.ACTION_REQUEST_ENABLE and the like): the phone's
        // Bluetooth settings, the result as the radio turns out (megler.Bluetooth.request).
        if (Bluetooth.request(from instanceof Activity ? (Activity) from : top(), i, request)) return;
        // Android's screens about NFC: the default payment service's dialog (CardEmulation.ACTION_CHANGE_DEFAULT: the phone's
        // own question), the NFC and tap-to-pay settings (megler.Nfc.request).
        if (Nfc.request(from instanceof Activity ? (Activity) from : top(), i, request)) return;
        // A text-to-speech engine's activities (TextToSpeech.Engine's ACTION_CHECK_TTS_DATA, GET_SAMPLE_TEXT, INSTALL_TTS_DATA),
        // Megler's engine's: its voices told, or Windows' speech settings shown (megler.Speech.request).
        if (Speech.request(from instanceof Activity ? (Activity) from : top(), i, request)) return;
        // A link, an address, a file of a type, for no package (megler.Resolver): the activity of this app's or of another
        // app's that takes it, as Android resolves it -- a web link to the apps approved for its domain, else to the browser
        // --, or "Open with" where several do. Nothing taking it, it goes on below as before.
        if (Resolver.start(from, i, request)) return;
        Manifest.Component c = Manifest.resolve(i);
        android.util.Log.d("Megler", "startActivity " + i + (c != null ? " -> " + c.name : " (not an activity of this app)"));
        if (c != null) {
            startOwn(from, i, request, c);
            return;
        }
        startUnresolvedActivity(from, i, request, opts);
    }

    private static void launchResolvedIntent(Intent intent, Activity caller, int request,
            Manifest.Component c, Activity source) throws Exception {
        if ((intent.getFlags() & Intent.FLAG_ACTIVITY_CLEAR_TOP) != 0) {
            // Compare the alias's real activity, not the alias component.
            String real = "activity-alias".equals(c.kind) && c.parentActivity != null ? c.parentActivity : c.name;
            for (int k = sStack.size() - 1; k >= 0; k--) if (!sStack.get(k).isFinishing() && sStack.get(k).getClass().getName().equals(real)) {
                Activity existing = sStack.get(k);
                while (top() != existing) finishNow(top(), false);
                if ((intent.getFlags() & 0x20000000 /* SINGLE_TOP */) != 0 || c.launchMode != 0) {
                    boolean up = existing.isResumedMegler();
                    if (!up) existing = ensureConfiguration(existing, TO_STARTED);
                    if (!up && !existing.meglerVisible()) { existing.meglerRestart(); existing.meglerStart(); }
                    existing.meglerNewIntent(intent);
                    if (!up) existing.meglerResume();
                    updateOrientation();
                    return;
                }
                finishNow(existing, false);
                break;
            }
        }
        if ((intent.getFlags() & 0x20000000 /* SINGLE_TOP */) != 0 || c.launchMode == 1) {
            Activity t = top();
            if (t != null && !t.isFinishing() && startedAs(t).equals(intent.getComponent().getClassName())) { t.meglerNewIntent(intent); return; }
        }
        launch("activity-alias".equals(c.kind) && c.parentActivity != null ? c.parentActivity : c.name, intent, caller, request, c, null, null, source, 0, 0);
    }

    private static void startUnresolvedActivity(Context from, Intent i, int request, Bundle opts) {
        // The phone's home screen (ACTION_MAIN with CATEGORY_HOME, of no activity of the app's own): the app goes to the back, as
        // on Android when the launcher comes in front, and nothing of it finishes (moveTaskToBack's way).
        if (isHome(i)) {
            android.util.Log.d("Megler", "startActivity " + i + " -> the phone's home: the app goes to the back");
            toBack();
            return;
        }
        android.net.Uri u = i.getData();
        String action = i.getAction();
        if (u != null && (Intent.ACTION_VIEW.equals(action) || Intent.ACTION_SENDTO.equals(action) || action == null || "android.intent.action.DIAL".equals(action))) {
            String s = u.toString();
            if (s.startsWith("market://")) s = "https://play.google.com/store/apps/" + s.substring(9);
            Native.openUrl(s);
            return;
        }
        if (Intent.ACTION_SEND.equals(action)) {
            String text = i.getStringExtra(Intent.EXTRA_TEXT);
            if (text != null) Native.share(text);
            return;
        }
        String hostUri = hostApplicationUri(i);
        if (hostUri != null) {
            Native.openUrl(hostUri);
            return;
        }
        if ("android.intent.action.CHOOSER".equals(action)) { Intent inner = i.getParcelableExtra("android.intent.extra.INTENT"); if (inner != null) startActivity(from, inner, request, opts); return; }
        // Android's sound picker (RingtoneManager.ACTION_RINGTONE_PICKER, the system's SoundPicker): Megler's, over the app
        // (megler.RingtonePicker). WhatsApp's "Notification tone" ended the app on the ActivityNotFoundException below.
        if (RingtonePicker.start(from, i, request)) return;
        // A screen of Android's Settings that Megler has (megler.SystemScreens): shown on top of the app.
        final String screen = SystemScreens.screenFor(i);
        if (screen != null) {
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            final Activity source = ViewRoot.activityOf(from);
            final Intent intent = new Intent(i);
            android.util.Log.d("Megler", "startActivity " + i + " -> Megler's " + screen);
            sHandler.post(() -> {
                if (!SharedMicrogWorker.permitsActivityStart(source)) {
                    android.util.Log.w("Megler", "Ignoring system screen from an old shared microG session");
                    return;
                }
                try { launch(screen, intent, caller, request, SystemScreens.component(screen), null, null, source, 0, 0); }
                catch (Throwable t) { android.util.Log.e("Megler", "starting " + screen + " failed", t); }
            });
            return;
        }
        // Android's location settings (an app's "turn the location on"): Windows' page of them, where the phone's location is
        // switched on; a caller that asked for a result hears the user backed out once it is in front again (windowsSettingsBack).
        if ("android.settings.LOCATION_SOURCE_SETTINGS".equals(action)) {
            android.util.Log.d("Megler", "startActivity " + i + " -> Windows' location settings (ms-settings:privacy-location)");
            Native.openUrl("ms-settings:privacy-location");
            awaitWindowsPage(from instanceof Activity ? (Activity) from : top(), request);
            return;
        }
        // Android's screens of the phone's lock (LOCK_SCREENS): Windows' sign-in options; a caller that asked for a result hears
        // RESULT_CANCELED once it is in front again, as from Android's Settings' Back, and asks KeyguardManager again.
        if (LOCK_SCREENS.contains(action)) {
            android.util.Log.d("Megler", "startActivity " + i + " -> Windows' sign-in options (ms-settings:signinoptions)");
            Native.openUrl("ms-settings:signinoptions");
            awaitWindowsPage(from instanceof Activity ? (Activity) from : top(), request);
            return;
        }
        /* a screen of the system's (the account chooser, Settings pages, the permission dialog, the permission controller's lists of
           permissions and of apps, the certificate installer): Megler has none of them -- asked for a result, the caller hears the
           user backed out, as it would on a phone; otherwise nothing opens */
        String pkg = i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
        // SystemUI's brightness dialog, which Android's Settings opens at Display > Brightness level: Megler's (megler.Brightness).
        if ("com.android.intent.action.SHOW_BRIGHTNESS_DIALOG".equals(action)) {
            final Activity over = from instanceof Activity ? (Activity) from : top();
            sHandler.post(() -> Brightness.showDialog(over));
            return;
        }
        boolean system = "android".equals(pkg) || "com.android.settings".equals(pkg) || "com.android.permissioncontroller".equals(pkg)
            || "com.android.certinstaller".equals(pkg)
            || (action != null && (action.startsWith("android.settings.") || action.startsWith("android.provider.Settings") || PERMISSION_SCREENS.contains(action)));
        if (system) {
            final Activity caller = from instanceof Activity ? (Activity) from : top();
            if (request >= 0 && caller != null) sHandler.post(() -> caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null));
            return;
        }
        throw new ActivityNotFoundException("No Activity found to handle " + i);
    }

    static String hostApplicationUri(Intent intent) {
        if (!Intent.ACTION_MAIN.equals(intent.getAction()) || intent.getData() != null || intent.getComponent() != null ||
                intent.getPackage() != null || intent.getSelector() != null) return null;
        boolean email = intent.hasCategory(Intent.CATEGORY_APP_EMAIL);
        boolean messaging = intent.hasCategory(Intent.CATEGORY_APP_MESSAGING);
        if (email == messaging) return null;
        return email ? "mailto:" : "sms:";
    }
    /* The process of Android's phone app, where the platform's telephony stack lives (startOwn). */
    private static final String PHONE_PROCESS = "com.android.phone";
    /** An activity of the app's own, `c`, started with the intent: brought back where it is on the stack and its launch mode or
     *  the intent's flags say so, made anew otherwise (megler.Resolver starts one so too). */
    static void startOwn(Context from, Intent i, int request, Manifest.Component c) {
        final Activity caller = from instanceof Activity ? (Activity) from : top();
        final Activity source = ViewRoot.activityOf(from);
        /* An activity the platform runs in the phone's own process (android:process="com.android.phone": Android's Settings'
           Access Point Names, SIM card lock, radio information), beside the telephony stack it reaches there (UiccController,
           PhoneFactory). Megler has no such process -- the phone's cellular connection is Windows' -- and Settings ended on
           "UiccController.getInstance can't be called before make()". It is not started, as a screen of the system's that
           Megler has none of (below); Settings shows the way to none of them here, as on a phone without mobile data. */
        if (PHONE_PROCESS.equals(Manifest.processOf(c)) && !PHONE_PROCESS.equals(Native.packageName())) {
            android.util.Log.w("Megler", "startActivity " + i + ": " + c.name + " runs in the phone's own process (" + PHONE_PROCESS
                + "), which Megler has not: not started");
            if (request >= 0 && caller != null) sHandler.post(() -> caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null));
            return;
        }
        final Intent intent = new Intent(i);
        if (intent.getComponent() == null) intent.setComponent(new ComponentName(Native.packageName(), c.name));
        // Still to come until the main loop gets to it: a process of the app's that ends meanwhile has the app started again for
        // it, as Android starts a process for an activity its task has (megler.Restarts: ProcessPhoenix starts its activity of
        // ":phoenix" and ends the main process).
        final Restarts.Pending pending = Restarts.posted(intent, c);
        sHandler.post(() -> {
            Restarts.taken(pending);
            if (!SharedMicrogWorker.permitsActivityStart(source)) {
                android.util.Log.w("Megler", "Ignoring activity start from an old shared microG session");
                return;
            }
            try {
                // the activity itself, as Android compares realActivity: one started through an <activity-alias> is its target's,
                // whose launch mode is the one that counts
                String real = "activity-alias".equals(c.kind) && c.parentActivity != null ? c.parentActivity : c.name;
                Manifest.Component realInfo = real.equals(c.name) ? c : Manifest.activity(real);
                int mode = realInfo != null ? realInfo.launchMode : c.launchMode;
                /*
                 * FLAG_ACTIVITY_CLEAR_TOP, or an activity of launch mode singleTask (2) or singleInstance (3): one of it
                 * already on the stack is brought back with the intent and the activities above it go, as Android does
                 * with an instance of it in its task -- the app's stack is its one task here, and taskAffinity is not
                 * looked at. Viber's RegistrationActivity (singleTask) was made anew at every start, four of it in one
                 * session (0.1.0.699), where Android gives the one there onNewIntent.
                 */
                if ((intent.getFlags() & Intent.FLAG_ACTIVITY_CLEAR_TOP) != 0 || mode == 2 || mode == 3) {
                    // not one that is finishing, as Android passes over those: Instagram's main activity, finished in
                    // its onCreate, was started again (onRestart, onStart) and failed for the state it never made
                    for (int k = sStack.size() - 1; k >= 0; k--) if (!sStack.get(k).isFinishing() && sStack.get(k).getClass().getName().equals(real)) {
                        Activity existing = sStack.get(k);
                        while (top() != existing) finishNow(top(), false);
                        if ((intent.getFlags() & 0x20000000 /* SINGLE_TOP */) != 0 || mode != 0) {
                            // singleTop, singleTask, singleInstance, or asked for: the intent comes to it, as Android brings it
                            // back -- onRestart and onStart when it was stopped, onNewIntent, then onResume
                            boolean up = existing.isResumedMegler();
                            // (meeting the screen as it is now first: made again, the intent goes to the new one)
                            if (!up) existing = ensureConfiguration(existing, TO_STARTED);
                            if (!up && !existing.meglerVisible()) { existing.meglerRestart(); existing.meglerStart(); }
                            existing.meglerNewIntent(intent);
                            if (!up) existing.meglerResume();
                            updateOrientation();
                            return;
                        }
                        // standard: it goes, and the activity is started again with this intent (below)
                        finishNow(existing, false);
                        break;
                    }
                }
                if ((intent.getFlags() & 0x20000000 /* SINGLE_TOP */) != 0 || mode == 1) {
                    Activity t = top();
                    if (t != null && !t.isFinishing() && startedAs(t).equals(intent.getComponent().getClassName())) { t.meglerNewIntent(intent); return; }
                }
                // an <activity-alias> starts the activity it names; the intent keeps the alias as its component, as on Android
                launch("activity-alias".equals(c.kind) && c.parentActivity != null ? c.parentActivity : c.name, intent, caller, request, c, null, null, source, 0, 0);
            } catch (Processes.Ended e) {
                // Its process ended as its Application was made (megler.Processes): on Android that process crashed, the
                // activity was never made, and the one that asked for a result hears RESULT_CANCELED; the app goes on.
                android.util.Log.e("Megler", "starting " + c.name + " failed: " + e.getMessage());
                if (request >= 0 && caller != null) sHandler.post(() -> caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null));
            } catch (Processes.Exited e) {
                // The activity's process called exit in its onCreate (megler.Processes.exiting), as ProcessPhoenix's activity of
                // ":phoenix" does once it has started the app again: that process ends, and the main loop goes on (Looper). Wrapped
                // in a RuntimeException, as it was, the Looper did not know it, and Aurora Store's main thread ended on it.
                throw e;
            } catch (Throwable t) {
                android.util.Log.e("Megler", "starting " + c.name + " failed", t);
                if (t instanceof RuntimeException) throw (RuntimeException) t;
                throw new RuntimeException(t);
            }
        });
    }
    /** Activity.finish: the one below comes back (with the result when it asked for one). */
    public static void finish(Activity a) {
        boolean deferExit = !finishingFromBack();
        sHandler.post(() -> finishNow(a, true, deferExit));
    }
    static void finishSharedMicrogActivities(long channel, long generation) {
        ArrayList<Activity> activities = new ArrayList<>(sStack);
        for (int i = activities.size() - 1; i >= 0; i--) {
            Activity activity = activities.get(i);
            if (SharedMicrogWorker.frameOwnedBy(activity, channel, generation)) {
                activity.meglerMarkFinished();
                finishNow(activity, false);
            }
        }
        for (Ending ending : new ArrayList<>(sEnding))
            if (SharedMicrogWorker.frameOwnedBy(ending.activity, channel, generation)) ending.run();
        ViewRoot.removeSharedMicrogWindows(channel, generation);
    }

    private static void finishNow(Activity a, boolean resumeBelow) {
        finishNow(a, resumeBelow, false);
    }

    private static void finishNow(Activity a, boolean resumeBelow, boolean deferExit) {
        android.util.Log.d("Megler", "finish " + a.getClass().getName());
        int idx = sStack.indexOf(a);
        if (idx < 0) return;
        // (Finishing from here on, as Android's finishActivityLocked marks one: an activity cleared from above another brought
        // back -- FLAG_ACTIVITY_CLEAR_TOP, a singleTask one -- or the app's end says isFinishing() in its onPause and onDestroy.)
        a.meglerMarkFinished();
        boolean wasTop = idx == sStack.size() - 1;
        if (a.isResumedMegler()) a.meglerPause();
        sStack.remove(idx);
        if (sClientSignIn != null && sClientSignIn.caller == a) sClientSignIn = null;
        if (sClientAccountUi != null && sClientAccountUi.caller == a) sClientAccountUi = null;
        if (a == sWorkerSignInActivity) {
            SharedMicrogSignIn.Completion completion = sWorkerSignInResult;
            sWorkerSignInActivity = null;
            sWorkerSignInResult = null;
            // Let the activity finish teardown before releasing its worker surface.
            sHandler.post(() -> completion.finish(a.meglerResultCode(), a.meglerResultData()));
        }
        AppResults.finished(a);
        Activity below = top();
        // (one below that is finishing too stays down: it goes when its own finish comes)
        boolean back = wasTop && below != null && resumeBelow && !below.isFinishing();
        if (back) {
            a.meglerHideFinished();
            Activity caller = a.meglerCaller();
            boolean result = caller != null && a.meglerRequestCode() >= 0 && caller == below;
            // It meets the screen as it is now as it comes back (the screen may have been turned meanwhile): made again first when
            // it must be, the result going to the one made again, as Android hands a relaunched activity its pending results.
            if (!below.isResumedMegler()) below = ensureConfiguration(below, TO_STARTED);
            updateOrientation();
            // The result in the caller's class scope where the activity was of another's (Google Play services' hosted here),
            // as a Parcel between two processes makes it: GmsCore's sign-in hands its own GoogleSignInAccount back to the app's
            // SignInHubActivity, which has a class of that name of its own (megler.Processes.forLoader).
            if (result) {
                Intent data = a.meglerResultData();
                if (a.getClass().getClassLoader() != below.getClass().getClassLoader()) data = Processes.forLoader(data, below.getClass().getClassLoader());
                below.meglerActivityResult(a.meglerRequestCode(), a.meglerResultCode(), data);
            }
            if (!below.isResumedMegler()) {
                if (!below.meglerVisible()) { below.meglerRestart(); below.meglerStart(); }
                below.meglerResume();
            }
            endWhenShown(a);
            return;
        }
        a.meglerStop();
        a.meglerDestroy();
        updateOrientation();
        exitWhenLast(deferExit);
    }
    private static long sBackAt;
    private static boolean sHeadless;
    private static boolean sExitQueued, sExitImmediate;
    private static final long EXIT_GRACE_MS = 1000;
    private static final Runnable sExitIfEmpty = () -> {
        if (!sHeadless && sStack.isEmpty()) {
            endPending();
            if (sStack.isEmpty()) Native.exit();
        }
        sExitQueued = false;
    };

    private static void exitWhenLast() { exitWhenLast(false); }

    private static void exitWhenLast(boolean defer) {
        if (sHeadless) {
            if (sStack.isEmpty()) {
                final Runnable finishedSettings = SharedMicrogWorker.settingsActivityStackEmpty();
                sHandler.postDelayed(() -> {
                    if (sStack.isEmpty()) finishedSettings.run();
                }, EXIT_GRACE_MS);
            }
            return;
        }
        if (!sStack.isEmpty() || (sExitQueued && (defer || sExitImmediate))) return;
        if (sExitQueued) sHandler.removeCallbacks(sExitIfEmpty);
        sExitQueued = true;
        sExitImmediate = !defer;
        if (defer) {
            // Guest code can post its next activity after finishing a splash screen.
            android.util.Log.i("Megler", "ACL lifecycle: waiting for a replacement activity after finish");
            sHandler.postDelayed(sExitIfEmpty, EXIT_GRACE_MS);
        } else {
            sHandler.post(sExitIfEmpty);
        }
    }
    /** Reports process-local Android work so the host can keep a standalone app alive without its window. */
    public static synchronized void backgroundWorkChanged() {
        boolean active = Services.hasBackgroundWork()
            || Broadcasts.hasBackgroundWork()
            || android.app.job.JobScheduler.Impl.hasPendingJobs()
            || android.app.AlarmManager.hasPendingAlarms();
        Native.backgroundWorkChanged(active);
    }
    /*
     * A finished activity whose place the one below took (finishNow): hidden at once, and stopped and destroyed once the one
     * below has been drawn and the main thread has nothing left to do, as Android stops a finishing activity only when the
     * next one is visible, at its thread's idle report -- ten seconds at most. What the activity began as it finished goes
     * on until then: Pyaterochka's sign-in (an OIDC library's HandleRedirectActivity) saves the address it was sent back to
     * from a coroutine of its lifecycleScope, through DataStore, and finishes; destroyed in the same message, the coroutine
     * was cancelled before DataStore ran its edit on the main thread, nothing was saved, and the app's sign-in said "No
     * responseUri present" (package 576).
     */
    private static final ArrayList<Ending> sEnding = new ArrayList<>();
    private static final class Ending implements Runnable {
        final Activity activity;
        private boolean done;
        Ending(Activity activity) { this.activity = activity; }
        @Override public void run() {
            if (done) return;
            done = true;
            sEnding.remove(this);
            sHandler.removeCallbacks(this);
            activity.meglerStop();
            activity.meglerDestroy();
            exitWhenLast(true);
        }
    }
    private static void endWhenShown(final Activity a) {
        final Ending end = new Ending(a);
        sEnding.add(end);
        android.view.Choreographer.getMainThreadInstance().postCallback(android.view.Choreographer.CALLBACK_COMMIT,
            () -> Looper.myQueue().addIdleHandler(() -> { end.run(); return false; }), null);
        sHandler.postDelayed(end, 10_000);
    }
    /** The finished activities not stopped yet, stopped and destroyed now: before the app ends. */
    private static void endPending() { for (Runnable r : new ArrayList<>(sEnding)) r.run(); }
    public static void finishAll() { sHandler.post(() -> {
        boolean none = sStack.isEmpty();
        while (!sStack.isEmpty()) finishNow(top(), false);
        endPending();
        if (sHeadless || none && sBackground) Native.exit();
        else exitWhenLast();
    }); }
    /*
     * Activity.finishAffinity(), as Android's ActivityStack.finishActivityAffinityLocked: the activity and those under it of
     * its task affinity (android:taskAffinity, the package's unless the manifest names another) go, together; those it
     * started, above it, stay, and so does the first one down of another affinity, which comes back if the top went. None
     * of those going comes back on the way: all are finishing before the first goes, as Android marks each finishing at
     * once. They went one after another here, each the top in its turn, so the one under it was resumed before it went
     * too. Messenger's first-run screen finishes so on Back when it finds no home to go to (0.1.0.673): its main activity,
     * resumed for that moment, asked for the first-run screen again (Messenger looks for a pending first-run at every
     * resume) and finished; the one it asked for finished in its onCreate, as the first was not destroyed yet; and the app
     * ended.
     */
    public static void finishAffinity(Activity a) {
        a.meglerMarkFinished();     /* isFinishing at once, as Activity.finishAffinity has it once the system took it */
        boolean deferExit = !finishingFromBack();
        sHandler.post(() -> {
            int i = sStack.indexOf(a);
            if (i < 0) return;
            String affinity = affinity(a);
            ArrayList<Activity> going = new ArrayList<>();
            for (int k = i; k >= 0 && java.util.Objects.equals(affinity(sStack.get(k)), affinity); k--) going.add(sStack.get(k));
            for (Activity g : going) g.meglerMarkFinished();
            for (Activity g : going) finishNow(g, true, deferExit);
        });
    }
    /** An activity's task affinity: its manifest's (megler.Manifest.Component.taskAffinity); the package's for one with none. */
    static String affinity(Activity a) {
        Manifest.Component c = a.meglerInfo();
        return c != null ? c.taskAffinity : Manifest.packageName;
    }
    /*
     * Activity.recreate, as Android does it: the same component made again (its manifest's, not the class the app's component
     * factory made of it) with the same intent, given the state the old one saved after it stopped. It made the old one's
     * class again with no state: Facebook's factory makes its splash screen's class for its main activity until the app is
     * ready and then recreates that activity to have the real one made -- and got its splash screen again, for good.
     */
    public static void recreate(Activity a) {
        sHandler.post(() -> {
            if (!sStack.contains(a) || a.isFinishing()) return;
            // One started through an <activity-alias> is its target made again, the intent keeping the alias, as on Android: Play
            // Store's main activity, recreated for new server flags, was looked for as the class com.android.vending.AssetBrowserActivity,
            // its launcher's alias, and the app ended on a ClassNotFoundException (package 570). (relaunch takes the target.)
            android.util.Log.d("Megler", "recreate " + a.getClass().getName() + " as " + a.getComponentName().getClassName());
            relaunch(a, 0, a.isResumedMegler() ? TO_RESUMED : a.meglerStarted() ? TO_PAUSED : TO_STOPPED);
        });
    }

    // ---- input from Megler
    static void resetSharedMicrogInput() {
        sMoves = null;
        down = 0;
        InputMethods.resetShared();
    }

    static void deliverSharedMicrogInput(int type, String[] fields) {
        movesDispatched();
        if (type == 12) {
            touch(Integer.parseInt(fields[3]), Integer.parseInt(fields[4]),
                Integer.parseInt(fields[5]), Integer.parseInt(fields[6]), SystemClock.uptimeMillis());
        } else if (type == 13) {
            back(0);
        } else if (type == 14) {
            InputMethods.deliverShared("t" + fields[3]);
        } else if (type == 15) {
            int key = Integer.parseInt(fields[3]);
            if (key == 1) InputMethods.deliverShared("d");
            else if (key == 2) InputMethods.sharedEnter();
            else {
                int[] codes = { 0, 0, 0, 112, 21, 22, 19, 20, 122, 123 };
                int code = codes[key];
                long t = SystemClock.uptimeMillis();
                KeyEvent downEvent = new KeyEvent(t, t, KeyEvent.ACTION_DOWN, code, 0);
                KeyEvent upEvent = new KeyEvent(t, t, KeyEvent.ACTION_UP, code, 0);
                if (!InputMethods.key(downEvent)) ViewRootDispatch.key(downEvent);
                if (!InputMethods.key(upEvent)) ViewRootDispatch.key(upEvent);
            }
        } else if (type == 16) {
            InputMethods.deliverShared("h");
        }
    }

    private static final int EV_WHEEL = 15;
    private static final int EV_HOVER_MOVE = 16, EV_HOVER_EXIT = 17;
    private static final int EV_MOUSE_BUTTONS = 18;
    private static final int EV_MEMORY = 21;
    private static boolean sHovering;
    private static int sKeyboardMeta;
    private static int sMouseButtons;
    private static long sMouseDownTime;
    private static float sMouseX, sMouseY;
    /** [n, n x (phase, id, xbits, ybits), n x (timeLow, timeHigh), n x (extra0, extra1)].
     * The last section is wheel axes, except for keys where it is meta state and scan code. */
    private static void deliver(int[] ev) {
        int n = ev[0];
        for (int k = 0; k < n; k++) {
            int phase = ev[1 + 4 * k], id = ev[2 + 4 * k];
            float x = Float.intBitsToFloat(ev[3 + 4 * k]), y = Float.intBitsToFloat(ev[4 + 4 * k]);
            try {
                // Anything but a finger: the moves kept before it go out first (moveBatched).
                if (phase <= 5 || (phase >= EV_WHEEL && phase <= 20)) PhoneSettings.input();
                if (phase >= 4) movesDispatched();
                if (phase == 5) { back(id); continue; }
                if (phase == 6) {
                    if (id != 0) {
                        cancelMouseButtons();
                        if (sHovering) dispatchMouseGeneric(MotionEvent.meglerHover(SystemClock.uptimeMillis(),
                                MotionEvent.ACTION_HOVER_EXIT, sMouseX, sMouseY, sKeyboardMeta));
                        sHovering = false;
                        sKeyboardMeta = 0;
                    }
                    hostPause(id != 0);
                    continue;
                }
                if (phase == 7) { InputMethods.deliverPending(); continue; }
                if (phase == 8) { applyInsets(); continue; }
                if (phase == 9) { Web.deliver(); continue; }
                if (phase == 10) { Phone.deliver(); continue; }
                if (phase == 11) { Screen.changed(); continue; }
                if (phase == 12) { Pickers.answered(id); continue; }
                if (phase == 13) { UiActions.deliver(id, ev[3 + 4 * k], ev[4 + 4 * k]); continue; }
                if (phase == 14) { UiActions.deliverText(id, Native.pollUiText(ev[3 + 4 * k])); continue; }
                if (phase == 19) { android.view.InputDevice.meglerDevicesChanged(); continue; }
                if (phase == 20) { joystick(id); continue; }
                if (phase == EV_MEMORY) { memoryShort(id, ev[3 + 4 * k] != 0); continue; }
                if (phase == 4 && ev[3 + 4 * k] >>> 8 != 0) {
                    int extra = 1 + 6 * n + 2 * k;
                    deviceKey(id, ev[3 + 4 * k], ev[extra]);
                    continue;
                }
                if (phase == 4) {
                    long t = SystemClock.uptimeMillis();
                    int extra = 1 + 6 * n + 2 * k;
                    sKeyboardMeta = ev[extra];
                    KeyEvent ke = new KeyEvent(t, t,
                            ev[3 + 4 * k] != 0 ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, id,
                            ev[4 + 4 * k], ev[extra], hardwareKeyDevice(ev[extra + 1]), ev[extra + 1],
                            KeyEvent.FLAG_FROM_SYSTEM, android.view.InputDevice.SOURCE_KEYBOARD);
                    // A media key (the phone's media controls send them) is the active media session's, as on Android;
                    // with none, it is the window's like any other key.
                    if (android.media.session.MediaSession.meglerMediaKey(ke)) continue;
                    if (!InputMethods.key(ke)) ViewRootDispatch.key(ke);
                    continue;
                }
                // Use the arrival time, even when several events were queued
                // during a slow frame. VelocityTracker needs the real spacing.
                int time = 1 + 4 * n + 2 * k;
                long eventTime = ev.length >= 1 + 6 * n
                        ? ((long) ev[time + 1] << 32) | (ev[time] & 0xffffffffL)
                        : SystemClock.uptimeMillis();
                if (phase == EV_WHEEL) {
                    if (ev.length < 1 + 8 * n) {
                        android.util.Log.w("Megler", "input packet missing wheel axes");
                        continue;
                    }
                    int axes = 1 + 6 * n + 2 * k;
                    if (!sPausedByHost) dispatchMouseGeneric(MotionEvent.meglerScroll(eventTime, x, y,
                            Float.intBitsToFloat(ev[axes]), Float.intBitsToFloat(ev[axes + 1]), id == -1 ? sKeyboardMeta : id));
                    continue;
                }
                if (phase == EV_HOVER_MOVE || phase == EV_HOVER_EXIT) {
                    if (!sPausedByHost) {
                        int meta = id == -1 ? sKeyboardMeta : id;
                        sMouseX = x;
                        sMouseY = y;
                        if (phase == EV_HOVER_MOVE) {
                            if (!sHovering) dispatchMouseGeneric(MotionEvent.meglerHover(eventTime,
                                    MotionEvent.ACTION_HOVER_ENTER, x, y, meta));
                            sHovering = true;
                            dispatchMouseGeneric(MotionEvent.meglerHover(eventTime, MotionEvent.ACTION_HOVER_MOVE, x, y, meta));
                        } else {
                            if (sHovering) dispatchMouseGeneric(MotionEvent.meglerHover(eventTime,
                                    MotionEvent.ACTION_HOVER_EXIT, x, y, meta));
                            sHovering = false;
                        }
                    }
                    continue;
                }
                if (phase == EV_MOUSE_BUTTONS) {
                    if (!sPausedByHost) mouseButtons(id, x, y, eventTime);
                    continue;
                }
                touch(phase, id, x, y, eventTime);
            } catch (RuntimeException e) {
                android.util.Log.e("Megler", "input threw", e);
                throw e;
            }
        }
    }
    private static void dispatchMouseGeneric(MotionEvent event) {
        event.setButtonState(sMouseButtons);
        ViewRoot.dispatchGeneric(event);
    }

    private static void dispatchMouseForwardKey(boolean down, long eventTime) {
        KeyEvent event = KeyEvent.obtain(eventTime, eventTime,
                down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, KeyEvent.KEYCODE_FORWARD, 0, sKeyboardMeta,
                android.view.KeyCharacterMap.VIRTUAL_KEYBOARD, 0, KeyEvent.FLAG_FROM_SYSTEM,
                android.view.InputDevice.SOURCE_MOUSE, 0, null);
        if (!InputMethods.key(event)) ViewRootDispatch.key(event);
    }
    private static void mouseButtons(int buttons, float x, float y, long eventTime) {
        if ((buttons & ~31) != 0) return;
        int was = sMouseButtons;
        boolean down = (buttons & MotionEvent.BUTTON_PRIMARY) != 0;
        boolean wasDown = (was & MotionEvent.BUTTON_PRIMARY) != 0;
        int state = was;
        sMouseX = x;
        sMouseY = y;
        if (was == 0 && buttons != 0) sMouseDownTime = eventTime;
        for (int button = MotionEvent.BUTTON_PRIMARY; button <= MotionEvent.BUTTON_FORWARD; button <<= 1) {
            if ((was & button) == 0 || (buttons & button) != 0) continue;
            state &= ~button;
            ViewRoot.dispatchGeneric(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_BUTTON_RELEASE, x, y, state, button, sKeyboardMeta));
        }
        if (down && !wasDown) {
            ViewRoot.dispatchTouch(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_DOWN, x, y, buttons, 0, sKeyboardMeta));
        } else if (!down && wasDown) {
            ViewRoot.dispatchTouch(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_UP, x, y, buttons, 0, sKeyboardMeta));
        } else if (down) {
            ViewRoot.dispatchTouch(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_MOVE, x, y, buttons, 0, sKeyboardMeta));
        }
        for (int button = MotionEvent.BUTTON_PRIMARY; button <= MotionEvent.BUTTON_FORWARD; button <<= 1) {
            if ((buttons & button) == 0 || (was & button) != 0) continue;
            state |= button;
            ViewRoot.dispatchGeneric(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_BUTTON_PRESS, x, y, state, button, sKeyboardMeta));
        }
        sMouseButtons = buttons;
        int pressed = buttons & ~was;
        int released = was & ~buttons;
        if ((released & MotionEvent.BUTTON_BACK) != 0) back(0);
        if ((pressed & MotionEvent.BUTTON_FORWARD) != 0) dispatchMouseForwardKey(true, eventTime);
        if ((released & MotionEvent.BUTTON_FORWARD) != 0) dispatchMouseForwardKey(false, eventTime);
        if (buttons == 0) sMouseDownTime = 0;
    }
    private static void cancelMouseButtons() {
        if (sMouseButtons == 0) return;
        long eventTime = SystemClock.uptimeMillis();
        int was = sMouseButtons;
        if ((was & MotionEvent.BUTTON_PRIMARY) != 0)
            ViewRoot.dispatchTouch(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_CANCEL, sMouseX, sMouseY, 0, 0, sKeyboardMeta));
        int state = was;
        for (int button = MotionEvent.BUTTON_PRIMARY; button <= MotionEvent.BUTTON_FORWARD; button <<= 1) {
            if ((was & button) == 0) continue;
            state &= ~button;
            ViewRoot.dispatchGeneric(MotionEvent.meglerMouseButtons(sMouseDownTime, eventTime,
                    MotionEvent.ACTION_BUTTON_RELEASE, sMouseX, sMouseY, state, button, sKeyboardMeta));
        }
        if ((was & MotionEvent.BUTTON_FORWARD) != 0) dispatchMouseForwardKey(false, eventTime);
        sMouseButtons = 0;
        sMouseDownTime = 0;
    }
    /** The screen's notch / home indicator areas and the keyboard, from the host. */
    private static void applyInsets() {
        int[] in = Native.insets();
        if (in == null || in.length < 4) return;
        ViewRoot.setInsets(in[0], in[1], in[2], in[3]);
        if (in.length > 4) ViewRoot.setImeHeight(in[4]);
    }
    /*
     * The shell's Back, numbered (megler_back; 0 for megler_key's), through the top window and its activity, and then what
     * the app did with it, which the shell waits for: went to the back (moveTaskToBack below, during it), ended its last
     * activity, changed what it shows (a frame asked for meanwhile: a page or a dialog went), or none of these yet -- a React
     * Native or Flutter app's Back goes on to JavaScript or Dart, which may send it to the back a little later.
     */
    private static boolean sBackLeaves, sDispatchingBack;
    private static boolean finishingFromBack() {
        return Looper.myLooper() == Looper.getMainLooper() && sDispatchingBack;
    }
    private static void back(int seq) {
        sBackAt = SystemClock.uptimeMillis();
        int frames = ViewRoot.frameRequests();
        sBackLeaves = false;
        sDispatchingBack = true;
        try {
            ViewRoot r = ViewRoot.top();
            Activity a = top();
            if (r != null && a != null && r.getView() == a.getWindow().peekDecorView()) { a.meglerBack(); return; }
            long t = SystemClock.uptimeMillis();
            boolean h = ViewRoot.dispatchKey(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, 0));
            h |= ViewRoot.dispatchKey(new KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK, 0));
            if (!h && a != null) a.meglerBack();
        } finally {
            sDispatchingBack = false;
            Native.backDone(seq, sBackLeaves ? 2 : sStack.isEmpty() ? 3 : ViewRoot.frameRequests() != frames ? 0 : 1);
            sBackLeaves = false;
        }
    }
    /*
     * The app's task to the back (Activity.moveTaskToBack, and Android 12's Back on a task's root activity): nothing finishes,
     * as after Home on Android. Only the system can take the window away, as its answer to the phone's Back key: a Back being
     * answered says so (back above), and one asked for at another time makes the shell's next Back the system's
     * (Native.toBack). The activities are stopped when the window is hidden (hostPause) and started again when it comes back.
     * This ended the app before: Discord and TikTok Lite went with the user's Back on their first screen, and opening them
     * again was a cold start (package 669).
     */
    public static boolean moveTaskToBack(Activity a, boolean nonRoot) {
        if (!nonRoot && !isRoot(a)) return false;
        toBack();
        return true;
    }
    /* The app to the back: said to the Back being answered (back), or making the shell's next Back the system's. */
    private static void toBack() {
        sBackLeaves = true;
        Native.toBack();
    }
    /*
     * An intent for the phone's home screen: ACTION_MAIN with CATEGORY_HOME, as an app sends itself home -- Facebook's Back on
     * Facebook Lite's sign-in screen and on Messenger's first-run screen (NeueNuxActivity) does, through its launcher of
     * activities of another signature than its own (DifferentKeyIntentScope). The phone's home here is Windows' Start, whose
     * coming in front is the app going to the back. There was none: the intent found the app's own launcher activity (a
     * filter's categories were not looked at), Facebook removed that one as its own, found nothing else ("No matching
     * different-signature components"), and went on as without a home: Facebook Lite ended its process (status 0) at its
     * sign-in screen's Back, and Messenger finished its first-run screen, whose main activity below finished as well, and the
     * app ended (0.1.0.673, the user's logs of 2026-11-08).
     */
    static boolean isHome(Intent i) {
        return Intent.ACTION_MAIN.equals(i.getAction()) && i.hasCategory(Intent.CATEGORY_HOME);
    }
    /** The activity that opened Windows' location settings for a result, and its request code (-1: none waits). */
    private static Activity sWindowsCaller;
    private static int sWindowsRequest = -1;
    /**
     * A page of Windows' own opened for an activity that asked for a result (Windows' location settings, its camera app:
     * megler.Pickers): it hears RESULT_CANCELED once the app is in front again, as from Android's Back on such a screen.
     */
    static void awaitWindowsPage(Activity caller, int request) {
        if (request < 0 || caller == null) return;
        sWindowsCaller = caller;
        sWindowsRequest = request;
        sHandler.postDelayed(() -> windowsSettingsBack(true), 5000);
    }
    /** Whether the shell's window is hidden now (hostPause): what comes for the app waits for it to be in front again (megler.Pickers). */
    static boolean pausedByHost() { return sPausedByHost; }
    /**
     * The answer of Windows' location settings to an activity that opened them for a result: RESULT_CANCELED, as Android's
     * Settings answers its Back, when the app is in front again (hostPause) -- or after five seconds when the page never hid
     * the app (fromTimer), so that the caller is not left waiting.
     */
    private static void windowsSettingsBack(boolean fromTimer) {
        final Activity caller = sWindowsCaller;
        if (caller == null || (fromTimer && sPausedByHost)) return;
        final int request = sWindowsRequest;
        sWindowsCaller = null;
        sWindowsRequest = -1;
        caller.meglerActivityResult(request, Activity.RESULT_CANCELED, null);
    }
    /** The activities the host's hidden window stopped (hostPause), in the stack's order: started again as it comes back. */
    private static final ArrayList<Activity> sStoppedByHost = new ArrayList<>();
    private static void trimHiddenUi() {
        ArrayList<android.content.ComponentCallbacks2> targets = new ArrayList<>(sStack);
        targets.addAll(Services.running());
        if (sApp != null) targets.add(sApp);
        android.util.Log.i("Megler", "ACL lifecycle: hidden UI trim for " + targets.size() + " component(s)");
        for (android.content.ComponentCallbacks2 target : targets) {
            try {
                target.onTrimMemory(android.content.ComponentCallbacks2.TRIM_MEMORY_UI_HIDDEN);
            } catch (RuntimeException e) {
                android.util.Log.w("Megler", "onTrimMemory failed: " + target.getClass().getName(), e);
            }
        }
    }
    /*
     * As Android's ActivityThread is told once no window of the process's is seen (ActivityManager's TRIM_MEMORY_UI_HIDDEN,
     * after the activities stopped): the activities, the services that run and the Application -- and through it the
     * callbacks registered with it -- are asked to let go of what only their UI needed. Glide clears its memory cache of
     * images there. It was never told, and a minimized app, which the shell keeps running (Settings, In the Background),
     * kept every cache it had. An exception of an app's there is logged, not the end of the app it would be on Android.
     */
    private static void trimMemory(int level, String why) {
        ArrayList<ComponentCallbacks2> to = memoryCallbacks();
        android.util.Log.i("Megler", why + ": onTrimMemory(" + level + ") to " + to.size() + " component(s)");
        for (ComponentCallbacks2 c : to) {
            try {
                c.onTrimMemory(level);
            } catch (RuntimeException e) {
                android.util.Log.w("Megler", "onTrimMemory of " + c.getClass().getName(), e);
            }
        }
    }
    /** The activities, the services that run and the Applications (the app's, and those of its other processes, megler.Processes). */
    private static ArrayList<ComponentCallbacks2> memoryCallbacks() {
        ArrayList<ComponentCallbacks2> to = new ArrayList<>(sStack);
        to.addAll(Services.running());
        if (sApp != null) to.add(sApp);
        to.addAll(Processes.applications());
        return to;
    }
    /*
     * Memory running short, as the core measures it (drivers/mg_java.c, memory_look: the addresses free in a 32-bit process,
     * the use against the phone's limit for the app): told as Android's ActivityManager tells a process whose memory runs low
     * -- onTrimMemory(TRIM_MEMORY_RUNNING_MODERATE, _LOW, _CRITICAL) as the level rises (0: no new level) -- and, at the
     * critical level, onLowMemory, after which ActivityThread (handleLowMemory) collects the heap. Chromium's WebView answers
     * them with its memory pressure: V8 collects and gives its pages back, Blink's and Skia's caches go. An exception of an
     * app's there is logged, not the end of the app it would be on Android.
     */
    private static void memoryShort(int level, boolean low) {
        if (level > 0) trimMemory(level, "memory runs short");
        if (!low) return;
        ArrayList<ComponentCallbacks2> to = memoryCallbacks();
        android.util.Log.i("Megler", "memory runs short: onLowMemory to " + to.size() + " component(s), then a collection");
        for (ComponentCallbacks2 c : to) {
            try {
                c.onLowMemory();
            } catch (RuntimeException e) {
                android.util.Log.w("Megler", "onLowMemory of " + c.getClass().getName(), e);
            }
        }
        Runtime.getRuntime().gc();
    }
    private static void hostPause(boolean pause) {
        if (pause == sPausedByHost) return;
        sPausedByHost = pause;
        // Nothing laid out or drawn while the host's window is hidden, as Android draws no stopped app's windows.
        ViewRoot.hostHidden(pause);
        // a result another app's activity left for this one comes first, as onActivityResult comes before onResume
        if (!pause) AppResults.resumed();
        if (!pause) windowsSettingsBack(false);
        // (and a request to turn the Bluetooth radio on that showed the phone's settings: the radio as it is now)
        if (!pause) Bluetooth.resumed();
        // and what the shell said of the permission groups is asked again: the user may have changed Windows' settings meanwhile
        if (!pause) Permissions.forget();
        // and the apps' look (the night mode, the font size) as another app or the phone's theme may have changed it: the activities come back to it
        if (!pause) Look.check();
        // and the phone's own settings another process changed meanwhile (auto-rotate)
        if (!pause) PhoneSettings.check();
        Activity a = top();
        if (pause) {
            if (a != null && a.isResumedMegler()) a.meglerPause();
            /*
             * The host pauses the app only when its window is hidden whole (minimized, the screen off, the app suspended), and
             * the activities still started stop then, as Android stops those no one sees; Compose's recomposer stops its frame
             * clock at ON_STOP. Minimized and playing, Spotify drew 15 to 25 frames a second for no one, its main thread 80 to
             * 97% busy (package 657).
             */
            for (int i = sStack.size() - 1; i >= 0; i--) {
                Activity s = sStack.get(i);
                if (!s.meglerStarted() || s.isFinishing()) continue;
                s.meglerStop(true);
                sStoppedByHost.add(0, s);
            }
            trimMemory(android.content.ComponentCallbacks2.TRIM_MEMORY_UI_HIDDEN, "the window is hidden");
            return;
        }
        // Those it stopped start again, the lowest first, unless they went meanwhile or another covered them (a stop of the
        // stack's own, which hides their windows); then the top one resumes.
        ArrayList<Activity> stopped = new ArrayList<>(sStoppedByHost);
        sStoppedByHost.clear();
        // (Each meets the screen as it is now first, which may have been turned or resized while the window was hidden: made
        // again, it is where it is to be already.)
        // (The one in front that the phone's picker or camera has answered is made again only as far as started: its answer
        // comes before it resumes, below.)
        for (Activity s : stopped) {
            if (!sStack.contains(s) || s.isFinishing() || s.meglerStarted() || s.meglerWindowsHidden()) continue;
            if (ensureConfiguration(s, s != a ? TO_PAUSED : Pickers.waitsFor(s) ? TO_STARTED : TO_RESUMED) != s) continue;
            s.meglerRestart();
            s.meglerStart();
        }
        // What the phone's picker or camera answered while the app was hidden by it: to the activity that asked -- started
        // again, or made again in its place where the screen turned meanwhile -- before it resumes, as Android delivers a
        // result (onRestart, onStart, onActivityResult, onResume; to the new activity after a relaunch).
        Pickers.resumed();
        a = top();
        if (a == null || a.isFinishing()) return;
        if (!a.isResumedMegler()) {
            Activity made = ensureConfiguration(a, TO_RESUMED);
            if (made != a) return;
        }
        if (!a.meglerStarted()) { a.meglerRestart(); a.meglerStart(); }
        if (!a.isResumedMegler()) a.meglerResume();
    }
    /** The fingers on the screen now, in screen pixels (x, y pairs into `out`): how many (Show taps, megler.ViewRoot). */
    static int touchesNow(float[] out) {
        int n = Math.min(down, out.length / 2);
        for (int i = 0; i < n; i++) { out[2 * i] = xs[i]; out[2 * i + 1] = ys[i]; }
        return n;
    }
    private static void touch(int phase, int id, float x, float y, long now) {
        if (PhoneSettings.showTouches()) ViewRoot.touchesChanged();
        if (PhoneSettings.pointerLocation()) ViewRoot.pointerTrace(phase, id, x, y, now);
        int idx = -1;
        for (int i = 0; i < down; i++) if (ids[i] == id) idx = i;
        int action;
        if (phase == 0) {
            if (idx >= 0 || down >= 16) return;
            idx = down++; ids[idx] = id; xs[idx] = x; ys[idx] = y;
            if (down == 1) downTime = now;
            action = down == 1 ? MotionEvent.ACTION_DOWN : MotionEvent.ACTION_POINTER_DOWN | (idx << 8);
        } else if (phase == 1) {
            if (idx < 0) return;
            xs[idx] = x; ys[idx] = y;
            if (SharedMicrogWorker.isActive()) {
                MotionEvent move = MotionEvent.meglerObtain(downTime, now, MotionEvent.ACTION_MOVE, down,
                    java.util.Arrays.copyOf(ids, down), java.util.Arrays.copyOf(xs, down), java.util.Arrays.copyOf(ys, down));
                ViewRoot.dispatchTouch(move);
                return;
            }
            moveBatched(now);
            return;
        } else {
            if (idx < 0) return;
            xs[idx] = x; ys[idx] = y;
            action = phase == 3 ? MotionEvent.ACTION_CANCEL : down == 1 ? MotionEvent.ACTION_UP : MotionEvent.ACTION_POINTER_UP | (idx << 8);
        }
        movesDispatched();
        MotionEvent e = MotionEvent.meglerObtain(downTime, now, action, down, java.util.Arrays.copyOf(ids, down), java.util.Arrays.copyOf(xs, down), java.util.Arrays.copyOf(ys, down));
        ViewRoot.dispatchTouch(e);
        if (phase >= 2) {
            for (int i = idx; i + 1 < down; i++) { ids[i] = ids[i + 1]; xs[i] = xs[i + 1]; ys[i] = ys[i + 1]; }
            down--;
            if (phase == 3) down = 0;
        }
    }
    /*
     * Moves batched as Android batches them (its InputEventReceiver's consumeBatchedInputEvents): a move is kept rather than
     * dispatched, the moves after it are added to it as its history (MotionEvent.meglerAddSample), and the one event goes out
     * at the next frame, first in it (Choreographer.CALLBACK_INPUT); anything else -- a finger down or up, a key, the host's
     * pause -- has the moves before it go out first. Each move went out on its own: pollInput hands over all that came while
     * the main thread was busy, and Spotify on a Lumia 650, whose scroll listeners took 50 to 200 ms a move, worked through a
     * backlog of hundreds of them -- one stretch of 25.6 s without a frame was input alone, and its list answered a finger
     * seconds late (package 666).
     */
    private static MotionEvent sMoves;
    private static boolean sMovesAsked;
    private static final Runnable sMovesAtFrame = () -> { sMovesAsked = false; movesDispatched(); };

    private static void moveBatched(long now) {
        if (sMoves != null && !sMoves.isFromSource(android.view.InputDevice.SOURCE_MOUSE) && sMoves.meglerSamePointers(ids, down)) {
            sMoves.meglerAddSample(now, xs, ys);
        } else {
            movesDispatched();
            sMoves = MotionEvent.meglerObtain(downTime, now, MotionEvent.ACTION_MOVE, down, java.util.Arrays.copyOf(ids, down), java.util.Arrays.copyOf(xs, down), java.util.Arrays.copyOf(ys, down));
        }
        if (!sMovesAsked) {
            sMovesAsked = true;
            android.view.Choreographer.getMainThreadInstance().postCallback(android.view.Choreographer.CALLBACK_INPUT, sMovesAtFrame, null);
        }
    }

    /** The moves kept so far (moveBatched) out now: at the frame, and before anything that came after them. */
    private static void movesDispatched() {
        MotionEvent m = sMoves;
        if (m == null) return;
        sMoves = null;
        ViewRoot.dispatchTouch(m);
    }

    static final class ViewRootDispatch {
        /** A key to the window keys go to, or to the top activity where no window took it: whether it was handled. */
        static boolean key(KeyEvent e) {
            if (ViewRoot.dispatchKey(e)) return true;
            Activity a = top();
            return a != null && a.dispatchKeyEvent(e);
        }
    }

    /*
     * A key of one of the shell's devices (megler_device_key: EV_KEY with the device plus one above bit 8 of xbits, down in bit
     * 0), as Android's InputReader and InputDispatcher make one: a down while the key is down is its repeat (getRepeatCount,
     * FLAG_LONG_PRESS at the first, the first down's time its down time), FLAG_FROM_SYSTEM, the device's source (a game
     * controller's buttons SOURCE_GAMEPAD and a keyboard's). A game controller's key left unhandled falls back as Generic.kcm
     * says (upstream Megler 071aca6b).
     */
    private static final java.util.HashMap<Integer, long[]> sKeysDown = new java.util.HashMap<>();
    private static final java.util.HashMap<Integer, Integer> sFallbacks = new java.util.HashMap<>();
    private static boolean sGamepadKeyNoted;
    /* A Qt key with a native scan code came from a hardware keyboard: the listed one (megler_input_device's
       MEGLER_DEVICE_ID_KEYBOARD) where the host said there is one, as Android names a key's device; else the virtual keyboard. */
    private static int hardwareKeyDevice(int scanCode) {
        return scanCode != 0 && android.view.InputDevice.meglerHas(2) ? 2 : android.view.KeyCharacterMap.VIRTUAL_KEYBOARD;
    }
    private static void deviceKey(int code, int xbits, int meta) {
        boolean down = (xbits & 1) != 0;
        int device = (xbits >>> 8) - 1;
        if (device >= 0 && !android.view.InputDevice.meglerHas(device)) device = android.view.KeyCharacterMap.VIRTUAL_KEYBOARD;
        android.view.InputDevice dev = android.view.InputDevice.getDevice(device);
        boolean gamepad = dev != null && dev.supportsSource(android.view.InputDevice.SOURCE_GAMEPAD);
        if (!gamepad) sKeyboardMeta = meta;
        int source = gamepad ? android.view.InputDevice.SOURCE_GAMEPAD | android.view.InputDevice.SOURCE_KEYBOARD : android.view.InputDevice.SOURCE_KEYBOARD;
        long t = SystemClock.uptimeMillis();
        int held = (device << 16) ^ code;
        long[] was = sKeysDown.get(held);
        int repeat = 0, flags = KeyEvent.FLAG_FROM_SYSTEM;
        long downTime = t;
        if (down) {
            if (was != null) { repeat = (int) ++was[1]; downTime = was[0]; if (repeat == 1) flags |= KeyEvent.FLAG_LONG_PRESS; }
            else sKeysDown.put(held, new long[] { t, 0 });
        } else {
            if (was != null) downTime = was[0];
            sKeysDown.remove(held);
        }
        KeyEvent ke = new KeyEvent(downTime, t, down ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP, code, repeat, meta, device, 0, flags, source);
        if (gamepad && !sGamepadKeyNoted) { sGamepadKeyNoted = true; android.util.Log.i("Megler", "ACL input: delivered a game controller key"); }
        if (android.media.session.MediaSession.meglerMediaKey(ke)) return;
        if (InputMethods.key(ke)) return;
        boolean handled = ViewRootDispatch.key(ke);
        if (gamepad) gamepadFallback(ke, handled);
    }
    /* A game controller's button the app did not take: its fallback key instead, with FLAG_FALLBACK, down and up; Back as the
       phone's Back. Its up goes as the fallback's up, whatever the app does with it. */
    private static void gamepadFallback(KeyEvent e, boolean handled) {
        int held = (e.getDeviceId() << 16) ^ e.getKeyCode();
        if (e.getAction() == KeyEvent.ACTION_DOWN) {
            if (handled || e.getRepeatCount() != 0 && !sFallbacks.containsKey(held)) return;
            int to;
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_BUTTON_C: case KeyEvent.KEYCODE_BUTTON_X: case KeyEvent.KEYCODE_BUTTON_Z:
                case KeyEvent.KEYCODE_BUTTON_START: to = KeyEvent.KEYCODE_DPAD_CENTER; break;
                case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_BUTTON_Y: to = KeyEvent.KEYCODE_BACK; break;
                case KeyEvent.KEYCODE_BUTTON_SELECT: case KeyEvent.KEYCODE_BUTTON_MODE: to = KeyEvent.KEYCODE_MENU; break;
                default: return;
            }
            sFallbacks.put(held, to);
            if (to != KeyEvent.KEYCODE_BACK) ViewRootDispatch.key(fallbackOf(e, to));
            return;
        }
        Integer to = sFallbacks.remove(held);
        if (to == null) return;
        if (to == KeyEvent.KEYCODE_BACK) back(0);
        else ViewRootDispatch.key(fallbackOf(e, to));
    }
    private static KeyEvent fallbackOf(KeyEvent e, int code) {
        return new KeyEvent(e.getDownTime(), e.getEventTime(), e.getAction(), code, e.getRepeatCount(), e.getMetaState(), e.getDeviceId(), 0,
                            e.getFlags() | KeyEvent.FLAG_FALLBACK, e.getSource());
    }

    /*
     * A game controller's sticks, triggers and hat (EV_JOY), as they are now (Native.gamepadAxes, MEGLER_AXIS_* order):
     * ACTION_MOVE of SOURCE_JOYSTICK to the focused window, each trigger as AXIS_LTRIGGER and AXIS_BRAKE, AXIS_RTRIGGER and
     * AXIS_GAS. One the app leaves unhandled moves as the D-pad's keys, the hat first, then the left stick past half way, as
     * ViewRootImpl's SyntheticJoystickHandler makes them.
     */
    private static final int[] JOY_AXES = { MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ, MotionEvent.AXIS_LTRIGGER,
        MotionEvent.AXIS_RTRIGGER, MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y, MotionEvent.AXIS_BRAKE, MotionEvent.AXIS_GAS };
    private static final java.util.HashMap<Integer, int[]> sJoyDirections = new java.util.HashMap<>();
    private static void joystick(int device) {
        float[] a = Native.gamepadAxes(device);
        if (a == null || a.length < 8 || !android.view.InputDevice.meglerHas(device)) return;
        float[] v = { a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[4], a[5] };
        boolean handled = !sPausedByHost && ViewRoot.dispatchGeneric(MotionEvent.meglerJoystick(device, JOY_AXES, v, v.length));
        int[] dir = sJoyDirections.get(device);
        if (dir == null) sJoyDirections.put(device, dir = new int[2]);
        int dx = handled ? 0 : direction(a[6]), dy = handled ? 0 : direction(a[7]);
        if (!handled && dx == 0) dx = direction(a[0]);
        if (!handled && dy == 0) dy = direction(a[1]);
        dir[0] = synthDpad(device, dir[0], dx, KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.KEYCODE_DPAD_RIGHT);
        dir[1] = synthDpad(device, dir[1], dy, KeyEvent.KEYCODE_DPAD_UP, KeyEvent.KEYCODE_DPAD_DOWN);
    }
    private static int direction(float v) { return v >= 0.5f ? 1 : v <= -0.5f ? -1 : 0; }
    private static int synthDpad(int device, int was, int now, int negative, int positive) {
        if (was == now) return now;
        long t = SystemClock.uptimeMillis();
        int source = android.view.InputDevice.SOURCE_DPAD;
        if (was != 0) ViewRootDispatch.key(new KeyEvent(t, t, KeyEvent.ACTION_UP, was < 0 ? negative : positive, 0, 0, device, 0, KeyEvent.FLAG_FALLBACK, source));
        if (now != 0) ViewRootDispatch.key(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, now < 0 ? negative : positive, 0, 0, device, 0, KeyEvent.FLAG_FALLBACK, source));
        return now;
    }
}
