// Overlay of core/framework/src/megler/Services.java (tools/build-framework.sh). It differs in one thing: a service of the
// app's is made by the app's component factory (megler.AppRunner.componentFactory: the manifest's
// android:appComponentFactory), as Android 9's ActivityThread makes it, not from its class directly. Facebook's factory holds
// a component back until the code it loads after the start is there. And a service stopped from another thread is destroyed
// on the main thread, as on Android, and a start has its id when it is asked for (postStart). And a service the manifest puts in
// another process (android:process) is made in that process's class scope, with its Application (megler.Processes). And the
// services running can be listed (running), for a configuration change they hear (megler.Screen). And a service that is
// none of the app's own nor Google's is asked of megler.HostedApps, which runs another app's service inside this one (Total
// Commander's plug-ins): one call where each of bind, unbind, start, stop and stopSelf finds none. And a service an isolated
// split declares is made by the split's class loader, on the split's context (megler.Splits). And an isolated service bound
// with an instance name (Context.bindIsolatedService: Chrome's renderers) is made in a process of its own for that name
// (megler.Processes.instance), its connection told on the executor it was bound with; its last binding going ends that
// process, as Android kills an isolated process with no service left, and a process that ends tells its connections
// onServiceDisconnected (died); the WebView package's renderer service (isolated and external: Chromium's renderer in
// multiprocess mode) is bound so too, in a process of the app's over the WebView's APK (megler.Processes.webView), with or
// without an instance name. And the services of a process that called exit go with it, their clients told
// (ended). And Megler's text-to-speech engine, the service of a package of the system's that every app's TextToSpeech binds,
// is bound first (megler.Speech). And the Play Store's licensing service, which an app binds for Google Play's licence
// check, is the stand-in megler.PlayLicensing passes the app's checks through to the Play Store the phone has, its
// connection told once that Play Store has its own service bound (or the bind refused as Android refuses it). And an app's
// service lives as on Android while it is started or bound: a stop (stopService, stopSelf) ends only its started state, and
// it is destroyed once nothing is bound to it either; the last client's unbind tells it onUnbind and destroys it when it is
// not started (destroyIfUnused). And a browser's Custom Tabs connection is Megler's (megler.CustomTabs), never a browser's own
// service hosted here. Everything else is the original's, unchanged.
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
    private static final class Bound {
        final String name;
        Intent with;
        boolean called;
        Bound(String name) { this.name = name; }
    }
    private static final HashMap<ServiceConnection, HashMap<String, Bound>> sBound = new HashMap<>();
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
        synchronized (sRunning) { if (!sStarted.isEmpty() || sPendingStarts != 0 || !sBound.isEmpty()) return true; }
        synchronized (sIsolated) { if (!sIsolated.isEmpty() || !sPendingIsolated.isEmpty()) return true; }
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
                // (made and created with its process's loader the thread's context class loader: Processes.InScope)
                try (Processes.InScope in = new Processes.InScope(process.classLoader())) {
                    s = (Service) process.classLoader().loadClass(c.name).getDeclaredConstructor().newInstance();
                    s.meglerAttach(process.application());
                    synchronized (sRunning) { sRunning.put(c.name, s); }
                    s.onCreate();
                }
                return s;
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
        synchronized (sRunning) { sPendingStarts++; }
        AppRunner.backgroundWorkChanged();
        try {
            postStart(sLastStart, c.name, id -> {
                synchronized (sRunning) { sStarted.add(c.name); }
                boolean success = false;
                try {
                    Service s = create(c);
                    try (Processes.InScope in = new Processes.InScope(s.getClass().getClassLoader())) {
                        s.onStartCommand(Processes.forLoader(i, s.getClass().getClassLoader()), 0, id);
                    }
                    success = true;
                }
                catch (Processes.Exited e) {
                    synchronized (sRunning) { sStarted.remove(c.name); }
                    throw e;
                }
                catch (Processes.Ended e) {
                    synchronized (sRunning) { sStarted.remove(c.name); }
                    android.util.Log.w("Megler", "service " + c.name + " not started: " + e.getMessage());
                }
                catch (Throwable t) {
                    synchronized (sRunning) { sStarted.remove(c.name); }
                    android.util.Log.e("Megler", "service " + c.name + " failed", t);
                }
                finally {
                    synchronized (sRunning) { sPendingStarts--; }
                    AppRunner.backgroundWorkChanged();
                    if (completion != null) completion.finished(success);
                }
            });
        } catch (RuntimeException | Error failure) {
            synchronized (sRunning) { sPendingStarts--; }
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
        synchronized (sRunning) { if (!sRunning.containsKey(c.name)) return false; }
        MicroG.onMain(() -> { synchronized (sRunning) { sStarted.remove(c.name); } destroyIfUnused(c.name); });
        return true;
    }
    /*
     * The service of that name destroyed when it is neither started nor bound, as Android's activity manager decides it (main
     * thread). Fennec's Gecko child service calls stopSelf in its own onBind, to go as soon as the browser lets go of it:
     * destroyed at once, it ended its process (System.exit in onDestroy) right after the browser had bound it (issue #32).
     */
    /* A binding that never connected: it keeps nothing alive. */
    private static boolean bound(String name) {
        for (HashMap<String, Bound> bindings : sBound.values()) if (bindings.containsKey(name)) return true;
        return false;
    }
    private static boolean current(ServiceConnection conn, Bound binding) {
        HashMap<String, Bound> bindings = sBound.get(conn);
        return bindings != null && bindings.get(binding.name) == binding;
    }
    private static void forget(ServiceConnection conn, Bound binding) {
        synchronized (sRunning) {
            if (current(conn, binding)) {
                HashMap<String, Bound> bindings = sBound.get(conn);
                bindings.remove(binding.name);
                if (bindings.isEmpty()) sBound.remove(conn);
            }
        }
        AppRunner.backgroundWorkChanged();
    }
    private static void destroyIfUnused(String name) {
        Service s;
        synchronized (sRunning) {
            if (sStarted.contains(name) || bound(name)) return;
            s = sRunning.remove(name);
        }
        try { if (s != null) s.meglerDestroy(); }
        finally { AppRunner.backgroundWorkChanged(); }
    }
    /** Service.stopSelfResult: true when the service stops, false when a later start keeps it or it is not running. */
    public static boolean stopSelf(Service s, int id) {
        // (Another app's service hosted here is asked first: MicroG.stopSelf reads Google Play services to answer.)
        int hosted = HostedApps.stopSelf(s, id);
        if (hosted < 0) hosted = MicroG.stopSelf(s, id);
        if (hosted >= 0) return hosted > 0;
        String k = null;
        synchronized (sRunning) { for (java.util.Map.Entry<String, Service> e : sRunning.entrySet()) if (e.getValue() == s) k = e.getKey(); }
        if (k == null) return false;
        final String name = k;
        return postStop(sLastStart, name, id, () -> {
            boolean still;
            synchronized (sRunning) { still = sRunning.get(name) == s; if (still) sStarted.remove(name); }
            if (still) destroyIfUnused(name);
        });
    }
    public static boolean bind(Context from, Intent i, ServiceConnection conn) {
        SharedMicrogClientRouter shared = sharedRouter(i);
        if (shared != null) return shared.bind(i, conn);
        // (Megler's text-to-speech engine, a system package's service made in this process: megler.Speech)
        if (Speech.bind(from, i, conn)) return true;
        // (a service of another app's process, over a channel to it: megler.Ipc, the flag ipc-bind-<its package>)
        if (Ipc.routes(i)) return Ipc.bind(from, i, conn);
        if (MicroG.bind(from, i, conn)) return true;
        // (the Play Store's licensing service, whose checks go to the Play Store the phone has: megler.PlayLicensing)
        Boolean licensing = PlayLicensing.bind(from, i, conn);
        if (licensing != null) return licensing;
        final IBinder play = PlayStore.bind(i);
        if (play != null) {
            final ComponentName cn = new ComponentName(GooglePackages.VENDING, i.getAction());
            new Handler(Looper.getMainLooper()).post(() -> conn.onServiceConnected(cn, play));
            return true;
        }
        Manifest.Component c = find(i);
        // (a browser's Custom Tabs connection, Megler's: megler.CustomTabs)
        if (c == null && CustomTabs.bind(from, i, conn)) return true;
        if (c == null) return HostedApps.bind(from, i, conn);
        final Bound binding = new Bound(c.name);
        synchronized (sRunning) {
            HashMap<String, Bound> bindings = sBound.get(conn);
            if (bindings == null) { bindings = new HashMap<>(); sBound.put(conn, bindings); }
            if (bindings.containsKey(c.name)) return true;
            bindings.put(c.name, binding);
        }
        AppRunner.backgroundWorkChanged();
        boolean posted = new Handler(Looper.getMainLooper()).post(() -> {
            try {
                synchronized (sRunning) { if (!current(conn, binding)) return; }
                Service s = create(c);
                Intent with = Processes.forLoader(i, s.getClass().getClassLoader());
                boolean cancelled;
                synchronized (sRunning) {
                    cancelled = !current(conn, binding);
                    if (!cancelled) binding.with = with;
                }
                if (cancelled) { destroyIfUnused(c.name); return; }
                IBinder b;
                try (Processes.InScope in = new Processes.InScope(s.getClass().getClassLoader())) { b = s.onBind(with); }
                synchronized (sRunning) {
                    binding.called = true;
                    if (!current(conn, binding)) return;
                }
                AppRunner.backgroundWorkChanged();
                ComponentName cn = new ComponentName(Native.packageName(), c.name);
                if (b != null) conn.onServiceConnected(cn, b); else conn.onNullBinding(cn);
            }
            // (its process called exit: megler.Processes.exiting, which the main thread's Looper goes on past)
            catch (Processes.Exited e) { throw e; }
            // (its process ended as its Application was made, megler.Processes: on Android the binding never connects)
            catch (Processes.Ended e) {
                forget(conn, binding); destroyIfUnused(c.name);
                android.util.Log.w("Megler", "binding " + c.name + " failed: " + e.getMessage());
            }
            catch (Throwable t) {
                forget(conn, binding); destroyIfUnused(c.name);
                android.util.Log.e("Megler", "binding " + c.name + " failed", t);
            }
        });
        if (!posted) {
            forget(conn, binding);
            throw new java.util.concurrent.RejectedExecutionException("Service handler rejected bind");
        }
        return true;
    }
    public static void unbind(ServiceConnection conn) {
        SharedMicrogClientRouter shared = sSharedMicrogRouter;
        if (shared != null && shared.hasBinding(conn)) {
            shared.unbind(conn);
        }
        unbindIsolated(conn);
        Speech.unbind(conn);
        Ipc.unbind(conn);
        MicroG.unbind(conn);
        PlayLicensing.unbind(conn);
        CustomTabs.unbind(conn);
        HostedApps.unbind(conn);
        final HashMap<String, Bound> removed;
        synchronized (sRunning) {
            removed = sBound.remove(conn);
        }
        if (removed == null) { AppRunner.backgroundWorkChanged(); return; }
        MicroG.onMain(() -> {
            for (Bound binding : removed.values()) {
                Service s;
                synchronized (sRunning) { s = bound(binding.name) ? null : sRunning.get(binding.name); }
                if (s == null) continue;
                if (binding.called) {
                    try { s.onUnbind(binding.with != null ? binding.with : new Intent().setComponent(new ComponentName(Native.packageName(), binding.name))); }
                    catch (Throwable t) { android.util.Log.e("Megler", "onUnbind of " + binding.name + " failed", t); }
                }
                destroyIfUnused(binding.name);
            }
            AppRunner.backgroundWorkChanged();
        });
    }

    /* A binding of an isolated service's instance: its process, its service's name, and where its connection is told. */
    private static final class Isolated {
        final Processes.Scope process;
        final ComponentName cn;
        final java.util.concurrent.Executor executor;
        /* The service and instance it binds (pendingKey). */
        final String key;
        Isolated(Processes.Scope process, ComponentName cn, java.util.concurrent.Executor executor, String key) {
            this.process = process;
            this.cn = cn;
            this.executor = executor;
            this.key = key;
        }
    }
    private static final HashMap<ServiceConnection, HashMap<String, Isolated>> sIsolated = new HashMap<>();
    private static final class PendingIsolated {
        final String key;
        PendingIsolated(String key) { this.key = key; }
    }
    /* The bindings of isolated services asked for and not made yet (bindIsolated makes each on the main thread), by the service
       and instance each binds; under sIsolated's lock. */
    private static final HashMap<ServiceConnection, HashMap<String, PendingIsolated>> sPendingIsolated = new HashMap<>();

    private static <T> T isolatedBinding(HashMap<ServiceConnection, HashMap<String, T>> bindings,
                                         ServiceConnection conn, String key) {
        HashMap<String, T> byKey = bindings.get(conn);
        return byKey != null ? byKey.get(key) : null;
    }

    private static <T> void addIsolatedBinding(HashMap<ServiceConnection, HashMap<String, T>> bindings,
                                               ServiceConnection conn, String key, T binding) {
        HashMap<String, T> byKey = bindings.get(conn);
        if (byKey == null) {
            byKey = new HashMap<>();
            bindings.put(conn, byKey);
        }
        byKey.put(key, binding);
    }

    private static <T> void removeIsolatedBinding(HashMap<ServiceConnection, HashMap<String, T>> bindings,
                                                  ServiceConnection conn, String key, T expected) {
        HashMap<String, T> byKey = bindings.get(conn);
        if (byKey == null || byKey.get(key) != expected) return;
        byKey.remove(key);
        if (byKey.isEmpty()) bindings.remove(conn);
    }

    /* Instance creation and this check run on the main thread; teardown must not hold the binding lock. */
    private static void endIsolatedIfUnused(String key) {
        synchronized (sIsolated) {
            for (HashMap<String, PendingIsolated> pending : sPendingIsolated.values()) if (pending.containsKey(key)) return;
            for (HashMap<String, Isolated> bindings : sIsolated.values()) {
                Isolated binding = bindings.get(key);
                if (binding != null && !binding.process.dead) return;
            }
        }
        Processes.Scope process = Processes.existingInstance(key);
        if (process != null) Processes.end(process, "its last binding went (" + key + ")");
    }

    private static boolean unbindIsolated(ServiceConnection conn) {
        final java.util.HashSet<String> keys = new java.util.HashSet<>();
        synchronized (sIsolated) {
            HashMap<String, PendingIsolated> pending = sPendingIsolated.remove(conn);
            HashMap<String, Isolated> bindings = sIsolated.remove(conn);
            if (pending == null && bindings == null) return false;
            if (pending != null) keys.addAll(pending.keySet());
            if (bindings != null) keys.addAll(bindings.keySet());
        }
        MicroG.onMain(() -> {
            try { for (String key : keys) endIsolatedIfUnused(key); }
            finally { AppRunner.backgroundWorkChanged(); }
        });
        return true;
    }

    /**
     * Context.bindIsolatedService: the service, isolated (android:isolatedProcess), made in the process of its own for `instance`
     * (megler.Processes.instance) on the main thread, and bound there; `conn` hears it on `executor` (the main thread's when
     * null). A service that is not isolated, or another package's, is bound as bindService binds it. False when the app has
     * no such service.
     */
    public static boolean bindIsolated(Context from, Intent i, String instance, java.util.concurrent.Executor executor, ServiceConnection conn) {
        if (instance == null) throw new NullPointerException("instanceName must not be null");
        Manifest.Component c = find(i);
        if (c == null || !c.isolatedProcess) return bind(from, i, conn);
        return bindIsolated(i, c, instance, executor, conn);
    }

    /*
     * An app's isolated service bound as `instance`.
     */
    private static boolean bindIsolated(Intent i, Manifest.Component c, String instance,
                                        java.util.concurrent.Executor executor, ServiceConnection conn) {
        final java.util.concurrent.Executor run = executor != null ? executor : r -> {
            if (!new Handler(Looper.getMainLooper()).post(r))
                throw new java.util.concurrent.RejectedExecutionException("main looper rejected isolated service callback");
        };
        final String name = c.name;
        final ComponentName cn = new ComponentName(Native.packageName(), name);
        final String key = name + ":" + instance;
        final PendingIsolated pending = new PendingIsolated(key);
        synchronized (sIsolated) {
            Isolated existing = isolatedBinding(sIsolated, conn, key);
            if (isolatedBinding(sPendingIsolated, conn, key) != null || (existing != null && !existing.process.dead))
                return true;
            addIsolatedBinding(sPendingIsolated, conn, key, pending);
        }
        AppRunner.backgroundWorkChanged();
        MicroG.onMain(() -> {
            try {
                synchronized (sIsolated) { if (isolatedBinding(sPendingIsolated, conn, key) != pending) return; }
                Processes.Scope p = Processes.instance(c, instance);
                if (p == null) return;
                IBinder b;
                synchronized (p.services) {
                  try (Processes.InScope in = new Processes.InScope(p.classLoader())) {
                    android.app.Service s = p.services.get(name);
                    if (s == null) {
                        s = (android.app.Service) p.classLoader().loadClass(name).getDeclaredConstructor().newInstance();
                        s.meglerAttach(p.application());
                        p.services.put(name, s);
                        Processes.keepDefaultHandler(p, s::onCreate);
                    }
                    // (onBind once for a service, as Android asks it once and gives every binding that binder.)
                    if (!p.binders.containsKey(name)) p.binders.put(name, s.onBind(Processes.forLoader(i, p.classLoader())));
                    b = p.binders.get(name);
                  }
                }
                final Isolated binding = new Isolated(p, cn, run, key);
                synchronized (sIsolated) {
                    // (let go of while it was made: nothing to tell)
                    if (isolatedBinding(sPendingIsolated, conn, key) != pending) return;
                    removeIsolatedBinding(sPendingIsolated, conn, key, pending);
                    addIsolatedBinding(sIsolated, conn, key, binding);
                }
                AppRunner.backgroundWorkChanged();
                java.util.concurrent.atomic.AtomicBoolean callbackStarted = new java.util.concurrent.atomic.AtomicBoolean();
                try {
                    run.execute(() -> {
                        callbackStarted.set(true);
                        synchronized (sIsolated) { if (isolatedBinding(sIsolated, conn, key) != binding) return; }
                        if (b != null) conn.onServiceConnected(cn, b); else conn.onNullBinding(cn);
                    });
                } catch (java.util.concurrent.RejectedExecutionException e) {
                    if (!callbackStarted.get()) {
                        synchronized (sIsolated) {
                            removeIsolatedBinding(sIsolated, conn, key, binding);
                        }
                        AppRunner.backgroundWorkChanged();
                    }
                    throw e;
                }
            }
            catch (Processes.Ended e) {
                android.util.Log.w("Megler", "binding " + name + " (" + instance + ") failed: " + e.getMessage());
            }
            catch (Throwable t) {
                android.util.Log.e("Megler", "binding " + name + " (" + instance + ") failed", t);
            }
            finally {
                synchronized (sIsolated) {
                    removeIsolatedBinding(sPendingIsolated, conn, key, pending);
                }
                try { endIsolatedIfUnused(key); }
                finally { AppRunner.backgroundWorkChanged(); }
            }
        });
        return true;
    }

    /** An isolated process ended (megler.Processes.end): each connection bound to a service of it hears onServiceDisconnected. */
    static void died(Processes.Scope process) {
        java.util.ArrayList<java.util.Map.Entry<ServiceConnection, Isolated>> told = new java.util.ArrayList<>();
        synchronized (sIsolated) {
            for (java.util.Map.Entry<ServiceConnection, HashMap<String, Isolated>> e : sIsolated.entrySet())
                for (Isolated binding : e.getValue().values())
                    if (binding.process == process)
                        told.add(new java.util.AbstractMap.SimpleImmutableEntry<>(e.getKey(), binding));
        }
        for (java.util.Map.Entry<ServiceConnection, Isolated> e : told) {
            final ServiceConnection conn = e.getKey();
            final Isolated b = e.getValue();
            try {
                b.executor.execute(() -> {
                    synchronized (sIsolated) { if (isolatedBinding(sIsolated, conn, b.key) != b) return; }
                    try { conn.onServiceDisconnected(b.cn); }
                    catch (Throwable failure) {
                        android.util.Log.e("Megler", "isolated service disconnection callback failed", failure);
                    }
                });
            } catch (RuntimeException failure) {
                android.util.Log.e("Megler", "notifying isolated service disconnection failed", failure);
            }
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
        synchronized (sRunning) { sStarted.removeAll(gone); }
        java.util.ArrayList<java.util.Map.Entry<ServiceConnection, String>> told = new java.util.ArrayList<>();
        synchronized (sRunning) {
            java.util.Iterator<java.util.Map.Entry<ServiceConnection, HashMap<String, Bound>>> it = sBound.entrySet().iterator();
            while (it.hasNext()) {
                java.util.Map.Entry<ServiceConnection, HashMap<String, Bound>> e = it.next();
                for (String name : gone) {
                    if (e.getValue().remove(name) != null &&
                            !Processes.isOf(e.getKey().getClass().getClassLoader(), p.classLoader()))
                        told.add(new java.util.AbstractMap.SimpleImmutableEntry<>(e.getKey(), name));
                }
                if (e.getValue().isEmpty()) it.remove();
            }
        }
        for (java.util.Map.Entry<ServiceConnection, String> e : told) {
            ServiceConnection conn = e.getKey();
            ComponentName cn = new ComponentName(Native.packageName(), e.getValue());
            MicroG.onMain(() -> {
                synchronized (sRunning) {
                    HashMap<String, Bound> bindings = sBound.get(conn);
                    if (bindings != null && bindings.containsKey(e.getValue())) return;
                }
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
