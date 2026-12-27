// Megler: an APK an app wants installed, handed to Megler's installer (Native.installApk, megler.h's
// megler_system_host.install_apk), which asks the user and installs it as an app of the phone's own -- as Android hands
// it to its package installer.
//
// Two ways in, as on Android. An intent: ACTION_INSTALL_PACKAGE, or ACTION_VIEW of an APK (its type
// application/vnd.android.package-archive, or a name ending .apk, .apks or .xapk) with no activity of its own named --
// what a file manager, a browser's download or an app store opens; a file:// URI is the file itself, a content:// one (an
// androidx FileProvider's) is copied out of its provider into the app's cache first. And a PackageInstaller session
// (android.content.pm.PackageInstaller): the files written into it, committed; one file is that APK, several are one app's
// base and splits -- what Google Play installs of an app built as a bundle -- handed over as one .apks file of them, which
// Megler's installer unpacks as it does a bundle from the file manager (the splits for this phone's screen, languages and
// processor). The files go by the app's package name (<package>.apk, <package>.apks), not by the names the app wrote them
// under: Google Play's are "stream..<package>", which Megler's link refuses for its "..". The dex metadata Google Play
// writes beside an app's APKs (a .dm file: ART's profile) is kept in the session and not handed over: Megler's installer
// takes APKs.
//
// A committed session is told its outcome through its IntentSender as Android tells it, once there is one: STATUS_SUCCESS
// when the phone's apps (PhoneApps) have the app at the APK's version -- Google Play looks for that version as soon as it
// is told, and took a success told at once, while the user still had Megler's question before them, for a failed install
// ("installed version -1 is not equal to desired version") -- or what Megler wrote of it in the apps folder's installs/
// (Native.appInstall): the user's no (STATUS_FAILURE_ABORTED), an app that cannot run here (STATUS_FAILURE_INCOMPATIBLE),
// an install that failed (STATUS_FAILURE). Then the session is gone, its files too. ACTION_PACKAGE_ADDED (and
// ACTION_PACKAGE_REPLACED for an update) comes before, as on Android, from megler.PhoneApps, which has just seen the app.
//
// And an app uninstalled, as Android's package installer uninstalls one: PackageInstaller.uninstall (Google Play's
// Uninstall), or an intent, ACTION_DELETE or ACTION_UNINSTALL_PACKAGE of package:<name>. Megler is asked
// (Native.uninstallApp). On Aurora the host asks the user to remove the standalone application and publishes a result
// after the instructions close; only a verified removal reports STATUS_SUCCESS. Other hosts retain the phone-app
// list and uninstall-result protocol. PackageManager.deletePackage reports the corresponding delete observer result.
//
// A session not yet committed outlives the process that made it, as Android's do (they are the system's, not the app's): its
// folder keeps what it is (RECORD), and the next run of the app has it again (restore) -- getMySessions lists it,
// getSessionInfo and openSession find it, its files written are there -- until it is committed or abandoned, or three days
// pass, as Android keeps one. The folders are in the app's data folder (.megler-sessions), not its cache, which "Clear
// cache" empties: Android keeps an app's sessions apart from it. Google Play makes a session at the start of a download and goes on with it when it starts
// anew; Windows ended it while it was out of sight, and it found its session "closed", failed the install (status 5426, "No
// open Session ... was found") and with it TikTok Lite's feature module (issue #6).
//
// What a run leaves when its process ends before a session's outcome -- a committed session's files, a handed APK's copy, and
// the sessions earlier versions kept in the cache -- the next run removes at its start (sweep).
package megler;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public final class Installs {
    static final String APK_TYPE = "application/vnd.android.package-archive";
    private static final int MAX_SESSION_APKS = 97; // Base plus MG_APK_MAX_SPLITS.
    private Installs() {}

    public static boolean hasInstallStatusProtocol() {
        String apps = Native.appsList();
        return apps != null && apps.startsWith("MEGLER_INSTALL_STATUS_V1\n");
    }

    private static String requestName(String pkg, long version) {
        return requestName(pkg, version, false);
    }

    private static String requestName(String pkg, long version, boolean bundle) {
        return "request_" + java.util.UUID.randomUUID().toString().replace("-", "") +
            (pkg == null ? "" : "_" + version + "_" + pkg) + (bundle ? ".apks" : ".apk");
    }

    private static String requestName(String pkg, long version, String extension) {
        return "request_" + java.util.UUID.randomUUID().toString().replace("-", "") +
            (pkg == null ? "" : "_" + version + "_" + pkg) + "." + extension;
    }

    public interface Installed { void done(int status, String message); }
    private static boolean sIntentActive;

    /** The Aurora status protocol returns only an actual install result, not a handoff. */
    public static void installWithOutcome(final Context from, Intent i, Installed done) {
        final Uri uri = i.getData();
        if (from == null) {
            done.done(1, "The requesting app is unavailable");
            return;
        }
        final String displayName = nameOf(from, uri).toLowerCase(java.util.Locale.ROOT);
        if (displayName.endsWith(".apks") || displayName.endsWith(".apkm")) {
            done.done(7, "Split APK bundles are not supported");
            return;
        }
        final boolean xapk = displayName.endsWith(".xapk");
        synchronized (Installs.class) {
            if (sIntentActive) {
                done.done(1, "Another installation is in progress");
                return;
            }
            if (!Native.installActivityBegin()) {
                done.done(1, "The installer is shutting down");
                return;
            }
            sIntentActive = true;
        }
        new Thread(() -> {
            File copy = null;
            try {
                String path;
                if ("file".equals(uri.getScheme())) {
                    path = uri.getPath();
                } else {
                    File dir = new File(from.getCacheDir(), "megler-install");
                    if (!dir.isDirectory() && !dir.mkdirs()) throw new java.io.IOException("cannot create cache");
                    copy = File.createTempFile("request-", xapk ? ".xapk" : ".apk", dir);
                    try (InputStream in = from.getContentResolver().openInputStream(uri);
                         OutputStream out = new FileOutputStream(copy)) {
                        if (in == null) throw new java.io.IOException("cannot open content");
                        byte[] buffer = new byte[65536];
                        long total = 0;
                        for (int n; (n = in.read(buffer)) != -1;) {
                            if (n == 0) throw new java.io.IOException("content stream made no progress");
                            total += n;
                            if (total > 512L * 1024 * 1024) throw new java.io.IOException("APK is too large");
                            out.write(buffer, 0, n);
                        }
                    }
                    path = copy.getPath();
                }
                String name = xapk ? requestName(null, 0, "xapk") : requestName(null, 0);
                if (!Native.installApk(path, name)) {
                    done.done(1, "Megler could not take the request");
                    return;
                }
                awaitStatus(name, null, 0, done);
            } catch (java.io.IOException | SecurityException e) {
                android.util.Log.w("Megler", "install: could not read requested APK: " + e);
                done.done(1, "Could not read the requested APK");
            } finally {
                if (copy != null && !copy.delete()) android.util.Log.w("Megler", "install: could not remove temporary APK");
                synchronized (Installs.class) { sIntentActive = false; }
                Native.installActivityEnd();
            }
        }, "Megler install intent").start();
    }

    private static void awaitStatus(String name, String pkg, long version, Installed done) {
        long until = android.os.SystemClock.uptimeMillis() + AWAIT_MS;
        boolean installed = false;
        while (android.os.SystemClock.uptimeMillis() < until) {
            if (installed) {
                PhoneApps.App app = PhoneApps.find(pkg);
                if (app != null && (app.versionCode & 0xffffffffL) == version) {
                    completeAcknowledged(name, done, 0, "The APK was added to the manager library");
                    return;
                }
            }
            String now = outcome(name);
            if (!installed && now != null) {
                String[] fields = now.split("\t", 3);
                String what = fields.length > 1 ? fields[1] : "failed";
                String why = fields.length > 2 ? fields[2] : what;
                int code = "installed".equals(what) ? 0 : "declined".equals(what) ? 3 :
                           "incompatible".equals(what) ? 7 : 1;
                if (code != 0 || pkg == null) {
                    completeAcknowledged(name, done, code, why);
                    return;
                }
                installed = true;
            }
            try {
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                break;
            }
        }
        completeAcknowledged(name, done, 1, "Megler did not return an installation result");
    }

    private static void completeAcknowledged(String name, Installed done, int code, String message) {
        done.done(code, message);
        boolean posted = new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            if (!Native.acknowledgeInstall(name))
                android.util.Log.w("Megler", "install: could not acknowledge the result");
        });
        if (!posted) android.util.Log.w("Megler", "install: could not schedule result acknowledgement");
    }

    /** Whether `i` asks to uninstall an app (package:<name>), and no activity of the app's own is named for it. */
    public static boolean isUninstall(Intent i) {
        if (i == null || i.getComponent() != null || i.getData() == null || !"package".equals(i.getData().getScheme())) return false;
        return Intent.ACTION_DELETE.equals(i.getAction()) || "android.intent.action.UNINSTALL_PACKAGE".equals(i.getAction());
    }

    /** Whether `i` asks to install an APK, and no activity of the app's own is named for it. */
    public static boolean isInstall(Context context, Intent i) {
        if (i == null || i.getComponent() != null) return false;
        Uri u = i.getData();
        if (u == null || !("file".equals(u.getScheme()) || "content".equals(u.getScheme()))) return false;
        if ("android.intent.action.INSTALL_PACKAGE".equals(i.getAction())) return true;
        if (!Intent.ACTION_VIEW.equals(i.getAction())) return false;
        String type = i.getType();
        if (APK_TYPE.equals(type)) return true;
        String name = contentName(context, u).toLowerCase(java.util.Locale.ROOT);
        return name.endsWith(".apk") || name.endsWith(".apks") || name.endsWith(".xapk");
    }

    /** Hands the APK of an install intent to Megler, off the main thread when it is to be copied out of a provider. */
    public static void install(final Context from, Intent i) {
        final Uri u = i.getData();
        if ("file".equals(u.getScheme())) {
            String path = u.getPath();
            Native.installApk(path, new File(path).getName());
            return;
        }
        new Thread(() -> {
            String name = nameOf(from, u);
            File dir = new File(from.getCacheDir(), "megler-install");
            dir.mkdirs();
            File out = new File(dir, name);
            try (InputStream in = from.getContentResolver().openInputStream(u); OutputStream o = new FileOutputStream(out)) {
                if (in == null) throw new java.io.FileNotFoundException(u.toString());
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0;) o.write(buf, 0, n);
            } catch (Exception e) {
                android.util.Log.w("Megler", "install: " + u + " could not be read: " + e);
                return;
            }
            Native.installApk(out.getPath(), name);
        }, "Megler install").start();
    }

    private static String contentName(Context context, Uri u) {
        if ("content".equals(u.getScheme()) && context != null) {
            try (Cursor cursor = context.getContentResolver().query(
                    u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                    if (column >= 0) {
                        String name = cursor.getString(column);
                        if (name != null && !name.isEmpty())
                            return name.replace('/', '_').replace('\\', '_');
                    }
                }
            } catch (RuntimeException e) {
                android.util.Log.w("Megler", "install: could not read content display name", e);
            }
        }
        String last = u.getLastPathSegment();
        if (last == null || last.isEmpty()) last = "app";
        return last.replace('/', '_').replace('\\', '_');
    }

    /** A file's name for a content:// URI, made an .apk's when it has no known APK extension. */
    private static String nameOf(Context context, Uri u) {
        String last = contentName(context, u);
        String lower = last.toLowerCase(java.util.Locale.ROOT);
        return lower.endsWith(".apk") || lower.endsWith(".apks") || lower.endsWith(".xapk") || lower.endsWith(".apkm") ? last : last + ".apk";
    }

    // ---- PackageInstaller's sessions

    /** A session: its private folder, the files written into it and what it was made for. */
    public static final class Session {
        final int id;
        final File dir;
        final String packageName;
        final boolean inherit;
        final long createdAt;
        boolean committed;
        boolean activityTracked;
        private int openHandles;
        boolean preapproval;
        /*
         * The names the app wrote its files under (openWrite), and the file each is in the folder: getNames gives the names
         * back as they were written, as Android's does. Play Store checks them against the artifacts it wrote
         * ("config.armeabi_v7a"), and its every install ended "Session doesn't contain resources of required artifacts"
         * (status 6573) while the folder's names, an .apk added, were given (package 554).
         */
        final java.util.LinkedHashMap<String, String> written = new java.util.LinkedHashMap<>();
        Session(int id, File dir, String packageName, boolean inherit, long createdAt) {
            this.id = id;
            this.dir = dir;
            this.packageName = packageName;
            this.inherit = inherit;
            this.createdAt = createdAt;
        }
        public int id() { return id; }
        public boolean inherit() { return inherit; }
        public String packageName() { return packageName; }
        public long createdAt() { return createdAt; }
        public synchronized boolean committed() { return committed; }
        public synchronized boolean active() { return openHandles != 0 || committed; }
        public synchronized void opened() { open(); }
        public synchronized void closed() { close(); }
        private synchronized void open() { openHandles++; }
        public synchronized void close() {
            if (openHandles == 0) throw new IllegalStateException("No open handle for session " + id);
            openHandles--;
        }
    }

    private static final java.util.HashMap<Integer, Session> sSessions = new java.util.HashMap<>();
    private static final String SESSION_PREFIX = "megler-session-";
    private static final String SESSION_RECORD = ".open-session";
    private static final long SESSION_MAX_AGE_MS = 3L * 24 * 60 * 60 * 1000;
    private static final int MAX_RECORD_BYTES = 1024 * 1024;
    private static final java.util.Random sSessionIds = new java.util.Random();
    private static RandomAccessFile sStoreLease;
    private static File sSessionStore;

    public static synchronized int create(String packageName, boolean inherit) {
        restoreSessions(true);
        for (int attempt = 0; attempt < 32; attempt++) {
            int id = sSessionIds.nextInt(Integer.MAX_VALUE - 1) + 1;
            File dir = new File(sSessionStore, SESSION_PREFIX + id);
            if (sSessions.containsKey(id)) continue;
            if (!dir.mkdir()) {
                if (dir.exists() || Files.isSymbolicLink(dir.toPath())) continue;
                throw new IllegalStateException("Could not create install session directory");
            }
            Session session = new Session(id, dir, packageName, inherit, System.currentTimeMillis());
            try {
                saveSession(session);
            } catch (IOException e) {
                deleteTree(dir);
                throw new IllegalStateException("Could not save install session " + id, e);
            }
            sSessions.put(id, session);
            android.util.Log.i("Megler", "install: session " + id + " made" + (packageName != null ? " for " + packageName : ""));
            if (inherit) android.util.Log.i("Megler", "ACL install: inherited guest install session created");
            return id;
        }
        throw new IllegalStateException("Could not allocate an install session ID");
    }

    public static synchronized Session session(int id) {
        restoreSessions(false);
        return sSessions.get(id);
    }

    private static File record(Session session) { return new File(session.dir, SESSION_RECORD); }

    private static void saveSession(Session session) throws IOException {
        byte[] bytes;
        try {
            JSONObject state = new JSONObject().put("createdAt", session.createdAt).put("package", session.packageName)
                    .put("inherit", session.inherit);
            JSONArray files = new JSONArray();
            for (String name : session.written.keySet()) files.put(name);
            bytes = state.put("files", files).toString().getBytes(StandardCharsets.UTF_8);
        } catch (JSONException e) {
            throw new IOException("Invalid install session metadata", e);
        }
        if (bytes.length > MAX_RECORD_BYTES) throw new IOException("Install session metadata is too large");
        File next = File.createTempFile(".next-", null, session.dir);
        try {
            try (FileOutputStream out = new FileOutputStream(next)) {
                out.write(bytes);
                out.getFD().sync();
            }
            Files.move(next.toPath(), record(session).toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            if (next.exists() && !next.delete()) android.util.Log.w("Megler", "install: could not remove temporary session record");
        }
    }

    // Called with Installs.class held; a persistent sidecar excludes an overlapping runtime using the same data directory.
    private static void restoreSessions(boolean create) {
        if (sStoreLease != null) return;
        Context app = AppRunner.application();
        if (app == null) {
            if (create) throw new IllegalStateException("No application owns the install session");
            return;
        }
        File root = new File(app.getDataDir(), ".megler-sessions");
        if (!create && !root.exists() && !Files.isSymbolicLink(root.toPath())) return;
        if (Files.isSymbolicLink(root.toPath()) || (!root.isDirectory() && !root.mkdir() && !root.isDirectory()))
            throw new IllegalStateException("Could not open private install session storage");
        File owner = new File(root, ".owner.lock");
        if (Files.isSymbolicLink(owner.toPath())) throw new IllegalStateException("Invalid install session lock");
        try {
            RandomAccessFile lease = new RandomAccessFile(owner, "rw");
            boolean retained = false;
            try {
                // Use the descriptor-based host lock; guest FileChannel locks are process-local.
                int error = Native.lockSharedPreference(lease);
                if (error != 0) throw new IOException("Install session storage is locked or unavailable: errno " + error);
                File[] dirs = root.listFiles((d, n) -> n.startsWith(SESSION_PREFIX));
                if (dirs == null) throw new IOException("Could not list private install session storage");
                long now = System.currentTimeMillis();
                for (File dir : dirs) restoreSession(dir, now);
                if (!sSessions.isEmpty())
                    android.util.Log.i("Megler", "ACL install: restored open guest install sessions");
                sSessionStore = root;
                sStoreLease = lease;
                retained = true;
            } finally {
                if (!retained) lease.close();
            }
        } catch (IOException e) {
            throw new IllegalStateException("Could not open private install session storage", e);
        }
    }

    private static void restoreSession(File dir, long now) {
        String suffix = dir.getName().substring(SESSION_PREFIX.length());
        if (!suffix.matches("[1-9][0-9]{0,9}") || !dir.isDirectory() || Files.isSymbolicLink(dir.toPath())) return;
        try {
            int id = Integer.parseInt(suffix);
            File metadata = new File(dir, SESSION_RECORD);
            File bundle = new File(dir.getParentFile(), dir.getName() + ".apks");
            if (Files.isSymbolicLink(metadata.toPath())) throw new IOException("Invalid session record");
            if (!metadata.exists()) {
                deleteTree(bundle);
                deleteTree(dir);
                return;
            }
            if (!metadata.isFile() || metadata.length() > MAX_RECORD_BYTES) throw new IOException("Invalid session record");
            JSONObject state = new JSONObject(new String(Files.readAllBytes(metadata.toPath()), StandardCharsets.UTF_8));
            long createdAt = state.getLong("createdAt");
            if (createdAt <= 0) throw new IOException("Invalid session timestamp");
            if (now - createdAt > SESSION_MAX_AGE_MS) {
                deleteTree(bundle);
                deleteTree(dir);
                return;
            }
            Session session = new Session(id, dir, state.has("package") ? state.getString("package") : null,
                    state.has("inherit") && state.getBoolean("inherit"), createdAt);
            JSONArray files = state.getJSONArray("files");
            for (int i = 0; i < files.length(); i++) {
                String name = files.getString(i);
                String file = sessionFileName(name);
                if (session.written.containsValue(file) || !regularFile(new File(dir, file)))
                    throw new IOException("Invalid or missing session file");
                session.written.put(name, file);
            }
            sSessions.put(id, session);
        } catch (IOException | JSONException | NumberFormatException e) {
            android.util.Log.w("Megler", "install: could not restore session " + suffix, e);
        }
    }

    private static boolean sLoggedSessionOpen;
    public static synchronized Session openSession(int id) {
        Session session = session(id);
        if (session == null) throw new SecurityException("Session " + id + " is not there");
        session.open();
        if (!sLoggedSessionOpen) {
            sLoggedSessionOpen = true;
            android.util.Log.i("Megler", "ACL install: opened a guest install session");
        }
        return session;
    }

    public static synchronized java.util.List<Integer> ids() {
        restoreSessions(false);
        return new java.util.ArrayList<>(sSessions.keySet());
    }

    private static String sessionFileName(String name) throws IOException {
        if (name == null || name.isEmpty() || name.indexOf('\0') >= 0) throw new IOException("Invalid session file name");
        String file = name.replace('/', '_').replace('\\', '_');
        String lower = file.toLowerCase(Locale.ROOT);
        return lower.endsWith(".apk") || lower.endsWith(".dm") ? file : file + ".apk";
    }

    private static boolean regularFile(File file) {
        return !Files.isSymbolicLink(file.toPath()) && file.isFile();
    }

    public static synchronized OutputStream openWrite(int id, String name) throws IOException {
        Session s = session(id);
        if (s == null) throw new SecurityException("no session " + id);
        if (s.committed()) throw new IllegalStateException("Session " + id + " is already committed");
        String file = sessionFileName(name);
        boolean newlyTracked = !s.activityTracked;
        if (newlyTracked) {
            if (!Native.installActivityBegin()) throw new IOException("The installer is shutting down");
            s.activityTracked = true;
        }
        File path = new File(s.dir, file);
        try {
            synchronized (s.written) {
                boolean known = s.written.containsKey(name);
                if ((!known && s.written.containsValue(file)) || Files.isSymbolicLink(path.toPath()))
                    throw new IOException("Invalid or conflicting session file " + name);
                FileOutputStream stream = new FileOutputStream(path);
                if (!known) {
                    s.written.put(name, file);
                    try {
                        saveSession(s);
                    } catch (IOException e) {
                        s.written.remove(name);
                        try {
                            stream.close();
                        } catch (IOException closeError) {
                            e.addSuppressed(closeError);
                        }
                        if (!path.delete()) android.util.Log.w("Megler", "install: could not roll back session file");
                        throw e;
                    }
                }
                return stream;
            }
        } catch (IOException | RuntimeException e) {
            if (newlyTracked) endSessionActivity(s);
            throw e;
        }
    }

    public static String[] names(int id) {
        Session s = session(id);
        if (s == null) return new String[0];
        synchronized (s.written) {
            return s.written.keySet().toArray(new String[0]);
        }
    }

    /** A file the app wrote into the session, by the name it wrote it under (Session.openRead); null when there is none. */
    public static java.io.InputStream openRead(int id, String name) throws java.io.IOException {
        Session s = session(id);
        if (s == null || name == null) return null;
        String file;
        synchronized (s.written) { file = s.written.get(name); }
        if (file == null) return null;
        File f = new File(s.dir, file);
        return regularFile(f) ? new java.io.FileInputStream(f) : null;
    }

    /** The session's files to Megler: one APK, or the folder of one app's; then, once it has an outcome, that to `status`. */
    public static void commit(int id, android.content.IntentSender status) {
        Session s;
        synchronized (Installs.class) {
            s = session(id);
            if (s == null) return;
            synchronized (s) {
                if (s.committed) return;
                if (!s.activityTracked) {
                    if (!Native.installActivityBegin()) {
                        tell(status, id, s.packageName, PackageInstaller.STATUS_FAILURE, "The installer is shutting down");
                        return;
                    }
                    s.activityTracked = true;
                }
                if (!record(s).delete()) {
                    android.util.Log.w("Megler", "install: could not seal session " + id);
                    tell(status, id, s.packageName, PackageInstaller.STATUS_FAILURE_STORAGE, "Could not seal install session");
                    endSessionActivity(s);
                    return;
                }
                s.committed = true;
            }
        }
        File[] files;
        synchronized (s.written) {
            files = s.written.values().stream().filter(n -> n.toLowerCase(Locale.ROOT).endsWith(".apk"))
                    .map(n -> new File(s.dir, n)).toArray(File[]::new);
        }
        for (File file : files) {
            if (regularFile(file)) continue;
            finish(s, status, s.packageName, PackageInstaller.STATUS_FAILURE_INVALID, "A session APK is missing or invalid");
            return;
        }
        File base = files.length > 0 ? files[0] : null;
        for (File f : files) if (f.getName().equalsIgnoreCase("base.apk")) base = f;
        android.content.pm.PackageInfo apk = base != null ? ArchiveInfo.read(base.getPath()) : null;
        String pkg = s.packageName != null ? s.packageName : apk != null ? apk.packageName : null;
        if (hasInstallStatusProtocol()) {
            if (files.length > 1 || (s.inherit && files.length == 1)) {
                final File[] parts = files;
                new Thread(() -> {
                    if (parts.length > MAX_SESSION_APKS || apk == null || apk.packageName == null ||
                        (s.packageName != null && !s.packageName.equals(apk.packageName))) {
                        finish(s, status, pkg, 7, "The split APK session is invalid");
                        return;
                    }
                    long version = apk.versionCode & 0xffffffffL;
                    for (File part : parts) {
                        android.content.pm.PackageInfo info = ArchiveInfo.read(part.getPath());
                        if (info == null || !apk.packageName.equals(info.packageName) ||
                            (info.versionCode & 0xffffffffL) != version) {
                            finish(s, status, pkg, 7, "The split APK packages or versions do not match");
                            return;
                        }
                    }
                    File output = new File(s.dir.getParentFile(), s.dir.getName() + ".apks");
                    String name = requestName(apk.packageName, version, true);
                    try {
                        bundle(parts, output, true, s.inherit);
                    } catch (java.io.IOException e) {
                        android.util.Log.w("Megler", "install: cannot package split APK session: " + e);
                        finish(s, status, pkg, 1, "Could not package the split APK session");
                        return;
                    }
                    if (!Native.installApk(output.getPath(), name)) {
                        finish(s, status, pkg, 1, "Megler could not take the request");
                        return;
                    }
                    awaitStatus(name, s.inherit ? null : apk.packageName, version,
                                (code, message) -> finish(s, status, pkg, code, message));
                }, "Megler split install " + id).start();
                return;
            }
            if (files.length != 1 || apk == null || apk.packageName == null ||
                (s.packageName != null && !s.packageName.equals(apk.packageName))) {
                finish(s, status, pkg, 7, "The session APK is invalid or its package does not match");
                return;
            }
            long version = apk.versionCode & 0xffffffffL;
            String requestName = requestName(apk.packageName, version);
            if (!Native.installApk(files[0].getPath(), requestName)) {
                finish(s, status, pkg, 1, "Megler could not take the request");
                return;
            }
            new Thread(() -> awaitStatus(requestName, apk.packageName, version,
                                        (code, message) -> finish(s, status, pkg, code, message)),
                       "Megler install " + id).start();
            return;
        }
        // A phone maker's list of apps to install at setup (Play Store's restore of "android.autoinstalls.config.google.nexus"):
        // nothing an app on this phone needs, and the user is not asked about it; Play Store goes on without it.
        if (pkg != null && pkg.startsWith("android.autoinstalls.config.")) {
            android.util.Log.i("Megler", "install: session " + id + " for " + pkg + ", a phone maker's list of apps for setup, not installed");
            finish(s, status, pkg, 3 /* STATUS_FAILURE_ABORTED */, "not for this phone");
            return;
        }
        // A session that inherits the installed APKs and holds splits alone: they are added to the app's splits where it is
        // installed, as Android's installer does (Play Store adds an app's on-demand feature modules so). One that holds a
        // base too replaces the app, and goes Megler's way as a whole.
        if (s.inherit && pkg != null && files.length > 0 && addSplits(s, status, pkg, files)) return;
        long want = apk != null ? apk.versionCode & 0xffffffffL : -1;
        String name = (pkg != null ? pkg : "app") + (files.length > 1 ? ".apks" : ".apk");
        // what there is before Megler has it: the app at its version, if the phone has it, and what Megler last told of the name
        PhoneApps.App had = PhoneApps.find(pkg);
        long hadVersion = had != null ? had.versionCode : -1;
        String told = outcome(name);
        boolean handed = false;
        if (files.length == 1) handed = Native.installApk(files[0].getPath(), name);
        else if (files.length > 1) {
            File bundle = new File(s.dir.getParentFile(), s.dir.getName() + ".apks");
            try {
                bundle(files, bundle, false, false);
                handed = Native.installApk(bundle.getPath(), name);
            } catch (java.io.IOException e) {
                android.util.Log.w("Megler", "install: session " + id + "'s files could not be put in one bundle: " + e);
                bundle.delete();
            }
        }
        android.util.Log.i("Megler", "install: session " + id + " committed, " + files.length + " file(s) as " + name + ": "
            + (handed ? "Megler has it" + (want >= 0 ? ", version " + want + " awaited" : "") : "Megler could not take it"));
        if (!handed) {
            finish(s, status, pkg, 1 /* STATUS_FAILURE */, "Megler could not take it");
            return;
        }
        new Thread(() -> await(s, status, pkg, name, want, hadVersion, told), "Megler install " + id).start();
    }

    /*
     * Android 14's preapproval of a session (Session.requestUserPreapproval): the app asks, before it downloads, whether the
     * user lets it install the app it names, and is told through `status` -- STATUS_SUCCESS with EXTRA_PRE_APPROVAL, as Android
     * tells it once the user has said yes. The Aurora installer currently asks only for completed APKs at commit;
     * that future confirmation is not prior consent.
     */
    public static void preapprove(int id, String pkg, android.content.IntentSender status) {
        reportPreapprovalUnavailable(id, pkg, status);
    }

    /* How long a session waits for its outcome: the user's yes in Megler, then the install of an app of the phone's own. */
    private static final long AWAIT_MS = 30 * 60 * 1000L;

    /* Waits for the session's outcome (as the header tells), and tells it. */
    private static void await(Session s, android.content.IntentSender status, String pkg, String name, long want, long hadVersion, String told) {
        long until = android.os.SystemClock.uptimeMillis() + AWAIT_MS;
        while (android.os.SystemClock.uptimeMillis() < until) {
            PhoneApps.App a = PhoneApps.find(pkg);
            if (a != null && (want >= 0 ? (a.versionCode & 0xffffffffL) == want : a.versionCode != hadVersion)) {
                finish(s, status, pkg, 0 /* STATUS_SUCCESS */, "Megler installed it");
                return;
            }
            String now = outcome(name);
            if (now != null && !now.equals(told)) {
                // "<when>\t<what>\t<why>"
                String[] f = now.trim().split("\t", 3);
                String what = f.length > 1 ? f[1] : "failed", why = f.length > 2 ? f[2] : what;
                int code = "declined".equals(what) ? 3 /* STATUS_FAILURE_ABORTED */ : "incompatible".equals(what) ? 7 /* STATUS_FAILURE_INCOMPATIBLE */ : 1;
                finish(s, status, pkg, code, why);
                return;
            }
            try {
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                break;
            }
        }
        finish(s, status, pkg, 1 /* STATUS_FAILURE */, "Megler did not install it in " + AWAIT_MS / 60000 + " minutes");
    }

    /** The app `pkg` uninstalled by Megler, once the user says yes; then its outcome to `status` (null: to no one). */
    public static void uninstall(String pkg, android.content.IntentSender status) {
        uninstall(pkg, (code, message) -> tell(status, -1, pkg, code, message));
    }

    /** What an uninstall ended with: a PackageInstaller status (STATUS_SUCCESS, STATUS_FAILURE_ABORTED, STATUS_FAILURE). */
    public interface Uninstalled { void done(int status, String message); }

    /**
     * The app `pkg` uninstalled for PackageManager.deletePackage: `observer`, an IPackageDeleteObserver (the app's own
     * Stub; the platform's interface here has no methods), is told packageDeleted(pkg, returnCode) on the main thread.
     */
    public static void deleteObserved(String pkg, Object observer) {
        uninstall(pkg, (code, message) -> new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            if (observer == null) return;
            int returnCode = code == 0 ? 1 /* DELETE_SUCCEEDED */ : code == 3 ? -5 /* DELETE_FAILED_ABORTED */ : -1 /* DELETE_FAILED_INTERNAL_ERROR */;
            try {
                observer.getClass().getMethod("packageDeleted", String.class, int.class).invoke(observer, pkg, returnCode);
            } catch (ReflectiveOperationException e) {
                android.util.Log.w("Megler", "uninstall: " + pkg + "'s observer could not be told: " + e);
            }
        }));
    }

    /** The app `pkg` uninstalled by Megler, once the user says yes; then its outcome to `done`. */
    public static void uninstall(String pkg, Uninstalled done) {
        boolean known = pkg != null && PhoneApps.find(pkg) != null;
        if (pkg == null || (!known && !hasInstallStatusProtocol())) {
            android.util.Log.i("Megler", "uninstall: " + pkg + " is not one of the phone's apps");
            done.done(1 /* STATUS_FAILURE */, "Not installed");
            return;
        }
        String name = pkg + ".uninstall";
        String told = outcome(name);
        if (!Native.uninstallApp(pkg)) {
            done.done(1 /* STATUS_FAILURE */, "Megler could not be asked");
            return;
        }
        String manual = outcome(name);
        if (manual != null && manual.startsWith("ACL_UNINSTALL_V1\t")) {
            awaitManualUninstall(name, manual, done);
            return;
        }
        if (!known) {
            done.done(1 /* STATUS_FAILURE */, "Not installed");
            return;
        }
        android.util.Log.i("Megler", "uninstall: " + pkg + " asked of Megler");
        new Thread(() -> {
            long until = android.os.SystemClock.uptimeMillis() + AWAIT_MS;
            while (android.os.SystemClock.uptimeMillis() < until) {
                if (PhoneApps.find(pkg) == null) {
                    android.util.Log.i("Megler", "uninstall: " + pkg + " is gone");
                    done.done(0 /* STATUS_SUCCESS */, "Megler uninstalled it");
                    return;
                }
                String now = outcome(name);
                if (now != null && !now.equals(told)) {
                    String[] f = now.trim().split("\t", 3);
                    String what = f.length > 1 ? f[1] : "failed", why = f.length > 2 ? f[2] : what;
                    android.util.Log.i("Megler", "uninstall: " + pkg + " not uninstalled: " + why);
                    done.done("declined".equals(what) ? 3 /* STATUS_FAILURE_ABORTED */ : 1, why);
                    return;
                }
                try {
                    Thread.sleep(1000);
                } catch (InterruptedException e) {
                    break;
                }
            }
            done.done(1 /* STATUS_FAILURE */, "Megler did not uninstall it in " + AWAIT_MS / 60000 + " minutes");
        }, "Megler uninstall " + pkg).start();
    }

    private static void awaitManualUninstall(String name, String initial, Uninstalled done) {
        String[] fields = initial.split("\t", -1);
        if (fields.length != 3 || !fields[1].matches("request_[0-9a-f]{32}")) {
            done.done(1 /* STATUS_FAILURE */, "Invalid manual uninstall result");
            return;
        }
        final String token = fields[1];
        Thread waiter = new Thread(() -> {
            for (;;) {
                String result = outcome(name);
                String[] parts = result == null ? new String[0] : result.split("\t", -1);
                if (parts.length != 3 || !"ACL_UNINSTALL_V1".equals(parts[0]) || !token.equals(parts[1])) {
                    done.done(1 /* STATUS_FAILURE */, "Manual uninstall result unavailable");
                    return;
                }
                if (!"pending".equals(parts[2])) {
                    int code = "removed".equals(parts[2]) ? 0 :
                               "declined".equals(parts[2]) ? 3 : 1;
                    done.done(code, code == 0 ? "Application removed" :
                              code == 3 ? "Application was not removed" : "Removal could not be verified");
                    if (!new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
                        if (!Native.acknowledgeInstall(token))
                            android.util.Log.w("Megler", "uninstall: could not acknowledge the result");
                    })) android.util.Log.w("Megler", "uninstall: could not schedule result acknowledgement");
                    return;
                }
                try {
                    Thread.sleep(250);
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    done.done(1 /* STATUS_FAILURE */, "Manual uninstall was interrupted");
                    return;
                }
            }
        }, "Megler manual uninstall");
        waiter.setDaemon(true);
        waiter.start();
    }

    /* What Megler last wrote of the APK by that name, or null. */
    private static String outcome(String name) {
        byte[] b = Native.appInstall(name);
        return b != null ? new String(b, java.nio.charset.StandardCharsets.UTF_8) : null;
    }

    /**
     * The splits of a session that inherits the installed APKs, added to the app (Native.addSplit: this app or another the
     * phone has). False, and nothing added, when a file is no split of the app -- a base, a session to be installed as a
     * whole; else the session ends here, well or with the installer's STATUS_FAILURE_INVALID for a split that could not be
     * added (one of another version than the app's, as Android refuses it).
     */
    private static boolean addSplits(Session s, android.content.IntentSender status, String pkg, File[] files) {
        StringBuilder names = new StringBuilder();
        // looked at first, all of them; then added
        for (int pass = 0; pass < 2; pass++) for (File f : files) {
            String name = Native.addSplit(pkg, f.getPath(), pass == 1);
            if (name == null && pass == 0) return false;
            if (name == null || name.isEmpty()) {
                finish(s, status, pkg, 4 /* STATUS_FAILURE_INVALID */, f.getName() + " is a split that could not be added to the " + pkg + " the phone has"
                                                                        + (names.length() > 0 ? " (added before it: " + names + ")" : ""));
                return true;
            }
            if (pass == 1) names.append(names.length() > 0 ? ", " : "").append(name);
        }
        finish(s, status, pkg, 0, (files.length == 1 ? "the split " : "the splits ") + names + " added to " + pkg + ", which has " + (files.length == 1 ? "it" : "them") + " from its next start");
        return true;
    }

    /* The session's outcome to its IntentSender, on the main thread; the session and its files gone. */
    private static void finish(Session s, android.content.IntentSender status, String pkg, int code, String message) {
        synchronized (Installs.class) { sSessions.remove(s.id); }
        new File(s.dir.getParentFile(), s.dir.getName() + ".apks").delete();
        deleteTree(s.dir);
        android.util.Log.i("Megler", "install: session " + s.id + (code == 0 ? " installed: " : " not installed (status " + code + "): ") + message);
        tell(status, s.id, pkg, code, message);
        endSessionActivity(s);
    }

    private static synchronized void endSessionActivity(Session s) {
        if (!s.activityTracked) return;
        s.activityTracked = false;
        Native.installActivityEnd();
    }

    /* A status to its IntentSender, on the main thread, as Android's package installer sends one (a session's id when it is one). */
    private static void tell(android.content.IntentSender status, int session, String pkg, int code, String message) {
        tell(status, session, pkg, code, message, false);
    }

    public static void reportPreapprovalUnavailable(int id, String requestedPackage, android.content.IntentSender status) {
        Session session = session(id);
        if (session == null) throw new SecurityException("Session " + id + " is not there");
        if (session.committed()) throw new IllegalStateException("Session " + id + " is already committed");
        final String message = "Install preapproval is not available; confirmation is required at commit";
        android.util.Log.i("Megler", "ACL install: preapproval unavailable before commit");
        tell(status, id, session.packageName != null ? session.packageName : requestedPackage,
             PackageInstaller.STATUS_FAILURE_BLOCKED, message, true);
    }

    private static void tell(android.content.IntentSender status, int session, String pkg, int code, String message,
                             boolean preapproval) {
        if (status == null) return;
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            Intent result = new Intent();
            if (session >= 0) result.putExtra(PackageInstaller.EXTRA_SESSION_ID, session);
            result.putExtra(PackageInstaller.EXTRA_STATUS, code);
            result.putExtra(PackageInstaller.EXTRA_STATUS_MESSAGE, message);
            if (pkg != null) result.putExtra(PackageInstaller.EXTRA_PACKAGE_NAME, pkg);
            if (preapproval) result.putExtra(PackageInstaller.EXTRA_PRE_APPROVAL, true);
            try {
                status.sendIntent(AppRunner.application(), 0, result, null, null);
            } catch (Exception e) {
                android.util.Log.w("Megler", "install: a status could not be sent: " + e);
            }
        });
    }

    /* The APKs into one .apks file: a ZIP of them, each stored as it is (an APK is compressed inside already). */
    private static void bundle(File[] files, File into, boolean limited, boolean inherit) throws java.io.IOException {
        byte[] chunk = new byte[1 << 16];
        long total = 0;
        java.util.HashSet<String> names = new java.util.HashSet<>();
        try (java.util.zip.ZipOutputStream zip = new java.util.zip.ZipOutputStream(new java.io.BufferedOutputStream(new FileOutputStream(into), 1 << 16))) {
            if (limited) {
                java.util.zip.ZipEntry marker = new java.util.zip.ZipEntry(inherit ? "acl-inherit" : "acl-session");
                marker.setMethod(java.util.zip.ZipEntry.STORED);
                marker.setSize(0);
                marker.setCompressedSize(0);
                marker.setCrc(0);
                zip.putNextEntry(marker);
                zip.closeEntry();
            }
            for (int i = 0; i < files.length; i++) {
                File f = files[i];
                long length = f.length();
                if (limited && (length <= 0 || length > 511L * 1024 * 1024 - total))
                    throw new java.io.IOException("split APK session is too large");
                total += length;
                java.util.zip.CRC32 crc = new java.util.zip.CRC32();
                try (InputStream in = new java.io.FileInputStream(f)) {
                    long read = 0;
                    for (int n; (n = in.read(chunk)) != -1;) {
                        if (n == 0 || (read += n) > length) throw new java.io.IOException("split APK changed");
                        crc.update(chunk, 0, n);
                    }
                    if (read != length) throw new java.io.IOException("split APK changed");
                }
                String name = limited ? "part_" + i + ".apk" : f.getName();
                if (!names.add(name)) throw new java.io.IOException("duplicate split APK name");
                java.util.zip.ZipEntry e = new java.util.zip.ZipEntry(name);
                e.setMethod(java.util.zip.ZipEntry.STORED);
                e.setSize(length);
                e.setCompressedSize(length);
                e.setCrc(crc.getValue());
                zip.putNextEntry(e);
                try (InputStream in = new java.io.FileInputStream(f)) {
                    long read = 0;
                    for (int n; (n = in.read(chunk)) != -1;) {
                        if (n == 0 || (read += n) > length) throw new java.io.IOException("split APK changed");
                        zip.write(chunk, 0, n);
                    }
                    if (read != length) throw new java.io.IOException("split APK changed");
                }
                zip.closeEntry();
            }
        }
    }

    public static synchronized void abandon(int id) {
        Session s = session(id);
        if (s == null || s.committed()) return;
        File metadata = record(s);
        if (!metadata.delete() && metadata.exists()) throw new IllegalStateException("Could not abandon install session " + id);
        sSessions.remove(id);
        deleteTree(s.dir);
        endSessionActivity(s);
    }

    private static void deleteTree(File f) {
        File[] kids = Files.isSymbolicLink(f.toPath()) ? null : f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }

    private static long sizeOf(File f) {
        if (Files.isSymbolicLink(f.toPath())) return 0;
        File[] kids = f.listFiles();
        if (kids == null) return f.length();
        long n = 0;
        for (File k : kids) n += sizeOf(k);
        return n;
    }

    /*
     * What earlier runs of the app left, removed once at its start, off the main thread: a committed session's folder and its
     * bundle (megler-session-<id>, .apks), which stay when the process ends before the session has its outcome -- Update All
     * closes the app, the user leaves it --, a session kept longer than Android keeps one, the sessions earlier versions kept
     * in the cache, and the copies of APKs install intents handed over (megler-install). Play Store kept a Gmail update's
     * session so, 228 MB of a Lumia 650's last 600 (package 663). An open session is not left over (restore), and what this
     * run has made since its start is newer than that, and stays.
     */
    public static void sweep(final Context app) {
        final long started = System.currentTimeMillis();
        Thread t = new Thread(() -> {
            try {
                synchronized (Installs.class) { restoreSessions(false); }
            } catch (IllegalStateException e) {
                android.util.Log.w("Megler", "install: could not restore private install sessions", e);
                return;
            }
            File cache = app.getCacheDir();
            if (cache == null) return;
            long freed = 0;
            int count = 0;
            File[] here;
            synchronized (Installs.class) {
                here = sSessionStore == null ? null : sSessionStore.listFiles((d, n) -> n.startsWith(SESSION_PREFIX));
            }
            File[] before = cache.listFiles((d, n) -> n.startsWith(SESSION_PREFIX));
            java.util.ArrayList<File> old = new java.util.ArrayList<>();
            if (here != null) old.addAll(java.util.Arrays.asList(here));
            if (before != null) old.addAll(java.util.Arrays.asList(before));
            for (File f : old) {
                if (f.lastModified() >= started) continue;
                String id = f.getName().substring("megler-session-".length());
                if (id.endsWith(".apks")) id = id.substring(0, id.length() - 5);
                try {
                    synchronized (Installs.class) {
                        Session s = sSessions.get(Integer.parseInt(id));
                        if (s != null) continue;
                    }
                } catch (NumberFormatException e) {
                    continue;
                }
                freed += sizeOf(f);
                deleteTree(f);
                count++;
            }
            File[] handed = new File(cache, "megler-install").listFiles();
            if (handed != null) for (File f : handed) {
                if (f.lastModified() >= started) continue;
                freed += sizeOf(f);
                deleteTree(f);
                count++;
            }
            if (count > 0)
                android.util.Log.i("Megler", "install: what " + count + " installs of earlier runs left removed, " + (freed >> 20) + " MB");
        }, "Megler install sweep");
        t.setPriority(Thread.MIN_PRIORITY);
        t.start();
    }
}
