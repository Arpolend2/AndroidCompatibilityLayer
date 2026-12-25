// Megler: Google Play licensing -- an app's licence check, passed to the Play Store the phone has (docs/PLAY-LICENSING.md).
// Every app that uses Google's License Verification Library (LVL) binds the Play Store's service under the action
// com.android.vending.licensing.ILicensingService and asks it checkLicense(nonce, package, listener); the answer comes back
// to the listener as verifyLicense(responseCode, signedData, signature), signed by Google's licensing server with the app's
// key, and the app checks it against its own public key. PairIP's licence check asks the same service its second version
// (checkLicenseV2: the package, a listener, a Bundle), answered with a code and a Bundle (LICENSE_DATA, a token Google
// signed). The bind was refused here (another package's service): South Park: Phone Destroyer said "Could not bind to
// service." at every start, which LVL takes for a check that failed.
//
// The answer is Google's alone, and only the Play Store can have it: the check is made under the Play Store's account, for
// the calling app's uid, by its LicensingService. So, as megler.PlaySplits passes an app's split install requests, the
// app's process has a stand-in for that service, and the Play Store's process passes what the app asks to its real
// service, as the app's call, through files in the shared folder every app has (/data/megler-play-splits/<app>/licensing):
//
//  - the bind. On Android an app's onServiceConnected comes once the Play Store's process runs and its service is bound,
//    and only then does LVL ask, starting its ten seconds' wait for the answer. Here too: the bind writes a visit
//    (<n>.request) and asks the shell to start the Play Store with MARKER + the app's package; the Play Store binds its own
//    licensing service and says so ({"bound":true} in <n>.events), and only then is the app's connection told -- so the
//    Play Store's cold start is not in LVL's ten seconds, as it is not on Android;
//  - the checks. The app's stand-in writes each as a line of <n>.asks (the nonce and the package as the app gave them);
//    the Play Store, which reads the asks while the visit is open, writes each into a Parcel as LVL's proxy writes it and
//    gives it to its service with Binder.getCallingUid() the app's uid for that call -- the uid megler.PhoneApps gives the
//    app everywhere, whose package PackageManager names -- on a thread of its own, as a binder thread would carry it. The
//    listener it is given is a recorder: the answer, as the service gives it, is a line of the events, and the app's
//    stand-in gives it to the app's listener exactly so. Nothing is made up, kept for later, or changed: a check that gets
//    no answer gets none here either, and LVL's own wait ends it (RETRY), as with a Play Store that does not answer;
//  - the visit's end. Once every check passed is answered, or the app asked nothing in a while, the Play Store writes
//    {"released":true} and asks the shell to show the app again. A check made after that is a visit of its own, the Play
//    Store started for it again (up already by then).
//
// The Play Store is started in the background (megler_system_host.background_app: an app service connection to its package,
// which Windows runs with no window while the app stays in front), as Android starts its process for the service an app
// binds; the process the request finds already running (In the Background: Keeps Running) is handed it, nothing shown. Its
// relay takes the visit up with no activity (megler.AppRunner, MEGLER_BACKGROUND_PREFIX), and the app lets the connection go
// at the visit's end, whereupon a Play Store started for it alone ends. A start that Windows refuses, a Play Store not ready
// in READY_TICKS, or a visit whose checks got no answer, fails the bind as on a phone whose Play Store cannot be reached
// (LVL's RETRY) -- and holds the next ones back: not again in this run, then for 15 minutes, an hour, four hours, a day
// (the file `holds`, as megler.PlaySplits holds its requests). The visit in front, as before (the Play Store shown, then the
// app again), is the flag play-licensing-foreground's, for a diagnosis: there an app running behind the Play Store is
// connected and asks while the Play Store is in front, and one suspended there asks in a second visit.
//
// Before the bind, as Android does: no Play Store among the phone's apps, or one without this service, and the bind fails
// (bindService answers false); an app that does not ask for the service's permission (com.android.vending.CHECK_LICENSE)
// is refused with a SecurityException. And once the Play Store could not be started, or said it has no such service, the
// binds that follow in this process fail, so that an app that tries again is not shown the Play Store over and over.
// The answers lie in the shared folder only until the app has them: a visit's asks and events are deleted once it is over.
package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Binder;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.RemoteException;
import android.os.SystemClock;
import android.util.Log;
import java.io.File;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import org.json.JSONException;
import org.json.JSONObject;

public final class PlayLicensing {
    private PlayLicensing() {}
    private static final String TAG = "MeglerPlayLicensing";

    /** The action an app binds, which is also the descriptor of the service's interface. */
    static final String ACTION = "com.android.vending.licensing.ILicensingService";
    private static final String LISTENER = "com.android.vending.licensing.ILicenseResultListener";
    private static final String LISTENER_V2 = "com.android.vending.licensing.ILicenseV2ResultListener";
    /** What the shell is asked to start in the Play Store for an app's licence checks: this and the app's package. */
    public static final String MARKER = "megler.PlayLicensing.";
    /** The service's name in the Play Store's manifest, for the ComponentName the app's connection is told. */
    private static final String LICENSING_SERVICE = "com.google.android.finsky.services.LicensingService";

    // ILicensingService's transactions (the Play Store 53.7's stub: 1 checkLicense, 2 checkLicenseV2), and its listeners' one.
    private static final int CHECK_LICENSE = 1, CHECK_LICENSE_V2 = 2, VERIFY_LICENSE = 1;

    // ---- the waits, all of them (docs/PLAY-LICENSING.md, "The waits"); each one's actual length is said in the log
    /** How often each side looks at the other's lines. */
    private static final int TICK_MS = 250;
    /** The app's side, in looks -- the app's own running time: how long it waits for the Play Store started in the background
     *  to say its service is bound (90 s: the Play Store's cold start, longer on a Lumia than on the HP, its libraries and its
     *  own service; never on the app's main thread), and for an answer (two minutes, long past LVL's own ten seconds: what
     *  comes later is the app's to have). */
    private static final int READY_TICKS = 360, ANSWER_TICKS = 480;
    /** The app's side of a visit in front (the flag play-licensing-foreground): the Play Store to take it up (40 s), and to
     *  bind its service once it did (a minute). */
    private static final int TAKEN_TICKS = 160, BOUND_TICKS = 240;
    /** The Play Store's side, counted from when its relay took the visit up -- its own start never counted: how long its
     *  service may take to bind, how long the visit waits for the app's first check, and how long for each answer of its
     *  service (whose server's answer can take long on a phone). In the background the app runs in front all along. */
    private static final long BIND_MS = 60000, FIRST_CHECK_MS = 60000, SILENT_MS = 90000;
    /** The same for a visit in front: an app not seen running behind it (suspended) shown again soon, one that runs given
     *  time to connect and ask. */
    private static final long IDLE_MS = 3000, SEEN_MS = 20000, FRONT_BIND_MS = 30000, FRONT_SILENT_MS = 30000;
    /** How long the Play Store is not started for the app's checks after the k-th visit in a row that failed or got no
     *  answer: a quarter of an hour, an hour, four hours, then a day; and not at all in the run where that happened. */
    private static final long[] HOLD_MS = { 15 * 60000L, 60 * 60000L, 4 * 3600000L, 24 * 3600000L };
    /** megler.h's MEGLER_BACKGROUND_*: what Native.backgroundApp is asked and answers. */
    private static final int BG_END = 0, BG_START = 1, BG_STATE = 2, BG_FAILED = -1;
    /** The flag (the app's own) that has the Play Store started in front for its checks, as Megler did before it started it in
     *  the background: for a diagnosis. */
    static final String FOREGROUND_FLAG = "play-licensing-foreground";

    private static Handler sHandler;
    /** A thread of the relay's own, in either process: the app's main thread may be busy (a game's start), and the Play
     *  Store's service blocks its caller while the Play Store's libraries load ("should not be called on the main thread"). */
    private static synchronized Handler handler() {
        if (sHandler == null) {
            HandlerThread t = new HandlerThread("MeglerPlayLicensing");
            t.start();
            sHandler = new Handler(t.getLooper());
        }
        return sHandler;
    }

    private static File dir(String app) {
        File f = PlaySplits.folder(app);
        return f == null ? null : new File(f, "licensing");
    }

    private static File file(File dir, int visit, String kind) { return new File(dir, visit + "." + kind); }

    /** The files of the visits before `visit`, and those of `visit` itself -- all, or all but its request: what they held
     *  is given, or will never be. */
    private static void forget(File dir, int visit, boolean all) {
        String[] names = dir.list();
        if (names != null) for (String name : names) {
            int dot = name.indexOf('.');
            int n;
            try { n = Integer.parseInt(dot > 0 ? name.substring(0, dot) : name); } catch (NumberFormatException e) { continue; }
            if (n < visit || (n == visit && (all || !name.endsWith(".request")))) new File(dir, name).delete();
        }
    }

    private static JSONObject line(String key, Object value) {
        try { return new JSONObject().put(key, value); } catch (JSONException e) { throw new IllegalStateException(e); }
    }

    // ---- the app's side: the stand-in for the Play Store's licensing service

    /** A check the app made: its listener, and the line that asks it. */
    private static final class Ask {
        final int id;
        final boolean v2;
        final IBinder listener;
        final JSONObject line;
        int visit, quiet;
        long at;
        Ask(int id, boolean v2, IBinder listener, JSONObject line) { this.id = id; this.v2 = v2; this.listener = listener; this.line = line; }
    }

    private static final int NONE = 0, ASKED = 1, BOUND = 2, RELEASED = 3;
    /** The latest visit of this process, what is known of it, how far its events were read, and the looks with nothing new. */
    private static int sVisit, sState = NONE, sAt, sQuiet;
    /** The app's word that it runs was written for this visit; the connections waiting for it were told without the Play
     *  Store's word (it did not come in time), and the checks wait in the visit for a Play Store that may yet come. */
    private static boolean sSeen, sLate;
    /** The Play Store cannot be had (it could not be started, or has no licensing service): the binds that follow fail. */
    private static String sDead;
    /** The latest visit was started in the background (the Play Store's package started out of sight), not in front (the
     *  flag); when it was started (uptime), how many looks it has waited for the Play Store to be ready, how many checks of it
     *  were written and how many answered; and whether its connection was let go of. */
    private static boolean sBackground, sLetGo = true;
    private static long sVisitAt;
    private static int sReadyLooks, sWritten, sGiven;
    /** Why the Play Store is not started for this app's checks in this run (a visit that failed or got no answer), or null. */
    private static String sHeldRun;
    private static int sAsked;
    private static boolean sTicking;
    private static ComponentName sName = new ComponentName(GooglePackages.VENDING, LICENSING_SERVICE);
    private static final ArrayList<ServiceConnection> sWaiting = new ArrayList<>();
    private static final HashSet<ServiceConnection> sConnected = new HashSet<>();
    private static final HashMap<Integer, Ask> sAsks = new HashMap<>();

    /**
     * megler.Services.bind: null when the intent is no bind of the Play Store's licensing service, or this is the Play Store,
     * whose own service that is; else what bindService answers. A connection is told on the main thread once the Play
     * Store's service is bound.
     */
    static Boolean bind(Context from, Intent i, ServiceConnection conn) {
        if (i == null || conn == null || !ACTION.equals(i.getAction())) return null;
        String pkg = i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
        if (!GooglePackages.VENDING.equals(pkg) || GooglePackages.VENDING.equals(Native.packageName())) return null;
        PhoneApps.App store = PhoneApps.find(GooglePackages.VENDING);
        PhoneApps.Service s = store != null ? PhoneApps.service(store, i) : null;
        if (s == null || !s.enabled) {
            Log.i(TAG, "the app binds the Play Store's licensing service: " + (store == null ? "the phone has no Play Store" : s == null
                       ? "the Play Store has no such service" : "its service is disabled") + "; the bind fails, as it does on Android then");
            return false;
        }
        // (Android's activity manager refuses the bind of a service whose permission the caller does not hold, and LVL then
        // tells the app ERROR_MISSING_PERMISSION.)
        if (s.permission != null && !Manifest.permissions.contains(s.permission))
            throw new SecurityException("Not allowed to bind to service " + i + ": the app does not ask for " + s.permission);
        final String app = Native.packageName();
        final File dir = dir(app);
        synchronized (PlayLicensing.class) {
            if (s.name != null) sName = new ComponentName(GooglePackages.VENDING, s.name);
            if (sDead != null) {
                Log.i(TAG, "the app binds the Play Store's licensing service: the bind fails, as before (" + sDead + ")");
                return false;
            }
            if (sConnected.contains(conn) || sWaiting.contains(conn)) return true;
            if (dir == null || !(dir.isDirectory() || dir.mkdirs())) {
                Log.w(TAG, "the app binds the Play Store's licensing service: there is no folder to pass its checks in; the bind fails");
                return false;
            }
            refresh(dir);
            if (sState == BOUND) {
                Log.i(TAG, "the app binds the Play Store's licensing service, which the Play Store has bound for visit " + sVisit + ": connected");
                connect(conn);
                return true;
            }
            // A visit that failed or got no answer holds the next ones back: the bind fails, as on a phone whose Play Store
            // cannot be reached (LVL: RETRY), and nothing is started.
            if (sState != ASKED) {
                String held = held(dir);
                if (held != null) {
                    Log.i(TAG, "the app binds the Play Store's licensing service: the bind fails, " + held);
                    return false;
                }
            }
            // (a visit that cannot be made fails this bind: its connection is never told, as on Android when bindService
            // answers false -- the connections waiting before are told of the stand-in, as dead() tells them)
            if ((sState != ASKED || sLate) && !visit(dir, app, "a bind")) return false;
            sWaiting.add(conn);
            tick();
        }
        return true;
    }

    /** megler.Services.unbind: whether the connection was one of these. */
    static boolean unbind(ServiceConnection conn) {
        synchronized (PlayLicensing.class) {
            return sConnected.remove(conn) | sWaiting.remove(conn);
        }
    }

    /** The connection told of the stand-in, on the main thread, as Android tells it. Called with the class's lock held. */
    private static void connect(final ServiceConnection conn) {
        sConnected.add(conn);
        final ComponentName name = sName;
        new Handler(Looper.getMainLooper()).post(() -> {
            synchronized (PlayLicensing.class) { if (!sConnected.contains(conn)) return; }
            conn.onServiceConnected(name, STAND_IN);
        });
    }

    /** A new visit: its request written, older visits' files gone, and the Play Store asked for. False when it cannot be
     *  started: the Play Store is not to be had (dead). Called with the class's lock held. */
    private static boolean visit(File dir, String app, String why) {
        int n = Math.max(PlaySplits.latest(dir), sVisit) + 1;
        Manifest.read();
        forget(dir, n, true);
        letGo();
        // In the background, as Android starts the Play Store's process for a service an app binds: its package started out of
        // sight (an app service connection, megler_system_host.background_app), the app staying in front. In front only
        // under the app's flag, as before.
        final boolean background = !Native.flag(FOREGROUND_FLAG);
        JSONObject request = line("app", app);
        try {
            request.put("version", Manifest.versionCode);
            request.put("background", background);
        } catch (JSONException e) { }
        if (!PlaySplits.write(file(dir, n, "request"), request.toString())) {
            dead("the visit could not be written for the Play Store");
            return false;
        }
        sVisit = n;
        sState = ASKED;
        sAt = 0;
        sQuiet = 0;
        sSeen = false;
        sLate = false;
        sBackground = background;
        sVisitAt = SystemClock.uptimeMillis();
        sReadyLooks = 0;
        sWritten = 0;
        sGiven = 0;
        if (!background) {
            Log.i(TAG, "visit " + n + " (" + why + "): the Play Store is started in front to bind its licensing service for the app (the flag " + FOREGROUND_FLAG + ")");
            if (!Native.launchApp(GooglePackages.VENDING, MARKER + app)) {
                dead("the Play Store could not be started");
                return false;
            }
            return true;
        }
        Log.i(TAG, "visit " + n + " (" + why + "): the Play Store is started in the background to bind its licensing service for the app");
        if (Native.backgroundApp(GooglePackages.VENDING, MARKER + app, BG_START) == 0) {
            dead("the Play Store could not be started in the background");
            return false;
        }
        // (a start the shell took is let go of at the visit's end; one it refused has nothing to let go of)
        sLetGo = false;
        return true;
    }

    /** The Play Store's package started in the background for the latest visit let go of: its process ends. Called with the
     *  class's lock held. */
    private static void letGo() {
        if (sLetGo) return;
        sLetGo = true;
        Native.backgroundApp(GooglePackages.VENDING, MARKER + Native.packageName(), BG_END);
    }

    /** The Play Store is not to be had: connections waiting are told of the stand-in, whose checks then go nowhere and end
     *  as LVL ends one that is not answered; the binds after fail, in this run and for a while after (held). Called with the
     *  class's lock held. */
    private static void dead(String why) {
        sDead = why;
        sState = NONE;
        Log.i(TAG, "visit " + sVisit + " is lost: " + why + "; the app's checks are not passed on");
        for (ServiceConnection c : sWaiting) connect(c);
        sWaiting.clear();
        for (Ask a : sAsks.values()) Log.i(TAG, "check " + a.id + " is not answered: " + why);
        sAsks.clear();
        letGo();
        failed(dir(Native.packageName()), why);
    }

    // ---- the app's side: when the Play Store is not started for its checks (held), as megler.PlaySplits holds its requests

    /** The file of the holds, in the app's licensing folder: {"version": .., "failures": k, "at": ms, "why": ..}. */
    private static final String HOLDS = "holds";

    private static String minutes(long ms) {
        return Math.max(1, (ms + 59999) / 60000) + " min";
    }

    /** Why the Play Store is not started for a check now, or null. */
    private static String held(File dir) {
        if (sHeldRun != null) return "the Play Store is not started for the app's checks again in this run: " + sHeldRun;
        if (dir == null) return null;
        try {
            JSONObject o = new JSONObject(String.valueOf(PlaySplits.read(new File(dir, HOLDS))));
            Manifest.read();
            if (o.optLong("version", -1) != Manifest.versionCode) return null;
            int k = Math.max(1, o.optInt("failures", 1));
            long now = System.currentTimeMillis(), at = o.optLong("at"), until = at + HOLD_MS[Math.min(k, HOLD_MS.length) - 1];
            // (a clock put back does not hold it longer)
            if (now >= until || at > now + 60000) return null;
            return "the Play Store is not started for the app's checks for " + minutes(until - now) + " more (" + k + " visit" + (k == 1 ? "" : "s in a row")
                   + " that failed or got no answer, the last " + minutes(now - at) + " ago: " + o.optString("why") + ")";
        } catch (JSONException e) {
            return null;
        }
    }

    /** A visit that failed or got no answer: the next ones held back (held). */
    private static void failed(File dir, String why) {
        if (sHeldRun != null) return;
        sHeldRun = why;
        int k = 1;
        if (dir != null) try {
            File f = new File(dir, HOLDS);
            Manifest.read();
            if (f.isFile()) {
                JSONObject o = new JSONObject(String.valueOf(PlaySplits.read(f)));
                if (o.optLong("version", -1) == Manifest.versionCode) k = o.optInt("failures", 0) + 1;
            }
            PlaySplits.write(f, new JSONObject().put("version", Manifest.versionCode).put("failures", k).put("at", System.currentTimeMillis()).put("why", why).toString());
        } catch (JSONException e) { }
        Log.i(TAG, "the Play Store is not started for the app's checks again in this run, nor for " + minutes(HOLD_MS[Math.min(k, HOLD_MS.length) - 1])
                   + " after (" + k + " in a row): " + why);
    }

    /** A visit whose checks the Play Store answered: its holds let go. */
    private static void succeeded(File dir) {
        if (dir != null && new File(dir, HOLDS).delete()) Log.i(TAG, "the Play Store answered the app's checks: its holds are let go");
    }

    /** What the Play Store said of the latest visit since the last look; true when it said anything. Called with the class's
     *  lock held; the answers are given to the listeners from the relay's thread, after. */
    private static boolean refresh(File dir) {
        if (sVisit == 0 || dir == null || sDead != null) return false;
        ArrayList<JSONObject> all = PlaySplits.events(file(dir, sVisit, "events"));
        boolean news = sAt < all.size();
        boolean released = false;
        for (int i = sAt; i < all.size(); i++) released |= all.get(i).has("released");
        for (; sAt < all.size(); sAt++) {
            JSONObject e = all.get(sAt);
            if (e.has("taken") && sState == ASKED)
                Log.i(TAG, "visit " + sVisit + " is taken up by the Play Store, " + (SystemClock.uptimeMillis() - sVisitAt) + " ms after it was started");
            if (e.has("bound") && sState == ASKED) {
                sState = BOUND;
                Log.i(TAG, "visit " + sVisit + ": the Play Store's licensing service is bound, " + (SystemClock.uptimeMillis() - sVisitAt)
                           + " ms after the Play Store was started; " + sWaiting.size() + " connections told");
                for (ServiceConnection c : sWaiting) connect(c);
                sWaiting.clear();
                // (the app's word that it runs while the Play Store is in front, which then waits for its checks)
                if (!released && !sSeen) {
                    sSeen = true;
                    PlaySplits.append(file(dir, sVisit, "asks"), line("seen", true));
                }
            }
            if (e.has("answer")) give(e);
            if (e.has("released")) {
                sState = RELEASED;
                Log.i(TAG, "visit " + sVisit + " is over: the Play Store let it go, " + (SystemClock.uptimeMillis() - sVisitAt) + " ms after it was started ("
                           + sGiven + " of " + sWritten + " checks answered)");
                letGo();
                // A visit whose checks got no answer holds the next ones back; one with an answer lets the holds go.
                if (sGiven > 0) succeeded(dir);
                else if (sWritten > 0) failed(dir, "visit " + sVisit + " got no answer to its " + sWritten + " check" + (sWritten == 1 ? "" : "s"));
            }
            if (e.has("lost") && !e.has("answer")) {
                dead("the Play Store said: " + e.optString("lost"));
                return true;
            }
        }
        if (sState == RELEASED) {
            // Checks the Play Store did not read before it let the visit go (made as it did): asked in a visit of their own.
            ArrayList<Ask> left = new ArrayList<>();
            for (Ask a : sAsks.values()) if (a.visit == sVisit) left.add(a);
            String held = !sWaiting.isEmpty() || !left.isEmpty() ? held(dir) : null;
            if (held != null) {
                // (held back: the connections told of the stand-in, whose checks go nowhere, as LVL's that are not answered)
                Log.i(TAG, "visit " + sVisit + " is over, and no new one is made: " + held);
                for (ServiceConnection c : sWaiting) connect(c);
                sWaiting.clear();
                for (Ask a : left) {
                    Log.i(TAG, "check " + a.id + " is not answered: " + held);
                    sAsks.remove(a.id);
                }
            } else if (!sWaiting.isEmpty() || !left.isEmpty()) {
                if (visit(dir, Native.packageName(), left.isEmpty() ? "a bind" : left.size() + " checks the visit before did not take"))
                    for (Ask a : left) put(dir, a);
            } else if (news) {
                forget(dir, sVisit, false);
            }
        }
        return news;
    }

    /** A check's line in the latest visit's asks. Called with the class's lock held. */
    private static void put(File dir, Ask a) {
        a.visit = sVisit;
        a.quiet = 0;
        a.at = SystemClock.uptimeMillis();
        sWritten++;
        if (!PlaySplits.append(file(dir, sVisit, "asks"), a.line)) Log.w(TAG, "check " + a.id + " could not be written for the Play Store");
    }

    /** An answer of the Play Store's service to the check it is for: given to that check's listener as the service gave it,
     *  from the relay's thread (as a binder thread of the app's would). Called with the class's lock held. */
    private static void give(JSONObject e) {
        final int id = e.optInt("answer");
        final Ask a = sAsks.remove(id);
        if (a == null) return;
        if (e.has("lost")) {
            Log.i(TAG, "check " + id + " is not answered: " + e.optString("lost"));
            return;
        }
        final Parcel p = Parcel.obtain();
        final int code = e.optInt("code");
        try {
            if (a.v2) {
                Bundle b = e.has("bundle") ? PlaySplits.bundle(e.getJSONObject("bundle")) : null;
                p.writeInterfaceToken(LISTENER_V2);
                p.writeInt(code);
                if (b != null) {
                    p.writeInt(1);
                    b.writeToParcel(p, 0);
                } else p.writeInt(0);
            } else {
                p.writeInterfaceToken(LISTENER);
                p.writeInt(code);
                p.writeString(e.has("signedData") ? e.getString("signedData") : null);
                p.writeString(e.has("signature") ? e.getString("signature") : null);
            }
        } catch (JSONException | RuntimeException x) {
            Log.w(TAG, "check " + id + ": the answer cannot be read: " + x);
            p.recycle();
            return;
        }
        if (a.visit == sVisit) sGiven++;
        Log.i(TAG, "check " + id + (a.v2 ? " (the second version)" : "") + ": the Play Store's licensing service answers " + code + "; given to the app's listener ("
                   + (SystemClock.uptimeMillis() - a.at) + " ms after the check was written for the Play Store)");
        handler().post(() -> {
            try {
                a.listener.transact(VERIFY_LICENSE, p, null, IBinder.FLAG_ONEWAY);
            } catch (RemoteException | RuntimeException x) {
                Log.w(TAG, "check " + id + ": the app's listener threw " + x);
            } finally {
                p.recycle();
            }
        });
    }

    /** The look at the Play Store's lines, every TICK_MS of the app's running time while anything waits for them. Called
     *  with the class's lock held. */
    private static void tick() {
        if (sTicking) return;
        sTicking = true;
        handler().postDelayed(PlayLicensing::look, TICK_MS);
    }

    private static void look() {
        synchronized (PlayLicensing.class) {
            sTicking = false;
            File dir = dir(Native.packageName());
            boolean news = refresh(dir);
            sQuiet = news ? 0 : sQuiet + 1;
            if (sBackground && !sLetGo && sDead == null && (sState == ASKED || sState == BOUND)) {
                // The Play Store started in the background: given up when Windows could not start it or its process went (the
                // connection lost), or when it was not ready in READY_TICKS of the app's running time.
                int state = Native.backgroundApp(GooglePackages.VENDING, MARKER + Native.packageName(), BG_STATE);
                long ms = SystemClock.uptimeMillis() - sVisitAt;
                if (state == BG_FAILED) dead("the Play Store started in the background is not to be had (" + ms + " ms after it was started; the shell's log says why)");
                else if (sState == ASKED && ++sReadyLooks > READY_TICKS)
                    dead("the Play Store started in the background " + (sAt == 0 ? "did not take the visit up" : "did not bind its licensing service") + " in "
                         + READY_TICKS * TICK_MS / 1000 + " s of the app's running time (" + ms + " ms)");
            }
            if (sState == ASKED && !sBackground && !sLate && sQuiet > (sAt == 0 ? TAKEN_TICKS : BOUND_TICKS)) {
                // Not yet: the connections are told now, and their checks wait in the visit for a Play Store that may yet come
                // (or end as LVL ends a check that is not answered). A bind after this asks for the Play Store again.
                sLate = true;
                Log.i(TAG, "visit " + sVisit + ": the Play Store " + (sAt == 0 ? "did not take it up" : "did not bind its licensing service")
                           + " in time; " + sWaiting.size() + " connections told without it");
                for (ServiceConnection c : sWaiting) connect(c);
                sWaiting.clear();
            }
            for (Iterator<Ask> it = sAsks.values().iterator(); it.hasNext(); ) {
                Ask a = it.next();
                if (++a.quiet <= ANSWER_TICKS) continue;
                Log.i(TAG, "check " + a.id + " is not answered: the Play Store said nothing of it");
                it.remove();
            }
            // (and, in the background, until the visit's connection is let go of: its loss is a visit lost)
            if ((sState == ASKED && !sLate) || !sWaiting.isEmpty() || !sAsks.isEmpty() || (sBackground && !sLetGo && sDead == null)) tick();
        }
    }

    private static final IBinder STAND_IN = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != CHECK_LICENSE && code != CHECK_LICENSE_V2) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(ACTION);
            try {
                JSONObject line = new JSONObject();
                IBinder listener;
                if (code == CHECK_LICENSE) {
                    line.put("nonce", data.readLong());
                    String pkg = data.readString();
                    if (pkg != null) line.put("package", pkg);
                    listener = data.readStrongBinder();
                } else {
                    String pkg = data.readString();
                    if (pkg != null) line.put("package", pkg);
                    listener = data.readStrongBinder();
                    if (data.readInt() != 0) line.put("extras", PlaySplits.json(Bundle.CREATOR.createFromParcel(data)));
                    line.put("v2", true);
                }
                check(code == CHECK_LICENSE_V2, listener, line);
            } catch (JSONException e) {
                Log.w(TAG, "a check could not be written for the Play Store: " + e);
            }
            return true;
        }
    };

    /** One check of the app's: written for the Play Store, in the visit open now or in a new one; its answer followed. */
    private static void check(boolean v2, IBinder listener, JSONObject line) throws JSONException {
        String app = Native.packageName();
        File dir = dir(app);
        synchronized (PlayLicensing.class) {
            int id = ++sAsked;
            line.put("check", id);
            if (listener == null) {
                Log.i(TAG, "check " + id + " has no listener: nothing to pass");
                return;
            }
            if (sDead != null || dir == null) {
                Log.i(TAG, "check " + id + " is not passed: " + (sDead != null ? sDead : "there is no folder to pass it in") + "; the app's own wait ends it");
                return;
            }
            refresh(dir);
            if (sDead != null) {
                Log.i(TAG, "check " + id + " is not passed: " + sDead + "; the app's own wait ends it");
                return;
            }
            Ask a = new Ask(id, v2, listener, line);
            if (sState == RELEASED || sState == NONE) {
                String held = held(dir);
                if (held != null) {
                    Log.i(TAG, "check " + id + " is not passed: " + held + "; the app's own wait ends it");
                    return;
                }
                if (!visit(dir, app, "check " + id)) return;
            }
            sAsks.put(id, a);
            put(dir, a);
            Log.i(TAG, "check " + id + (v2 ? " (the second version)" : "") + " is written for visit " + sVisit + (sState == BOUND ? ", whose Play Store is up" : ""));
            tick();
        }
    }

    // ---- the Play Store's side

    /** A visit being served: the app, its uid, the files, what was read and passed, and the checks not yet answered. */
    private static final class Served {
        final String app;
        final int uid, visit;
        final File asks, events;
        /** Started in the background for the visit (the app in front all along: it is not shown again at the end). */
        final boolean background;
        final long taken = SystemClock.uptimeMillis();
        long bound, firstCheck;
        int at, passed, answered;
        boolean seen, over;
        final HashMap<Integer, Long> open = new HashMap<>();
        Served(String app, int uid, File dir, int visit, boolean background) {
            this.app = app; this.uid = uid; this.visit = visit; this.background = background;
            asks = file(dir, visit, "asks");
            events = file(dir, visit, "events");
        }
    }
    /** The visits open, by the app's package: one of an app at a time, its latest. (The handler's thread; what the recorders
     *  change, under the class's lock.) */
    private static final HashMap<String, Served> sServed = new HashMap<>();
    private static IBinder sService;
    private static boolean sBinding, sServing;
    /** Every line of the Play Store's side is written here, in the order it was given -- an answer before the end that
     *  follows it -- off the service's threads. */
    private static final java.util.concurrent.ExecutorService WRITER = java.util.concurrent.Executors.newSingleThreadExecutor();

    private static void say(final Served s, final JSONObject e) {
        WRITER.execute(() -> PlaySplits.append(s.events, e));
    }

    /**
     * AppRunner.startRequested: whether `cls` is no activity but the word that an app binds the Play Store's licensing service
     * (MARKER and its package) -- taken up here, in the Play Store; any other app has nothing to do with it.
     */
    public static boolean requested(String cls) {
        if (cls == null || !cls.startsWith(MARKER)) return false;
        final String app = cls.substring(MARKER.length());
        if (!GooglePackages.VENDING.equals(Native.packageName())) {
            Log.w(TAG, "asked to take up " + app + "'s licence checks, which only the Play Store can");
            return true;
        }
        handler().post(() -> take(app));
        return true;
    }

    private static void take(String app) {
        File dir = dir(app);
        PhoneApps.App asking = PlaySplits.named(app) ? PhoneApps.find(app) : null;
        int n = dir != null && dir.isDirectory() ? PlaySplits.latest(dir) : 0;
        if (asking == null || n == 0) {
            Log.w(TAG, "asked to take up the licence checks of " + app + ", " + (asking == null ? "which is no app the phone has" : "which has no visit"));
            return;
        }
        Served old;
        synchronized (PlayLicensing.class) { old = sServed.get(app); }
        if (old != null && old.visit == n && !old.over) {
            Log.i(TAG, "visit " + n + " of " + app + " is open here already");
            return;
        }
        for (JSONObject e : PlaySplits.events(file(dir, n, "events"))) {
            if (e.has("released") || (e.has("lost") && !e.has("answer"))) {
                Log.i(TAG, "visit " + n + " of " + app + " has ended already; nothing to take up");
                return;
            }
        }
        boolean background = false;
        try { background = new JSONObject(String.valueOf(PlaySplits.read(file(dir, n, "request")))).optBoolean("background"); } catch (JSONException e) { }
        final Served s = new Served(app, asking.uid, dir, n, background);
        synchronized (PlayLicensing.class) {
            if (old != null) old.over = true;
            sServed.put(app, s);
        }
        say(s, line("taken", true));
        Log.i(TAG, "visit " + n + " of " + app + " is taken up" + (background ? " in the background" : "") + ": its checks go to the Play Store's licensing service as the app's calls");
        if (sService != null) bound(s);
        else if (!sBinding) bindOwn();
        serve();
    }

    /** The Play Store's own licensing service, bound in this process as any app's own service is (megler.Services). */
    private static void bindOwn() {
        Context context = AppRunner.application();
        sBinding = context != null && context.bindService(new Intent(ACTION).setPackage(GooglePackages.VENDING), new ServiceConnection() {
            @Override public void onServiceConnected(ComponentName name, IBinder service) {
                handler().post(() -> {
                    sService = service;
                    sBinding = false;
                    ArrayList<Served> open;
                    synchronized (PlayLicensing.class) { open = new ArrayList<>(sServed.values()); }
                    for (Served o : open) if (!o.over && o.bound == 0) bound(o);
                });
            }
            @Override public void onServiceDisconnected(ComponentName name) {
                handler().post(() -> sService = null);
            }
        }, Context.BIND_AUTO_CREATE);
        if (sBinding) return;
        ArrayList<Served> open;
        synchronized (PlayLicensing.class) { open = new ArrayList<>(sServed.values()); }
        for (Served o : open) end(o, "lost", "this Play Store has no licensing service to bind");
    }

    private static void bound(Served s) {
        s.bound = SystemClock.uptimeMillis();
        say(s, line("bound", true));
        Log.i(TAG, "visit " + s.visit + " of " + s.app + ": the licensing service is bound; the app's checks are waited for (bound " + (s.bound - s.taken)
                   + " ms after the visit was taken up)");
    }

    /** The open visits looked at, every TICK_MS while there are any (the handler's thread). */
    private static void serve() {
        if (sServing) return;
        sServing = true;
        handler().postDelayed(PlayLicensing::serving, TICK_MS);
    }

    private static void serving() {
        sServing = false;
        long now = SystemClock.uptimeMillis();
        ArrayList<Served> open;
        synchronized (PlayLicensing.class) { open = new ArrayList<>(sServed.values()); }
        for (Served s : open) {
            if (s.over) continue;
            final long bindMs = s.background ? BIND_MS : FRONT_BIND_MS, silentMs = s.background ? SILENT_MS : FRONT_SILENT_MS;
            if (s.bound == 0) {
                if (now - s.taken > bindMs) {
                    // (and the next visit binds it anew)
                    sBinding = false;
                    end(s, "lost", "the Play Store's licensing service was not bound in " + bindMs / 1000 + " s");
                }
                continue;
            }
            ArrayList<JSONObject> asks = PlaySplits.events(s.asks);
            for (; s.at < asks.size() && !s.over; s.at++) {
                JSONObject a = asks.get(s.at);
                if (a.has("seen") && !s.seen) {
                    s.seen = true;
                    Log.i(TAG, "visit " + s.visit + " of " + s.app + ": the app runs behind the Play Store; its checks are waited for");
                }
                if (a.has("check")) {
                    if (s.firstCheck == 0) {
                        s.firstCheck = now;
                        Log.i(TAG, "visit " + s.visit + " of " + s.app + ": the app's first check came " + (now - s.bound) + " ms after the service was bound");
                    }
                    pass(s, a);
                }
            }
            boolean waiting;
            synchronized (PlayLicensing.class) {
                for (Iterator<java.util.Map.Entry<Integer, Long>> it = s.open.entrySet().iterator(); it.hasNext(); ) {
                    java.util.Map.Entry<Integer, Long> o = it.next();
                    if (now - o.getValue() <= silentMs) continue;
                    it.remove();
                    say(s, answerLost(o.getKey(), "the Play Store's licensing service did not answer in " + silentMs / 1000 + " s"));
                    Log.i(TAG, "visit " + s.visit + " of " + s.app + ": check " + o.getKey() + " was not answered in " + silentMs / 1000 + " s");
                }
                waiting = !s.open.isEmpty();
            }
            if (waiting) continue;
            if (s.passed > 0) end(s, "released", "every check passed is answered");
            else if (s.background && now - s.bound > FIRST_CHECK_MS) end(s, "released", "the app asked nothing in " + FIRST_CHECK_MS / 1000 + " s");
            else if (!s.background && now - s.bound > (s.seen ? SEEN_MS : IDLE_MS))
                end(s, "released", s.seen ? "the app asked nothing" : "the app does not run behind the Play Store: it asks once it is shown");
        }
        synchronized (PlayLicensing.class) {
            for (Served s : sServed.values()) if (!s.over) { serve(); return; }
        }
    }

    /** A check, as LVL's proxy (or PairIP's, the second version) writes it, to the Play Store's service as a call of the app's,
     *  on this thread -- which the service blocks while it looks the app up. */
    private static void pass(Served s, JSONObject ask) {
        int id = ask.optInt("check");
        boolean v2 = ask.optBoolean("v2");
        IBinder service = sService;
        if (service == null) {
            say(s, answerLost(id, "the Play Store's licensing service is not bound"));
            return;
        }
        Parcel p = Parcel.obtain();
        try {
            Bundle extras = ask.has("extras") ? PlaySplits.bundle(ask.getJSONObject("extras")) : null;
            p.writeInterfaceToken(ACTION);
            if (!v2) {
                p.writeLong(ask.getLong("nonce"));
                p.writeString(ask.has("package") ? ask.getString("package") : null);
                p.writeStrongBinder(new Recorder(s, id, false));
            } else {
                p.writeString(ask.has("package") ? ask.getString("package") : null);
                p.writeStrongBinder(new Recorder(s, id, true));
                if (extras != null) {
                    p.writeInt(1);
                    extras.writeToParcel(p, 0);
                } else p.writeInt(0);
            }
            synchronized (PlayLicensing.class) {
                s.open.put(id, SystemClock.uptimeMillis());
                s.passed++;
                say(s, line("passed", id));
            }
            Log.i(TAG, "visit " + s.visit + " of " + s.app + ": check " + id + (v2 ? " (the second version)" : "") + " passed to the licensing service as the app's call");
            // The service asks whose call this is before anything else, on the calling thread (Binder.getCallingUid, and the
            // packages of that uid): the app's, as Binder would tell it on Android.
            Binder.meglerCallingUid(s.uid);
            try {
                service.transact(v2 ? CHECK_LICENSE_V2 : CHECK_LICENSE, p, null, IBinder.FLAG_ONEWAY);
            } finally {
                Binder.meglerCallingUid(-1);
            }
        } catch (JSONException | RemoteException | RuntimeException e) {
            // (an answer the service gave before it threw is the one the app gets: the line after it is no answer's)
            synchronized (PlayLicensing.class) {
                s.open.remove(id);
                say(s, answerLost(id, "the check could not be given to the Play Store's licensing service: " + e));
            }
            Log.w(TAG, "visit " + s.visit + " of " + s.app + ": check " + id + " could not be given to the licensing service: " + e);
        } finally {
            p.recycle();
        }
    }

    private static JSONObject answerLost(int id, String why) {
        JSONObject e = line("answer", id);
        try { e.put("lost", why); } catch (JSONException x) { }
        return e;
    }

    /** The listener the Play Store's service is given for one check: its answer is a line of the visit's events. */
    private static final class Recorder extends Binder {
        final Served s;
        final int id;
        final boolean v2;
        Recorder(Served s, int id, boolean v2) { this.s = s; this.id = id; this.v2 = v2; }
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code != VERIFY_LICENSE) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(v2 ? LISTENER_V2 : LISTENER);
            final JSONObject e = line("answer", id);
            final int answer;
            try {
                e.put("code", answer = data.readInt());
                if (v2) {
                    e.put("v2", true);
                    if (data.readInt() != 0) e.put("bundle", PlaySplits.json(Bundle.CREATOR.createFromParcel(data)));
                } else {
                    String signedData = data.readString(), signature = data.readString();
                    if (signedData != null) e.put("signedData", signedData);
                    if (signature != null) e.put("signature", signature);
                }
            } catch (JSONException | RuntimeException x) {
                Log.w(TAG, "visit " + s.visit + " of " + s.app + ": the answer to check " + id + " could not be kept: " + x);
                return true;
            }
            synchronized (PlayLicensing.class) {
                // (one answer a check, and none once it was given up on)
                Long passedAt = s.open.remove(id);
                if (passedAt == null) return true;
                s.answered++;
                say(s, e);
                Log.i(TAG, "visit " + s.visit + " of " + s.app + ": check " + id + " answered " + answer + " by the licensing service, "
                           + (SystemClock.uptimeMillis() - passedAt) + " ms after it was passed");
            }
            return true;
        }
    }

    /** The visit ends ("released", or "lost" when the Play Store has no service for it): said in its events, after what was
     *  said before it, and the app shown again. */
    private static void end(final Served s, final String how, final String why) {
        synchronized (PlayLicensing.class) {
            if (s.over) return;
            s.over = true;
            if (sServed.get(s.app) == s) sServed.remove(s.app);
            say(s, line(how, how.equals("lost") ? (Object) why : (Object) Boolean.TRUE));
        }
        WRITER.execute(() -> {
            long ms = SystemClock.uptimeMillis() - s.taken;
            if (s.background) {
                // (the app is in front all along; the shell ends this process once the app lets the connection go)
                Log.i(TAG, "visit " + s.visit + " of " + s.app + " is over (" + why + "), " + ms + " ms after it was taken up, " + s.answered + " of " + s.passed
                           + " checks answered: the app, in front, reads it; this process waits to be let go of");
                return;
            }
            Log.i(TAG, "visit " + s.visit + " of " + s.app + " is over (" + why + "), " + ms + " ms after it was taken up: the app is shown again");
            Native.launchApp(s.app, null);
        });
    }
}
