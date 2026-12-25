// Overlay of core/framework/src/megler/ContextImpl.java (tools/build-framework.sh).
// It differs in setTheme: the new style goes onto the theme already made, as on Android, not into a new theme.
// And in a manager of the platform's own that Megler has no implementation of (NetworkPolicyManager), made for an app of the
// platform's own (Android's Settings, which has Android 9's framework after Megler's) with its constructor's service
// interface on the binder the service manager gives (platformInterface): a null there was a NullPointerException at the
// manager's first call, the binder's answer is a zero.
// And in the class loader, kept in a field of Android's name (mClassLoader) that an app may set by reflection.
// And in the context of a split (createContextForSplit), and an activity's of a split (forActivity), for an app that loads its
// splits in isolation (android:isolatedSplits, megler.Splits): a context with the split's class loader, as ContextImpl's
// createContextForSplit and createActivityContext give, where the original answered the context itself for every app.
// And in bindIsolatedService and bindServiceAsUser, which bind the app's services (megler.Services) where the original's
// answered false.
// Everything else is the original's.
package megler;

import android.content.*;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.os.Looper;
import java.io.File;
import java.util.HashMap;

/** The app's base context: one for the process, as ContextImpl is on Android (activities and the application wrap it). */
public final class ContextImpl extends Context {
    private static ContextImpl sApp;
    private static Context sApplication;
    private static final HashMap<String, Object> sServices = new HashMap<>();
    private static final HashMap<String, SharedPreferences> sPrefs = new HashMap<>();
    private static AssetManager sAssets;
    private static Resources sResources;
    private final Resources mResources;
    private final boolean mDeviceProtected;
    private ClassLoader mClassLoader;
    private Resources.Theme mTheme;
    private int mThemeId;
    /** Its layout inflater (getSystemService), made at the first ask; on this context itself for one made by
     *  createConfigurationContext (its resources are its own), else on the app's, as before. */
    private android.view.LayoutInflater mInflater;
    private boolean mInflaterOnSelf;

    /*
     * Android's ContextImpl fields that code reads by reflection: the package's LoadedApk (mPackageInfo,
     * ActivityThread.mBoundApplication.info once the process is bound: packageBound), the process's ActivityThread
     * (mMainThread) and the context it is the base of (mOuterContext, setOuterContext). Alipay's quinox
     * (LauncherApplicationWrapper.cachePackageInfoAndResources) reads mPackageInfo from the base context in its
     * attachBaseContext, and Alipay 12.12 ended there at its start ("No field mPackageInfo in class Lmegler/ContextImpl;",
     * 0.1.0.885). A context made after the binding has the package's, as every ContextImpl of the package has on Android.
     */
    android.app.LoadedApk mPackageInfo;
    final android.app.ActivityThread mMainThread = android.app.ActivityThread.currentActivityThread();
    private Context mOuterContext;

    private ContextImpl(Resources r) { this(r, false); }
    private ContextImpl(Resources r, boolean deviceProtected) {
        mResources = r;
        mDeviceProtected = deviceProtected;
        mPackageInfo = sApp != null ? sApp.mPackageInfo : null;
        mOuterContext = this;
    }
    /** The process is bound to the package (megler.AppRunner, after ActivityThread.meglerBind): the app's base context has its LoadedApk. */
    static void packageBound(android.app.LoadedApk info) { app().mPackageInfo = info; }
    /** The package's LoadedApk of the ContextImpl a context wraps (its base, its base's base...), null where none has one. */
    public static android.app.LoadedApk packageInfoOf(Context c) {
        for (int i = 0; c != null && i < 16; i++) {
            if (c instanceof ContextImpl) return ((ContextImpl) c).mPackageInfo;
            if (!(c instanceof ContextWrapper)) return null;
            c = ((ContextWrapper) c).getBaseContext();
        }
        return null;
    }
    /* Android's: the context this one is the base of (an activity, the application), which code sets and reads by reflection. */
    final void setOuterContext(Context c) { mOuterContext = c; }
    final Context getOuterContext() { return mOuterContext; }
    public static synchronized ContextImpl app() {
        if (sApp == null) {
            if (sAssets == null) sAssets = new AssetManager();
            if (sResources == null) sResources = new Resources(sAssets);
            sApp = new ContextImpl(sResources);
        }
        return sApp;
    }
    /** A base context of its own (an activity's: its own theme), sharing the app's resources. */
    public static ContextImpl forActivity() { app(); return new ContextImpl(sResources); }
    /** The same for an activity of the manifest: of an isolated split, with the split's class loader (createActivityContext). */
    public static ContextImpl forActivity(Manifest.Component info) {
        ContextImpl c = forActivity();
        if (Splits.of(info) != null && Splits.isolated()) c.mClassLoader = Splits.loaderOf(info);
        return c;
    }
    public static void setApplication(Context a) { sApplication = a; }
    /** The theme an activity or the app gets when the manifest names none: what the target SDK selects on Android. */
    public static int defaultTheme() {
        Manifest.read();
        if (Manifest.appTheme != 0) return Manifest.appTheme;
        int t = Manifest.targetSdk;
        if (t < 11) return IR.style.Theme;
        if (t < 14) return IR.style.Theme_Holo;
        if (t < 24) return IR.style.Theme_DeviceDefault;
        return IR.style.Theme_DeviceDefault_Light_DarkActionBar;
    }

    @Override public AssetManager getAssets() { return mResources.getAssets(); }
    @Override public Resources getResources() { return mResources; }
    @Override public PackageManager getPackageManager() { return PackageManager.self(); }
    @Override public ContentResolver getContentResolver() { return ContentResolver.self(); }
    @Override public Looper getMainLooper() { return Looper.getMainLooper(); }
    @Override public Context getApplicationContext() { return sApplication != null ? sApplication : this; }
    /* As Android's ContextImpl.setTheme (initializeTheme): a theme already made takes the new style on top -- the same
       object, which whoever asked for it before still holds. A new one made in its stead left them the old theme:
       YouTube in its dark theme drew its titles and buttons in the light theme's text colour on its dark pages. */
    @Override public void setTheme(int resid) {
        if (mThemeId == resid) return;
        mThemeId = resid;
        if (mTheme != null && resid != 0) mTheme.applyStyle(resid, true);
    }
    @Override public Resources.Theme getTheme() {
        if (mTheme == null) {
            if (mThemeId == 0) mThemeId = defaultTheme();
            mTheme = mResources.newTheme();
            mTheme.applyStyle(mThemeId, true);
        }
        return mTheme;
    }
    @Override public ClassLoader getClassLoader() { return mClassLoader != null ? mClassLoader : AppRunner.classLoader(); }
    @Override public String getPackageName() { return Native.packageName(); }
    @Override public ApplicationInfo getApplicationInfo() { return ApplicationInfo.self(); }
    @Override public String getPackageResourcePath() { return getApplicationInfo().sourceDir; }
    @Override public String getPackageCodePath() { return getApplicationInfo().sourceDir; }
    private File dir(String sub) { File f = new File(getDataDir(), sub); f.mkdirs(); return f; }
    @Override public File getFilesDir() { return dir("files"); }
    @Override public File getCacheDir() { return dir("cache"); }
    @Override public File getDataDir() {
        File f = mDeviceProtected ? new File(Native.dataDir(), "device_protected") : new File(Native.dataDir());
        if (mDeviceProtected) f.mkdirs();
        return f;
    }
    @Override public boolean isDeviceProtectedStorage() { return mDeviceProtected; }
    @Override public boolean isCredentialProtectedStorage() { return !mDeviceProtected; }
    @Override public Context createDeviceProtectedStorageContext() {
        return mDeviceProtected ? this : copy(true, mClassLoader);
    }
    @Override public Context createCredentialProtectedStorageContext() {
        return mDeviceProtected ? copy(false, mClassLoader) : this;
    }
    private ContextImpl copy(boolean deviceProtected, ClassLoader loader) {
        ContextImpl c = new ContextImpl(mResources, deviceProtected);
        c.mClassLoader = loader;
        return c;
    }
    @Override public Context createContextForSplit(String split) throws PackageManager.NameNotFoundException {
        return Splits.isolated() ? copy(mDeviceProtected, Splits.classLoader(split)) : this;
    }
    @Override public File getDir(String name, int mode) { return dir("app_" + name); }
    @Override public File getExternalFilesDir(String type) {
        File f = new File(Native.externalDir(), "Android/data/" + getPackageName() + "/files" + (type == null ? "" : "/" + type));
        f.mkdirs();
        return f;
    }
    @Override public SharedPreferences getSharedPreferences(String name, int mode) {
        if (name == null) name = "null";
        return getSharedPreferences(getSharedPreferencesPath(name), mode);
    }
    /* The preferences of a file, as Android's ContextImpl gives them: one object a file, whichever way it is asked for (by name
       or by file). Some 7 apps' logs of 2026-11-23 (YouTube ReVanced, Aurora Store, Yandex Maps) asked by file and had null. */
    @Override public SharedPreferences getSharedPreferences(File file, int mode) {
        synchronized (sPrefs) {
            String key = file.getAbsolutePath();
            SharedPreferences p = sPrefs.get(key);
            if (p == null) {
                File parent = file.getParentFile();
                if (parent != null) parent.mkdirs();
                p = new android.content.MeglerSharedPreferences(file);
                sPrefs.put(key, p);
            }
            return p;
        }
    }
    @Override public File getSharedPreferencesPath(String name) { return new File(dir("shared_prefs"), name + ".xml"); }
    /* The app's attribution source, as Android's ContextImpl has one (never null): the app's uid and process, its package and
       this context's attribution tag. Chrome, Play Store and Google's libraries in 47 other apps' logs asked for it as they
       started and had null (2026-11-23). */
    @Override public AttributionSource getAttributionSource() { return attributionOf(this); }
    /** The attribution source of a context of the app's process: Megler's package contexts (MicroG's, Gsf's) are another
     *  package's, with their own package and tag, as Android's ContextImpl for another package has its own. */
    static AttributionSource attributionOf(Context c) {
        return new AttributionSource.Builder(android.os.Process.myUid()).setPid(android.os.Process.myPid())
                .setPackageName(c.getOpPackageName()).setAttributionTag(c.getAttributionTag()).build();
    }
    @Override public void startActivity(Intent i) { AppRunner.startActivity(this, i, -1, null); }
    @Override public void sendBroadcast(Intent i) { Broadcasts.send(this, i); }
    @Override public Intent registerReceiver(BroadcastReceiver r, IntentFilter f) { return Broadcasts.register(this, r, f); }
    @Override public void unregisterReceiver(BroadcastReceiver r) { Broadcasts.unregister(r); }
    @Override public ComponentName startService(Intent s) { return Services.start(this, s); }
    @Override public boolean stopService(Intent s) { return Services.stop(s); }
    @Override public boolean bindService(Intent s, ServiceConnection c, int flags) { return Services.bind(this, s, c); }
    @Override public void unbindService(ServiceConnection c) { Services.unbind(c); }
    /* An isolated service in a process of its own for each instance name (megler.Services.bindIsolated): Chrome's renderers. */
    @Override public boolean bindIsolatedService(Intent s, int flags, String instance, java.util.concurrent.Executor e, ServiceConnection c) {
        return Services.bindIsolated(this, s, instance, e, c);
    }
    /*
     * The user's own services are the only ones there are: bound as bindService binds them. Chrome binds its other child
     * processes' services so, finding the method by reflection on the base context, which answered false.
     */
    @Override public boolean bindServiceAsUser(Intent s, ServiceConnection c, int flags, android.os.Handler h, android.os.UserHandle u) { return bindService(s, c, flags); }
    @Override public boolean bindServiceAsUser(Intent s, ServiceConnection c, int flags, android.os.UserHandle u) { return bindService(s, c, flags); }
    /* The app's own, as its manifest and the user have it (megler.Permissions): one process, so whoever asks is the app. */
    @Override public int checkPermission(String p, int pid, int uid) { return Permissions.check(p); }
    @Override public Context createPackageContext(String pkg, int flags) throws PackageManager.NameNotFoundException {
        if (pkg.equals(getPackageName()) || "android".equals(pkg)) return this;
        Context external = MicroG.context(pkg);
        if (external == null) external = Gsf.context(pkg);
        if (external != null) return external;
        throw new PackageManager.NameNotFoundException(pkg);
    }
    @Override public Context createConfigurationContext(Configuration c) {
        /* the override applies over this context's configuration, as on Android */
        Configuration base = new Configuration(getResources().getConfiguration());
        if (c != null) base.updateFrom(c);
        Resources r = new Resources(getAssets(), getResources().getDisplayMetrics(), base);
        ContextImpl made = new ContextImpl(r, mDeviceProtected);
        made.mInflaterOnSelf = true;
        made.mClassLoader = mClassLoader;
        return made;
    }
    private final java.util.ArrayList<ComponentCallbacks> mCallbacks = new java.util.ArrayList<>();
    @Override public void registerComponentCallbacks(ComponentCallbacks c) { synchronized (mCallbacks) { mCallbacks.add(c); } }
    @Override public void unregisterComponentCallbacks(ComponentCallbacks c) { synchronized (mCallbacks) { mCallbacks.remove(c); } }
    public void meglerConfigurationChanged(Configuration configuration) {
        java.util.ArrayList<ComponentCallbacks> callbacks;
        synchronized (mCallbacks) { callbacks = new java.util.ArrayList<>(mCallbacks); }
        for (ComponentCallbacks callback : callbacks) {
            try { callback.onConfigurationChanged(configuration); }
            catch (RuntimeException e) { android.util.Log.w("Megler", "Context configuration callback failed", e); }
        }
    }

    @Override public Object getSystemService(String name) {
        if (name == null) return null;
        /*
         * A layout inflater of this context's own, as Android's ContextImpl caches one for each context: one for the whole
         * process gave a context made by createConfigurationContext the inflater others had set their factory on, and
         * Yandex Maps, setting its factory on such a context's at a configuration change, ended on "A factory has already
         * been set on this LayoutInflater" (Megler 750).
         */
        if (LAYOUT_INFLATER_SERVICE.equals(name)) {
            synchronized (this) {
                if (mInflater == null) mInflater = new PhoneLayoutInflater(mInflaterOnSelf || getApplicationContext() == null ? this : getApplicationContext());
                return mInflater;
            }
        }
        if (WINDOW_SERVICE.equals(name)) return new android.view.WindowManagerImpl(this);
        if (CREDENTIAL_SERVICE.equals(name) && credentialsOfPlayServices()) return null;
        synchronized (sServices) {
            Object s = sServices.get(name);
            if (s != null) return s;
            s = Services.system(name, this);
            if (s == null) s = byReflection(name);
            if (s != null) sServices.put(name, s);
            return s;
        }
    }
    /*
     * Whether Android 14's Credential Manager is kept from the app, for Google Play services to sign its user in: where they
     * are here and the app carries a credential provider of AndroidX's for the Androids before 14 (a service of its manifest
     * with the meta-data androidx.credentials.CREDENTIAL_PROVIDER_KEY: Play services', in every app that offers "Sign in with
     * Google" so). On Android 14 that Credential Manager asks the phone's credential providers, of which Google Play services
     * are one; here it has none to ask and answers "no credential" (android.credentials.CredentialManager), which is right
     * for an app's saved passwords and wrong for its Google button: X's (com.twitter.android, 0.1.0.696, Google Play services
     * 26.41 hosted) did nothing at every tap, "GetCredentialResponse error returned from framework". With no "credential"
     * service AndroidX takes the app's own provider, as on Android 13, and that one asks Google Play services' sign-in API.
     * The flag framework-credentials keeps Android 14's.
     */
    private static int sCredentialsOfPlayServices = -1;
    private static synchronized boolean credentialsOfPlayServices() {
        if (sCredentialsOfPlayServices >= 0) return sCredentialsOfPlayServices == 1;
        String provider = null;
        if (MicroG.installed() && !Native.flag("framework-credentials")) {
            Manifest.read();
            for (Manifest.Component c : Manifest.services) {
                if (c.metaData == null || (provider = c.metaData.getString("androidx.credentials.CREDENTIAL_PROVIDER_KEY")) == null) continue;
                break;
            }
        }
        sCredentialsOfPlayServices = provider != null ? 1 : 0;
        if (provider != null)
            android.util.Log.i("MicroG", "the app has a credential provider of its own for Google Play services (" + provider
                + "): Android 14's Credential Manager, which has no provider to ask here, is not given to it");
        return provider != null;
    }

    private static final HashMap<Class<?>, String> sNames = new HashMap<>();
    static {
        String[][] m = {
            { "android.media.AudioManager", AUDIO_SERVICE }, { "android.os.Vibrator", VIBRATOR_SERVICE }, { "android.view.WindowManager", WINDOW_SERVICE },
            { "android.content.ClipboardManager", CLIPBOARD_SERVICE }, { "android.view.inputmethod.InputMethodManager", INPUT_METHOD_SERVICE },
            { "android.hardware.SensorManager", SENSOR_SERVICE }, { "android.os.PowerManager", POWER_SERVICE }, { "android.app.ActivityManager", ACTIVITY_SERVICE },
            { "android.view.LayoutInflater", LAYOUT_INFLATER_SERVICE }, { "android.net.ConnectivityManager", CONNECTIVITY_SERVICE },
            { "android.app.NotificationManager", NOTIFICATION_SERVICE }, { "android.app.AlarmManager", ALARM_SERVICE },
            { "android.view.accessibility.AccessibilityManager", ACCESSIBILITY_SERVICE }, { "android.app.UiModeManager", UI_MODE_SERVICE },
            { "android.hardware.display.DisplayManager", DISPLAY_SERVICE }, { "android.app.KeyguardManager", KEYGUARD_SERVICE },
            { "android.os.UserManager", USER_SERVICE }, { "android.os.BatteryManager", BATTERY_SERVICE }, { "android.os.VibratorManager", VIBRATOR_MANAGER_SERVICE },
            { "android.telephony.TelephonyManager", TELEPHONY_SERVICE }, { "android.app.job.JobScheduler", JOB_SCHEDULER_SERVICE },
            { "android.view.autofill.AutofillManager", AUTOFILL_MANAGER_SERVICE }, { "android.app.AppOpsManager", APP_OPS_SERVICE },
            { "android.os.storage.StorageManager", STORAGE_SERVICE }, { "android.hardware.input.InputManager", INPUT_SERVICE },
            { "android.view.textclassifier.TextClassificationManager", TEXT_CLASSIFICATION_SERVICE }, { "android.app.LocaleManager", LOCALE_SERVICE },
            { "android.net.wifi.WifiManager", WIFI_SERVICE }, { "android.location.LocationManager", LOCATION_SERVICE },
            { "android.app.DownloadManager", DOWNLOAD_SERVICE }, { "android.hardware.camera2.CameraManager", CAMERA_SERVICE },
            { "android.media.session.MediaSessionManager", MEDIA_SESSION_SERVICE }, { "android.app.WallpaperManager", WALLPAPER_SERVICE },
            { "android.app.SearchManager", SEARCH_SERVICE }, { "android.content.pm.ShortcutManager", SHORTCUT_SERVICE },
            { "android.app.usage.UsageStatsManager", USAGE_STATS_SERVICE }, { "android.bluetooth.BluetoothManager", BLUETOOTH_SERVICE },
            { "android.net.nsd.NsdManager", NSD_SERVICE }, { "android.appwidget.AppWidgetManager", APPWIDGET_SERVICE },
            { "android.print.PrintManager", PRINT_SERVICE }, { "android.app.admin.DevicePolicyManager", DEVICE_POLICY_SERVICE },
            { "android.view.accessibility.CaptioningManager", CAPTIONING_SERVICE }, { "android.hardware.biometrics.BiometricManager", BIOMETRIC_SERVICE },
            { "android.hardware.fingerprint.FingerprintManager", FINGERPRINT_SERVICE }, { "android.credentials.CredentialManager", CREDENTIAL_SERVICE },
            { "android.media.MediaRouter", MEDIA_ROUTER_SERVICE }, { "android.content.RestrictionsManager", RESTRICTIONS_SERVICE },
            { "android.telecom.TelecomManager", TELECOM_SERVICE }, { "android.telephony.SubscriptionManager", TELEPHONY_SUBSCRIPTION_SERVICE },
            { "android.os.HardwarePropertiesManager", HARDWARE_PROPERTIES_SERVICE }, { "android.app.GameManager", GAME_SERVICE },
            { "android.view.textservice.TextServicesManager", TEXT_SERVICES_MANAGER_SERVICE }, { "android.app.StatusBarManager", STATUS_BAR_SERVICE },
            { "android.content.ClipboardManager", CLIPBOARD_SERVICE }, { "android.net.wifi.p2p.WifiP2pManager", WIFI_P2P_SERVICE },
            { "android.nfc.NfcManager", NFC_SERVICE }, { "android.hardware.usb.UsbManager", USB_SERVICE },
            { "android.media.projection.MediaProjectionManager", MEDIA_PROJECTION_SERVICE }, { "android.app.usage.StorageStatsManager", STORAGE_STATS_SERVICE },
            { "android.os.DropBoxManager", DROPBOX_SERVICE }, { "android.app.role.RoleManager", ROLE_SERVICE },
            { "android.view.contentcapture.ContentCaptureManager", CONTENT_CAPTURE_MANAGER_SERVICE }, { "android.os.health.SystemHealthManager", SYSTEM_HEALTH_SERVICE },
            { "android.companion.CompanionDeviceManager", COMPANION_DEVICE_SERVICE }, { "android.view.translation.TranslationManager", TRANSLATION_MANAGER_SERVICE },
            { "android.media.midi.MidiManager", MIDI_SERVICE }, { "android.hardware.ConsumerIrManager", CONSUMER_IR_SERVICE },
            { "android.app.GrammaticalInflectionManager", GRAMMATICAL_INFLECTION_SERVICE }, { "android.os.PerformanceHintManager", PERFORMANCE_HINT_SERVICE },
            { "android.accounts.AccountManager", ACCOUNT_SERVICE }, { "android.app.usage.NetworkStatsManager", NETWORK_STATS_SERVICE },
            { "android.content.pm.LauncherApps", LAUNCHER_APPS_SERVICE }, { "android.telephony.CarrierConfigManager", CARRIER_CONFIG_SERVICE },
            { "android.telephony.euicc.EuiccManager", EUICC_SERVICE }, { "android.content.pm.CrossProfileApps", CROSS_PROFILE_APPS_SERVICE },
            { "android.net.VpnManager", VPN_MANAGEMENT_SERVICE }, { "android.os.BugreportManager", BUGREPORT_SERVICE },
            { "android.app.blob.BlobStoreManager", BLOB_STORE_SERVICE }, { "android.view.displayhash.DisplayHashManager", DISPLAY_HASH_SERVICE },
            { "android.hardware.lights.LightsManager", "lights" }, { "android.media.AudioDeviceVolumeManager", "audio_device_volume" },
            { "android.os.SystemUpdateManager", "system_update" }, { "android.app.ambientcontext.AmbientContextManager", "ambient_context" },
            { "android.health.connect.HealthConnectManager", "healthconnect" }, { "android.os.ProfilingManager", "profiling" },
            { "android.app.slice.SliceManager", SLICE_SERVICE }, { "android.content.pm.verify.domain.DomainVerificationManager", DOMAIN_VERIFICATION_SERVICE },
            { "android.app.people.PeopleManager", PEOPLE_SERVICE }, { "android.media.tv.TvInputManager", TV_INPUT_SERVICE },
            { "android.app.usage.NetworkStatsManager", NETWORK_STATS_SERVICE }, { "android.view.inputmethod.InputMethodManager", INPUT_METHOD_SERVICE },
            { "android.os.storage.StorageManager", STORAGE_SERVICE }, { "android.net.wifi.aware.WifiAwareManager", WIFI_AWARE_SERVICE },
            { "android.net.wifi.rtt.WifiRttManager", WIFI_RTT_RANGING_SERVICE }, { "android.app.UiModeManager", UI_MODE_SERVICE },
            { "android.app.StatsManager", "stats" },
            // The platform's own managers, which only an app of the platform's own has (Android 9's framework after Megler's):
            // Android's Settings asks for them.
            { "android.net.NetworkPolicyManager", "netpolicy" },
            { "android.net.NetworkScoreManager", "network_score" },
            // (and the trust agents' manager, which Android's LockPatternUtils tells of every new screen lock: its password
            // screen's saving ended on its null)
            { "android.app.trust.TrustManager", "trust" },
        };
        for (String[] e : m) { try { sNames.put(Class.forName(e[0]), e[1]); } catch (Throwable t) {} }
    }
    public static String serviceName(Class<?> c) { String n = sNames.get(c); return n; }
    /** A service Megler has no implementation of: its manager class, made as best it can be (a no-argument constructor, else one
     *  taking a Context, else any with defaults), so apps that only ask whether a feature is there get an answer instead of null. */
    private Object byReflection(String name) {
        Class<?> cls = null;
        for (java.util.Map.Entry<Class<?>, String> e : sNames.entrySet()) if (e.getValue().equals(name)) { cls = e.getKey(); break; }
        if (cls == null || java.lang.reflect.Modifier.isAbstract(cls.getModifiers())) return null;
        java.lang.reflect.Constructor<?>[] ctors = cls.getDeclaredConstructors();
        java.util.Arrays.sort(ctors, (a, b) -> a.getParameterTypes().length - b.getParameterTypes().length);
        for (java.lang.reflect.Constructor<?> k : ctors) {
            Class<?>[] pt = k.getParameterTypes();
            Object[] av = new Object[pt.length];
            for (int i = 0; i < pt.length; i++) {
                Class<?> t = pt[i];
                Object v = null;                       /* if/else: a ?: chain of boxes would unbox them all */
                if (Context.class.isAssignableFrom(t)) v = this;
                else if (t.isInterface() && android.os.IInterface.class.isAssignableFrom(t)) v = platformInterface(t, name);
                /* (a manager made on its service's binder itself, as Android's TrustManager(IBinder) is) */
                else if (t == android.os.IBinder.class) v = android.os.ServiceManager.getService(name);
                else if (t == boolean.class) v = Boolean.FALSE;
                else if (t == int.class) v = Integer.valueOf(0);
                else if (t == long.class) v = Long.valueOf(0);
                else if (t == float.class) v = Float.valueOf(0);
                else if (t == double.class) v = Double.valueOf(0);
                else if (t.isPrimitive()) { av = null; break; }
                av[i] = v;
            }
            if (av == null) continue;
            try { k.setAccessible(true); return k.newInstance(av); } catch (Throwable t) {}
        }
        return null;
    }
    /** An interface of the platform's services (INetworkPolicyManager...) on the binder the service manager gives for `name`:
     *  its Stub's asInterface, as Android's SystemServiceRegistry hands a manager its service. Only an app of the platform's own
     *  gets a binder for a service Megler has no implementation of (android.os.ServiceManager); for any other, null. */
    private static Object platformInterface(Class<?> iface, String name) {
        try {
            Class<?> stub = Class.forName(iface.getName() + "$Stub", false, iface.getClassLoader());
            return stub.getMethod("asInterface", android.os.IBinder.class).invoke(null, android.os.ServiceManager.getService(name));
        } catch (Throwable t) {
            return null;
        }
    }
}
