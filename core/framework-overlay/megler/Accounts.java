// Megler: the accounts of android.accounts.AccountManager, which on Android are the system's (AccountManagerService and its
// database), and the authenticators that own their types.
//
// The accounts are kept in one file, /data/megler-services/accounts/accounts.json: the services' folder every app shares
// (core/src/run/mg_run.c), so that an account microG's sign-in adds -- in microG's own app, or in an app that hosts microG --
// is every app's, as on Android. Where there is no such folder, the app's own. Each account has its name, type, password,
// user data and auth tokens. The file is written whole, beside it first and then renamed over it, and read again whenever
// another process has written it since (its time and length), so that an app sees what microG's app added while it ran.
//
// The authenticators are the services that say they are one (the action android.accounts.AccountAuthenticator, with the
// meta-data of that name naming their account-authenticator XML): microG's (megler.MicroG: com.google), and the app's own.
package megler;

import android.accounts.Account;
import android.accounts.AuthenticatorDescription;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.content.res.XmlResourceParser;
import android.os.Bundle;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONObject;

public final class Accounts {
    private Accounts() {}
    public static final String AUTHENTICATOR_ACTION = "android.accounts.AccountAuthenticator";
    private static final String NS = "http://schemas.android.com/apk/res/android";

    /** One account as it is kept. */
    private static final class Entry {
        String name, type, password, previousName;
        final LinkedHashMap<String, String> data = new LinkedHashMap<>(), tokens = new LinkedHashMap<>();
        boolean is(Account a) { return a != null && name.equals(a.name) && type.equals(a.type); }
    }

    private static final ArrayList<Entry> sEntries = new ArrayList<>();
    private static long sTime = -1, sLength = -1;
    private static final ArrayList<Runnable> sListeners = new ArrayList<>();

    /** The file the accounts are kept in. */
    public static File file() {
        File shared = new File(MicroG.SHARED);
        File dir = shared.isDirectory() ? new File(shared, "accounts") : new File(Native.dataDir(), "accounts");
        return new File(dir, "accounts.json");
    }

    /** The accounts as the file has them now: read again when another process wrote it since. True when they changed. */
    private static boolean refresh() {
        File f = file();
        if (sLease == null && new File(f.getParentFile(), GOOGLE_SIGNED_OUT).exists()) {
            begin();
            try { return true; } finally { end(); }
        }
        long time = f.lastModified(), length = f.length();
        if (time == sTime && length == sLength) return false;
        ArrayList<Entry> read = new ArrayList<>();
        if (f.exists() && !f.isFile())
            throw new IllegalStateException("Accounts path is not a file: " + f);
        if (f.isFile()) {
            try (FileInputStream in = new FileInputStream(f)) {
                byte[] b = new byte[(int) Math.max(0, length)];
                int n = 0, got;
                while (n < b.length && (got = in.read(b, n, b.length - n)) > 0) n += got;
                JSONArray list = new JSONObject(new String(b, 0, n, "UTF-8")).getJSONArray("accounts");
                for (int i = 0; i < list.length(); i++) {
                    JSONObject o = list.getJSONObject(i);
                    Entry e = new Entry();
                    e.name = o.getString("name");
                    e.type = o.getString("type");
                    e.password = o.has("password") ? o.getString("password") : null;
                    e.previousName = o.has("previousName") ? o.getString("previousName") : null;
                    map(!o.has("data") || o.isNull("data") ? null : o.getJSONObject("data"), e.data);
                    map(!o.has("tokens") || o.isNull("tokens") ? null : o.getJSONObject("tokens"), e.tokens);
                    read.add(e);
                }
            } catch (Exception ex) {
                android.util.Log.w("Megler", "accounts: " + f + " cannot be read: " + ex);
                if (sLease != null) throw new IllegalStateException("Cannot read accounts before update", ex);
                return false;
            }
        }
        sTime = time;
        sLength = length;
        sEntries.clear();
        sEntries.addAll(read);
        signOutIfDataCleared(f);
        if (sTold == null) { sTold = current(); sToldPasswords = passwords(); }
        return true;
    }
    /*
     * Google's own Play services keep each Google account's sign-in (its long-lived token) in their private files, and the
     * accounts are here. When the user clears those files (Clear Data on Google Play services), the core leaves a mark beside
     * the accounts' file (mg_run_clear_data_if_asked), and the Google accounts go at the next reading of the accounts. An
     * account that stayed was answered "sign in again" for every token asked of it -- on Android a notification that leads to
     * the sign-in, here nothing: the Play Store said "Authentication is required" for good, with nowhere to sign in (a Lumia
     * 950, 0.1.0.699). Without the account it offers the sign-in, as at its first start.
     *
     * At a process's first reading nobody there was told of the accounts yet, and nobody is told of a change: they are read
     * without the Google ones. Read again in a process that knew them, they are told as removed, as any change of the file
     * is. When the accounts cannot be written the mark stays, for the next process. (microG keeps the sign-in in the account
     * itself, its password, and its accounts are in a file of their own: the core leaves no mark for it.)
     */
    private static final String GOOGLE_SIGNED_OUT = "google-signed-out";
    private static void signOutIfDataCleared(File f) {
        File mark = new File(f.getParentFile(), GOOGLE_SIGNED_OUT);
        if (!mark.exists()) return;
        ArrayList<Entry> before = new ArrayList<>(sEntries);
        int n = 0;
        for (Iterator<Entry> i = sEntries.iterator(); i.hasNext(); ) {
            if (!"com.google".equals(i.next().type)) continue;
            i.remove();
            n++;
        }
        if (n > 0 && !write()) {
            sEntries.clear();
            sEntries.addAll(before);
            sTime = -1;
            sLength = -1;
            throw new IllegalStateException("Cannot persist account sign-out");
        }
        if (!mark.delete() && mark.exists()) {
            android.util.Log.w("Megler", "accounts: could not remove sign-out marker");
            sTime = -1;
            sLength = -1;
            return;
        }
        android.util.Log.i("Megler", "accounts: Google Play services' data was cleared: " + n + " Google account(s) signed out with it");
    }
    private static void map(JSONObject o, Map<String, String> into) throws org.json.JSONException {
        if (o == null) return;
        for (Iterator<String> k = o.keys(); k.hasNext(); ) {
            String key = k.next();
            into.put(key, o.isNull(key) ? null : o.getString(key));
        }
    }
    /** Writes the accounts out, and says they changed. */
    private static boolean save() {
        if (!write()) return false;
        sNotifyPending = true;
        return true;
    }
    /** Writes the accounts out: false when their file could not be written. */
    private static boolean write() {
        File f = file(), next = new File(f.getPath() + ".new");
        f.getParentFile().mkdirs();
        try {
            JSONArray list = new JSONArray();
            for (Entry e : sEntries) {
                JSONObject o = new JSONObject();
                o.put("name", e.name);
                o.put("type", e.type);
                if (e.password != null) o.put("password", e.password);
                if (e.previousName != null) o.put("previousName", e.previousName);
                o.put("data", new JSONObject(e.data));
                o.put("tokens", new JSONObject(e.tokens));
                list.put(o);
            }
            try (FileOutputStream out = new FileOutputStream(next)) {
                out.write(new JSONObject().put("accounts", list).toString().getBytes("UTF-8"));
                out.getFD().sync();
            }
            if (!next.renameTo(f)) throw new java.io.IOException("cannot rename " + next + " to " + f);
            sTime = f.lastModified();
            sLength = f.length();
            return true;
        } catch (Exception ex) {
            android.util.Log.e("Megler", "accounts: " + f + " cannot be written", ex);
            next.delete();
            return false;
        }
    }
    private static Entry find(Account a) {
        refresh();
        for (Entry e : sEntries) if (e.is(a)) return e;
        return null;
    }

    private static RandomAccessFile sLease;
    private static boolean sNotifyPending;
    private static void begin() {
        File path = new File(file().getParentFile(), "accounts.lock");
        if (!path.getParentFile().isDirectory() && !path.getParentFile().mkdirs() && !path.getParentFile().isDirectory())
            throw new IllegalStateException("Cannot create accounts directory");
        try {
            RandomAccessFile lease = new RandomAccessFile(path, "rw");
            try {
                int error = Native.lockSharedPreference(lease);
                if (error != 0) throw new java.io.IOException("accounts lock failed: errno " + error);
                sLease = lease;
                sTime = -1;
                sLength = -1;
                refresh();
            } catch (RuntimeException | java.io.IOException failure) {
                sLease = null;
                try { lease.close(); } catch (java.io.IOException close) { failure.addSuppressed(close); }
                throw failure;
            }
        } catch (java.io.IOException failure) {
            throw new IllegalStateException("Cannot lock accounts", failure);
        }
    }
    private static void end() {
        RandomAccessFile lease = sLease;
        sLease = null;
        try { lease.close(); }
        catch (java.io.IOException failure) { throw new IllegalStateException("Cannot release accounts lock", failure); }
        if (sNotifyPending) {
            sNotifyPending = false;
            changed();
        }
    }

    // ---- the accounts

    public static synchronized Account[] accounts(String type) {
        refresh();
        ArrayList<Account> out = new ArrayList<>();
        for (Entry e : sEntries) if (type == null || type.equals(e.type)) out.add(new Account(e.name, e.type));
        return out.toArray(new Account[0]);
    }
    public static synchronized boolean exists(Account a) { return find(a) != null; }
    public static synchronized boolean add(Account a, String password, Bundle userData) {
        if (a == null) return false;
        try { begin(); }
        catch (IllegalStateException failure) { android.util.Log.e("Megler", "accounts: cannot begin add", failure); return false; }
        try {
            if (find(a) != null) return false;
            Entry e = new Entry();
            e.name = a.name;
            e.type = a.type;
            e.password = password;
            if (userData != null) for (String k : userData.keySet()) e.data.put(k, userData.getString(k));
            sEntries.add(e);
            if (!save()) {
                sEntries.remove(e);
                return false;
            }
            android.util.Log.i("Megler", "accounts: added " + a.type + " account");
            return true;
        } finally { end(); }
    }
    public static synchronized boolean remove(Account a) {
        try { begin(); }
        catch (IllegalStateException failure) { android.util.Log.e("Megler", "accounts: cannot begin removal", failure); return false; }
        try {
            Entry e = find(a);
            if (e == null) return false;
            int index = sEntries.indexOf(e);
            sEntries.remove(index);
            if (!save()) {
                sEntries.add(index, e);
                return false;
            }
            android.util.Log.i("Megler", "accounts: removed " + a.type + " account");
            return true;
        } finally { end(); }
    }
    public static synchronized Account rename(Account a, String newName) {
        try { begin(); }
        catch (IllegalStateException failure) { android.util.Log.e("Megler", "accounts: cannot begin rename", failure); return null; }
        try {
            Entry e = find(a);
            if (e == null || newName == null || find(new Account(newName, a.type)) != null) return null;
            String oldName = e.name, oldPreviousName = e.previousName;
            LinkedHashMap<String, String> oldTokens = new LinkedHashMap<>(e.tokens);
            e.previousName = e.name;
            e.name = newName;
            e.tokens.clear();
            if (!save()) {
                e.name = oldName;
                e.previousName = oldPreviousName;
                e.tokens.putAll(oldTokens);
                return null;
            }
            return new Account(newName, a.type);
        } finally { end(); }
    }
    public static synchronized String previousName(Account a) { Entry e = find(a); return e == null ? null : e.previousName; }
    public static synchronized String password(Account a) { Entry e = find(a); return e == null ? null : e.password; }
    public static synchronized void setPassword(Account a, String password) {
        begin();
        try {
            Entry e = find(a);
            if (e == null) return;
            String oldPassword = e.password;
            LinkedHashMap<String, String> oldTokens = new LinkedHashMap<>(e.tokens);
            e.password = password;
            e.tokens.clear();
            if (!save()) {
                e.password = oldPassword;
                e.tokens.putAll(oldTokens);
                throw new IllegalStateException("Cannot persist account password");
            }
            if (password == null && oldPassword != null)
                android.util.Log.w("Megler", "accounts: password cleared for a " + a.type + " account");
        } finally { end(); }
    }
    public static synchronized String userData(Account a, String key) { Entry e = find(a); return e == null ? null : e.data.get(key); }
    public static synchronized void setUserData(Account a, String key, String value) {
        if (key == null) return;
        begin();
        try {
            Entry e = find(a);
            if (e == null) return;
            boolean present = e.data.containsKey(key);
            String oldValue = e.data.get(key);
            if (value == null) e.data.remove(key); else e.data.put(key, value);
            if (!save()) {
                if (present) e.data.put(key, oldValue); else e.data.remove(key);
                throw new IllegalStateException("Cannot persist account user data");
            }
        } finally { end(); }
    }
    public static synchronized String token(Account a, String type) { Entry e = find(a); return e == null ? null : e.tokens.get(type); }
    public static synchronized void setToken(Account a, String type, String token) {
        if (type == null) return;
        begin();
        try {
            Entry e = find(a);
            if (e == null) return;
            boolean present = e.tokens.containsKey(type);
            String oldValue = e.tokens.get(type);
            if (token == null) e.tokens.remove(type); else e.tokens.put(type, token);
            if (!save()) {
                if (present) e.tokens.put(type, oldValue); else e.tokens.remove(type);
                throw new IllegalStateException("Cannot persist account token");
            }
        } finally { end(); }
    }
    /** Forgets a token wherever accounts of the type keep it. */
    public static synchronized void invalidateToken(String accountType, String token) {
        if (token == null) return;
        begin();
        try {
            boolean any = false;
            LinkedHashMap<Entry, LinkedHashMap<String, String>> previous = new LinkedHashMap<>();
            for (Entry e : sEntries) {
                if (accountType != null && !accountType.equals(e.type)) continue;
                if (e.tokens.containsValue(token)) {
                    previous.put(e, new LinkedHashMap<>(e.tokens));
                    e.tokens.values().removeIf(token::equals);
                    any = true;
                }
            }
            if (any && !save()) {
                for (Map.Entry<Entry, LinkedHashMap<String, String>> old : previous.entrySet()) {
                    old.getKey().tokens.clear();
                    old.getKey().tokens.putAll(old.getValue());
                }
                throw new IllegalStateException("Cannot persist account token invalidation");
            }
        } finally { end(); }
    }

    // ---- who hears that they changed

    /** A listener (AccountManager's), told on the main thread when the accounts changed, here or in another process. */
    public static void listen(Runnable listener, boolean on) {
        synchronized (sListeners) {
            if (on && !sListeners.contains(listener)) sListeners.add(listener);
            if (!on) sListeners.remove(listener);
            if (!sListeners.isEmpty() && !sWatching) { sWatching = true; watch().postDelayed(WATCHER, 2000); }
        }
    }
    private static boolean sWatching;
    /** The main thread, where the listeners are told and the broadcasts sent, as Android's AccountManager tells them. */
    private static final android.os.Handler MAIN = new android.os.Handler(android.os.Looper.getMainLooper());
    /*
     * The file is looked at on a thread of its own, not the main thread: the look takes the accounts' lock, which another
     * thread may hold for long -- Google Play services' token calls in the app's process, an authenticator's description read
     * from its package's resources. TikTok Lite's main thread (Lumia 650, 0.1.0.675) spent a quarter of its time waiting for
     * it there, every two seconds, and drew a frame in 130 to 340 ms.
     */
    private static android.os.Handler sWatch;
    private static android.os.Handler watch() {
        synchronized (sListeners) {
            if (sWatch == null) {
                android.os.HandlerThread t = new android.os.HandlerThread("megler-accounts");
                t.setDaemon(true);
                t.start();
                sWatch = new android.os.Handler(t.getLooper());
            }
            return sWatch;
        }
    }
    /** While someone listens, the file is looked at every two seconds: another process (microG's sign-in) may add an account. */
    private static final Runnable WATCHER = new Runnable() {
        public void run() {
            boolean changed;
            synchronized (Accounts.class) { changed = refresh(); }
            if (changed) changed();
            synchronized (sListeners) {
                sWatching = !sListeners.isEmpty();
                if (sWatching) watch().postDelayed(this, 2000);
            }
        }
    };
    /* The accounts the last change was told of (first: those first read): what is gone since is told as removed. */
    private static ArrayList<Account> sTold;
    /* And their passwords then (as hashes): a password set is told too, as Android tells it (setPassword). */
    private static String sToldPasswords;
    private static String passwords() {
        StringBuilder sb = new StringBuilder();
        for (Entry e : sEntries) sb.append(e.password == null ? "-" : Integer.toHexString(e.password.hashCode())).append(',');
        return sb.toString();
    }
    private static ArrayList<Account> current() {
        ArrayList<Account> now = new ArrayList<>();
        for (Entry e : sEntries) now.add(new Account(e.name, e.type));
        return now;
    }
    private static void changed() {
        ArrayList<Runnable> all;
        final ArrayList<Account> gone = new ArrayList<>(), came = new ArrayList<>();
        synchronized (Accounts.class) {
            ArrayList<Account> now = current();
            String passwords = passwords();
            /*
             * Only a change of the accounts themselves or of a password, as on Android (AccountManagerService): user data and
             * auth tokens set are told to no one. Each was told as LOGIN_ACCOUNTS_CHANGED, and Google Play services sets them
             * all the time: Gmail ran its LoginAccountsChangedJob over and over, its account looked at again each time, and
             * its refresh went on for good (package 512).
             */
            if (sTold != null && sTold.equals(now) && passwords.equals(sToldPasswords)) return;
            if (sTold != null) for (Account a : sTold) if (!now.contains(a)) gone.add(a);
            if (sTold != null) for (Account a : now) if (!sTold.contains(a)) came.add(a);
            sTold = now;
            sToldPasswords = passwords;
        }
        synchronized (sListeners) { all = new ArrayList<>(sListeners); }
        for (Runnable r : all) MAIN.post(r);
        // An account added is synced by the app's adapters of its type, as Android's SyncManager syncs it (megler.Syncs).
        for (Account a : came) Syncs.added(a);
        Context app = AppRunner.application() != null ? AppRunner.application() : ContextImpl.app();
        if (app != null) MAIN.post(() -> {
            Broadcasts.send(app, new Intent(android.accounts.AccountManager.LOGIN_ACCOUNTS_CHANGED_ACTION));
            Broadcasts.send(app, new Intent(android.accounts.AccountManager.ACTION_VISIBLE_ACCOUNTS_CHANGED));
            /*
             * And to Google Play services, as Android's system sends them there. GmsCore's receiver of LOGIN_ACCOUNTS_CHANGED
             * tells apps which Google account came or went (GOOGLE_ACCOUNT_CHANGE): that is how Play Store hears its account
             * was removed. Without it Play Store went back to the removed account and ended (MainActivity.x).
             */
            MicroG.sendAsSystem(new Intent(android.accounts.AccountManager.LOGIN_ACCOUNTS_CHANGED_ACTION));
            // Each account removed, as Android 8 and later tell it: to the app, and to Google Play services.
            for (Account a : gone) {
                Intent removed = new Intent(android.accounts.AccountManager.ACTION_ACCOUNT_REMOVED)
                        .putExtra(android.accounts.AccountManager.KEY_ACCOUNT_NAME, a.name)
                        .putExtra(android.accounts.AccountManager.KEY_ACCOUNT_TYPE, a.type);
                Broadcasts.send(app, new Intent(removed).setPackage(app.getPackageName()));
                MicroG.sendAsSystem(removed);
            }
        });
    }

    // ---- the authenticators

    /** An authenticator: what it is, the intent its service is bound with, and whether it is microG's. */
    public static final class Authenticator {
        public final AuthenticatorDescription description;
        public final Intent intent;
        public final boolean microG;
        Authenticator(AuthenticatorDescription d, Intent i, boolean m) { description = d; intent = i; microG = m; }
    }

    /*
     * The authenticators are read once. Their descriptions come from their packages' account-authenticator XML (Google Play
     * services' resources, for microG's), and they were read again at every getAuthToken and every account type asked about,
     * holding the accounts' lock, which every account call and the file's watch waited for. They have a lock of their own now,
     * and are kept once both Google Play services' context and the app's were there to read them with.
     */
    private static final Object AUTHENTICATORS = new Object();
    private static ArrayList<Authenticator> sAuthenticators;

    public static ArrayList<Authenticator> authenticators() {
        synchronized (AUTHENTICATORS) {
            if (sAuthenticators != null) return new ArrayList<>(sAuthenticators);
            ArrayList<Authenticator> out = new ArrayList<>();
            Context gms = MicroG.context(GooglePackages.GMS);
            for (ServiceInfo s : MicroG.services(AUTHENTICATOR_ACTION)) {
                Authenticator a = describe(gms, s.packageName, s.name, s.metaData, true);
                if (a != null) out.add(a);
            }
            Context app = AppRunner.application() != null ? AppRunner.application() : ContextImpl.app();
            for (Manifest.Component c : Manifest.services) {
                if (!c.enabled) continue;
                boolean listed = false;
                for (Manifest.Filter f : c.filters) listed |= f.actions.contains(AUTHENTICATOR_ACTION);
                if (!listed) continue;
                Authenticator a = describe(app, Native.packageName(), c.name, c.metaData, false);
                if (a != null) out.add(a);
            }
            if (gms != null && app != null) sAuthenticators = new ArrayList<>(out);
            return out;
        }
    }
    public static Authenticator authenticator(String type) {
        if (type == null) return null;
        for (Authenticator a : authenticators()) if (type.equals(a.description.type)) return a;
        return null;
    }
    /** An authenticator's description out of its account-authenticator XML, read with its package's resources. */
    private static Authenticator describe(Context owner, String pkg, String service, Bundle metaData, boolean microG) {
        int xml = metaData == null ? 0 : metaData.getInt(AUTHENTICATOR_ACTION, 0);
        if (owner == null || xml == 0) return null;
        try (XmlResourceParser p = owner.getResources().getXml(xml)) {
            int event;
            while ((event = p.next()) != XmlResourceParser.END_DOCUMENT) {
                if (event != XmlResourceParser.START_TAG || !"account-authenticator".equals(p.getName())) continue;
                String type = p.getAttributeValue(NS, "accountType");
                // A reference to a string resolved, as Android's TypedArray.getString does: MicroG RE's is
                // @string/var_authenticator_account_type, "app.revanced", and its sign-in was found for no account type.
                int typeRef = p.getAttributeResourceValue(NS, "accountType", 0);
                if (typeRef != 0) {
                    try { type = owner.getResources().getString(typeRef); } catch (Exception e) { return null; }
                }
                if (type == null) return null;
                AuthenticatorDescription d = new AuthenticatorDescription(type, pkg, p.getAttributeResourceValue(NS, "label", 0),
                    p.getAttributeResourceValue(NS, "icon", 0), p.getAttributeResourceValue(NS, "smallIcon", 0),
                    p.getAttributeResourceValue(NS, "accountPreferences", 0), p.getAttributeBooleanValue(NS, "customTokens", false));
                return new Authenticator(d, new Intent(AUTHENTICATOR_ACTION).setClassName(pkg, service), microG);
            }
        } catch (Exception e) {
            android.util.Log.w("Megler", "accounts: the authenticator " + service + " cannot be read: " + e);
        }
        return null;
    }
}
