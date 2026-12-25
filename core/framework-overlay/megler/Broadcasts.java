// Overlay of core/framework/src/megler/Broadcasts.java (tools/build-framework.sh).
// It differs in the battery's broadcasts: what the sticky one says, that a receiver registered for it receives it, and that
// a change of the battery is broadcast at all.
//
// Why. Android keeps the last ACTION_BATTERY_CHANGED and gives it to whoever registers for it, in two ways at once: as the
// value of registerReceiver, and -- when a receiver was passed -- by a call of that receiver's onReceive soon after. The
// original did the first only, and an app that shows the battery from its receiver, which is the usual way, never heard and
// showed its zeros: Device Info's card read "Battery 0%  Voltage: 0 mV, Temperature: 0C". And the intent said four things
// (level, scale, status, plugged) with nothing for the voltage, the temperature, the health or the technology. Now the intent
// is made of what the core says the battery is (megler.Native.battery, which is mg_battery_read in the core: one place, which
// the shell can fill from the phone), with the extras Android's has, and is delivered. And registerReceiver(null, filter),
// which only asks for a sticky intent, no longer puts its null into the list of receivers. And when the battery becomes
// another -- the shell says so to the core (megler_set_battery), and the Java driver, from the main loop, calls batteryChanged
// here -- registered receivers hear ACTION_BATTERY_CHANGED again, and ACTION_POWER_CONNECTED or ACTION_POWER_DISCONNECTED
// is sent when the phone went on or off a charger: the original had a battery that never changed and sent neither.
//
// And it keeps the network's sticky broadcast as it keeps the battery's: CONNECTIVITY_ACTION, which Android keeps for the
// network it has and gives to whoever registers for it, the same two ways. The original kept none, and a receiver registered
// for it heard nothing until the network changed, which under Megler is never. Asphalt 9 registers one in its activity's
// onResume and tells its native code the connection's type from that receiver's onReceive and from nowhere else: its native
// code, never told, took the phone to have no network, never opened a socket, and said "no network" over a loading screen that
// stood still (package 275), while the game's Java side, which asks ConnectivityManager, reached its server. The intent says
// what ConnectivityManager says, with the extras Android's has: the network there is, or with none the one that went and no
// connectivity (megler.Connectivity, which also sends it when the network changes: to the receivers registered while the app
// runs, and to the manifest's only for an app that targets Android 6 or older, as Android 7 sends it -- sendSystem). And the
// Wi-Fi's state likewise:
// WIFI_STATE_CHANGED_ACTION, sticky on Android, as WifiManager says it is. Android's own Settings (AOSP 9) learns whether the
// Wi-Fi is on from it alone (settingslib's WifiStatusTracker), and said "Off" under Wi-Fi beside a switch that was on. And
// the Wi-Fi network's, NETWORK_STATE_CHANGED_ACTION, which Android 9's Wi-Fi service sends sticky with the network's
// NetworkInfo alone (WifiStateMachine.sendNetworkStateChangeBroadcast): Settings learns from it whether the Wi-Fi is
// connected, and so whether to show the network's name, and said "Not connected" under Wi-Fi. And the jack's,
// ACTION_HEADSET_PLUG, which Android's audio service keeps sticky with whether headphones are in it (megler.AudioOutput, which
// sends it again when they come or go): an app that registers for it hears at once what is plugged in.
//
// And it differs in who receives a broadcast (send). An intent that names a component goes to that component alone, as on
// Android: not to the receivers registered at run time, not to the manifest's receivers whose filters list its action.
// The original gave it to all of them. Spotify's WidgetUpdateCoordinator is a manifest receiver for its own ACTION_USER_LOGIN,
// ACTION_USER_LOGOUT and ACTION_END_SESSION, and passes each to its widget providers by an intent with the same action that names
// the provider: that intent came back to the coordinator, which passed it on again, without end, and the main thread spent
// its time on the deliveries and on the lock of its queue (one window of 63 s drew one frame). An implicit intent goes to
// the manifest's receivers whose filters take it as Android matches a filter (Manifest.match). And a receiver the manifest
// disables, or the app disabled with setComponentEnabledSetting, receives nothing, as on Android; Spotify has two.
// And a broadcast that names microG's package or one of its receivers goes to microG (megler.MicroG.send), which an app
// hosts: microG's settings send one to its check-in trigger.
// And a receiver of the manifest is made by the app's component factory (AppRunner.componentFactory), as on Android 9.
// A receiver registered at run time gets the Context that registered it, including one of microG's own. Giving all such
// receivers the client's Application made microG look up com.android.vending.microg.settings inside Play Store.
// And a receiver registered with a Handler hears on that Handler's thread, as on Android; the others on the main thread.
// GmsCore registers some of its own with a Handler of a thread of its own and makes blocking calls in onReceive, which it
// refuses to make on the main thread: run there, one ended Play Store.
// And a broadcast can be sent to the receivers that hold a permission, as Android's sendBroadcast(intent, receiverPermission)
// sends it: megler.Phone's SMS_RECEIVED to those that hold RECEIVE_SMS, PHONE_STATE with the caller's number to those that hold
// READ_CALL_LOG as well and without it to the others (a receiver's permissions are its package's, megler.Phone.holds).
// And a receiver registered for the Bluetooth radio's broadcasts (android.bluetooth.*) starts the framework's thread that
// hears the radio (megler.Bluetooth), as the adapter's first use does: an app that only listens hears the radio turn.
// And each receiver hears a broadcast with a PendingResult of its own, which says who sent it (Android 14's getSentFromUid
// and getSentFromPackage) where the sender's options share its identity (BroadcastOptions.setShareIdentityEnabled):
// Messenger's own receivers refuse a broadcast of its own that comes from no one (sharedSender).
// And a receiver an isolated split declares is made by the split's class loader and given the split's context (megler.Splits).
//
// Everything else is the original's, unchanged.
package megler;

import android.content.*;
import android.content.pm.PackageManager;
import android.net.ConnectivityManager;
import android.net.NetworkInfo;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;

/** Broadcasts within the app: to receivers registered at run time and those in the manifest; the system's own few (battery, network) answered. */
public final class Broadcasts {
    private static final ArrayList<Object[]> sReceivers = new ArrayList<>();
    /** The sticky broadcasts Megler keeps, as Android keeps them: one intent for each, the last that was sent. */
    private static final String[] STICKY = { Intent.ACTION_BATTERY_CHANGED, ConnectivityManager.CONNECTIVITY_ACTION,
            WifiManager.NETWORK_STATE_CHANGED_ACTION, WifiManager.WIFI_STATE_CHANGED_ACTION,
            android.media.AudioManager.ACTION_HEADSET_PLUG };
    private static volatile int sLastConnectedType = ConnectivityManager.TYPE_NONE;
    private static boolean sReportedNetworkChange;
    private Broadcasts() {}
    public static Intent register(Context context, BroadcastReceiver r, IntentFilter f) { return register(context, r, f, null); }
    /** A receiver that hears on the thread of `handler` (the main thread when it is null). */
    public static Intent register(Context context, BroadcastReceiver r, IntentFilter f, Handler handler) {
        return register(context, r, f, handler, null, 0);
    }
    private static final class ReceiverAccess {
        final String permission;
        final int flags;
        ReceiverAccess(String permission, int flags) { this.permission = permission; this.flags = flags; }
    }
    public static Intent register(Context context, BroadcastReceiver r, IntentFilter f, Handler handler,
                                  String permission, int flags) {
        final Handler on = handler != null ? handler : new Handler(Looper.getMainLooper());
        /* With no receiver there is nothing to keep: the call only asks for the sticky intent. (A null in the list was a NullPointerException waiting for the first broadcast its filter matched.) */
        if (r != null) synchronized (sReceivers) { sReceivers.add(new Object[] { r, f, context, on, new ReceiverAccess(permission, flags) }); }
        /* A receiver of the Bluetooth radio's broadcasts: the framework's thread that hears the radio runs from now on (megler.Bluetooth). */
        for (int k = 0; f != null && k < f.countActions(); k++) if (f.getAction(k) != null && f.getAction(k).startsWith("android.bluetooth.")) { Bluetooth.ensure(); break; }
        Intent first = null;
        if (f != null) for (String action : STICKY) {
            if (!f.hasAction(action)) continue;
            final Intent b = action.equals(Intent.ACTION_BATTERY_CHANGED) ? battery()
                    : action.equals(ConnectivityManager.CONNECTIVITY_ACTION) ? connectivity()
                    : action.equals(WifiManager.WIFI_STATE_CHANGED_ACTION) ? wifiState(context)
                    : action.equals(android.media.AudioManager.ACTION_HEADSET_PLUG) ? AudioOutput.headsetPlug()
                    : wifiNetwork(ConnectivityManager.meglerNetworkInfo(NetworkNative.snapshot(), ConnectivityManager.TYPE_NONE));
            /* A sticky broadcast reaches the receiver it was registered with as any broadcast does: later, on its thread, if it is still registered then. Each the filter takes; the first is the value. */
            if (r != null) {
                Intent delivered = action.equals(Intent.ACTION_BATTERY_CHANGED) || action.equals(WifiManager.WIFI_STATE_CHANGED_ACTION)
                        ? b : copyNetworkIntent(b);
                on.post(() -> { if (registered(r)) r.onReceive(context, delivered); });
            }
            if (first == null) first = b;
        }
        return first;
    }
    private static boolean registered(BroadcastReceiver r) {
        synchronized (sReceivers) { for (Object[] e : sReceivers) if (e[0] == r) return true; }
        return false;
    }
    /*
     * Whether a broadcast on its way to `target` -- sent, and waiting its turn on the receiver's thread -- has nobody to go to
     * any more: its receiver was unregistered meanwhile. Android gives it to no one then (LoadedApk's ReceiverDispatcher is
     * forgotten at unregisterReceiver, and what was posted for it returns at once; an ordered broadcast goes on to the next
     * receiver). Here it was still given: a receiver that unregisters itself at the first broadcast it hears, to hear one
     * only, heard every other that was sent before its turn came. This registration it is, not the receiver: registered
     * again, the receiver hears what is sent from then on. (A manifest's receiver is made for its broadcast, and stays.)
     */
    private static boolean gone(Object[] target) {
        if (target[3] == null) return false;
        synchronized (sReceivers) { for (Object[] e : sReceivers) if (e == target) return false; }
        return true;
    }
    /**
     * The battery has become another: its charge, its status or what it is plugged into. The driver calls this on the main thread when the
     * core's has (mg_java.c, battery_news), and here are Android's broadcasts for it, in Android's order: ACTION_POWER_CONNECTED or
     * ACTION_POWER_DISCONNECTED when the phone went on a charger or off it (power 1 or 2; 0 for neither), then ACTION_BATTERY_CHANGED --
     * that one, as on Android, only to receivers registered while the app runs, never to one named in the manifest.
     */
    public static void batteryChanged(int power) {
        if (power != 0) send(AppRunner.application(), new Intent(power == 1 ? Intent.ACTION_POWER_CONNECTED : Intent.ACTION_POWER_DISCONNECTED));
        final Intent b = battery();
        final ArrayList<Object[]> targets = new ArrayList<>();
        synchronized (sReceivers) { for (Object[] e : sReceivers) if (e[1] != null && ((IntentFilter) e[1]).hasAction(Intent.ACTION_BATTERY_CHANGED)) targets.add(e); }
        for (Object[] target : targets) ((Handler) target[3]).post(() -> { BroadcastReceiver r = (BroadcastReceiver) target[0]; if (registered(r)) r.onReceive((Context) target[2], b); });
    }
    /** The battery as Android broadcasts it, from what the core says it is now. */
    public static Intent battery() {
        int[] s = Native.battery();
        Intent b = new Intent(Intent.ACTION_BATTERY_CHANGED);
        b.putExtra("level", s[0]); b.putExtra("scale", s[1]); b.putExtra("status", s[2]); b.putExtra("plugged", s[3]); b.putExtra("health", s[4]);
        b.putExtra("voltage", s[5]); b.putExtra("temperature", s[6]); b.putExtra("present", s[7] != 0); b.putExtra("technology", Native.batteryTechnology());
        b.putExtra("battery_low", s[1] > 0 && s[0] * 100 / s[1] <= 15 && s[3] == 0); b.putExtra("invalid_charger", 0); b.putExtra("seq", 0);
        return b;
    }
    /** The network as Android's sticky CONNECTIVITY_ACTION says it: the one ConnectivityManager reports, with the same extras. */
    public static Intent connectivity() {
        long snapshot = NetworkNative.snapshot();
        return connectivity(ConnectivityManager.meglerNetworkInfo(snapshot, sLastConnectedType), snapshot);
    }
    private static Intent connectivity(NetworkInfo info, long snapshot) {
        Intent b = new Intent(ConnectivityManager.CONNECTIVITY_ACTION);
        b.putExtra(ConnectivityManager.EXTRA_NETWORK_INFO, info);
        b.putExtra(ConnectivityManager.EXTRA_NETWORK_TYPE, info.getType());
        if (!info.isConnected()) b.putExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY, true);
        // NetworkNative snapshot: legacy shells or an explicitly validated active bearer.
        b.putExtra(ConnectivityManager.EXTRA_INET_CONDITION, info.isConnected() && ((snapshot & 3) == 3 || (snapshot & 64) != 0) ? 100 : 0);
        return b;
    }
    private static boolean wifiConnected(NetworkInfo info) {
        return info.isConnected() && info.getType() == ConnectivityManager.TYPE_WIFI;
    }
    /** NETWORK_STATE_CHANGED_ACTION as the Wi-Fi network is now (after WifiManager.connect). */
    public static Intent wifiNetwork() {
        return wifiNetwork(ConnectivityManager.meglerNetworkInfo(NetworkNative.snapshot(), ConnectivityManager.TYPE_NONE));
    }
    private static Intent wifiNetwork(NetworkInfo info) {
        Intent b = new Intent(WifiManager.NETWORK_STATE_CHANGED_ACTION);
        b.putExtra(WifiManager.EXTRA_NETWORK_INFO, wifiConnected(info) ? info
                : ConnectivityManager.meglerNetworkInfo(0, ConnectivityManager.TYPE_WIFI));
        return b;
    }
    private static Intent copyNetworkIntent(Intent original) {
        Intent copy = new Intent(original);
        NetworkInfo info = (NetworkInfo) original.getParcelableExtra(ConnectivityManager.EXTRA_NETWORK_INFO);
        if (info != null) copy.putExtra(ConnectivityManager.EXTRA_NETWORK_INFO, new NetworkInfo(info));
        NetworkInfo other = (NetworkInfo) original.getParcelableExtra(ConnectivityManager.EXTRA_OTHER_NETWORK_INFO);
        if (other != null) copy.putExtra(ConnectivityManager.EXTRA_OTHER_NETWORK_INFO, new NetworkInfo(other));
        return copy;
    }
    static void startNetworkUpdates(Handler handler) {
        long initial = NetworkNative.snapshot();
        sLastConnectedType = ConnectivityManager.meglerNetworkInfo(initial, ConnectivityManager.TYPE_NONE).getType();
        Runnable poll = new Runnable() {
            long previous = initial;
            @Override public void run() {
                long current = NetworkNative.snapshot();
                if ((current & 3) != 0 && current != previous) {
                    long before = previous;
                    previous = current;
                    networkChanged(before, current);
                }
                if (!handler.postDelayed(this, 500))
                    android.util.Log.w("MeglerNetwork", "The main looper stopped polling network broadcasts");
            }
        };
        if (!handler.postDelayed(poll, 500))
            android.util.Log.w("MeglerNetwork", "The main looper rejected network broadcast polling");
    }
    static void networkChanged(long before, long current) {
        NetworkInfo old = ConnectivityManager.meglerNetworkInfo(before, ConnectivityManager.TYPE_NONE);
        NetworkInfo now = ConnectivityManager.meglerNetworkInfo(current, ConnectivityManager.TYPE_NONE);
        if (now.isConnected()) sLastConnectedType = now.getType();
        if (old.isConnected() && now.isConnected() && (before >>> 32) == (current >>> 32)) return;
        if (old.isConnected()) {
            NetworkInfo lostInfo = new NetworkInfo(old);
            lostInfo.setDetailedState(NetworkInfo.DetailedState.DISCONNECTED, null, null);
            lostInfo.setIsAvailable(false);
            lostInfo.setFailover(now.isConnected());
            Intent lost = connectivity(lostInfo, 0);
            if (now.isConnected()) {
                lost.removeExtra(ConnectivityManager.EXTRA_NO_CONNECTIVITY);
                lost.putExtra(ConnectivityManager.EXTRA_OTHER_NETWORK_INFO, now);
                lost.putExtra(ConnectivityManager.EXTRA_IS_FAILOVER, true);
            }
            sendNetworkSystem(lost, 24);
        }
        if (now.isConnected()) sendNetworkSystem(connectivity(now, current), 24);
        if (wifiConnected(old) != wifiConnected(now)) sendNetworkSystem(wifiNetwork(now), 26);
    }
    private static void sendNetworkSystem(Intent intent, int manifestBelow) {
        Context app = AppRunner.application();
        if (app == null) return;
        ArrayList<Object[]> recipients = targets(app, intent, null, null, false,
                false, true, false, false, Manifest.targetSdk < manifestBelow);
        if (!recipients.isEmpty() && !sReportedNetworkChange) {
            sReportedNetworkChange = true;
            android.util.Log.i("MeglerNetwork", "ACL network: dispatched a system connectivity broadcast");
        }
        deliverTargets(intent, recipients, null, null, true);
    }
    /** The Wi-Fi's state as Android's sticky WIFI_STATE_CHANGED_ACTION says it: WifiManager's, the state before it unknown. */
    public static Intent wifiState(Context context) {
        Context c = context != null ? context : AppRunner.application();
        WifiManager wm = c != null ? (WifiManager) c.getApplicationContext().getSystemService(Context.WIFI_SERVICE) : null;
        Intent b = new Intent(WifiManager.WIFI_STATE_CHANGED_ACTION);
        b.putExtra(WifiManager.EXTRA_WIFI_STATE, wm != null ? wm.getWifiState() : WifiManager.WIFI_STATE_UNKNOWN);
        b.putExtra(WifiManager.EXTRA_PREVIOUS_WIFI_STATE, WifiManager.WIFI_STATE_UNKNOWN);
        return b;
    }
    /** WIFI_STATE_CHANGED_ACTION sent, as the Wi-Fi turns (WifiManager.setWifiEnabled): its state and the one before. */
    public static void wifiStateChanged(int state, int previous) {
        Intent b = new Intent(WifiManager.WIFI_STATE_CHANGED_ACTION);
        b.putExtra(WifiManager.EXTRA_WIFI_STATE, state);
        b.putExtra(WifiManager.EXTRA_PREVIOUS_WIFI_STATE, previous);
        send(AppRunner.application(), b);
    }
    public static void unregister(BroadcastReceiver r) { synchronized (sReceivers) { for (int i = sReceivers.size() - 1; i >= 0; i--) if (sReceivers.get(i)[0] == r) sReceivers.remove(i); } }
    private static int sPendingDeliveries;
    public static boolean hasBackgroundWork() {
        synchronized (sReceivers) { return sPendingDeliveries != 0; }
    }
    private static void deliveryStarted() {
        synchronized (sReceivers) { sPendingDeliveries++; }
        AppRunner.backgroundWorkChanged();
    }
    private static void deliveryFinished() {
        synchronized (sReceivers) { sPendingDeliveries--; }
        AppRunner.backgroundWorkChanged();
    }
    public static void send(Context from, Intent i) { send(from, i, null, null, false, null); }
    /**
     * A broadcast of the system's own, as Android sends it to an app: to its receivers registered while it runs, and to its
     * manifest's only while it targets an Android older than `manifestBelow` -- 24 for CONNECTIVITY_ACTION (Android 7 sends
     * it to no manifest's receiver of an app that targets 7 or later), 26 for an implicit broadcast that Android 8 keeps from
     * the manifests. Not before the app has its Application: no receiver of it is registered then.
     */
    public static void sendSystem(Intent i, int manifestBelow) {
        Context app = AppRunner.application();
        if (app != null) deliver(app, i,
                targets(app, i, null, null, false, false, true, false, false, Manifest.targetSdk < manifestBelow), null);
    }
    /** To the receivers that hold `permission`. */
    public static void send(Context from, Intent i, String permission) { send(from, i, permission, null, false, null); }
    /** To the receivers that hold `permission`, with the sender's options (BroadcastOptions.toBundle, or null). */
    public static void send(Context from, Intent i, String permission, Bundle options) { send(from, i, permission, null, false, options); }
    /** To the receivers that hold `permission` and, with `also` not null, that hold it as well (`holdsAlso`) or do not. */
    public static void send(Context from, Intent i, String permission, String also, boolean holdsAlso) { send(from, i, permission, also, holdsAlso, null); }
    private static void send(Context from, Intent i, String permission, String also, boolean holdsAlso, Bundle options) {
        // The old way to have a saved file shown in the gallery (ACTION_MEDIA_SCANNER_SCAN_FILE, which Android's media
        // scanner hears): the media provider indexes it (megler.MediaProvider). The app's own receivers hear it too.
        MediaProvider.broadcast(i);
        if (SharedMicrogIdentity.isWorker()) {
            Object[] workerSender = sharedSender(from, options);
            int uid = workerSender == null ? -1 : (Integer) workerSender[0];
            String packageName = workerSender == null ? null : (String) workerSender[1];
            SharedMicrogConnections.sendBroadcastToClients(i, permission, also, holdsAlso, uid, packageName);
        }
        if (routeSharedMicrog(i, permission, also, options)) return;
        // A broadcast for microG's package goes to microG's receivers (megler.MicroG), as Android sends it to that app.
        if (MicroG.send(from, i)) return;
        // And one of the implicit broadcasts Google's system configuration lets through (CHECKIN_COMPLETE) to its receivers too.
        MicroG.sendImplicit(from, i);
        // The Play Store's word to another app of the feature modules that app asked it for goes to that app (megler.PlaySplits).
        if (PlaySplits.broadcast(i)) return;
        if (Ipc.hasClientTarget(i)) {
            if (permission != null || also != null || options != null)
                throw new UnsupportedOperationException("IPC broadcasts do not support permission filters or sender options across runtime versions.");
            if (Ipc.deliverToClient(i, permission, also, holdsAlso)) return;
            throw new IllegalStateException("IPC broadcast target disconnected.");
        }
        deliver(from, i, targets(from, i, permission, also, holdsAlso), options);
    }
    /** `i` to each of `targets` on its thread (the main thread for one that gave none), with the sender's options. */
    private static void deliver(Context from, Intent i, ArrayList<Object[]> targets, Bundle options) {
        Handler main = new Handler(Looper.getMainLooper());
        final Object[] sender = sharedSender(from, options);
        deliverTargets(i, targets, sender, null);
    }

    public interface DeliveryCompletion { void finished(boolean success); }

    public static void sendForBackgroundDelivery(Context from, Intent intent, DeliveryCompletion completion) {
        if (intent == null || completion == null || intent.getComponent() == null ||
                !Native.packageName().equals(intent.getComponent().getPackageName()) ||
                (intent.getPackage() != null && !Native.packageName().equals(intent.getPackage())))
            throw new IllegalArgumentException("Background broadcast must target this application");
        deliverTargets(intent, targets(from, intent, null, null, false), null, completion);
    }

    private static void deliverTargets(Intent i, ArrayList<Object[]> targets, Object[] sender,
                                       DeliveryCompletion completion) {
        deliverTargets(i, targets, sender, completion, false);
    }
    private static void deliverTargets(Intent i, ArrayList<Object[]> targets, Object[] sender,
                                       DeliveryCompletion completion, boolean copyNetwork) {
        Handler main = new Handler(Looper.getMainLooper());
        java.util.concurrent.atomic.AtomicInteger pending =
            new java.util.concurrent.atomic.AtomicInteger(targets.size());
        java.util.concurrent.atomic.AtomicBoolean success = new java.util.concurrent.atomic.AtomicBoolean(true);
        Runnable completed = () -> {
            if (pending.decrementAndGet() == 0 && completion != null) completion.finished(success.get());
        };
        if (targets.isEmpty() && completion != null) { completion.finished(false); return; }
        // (Each receiver has the intent as a Parcel between processes would make it for it: the objects of another class scope
        // among its extras made again by its own classes, megler.Processes.forLoader.) Each hears it with a PendingResult of
        // its own, as on Android: what goAsync takes, and who sent the broadcast (getSentFromUid) where the sender shared it.
        for (Object[] target : targets) {
            Intent delivered = copyNetwork ? copyNetworkIntent(i) : i;
            deliveryStarted();
            if (!(target[3] != null ? (Handler) target[3] : main).post(() -> {
                if (gone(target)) {
                    success.set(false);
                    deliveryFinished();
                    completed.run();
                    return;
                }
                BroadcastReceiver r = (BroadcastReceiver) target[0];
                java.util.concurrent.atomic.AtomicInteger unfinished = new java.util.concurrent.atomic.AtomicInteger(2);
                Runnable done = () -> {
                    if (unfinished.decrementAndGet() == 0) {
                        deliveryFinished();
                        completed.run();
                    }
                };
                BroadcastReceiver.PendingResult p = r.meglerBegin(false, 0, null, null, done);
                try {
                    if (sender != null) p.meglerSentFrom((Integer) sender[0], (String) sender[1]);
                    r.onReceive((Context) target[2], Processes.forLoader(delivered, r.getClass().getClassLoader()));
                } catch (RuntimeException | Error failure) {
                    success.set(false);
                    throw failure;
                } finally {
                    try { r.meglerEnd(p); } finally { done.run(); }
                }
            })) {
                success.set(false);
                android.util.Log.w("Megler", "Broadcast receiver handler rejected delivery");
                deliveryFinished();
                completed.run();
            }
        }
    }

    /*
     * Who sends a broadcast with these options, {uid, package}, when the options share it with the receivers (Android 14's
     * BroadcastOptions.setShareIdentityEnabled, which BroadcastReceiver.getSentFromUid and getSentFromPackage then give); null
     * when they do not, and a receiver then hears it from no one, as on Android. Messenger sends its own receivers its
     * broadcasts with the identity shared, and refuses one that comes from no one (InternalIntentScope: "cannot receive
     * broadcasts from null"): the options' bundle came here empty, and every broadcast came from no one.
     */
    private static Object[] sharedSender(Context from, Bundle options) {
        android.app.BroadcastOptions o = android.app.BroadcastOptions.fromBundleNullable(options);
        if (o == null || !o.isShareIdentityEnabled() || from == null) return null;
        int uid = android.os.Process.myUid();
        try {
            android.content.pm.ApplicationInfo a = from.getApplicationInfo();
            if (a != null && a.uid > 0) uid = a.uid;
        } catch (RuntimeException e) { }
        return new Object[] { uid, from.getPackageName() };
    }

    /**
     * An ordered broadcast, as Context.sendOrderedBroadcast sends it: to the receivers one after another, higher priority
     * first, each on its thread and given the result the one before left (getResultCode,
     * getResultData, getResultExtras), which it may change or end there (abortBroadcast); one that goes asynchronous
     * (goAsync) holds the next back until its PendingResult's finish(). Then `resultReceiver`, if any, on the thread of
     * `scheduler` (the main thread when it is null), with the result as it ended -- whatever the receivers did, as Android
     * gives it. The original's did nothing with the result receiver, and Play Store, which sends its own receivers one as it
     * takes an install up, never heard its answer (package 543).
     */
    public static void sendOrdered(Context from, Intent i, String permission, BroadcastReceiver resultReceiver, Handler scheduler, int code, String data, Bundle extras) {
        sendOrdered(from, i, permission, null, resultReceiver, scheduler, code, data, extras);
    }
    /** The same with the sender's options (BroadcastOptions.toBundle, or null): who sent it is told where they share it. */
    public static void sendOrdered(Context from, Intent i, String permission, Bundle options, BroadcastReceiver resultReceiver, Handler scheduler, int code, String data, Bundle extras) {
        if (SharedMicrogIdentity.isWorker() && SharedMicrogConnections.hasClientTarget(i)) {
            if (i.getComponent() == null || permission != null || options != null)
                throw new UnsupportedOperationException("Shared microG client ordered broadcasts require an explicit target without filters or options.");
            Intent snapshot = new Intent(i);
            SharedMicrogConnections.sendOrderedBroadcastToClient(snapshot, code, data, extras,
                (resultCode, resultData, resultExtras) ->
                    deliverSharedOrderedResult(from, snapshot, resultReceiver, scheduler, resultCode, resultData, resultExtras));
            return;
        }
        if (!SharedMicrogIdentity.isWorker() && SharedMicrogClientRouter.targetsSharedMicrog(i) &&
                Services.hasSharedMicrogClientRouter(i)) {
            if (permission != null || options != null)
                throw new UnsupportedOperationException("Shared microG ordered broadcasts do not support permission filters or options.");
            Intent snapshot = new Intent(i);
            Services.sendSharedMicrogOrderedBroadcast(snapshot, code, data, extras,
                (resultCode, resultData, resultExtras) ->
                    deliverSharedOrderedResult(from, snapshot, resultReceiver, scheduler, resultCode, resultData, resultExtras));
            return;
        }
        rejectSharedOrdered(i);
        final Context ctx = AppRunner.application() != null ? AppRunner.application() : from;
        ArrayList<Object[]> targets;
        if (Ipc.hasClientTarget(i))
            throw new UnsupportedOperationException("IPC ordered broadcasts are not supported.");
        if (MicroG.send(from, i)) targets = new ArrayList<>();
        else {
            MicroG.sendImplicit(from, i);
            targets = targets(from, i, permission, null, false);
        }
        next(targets, 0, i, code, data, extras, resultReceiver, scheduler, ctx, sharedSender(from, options));
    }

    private static void deliverSharedOrderedResult(Context from, Intent intent, BroadcastReceiver receiver, Handler scheduler,
                                                   int code, String data, Bundle extras) {
        if (receiver == null) return;
        Handler handler = scheduler != null ? scheduler : new Handler(Looper.getMainLooper());
        if (!handler.post(() -> {
            BroadcastReceiver.PendingResult result = receiver.meglerBegin(false, code, data, extras, null);
            try { receiver.onReceive(from, intent); } finally { receiver.meglerEnd(result); }
        })) throw new IllegalStateException("Shared microG ordered broadcast result queue is unavailable.");
    }

    public static boolean hasSharedOrderedTarget(Intent intent) {
        return SharedMicrogIdentity.isWorker() ? SharedMicrogConnections.hasClientTarget(intent) :
            SharedMicrogClientRouter.targetsSharedMicrog(intent) && Services.hasSharedMicrogClientRouter(intent);
    }

    public static void rejectSharedOrdered(Intent i) {
        if (SharedMicrogIdentity.isWorker() && SharedMicrogConnections.hasClientTarget(i))
            throw new UnsupportedOperationException("Shared microG does not support ordered broadcasts to client processes.");
        if (SharedMicrogClientRouter.targetsSharedMicrog(i) && Services.hasSharedMicrogClientRouter(i))
            throw new UnsupportedOperationException("Shared microG does not support ordered broadcasts to the worker.");
    }

    private static boolean routeSharedMicrog(Intent intent, String permission, String also, Bundle options) {
        if (!SharedMicrogClientRouter.targetsSharedMicrog(intent) ||
            !Services.hasSharedMicrogClientRouter(intent)) return false;
        if (permission != null || also != null || options != null)
            throw new UnsupportedOperationException("Shared microG broadcasts do not support permission filters or options.");
        return Services.sendSharedMicrogBroadcast(intent);
    }

    static void sendFromSharedClient(Intent intent) {
        if (!SharedMicrogIdentity.isWorker() || !SharedMicrogClientRouter.canRoute(intent))
            throw new SecurityException("Invalid shared microG client broadcast.");
        if (SharedMicrogProtectedBroadcasts.contains(intent.getAction()))
            throw new SecurityException("Client cannot send protected broadcasts to shared microG.");
        Context context = AppRunner.application();
        if (context == null) throw new IllegalStateException("Shared microG worker Application is unavailable.");
        ArrayList<Object[]> targets = targets(context, intent, null, null, false, true);
        Handler main = new Handler(Looper.getMainLooper());
        for (Object[] target : targets) (target[3] != null ? (Handler) target[3] : main).post(() -> {
            BroadcastReceiver receiver = (BroadcastReceiver) target[0];
            BroadcastReceiver.PendingResult result = receiver.meglerBegin(false, 0, null, null, null);
            try { receiver.onReceive((Context) target[2], Processes.forLoader(intent, receiver.getClass().getClassLoader())); }
            finally { receiver.meglerEnd(result); }
        });
    }

    static void sendOrderedFromSharedClient(Intent intent, int code, String data, Bundle extras,
                                            SharedMicrogServiceRouter.OrderedCompletion completion) {
        if (!SharedMicrogIdentity.isWorker() || !SharedMicrogClientRouter.canRouteOrdered(intent))
            throw new SecurityException("Invalid shared microG client ordered broadcast.");
        if (SharedMicrogProtectedBroadcasts.contains(intent.getAction()))
            throw new SecurityException("Client cannot send protected broadcasts to shared microG.");
        Context context = AppRunner.application();
        if (context == null) throw new IllegalStateException("Shared microG worker Application is unavailable.");
        ArrayList<Object[]> matches;
        if (intent.getComponent() == null) {
            synchronized (sReceivers) {
                matches = targets(context, intent, null, null, false, true, true, true);
            }
        } else {
            matches = targets(context, intent, null, null, false, true);
        }
        BroadcastReceiver last = new BroadcastReceiver() {
            @Override public void onReceive(Context ignored, Intent received) {
                completion.finish(getResultCode(), getResultData(), getResultExtras(false));
            }
        };
        next(matches, 0, intent, code, data, extras, last, null, context, null);
    }

    static void sendOrderedFromSharedWorker(Intent intent, int code, String data, Bundle extras,
                                            SharedMicrogServiceRouter.OrderedCompletion completion) {
        if (!SharedMicrogIdentity.isClient() || !SharedMicrogClientRouter.canTransfer(intent) ||
                intent.getComponent() == null || !Native.packageName().equals(intent.getComponent().getPackageName()) ||
                intent.getPackage() != null && !Native.packageName().equals(intent.getPackage()))
            throw new SecurityException("Invalid shared microG worker ordered broadcast.");
        Context context = AppRunner.application();
        if (context == null) throw new IllegalStateException("Shared microG client Application is unavailable.");
        ArrayList<Object[]> matches = targets(context, intent, null, null, false, true);
        BroadcastReceiver last = new BroadcastReceiver() {
            @Override public void onReceive(Context ignored, Intent received) {
                completion.finish(getResultCode(), getResultData(), getResultExtras(false));
            }
        };
        next(matches, 0, intent, code, data, extras, last, null, context, null);
    }

    /** The ordered broadcast's receiver number `at` given the result, or, past the last (or ended), its result receiver. */
    private static void next(final ArrayList<Object[]> targets, final int at, final Intent i, final int code, final String data, final Bundle extras,
                             final BroadcastReceiver last, final Handler scheduler, final Context ctx, final Object[] sender) {
        final Handler main = new Handler(Looper.getMainLooper());
        if (at >= targets.size()) {
            if (last != null) (scheduler != null ? scheduler : main).post(() -> {
                BroadcastReceiver.PendingResult p = last.meglerBegin(false, code, data, extras, null);
                if (sender != null) p.meglerSentFrom((Integer) sender[0], (String) sender[1]);
                try { last.onReceive(ctx, i); } finally { last.meglerEnd(p); }
            });
            return;
        }
        final Object[] target = targets.get(at);
        (target[3] != null ? (Handler) target[3] : main).post(() -> {
            // (Unregistered since the broadcast was sent: it goes on to the next, with the result as it stands.)
            if (gone(target)) { next(targets, at + 1, i, code, data, extras, last, scheduler, ctx, sender); return; }
            final BroadcastReceiver r = (BroadcastReceiver) target[0];
            final BroadcastReceiver.PendingResult[] mine = new BroadcastReceiver.PendingResult[1];
            mine[0] = r.meglerBegin(true, code, data, extras, () -> {
                BroadcastReceiver.PendingResult p = mine[0];
                next(targets, p.getAbortBroadcast() ? targets.size() : at + 1, i, p.getResultCode(), p.getResultData(), p.getResultExtras(false), last, scheduler, ctx, sender);
            });
            if (sender != null) mine[0].meglerSentFrom((Integer) sender[0], (String) sender[1]);
            try { r.onReceive((Context) target[2], Processes.forLoader(i, r.getClass().getClassLoader())); } finally { r.meglerEnd(mine[0]); }
        });
    }

    /** The receivers a broadcast reaches, ordered by matching filter priority. */
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso) {
        return targets(from, i, permission, also, holdsAlso, false);
    }
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso, boolean exportedOnly) {
        return targets(from, i, permission, also, holdsAlso, exportedOnly, !exportedOnly);
    }
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso,
                                               boolean exportedOnly, boolean includeRegistered) {
        return targets(from, i, permission, also, holdsAlso, exportedOnly, includeRegistered, false);
    }
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso,
                                               boolean exportedOnly, boolean includeRegistered, boolean actionOnly) {
        return targets(from, i, permission, also, holdsAlso, exportedOnly, includeRegistered, actionOnly, false);
    }
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso,
                                               boolean exportedOnly, boolean includeRegistered, boolean actionOnly,
                                               boolean trustedFcm) {
        return targets(from, i, permission, also, holdsAlso, exportedOnly, includeRegistered, actionOnly, trustedFcm, true);
    }
    private static ArrayList<Object[]> targets(Context from, Intent i, String permission, String also, boolean holdsAlso,
                                               boolean exportedOnly, boolean includeRegistered, boolean actionOnly,
                                               boolean trustedFcm, boolean includeManifest) {
        final Context ctx = AppRunner.application() != null ? AppRunner.application() : from;
        ArrayList<Object[]> targets = new ArrayList<>();
        /* Receivers registered at run time hear implicit intents only: one that names a component is for that component. */
        if (includeRegistered && i.getComponent() == null)
            synchronized (sReceivers) {
                for (Object[] e : sReceivers) {
                    IntentFilter filter = (IntentFilter) e[1];
                    if (filter == null || !filter.hasAction(i.getAction()) || !allowed((Context) e[2], permission, also, holdsAlso)) continue;
                    if (exportedOnly) {
                        ReceiverAccess access = (ReceiverAccess) e[4];
                        if ((access.flags & Context.RECEIVER_NOT_EXPORTED) != 0 ||
                                access.permission != null && !access.permission.isEmpty()) continue;
                        if ((access.flags & Context.RECEIVER_EXPORTED) == 0) {
                            if (actionOnly)
                                throw new UnsupportedOperationException("Shared microG dynamic receiver export status is unknown.");
                            continue;
                        }
                    }
                    if (actionOnly) {
                        if (filter.countDataSchemes() != 0 || filter.countDataTypes() != 0) continue;
                        if (filter.meglerHasComplexDataConstraints())
                            throw new UnsupportedOperationException("Shared microG dynamic receiver data constraints are unsupported.");
                    }
                    targets.add(e);
                }
            }
        if (includeManifest) for (Manifest.Component c : Manifest.match(Manifest.receivers, i)) {
            if (exportedOnly && (!c.exported || (c.permission != null && !c.permission.isEmpty() &&
                    !(trustedFcm && SharedMicrogPendingDeliveries.SEND_PERMISSION.equals(c.permission)))))
                continue;
            if (actionOnly && !hasActionOnlyFilter(c, i)) continue;
            if (!enabled(ctx, c) || !allowed(ctx, permission, also, holdsAlso)) continue;
            // A receiver assigned to another Android process needs that process's
            // Application. Running it in the main process gives it the wrong one
            // (Play Store's instant-app receiver casts it to its process-specific type).
            // The process is named as Android names it (Manifest.processOf): none or an
            // empty name is the app's own (Play Store's AccountRemovedBroadcastReceiver says
            // ""). GmsCore's components of its other processes (persistent, ui: nearly all
            // of them) run in its one process here, as in every client that hosts it
            // (megler.MicroG). The app's own process is the one of the activity it was started for (megler.Processes.own): the
            // Google app's ":googleapp", whose receivers are dispatched there, and those of the package's own are not.
            String process = Manifest.processOf(c);
            if (!process.equals(Processes.own()) && !GooglePackages.GMS.equals(ctx.getPackageName())) {
                android.util.Log.i("Megler", "receiver " + c.name + " belongs to process " + c.process + "; not dispatched in the main process");
                continue;
            }
            try {
                Context target = Splits.contextOf(ctx, c);
                targets.add(new Object[] { AppRunner.componentFactory().instantiateReceiver(Splits.loaderOf(c), c.name, i),
                        null, target, null, manifestPriority(c, i) });
            } catch (Throwable t) { android.util.Log.w("Megler", "receiver " + c.name + ": " + t); }
        }
        sortTargets(targets);
        return targets;
    }
    static int manifestPriority(Manifest.Component component, Intent intent) {
        if (intent.getComponent() != null) return 0;
        int priority = Integer.MIN_VALUE;
        boolean matched = false;
        for (Manifest.Filter filter : component.filters)
            if (Manifest.matches(filter, intent) &&
                    (intent.getData() != null || intent.getType() != null || filter.mimeTypes.isEmpty())) {
                priority = Math.max(priority, filter.priority);
                matched = true;
            }
        return matched ? priority : 0;
    }
    private static boolean hasActionOnlyFilter(Manifest.Component component, Intent intent) {
        boolean found = false;
        for (Manifest.Filter filter : component.filters)
            if (filter.schemes.isEmpty() && filter.mimeTypes.isEmpty() && Manifest.matches(filter, intent)) {
                if (filter.unsupportedDataConstraints)
                    throw new UnsupportedOperationException("Shared microG manifest receiver data constraints are unsupported.");
                found = true;
            }
        return found;
    }
    static void sortTargets(ArrayList<Object[]> targets) {
        java.util.Collections.sort(targets, (a, b) -> Integer.compare(targetPriority(b), targetPriority(a)));
    }
    private static int targetPriority(Object[] target) {
        return target[1] != null ? ((IntentFilter) target[1]).getPriority() : (Integer) target[4];
    }
    private static boolean allowed(Context c, String permission, String also, boolean holdsAlso) {
        return (permission == null || Phone.holds(c, permission)) && (also == null || Phone.holds(c, also) == holdsAlso);
    }
    /** Whether a receiver of the manifest is enabled: as the app last set it (PackageManager), or else as the manifest says. */
    private static boolean enabled(Context ctx, Manifest.Component c) {
        int state = PackageManager.COMPONENT_ENABLED_STATE_DEFAULT;
        try { state = ctx.getPackageManager().getComponentEnabledSetting(new ComponentName(ctx.getPackageName(), c.name)); } catch (Throwable t) { }
        return state == PackageManager.COMPONENT_ENABLED_STATE_ENABLED || state == PackageManager.COMPONENT_ENABLED_STATE_DEFAULT && c.enabled;
    }

    static void sendFromSharedWorker(Intent intent, String permission, String also, boolean holdsAlso,
                                     int uid, String packageName) {
        sendFromSharedWorker(intent, permission, also, holdsAlso, uid, packageName, null);
    }
    static void sendFromSharedWorker(Intent intent, String permission, String also, boolean holdsAlso,
                                     int uid, String packageName, DeliveryCompletion completion) {
        if (!SharedMicrogIdentity.isClient() || !SharedMicrogClientRouter.canTransfer(intent) ||
                permission != null && permission.length() > 4096 ||
                also != null && also.length() > 4096 ||
                (uid == -1 && packageName != null) ||
                (uid != -1 && (uid <= 0 || !"com.google.android.gms".equals(packageName))))
            throw new SecurityException("Invalid shared microG worker broadcast.");
        String ownPackage = Native.packageName();
        if (intent.getPackage() != null && !ownPackage.equals(intent.getPackage()) ||
                intent.getComponent() != null && !ownPackage.equals(intent.getComponent().getPackageName())) {
            if (completion != null) throw new SecurityException("Pending FCM target does not match this application");
            return;
        }
        Context context = AppRunner.application();
        if (context == null) throw new IllegalStateException("Shared microG client Application is unavailable.");
        boolean trustedFcm = completion != null && SharedMicrogPendingDeliveries.isFcm(intent) &&
            ownPackage.equals(SharedMicrogPendingDeliveries.target(intent));
        ArrayList<Object[]> targets = targets(context, intent, permission, also, holdsAlso, true, true, false, trustedFcm);
        final Object[] sender = uid == -1 ? null : new Object[] { uid, packageName };
        deliverTargets(intent, targets, sender, completion);
    }

    static void sendFromIpc(Intent intent, String permission, String also, boolean holdsAlso) {
        String ownPackage = Native.packageName();
        if (intent == null || permission != null && permission.length() > 4096 ||
                also != null && also.length() > 4096 ||
                intent.getPackage() != null && !ownPackage.equals(intent.getPackage()) ||
                intent.getComponent() != null && !ownPackage.equals(intent.getComponent().getPackageName()) ||
                intent.getPackage() == null && intent.getComponent() == null ||
                SharedMicrogProtectedBroadcasts.contains(intent.getAction()))
            throw new SecurityException("Invalid IPC broadcast target or protected action.");
        Context context = AppRunner.application();
        if (context == null) throw new IllegalStateException("IPC broadcast Application is unavailable.");
        deliverTargets(intent, targets(context, intent, permission, also, holdsAlso, true, true, false), null, null);
    }
}
