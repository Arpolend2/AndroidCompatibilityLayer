package megler;

import android.content.res.XmlBlock;
import android.os.Bundle;
import android.util.TypedValue;
import java.util.ArrayList;
import org.xmlpull.v1.XmlPullParser;

/** The app's AndroidManifest.xml, read once: the application and its components, as PackageManager would report them. */
public final class Manifest {
    public static final class Component {
        public String name, kind, splitName, authorities, process, permission, readPermission, writePermission, parentActivity;
        /** An activity's android:taskAffinity (affinity() says how it is read); null when it has none. */
        public String taskAffinity;
        public int theme, label, icon, screenOrientation = -1, configChanges, launchMode, windowSoftInputMode, uiOptions, initOrder;
        public boolean exported, enabled = true, grantUriPermissions;
        private boolean exportedDeclared;
        public Bundle metaData;
        public final ArrayList<Filter> filters = new ArrayList<>();
    }
    public static final class Filter {
        public final ArrayList<String> actions = new ArrayList<>(), categories = new ArrayList<>(), schemes = new ArrayList<>(), mimeTypes = new ArrayList<>(), hosts = new ArrayList<>();
        final ArrayList<String> ports = new ArrayList<>();
        final ArrayList<android.os.PatternMatcher> paths = new ArrayList<>(), ssps = new ArrayList<>();
        boolean usesOwnResources = true;
        boolean activityDataIncomplete;
        public int priority;
        public boolean unsupportedDataConstraints;
    }
    public static String packageName, applicationClass, versionName, appComponentFactory, appTaskAffinity;
    public static int versionCode, minSdk = 21, targetSdk = 34, appTheme, appLabel, appIcon, appFlags;
    public static int installLocation = -1;
    public static boolean debuggable, largeHeap, hardwareAccelerated = true, extractNativeLibs = true, allowBackup = true;
    /** Whether the manifest has <uses-sdk>: one without is an app of Android 1's, whose target is that (megler.Permissions). */
    public static boolean usesSdk;
    public static Bundle appMetaData = new Bundle();
    public static final ArrayList<Component> activities = new ArrayList<>(), services = new ArrayList<>(), receivers = new ArrayList<>(), providers = new ArrayList<>();
    public static final ArrayList<String> permissions = new ArrayList<>(), libraries = new ArrayList<>();
    private static boolean sRead;

    private static final String NS = "http://schemas.android.com/apk/res/android";
    private static String full(String n) {
        if (n == null) return null;
        if (n.startsWith(".")) return packageName + n;
        if (n.indexOf('.') < 0) return packageName + "." + n;
        return n;
    }
    public static synchronized void read() {
        if (sRead) return;
        sRead = true;
        byte[] d = Native.readApkFile(0, "AndroidManifest.xml");
        if (d == null) return;
        String appPermission = null;
        try {
            XmlBlock.Parser p = new XmlBlock(d, "AndroidManifest.xml").newParser();
            Component cur = null; Filter filter = null;
            boolean inApp = false;          /* components are only those under <application> (<queries> names packages, intents and providers too) */
            int t;
            TypedValue v = new TypedValue();
            while ((t = p.next()) != XmlPullParser.END_DOCUMENT) {
                if (t == XmlPullParser.END_TAG) {
                    String n = p.getName();
                    if ("intent-filter".equals(n)) filter = null;
                    else if ("application".equals(n)) inApp = false;
                    else if ("activity".equals(n) || "activity-alias".equals(n) || "service".equals(n) || "receiver".equals(n) || "provider".equals(n)) cur = null;
                    continue;
                }
                if (t != XmlPullParser.START_TAG) continue;
                String tag = p.getName();
                switch (tag) {
                case "manifest":
                    packageName = p.getAttributeValue(null, "package");
                    versionCode = p.getAttributeIntValue(NS, "versionCode", 1);
                    installLocation = p.getAttributeIntValue(NS, "installLocation", -1);
                    versionName = p.getAttributeValue(NS, "versionName");
                    break;
                case "uses-sdk":
                    usesSdk = true;
                    minSdk = p.getAttributeIntValue(NS, "minSdkVersion", 21);
                    targetSdk = p.getAttributeIntValue(NS, "targetSdkVersion", minSdk);
                    break;
                /*
                 * (uses-permission-sdk-23 asks only on Android 6 and later, which this is: WhatsApp asks for READ_CALL_LOG so.) Each
                 * once, and as Android's package parser takes them: one whose android:maxSdkVersion is below the Android this is
                 * (Build.VERSION.SDK_INT) is not asked for here -- WRITE_EXTERNAL_STORAGE up to 28 and READ_EXTERNAL_STORAGE up to
                 * 32, of apps that ask for the media permissions on later ones (megler.Permissions denies it).
                 */
                case "uses-permission": case "uses-permission-sdk-23": case "uses-permission-sdk-m": {
                    String name = p.getAttributeValue(NS, "name");
                    int max = p.getAttributeIntValue(NS, "maxSdkVersion", 0);
                    if (name != null && (max <= 0 || max >= android.os.Build.VERSION.SDK_INT) && !permissions.contains(name)) permissions.add(name);
                    break;
                }
                case "uses-library": libraries.add(p.getAttributeValue(NS, "name")); break;
                case "application":
                    inApp = true;
                    appPermission = p.getAttributeValue(NS, "permission");
                    applicationClass = full(p.getAttributeValue(NS, "name"));
                    appTheme = p.getAttributeResourceValue(NS, "theme", 0);
                    appLabel = p.getAttributeResourceValue(NS, "label", 0);
                    appIcon = p.getAttributeResourceValue(NS, "icon", 0);
                    debuggable = p.getAttributeBooleanValue(NS, "debuggable", false);
                    largeHeap = p.getAttributeBooleanValue(NS, "largeHeap", false);
                    allowBackup = booleanAttribute(p, "allowBackup", true, null, false);
                    extractNativeLibs = p.getAttributeBooleanValue(NS, "extractNativeLibs", true);
                    hardwareAccelerated = p.getAttributeBooleanValue(NS, "hardwareAccelerated", true);
                    appComponentFactory = full(p.getAttributeValue(NS, "appComponentFactory"));
                    appTaskAffinity = affinity(p.getAttributeValue(NS, "taskAffinity"), packageName, packageName);
                    break;
                case "activity": case "activity-alias": case "service": case "receiver": case "provider": {
                    if (!inApp) break;
                    cur = new Component();
                    cur.kind = tag;
                    cur.name = full(p.getAttributeValue(NS, "name"));
                    cur.taskAffinity = affinity(p.getAttributeValue(NS, "taskAffinity"), appTaskAffinity, packageName);
                    if ("activity-alias".equals(tag)) {
                        String target = full(p.getAttributeValue(NS, "targetActivity"));
                        for (Component a : activities) if (a.name.equals(target)) { cur.theme = a.theme; cur.screenOrientation = a.screenOrientation; cur.configChanges = a.configChanges; cur.taskAffinity = a.taskAffinity; }
                        cur.parentActivity = target;
                    }
                    cur.theme = p.getAttributeResourceValue(NS, "theme", cur.theme);
                    cur.label = p.getAttributeResourceValue(NS, "label", 0);
                    cur.icon = p.getAttributeResourceValue(NS, "icon", 0);
                    cur.screenOrientation = p.getAttributeIntValue(NS, "screenOrientation", cur.screenOrientation);
                    cur.configChanges = p.getAttributeIntValue(NS, "configChanges", cur.configChanges);
                    cur.launchMode = p.getAttributeIntValue(NS, "launchMode", 0);
                    cur.initOrder = p.getAttributeIntValue(NS, "initOrder", 0);
                    cur.windowSoftInputMode = p.getAttributeIntValue(NS, "windowSoftInputMode", 0);
                    cur.exportedDeclared = p.indexOf(NS, "exported") >= 0;
                    cur.exported = p.getAttributeBooleanValue(NS, "exported", false);
                    cur.enabled = p.getAttributeBooleanValue(NS, "enabled", true);
                    cur.authorities = p.getAttributeValue(NS, "authorities");
                    cur.grantUriPermissions = p.getAttributeBooleanValue(NS, "grantUriPermissions", false);
                    cur.process = p.getAttributeValue(NS, "process");
                    cur.permission = ("service".equals(tag) || "receiver".equals(tag) || "activity".equals(tag) ||
                        "activity-alias".equals(tag)) && p.indexOf(NS, "permission") < 0
                        ? appPermission : p.getAttributeValue(NS, "permission");
                    cur.readPermission = p.getAttributeValue(NS, "readPermission");
                    cur.writePermission = p.getAttributeValue(NS, "writePermission");
                    if (cur.parentActivity == null) cur.parentActivity = full(p.getAttributeValue(NS, "parentActivityName"));
                    if ("service".equals(tag)) services.add(cur);
                    else if ("receiver".equals(tag)) receivers.add(cur);
                    else if ("provider".equals(tag)) providers.add(cur);
                    else activities.add(cur);
                    break;
                }
                case "intent-filter": if (cur != null) {
                    filter = new Filter(); cur.filters.add(filter);
                    filter.priority = p.getAttributeIntValue(NS, "priority", 0);
                    if ("service".equals(cur.kind) && !cur.exportedDeclared) cur.exported = true;
                } break;
                case "action": if (filter != null) filter.actions.add(p.getAttributeValue(NS, "name")); break;
                case "category": if (filter != null) filter.categories.add(p.getAttributeValue(NS, "name")); break;
                case "data":
                    if (filter != null) {
                        String s = attrOrRef(p, "scheme"), h = attrOrRef(p, "host"), m = attrOrRef(p, "mimeType");
                        if (s != null) filter.schemes.add(s); if (h != null) filter.hosts.add(h); if (m != null) filter.mimeTypes.add(m);
                        for (int a = 0; a < p.getAttributeCount(); a++) {
                            String name = p.getAttributeName(a);
                            if (!"scheme".equals(name) && !"host".equals(name) && !"mimeType".equals(name))
                                filter.unsupportedDataConstraints = true;
                        }
                        readFilterData(filter, p, h, true);
                    }
                    break;
                case "meta-data": {
                    Bundle target = cur != null ? (cur.metaData != null ? cur.metaData : (cur.metaData = new Bundle())) : appMetaData;
                    readMetaData(p, target, v);
                    break;
                }
                }
            }
        } catch (Exception e) {
            android.util.Log.e("Megler", "the manifest could not be read", e);
            return;
        }
        if (packageName == null) return;
        int components = 0;
        for (int i = 0, count = Native.splitCount(); i < count; i++) {
            byte[] split = Native.readApkFile(i + 2, "AndroidManifest.xml");
            if (split == null) continue;
            for (Component c : splitComponents(split, packageName, appTheme, appTaskAffinity, appPermission)) {
                if ("service".equals(c.kind)) services.add(c);
                else if ("receiver".equals(c.kind)) receivers.add(c);
                else if ("provider".equals(c.kind)) providers.add(c);
                else activities.add(c);
                components++;
            }
        }
        if (components != 0) android.util.Log.i("Megler", "ACL package: registered split components");
    }

    private static void readMetaData(XmlBlock.Parser p, Bundle target, TypedValue v) {
        String name = p.getAttributeValue(NS, "name");
        int vi = p.indexOf(NS, "value"), ri = p.indexOf(NS, "resource");
        if (name == null) return;
        if (ri >= 0) target.putInt(name, p.getAttributeResourceValue(ri, 0));
        else if (vi >= 0) {
            p.getAttributeTypedValue(vi, v);
            // android:value references are resolved; android:resource returns the resource ID.
            if (v.type == TypedValue.TYPE_REFERENCE && v.data != 0) {
                try { android.content.res.Resources r = megler.AppRunner.application() != null ? megler.AppRunner.application().getResources() : android.content.res.Resources.getSystem(); r.getValue(v.data, v, true); }
                catch (RuntimeException e) { /* left as the id */ }
            }
            if (v.type == TypedValue.TYPE_STRING) target.putString(name, String.valueOf(v.string));
            else if (v.type == TypedValue.TYPE_INT_BOOLEAN) target.putBoolean(name, v.data != 0);
            else if (v.type == TypedValue.TYPE_FLOAT) target.putFloat(name, v.getFloat());
            else target.putInt(name, v.data);
        }
    }
    public static Component activity(String cls) { read(); for (Component c : activities) if (c.name.equals(cls)) return c; return null; }
    static boolean booleanAttribute(XmlBlock.Parser p, String name, boolean defaultValue, android.content.res.ResTable archive, boolean isArchive) {
        int index = p.indexOf(NS, name);
        if (index < 0) return defaultValue;
        int ref = p.getAttributeResourceValue(index, 0);
        if (ref == 0) return p.getAttributeBooleanValue(index, defaultValue);
        android.content.res.Resources resources = android.content.res.Resources.getSystem();
        if (!isArchive) return resources.getBoolean(ref);
        TypedValue value = new TypedValue();
        for (int depth = 0; depth < 20; depth++) {
            if ((ref >>> 24) == 1) return resources.getBoolean(ref);
            android.content.res.ResTable.Entry entry = archive == null ? null : archive.find(ref, resources.meglerConfig());
            if (entry == null || !archive.value(entry, value)) break;
            if (value.type >= TypedValue.TYPE_FIRST_INT && value.type <= TypedValue.TYPE_LAST_INT) return value.data != 0;
            if (value.type != TypedValue.TYPE_REFERENCE || value.data == 0) break;
            ref = value.data;
        }
        throw new android.content.res.Resources.NotFoundException("Invalid boolean resource #0x" + Integer.toHexString(ref));
    }
    public static Component launcher() {
        read();
        for (Component c : activities) for (Filter f : c.filters) if (f.categories.contains("android.intent.category.LAUNCHER") && f.actions.contains("android.intent.action.MAIN")) return c;
        for (Component c : activities) for (Filter f : c.filters) if (f.categories.contains("android.intent.category.LAUNCHER")) return c;
        return activities.isEmpty() ? null : activities.get(0);
    }
    /** The services (or receivers) of this app an intent names or whose filters take it. */
    public static java.util.List<Component> match(java.util.List<Component> list, android.content.Intent i) {
        read();
        java.util.ArrayList<Component> out = new java.util.ArrayList<>();
        android.content.ComponentName cn = i.getComponent();
        if (cn != null) {
            if (cn.getPackageName() != null && !cn.getPackageName().equals(megler.Native.packageName())) return out;
            for (Component c : list) if (c.name.equals(cn.getClassName())) { out.add(c); return out; }
            return out;
        }
        String action = i.getAction();
        if (action == null) return out;
        if (i.getPackage() != null && !i.getPackage().equals(megler.Native.packageName())) return out;
        for (Component c : list) for (Filter f : c.filters) if (matches(f, i)) { out.add(c); break; }
        return out;
    }
    /* an attribute that may name a string resource (Shazam's <data android:scheme="@string/...">): kept as "@<id>", read when used */
    private static String attrOrRef(XmlBlock.Parser p, String name) {
        int ref = p.getAttributeResourceValue(NS, name, 0);
        if (ref != 0) return "@" + ref;
        return p.getAttributeValue(NS, name);
    }
    static String val(String v) {
        if (v == null || !v.startsWith("@")) return v;
        try { return megler.ContextImpl.app().getResources().getString(Integer.parseInt(v.substring(1))); } catch (Throwable t) { return v; }
    }
    /** The process a component runs in, as Android names it: the app's own when none is named (or ""), "<package>:x" for
     *  ":x", and a string resource's text when the manifest names one (GmsCore's "@string/common_persistent_process"). */
    public static String processOf(Component c) {
        String pkg = megler.Native.packageName(), p = val(c.process);
        return p == null || p.isEmpty() ? pkg : p.startsWith(":") ? pkg + p : p;
    }
    private static boolean hasVal(java.util.List<String> list, String x) { for (String v : list) if (val(v).equals(x)) return true; return false; }
    /** Android's intent-filter match: the action (an intent without one passes any filter that lists one), the categories
     *  (each one the intent names must be the filter's, IntentFilter.matchCategories), then the data -- an intent with a URI
     *  needs a filter naming its scheme (and host, when the filter names hosts), one without needs a filter without schemes.
     *  The categories were not looked at: an intent for the phone's home screen (MAIN with CATEGORY_HOME) found the app's own
     *  launcher activity (MAIN with CATEGORY_LAUNCHER), which Facebook's Back on its sign-in and first-run screens, going home
     *  through a launcher of another signature, refused as its own -- and then ended the app rather than going home. */
    static boolean matches(Filter f, android.content.Intent i) {
        String action = i.getAction();
        if (action != null ? !f.actions.contains(action) : f.actions.isEmpty()) return false;
        java.util.Set<String> categories = i.getCategories();
        if (categories != null) for (String c : categories) if (!hasVal(f.categories, c)) return false;
        android.net.Uri d = i.getData();
        if (d == null) return f.schemes.isEmpty() || i.getType() != null && !f.mimeTypes.isEmpty();
        if (f.schemes.isEmpty() || !hasVal(f.schemes, d.getScheme())) return false;
        if (!f.hosts.isEmpty()) {
            String h = d.getHost();
            boolean hit = false;
            for (String fv : f.hosts) { String fh = val(fv); if (fh.equals(h) || "*".equals(fh) || (fh.startsWith("*") && h != null && h.endsWith(fh.substring(1)))) hit = true; }
            if (!hit) return false;
        }
        return true;
    }

    private static final String[] PATH_ATTRIBUTES = {"path", "pathPrefix", "pathPattern", "pathAdvancedPattern", "pathSuffix"};
    private static final String[] SSP_ATTRIBUTES = {"ssp", "sspPrefix", "sspPattern", "sspAdvancedPattern", "sspSuffix"};

    private static void readFilterData(Filter filter, XmlBlock.Parser parser, String host, boolean ownResources) {
        filter.usesOwnResources = ownResources;
        if (host != null) filter.ports.add(dataAttribute(parser, "port", ownResources));
        for (int kind = 0; kind < PATH_ATTRIBUTES.length; kind++) {
            String path = dataAttribute(parser, PATH_ATTRIBUTES[kind], ownResources);
            if (path != null) filter.paths.add(new android.os.PatternMatcher(path, kind));
            String ssp = dataAttribute(parser, SSP_ATTRIBUTES[kind], ownResources);
            if (ssp != null) filter.ssps.add(new android.os.PatternMatcher(ssp, kind));
        }
    }

    private static String dataAttribute(XmlBlock.Parser parser, String name, boolean ownResources) {
        return ownResources ? attrOrRef(parser, name) : parser.getAttributeValue(NS, name);
    }
    /** The activity an explicit or implicit intent would open in this app, or null. */
    public static Component resolve(android.content.Intent i) {
        return resolve(i, null, false);
    }

    public static Component resolve(android.content.Intent i, android.content.pm.ResolveInfo result, boolean includeFilter) {
        read();
        // (An implicit intent for another package is not for this app, though a filter of its own matches it: a Trusted Web
        // Activity's launcher asks the browser it found, com.android.browser, for its site by package, and MangaDex, whose
        // launcher has a filter for that site, was started again and again by its own request, its screen left blank.)
        if (i.getComponent() == null && i.getPackage() != null && !i.getPackage().equals(megler.Native.packageName())) return null;
        return resolveIn(activities, i, result, includeFilter);
    }
    /** The activity of these an explicit or implicit intent would open, or null. */
    public static Component resolveIn(java.util.List<Component> list, android.content.Intent i) {
        return resolveIn(list, i, null, false);
    }

    private static Component resolveIn(java.util.List<Component> list, android.content.Intent i,
            android.content.pm.ResolveInfo result, boolean includeFilter) {
        android.content.ComponentName cn = i.getComponent();
        if (cn != null) {
            for (Component c : list) if (c.name.equals(cn.getClassName())) return c;
            for (Component a : list) if (a.name.endsWith(cn.getClassName())) return a;
            return null;
        }
        String type = ActivityIntentMatch.typeOf(i);
        for (Component c : list) for (Filter f : c.filters) if (ActivityIntentMatch.matches(f, i, type)) {
            if (result != null) setResolvedFilter(result, f, includeFilter);
            return c;
        }
        return null;
    }

    public static android.content.pm.ResolveInfo withResolvedFilter(android.content.pm.ResolveInfo result,
            Component component, android.content.Intent intent, boolean includeFilter) {
        if (intent.getComponent() != null) return result;
        String type = ActivityIntentMatch.typeOf(intent);
        for (Filter f : component.filters) {
            if (!matches(f, intent) || !ActivityIntentMatch.matches(f, intent, type)) continue;
            setResolvedFilter(result, f, includeFilter);
            break;
        }
        return result;
    }

    private static void setResolvedFilter(android.content.pm.ResolveInfo result, Filter f, boolean includeFilter) {
        result.priority = f.priority;
        if (includeFilter) result.filter = toIntentFilter(f);
    }

    private static android.content.IntentFilter toIntentFilter(Filter f) {
        android.content.IntentFilter out = new android.content.IntentFilter();
        out.setPriority(f.priority);
        for (String action : f.actions) out.addAction(action);
        for (String category : f.categories) out.addCategory(category);
        for (String scheme : f.schemes) out.addDataScheme(ActivityIntentMatch.value(f, scheme));
        try {
            for (String type : f.mimeTypes) out.addDataType(ActivityIntentMatch.value(f, type));
            for (int i = 0; i < f.hosts.size(); i++) {
                String port = i < f.ports.size() ? f.ports.get(i) : null;
                out.addDataAuthority(ActivityIntentMatch.value(f, f.hosts.get(i)), ActivityIntentMatch.value(f, port));
            }
        } catch (android.content.IntentFilter.MalformedMimeTypeException | NumberFormatException e) {
            android.util.Log.w("Megler", "Cannot return malformed manifest intent filter", e);
            return null;
        }
        for (android.os.PatternMatcher path : f.paths) out.addDataPath(ActivityIntentMatch.value(f, path.getPath()), path.getType());
        for (android.os.PatternMatcher ssp : f.ssps)
            out.addDataSchemeSpecificPart(ActivityIntentMatch.value(f, ssp.getPath()), ssp.getType());
        return out;
    }

    /**
     * The activities (and their aliases) of another APK's manifest, package `pkg`: what megler.MicroG starts of Google Play
     * services in an app that hosts it. An activity that names no theme has its application's, as on Android.
     */
    public static ArrayList<Component> activitiesIn(byte[] manifest, String label, String pkg) {
        return readComponents(manifest, label, pkg, false, 0, pkg, null);
    }

    static ArrayList<Component> splitComponents(byte[] manifest, String pkg, int theme, String affinity, String permission) {
        return readComponents(manifest, "split manifest for " + pkg, pkg, true, theme, affinity, permission);
    }

    private static ArrayList<Component> readComponents(byte[] manifest, String label, String pkg,
            boolean split, int appTheme, String appAffinity, String appPermission) {
        ArrayList<Component> out = new ArrayList<>();
        try {
            XmlBlock.Parser p = new XmlBlock(manifest, label).newParser();
            Component cur = null; Filter filter = null;
            boolean inApp = false;
            String splitName = null;
            TypedValue value = new TypedValue();
            int t;
            while ((t = p.next()) != XmlPullParser.END_DOCUMENT) {
                String tag = p.getName();
                if (t == XmlPullParser.END_TAG) {
                    if ("intent-filter".equals(tag) && (!split || p.getDepth() == 4)) filter = null;
                    else if ("application".equals(tag) && (!split || p.getDepth() == 2)) inApp = false;
                    else if (split ? p.getDepth() == 3 : "activity".equals(tag) || "activity-alias".equals(tag)) cur = null;
                    continue;
                }
                if (t != XmlPullParser.START_TAG) continue;
                switch (tag) {
                case "manifest":
                    if (split) {
                        if (p.getDepth() != 1) break;
                        splitName = p.getAttributeValue(null, "split");
                        if (!pkg.equals(p.getAttributeValue(null, "package")) || splitName == null || splitName.isEmpty())
                            return out;
                    }
                    break;
                case "application":
                    if (split && (splitName == null || p.getDepth() != 2)) break;
                    inApp = true;
                    appTheme = p.getAttributeResourceValue(NS, "theme", appTheme);
                    appAffinity = affinity(p.getAttributeValue(NS, "taskAffinity"), appAffinity, pkg);
                    break;
                case "activity": case "activity-alias": case "service": case "receiver": case "provider": {
                    if (!inApp || (split ? p.getDepth() != 3 : !("activity".equals(tag) || "activity-alias".equals(tag)))) break;
                    String name = full(p.getAttributeValue(NS, "name"), pkg);
                    if (split && name == null) break;
                    cur = new Component();
                    cur.kind = tag;
                    cur.name = name;
                    cur.splitName = splitName;
                    cur.theme = appTheme;
                    cur.taskAffinity = affinity(p.getAttributeValue(NS, "taskAffinity"), appAffinity, pkg);
                    if ("activity-alias".equals(tag)) {
                        String target = full(p.getAttributeValue(NS, "targetActivity"), pkg);
                        for (Component a : out) if (a.name.equals(target)) { cur.theme = a.theme; cur.screenOrientation = a.screenOrientation; cur.configChanges = a.configChanges; cur.taskAffinity = a.taskAffinity; }
                        cur.parentActivity = target;
                    }
                    cur.theme = p.getAttributeResourceValue(NS, "theme", cur.theme);
                    cur.label = p.getAttributeResourceValue(NS, "label", 0);
                    cur.icon = p.getAttributeResourceValue(NS, "icon", 0);
                    cur.screenOrientation = p.getAttributeIntValue(NS, "screenOrientation", cur.screenOrientation);
                    cur.configChanges = p.getAttributeIntValue(NS, "configChanges", cur.configChanges);
                    cur.launchMode = p.getAttributeIntValue(NS, "launchMode", 0);
                    cur.windowSoftInputMode = p.getAttributeIntValue(NS, "windowSoftInputMode", 0);
                    cur.exportedDeclared = p.indexOf(NS, "exported") >= 0;
                    cur.exported = p.getAttributeBooleanValue(NS, "exported", false);
                    cur.enabled = p.getAttributeBooleanValue(NS, "enabled", true);
                    cur.process = p.getAttributeValue(NS, "process");
                    cur.permission = p.getAttributeValue(NS, "permission");
                    if (split) {
                        if (p.indexOf(NS, "permission") < 0 && ("service".equals(tag) || "receiver".equals(tag) ||
                                "activity".equals(tag) || "activity-alias".equals(tag)))
                            cur.permission = appPermission;
                        cur.authorities = p.getAttributeValue(NS, "authorities");
                        cur.initOrder = p.getAttributeIntValue(NS, "initOrder", 0);
                        cur.grantUriPermissions = p.getAttributeBooleanValue(NS, "grantUriPermissions", false);
                        cur.readPermission = p.getAttributeValue(NS, "readPermission");
                        cur.writePermission = p.getAttributeValue(NS, "writePermission");
                        if (cur.parentActivity == null) cur.parentActivity = full(p.getAttributeValue(NS, "parentActivityName"), pkg);
                    }
                    out.add(cur);
                    break;
                }
                case "intent-filter": if (cur != null && (!split || p.getDepth() == 4)) {
                    filter = new Filter(); cur.filters.add(filter);
                    filter.priority = p.getAttributeIntValue(NS, "priority", 0);
                    if ("service".equals(cur.kind) && !cur.exportedDeclared) cur.exported = true;
                } break;
                case "action": if (filter != null && (!split || p.getDepth() == 5)) filter.actions.add(p.getAttributeValue(NS, "name")); break;
                case "category": if (filter != null && (!split || p.getDepth() == 5)) filter.categories.add(p.getAttributeValue(NS, "name")); break;
                case "data":
                    if (filter != null && (!split || p.getDepth() == 5)) {
                        String s = dataAttribute(p, "scheme", split), h = dataAttribute(p, "host", split), m = dataAttribute(p, "mimeType", split);
                        if (s != null) filter.schemes.add(s); if (h != null) filter.hosts.add(h); if (m != null) filter.mimeTypes.add(m);
                        if (split) for (int a = 0; a < p.getAttributeCount(); a++) {
                            String name = p.getAttributeName(a);
                            if (!"scheme".equals(name) && !"host".equals(name) && !"mimeType".equals(name))
                                filter.unsupportedDataConstraints = true;
                        }
                        readFilterData(filter, p, h, split);
                    }
                    break;
                case "meta-data":
                    if (split && cur != null && p.getDepth() == 4) {
                        if (cur.metaData == null) cur.metaData = new Bundle();
                        readMetaData(p, cur.metaData, value);
                    }
                    break;
                }
            }
        } catch (Exception e) { android.util.Log.e("Megler", "the manifest of " + pkg + " could not be read", e); }
        return out;
    }
    private static String full(String n, String pkg) {
        if (n == null) return null;
        if (n.startsWith(".")) return pkg + n;
        if (n.indexOf('.') < 0) return pkg + "." + n;
        return n;
    }
    /*
     * android:taskAffinity as Android's PackageParser.buildTaskAffinityName reads it: none named is the default (an activity
     * has its application's, an application its package's), an empty one is no affinity at all, and ":x" is the package's own
     * "<package>:x". Activity.finishAffinity finishes the activities of the caller's affinity (megler.AppRunner).
     */
    private static String affinity(String named, String byDefault, String pkg) {
        if (named == null) return byDefault;
        if (named.isEmpty()) return null;
        return named.startsWith(":") ? pkg + named : named;
    }
}
