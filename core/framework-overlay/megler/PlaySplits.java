// Megler: Play Feature Delivery -- an app's requests for its on-demand feature modules, passed to the Play Store the phone has
// (docs/PLAY-FEATURE-DELIVERY.md). TikTok Lite from Google Play is a small base whose real app is in such modules: its Play
// Core library binds the Play Store's split install service at the first start and asks for them, and with the bind refused
// (another package's service) every request failed and the app never left its first screen.
//
// On Android the app and the Play Store are two processes and Binder is between them. Here they are two processes too, of
// which Windows 10 Mobile runs the one in front, and what they share is a folder (/data/megler-play-splits, which the core
// mounts for every app: mg_run_files). So the service the app binds is a stand-in in its own process, which speaks
// ISplitInstallService as the Play Store's does:
//
//  - the app's side (the stand-in). startInstall is written as a request into <the folder>/<app's package>/<n>.request, and the
//    shell is asked to start the Play Store with it (Native.launchApp of com.android.vending and MARKER + the app's package,
//    which AppRunner.startRequested hands back to requested() there). The stand-in then reads <n>.events as it grows and gives
//    the app each line as the Play Store's service would have: a call of its ISplitInstallServiceCallback, or the session
//    state broadcast Play Core listens for. With no Play Store among the phone's apps the app hears PLAY_STORE_NOT_FOUND at
//    once; with one that takes no request, or says nothing more, SERVICE_DIED -- after so much of the app's own running time,
//    for the app is not run while the Play Store is in front. A request asked again (the app started anew: the phone may end
//    it while the Play Store works) is answered from the events kept, as the Play Store tells an app again of a session it
//    asks for twice -- while what they say is still so: the app of the same version, with the modules installed among its
//    splits. Modules the app runs with already are answered INSTALLED as the Play Store answers a request with nothing to
//    do, and after a request the Play Store failed or did not take it is not started again in that run of the app, nor for
//    a while after (held): each start brings it in front, and TikTok Lite had it come every twenty seconds (issue #76);
//  - the Play Store's side. In the Play Store's own process its real service is bound and given the request as Play Core's
//    proxy writes it, as a call of the app that asked: for that one call Binder.getCallingUid() is the app's uid, and while
//    the request is open the app is among the running processes, in front -- what Android would say of the app that asked
//    (it did ask from the front; it is behind only because the phone shows one app). The callback is a recorder, and the
//    session state broadcasts the Play Store sends to the app's package are taken at Broadcasts.send; each becomes a line
//    of <n>.events. Split files the Play Store offers by its FileProvider (SplitCompat's way: status DOWNLOADED with
//    split_file_intents) are copied to files/<session>/<split>.apk beside the events, and the app is given file: URIs of
//    them. The service's first answer (its onStartInstall, the session it made) has the shell show the app again, the Play
//    Store going on behind it as on Android the app never left the front; a request that ends before that -- an error, FAILED,
//    CANCELED, INSTALLED, or the files to take -- shows the app again at its end.
//
// The Play Store is started in the background for a request (megler_system_host.background_app: an app service connection
// to its package, which Windows runs with no window while the app stays in front; megler.PlayLicensing starts it so for an
// app's licence check), its relay taking the request up with no activity, and nothing is shown again: on Android the app
// never leaves the front. The connection is held until the app's last such request is over. What is said above of the
// Play Store in front and the app shown again is the flag play-splits-foreground's, kept for a diagnosis.
//
// Nothing the Play Store verifies with Google is touched: it sees the app's package, uid, version and certificates as it
// sees them of every app the phone has (megler.PhoneApps), and its own account, licence and downloads are its own.
package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.RemoteException;
import android.util.Log;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.TreeSet;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class PlaySplits {
    private PlaySplits() {}
    private static final String TAG = "MeglerPlaySplits";

    static final String ACTION = "com.google.android.play.core.splitinstall.BIND_SPLIT_INSTALL_SERVICE";
    private static final String SERVICE = "com.google.android.play.core.splitinstall.protocol.ISplitInstallService";
    private static final String CALLBACK = "com.google.android.play.core.splitinstall.protocol.ISplitInstallServiceCallback";
    private static final String UPDATE = "com.google.android.play.core.splitinstall.receiver.SplitInstallUpdateIntentService";
    /** What the shell is asked to start in the Play Store for an app's requests: this and the app's package. */
    public static final String MARKER = "megler.PlaySplits.";

    // ISplitInstallService's transactions, and its callback's.
    private static final int START_INSTALL = 2, CANCEL_INSTALL = 4, GET_SESSION_STATE = 5, GET_SESSION_STATES = 6, DEFERRED_UNINSTALL = 7,
                             DEFERRED_INSTALL = 8, DEFERRED_LANGUAGE_INSTALL = 13, DEFERRED_LANGUAGE_UNINSTALL = 14;
    private static final int ON_START_INSTALL = 2, ON_GET_SESSION = 5, ON_ERROR = 6, ON_GET_SESSION_STATES = 7, ON_LAST = 13;
    // SplitInstallErrorCode and SplitInstallSessionStatus.
    private static final int MODULE_UNAVAILABLE = -2, INVALID_REQUEST = -3, SESSION_NOT_FOUND = -4, API_NOT_AVAILABLE = -5, SERVICE_DIED = -9,
                             PLAY_STORE_NOT_FOUND = -14, INTERNAL_ERROR = -100;
    private static final int DOWNLOADED = 3, INSTALLED = 5, FAILED = 6, CANCELED = 7, REQUIRES_USER_CONFIRMATION = 8;

    /** How often the stand-in looks for new events, and how many looks with nothing new end a request: before the Play Store
     *  took it -- started in the background, 90 s, its cold start (megler.PlayLicensing's READY_TICKS); in front, under the
     *  flag, 20 s -- and after (two minutes). The looks are the app's own running time. */
    private static final int TICK_MS = 250, READY_TICKS = 360, TAKEN_TICKS = 80, QUIET_TICKS = 480;
    /** The flag (the app's own) that has the Play Store started in front for its requests, as Megler did before it started it
     *  in the background: for a diagnosis. */
    static final String FOREGROUND_FLAG = "play-splits-foreground";
    /** megler.h's MEGLER_BACKGROUND_*: what Native.backgroundApp is asked and answers. */
    private static final int BG_END = 0, BG_START = 1, BG_STATE = 2, BG_FAILED = -1;
    /** How long the Play Store's side waits for the first word of the Play Store's service, which says nothing at all to a
     *  call it refuses. */
    private static final int SILENT_MS = 40000;

    private static Handler sMain;
    private static Handler main() {
        if (sMain == null) sMain = new Handler(Looper.getMainLooper());
        return sMain;
    }

    // ---- the files both sides share (and megler.PlayLicensing's, in a folder `licensing` of each app's)

    /** A package's name as a folder's: nothing but what a package name has. */
    static boolean named(String s) {
        if (s == null || s.isEmpty() || s.length() > 200 || s.charAt(0) == '.' || s.contains("..")) return false;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (!(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '_' || c == '.')) return false;
        }
        return true;
    }

    /** The folder every app and the Play Store have in common for this (mg_run.c, PLAY_SPLITS_GUEST). */
    private static final String SHARED = "/data/megler-play-splits";

    /** The folder of `app`'s requests, or null where the shared folder is not there. */
    static File folder(String app) {
        File shared = new File(SHARED);
        return shared.isDirectory() && named(app) ? new File(shared, app) : null;
    }

    /** The number of the app's latest request, 0 with none. */
    static int latest(File dir) {
        int n = 0;
        String[] names = dir.list();
        if (names != null) for (String name : names) {
            if (!name.endsWith(".request")) continue;
            try { n = Math.max(n, Integer.parseInt(name.substring(0, name.length() - 8))); } catch (NumberFormatException e) { }
        }
        return n;
    }

    static String read(File f) {
        try (FileInputStream in = new FileInputStream(f)) {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        } catch (java.io.IOException e) {
            return null;
        }
    }

    /** A file written whole or not at all: the other process never reads half of it. */
    static boolean write(File f, String text) {
        File tmp = new File(f.getPath() + "." + android.os.Process.myPid() + ".new");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (java.io.IOException e) {
            tmp.delete();
            return false;
        }
        f.delete();
        return tmp.renameTo(f);
    }

    /** One more line of a request's events. */
    static synchronized boolean append(File events, JSONObject line) {
        try (FileOutputStream out = new FileOutputStream(events, true)) {
            out.write((line.toString() + "\n").getBytes(StandardCharsets.UTF_8));
            return true;
        } catch (java.io.IOException e) {
            Log.w(TAG, "an event could not be written: " + e);
            return false;
        }
    }

    /** A request's events so far, whole lines only (the last may be half written). */
    static ArrayList<JSONObject> events(File events) {
        ArrayList<JSONObject> all = new ArrayList<>();
        String text = events.isFile() ? read(events) : null;
        if (text == null) return all;
        int from = 0;
        for (int nl; (nl = text.indexOf('\n', from)) >= 0; from = nl + 1) {
            try { all.add(new JSONObject(text.substring(from, nl))); } catch (JSONException e) { Log.w(TAG, "an event that is not one: " + e); }
        }
        return all;
    }

    /** What ends a request: an error, a session FAILED, CANCELED or INSTALLED, one that waits for the user, or files to take. */
    private static boolean ends(JSONObject e) {
        if (e.has("lost")) return true;
        if (e.optInt("callback") == ON_ERROR) return true;
        JSONObject state = e.optJSONObject("state");
        if (state == null) return false;
        int status = number(state, "status");
        return status == INSTALLED || status == FAILED || status == CANCELED || status == REQUIRES_USER_CONFIRMATION || (status == DOWNLOADED && state.has("split_file_intents"));
    }

    /** Whether a request ended with the modules the app's: INSTALLED, or their files there to take. */
    private static boolean wentWell(JSONObject e) {
        JSONObject state = e.optJSONObject("state");
        if (state == null) return false;
        int status = number(state, "status");
        if (status == INSTALLED) return true;
        if (status != DOWNLOADED || !state.has("split_file_intents")) return false;
        try {
            JSONArray intents = state.getJSONArray("split_file_intents").getJSONArray(1);
            for (int i = 0; i < intents.length(); i++) {
                Uri data = Uri.parse(intents.getJSONArray(i).getJSONObject(1).optString("data"));
                if (!"file".equals(data.getScheme()) || !new File(data.getPath()).isFile()) return false;
            }
            return true;
        } catch (JSONException x) {
            return false;
        }
    }

    /** The error a request's end is a failure with: an error, or a session FAILED; 0 for any other end (cancelled, the user asked). */
    private static int failure(JSONObject e) {
        if (e == null) return 0;
        if (e.has("lost")) return e.optInt("lost", SERVICE_DIED);
        if (e.optInt("callback") == ON_ERROR) {
            JSONObject b = e.optJSONObject("bundle");
            int code = b != null ? number(b, "error_code") : 0;
            return code != 0 ? code : INTERNAL_ERROR;
        }
        JSONObject state = e.optJSONObject("state");
        if (state != null && number(state, "status") == FAILED) return number(state, "error_code") != 0 ? number(state, "error_code") : INTERNAL_ERROR;
        return 0;
    }

    /**
     * Why what a request that went well gave the app is the app's no longer, or null while it still is. The app is of another
     * version now: Google Play updated it, and with an update it installs the modules it knows the app has, and SplitCompat's
     * files of the version before are not this one's. Or a module the Play Store installed into the app (INSTALLED) is not
     * among the splits it runs with: it was installed again without it. TikTok Lite from Google Play was told INSTALLED of
     * df_edit_filter so at every start after Google Play had updated it without that module, and waited for it for ever
     * (issue #6, 0.1.0.734).
     */
    private static String gone(JSONObject request, JSONObject e) {
        Manifest.read();
        long then = request.optLong("version", -1);
        if (then >= 0 && then != Manifest.versionCode) return "the app was of version " + then + " then, and is of " + Manifest.versionCode + " now";
        JSONObject state = e.optJSONObject("state");
        if (state == null || number(state, "status") != INSTALLED) return null;
        // Session 0: the Play Store had nothing to do ("all modules already installed", or none it gives this phone), and it
        // says so again of the same modules for the same install of the app -- on Android at once and out of sight; here it
        // would be started in front each time (TikTok Lite asked so for df_record_filter and df_ttr at every start, issue
        // #76). An install of the app since (its APK of another time) may have changed what it has: asked anew then.
        if (number(state, "session_id") == 0 && files(state) == 0) {
            long installed = request.optLong("installed", -1);
            return installed < 0 || installed == installedAt() ? null : "the app was installed again since";
        }
        String[] have = android.content.pm.ApplicationInfo.self().splitNames;
        java.util.List<String> splits = have != null ? java.util.Arrays.asList(have) : new ArrayList<String>();
        JSONArray list = request.optJSONArray("list");
        if (list != null) for (int i = 0; i < list.length(); i++) {
            JSONObject b = list.optJSONObject(i);
            JSONArray module = b != null ? b.optJSONArray("module_name") : null;
            if (module != null && !splits.contains(module.optString(1)) && installed(module.optString(1)).isEmpty())
                return "the app has no module " + module.optString(1) + " among its splits";
        }
        return null;
    }

    /**
     * The files of a module's splits (split_<module>.apk and its config splits split_<module>.config.*.apk) in the folder of
     * splits beside the app's APK, by their split names: what a session of the Play Store has added to the app's package, if
     * this run of the app was started before it (the core gives an app the splits that are there at its start). The APK's
     * folder is the app's /data/app/<package>-1, the splits' folder in it the one named <its APK>.splits (mg_java.c, addSplit).
     */
    static java.util.TreeMap<String, File> installed(String module) {
        java.util.TreeMap<String, File> found = new java.util.TreeMap<>();
        File base = new File(Native.apkPath()).getParentFile();
        File[] dirs = base != null ? base.listFiles((d, name) -> name.endsWith(".splits")) : null;
        if (dirs != null) for (File dir : dirs) {
            String[] names = dir.list();
            if (names != null) for (String name : names) {
                if (!name.startsWith("split_") || !name.endsWith(".apk")) continue;
                String split = name.substring(6, name.length() - 4);
                if (split.equals(module) || split.startsWith(module + ".config.")) found.put(split, new File(dir, name));
            }
        }
        return found;
    }

    /**
     * A request's INSTALLED, for modules the Play Store installed into the app's package with a session while this run of
     * the app went on. Android adds such splits to the app that runs (the session's INSTALL_DONT_KILL_APP: its ApplicationInfo
     * and class loader updated); the core gives an app its splits at its start, so this run has them not, and an app that asks
     * Play Core for its modules again finds none -- TikTok Lite asked for df_edit_filter again and again, the Play Store opened
     * for it each time, until it was started anew (issue #76). The state is given as the Play Store gives it on Android 7 to 9
     * in its other way, SplitCompat's: DOWNLOADED with the files of the splits (the ones just installed, by file: URIs, as the
     * Play Store's files are given here), which Play Core copies, checks against the app's own certificates, loads into the app
     * that runs and reports INSTALLED of itself. The state as it is when the app runs with the modules, or their files are not
     * there.
     */
    private static Bundle live(Bundle state, File request) {
        if (state.getInt("status") != INSTALLED || state.containsKey("split_file_intents")) return state;
        JSONArray list;
        try {
            list = new JSONObject(String.valueOf(read(request))).optJSONArray("list");
        } catch (JSONException x) {
            return state;
        }
        String[] have = android.content.pm.ApplicationInfo.self().splitNames;
        java.util.List<String> splits = have != null ? java.util.Arrays.asList(have) : new ArrayList<String>();
        ArrayList<Intent> files = new ArrayList<>();
        Manifest.read();
        if (list != null) for (int i = 0; i < list.length(); i++) {
            JSONObject b = list.optJSONObject(i);
            JSONArray m = b != null ? b.optJSONArray("module_name") : null;
            String module = m != null ? m.optString(1) : null;
            if (module == null || module.isEmpty() || splits.contains(module)) continue;
            java.util.TreeMap<String, File> found = installed(module);
            if (found.isEmpty()) return state;
            for (java.util.Map.Entry<String, File> f : found.entrySet())
                files.add(new Intent().setData(Uri.fromFile(f.getValue())).putExtra("module_name", module).putExtra("split_id", f.getKey())
                          .putExtra("version_code", (int) Manifest.versionCode));
        }
        if (files.isEmpty()) return state;
        Bundle given = new Bundle(state);
        given.putInt("status", DOWNLOADED);
        given.putParcelableArrayList("split_file_intents", files);
        Log.i(TAG, "session " + state.getInt("session_id") + " installed modules into the app after this run of it began: given as "
                   + files.size() + " split files to take (SplitCompat's way), as Android gives a running app what was installed");
        return given;
    }

    /** An int of a bundle as json() wrote it, or 0. */
    private static int number(JSONObject bundle, String key) {
        JSONArray v = bundle.optJSONArray(key);
        return v != null ? v.optInt(1) : 0;
    }

    /** How many split files a state as json() wrote it names. */
    private static int files(JSONObject state) {
        JSONArray v = state.optJSONArray("split_file_intents");
        JSONArray list = v != null ? v.optJSONArray(1) : null;
        return list != null ? list.length() : 0;
    }

    /** When the app's base APK was installed, its file's time: another after an install of the app since. */
    private static long installedAt() {
        return new File(Native.apkPath()).lastModified();
    }

    // ---- bundles and intents as text. A value is [type, value]; what has no type here is left out, and said.

    static JSONObject json(Bundle b) throws JSONException {
        JSONObject o = new JSONObject();
        if (b == null) return o;
        for (String key : b.keySet()) {
            Object v = b.get(key);
            JSONArray j = json(v);
            if (j != null) o.put(key, j);
            else if (v != null) Log.w(TAG, "the " + v.getClass().getName() + " under \"" + key + "\" has no way across; it is left out");
        }
        return o;
    }

    private static JSONArray json(Object v) throws JSONException {
        JSONArray a = new JSONArray();
        if (v instanceof Integer) return a.put("int").put(((Integer) v).intValue());
        if (v instanceof Long) return a.put("long").put(((Long) v).longValue());
        if (v instanceof Boolean) return a.put("boolean").put(((Boolean) v).booleanValue());
        if (v instanceof String) return a.put("string").put((String) v);
        if (v instanceof Bundle) return a.put("bundle").put(json((Bundle) v));
        if (v instanceof Intent) {
            Intent i = (Intent) v;
            JSONObject o = new JSONObject();
            if (i.getAction() != null) o.put("action", i.getAction());
            if (i.getData() != null) o.put("data", i.getData().toString());
            if (i.getType() != null) o.put("type", i.getType());
            if (i.getPackage() != null) o.put("package", i.getPackage());
            if (i.getComponent() != null) o.put("component", i.getComponent().flattenToString());
            o.put("flags", i.getFlags());
            if (i.getExtras() != null) o.put("extras", json(i.getExtras()));
            return a.put("intent").put(o);
        }
        JSONArray items = new JSONArray();
        if (v instanceof long[]) {
            for (long x : (long[]) v) items.put(x);
            return a.put("longs").put(items);
        }
        if (v instanceof int[]) {
            for (int x : (int[]) v) items.put(x);
            return a.put("ints").put(items);
        }
        if (v instanceof String[]) {
            for (String x : (String[]) v) items.put(x);
            return a.put("strings").put(items);
        }
        if (v instanceof java.util.List) {
            for (Object x : (java.util.List<?>) v) {
                JSONArray j = json(x);
                if (j == null) return null;
                items.put(j);
            }
            return a.put("list").put(items);
        }
        return null;
    }

    static Bundle bundle(JSONObject o) throws JSONException {
        Bundle b = new Bundle();
        if (o == null) return b;
        for (java.util.Iterator<String> keys = o.keys(); keys.hasNext(); ) {
            String key = keys.next();
            JSONArray v = o.getJSONArray(key);
            switch (v.getString(0)) {
            case "int": b.putInt(key, v.getInt(1)); break;
            case "long": b.putLong(key, v.getLong(1)); break;
            case "boolean": b.putBoolean(key, v.getBoolean(1)); break;
            case "string": b.putString(key, v.getString(1)); break;
            case "bundle": b.putBundle(key, bundle(v.getJSONObject(1))); break;
            case "intent": b.putParcelable(key, intent(v.getJSONObject(1))); break;
            case "confirm": b.putParcelable(key, confirmIntent(v.getJSONObject(1))); break;
            case "longs": {
                JSONArray items = v.getJSONArray(1);
                long[] x = new long[items.length()];
                for (int i = 0; i < x.length; i++) x[i] = items.getLong(i);
                b.putLongArray(key, x);
                break;
            }
            case "ints": {
                JSONArray items = v.getJSONArray(1);
                int[] x = new int[items.length()];
                for (int i = 0; i < x.length; i++) x[i] = items.getInt(i);
                b.putIntArray(key, x);
                break;
            }
            case "strings": {
                JSONArray items = v.getJSONArray(1);
                String[] x = new String[items.length()];
                for (int i = 0; i < x.length; i++) x[i] = items.getString(i);
                b.putStringArray(key, x);
                break;
            }
            case "list": {
                // of strings, of numbers, or of bundles and intents: the three kinds of list a Bundle keeps
                JSONArray items = v.getJSONArray(1);
                String kind = items.length() > 0 ? items.getJSONArray(0).getString(0) : "string";
                if (kind.equals("string")) {
                    ArrayList<String> x = new ArrayList<>();
                    for (int i = 0; i < items.length(); i++) x.add(items.getJSONArray(i).getString(1));
                    b.putStringArrayList(key, x);
                } else if (kind.equals("int")) {
                    ArrayList<Integer> x = new ArrayList<>();
                    for (int i = 0; i < items.length(); i++) x.add(items.getJSONArray(i).getInt(1));
                    b.putIntegerArrayList(key, x);
                } else {
                    ArrayList<android.os.Parcelable> x = new ArrayList<>();
                    for (int i = 0; i < items.length(); i++) {
                        JSONArray item = items.getJSONArray(i);
                        x.add(item.getString(0).equals("intent") ? intent(item.getJSONObject(1)) : bundle(item.getJSONObject(1)));
                    }
                    b.putParcelableArrayList(key, x);
                }
                break;
            }
            default: break;
            }
        }
        return b;
    }

    private static Intent intent(JSONObject o) throws JSONException {
        Intent i = new Intent(o.optString("action", null));
        Uri data = o.has("data") ? Uri.parse(o.getString("data")) : null;
        String type = o.optString("type", null);
        if (data != null && type != null) i.setDataAndType(data, type);
        else if (data != null) i.setData(data);
        else if (type != null) i.setType(type);
        if (o.has("package")) i.setPackage(o.getString("package"));
        if (o.has("component")) i.setComponent(ComponentName.unflattenFromString(o.getString("component")));
        i.setFlags(o.optInt("flags"));
        if (o.has("extras")) i.putExtras(bundle(o.getJSONObject("extras")));
        return i;
    }

    private static JSONArray json(java.util.List<Bundle> list) throws JSONException {
        JSONArray a = new JSONArray();
        if (list != null) for (Bundle b : list) a.put(json(b));
        return a;
    }

    private static ArrayList<Bundle> bundles(JSONArray a) throws JSONException {
        ArrayList<Bundle> list = new ArrayList<>();
        if (a != null) for (int i = 0; i < a.length(); i++) list.add(bundle(a.getJSONObject(i)));
        return list;
    }

    /** What a request asks for, the same for the same modules and languages in any order. */
    private static String asked(java.util.List<Bundle> list) {
        TreeSet<String> names = new TreeSet<>();
        if (list != null) for (Bundle b : list) {
            if (b.getString("module_name") != null) names.add("module " + b.getString("module_name"));
            if (b.getString("language") != null) names.add("language " + b.getString("language"));
        }
        return names.toString();
    }

    // ---- the app's side: the stand-in for the Play Store's service

    /** PlayStore.bind: the binder for an app's bind of the Play Store's split install service; null in the Play Store itself,
     *  whose own service that is. */
    static IBinder bind(Intent i) {
        if (!ACTION.equals(i.getAction()) || GooglePackages.VENDING.equals(Native.packageName())) return null;
        Log.i(TAG, "the app binds the Play Store's split install service: its requests for feature modules go to the Play Store the phone has");
        return STAND_IN;
    }

    private static final IBinder STAND_IN = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code < START_INSTALL || code > DEFERRED_LANGUAGE_UNINSTALL) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(SERVICE);
            final String pkg = data.readString();
            switch (code) {
            case START_INSTALL: case DEFERRED_UNINSTALL: case DEFERRED_INSTALL: case DEFERRED_LANGUAGE_INSTALL: case DEFERRED_LANGUAGE_UNINSTALL: {
                ArrayList<Bundle> list = data.createTypedArrayList(Bundle.CREATOR);
                Bundle options = data.readInt() != 0 ? Bundle.CREATOR.createFromParcel(data) : null;
                IBinder callback = data.readStrongBinder();
                if (code == START_INSTALL) startInstall(pkg, list, options, callback);
                // Installs and uninstalls "when the system sees fit", in the background: the Play Store here works only while it
                // is in front, and showing it for something the app asked to have done out of sight is not that. That part of
                // the API is not here, and its error says so.
                else error(callback, API_NOT_AVAILABLE, "a deferred install or uninstall (transaction " + code + ") asked for " + asked(list));
                return true;
            }
            case CANCEL_INSTALL: {
                int session = data.readInt();
                // Play Core since 2.0 sends its options here too; the Play Store's service of 2025 reads none.
                Bundle options = null;
                boolean withOptions = data.dataAvail() > 8;
                if (withOptions && data.readInt() != 0) options = Bundle.CREATOR.createFromParcel(data);
                cancelInstall(pkg, session, withOptions, options, data.readStrongBinder());
                return true;
            }
            case GET_SESSION_STATE: {
                int session = data.readInt();
                sessionStates(pkg, session, data.readStrongBinder());
                return true;
            }
            case GET_SESSION_STATES:
                sessionStates(pkg, -1, data.readStrongBinder());
                return true;
            default:
                return super.onTransact(code, data, reply, flags);
            }
        }
    };

    /** One call of the app's callback: the session where the call has one (`session` >= 0), then a bundle or a list of them. */
    private static void call(IBinder callback, int code, int session, Bundle bundle, ArrayList<Bundle> list) {
        if (callback == null) return;
        Parcel p = Parcel.obtain();
        try {
            p.writeInterfaceToken(CALLBACK);
            if (code >= ON_START_INSTALL && code <= ON_GET_SESSION) p.writeInt(session);
            if (code == ON_GET_SESSION_STATES) p.writeTypedList(list != null ? list : new ArrayList<Bundle>());
            else if (bundle != null) {
                p.writeInt(1);
                bundle.writeToParcel(p, 0);
            } else p.writeInt(0);
            callback.transact(code, p, null, IBinder.FLAG_ONEWAY);
        } catch (RemoteException | RuntimeException e) {
            Log.w(TAG, "the app's callback (call " + code + ") threw " + e);
        } finally {
            p.recycle();
        }
    }

    private static void error(IBinder callback, int code, String why) {
        Log.i(TAG, "the app is told error " + code + ": " + why);
        Bundle b = new Bundle();
        b.putInt("error_code", code);
        call(callback, ON_ERROR, -1, b, null);
    }

    /** The requests the app waits for in this process, by their number. */
    private static final HashMap<Integer, Follow> sFollowed = new HashMap<>();

    /** How far back the app's requests are looked through for one that asked the same. */
    private static final int LOOK_BACK = 64;

    private static synchronized void startInstall(String pkg, ArrayList<Bundle> list, Bundle options, IBinder callback) {
        String asked = asked(list);
        if (PhoneApps.find(GooglePackages.VENDING) == null) {
            error(callback, PLAY_STORE_NOT_FOUND, "the phone has no Play Store to ask for " + asked);
            return;
        }
        // Every module asked for among the splits the app runs with: what the Play Store answers at once, out of sight, with
        // no download ("Nothing to do (all modules already installed)"). Play Core itself answers so without a call; an app
        // that calls the service anyway is not to see the Play Store come in front for it.
        ArrayList<String> modules = modules(list);
        if (modules != null && installedAll(modules)) {
            answerInstalled(pkg, modules, asked, callback);
            return;
        }
        File dir = folder(pkg);
        if (dir == null || !(dir.isDirectory() || dir.mkdirs())) {
            error(callback, SERVICE_DIED, "there is no folder to pass the request for " + asked + " to the Play Store in");
            return;
        }
        int n = latest(dir);
        // The same asked again (the latest request that asked it: an app asks for several in turn): answered from what the
        // Play Store said of it, if that went well and is still so; passed again, if it is the latest and has not ended. One
        // that failed, or whose module the app no longer has, is asked anew.
        int m = 0;
        JSONObject last = null;
        for (int k = n; k > 0 && k > n - LOOK_BACK && last == null; k--) {
            try {
                JSONObject r = new JSONObject(String.valueOf(read(new File(dir, k + ".request"))));
                if (r.optInt("code") == START_INSTALL && asked.equals(r.optString("asked"))) {
                    m = k;
                    last = r;
                }
            } catch (JSONException e) { }
        }
        boolean again = false, ended = false;
        String gone = null;
        if (last != null) {
            JSONObject end = null;
            for (JSONObject e : events(new File(dir, m + ".events"))) if (ends(e)) end = e;
            if (end != null) {
                ended = true;
                again = wentWell(end) && (gone = gone(last, end)) == null;
            } else again = m == n;
        }
        if (gone != null) Log.i(TAG, "request " + m + " (" + asked + ") asked again: what the Play Store said of it is so no longer (" + gone + "); asked anew");
        Follow f = again ? sFollowed.get(m) : null;
        if (f != null) {
            // twice in one run: the second callback hears what the first did, and what comes
            f.join(callback);
            return;
        }
        // The Play Store is started in front for a request: not again in this run of the app after it failed one or did not
        // take it, nor for a while after (held).
        if (!(again && ended)) {
            Object[] held = held(dir, asked);
            if (held != null) {
                answerHeld(callback, asked, (Integer) held[0], (String) held[1]);
                return;
            }
        }
        if (!again) {
            m = ++n;
            try {
                // (with the app's version and install, which what comes of it is for: gone)
                Manifest.read();
                JSONObject r = new JSONObject().put("code", START_INSTALL).put("package", pkg).put("asked", asked).put("version", Manifest.versionCode)
                                               .put("installed", installedAt()).put("list", json(list)).put("background", !Native.flag(FOREGROUND_FLAG));
                if (options != null) r.put("options", json(options));
                new File(dir, m + ".events").delete();
                if (!write(new File(dir, m + ".request"), r.toString())) throw new JSONException("not written");
            } catch (JSONException e) {
                error(callback, SERVICE_DIED, "the request for " + asked + " could not be written for the Play Store: " + e.getMessage());
                return;
            }
        }
        // How the Play Store is started is this run's to choose, never the request's: one asked again before it ended was
        // written by an earlier run (or an older Megler, with no word of it, Instagram Lite's at its start on 886), and its word
        // is made this run's, so that its Play Store, started in the background, shows nothing either.
        final boolean background = !Native.flag(FOREGROUND_FLAG);
        if (again && !ended) {
            File request = new File(dir, m + ".request");
            try {
                JSONObject r = new JSONObject(String.valueOf(read(request)));
                if (r.optBoolean("background") != background) write(request, r.put("background", background).toString());
            } catch (JSONException e) { }
        }
        f = new Follow(pkg, asked, new File(dir, m + ".events"), m, again && ended, background);
        f.callbacks.add(callback);
        if (again && ended) {
            Log.i(TAG, "request " + m + " (" + asked + ") asked again: answered from what the Play Store said of it");
        } else {
            // (in the background: the Play Store's service runs in its own app's process, which Windows runs out of sight while the
            // app stays in front; in front under the flag, the app shown again at the service's first answer)
            Log.i(TAG, "request " + m + " (" + asked + ")" + (again ? " asked again before it ended" : "") + ": the Play Store is started for it, "
                       + (f.background ? "in the background (its split install service runs in its own app, out of sight)"
                                       : "in front (the flag " + FOREGROUND_FLAG + "; the app is shown again at its first answer)"));
            if (!startPlayStore(pkg, f.background)) {
                error(callback, SERVICE_DIED, "the Play Store could not be started for request " + m);
                failed(dir, asked, SERVICE_DIED, "it could not be started for request " + m);
                return;
            }
            sFollowed.put(m, f);
        }
        main().post(f);
    }

    /** Whether a request was written for a Play Store started in the background (its "background"). */
    private static boolean requestedInBackground(File request) {
        try {
            return new JSONObject(String.valueOf(read(request))).optBoolean("background");
        } catch (JSONException e) {
            return false;
        }
    }

    /** The modules a request asks for; null when it asks for a language too, or for nothing. */
    private static ArrayList<String> modules(java.util.List<Bundle> list) {
        if (list == null || list.isEmpty()) return null;
        ArrayList<String> modules = new ArrayList<>();
        for (Bundle b : list) {
            String module = b.getString("module_name");
            if (module == null || b.getString("language") != null) return null;
            modules.add(module);
        }
        return modules;
    }

    /** Whether each module is among the splits the app runs with, which is what Play Core reads (PackageInfo.splitNames). */
    private static boolean installedAll(ArrayList<String> modules) {
        String[] have = android.content.pm.ApplicationInfo.self().splitNames;
        if (have == null) return false;
        java.util.List<String> splits = java.util.Arrays.asList(have);
        for (String module : modules) if (!splits.contains(module)) return false;
        return true;
    }

    /** The Play Store's answer to a request with nothing to do: its first call with session 0, and the state INSTALLED. */
    private static void answerInstalled(final String pkg, ArrayList<String> modules, String asked, final IBinder callback) {
        Log.i(TAG, asked + ": every module asked for is among the app's splits: answered INSTALLED (session 0) as the Play Store answers a request with"
                   + " nothing to do, and the Play Store is not started");
        final Bundle state = new Bundle();
        state.putInt("session_id", 0);
        state.putInt("status", INSTALLED);
        state.putInt("error_code", 0);
        state.putLong("bytes_downloaded", 0);
        state.putLong("total_bytes_to_download", 0);
        state.putStringArrayList("module_names", new ArrayList<>(modules));
        state.putStringArrayList("languages", new ArrayList<String>());
        state.putParcelableArrayList("split_file_intents", new ArrayList<Intent>());
        main().post(() -> {
            call(callback, ON_START_INSTALL, 0, new Bundle(), null);
            Context app = AppRunner.application();
            if (app != null) app.sendBroadcast(new Intent(UPDATE).setPackage(pkg).putExtra("session_state", state).addFlags(0x40000000 /* FLAG_RECEIVER_REGISTERED_ONLY */));
        });
    }

    // ---- the app's side: the Play Store started for its requests

    /** The requests followed in this process whose Play Store was started in the background: its start let go of with the last. */
    private static int sInBackground;

    /**
     * The Play Store started for a request: in the background (megler_system_host.background_app: its package started out of
     * sight, the app staying in front), as on Android the split install service runs in the Play Store's process behind the
     * app; in front only under the flag, as before. False when it cannot be started.
     */
    private static synchronized boolean startPlayStore(String pkg, boolean background) {
        if (!background) return Native.launchApp(GooglePackages.VENDING, MARKER + pkg);
        if (Native.backgroundApp(GooglePackages.VENDING, MARKER + pkg, BG_START) == 0) return false;
        sInBackground++;
        return true;
    }

    /** A request whose Play Store was started in the background is over: the start let go of with the app's last such. */
    private static synchronized void letGo(String pkg) {
        if (sInBackground > 0 && --sInBackground == 0) Native.backgroundApp(GooglePackages.VENDING, MARKER + pkg, BG_END);
    }

    /** Whether the Play Store started in the background for the app's requests is not to be had (Windows refused it, or its
     *  process went). */
    private static boolean backgroundLost(String pkg) {
        return Native.backgroundApp(GooglePackages.VENDING, MARKER + pkg, BG_STATE) == BG_FAILED;
    }

    // ---- the app's side: when the Play Store is not started for it (held)

    /**
     * How long the Play Store is not started for an app after the k-th request in a row it failed or did not take: a quarter
     * of an hour, an hour, four hours, then a day; and not at all in the run of the app where that happened. On Android a
     * request the Play Store cannot serve costs the app an error out of sight, and it may ask again at once; here each one
     * brings the Play Store in front. TikTok Lite asked every twenty seconds, for one module and another, the Play Store
     * taking none, and it came in front each time (0.1.0.880, issue #76). The app is told the error the last one ended with.
     */
    private static final long[] HOLD_MS = { 15 * 60000L, 60 * 60000L, 4 * 3600000L, 24 * 3600000L };
    /** What the Play Store failed in this run of the app, by its scope ("*": every request of the app; else what was asked): {error, why}. */
    private static final HashMap<String, Object[]> sHeld = new HashMap<>();
    /** The file of the holds, in the app's folder: {"version": .., "holds": {scope: {failures, at, error, why}}}. */
    private static final String HOLDS = "holds";

    /** What a request's failure holds back: its modules alone when the Play Store said they are none it has (-2, -3), else every request. */
    private static String scope(int error, String asked) {
        return error == MODULE_UNAVAILABLE || error == INVALID_REQUEST ? asked : "*";
    }

    private static String minutes(long ms) {
        return Math.max(1, (ms + 59999) / 60000) + " min";
    }

    /** The app's holds, or an empty set where there are none or they are of another version of it (Google Play updated it). */
    private static JSONObject holds(File dir) {
        try {
            JSONObject o = new JSONObject(String.valueOf(read(new File(dir, HOLDS))));
            Manifest.read();
            return o.optLong("version", -1) == Manifest.versionCode && o.optJSONObject("holds") != null ? o : new JSONObject();
        } catch (JSONException e) {
            return new JSONObject();
        }
    }

    /** {error, why} for a request of `asked` the Play Store is not started for, or null. */
    private static synchronized Object[] held(File dir, String asked) {
        for (String scope : new String[] { "*", asked }) {
            Object[] h = sHeld.get(scope);
            if (h != null) return new Object[] { h[0], "the Play Store is not started again for " + asked + " in this run of the app: " + h[1] };
        }
        JSONObject all = holds(dir).optJSONObject("holds");
        long now = System.currentTimeMillis();
        if (all != null) for (String scope : new String[] { "*", asked }) {
            JSONObject h = all.optJSONObject(scope);
            if (h == null) continue;
            int k = Math.max(1, h.optInt("failures", 1));
            long at = h.optLong("at"), until = at + HOLD_MS[Math.min(k, HOLD_MS.length) - 1];
            // (a clock put back does not hold it longer)
            if (now >= until || at > now + 60000) continue;
            return new Object[] { h.optInt("error", SERVICE_DIED), "the Play Store is not started again for " + asked + " for " + minutes(until - now) + " more ("
                                  + k + " request" + (k == 1 ? "" : "s in a row") + (scope.equals("*") ? " of the app" : " for it") + " it failed or did not take, the last "
                                  + minutes(now - at) + " ago: " + h.optString("why") + ")" };
        }
        return null;
    }

    /** When a held request of each kind was last said in the log. */
    private static final HashMap<String, Long> sHeldSaid = new HashMap<>();
    /** How long a held request waits for its error: an app that asks again at each error asks once in so long at most. */
    private static final int HELD_ANSWER_MS = 2000;

    /** A held request's error, after HELD_ANSWER_MS; said in the log once a minute for the same modules. */
    private static void answerHeld(final IBinder callback, String asked, final int code, final String why) {
        long now = android.os.SystemClock.elapsedRealtime();
        Long then = sHeldSaid.get(asked);
        final boolean say = then == null || now - then > 60000;
        if (say) sHeldSaid.put(asked, now);
        main().postDelayed(() -> {
            if (say) {
                error(callback, code, why);
                return;
            }
            Bundle b = new Bundle();
            b.putInt("error_code", code);
            call(callback, ON_ERROR, -1, b, null);
        }, HELD_ANSWER_MS);
    }

    /** A request of this run that the Play Store failed or did not take: it holds the next ones back (held). */
    private static synchronized void failed(File dir, String asked, int error, String why) {
        String scope = scope(error, asked);
        sHeld.put(scope, new Object[] { error, why });
        JSONObject o = holds(dir);
        int k = 1;
        try {
            JSONObject all = o.optJSONObject("holds");
            if (all == null) o.put("holds", all = new JSONObject());
            JSONObject h = all.optJSONObject(scope);
            if (h != null) k = h.optInt("failures", 0) + 1;
            all.put(scope, new JSONObject().put("failures", k).put("at", System.currentTimeMillis()).put("error", error).put("why", why));
            Manifest.read();
            o.put("version", Manifest.versionCode);
            write(new File(dir, HOLDS), o.toString());
        } catch (JSONException e) { }
        Log.i(TAG, "the Play Store is not started again for " + (scope.equals("*") ? "the app's requests" : scope) + " in this run of the app, nor for "
                   + minutes(HOLD_MS[Math.min(k, HOLD_MS.length) - 1]) + " after (" + k + " in a row): " + why);
    }

    /** A request that went well: the Play Store serves the app, and its holds are let go. Either side's (cleared). */
    private static synchronized void succeeded(File dir, String asked) {
        if (sHeld.remove("*") != null | sHeld.remove(asked) != null) Log.i(TAG, "the Play Store served the app again: it is started for its requests again");
        cleared(dir, asked);
    }

    /** The holds of the app whose folder `dir` is, for `asked` and for all its requests, let go. */
    static void cleared(File dir, String asked) {
        File f = new File(dir, HOLDS);
        if (!f.isFile()) return;
        try {
            JSONObject o = new JSONObject(String.valueOf(read(f)));
            JSONObject all = o.optJSONObject("holds");
            if (all != null) {
                all.remove("*");
                if (asked != null) all.remove(asked);
            }
            if (all == null || all.length() == 0) f.delete();
            else write(f, o.toString());
        } catch (JSONException e) {
            f.delete();
        }
    }

    /** A request the app waits for: its events, given to the app as they come. */
    private static final class Follow implements Runnable {
        final String pkg, asked;
        final File events;
        final int id;
        final boolean kept;
        /** Its Play Store was started in the background (let go of when it is over). */
        final boolean background;
        final long started = android.os.SystemClock.uptimeMillis();
        final ArrayList<IBinder> callbacks = new ArrayList<>();
        int at, quiet;
        boolean taken, over;
        /** `asked`: what a startInstall asked for; null for a cancel. */
        Follow(String pkg, String asked, File events, int id, boolean kept, boolean background) {
            this.pkg = pkg; this.asked = asked; this.events = events; this.id = id; this.kept = kept; this.background = background && !kept;
        }

        /** Another callback for the same request: it hears the calls the first has heard. */
        void join(IBinder callback) {
            ArrayList<JSONObject> all = events(events);
            for (int i = 0; i < at && i < all.size(); i++) if (all.get(i).has("callback")) give(all.get(i), callback, false);
            callbacks.add(callback);
            Log.i(TAG, "request " + id + " asked again while it is open: the second callback hears it too");
        }

        @Override
        public void run() {
            if (over) return;
            ArrayList<JSONObject> all = events(events);
            boolean news = at < all.size();
            JSONObject end = null;
            for (; at < all.size() && !over; at++) {
                JSONObject e = all.get(at);
                if (e.has("taken") && !taken)
                    Log.i(TAG, "request " + id + " is taken up by the Play Store, " + (android.os.SystemClock.uptimeMillis() - started) + " ms after it was started");
                if (e.has("taken")) taken = true;
                for (int i = 0; i < callbacks.size(); i++) give(e, callbacks.get(i), i == 0);
                over = ends(e);
                if (over) end = e;
            }
            quiet = news ? 0 : quiet + 1;
            String why = null;
            // (the Play Store started in the background not to be had -- Windows refused it, or its process went -- is a request
            // it did not take, or said nothing more of, at once)
            final boolean lost = !over && background && backgroundLost(pkg);
            if (lost)
                Log.i(TAG, "request " + id + ": the Play Store started in the background for it is not to be had, " + (android.os.SystemClock.uptimeMillis() - started)
                           + " ms after it was started (the shell's log says why)");
            if (!over && (lost || kept || quiet > (taken ? QUIET_TICKS : background ? READY_TICKS : TAKEN_TICKS))) {
                // (events kept from an earlier run end the request, or they would not be given)
                why = taken ? "it said nothing more of request " + id : "it did not take request " + id;
                for (IBinder callback : callbacks)
                    error(callback, SERVICE_DIED, taken ? "the Play Store said nothing more of request " + id : "the Play Store did not take request " + id);
                over = true;
            }
            if (over) {
                synchronized (PlaySplits.class) {
                    sFollowed.remove(id);
                    if (confirmable(end) && confirmFile(end) != null) sConfirmable.put(confirmFile(end), this);
                }
                Log.i(TAG, "request " + id + " is over, " + (android.os.SystemClock.uptimeMillis() - started) + " ms after it was started");
                if (background) letGo(pkg);
                if (asked != null && !kept) {
                    File dir = events.getParentFile();
                    if (why != null) failed(dir, asked, SERVICE_DIED, why);
                    else if (wentWell(end)) succeeded(dir, asked);
                    else {
                        int error = failure(end);
                        if (error != 0) failed(dir, asked, error, "it answered request " + id + " with error " + error);
                    }
                } else if (asked != null && end != null && wentWell(end)) succeeded(events.getParentFile(), asked);
                return;
            }
            main().postDelayed(this, TICK_MS);
        }

        /** One event to one callback: its call, or -- once, for all of them -- the broadcast Play Core's receiver hears. */
        private void give(JSONObject e, IBinder callback, boolean first) {
            try {
                if (e.has("lost")) {
                    error(callback, e.getInt("lost"), e.optString("why"));
                } else if (e.has("callback")) {
                    int code = e.getInt("callback");
                    Log.i(TAG, "request " + id + ": the callback's call " + code + (e.has("session") ? ", session " + e.getInt("session") : "")
                               + (code == ON_ERROR ? ", error " + number(e.getJSONObject("bundle"), "error_code") : ""));
                    call(callback, code, e.optInt("session", -1), e.has("bundle") ? bundle(e.getJSONObject("bundle")) : null, e.has("list") ? bundles(e.getJSONArray("list")) : null);
                } else if (e.has("state") && first) {
                    Bundle state = live(bundle(e.getJSONObject("state")), new File(events.getParentFile(), id + ".request"));
                    Context app = AppRunner.application();
                    Log.i(TAG, "request " + id + ": session " + state.getInt("session_id") + " is in state " + state.getInt("status")
                               + (state.getInt("error_code") != 0 ? ", error " + state.getInt("error_code") : "")
                               + (state.containsKey("split_file_intents") ? ", with " + state.getParcelableArrayList("split_file_intents").size() + " split files to take" : "")
                               + (state.getLong("total_bytes_to_download") > 0 ? ", " + state.getLong("bytes_downloaded") + " of " + state.getLong("total_bytes_to_download") + " bytes" : ""));
                    // as the Play Store sends it: to the app's package alone, to receivers the app registered
                    if (app != null) app.sendBroadcast(new Intent(UPDATE).setPackage(pkg).putExtra("session_state", state).addFlags(0x40000000 /* FLAG_RECEIVER_REGISTERED_ONLY */));
                }
            } catch (JSONException | RuntimeException x) {
                Log.w(TAG, "request " + id + ": an event could not be given to the app: " + x);
            }
        }
    }

    /**
     * cancelInstall: passed to the Play Store when the session is one of an open request of this run; any other is no session
     * the Play Store could still be working on here, and the answer is the one it gives for a session it does not know.
     */
    private static synchronized void cancelInstall(String pkg, int session, boolean withOptions, Bundle options, IBinder callback) {
        File dir = folder(pkg);
        for (Follow f : sFollowed.values()) {
            boolean its = false;
            for (JSONObject e : events(f.events)) its |= e.optInt("callback") == ON_START_INSTALL && e.optInt("session", -1) == session;
            if (!its || dir == null) continue;
            int n = latest(dir) + 1;
            try {
                final boolean background = !Native.flag(FOREGROUND_FLAG);
                JSONObject r = new JSONObject().put("code", CANCEL_INSTALL).put("package", pkg).put("session", session).put("withOptions", withOptions)
                                               .put("background", background);
                if (options != null) r.put("options", json(options));
                if (!write(new File(dir, n + ".request"), r.toString()) || !startPlayStore(pkg, background)) break;
                Log.i(TAG, "request " + n + " (cancel session " + session + "): the Play Store is started for it" + (background ? " in the background" : ""));
                Follow c = new Follow(pkg, null, new File(dir, n + ".events"), n, false, background);
                c.callbacks.add(callback);
                sFollowed.put(n, c);
                main().post(c);
                return;
            } catch (JSONException e) {
                break;
            }
        }
        error(callback, SESSION_NOT_FOUND, "session " + session + " to cancel is none the Play Store is working on for this app");
    }

    /**
     * getSessionState and getSessionStates, from what the Play Store said of the app's latest request: its session's last
     * state while the request is open, as the sessions of an app are all its requests here; none once it ended, as the Play
     * Store keeps none of an ended session. The Play Store is not shown for a question.
     */
    private static void sessionStates(String pkg, int session, IBinder callback) {
        File dir = folder(pkg);
        Bundle last = null;
        boolean over = false;
        int n = dir != null && dir.isDirectory() ? latest(dir) : 0;
        if (n > 0) for (JSONObject e : events(new File(dir, n + ".events"))) {
            over |= ends(e);
            try {
                if (e.has("state")) last = bundle(e.getJSONObject("state"));
                else if (e.optInt("callback") == ON_START_INSTALL && e.has("bundle")) last = bundle(e.getJSONObject("bundle"));
            } catch (JSONException x) { }
        }
        if (over || (last != null && !last.containsKey("session_id"))) last = null;
        if (session < 0) {
            ArrayList<Bundle> list = new ArrayList<>();
            if (last != null) list.add(last);
            Log.i(TAG, "the app asks for its sessions: " + list.size());
            call(callback, ON_GET_SESSION_STATES, -1, null, list);
        } else if (last != null && last.getInt("session_id") == session) {
            call(callback, ON_GET_SESSION, session, last, null);
        } else {
            error(callback, SESSION_NOT_FOUND, "session " + session + " asked about is none of an open request");
        }
    }

    // ---- the Play Store's side

    /** A request being passed to the Play Store's service. */
    private static final class Served {
        final String app;
        final int id, uid;
        final File dir, events;
        final JSONObject request;
        boolean answered, over, shownBack;
        Served(String app, int uid, File dir, int id, JSONObject request) {
            this.app = app; this.uid = uid; this.dir = dir; this.id = id; this.request = request;
            events = new File(dir, id + ".events");
        }
    }
    /** The open requests, by the app's package: one of an app at a time, its latest. */
    private static final HashMap<String, Served> sServed = new HashMap<>();
    /** The apps whose request taken up before this process began was looked for (resumed). */
    private static final java.util.HashSet<String> sLooked = new java.util.HashSet<>();
    private static IBinder sService;
    private static boolean sBinding;
    /** What the Play Store's service says is written in the order it was said, off its threads. */
    private static java.util.concurrent.ExecutorService sWriter;

    /** The apps whose requests are open: ActivityManager.getRunningAppProcesses lists them, in front, as they were when they asked. */
    public static synchronized String[] served() {
        return sServed.isEmpty() ? null : sServed.keySet().toArray(new String[0]);
    }

    /**
     * AppRunner.startRequested: whether `cls` is no activity but the word that an app has requests here (MARKER and its
     * package), which are then taken up -- in the Play Store; any other app has nothing to do with it.
     */
    public static boolean requested(String cls) {
        if (cls == null || !cls.startsWith(MARKER)) return false;
        String app = cls.substring(MARKER.length());
        if (!GooglePackages.VENDING.equals(Native.packageName())) {
            Log.w(TAG, "asked to take up " + app + "'s requests for feature modules, which only the Play Store can");
            return true;
        }
        serve(app);
        return true;
    }

    private static synchronized void serve(String app) {
        File dir = folder(app);
        PhoneApps.App asking = named(app) ? PhoneApps.find(app) : null;
        int n = dir != null && dir.isDirectory() ? latest(dir) : 0;
        if (asking == null || n == 0) {
            Log.w(TAG, "asked to take up the requests of " + app + ", " + (asking == null ? "which is no app the phone has" : "which has none"));
            // (the app's latest request answered at once, not left to wait: no Play Store's service is asked for an app it does not know)
            boolean over = n == 0;
            if (!over) for (JSONObject e : events(new File(dir, n + ".events"))) over |= ends(e);
            if (!over) try {
                append(new File(dir, n + ".events"), new JSONObject().put("lost", SERVICE_DIED).put("why", "the Play Store does not know " + app + " as an app the phone has"));
                if (!requestedInBackground(new File(dir, n + ".request"))) Native.launchApp(app, null);
            } catch (JSONException e) { }
            return;
        }
        File events = new File(dir, n + ".events");
        JSONObject request;
        try {
            request = new JSONObject(String.valueOf(read(new File(dir, n + ".request"))));
        } catch (JSONException e) {
            Log.w(TAG, "request " + n + " of " + app + " cannot be read: " + e.getMessage());
            return;
        }
        for (JSONObject e : events(events)) {
            if (!ends(e)) continue;
            Log.i(TAG, "request " + n + " of " + app + " has ended already; nothing to pass");
            return;
        }
        Served old = sServed.get(app);
        if (old != null) old.over = true;
        final Served s = new Served(app, asking.uid, dir, n, request);
        sServed.put(app, s);
        if (sWriter == null) sWriter = java.util.concurrent.Executors.newSingleThreadExecutor();
        // The split files of the app's earlier requests: taken by now, or of a request given up.
        if (request.optInt("code") == START_INSTALL) deleteTree(new File(dir, "files"));
        try { append(events, new JSONObject().put("taken", true)); } catch (JSONException e) { }
        Log.i(TAG, "request " + n + " of " + app + " (" + (request.optInt("code") == START_INSTALL ? request.optString("asked") : "cancel session " + request.optInt("session"))
                   + ") is taken up: passed to the Play Store's split install service as the app's call");
        if (sService != null) {
            pass(s);
            return;
        }
        if (sBinding) return;
        Context context = AppRunner.application();
        sBinding = context != null && context.bindService(new Intent(ACTION).setPackage(GooglePackages.VENDING), new ServiceConnection() {
            @Override public void onServiceConnected(ComponentName name, IBinder service) {
                ArrayList<Served> open;
                synchronized (PlaySplits.class) {
                    sService = service;
                    sBinding = false;
                    open = new ArrayList<>(sServed.values());
                }
                for (Served o : open) pass(o);
            }
            @Override public void onServiceDisconnected(ComponentName name) {
                synchronized (PlaySplits.class) { sService = null; }
            }
        }, Context.BIND_AUTO_CREATE);
        if (!sBinding) lost(s, SERVICE_DIED, "this Play Store has no split install service to bind");
    }

    /** The request as Play Core's proxy writes it, to the Play Store's service, as a call of the app that asked. */
    private static void pass(final Served s) {
        IBinder service;
        synchronized (PlaySplits.class) {
            service = sService;
            if (s.over || service == null) return;
        }
        Parcel p = Parcel.obtain();
        try {
            int code = s.request.optInt("code");
            Bundle options = s.request.has("options") ? bundle(s.request.getJSONObject("options")) : null;
            p.writeInterfaceToken(SERVICE);
            p.writeString(s.request.optString("package"));
            if (code == START_INSTALL) {
                p.writeTypedList(bundles(s.request.optJSONArray("list")));
                if (options != null) {
                    p.writeInt(1);
                    options.writeToParcel(p, 0);
                } else p.writeInt(0);
            } else {
                p.writeInt(s.request.optInt("session"));
                if (s.request.optBoolean("withOptions")) {
                    if (options != null) {
                        p.writeInt(1);
                        options.writeToParcel(p, 0);
                    } else p.writeInt(0);
                }
            }
            p.writeStrongBinder(new Recorder(s));
            // The service asks whose call this is before anything else, on the calling thread (Binder.getCallingUid, and the
            // packages of that uid): the app's, as Binder would tell it on Android.
            Binder.meglerCallingUid(s.uid);
            try {
                service.transact(code, p, null, IBinder.FLAG_ONEWAY);
            } finally {
                Binder.meglerCallingUid(-1);
            }
        } catch (JSONException | RemoteException | RuntimeException e) {
            lost(s, INTERNAL_ERROR, "the request could not be given to the Play Store's service: " + e);
            return;
        } finally {
            p.recycle();
        }
        // A call the service refuses (a package that is not the caller's, one its flags leave out) it does not answer.
        main().postDelayed(() -> {
            if (!s.answered && !s.over) lost(s, SERVICE_DIED, "the Play Store's service did not answer in " + SILENT_MS / 1000 + " s");
        }, SILENT_MS);
    }

    /** The callback the Play Store's service is given: each call is a line of the request's events. */
    private static final class Recorder extends Binder {
        final Served s;
        Recorder(Served s) { this.s = s; }
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code < ON_START_INSTALL || code > ON_LAST) return super.onTransact(code, data, reply, flags);
            data.enforceInterface(CALLBACK);
            final JSONObject e = new JSONObject();
            try {
                e.put("callback", code);
                if (code <= ON_GET_SESSION) e.put("session", data.readInt());
                if (code == ON_GET_SESSION_STATES) e.put("list", json(data.createTypedArrayList(Bundle.CREATOR)));
                else if (data.readInt() != 0) e.put("bundle", json(Bundle.CREATOR.createFromParcel(data)));
            } catch (JSONException x) {
                Log.w(TAG, "request " + s.id + " of " + s.app + ": the service's call " + code + " could not be kept: " + x);
                return true;
            }
            s.answered = true;
            sWriter.execute(() -> record(s, e));
            return true;
        }
    }

    /**
     * Broadcasts.send: a session state the Play Store sends to the app whose request is open -- kept as a line of its
     * events, for the app's side to send in the app. True when the broadcast was that (it has no receiver in this process).
     */
    static boolean broadcast(Intent i) {
        if (i == null || !UPDATE.equals(i.getAction()) || i.getPackage() == null || !GooglePackages.VENDING.equals(Native.packageName())) return false;
        final Served s;
        synchronized (PlaySplits.class) { s = sServed.containsKey(i.getPackage()) ? sServed.get(i.getPackage()) : resumed(i.getPackage()); }
        final Bundle state = i.getBundleExtra("session_state");
        if (s == null || state == null) {
            Log.i(TAG, "a session state for " + i.getPackage() + ", which has no open request here: not passed on");
            return true;
        }
        s.answered = true;
        sWriter.execute(() -> {
            try {
                // The split files SplitCompat is to take, which the Play Store names by its FileProvider's URIs and lets the
                // app read: read here, where they can be, into files of the shared folder, and named by those.
                ArrayList<Intent> files = state.getParcelableArrayList("split_file_intents");
                if (files != null && state.getInt("status") == DOWNLOADED) {
                    ArrayList<Intent> copies = new ArrayList<>();
                    File to = new File(new File(s.dir, "files"), String.valueOf(state.getInt("session_id")));
                    to.mkdirs();
                    for (Intent f : files) {
                        String split = f.getStringExtra("split_id");
                        File copy = new File(to, split + ".apk");
                        if (!named(split) || !copy(f.getData(), copy)) {
                            lost(s, INTERNAL_ERROR, "the file of the split " + split + " could not be copied out of the Play Store");
                            return;
                        }
                        copies.add(new Intent(f).setData(Uri.fromFile(copy)));
                    }
                    state.putParcelableArrayList("split_file_intents", copies);
                    Log.i(TAG, "request " + s.id + " of " + s.app + ": " + copies.size() + " split files copied for the app to take");
                }
                // The confirmation the Play Store asks of the user (REQUIRES_USER_CONFIRMATION): its PendingIntent, an activity
                // of the Play Store's, is nothing the app's process can hold; its Intent is written beside the request, and the
                // app is given a PendingIntent of its own that starts that activity of the Play Store's with it (confirmation).
                Object asked = state.get("user_confirmation_intent");
                state.remove("user_confirmation_intent");
                JSONObject line = json(state);
                JSONObject confirm = asked instanceof android.app.PendingIntent ? confirmation(s, state.getInt("session_id"), (android.app.PendingIntent) asked) : null;
                if (confirm != null) line.put("user_confirmation_intent", new JSONArray().put("confirm").put(confirm));
                record(s, new JSONObject().put("state", line));
            } catch (JSONException | RuntimeException x) {
                lost(s, INTERNAL_ERROR, "a session state could not be kept: " + x);
            }
        });
        return true;
    }

    // ---- the user's confirmation (REQUIRES_USER_CONFIRMATION)

    /** The extra of the app's Intent for the Play Store's confirmation: the file of the Intent the Play Store's PendingIntent has. */
    static final String CONFIRM_EXTRA = "megler.playsplits.confirm";

    /**
     * The Play Store's confirmation of a session (its PendingIntent, an activity of its own), as the app is to start it: the
     * Intent written into <request>.confirm-<session> beside the request, {"file": .., "component": ..}; null where it is no
     * activity's or names none. On Android the app shows it (SplitInstallManager.startConfirmationDialogForResult, the
     * session's resolution intent): the one time the Play Store comes in front for a request, as it does there.
     */
    private static JSONObject confirmation(Served s, int session, android.app.PendingIntent asked) {
        try {
            Intent i = new Intent(asked.meglerIntent());
            if (!asked.isActivity() || i.getComponent() == null) {
                Log.w(TAG, "request " + s.id + " of " + s.app + ": the confirmation the Play Store asks for is no activity of its own (" + i + "): left out");
                return null;
            }
            if (!GooglePackages.VENDING.equals(i.getComponent().getPackageName()))
                i.setComponent(new ComponentName(GooglePackages.VENDING, i.getComponent().getClassName()));
            String name = s.id + ".confirm-" + session;
            File file = new File(s.dir, name);
            try (FileOutputStream out = new FileOutputStream(file)) { out.write(Flat.intent(i)); }
            Log.i(TAG, "request " + s.id + " of " + s.app + ": the Play Store asks the user to confirm session " + session + " (" + i.getComponent().getClassName()
                       + "): the app is given it to show");
            return new JSONObject().put("file", name).put("component", i.getComponent().flattenToString());
        } catch (java.io.IOException | JSONException | RuntimeException e) {
            Log.w(TAG, "request " + s.id + " of " + s.app + ": the confirmation could not be written for the app: " + e);
            return null;
        }
    }

    /** The app's side: the PendingIntent of the app's own that starts the Play Store's confirmation (bundle). */
    private static android.app.PendingIntent confirmIntent(JSONObject c) throws JSONException {
        File dir = folder(Native.packageName());
        Context context = AppRunner.application();
        if (dir == null || context == null || !named(c.getString("file").replace("-", "_"))) return null;
        Intent i = new Intent().setComponent(ComponentName.unflattenFromString(c.getString("component")))
                               .putExtra(CONFIRM_EXTRA, new File(dir, c.getString("file")).getPath());
        return android.app.PendingIntent.getActivity(context, c.getString("file").hashCode(), i, 0x04000000 /* FLAG_IMMUTABLE */);
    }

    /** The requests that ended asking for the user's confirmation, by the confirmation's file: followed again once the app
     *  shows it (confirming). */
    private static final HashMap<String, Follow> sConfirmable = new HashMap<>();

    /** The file of the confirmation a request's line asks for, or null. */
    private static String confirmFile(JSONObject e) {
        JSONObject state = e != null ? e.optJSONObject("state") : null;
        JSONArray c = state != null ? state.optJSONArray("user_confirmation_intent") : null;
        JSONObject o = c != null ? c.optJSONObject(1) : null;
        return o != null ? o.optString("file", null) : null;
    }

    /**
     * PhoneApps.startWith: the app starts the Play Store's confirmation it was given -- the Play Store comes in front with it,
     * as on Android -- and its request is followed again: the states the Play Store says once the user answered (the download,
     * INSTALLED, or CANCELED) reach the app as they come. True when the Intent was that.
     */
    static boolean confirming(Intent i) {
        String path = i != null ? i.getStringExtra(CONFIRM_EXTRA) : null;
        if (path == null) return false;
        String name = new File(path).getName();
        synchronized (PlaySplits.class) {
            Follow done = sConfirmable.remove(name);
            int id = done != null ? done.id : -1;
            if (done == null || sFollowed.containsKey(id)) {
                Log.i(TAG, "the app shows the Play Store's confirmation " + name + (done == null ? "; its request is followed no longer in this run" : ""));
                return true;
            }
            Follow f = new Follow(done.pkg, done.asked, done.events, id, false, false);
            f.callbacks.addAll(done.callbacks);
            f.at = done.at;
            sFollowed.put(id, f);
            Log.i(TAG, "the app shows the Play Store's confirmation " + name + ", the Play Store in front with it: request " + id + " is followed again");
            main().post(f);
        }
        return true;
    }

    /** The Play Store's side: an Intent another app wrote for one of its activities that is the app's confirmation -- the
     *  Intent of the Play Store's own PendingIntent, read from its file (made by `l`'s classes); any other, as it is. */
    static Intent confirmation(Intent i, ClassLoader l) {
        String path = i != null && GooglePackages.VENDING.equals(Native.packageName()) ? i.getStringExtra(CONFIRM_EXTRA) : null;
        if (path == null || !path.startsWith(SHARED + "/") || path.contains("..")) return i;
        try (FileInputStream in = new FileInputStream(path)) {
            java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
            byte[] part = new byte[8192];
            for (int n; (n = in.read(part)) > 0; ) bytes.write(part, 0, n);
            Intent own = Flat.intent(bytes.toByteArray(), l);
            if (own == null) return i;
            Log.i(TAG, "an app shows the confirmation " + new File(path).getName() + ": its activity started with the Intent of the Play Store's own PendingIntent");
            return own;
        } catch (java.io.IOException e) {
            Log.w(TAG, "the confirmation " + path + " cannot be read: " + e);
            return i;
        }
    }

    /** Whether a request's line is a state that asks the user's confirmation with a way to give it (confirmation). */
    private static boolean confirmable(JSONObject e) {
        JSONObject state = e != null ? e.optJSONObject("state") : null;
        return state != null && number(state, "status") == REQUIRES_USER_CONFIRMATION && state.has("user_confirmation_intent");
    }

    /**
     * The app's latest request, taken up by an earlier process of the Play Store and not ended, as open here again: Windows
     * ends the Play Store while it is out of sight, and the Play Store, started anew, goes on with the download it was making
     * for the app and tells its states (TikTok Lite's, issue #6). They are the request's still, and its end shows the app again.
     * Null when there is none such. Called with the class's lock held.
     */
    private static Served resumed(String app) {
        // (looked for once a process: the Play Store tells a download's progress many times a second)
        if (!sLooked.add(app)) return null;
        File dir = folder(app);
        PhoneApps.App asking = named(app) ? PhoneApps.find(app) : null;
        int n = dir != null && dir.isDirectory() ? latest(dir) : 0;
        if (asking == null || n == 0) return null;
        JSONObject request;
        try {
            request = new JSONObject(String.valueOf(read(new File(dir, n + ".request"))));
        } catch (JSONException e) {
            return null;
        }
        boolean taken = false;
        for (JSONObject e : events(new File(dir, n + ".events"))) {
            // (a request that asked for the user's confirmation goes on once it is given: the Play Store started in front with
            // its confirmation tells its states again, confirming)
            if (ends(e) && !confirmable(e)) return null;
            taken |= e.has("taken");
        }
        if (!taken || request.optInt("code") != START_INSTALL) return null;
        Served s = new Served(app, asking.uid, dir, n, request);
        s.answered = true;
        sServed.put(app, s);
        if (sWriter == null) sWriter = java.util.concurrent.Executors.newSingleThreadExecutor();
        Log.i(TAG, "request " + n + " of " + app + ", taken up by the Play Store before it was started anew, is open again: its states are passed on");
        return s;
    }

    private static boolean copy(Uri from, File to) {
        Context context = AppRunner.application();
        if (from == null || context == null) return false;
        File tmp = new File(to.getPath() + ".new");
        try (InputStream in = context.getContentResolver().openInputStream(from); FileOutputStream out = new FileOutputStream(tmp)) {
            byte[] buf = new byte[65536];
            for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        } catch (java.io.IOException | RuntimeException e) {
            Log.w(TAG, "a split file could not be read from the Play Store: " + e);
            tmp.delete();
            return false;
        }
        to.delete();
        return tmp.renameTo(to);
    }

    /**
     * One more event of a request. The service's first answer (its callback's onStartInstall: the session it made) brings
     * the app back in front: on Android the app never left it -- a split install runs in the Play Store's service, behind the
     * app -- and here the Play Store had to come in front to be run at all; it goes on with the download behind the app, as
     * long as Windows lets an app run minimized (Settings, In the Background), and the app follows the request's events.
     * Facebook asked for its module pytorch at its start, the Play Store came in front, and Facebook seemed to close
     * (0.1.0.874, the follow-up of issue #76). The event that ends a request brings the app back only if nothing did before.
     */
    private static void record(Served s, JSONObject e) {
        if (s.over) return;
        append(s.events, e);
        JSONObject state = e.optJSONObject("state");
        Log.i(TAG, "request " + s.id + " of " + s.app + ": the Play Store " + (state != null ? "says session " + number(state, "session_id") + " is in state " + number(state, "status")
                   + (number(state, "error_code") != 0 ? ", error " + number(state, "error_code") : "")
                   : e.has("lost") ? "is lost (error " + e.optInt("lost") + "): " + e.optString("why") : "calls the callback (call " + e.optInt("callback") + ")"));
        // (started in the background for it, the Play Store never came in front of the app: nothing to show again)
        if (s.request.optBoolean("background")) s.shownBack = true;
        if (!ends(e)) {
            if (!s.shownBack && e.optInt("callback") == ON_START_INSTALL) {
                s.shownBack = true;
                Log.i(TAG, "request " + s.id + " of " + s.app + " is the Play Store's now (session " + e.optInt("session", -1)
                           + "): the app is shown again, the Play Store going on behind it");
                Native.launchApp(s.app, null);
            }
            return;
        }
        synchronized (PlaySplits.class) {
            s.over = true;
            if (sServed.get(s.app) == s) sServed.remove(s.app);
        }
        // (served: what held the app's requests back is let go, PlaySplits.held)
        if (wentWell(e)) cleared(s.dir, s.request.optString("asked", null));
        if (s.request.optBoolean("background")) {
            Log.i(TAG, "request " + s.id + " of " + s.app + " is over; the app, in front all along, reads it");
            return;
        }
        if (s.shownBack) {
            Log.i(TAG, "request " + s.id + " of " + s.app + " is over; the app was shown again as the Play Store took it");
            return;
        }
        Log.i(TAG, "request " + s.id + " of " + s.app + " is over: the app is shown again");
        Native.launchApp(s.app, null);
    }

    /** The request ends without the Play Store's word: the app is told `code`. */
    private static void lost(Served s, int code, String why) {
        try { record(s, new JSONObject().put("lost", code).put("why", why)); } catch (JSONException e) { }
    }

    private static void deleteTree(File f) {
        File[] inside = f.listFiles();
        if (inside != null) for (File x : inside) deleteTree(x);
        f.delete();
    }
}
