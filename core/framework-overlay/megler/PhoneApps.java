// Megler: the other apps the phone has, for an app that lists or starts them -- a launcher (Nova, Niagara, a Launcher3),
// or an app that opens another. They are the apps of Megler's library, which the shell lists in a folder the core reads
// (megler_run_config.apps_dir: Native.appsList, Native.appIcon): each its package, its launcher activity, its label, its
// version, its icon. android.content.pm.PackageManager answers for them from here (queryIntentActivities of the
// launcher's intent, getLaunchIntentForPackage, getPackageInfo, getApplicationInfo, getInstalledPackages), and
// PackageItemInfo.loadIcon gives their icons; an activity of theirs started is started by the shell
// (Native.launchApp, megler_system_host.launch_app): their own package, or Megler with them.
//
// Their activities, every one, as the shell described them from their APKs beside the list (megler_apk_describe_activities:
// Native.appActivities, Native.appResIcon), for a launcher or a shortcut maker (QuickShortcutMaker) that lists them: the
// package's activities (getPackageInfo with GET_ACTIVITIES, getActivityInfo), each with its label, its icon and its intent
// filters; every launcher entry of an app, an alias's too; and those an intent names their package for, or asks for with
// ACTION_CREATE_SHORTCUT. An intent with no package that any app could take (a link) is not given them: it goes where it
// went before, to Windows. An app the shell has not described has its launcher activity alone, as before.
//
// Their signatures are the certificates of their APKs, from the same description (getPackageInfo with GET_SIGNATURES or
// GET_SIGNING_CERTIFICATES); a PackageInfo's are otherwise the running app's own, and Google Play, which compares an app's
// with its record, took every app it had installed for one "installed but certificate mismatch": not installed from it.
// Outside shared microG mode each has a uid derived from its package name. And the app is
// told as Android tells it when the list changes (an app installed, updated or removed in Megler): ACTION_PACKAGE_ADDED,
// ACTION_PACKAGE_REPLACED, ACTION_PACKAGE_REMOVED and ACTION_PACKAGE_FULLY_REMOVED, the list being read again every three
// seconds once the app has asked for it; Google Play went on showing a removed app as installed.
package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.ResolveInfo;

public final class PhoneApps {
    private PhoneApps() {}

    public static final class App {
        public final String packageName, activity, label, versionName;
        public final long versionCode;
        public final int uid;
        App(String packageName, String activity, String label, String versionName, long versionCode, int uid) {
            this.packageName = packageName; this.activity = activity; this.label = label; this.versionName = versionName;
            this.versionCode = versionCode; this.uid = uid;
        }
    }

    /** One of an app's activities, or an alias of one (`target`), as the shell described it. */
    public static final class Activity {
        public final String name, target, label;
        public final int icon;
        public final boolean enabled, exported;
        final java.util.List<Manifest.Filter> filters;
        Activity(String name, String target, String label, int icon, boolean enabled, boolean exported, java.util.List<Manifest.Filter> filters) {
            this.name = name; this.target = target; this.label = label; this.icon = icon; this.enabled = enabled; this.exported = exported;
            this.filters = filters;
        }
        boolean launcher() {
            for (Manifest.Filter f : filters) if (f.actions.contains(Intent.ACTION_MAIN) && f.categories.contains(Intent.CATEGORY_LAUNCHER)) return true;
            return false;
        }
        /** Whether one of its filters takes the intent. */
        boolean takes(Intent i) {
            if (filters.isEmpty()) return false;
            String type = ActivityIntentMatch.typeOf(i);
            for (Manifest.Filter f : filters) if (ActivityIntentMatch.matches(f, i, type)) return true;
            return false;
        }
    }

    private static java.util.List<App> sApps = new java.util.ArrayList<>();
    public static final class Service {
        public final String name, label, permission;
        public final int icon;
        public final boolean enabled;
        final java.util.List<Manifest.Filter> filters;
        Service(String name, String label, String permission, int icon, boolean enabled, java.util.List<Manifest.Filter> filters) {
            this.name = name; this.label = label; this.permission = permission; this.icon = icon; this.enabled = enabled; this.filters = filters;
        }
        boolean takes(Intent i) {
            String type = ActivityIntentMatch.typeOf(i);
            for (Manifest.Filter f : filters) if (ActivityIntentMatch.matches(f, i, type)) return true;
            return false;
        }
    }
    private static final java.util.HashMap<String, Object[]> sServices = new java.util.HashMap<>();
    private static long sReadAt = -1;
    private static final java.util.HashMap<String, android.graphics.Bitmap> sIcons = new java.util.HashMap<>();
    /* The activities read for each app, with the version they were read at: read again for another version. */
    private static final java.util.HashMap<String, Object[]> sActivities = new java.util.HashMap<>();

    /** The apps, but this one; read again when two seconds have passed, as the shell rewrites the list when the library changes. */
    public static synchronized java.util.List<App> all() {
        long now = android.os.SystemClock.uptimeMillis();
        if (sReadAt >= 0 && now - sReadAt < 2000) return sApps;
        boolean first = sReadAt < 0;
        sReadAt = now;
        String text = Native.appsList();
        if (text == null || text.contains("\nMEGLER_LIBRARY_UNAVAILABLE\n")) {
            android.util.Log.w("Megler", "phone apps: manager library list is unavailable");
            if (first) watch();
            return sApps;
        }
        java.util.ArrayList<App> apps = new java.util.ArrayList<>();
        if (text != null) {
            String own = Native.packageName();
            for (String line : text.split("\n")) {
                String[] f = line.replace("\r", "").split("\t", -1);
                if (f.length < 5 || f[0].isEmpty() || f[0].equals(own)) continue;
                long code = 0;
                try { code = Long.parseLong(f[4]); } catch (NumberFormatException e) {}
                apps.add(new App(f[0], f[1].isEmpty() ? null : f[1], f[2].isEmpty() ? f[0] : f[2], f[3], code, uidOf(f[0])));
            }
        }
        if (apps.size() != sApps.size()) android.util.Log.i("Megler", "phone apps: " + apps.size() + " besides this one");
        if (first) watch();
        else tellChanges(sApps, apps);
        sApps = apps;
        return apps;
    }

    /* A uid of the app's own, the same at each start: 10200 and up (the running app's is 10100). */
    private static int uidOf(String packageName) {
        if (SharedMicrogIdentity.isWorker() || SharedMicrogIdentity.isClient()) return -1;
        return 10200 + (packageName.hashCode() & 0x7fffffff) % 9000;
    }

    /* The list read again every three seconds from now, so that what changes in it is told (all, tellChanges). */
    private static void watch() {
        Thread t = new Thread(() -> {
            for (;;) {
                try {
                    Thread.sleep(3000);
                } catch (InterruptedException e) {
                    return;
                }
                all();
            }
        }, "Megler phone apps");
        t.setDaemon(true);
        t.start();
    }

    /* The broadcasts Android sends when packages come, go and are updated, for what is between `before` and `now`. */
    private static void tellChanges(java.util.List<App> before, java.util.List<App> now) {
        java.util.HashMap<String, App> had = new java.util.HashMap<>();
        for (App a : before) had.put(a.packageName, a);
        java.util.ArrayList<Intent> told = new java.util.ArrayList<>();
        for (App a : now) {
            App b = had.remove(a.packageName);
            if (b == null) {
                told.add(packageIntent(Intent.ACTION_PACKAGE_ADDED, a, false));
            } else if (b.versionCode != a.versionCode) {
                told.add(packageIntent(Intent.ACTION_PACKAGE_REMOVED, b, true));
                told.add(packageIntent(Intent.ACTION_PACKAGE_ADDED, a, true));
                told.add(packageIntent(Intent.ACTION_PACKAGE_REPLACED, a, true));
            }
        }
        for (App b : had.values()) {
            Intent i = packageIntent(Intent.ACTION_PACKAGE_REMOVED, b, false);
            i.putExtra(Intent.EXTRA_DATA_REMOVED, true);
            told.add(i);
            told.add(packageIntent(Intent.ACTION_PACKAGE_FULLY_REMOVED, b, false));
        }
        if (told.isEmpty()) return;
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            android.content.Context app = AppRunner.application();
            if (app == null) return;
            for (Intent i : told) {
                android.util.Log.i("Megler", "phone apps: " + i.getAction() + " " + i.getData().getSchemeSpecificPart());
                app.sendBroadcast(i);
            }
        });
    }

    private static Intent packageIntent(String action, App a, boolean replacing) {
        Intent i = new Intent(action, android.net.Uri.fromParts("package", a.packageName, null));
        i.putExtra(Intent.EXTRA_UID, exposedUid(a));
        i.putExtra(Intent.EXTRA_REPLACING, replacing);
        return i;
    }

    public static App find(String packageName) {
        if (packageName == null) return null;
        for (App a : all()) if (a.packageName.equals(packageName)) return a;
        return null;
    }

    /** The app's activities as the shell described them, or null when it has not. */
    @SuppressWarnings("unchecked")
    public static java.util.List<Activity> activities(App a) {
        return (java.util.List<Activity>) described(a)[1];
    }

    /** The app's signatures, its APK's certificates as the shell described them; null when it has not. */
    public static android.content.pm.Signature[] signatures(App a) {
        android.content.pm.Signature[] s = (android.content.pm.Signature[]) described(a)[2];
        return s != null ? s.clone() : null;
    }

    /* What the shell described of the app: { version, activities, signatures, source JSON }. */
    static boolean descriptionMatches(Object[] cached, long versionCode, byte[] json) {
        return cached != null && (Long) cached[0] == versionCode &&
            java.util.Arrays.equals((byte[]) cached[3], json);
    }

    private static Object[] described(App a) {
        synchronized (sActivities) {
            Object[] had = sActivities.get(a.packageName);
            byte[] json = Native.appActivities(a.packageName);
            if (descriptionMatches(had, a.versionCode, json)) return had;
            java.util.List<Activity> list = null;
            android.content.pm.Signature[] sigs = null;
            if (json != null) {
                try {
                    org.json.JSONObject d = new org.json.JSONObject(new String(json, java.nio.charset.StandardCharsets.UTF_8));
                    org.json.JSONArray certs = d.optJSONArray("certificates");
                    if (certs != null && certs.length() > 0) {
                        sigs = new android.content.pm.Signature[certs.length()];
                        for (int k = 0; k < certs.length(); k++) sigs[k] = new android.content.pm.Signature(certs.getString(k));
                    }
                    org.json.JSONArray acts = d.getJSONArray("activities");
                    list = new java.util.ArrayList<>();
                    for (int k = 0; k < acts.length(); k++) {
                        org.json.JSONObject o = acts.getJSONObject(k);
                        java.util.ArrayList<Manifest.Filter> filters = new java.util.ArrayList<>();
                        org.json.JSONArray fs = o.optJSONArray("filters");
                        for (int f = 0; fs != null && f < fs.length(); f++) {
                            filters.add(readFilter(fs.getJSONObject(f)));
                        }
                        list.add(new Activity(o.getString("name"), o.has("target") ? o.getString("target") : null, o.has("label") ? o.getString("label") : null,
                                              (int) o.optLong("icon", 0), o.optBoolean("enabled", true), o.optBoolean("exported", false), filters));
                    }
                } catch (RuntimeException | org.json.JSONException e) {
                    android.util.Log.w("Megler", "phone apps: the activities of " + a.packageName + " cannot be read: " + e);
                    list = null;
                }
            }
            Object[] d = new Object[] { a.versionCode, list, sigs, json };
            sActivities.put(a.packageName, d);
            return d;
        }
    }

    @SuppressWarnings("unchecked")
    public static java.util.List<Service> services(App a) {
        long now = android.os.SystemClock.uptimeMillis();
        synchronized (sServices) {
            Object[] had = sServices.get(a.packageName);
            if (had != null && (Long) had[0] == a.versionCode && (!((java.util.List<Service>) had[1]).isEmpty() || now - (Long) had[2] < 60000))
                return (java.util.List<Service>) had[1];
            java.util.ArrayList<Service> list = new java.util.ArrayList<>();
            byte[] json = Native.appServices(a.packageName);
            if (json != null) {
                try {
                    org.json.JSONArray all = new org.json.JSONObject(new String(json, java.nio.charset.StandardCharsets.UTF_8)).getJSONArray("services");
                    for (int k = 0; k < all.length(); k++) {
                        org.json.JSONObject o = all.getJSONObject(k);
                        java.util.ArrayList<Manifest.Filter> filters = new java.util.ArrayList<>();
                        org.json.JSONArray fs = o.optJSONArray("filters");
                        for (int f = 0; fs != null && f < fs.length(); f++) filters.add(readFilter(fs.getJSONObject(f)));
                        list.add(new Service(o.getString("name"), o.has("label") ? o.getString("label") : null, o.has("permission") ? o.getString("permission") : null,
                                             (int) o.optLong("icon", 0), o.optBoolean("enabled", true), filters));
                    }
                } catch (RuntimeException | org.json.JSONException e) {
                    android.util.Log.w("Megler", "phone apps: the services of " + a.packageName + " cannot be read: " + e);
                    list.clear();
                }
            }
            sServices.put(a.packageName, new Object[] { a.versionCode, list, now });
            return list;
        }
    }

    public static Service service(App a, Intent i) {
        ComponentName c = i.getComponent();
        if (c == null && i.getAction() == null) return null;
        String name = c != null ? c.getClassName() : null;
        if (name != null && name.startsWith(".")) name = a.packageName + name;
        for (Service s : services(a)) if (name != null ? s.name.equals(name) : s.takes(i)) return s;
        return null;
    }

    public static android.content.pm.ServiceInfo serviceInfo(App a, Service s) {
        android.content.pm.ServiceInfo i = new android.content.pm.ServiceInfo();
        i.name = s.name;
        i.packageName = a.packageName;
        i.nonLocalizedLabel = s.label != null ? s.label : a.label;
        i.icon = s.icon;
        i.applicationInfo = applicationInfo(a);
        i.exported = true;
        i.enabled = s.enabled;
        i.permission = s.permission;
        i.processName = a.packageName;
        return i;
    }

    public static java.util.List<ResolveInfo> queryServices(Intent i) {
        java.util.ArrayList<ResolveInfo> l = new java.util.ArrayList<>();
        ComponentName c = i.getComponent();
        String target = c != null ? c.getPackageName() : i.getPackage();
        if (c == null && i.getAction() == null) return l;
        if (target != null && (target.equals(Native.packageName()) || GooglePackages.is(target))) return l;
        for (App a : all()) {
            if (target != null ? !target.equals(a.packageName) : GooglePackages.is(a.packageName)) continue;
            String name = c != null ? c.getClassName() : null;
            if (name != null && name.startsWith(".")) name = a.packageName + name;
            for (Service s : services(a)) {
                if (name != null ? !s.name.equals(name) : !s.takes(i)) continue;
                if (HostedApps.refusal(a, s) != null) continue;
                ResolveInfo r = new ResolveInfo();
                r.serviceInfo = serviceInfo(a, s);
                l.add(r);
            }
        }
        return l;
    }

    private static java.util.List<String> strings(org.json.JSONObject o, String key) throws org.json.JSONException {
        java.util.ArrayList<String> l = new java.util.ArrayList<>();
        org.json.JSONArray a = o.optJSONArray(key);
        for (int k = 0; a != null && k < a.length(); k++) l.add(a.getString(k));
        return l;
    }

    static Manifest.Filter readFilter(org.json.JSONObject json) throws org.json.JSONException {
        Manifest.Filter filter = new Manifest.Filter();
        filter.usesOwnResources = false;
        filter.actions.addAll(strings(json, "actions"));
        filter.categories.addAll(strings(json, "categories"));
        filter.schemes.addAll(strings(json, "schemes"));
        filter.hosts.addAll(strings(json, "hosts"));
        filter.mimeTypes.addAll(strings(json, "types"));
        filter.priority = json.optInt("priority", 0);
        filter.activityDataIncomplete = json.optBoolean("incompleteData", false);
        org.json.JSONArray ports = json.optJSONArray("ports");
        if (ports != null) {
            if (ports.length() != filter.hosts.size()) filter.activityDataIncomplete = true;
            for (int i = 0; i < ports.length(); i++) {
                int port = ports.getInt(i);
                filter.ports.add(port == -1 ? null : Integer.toString(port));
            }
        }
        if (!readPatterns(json.optJSONArray("paths"), filter.paths)
                || !readPatterns(json.optJSONArray("ssps"), filter.ssps)) filter.activityDataIncomplete = true;
        return filter;
    }

    private static boolean readPatterns(org.json.JSONArray values, java.util.List<android.os.PatternMatcher> out)
            throws org.json.JSONException {
        for (int i = 0; values != null && i < values.length(); i++) {
            org.json.JSONObject entry = values.getJSONObject(i);
            int kind;
            switch (entry.getString("kind")) {
                case "literal": kind = android.os.PatternMatcher.PATTERN_LITERAL; break;
                case "prefix": kind = android.os.PatternMatcher.PATTERN_PREFIX; break;
                case "glob": kind = android.os.PatternMatcher.PATTERN_SIMPLE_GLOB; break;
                case "advanced": kind = android.os.PatternMatcher.PATTERN_ADVANCED_GLOB; break;
                case "suffix": kind = android.os.PatternMatcher.PATTERN_SUFFIX; break;
                default: return false;
            }
            out.add(new android.os.PatternMatcher(entry.getString("value"), kind));
        }
        return true;
    }

    /** The activity (or alias) of that name, or null. */
    public static Activity activity(App a, String name) {
        java.util.List<Activity> l = activities(a);
        if (l == null || name == null) return null;
        for (Activity x : l) if (x.name.equals(name)) return x;
        return null;
    }

    /** The picture of the app's icon resource `id` (one its activities name), else the app's icon, else null. */
    public static android.graphics.drawable.Drawable icon(String packageName, int id) {
        if (find(packageName) == null) return null;
        if (id != 0) {
            String key = packageName + "#" + Integer.toHexString(id);
            android.graphics.Bitmap b;
            synchronized (sIcons) {
                b = sIcons.get(key);
                if (b == null && !sIcons.containsKey(key)) {
                    byte[] png = Native.appResIcon(packageName, id);
                    b = png == null ? null : android.graphics.BitmapFactory.decodeByteArray(png, 0, png.length);
                    sIcons.put(key, b);
                }
            }
            if (b != null) return new android.graphics.drawable.BitmapDrawable(ContextImpl.app().getResources(), b);
        }
        return icon(packageName);
    }

    /** The app's icon, or null. */
    public static android.graphics.drawable.Drawable icon(String packageName) {
        if (find(packageName) == null) return null;
        android.graphics.Bitmap b;
        synchronized (sIcons) {
            b = sIcons.get(packageName);
            if (b == null && !sIcons.containsKey(packageName)) {
                byte[] png = Native.appIcon(packageName);
                b = png == null ? null : android.graphics.BitmapFactory.decodeByteArray(png, 0, png.length);
                sIcons.put(packageName, b);
            }
        }
        return b == null ? null : new android.graphics.drawable.BitmapDrawable(ContextImpl.app().getResources(), b);
    }

    public static ApplicationInfo applicationInfo(App a) {
        ApplicationInfo i = new ApplicationInfo();
        i.packageName = i.processName = i.taskAffinity = a.packageName;
        i.className = null;
        i.nonLocalizedLabel = a.label;
        i.enabled = true;
        i.uid = exposedUid(a);
        i.flags = ApplicationInfo.FLAG_INSTALLED | ApplicationInfo.FLAG_HAS_CODE;
        i.targetSdkVersion = i.minSdkVersion = android.os.Build.VERSION.SDK_INT;
        return i;
    }

    private static int exposedUid(App a) {
        return SharedMicrogIdentity.isWorker() ? SharedMicrogIdentity.uidForPackage(a.packageName)
            : SharedMicrogIdentity.isClient() ? -1 : a.uid;
    }

    public static ActivityInfo activityInfo(App a, String activity) {
        String name = activity != null ? activity : a.activity;
        Activity described = activity(a, name);
        if (described != null) return activityInfo(a, described);
        ActivityInfo i = new ActivityInfo();
        i.name = name;
        i.packageName = a.packageName;
        i.nonLocalizedLabel = a.label;
        i.applicationInfo = applicationInfo(a);
        i.exported = true;
        i.enabled = true;
        i.processName = i.taskAffinity = a.packageName;
        return i;
    }

    /** As Android's package manager tells of it: its label its own or else the app's; an alias names what it stands for. */
    public static ActivityInfo activityInfo(App a, Activity x) {
        ActivityInfo i = new ActivityInfo();
        i.name = x.name;
        i.targetActivity = x.target;
        i.packageName = a.packageName;
        i.nonLocalizedLabel = x.label != null ? x.label : a.label;
        i.icon = x.icon;
        i.applicationInfo = applicationInfo(a);
        i.exported = x.exported;
        i.enabled = x.enabled;
        i.processName = i.taskAffinity = a.packageName;
        return i;
    }

    public static ResolveInfo resolveInfo(App a) {
        ResolveInfo r = new ResolveInfo();
        r.activityInfo = activityInfo(a, (String) null);
        return r;
    }

    private static ResolveInfo resolveInfo(App a, Activity x) {
        ResolveInfo r = new ResolveInfo();
        r.activityInfo = activityInfo(a, x);
        return r;
    }

    /** The app's entries in a launcher: each enabled activity or alias that is MAIN and LAUNCHER, or else the one the list names. */
    public static java.util.List<ResolveInfo> launcherEntries(App a) {
        java.util.ArrayList<ResolveInfo> l = new java.util.ArrayList<>();
        java.util.List<Activity> acts = activities(a);
        if (acts != null) for (Activity x : acts) if (x.enabled && x.launcher()) l.add(resolveInfo(a, x));
        if (l.isEmpty() && a.activity != null) l.add(resolveInfo(a));
        return l;
    }

    /**
     * The activities of the other apps an intent is for, which is neither the launcher's nor one that names a class: those of
     * the package it names, or, with none named, those that make shortcuts (ACTION_CREATE_SHORTCUT), as a shortcut maker
     * lists them. Enabled and exported ones, whose filters take it.
     */
    public static java.util.List<ResolveInfo> query(Intent i) {
        java.util.ArrayList<ResolveInfo> l = new java.util.ArrayList<>();
        String target = i.getPackage();
        if (target == null && !Intent.ACTION_CREATE_SHORTCUT.equals(i.getAction())) return l;
        for (App a : all()) {
            if (target != null && !target.equals(a.packageName)) continue;
            java.util.List<Activity> acts = activities(a);
            if (acts != null) for (Activity x : acts) if (x.enabled && x.exported && x.takes(i)) l.add(resolveInfo(a, x));
        }
        return l;
    }

    public static PackageInfo packageInfo(App a, int flags) {
        PackageInfo p = new PackageInfo();
        p.packageName = a.packageName;
        p.versionName = a.versionName;
        p.versionCode = (int) a.versionCode;
        p.applicationInfo = applicationInfo(a);
        // Its own signatures, not the running app's (a PackageInfo's), and those only when asked for, as on Android; an app
        // the shell has not described has an empty one.
        p.signatures = null;
        p.signingInfo = null;
        if ((flags & (android.content.pm.PackageManager.GET_SIGNATURES | android.content.pm.PackageManager.GET_SIGNING_CERTIFICATES)) != 0) {
            android.content.pm.Signature[] s = signatures(a);
            if (s == null) s = new android.content.pm.Signature[] { new android.content.pm.Signature("") };
            if ((flags & android.content.pm.PackageManager.GET_SIGNATURES) != 0) p.signatures = s;
            if ((flags & android.content.pm.PackageManager.GET_SIGNING_CERTIFICATES) != 0) p.signingInfo = new android.content.pm.SigningInfo(s);
        }
        if ((flags & android.content.pm.PackageManager.GET_ACTIVITIES) != 0) {
            java.util.List<Activity> acts = activities(a);
            if (acts != null) {
                p.activities = new ActivityInfo[acts.size()];
                for (int k = 0; k < acts.size(); k++) p.activities[k] = activityInfo(a, acts.get(k));
            } else if (a.activity != null) p.activities = new ActivityInfo[] { activityInfo(a, (String) null) };
        }
        if ((flags & android.content.pm.PackageManager.GET_SERVICES) != 0) {
            java.util.List<Service> list = services(a);
            if (!list.isEmpty()) {
                p.services = new android.content.pm.ServiceInfo[list.size()];
                for (int k = 0; k < list.size(); k++) p.services[k] = serviceInfo(a, list.get(k));
            }
        }
        return p;
    }

    /** The launcher's intent: MAIN with LAUNCHER. */
    public static boolean isLauncherIntent(Intent i) {
        java.util.Set<String> c = i.getCategories();
        return Intent.ACTION_MAIN.equals(i.getAction()) && c != null && c.contains(Intent.CATEGORY_LAUNCHER);
    }

    /** For an intent for an activity of another app the phone has: that app's package and the activity (null when the intent
     *  names none); for any other intent, null. */
    public static String[] target(Intent i) {
        String[] reached = reached(i);
        return reached == null ? null : new String[] { reached[0], reached[1] };
    }

    private static String[] reached(Intent i) {
        ComponentName c = i.getComponent();
        String target = c != null ? c.getPackageName() : i.getPackage();
        if (target == null || target.equals(Native.packageName())) return null;
        App a = find(target);
        if (a == null) return null;
        String activity = c != null ? c.getClassName() : null;
        if (activity != null && activity.startsWith(".")) activity = target + activity;
        String component = activity;
        Activity x = activity(a, activity);
        if (x != null && x.target != null) activity = x.target;
        if (activity == null && i.getAction() != null && !Intent.ACTION_MAIN.equals(i.getAction())) {
            java.util.List<Activity> acts = activities(a);
            if (acts != null) for (Activity y : acts)
                if (y.enabled && y.exported && y.takes(i)) { activity = y.target != null ? y.target : y.name; component = y.name; break; }
        }
        return new String[] { target, activity, component };
    }

    private static final String INTENTS = MicroG.SHARED + "/intents";
    private static int sSent;

    private static String withIntent(String pkg, String activity, Intent i) {
        try {
            if (!new java.io.File(MicroG.SHARED).isDirectory())
                throw new java.io.IOException("services shared folder is unavailable");
            java.io.File dir = new java.io.File(INTENTS, pkg);
            if (!dir.isDirectory() && !dir.mkdirs()) throw new java.io.IOException("cannot create intent folder");
            sweep(dir);
            String token;
            synchronized (PhoneApps.class) { token = Integer.toHexString(android.os.Process.myPid()) + "-" + Long.toHexString(System.currentTimeMillis()) + "-" + (++sSent); }
            if ((activity + "~" + token).getBytes(java.nio.charset.StandardCharsets.UTF_8).length >= 200)
                throw new java.io.IOException("activity request exceeds Megler's 199-byte limit");
            byte[] bytes = Flat.intent(i);
            java.io.File file = new java.io.File(dir, token), tmp = new java.io.File(dir, token + ".new");
            try (java.io.FileOutputStream out = new java.io.FileOutputStream(tmp)) { out.write(bytes); }
            if (!tmp.renameTo(file)) {
                if (!tmp.delete()) android.util.Log.w("Megler", "phone apps: cannot remove temporary intent file");
                throw new java.io.IOException("cannot publish intent file");
            }
            android.util.Log.i("ACL", "ACL interapp: Intent file written");
            return activity + "~" + token;
        } catch (Exception e) {
            android.util.Log.w("ACL", "ACL interapp: Intent file write failed");
            android.util.Log.w("Megler", "phone apps: the intent for " + pkg + "/" + activity + " cannot be written (" + e + "); the activity is asked for without it");
            return activity;
        }
    }

    private static void sweep(java.io.File dir) {
        java.io.File[] files = dir.listFiles();
        if (files == null) return;
        long old = System.currentTimeMillis() - 24 * 3600 * 1000L;
        for (java.io.File f : files) if (f.lastModified() < old && !f.delete())
            android.util.Log.w("Megler", "phone apps: cannot remove expired intent file");
    }

    public static Object[] asked(String request, ClassLoader l) {
        int at = request.indexOf('~');
        String cls = at < 0 ? request : request.substring(0, at), token = at < 0 ? null : request.substring(at + 1);
        Intent i = null;
        if (token != null && !token.isEmpty() && token.matches("[0-9a-f-]+")) {
            java.io.File file = new java.io.File(new java.io.File(INTENTS, Native.packageName()), token);
            try {
                java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
                try (java.io.FileInputStream in = new java.io.FileInputStream(file)) {
                    byte[] part = new byte[8192];
                    for (int n; (n = in.read(part)) > 0; ) bytes.write(part, 0, n);
                }
                i = Flat.intent(bytes.toByteArray(), l);
                android.util.Log.i("ACL", "ACL interapp: Intent file read");
            } catch (Exception e) {
                android.util.Log.w("Megler", "phone apps: the intent another app wrote for " + cls + " cannot be read (" + e + ")");
            }
            if (file.exists() && !file.delete()) android.util.Log.w("Megler", "phone apps: cannot remove consumed intent file");
        }
        if (i == null) i = new Intent();
        ComponentName reached = i.getComponent();
        Manifest.Component alias = reached != null && Native.packageName().equals(reached.getPackageName())
            ? Manifest.activity(reached.getClassName()) : null;
        boolean viaAlias = alias != null && "activity-alias".equals(alias.kind) && cls.equals(alias.parentActivity);
        i.setComponent(new ComponentName(Native.packageName(), viaAlias ? alias.name : cls));
        i.setPackage(null);
        return new Object[] { cls, i };
    }

    /** An intent for an activity of another app the phone has: started by the shell, true; any other intent, false. */
    public static boolean start(Intent i) {
        String[] t = reached(i);
        if (t == null) return false;
        android.util.Log.i("Megler", "phone apps: starting " + t[0] + (t[1] != null ? "/" + t[1] : ""));
        Intent sent = t[2] != null && !t[2].equals(t[1]) ? new Intent(i).setComponent(new ComponentName(t[0], t[2])) : i;
        if (!Native.launchApp(t[0], t[1] == null ? null : withIntent(t[0], t[1], sent))) {
            android.util.Log.w("Megler", "phone apps: " + t[0] + " was not started");
            throw new android.content.ActivityNotFoundException("Could not start " + t[0]);
        }
        return true;
    }
}
