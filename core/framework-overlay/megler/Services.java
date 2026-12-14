// Overlay of core/framework/src/megler/Services.java (tools/build-framework.sh). It differs in one thing: a service of the
// app's is made by the app's component factory (megler.AppRunner.componentFactory: the manifest's
// android:appComponentFactory), as Android 9's ActivityThread makes it, not from its class directly. Facebook's factory holds
// a component back until the code it loads after the start is there. And a service stopped from another thread is destroyed
// on the main thread, as on Android, and a start has its id when it is asked for (postStart). And a service the manifest puts in
// another process (android:process) is made in that process's class scope, with its Application (megler.Processes). And the
// services running can be listed (running), for a configuration change they hear (megler.Screen). Destruction uses the
// system-owned foreground cleanup even when a service omits super.onDestroy(). Everything else is the original's,
// unchanged unless SharedMicrogClientSession explicitly installs shared bind routing.
// An installed but disconnected router fails closed; there is no implicit shared startup.
package megler;

import android.app.Service;
import android.content.*;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import java.util.HashMap;

/** The app's own services (started and bound in this process, as on Android) and the system services Megler answers for. */
public final class Services {
    private static final HashMap<String, Service> sRunning = new HashMap<>();
    private static final HashMap<ServiceConnection, String> sBound = new HashMap<>();
    private static final java.util.HashSet<String> sStarted = new java.util.HashSet<>();
    private static int sPendingStarts;
    private static volatile SharedMicrogClientRouter sSharedMicrogRouter;
    private static final Object sSharedMicrogLock = new Object();
    /* The id of the latest start of each of the app's services (postStart). */
    private static final HashMap<String, Integer> sLastStart = new HashMap<>();
    private Services() {}
    private static SharedMicrogClientRouter sharedRouter(Intent intent) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null && SharedMicrogClientStartup.required() &&
            SharedMicrogClientRouter.targetsSharedMicrog(intent))
            throw new IllegalStateException("The shared microG client channel is unavailable.");
        if (shared != null && SharedMicrogClientRouter.targetsSharedMicrog(intent)) {
            if (!SharedMicrogClientRouter.canRoute(intent))
                throw new IllegalArgumentException("Unsupported shared microG intent.");
            return shared;
        }
        return null;
    }

    public static boolean hasSharedMicrogClientRouter(Intent intent) {
        return sharedRouter(intent) != null;
    }

    public static boolean sendSharedMicrogBroadcast(Intent intent) {
        SharedMicrogClientRouter shared = sharedRouter(intent);
        if (shared == null) return false;
        shared.sendBroadcast(intent);
        return true;
    }

    static void sendSharedMicrogOrderedBroadcast(Intent intent, int code, String data,
            android.os.Bundle extras, SharedMicrogClientRouter.OrderedResult result) {
        SharedMicrogClientRouter shared = sharedRouter(intent);
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        shared.sendOrderedBroadcast(intent, code, data, extras, result);
    }

    public static ContentProvider sharedMicrogProvider(String authority) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) {
            if (SharedMicrogClientStartup.required())
                throw new IllegalStateException("The shared microG client channel is unavailable.");
            return null;
        }
        return shared.provider(authority);
    }

    public static boolean sharedMicrogRequired() { return SharedMicrogClientStartup.required(); }

    static void startSharedMicrogSignIn(Intent intent, ClassLoader loader, SharedMicrogSignIn.Completion result) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        shared.startSignIn(intent, loader, result);
    }

    static void startSharedMicrogAccountUi(String token, android.accounts.IAccountAuthenticatorResponse response)
            throws android.os.RemoteException {
        SharedMicrogAccounts.currentClient().launchAccountUi(token, response);
    }

    public static boolean sharedGeocoderPresent() {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        return shared.geocoderPresent();
    }

    public static android.location.IGeocodeProvider sharedGeocoder() {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        return shared.geocoder();
    }

    public static boolean registerSharedMicrogObserver(android.net.Uri uri, boolean descendants,
            android.database.ContentObserver observer) {
        if (uri == null || uri.getAuthority() == null || !uri.getAuthority().startsWith("com.google."))
            return false;
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) {
            if (SharedMicrogClientStartup.required())
                throw new IllegalStateException("The shared microG client channel is unavailable.");
            return false;
        }
        shared.registerProviderObserver(uri, descendants, observer);
        return true;
    }

    public static void unregisterSharedMicrogObserver(android.database.ContentObserver observer) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared != null) shared.unregisterProviderObserver(observer);
    }

    public static boolean isSharedMicrogAuthority(android.net.Uri uri) {
        return uri != null && uri.getAuthority() != null && uri.getAuthority().startsWith("com.google.") &&
            (sSharedMicrogRouter != null || SharedMicrogClientStartup.required());
    }

    public static java.io.OutputStream openSharedMicrogOutputStream(android.net.Uri uri, String mode)
            throws java.io.FileNotFoundException {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        return shared.openProviderOutputStream(uri, mode);
    }

    public static void notifySharedMicrogChange(android.net.Uri uri, android.database.ContentObserver observer) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared == null) throw new IllegalStateException("The shared microG client channel is unavailable.");
        shared.notifyProviderChange(uri, observer);
    }

    /** The app's services that are running now (main thread). */
    public static java.util.List<Service> running() {
        synchronized (sRunning) { return new java.util.ArrayList<>(sRunning.values()); }
    }
    /** Started services and app-owned bindings; excludes services created only to run a job. */
    public static boolean hasBackgroundWork() {
        synchronized (sStarted) { if (!sStarted.isEmpty() || sPendingStarts != 0) return true; }
        synchronized (sBound) { if (!sBound.isEmpty()) return true; }
        return HostedApps.hasBackgroundWork();
    }
    private static Manifest.Component find(Intent i) {
        String pkg = i.getComponent() == null ? i.getPackage() : i.getComponent().getPackageName();
        if (pkg != null && !pkg.equals(Native.packageName())) return null;
        if (i.getComponent() != null) { for (Manifest.Component c : Manifest.services) if (c.name.equals(i.getComponent().getClassName())) return c; }
        if (i.getAction() != null) for (Manifest.Component c : Manifest.services) for (Manifest.Filter f : c.filters) if (f.actions.contains(i.getAction())) return c;
        return null;
    }
    private static Service create(Manifest.Component c) throws Exception {
        Service s = sRunning.get(c.name);
        if (s == null) {
            Processes.Scope process = Processes.of(c);
            if (process != null) {
                s = (Service) process.classLoader().loadClass(c.name).getDeclaredConstructor().newInstance();
                s.meglerAttach(process.application());
            } else {
                ClassLoader loader = Splits.loaderOf(c);
                s = AppRunner.componentFactory().instantiateService(loader, c.name, null);
                s.meglerAttach(Splits.contextOf(AppRunner.application() != null ? AppRunner.application() : ContextImpl.app(), c));
            }
            synchronized (sRunning) { sRunning.put(c.name, s); }
            s.onCreate();
        }
        return s;
    }
    /** A job's service (android.app.job.JobScheduler, overlaid, runs the job): the app's service of that class, made as a
     *  started or bound one is (in its process's scope), or null when the app has none such. On the main thread. */
    public static Service service(ComponentName c) throws Exception {
        if (c == null) return null;
        Manifest.Component m = find(new Intent().setComponent(c));
        return m == null ? null : create(m);
    }
    public static ComponentName start(Context from, Intent i) {
        return start(from, i, null);
    }
    public static ComponentName startForBackgroundDelivery(Context from, Intent i, Broadcasts.DeliveryCompletion completion) {
        if (i == null || completion == null || i.getComponent() == null ||
                !Native.packageName().equals(i.getComponent().getPackageName()) ||
                (i.getPackage() != null && !Native.packageName().equals(i.getPackage())))
            throw new IllegalArgumentException("Background service must target this application");
        return start(from, i, completion);
    }
    private static ComponentName start(Context from, Intent i, Broadcasts.DeliveryCompletion completion) {
        if (completion == null) {
            SharedMicrogClientRouter shared = sharedRouter(i);
            if (shared != null) return shared.startService(i);
            ComponentName external = MicroG.start(from, i);
            if (external != null) return external;
        }
        Manifest.Component c = find(i);
        if (c == null) {
            if (completion != null) completion.finished(false);
            return completion == null ? HostedApps.start(from, i) : null;
        }
        synchronized (sStarted) { sPendingStarts++; }
        AppRunner.backgroundWorkChanged();
        try {
            postStart(sLastStart, c.name, id -> {
                synchronized (sStarted) { sStarted.add(c.name); }
                boolean success = false;
                try {
                    Service s = create(c);
                    s.onStartCommand(Processes.forLoader(i, s.getClass().getClassLoader()), 0, id);
                    success = true;
                }
                catch (Processes.Exited e) {
                    synchronized (sStarted) { sStarted.remove(c.name); }
                    throw e;
                }
                catch (Throwable t) {
                    synchronized (sStarted) { sStarted.remove(c.name); }
                    android.util.Log.e("Megler", "service " + c.name + " failed", t);
                }
                finally {
                    synchronized (sStarted) { sPendingStarts--; }
                    AppRunner.backgroundWorkChanged();
                    if (completion != null) completion.finished(success);
                }
            });
        } catch (RuntimeException | Error failure) {
            synchronized (sStarted) { sPendingStarts--; }
            AppRunner.backgroundWorkChanged();
            throw failure;
        }
        return new ComponentName(Native.packageName(), c.name);
    }
    /*
     * A start of a service has its id when it is asked for, one more than its last start's, as Android's activity manager gives
     * it, and a stop by a start's id is decided then too (postStop); each posts to the main thread under the same lock, so the
     * service has them in the order they were decided. GmsCore's IntentOperationService starts itself again for the work it
     * still runs and then stops by the id of the work that ended: with ids given as the starts reached the service, that stop
     * ended it under its running work, which its next instance began again from the start; Play Store ran GmsCore's module
     * setup twenty times over, with threads of its own each time, until its memory ran out. The ids go on from one instance
     * of the service to the next.
     */
    static void postStart(HashMap<String, Integer> last, String name, java.util.function.IntConsumer start) {
        synchronized (last) {
            Integer was = last.get(name);
            int id = was == null ? 1 : was + 1;
            last.put(name, id);
            if (!new Handler(Looper.getMainLooper()).post(() -> start.accept(id)))
                throw new java.util.concurrent.RejectedExecutionException("Service handler rejected start");
        }
    }
    /** Posts the stop when the id is the latest start's, or with none (-1); false when a later start keeps the service. */
    static boolean postStop(HashMap<String, Integer> last, String name, int id, Runnable stop) {
        synchronized (last) {
            Integer was = last.get(name);
            if (id >= 0 && was != null && was != id) return false;
            MicroG.onMain(stop);
            return true;
        }
    }
    /* Stopped on the main thread, whichever thread asks, and later, as on Android (megler.MicroG.onMain). */
    public static boolean stop(Intent i) {
        SharedMicrogClientRouter shared = sharedRouter(i);
        if (shared != null) return shared.stopService(i);
        if (MicroG.stop(i)) return true;
        Manifest.Component c = find(i);
        if (c == null) return HostedApps.stop(i);
        if (!sRunning.containsKey(c.name)) return false;
        MicroG.onMain(() -> {
            Service s;
            synchronized (sRunning) { s = sRunning.remove(c.name); }
            synchronized (sStarted) { sStarted.remove(c.name); }
            if (s != null) s.meglerDestroy();
            AppRunner.backgroundWorkChanged();
        });
        return true;
    }
    /** Service.stopSelfResult: true when the service stops, false when a later start keeps it or it is not running. */
    public static boolean stopSelf(Service s, int id) {
        int hosted = HostedApps.stopSelf(s, id);
        if (hosted < 0) hosted = MicroG.stopSelf(s, id);
        if (hosted >= 0) return hosted > 0;
        String k = null;
        synchronized (sRunning) { for (java.util.Map.Entry<String, Service> e : sRunning.entrySet()) if (e.getValue() == s) k = e.getKey(); }
        if (k == null) return false;
        final String name = k;
        return postStop(sLastStart, name, id, () -> {
            boolean still;
            synchronized (sRunning) { still = sRunning.get(name) == s; if (still) sRunning.remove(name); }
            if (still) synchronized (sStarted) { sStarted.remove(name); }
            if (still) s.meglerDestroy();
            AppRunner.backgroundWorkChanged();
        });
    }
    public static boolean bind(Context from, Intent i, ServiceConnection conn) {
        SharedMicrogClientRouter shared = sharedRouter(i);
        if (shared != null) return shared.bind(i, conn);
        // (the text-to-speech engine, a system package's service made in this process: megler.Speech, upstream 5367b12d)
        if (Speech.bind(from, i, conn)) return true;
        if (MicroG.bind(from, i, conn)) return true;
        final IBinder play = PlayStore.bind(i);
        if (play != null) {
            final ComponentName cn = new ComponentName(GooglePackages.VENDING, i.getAction());
            new Handler(Looper.getMainLooper()).post(() -> conn.onServiceConnected(cn, play));
            return true;
        }
        Manifest.Component c = find(i);
        if (c == null) return HostedApps.bind(from, i, conn);
        new Handler(Looper.getMainLooper()).post(() -> {
            try {
                Service s = create(c);
                IBinder b = s.onBind(Processes.forLoader(i, s.getClass().getClassLoader()));
                synchronized (sBound) { sBound.put(conn, c.name); }
                AppRunner.backgroundWorkChanged();
                ComponentName cn = new ComponentName(Native.packageName(), c.name);
                if (b != null) conn.onServiceConnected(cn, b); else conn.onNullBinding(cn);
            }
            // (its process called exit: megler.Processes.exiting, which the main thread's Looper goes on past)
            catch (Processes.Exited e) { throw e; }
            catch (Throwable t) { android.util.Log.e("Megler", "binding " + c.name + " failed", t); }
        });
        return true;
    }
    public static void unbind(ServiceConnection conn) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared != null && shared.hasBinding(conn)) {
            shared.unbind(conn);
            return;
        }
        if (!Speech.unbind(conn) && !MicroG.unbind(conn) && !HostedApps.unbind(conn)) {
            synchronized (sBound) { sBound.remove(conn); }
            AppRunner.backgroundWorkChanged();
        }
    }

    /**
     * Process `p` of the app's ended (megler.Processes.end): its services are gone without onDestroy, as Android kills a
     * process, and their clients in other processes are told onServiceDisconnected on the main thread; a client's later
     * bind or start makes the service again in a fresh process.
     */
    static void ended(Processes.Scope p) {
        java.util.ArrayList<String> gone = new java.util.ArrayList<>();
        synchronized (sRunning) {
            java.util.Iterator<java.util.Map.Entry<String, Service>> it = sRunning.entrySet().iterator();
            while (it.hasNext()) {
                java.util.Map.Entry<String, Service> e = it.next();
                if (Processes.isOf(e.getValue().getClass().getClassLoader(), p.classLoader())) { gone.add(e.getKey()); it.remove(); }
            }
        }
        if (gone.isEmpty()) return;
        synchronized (sStarted) { sStarted.removeAll(gone); }
        java.util.ArrayList<java.util.Map.Entry<ServiceConnection, String>> told = new java.util.ArrayList<>();
        synchronized (sBound) {
            java.util.Iterator<java.util.Map.Entry<ServiceConnection, String>> it = sBound.entrySet().iterator();
            while (it.hasNext()) {
                java.util.Map.Entry<ServiceConnection, String> e = it.next();
                if (!gone.contains(e.getValue())) continue;
                it.remove();
                if (!Processes.isOf(e.getKey().getClass().getClassLoader(), p.classLoader())) told.add(e);
            }
        }
        for (java.util.Map.Entry<ServiceConnection, String> e : told) {
            ServiceConnection conn = e.getKey();
            ComponentName cn = new ComponentName(Native.packageName(), e.getValue());
            MicroG.onMain(() -> {
                try { conn.onServiceDisconnected(cn); }
                catch (Throwable t) { android.util.Log.e("Megler", "onServiceDisconnected of " + cn.getClassName() + " failed", t); }
            });
        }
        AppRunner.backgroundWorkChanged();
    }

    public static void setSharedMicrogClientRouter(SharedMicrogClientRouter router) {
        SharedMicrogClientRouter previous;
        synchronized (sSharedMicrogLock) {
            previous = sSharedMicrogRouter;
            sSharedMicrogRouter = router;
        }
        if (previous != null && previous != router) previous.close();
    }

    static void installSharedMicrogClientRouter(SharedMicrogClientRouter router) {
        synchronized (sSharedMicrogLock) {
            if (sSharedMicrogRouter != null)
                throw new IllegalStateException("A shared microG client router is already installed.");
            sSharedMicrogRouter = router;
        }
    }

    static void clearSharedMicrogClientRouter(SharedMicrogClientRouter expected) {
        synchronized (sSharedMicrogLock) {
            if (sSharedMicrogRouter == expected) sSharedMicrogRouter = null;
        }
    }

    /** A system service by name, or null for those Megler has nothing for. */
    public static Object system(String name, Context c) {
        switch (name) {
        case Context.AUDIO_SERVICE: return new android.media.AudioManager();
        case Context.VIBRATOR_SERVICE: return new android.os.Vibrator();
        case Context.VIBRATOR_MANAGER_SERVICE: return new android.os.VibratorManager();
        case Context.CLIPBOARD_SERVICE: return new ClipboardManager();
        case Context.INPUT_METHOD_SERVICE: return new android.view.inputmethod.InputMethodManager();
        case Context.SENSOR_SERVICE: return new android.hardware.SensorManager();
        case Context.POWER_SERVICE: return new android.os.PowerManager();
        case Context.ACTIVITY_SERVICE: return new android.app.ActivityManager();
        case Context.CONNECTIVITY_SERVICE: return new android.net.ConnectivityManager();
        case Context.NOTIFICATION_SERVICE: return new android.app.NotificationManager(c);
        case Context.ALARM_SERVICE: return new android.app.AlarmManager();
        case Context.ACCESSIBILITY_SERVICE: return new android.view.accessibility.AccessibilityManager();
        case Context.UI_MODE_SERVICE: return new android.app.UiModeManager();
        case Context.DISPLAY_SERVICE: return new android.hardware.display.DisplayManager();
        case Context.KEYGUARD_SERVICE: return new android.app.KeyguardManager();
        case Context.USER_SERVICE: return new android.os.UserManager();
        case Context.USAGE_STATS_SERVICE: return new android.app.usage.UsageStatsManager(ContextImpl.app(), null);
        /* statsd's, which is not here: each call throws StatsUnavailableException (Google Play services' anomaly configurations). */
        case "stats": return new android.app.StatsManager(ContextImpl.app());
        case Context.BATTERY_SERVICE: return new android.os.BatteryManager();
        case Context.STORAGE_SERVICE: return new android.os.storage.StorageManager();
        case Context.TELEPHONY_SERVICE: return new android.telephony.TelephonyManager();
        case Context.JOB_SCHEDULER_SERVICE: return new android.app.job.JobScheduler.Impl();
        case Context.ROLLBACK_SERVICE: return new android.content.rollback.RollbackManager();
        case Context.APP_OPS_SERVICE: return new android.app.AppOpsManager();
        case Context.INPUT_SERVICE: return new android.hardware.input.InputManager();
        default: return null;
        }
    }
}
