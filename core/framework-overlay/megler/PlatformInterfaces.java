package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.os.Binder;
import android.os.IBinder;
import android.os.IInterface;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;

/**
 * The platform's hidden service interfaces -- IPackageManager, IActivityManager, INotificationManager -- answered in the app's
 * own process, for an app of the platform's own (Android's Settings, which has Android 9's framework after Megler's and so
 * the interfaces themselves).
 *
 * On Android such an app reaches the system's services through these interfaces (AppGlobals.getPackageManager(),
 * ActivityManager.getService(), INotificationManager.Stub.asInterface(ServiceManager.getService("notification"))). Here the
 * binder the service manager gives for such a name carries a local interface (attach): a java.lang.reflect.Proxy of the
 * platform's interface whose calls go to the object that answers for it here (Packages, Activities, Notifications) -- the
 * method of the same name whose parameters take the call's arguments -- and every other method answers what the binder's
 * empty reply would: false, 0, null, an empty list. A List answered where the interface says ParceledListSlice is made one.
 * The interface's Stub.asInterface finds the local interface and calls it directly, as it does in the service's own
 * process.
 *
 * The package service's (IPackageManager, "package") is every app's, as on Android, where any app may call it: Megler's
 * framework declares that interface itself (android.content.pm.IPackageManager: Android 9's methods, and the forms with long
 * flags of Android 13 and later, which Packages answers too), and an app that reads its own signature through it -- MT
 * Manager's protection library, from its JNI_OnLoad (issue #36) -- is told the package manager's answer: the APK's real
 * certificates.
 */
public final class PlatformInterfaces {
    private PlatformInterfaces() {}

    /** What answers for the interface of that descriptor here, or null where nothing does (every call answered with nothing). */
    private static Object target(String descriptor) {
        switch (descriptor) {
            case "android.content.pm.IPackageManager": return new Packages();
            case "android.app.IActivityManager": return new Activities();
            case "android.view.IWindowManager": return new Windows();
            case "android.net.INetworkStatsService": return new NetStats();
            case "android.net.INetworkStatsSession": return new NetStatsSession();
            case "android.app.INotificationManager": return new Notifications();
            case "com.android.internal.app.IBatteryStats": return new Battery();
            case "com.android.internal.app.procstats.IProcessStats": return new Processes();
            case "android.webkit.IWebViewUpdateService": return new WebViews();
            case "android.hardware.usb.IUsbManager": return new Usb();
            case "android.debug.IAdbManager": return new Usb();
            case "android.security.IKeyChainService": return new KeyChains();
            case "android.security.IKeystoreService": return new Keystore();
            case "com.android.internal.widget.ILockSettings": return new LockSettings();
            default: return null;
        }
    }

    /** The local interface of that descriptor, as a service's binder here gives it: a service bound by intent that Megler has
     *  no app for (KeyChain.bind: the KeyChain app's). */
    public static IInterface local(String descriptor) { return new Local(descriptor).queryLocalInterface(descriptor); }

    /** The binder the service manager gives an app of the platform's own for a service of that descriptor (or name). */
    public static Binder binder(String descriptor) { return new Local(descriptor); }

    /**
     * A service's binder whose local interface is made for whatever interface the platform's code asks it for
     * (queryLocalInterface, which the interface's Stub.asInterface calls with its descriptor): the object that answers for it
     * here, or none, every call then answering as the empty reply would -- but for a list, which the proxy of the platform's
     * own would read as null (Display's overlays were null, and Settings ended there).
     */
    private static final class Local extends Binder {
        private final HashMap<String, IInterface> made = new HashMap<>();
        Local(String descriptor) { super(descriptor); }
        @Override public IInterface queryLocalInterface(String descriptor) {
            if (descriptor == null) return null;
            synchronized (made) {
                if (made.containsKey(descriptor)) return made.get(descriptor);
                IInterface i = null;
                try {
                    Class<?> iface = Class.forName(descriptor);
                    if (iface.isInterface() && IInterface.class.isAssignableFrom(iface)) {
                        ClassLoader loader = iface.getClassLoader() != null ? iface.getClassLoader() : PlatformInterfaces.class.getClassLoader();
                        i = (IInterface) Proxy.newProxyInstance(loader, new Class<?>[] { iface }, new Handler(target(descriptor), this));
                    }
                } catch (Throwable t) {
                    android.util.Log.w("Megler", "platform: no local " + descriptor + ": " + t);
                }
                made.put(descriptor, i);
                return i;
            }
        }
    }

    /** The local interface of the service of that name (AppGlobals.getPackageManager: "package"), or null. */
    public static Object service(String name) {
        IBinder b = android.os.ServiceManager.getService(name);
        if (!(b instanceof Binder)) return null;
        String descriptor = ((Binder) b).getInterfaceDescriptor();
        return descriptor == null ? null : b.queryLocalInterface(descriptor);
    }

    private static final class Handler implements InvocationHandler {
        private final Object target;
        private final IBinder binder;
        private final HashMap<Method, Method> found = new HashMap<>();
        Handler(Object target, IBinder binder) { this.target = target; this.binder = binder; }

        @Override public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            String name = m.getName();
            int n = args == null ? 0 : args.length;
            if (n == 0 && name.equals("asBinder")) return binder;
            if (m.getDeclaringClass() == Object.class) {
                if (name.equals("equals")) return proxy == args[0];
                if (name.equals("hashCode")) return System.identityHashCode(proxy);
                return "Megler's local " + binder.getInterfaceDescriptor();
            }
            Method t = null;
            if (target != null) {
                synchronized (found) {
                    if (found.containsKey(m)) t = found.get(m);
                    else { t = answering(m); found.put(m, t); }
                }
            }
            if (t == null) return zero(m.getReturnType());
            try {
                return convert(t.invoke(target, args), m.getReturnType());
            } catch (InvocationTargetException e) {
                Throwable c = e.getCause();
                if (c instanceof RuntimeException || c instanceof Error) throw c;
                return zero(m.getReturnType());
            }
        }

        /** The target's public method of that name whose parameters take the interface method's, or null. */
        private Method answering(Method m) {
            Class<?>[] want = m.getParameterTypes();
            for (Method c : target.getClass().getMethods()) {
                if (!c.getName().equals(m.getName()) || c.getDeclaringClass() == Object.class) continue;
                Class<?>[] have = c.getParameterTypes();
                if (have.length != want.length) continue;
                boolean ok = true;
                for (int i = 0; i < have.length && ok; i++) ok = have[i] == Object.class || have[i].isAssignableFrom(want[i]);
                if (ok) { c.setAccessible(true); return c; }
            }
            return null;
        }
    }

    /** What the interface's method returns of the target's answer: a List made the ParceledListSlice it asks for. */
    private static Object convert(Object r, Class<?> type) {
        if (r == null) return zero(type);
        if (type.isPrimitive() || type.isInstance(r)) return r;
        if (r instanceof List) {
            try { return type.getConstructor(List.class).newInstance(r); } catch (Throwable t) {}
        }
        return r;
    }

    /** What the binder's empty reply would have said: false, 0, null; an empty list or array for a list or an array. */
    private static Object zero(Class<?> type) {
        if (type == boolean.class) return Boolean.FALSE;
        if (type == int.class) return 0;
        if (type == long.class) return 0L;
        if (type == float.class) return 0f;
        if (type == double.class) return 0d;
        if (type == byte.class) return (byte) 0;
        if (type == short.class) return (short) 0;
        if (type == char.class) return (char) 0;
        if (type == List.class) return new ArrayList<>();
        // (An array as the proxy reads one of no elements from the empty reply: a length of 0, not null.)
        if (type.isArray()) return java.lang.reflect.Array.newInstance(type.getComponentType(), 0);
        if (type.getName().equals("android.content.pm.ParceledListSlice")) {
            try { return type.getConstructor(List.class).newInstance(new ArrayList<>()); } catch (Throwable t) { return null; }
        }
        return null;
    }

    private static PackageManager pm() { return ContextImpl.app().getPackageManager(); }

    /** An IPackageDataObserver told that the package's data or cache is gone (onRemoveCompleted), as Android tells it; the
     *  interface is the platform's own, which Megler's framework names only as a type. */
    public static void tellRemoved(Object observer, String pkg, boolean succeeded) {
        if (observer == null) return;
        try {
            observer.getClass().getMethod("onRemoveCompleted", String.class, boolean.class).invoke(observer, pkg, succeeded);
        } catch (Throwable t) {
            android.util.Log.w("Megler", "platform: the observer of " + pkg + "'s storage could not be told: " + t);
        }
    }

    /** IPackageManager: the package manager's own answers (android.content.pm.PackageManager, which knows the phone's apps). */
    public static final class Packages {
        public void checkPackageStartable(String pkg, int user) {}
        public int checkUidPermission(String permission, int uid) {
            String[] pkgs = pm().getPackagesForUid(uid);
            if (pkgs != null) for (String p : pkgs) if (pm().checkPermission(permission, p) == PackageManager.PERMISSION_GRANTED) return PackageManager.PERMISSION_GRANTED;
            return PackageManager.PERMISSION_DENIED;
        }
        public int checkPermission(String permission, String pkg, int user) { return pm().checkPermission(permission, pkg); }
        public ActivityInfo getActivityInfo(ComponentName c, int flags, int user) {
            try { return pm().getActivityInfo(c, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public ActivityInfo getReceiverInfo(ComponentName c, int flags, int user) {
            try { return pm().getReceiverInfo(c, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public ServiceInfo getServiceInfo(ComponentName c, int flags, int user) {
            try { return pm().getServiceInfo(c, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public ApplicationInfo getApplicationInfo(String pkg, int flags, int user) {
            try { return pm().getApplicationInfo(pkg, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public PackageInfo getPackageInfo(String pkg, int flags, int user) {
            try { return pm().getPackageInfo(pkg, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public PackageInfo getPackageInfoVersioned(android.content.pm.VersionedPackage p, int flags, int user) { return p == null ? null : getPackageInfo(p.getPackageName(), flags, user); }
        public String getInstallerPackageName(String pkg) {
            try { return pm().getInstallerPackageName(pkg); } catch (IllegalArgumentException e) { return null; }
        }
        public android.content.pm.InstallSourceInfo getInstallSourceInfo(String pkg) {
            try { return pm().getInstallSourceInfo(pkg); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public android.content.pm.InstallSourceInfo getInstallSourceInfo(String pkg, int user) { return getInstallSourceInfo(pkg); }
        public int checkSignatures(String a, String b) { return pm().checkSignatures(a, b); }
        public android.content.pm.ProviderInfo getProviderInfo(ComponentName c, int flags, int user) {
            try { return pm().getProviderInfo(c, flags); } catch (PackageManager.NameNotFoundException e) { return null; }
        }
        public android.content.pm.ProviderInfo resolveContentProvider(String authority, int flags, int user) { return pm().resolveContentProvider(authority, flags); }
        public android.content.pm.ResolveInfo resolveService(Intent i, String type, int flags, int user) { return pm().resolveService(i, flags); }
        public List<android.content.pm.ResolveInfo> queryIntentContentProviders(Intent i, String type, int flags, int user) { return pm().queryIntentContentProviders(i, flags); }
        /*
         * Android 13 and later: the same with their flags as a long (IPackageManager declares both forms). The flags of the
         * int forms are what these give; Android 13's higher ones are not asked of the package manager.
         */
        public PackageInfo getPackageInfo(String pkg, long flags, int user) { return getPackageInfo(pkg, (int) flags, user); }
        public PackageInfo getPackageInfoVersioned(android.content.pm.VersionedPackage p, long flags, int user) { return getPackageInfoVersioned(p, (int) flags, user); }
        public int getPackageUid(String pkg, long flags, int user) { return getPackageUid(pkg, (int) flags, user); }
        public ApplicationInfo getApplicationInfo(String pkg, long flags, int user) { return getApplicationInfo(pkg, (int) flags, user); }
        public ActivityInfo getActivityInfo(ComponentName c, long flags, int user) { return getActivityInfo(c, (int) flags, user); }
        public ActivityInfo getReceiverInfo(ComponentName c, long flags, int user) { return getReceiverInfo(c, (int) flags, user); }
        public ServiceInfo getServiceInfo(ComponentName c, long flags, int user) { return getServiceInfo(c, (int) flags, user); }
        public android.content.pm.ProviderInfo getProviderInfo(ComponentName c, long flags, int user) { return getProviderInfo(c, (int) flags, user); }
        public android.content.pm.ResolveInfo resolveIntent(Intent i, String type, long flags, int user) { return resolveIntent(i, type, (int) flags, user); }
        public android.content.pm.ResolveInfo resolveService(Intent i, String type, long flags, int user) { return resolveService(i, type, (int) flags, user); }
        public List<android.content.pm.ResolveInfo> queryIntentActivities(Intent i, String type, long flags, int user) { return queryIntentActivities(i, type, (int) flags, user); }
        public List<android.content.pm.ResolveInfo> queryIntentReceivers(Intent i, String type, long flags, int user) { return queryIntentReceivers(i, type, (int) flags, user); }
        public List<android.content.pm.ResolveInfo> queryIntentServices(Intent i, String type, long flags, int user) { return queryIntentServices(i, type, (int) flags, user); }
        public List<android.content.pm.ResolveInfo> queryIntentContentProviders(Intent i, String type, long flags, int user) { return queryIntentContentProviders(i, type, (int) flags, user); }
        public List<PackageInfo> getInstalledPackages(long flags, int user) { return getInstalledPackages((int) flags, user); }
        public List<ApplicationInfo> getInstalledApplications(long flags, int user) { return getInstalledApplications((int) flags, user); }
        public android.content.pm.ProviderInfo resolveContentProvider(String authority, long flags, int user) { return resolveContentProvider(authority, (int) flags, user); }
        public List<PackageInfo> getPackagesHoldingPermissions(String[] permissions, long flags, int user) { return getPackagesHoldingPermissions(permissions, (int) flags, user); }
        public List<ApplicationInfo> getInstalledApplications(int flags, int user) { return pm().getInstalledApplications(flags); }
        public List<PackageInfo> getInstalledPackages(int flags, int user) { return pm().getInstalledPackages(flags); }
        /** The packages that ask for any of those permissions (the special app access screens). */
        public List<PackageInfo> getPackagesHoldingPermissions(String[] permissions, int flags, int user) {
            ArrayList<PackageInfo> out = new ArrayList<>();
            for (PackageInfo p : pm().getInstalledPackages(flags | PackageManager.GET_PERMISSIONS)) {
                if (p.requestedPermissions == null) continue;
                boolean any = false;
                for (String r : p.requestedPermissions) for (String w : permissions) any |= w.equals(r);
                if (any) out.add(p);
            }
            return out;
        }
        public String[] getAppOpPermissionPackages(String permission) {
            ArrayList<String> out = new ArrayList<>();
            for (PackageInfo p : getPackagesHoldingPermissions(new String[] { permission }, 0, 0)) out.add(p.packageName);
            return out.toArray(new String[0]);
        }
        public boolean isPackageAvailable(String pkg, int user) { return getPackageInfo(pkg, 0, user) != null; }
        public int installExistingPackageAsUser(String pkg, int user, int flags, int reason) { return isPackageAvailable(pkg, user) ? 1 : -3; }
        public boolean getBlockUninstallForUser(String pkg, int user) { return false; }
        public boolean isPackageSuspendedForUser(String pkg, int user) { return false; }
        public boolean setApplicationHiddenSettingAsUser(String pkg, boolean hidden, int user) { return false; }
        public int getApplicationEnabledSetting(String pkg, int user) { return PackageManager.COMPONENT_ENABLED_STATE_DEFAULT; }
        public int getComponentEnabledSetting(ComponentName c, int user) { return PackageManager.COMPONENT_ENABLED_STATE_DEFAULT; }
        public String[] getPackagesForUid(int uid) { return pm().getPackagesForUid(uid); }
        public String getNameForUid(int uid) { return pm().getNameForUid(uid); }
        public int getPackageUid(String pkg, int flags, int user) {
            try { return pm().getPackageUid(pkg, flags); } catch (PackageManager.NameNotFoundException e) { return -1; }
        }
        public List<android.content.pm.ResolveInfo> queryIntentActivities(Intent i, String type, int flags, int user) { return pm().queryIntentActivities(i, flags); }
        public List<android.content.pm.ResolveInfo> queryIntentServices(Intent i, String type, int flags, int user) { return pm().queryIntentServices(i, flags); }
        public List<android.content.pm.ResolveInfo> queryIntentReceivers(Intent i, String type, int flags, int user) { return pm().queryBroadcastReceivers(i, flags); }
        public android.content.pm.ResolveInfo resolveIntent(Intent i, String type, int flags, int user) { return pm().resolveActivity(i, flags); }
        public boolean hasSystemFeature(String name, int version) { return pm().hasSystemFeature(name, version); }
        public boolean isSafeMode() { return false; }
        public boolean isOnlyCoreApps() { return false; }
        public boolean isUpgrade() { return false; }
        public boolean isFirstBoot() { return false; }
    }

    /**
     * IKeyChainService: the KeyChain app's service, which Megler has no app for (android.security.KeyChain.bind gives this): the
     * authorities every app trusts, the Android root's etc/security/cacerts (android.security.net.config's
     * SystemCertificateSource), each named as Android's TrustedCertificateStore names it, "system:" and the file's name; and
     * the authorities the user installed (megler.UserCerts), "user:" and theirs, which may be removed (deleteCaCertificate) and
     * installed (installCaCertificate); none of the system's removed. Android's Settings lists them in Trusted credentials.
     */
    public static final class KeyChains {
        private static java.io.File dir() {
            String root = System.getenv("ANDROID_ROOT");
            return new java.io.File((root != null ? root : "/system") + "/etc/security/cacerts");
        }
        private static java.io.File file(String alias) {
            if (alias != null && alias.startsWith("user:")) {
                String name = alias.substring(5);
                java.io.File f = new java.io.File(UserCerts.addedDirectory(), name);
                return UserCerts.valid(name) && f.isFile() ? f : null;
            }
            if (alias == null || !alias.startsWith("system:")) return null;
            String name = alias.substring(7);
            if (name.isEmpty() || name.indexOf('/') >= 0) return null;
            java.io.File f = new java.io.File(dir(), name);
            return f.isFile() ? f : null;
        }
        public List<String> getSystemCaAliases() {
            ArrayList<String> out = new ArrayList<>();
            String[] names = dir().list();
            if (names != null) {
                java.util.Arrays.sort(names);
                for (String n : names) out.add("system:" + n);
            }
            return out;
        }
        /* The user's authorities (megler.UserCerts): Settings' Trusted credentials lists them on its User tab, and removes one. */
        public List<String> getUserCaAliases() {
            ArrayList<String> out = new ArrayList<>();
            for (String n : UserCerts.names()) out.add("user:" + n);
            return out;
        }
        public boolean deleteCaCertificate(String alias) { return alias != null && alias.startsWith("user:") && UserCerts.remove(alias); }
        public String installCaCertificate(byte[] bytes) {
            java.util.List<java.security.cert.X509Certificate> certs = UserCerts.parse(bytes);
            String name = certs.isEmpty() ? null : UserCerts.install(certs.get(0));
            return name != null ? "user:" + name : null;
        }
        public boolean containsCaAlias(String alias) { return file(alias) != null; }
        public byte[] getEncodedCaCertificate(String alias, boolean includeDeletedSystem) {
            java.io.File f = file(alias);
            if (f == null) return null;
            try (java.io.InputStream in = new java.io.BufferedInputStream(new java.io.FileInputStream(f))) {
                return java.security.cert.CertificateFactory.getInstance("X.509").generateCertificate(in).getEncoded();
            } catch (Exception e) {
                android.util.Log.w("Megler", "platform: the authority " + alias + " could not be read: " + e);
                return null;
            }
        }
        public List<String> getCaCertificateChainAliases(String rootAlias, boolean includeDeletedSystem) {
            ArrayList<String> out = new ArrayList<>();
            if (file(rootAlias) != null) out.add(rootAlias);
            return out;
        }
    }

    /**
     * IKeystoreService ("android.security.keystore"): Android 9's keystore daemon for an app of the platform's own, which
     * reaches it through android.security.KeyStore (the platform's class). Its state is UNLOCKED (NO_ERROR), as keystore
     * answers once the phone's user has unlocked it: what it keeps here is in the app's own folder, which Windows keeps for
     * that package alone and guards with the phone's own lock, never locked nor waiting for a password of Android's. The
     * blobs an app keeps by name with KeyStore.put -- Android's Settings' VPN profiles (Credentials.VPN + the profile's key)
     * and the lockdown VPN's name (LOCKDOWN_VPN) -- are kept as keystore keeps them, a file for each uid and name
     * (/data/misc/keystore/user_0/<uid>_<name> there; here keystore/, the name written in hex, as Windows' file names do not
     * tell capitals apart), and answered as keystore answers: a name not kept is KEY_NOT_FOUND, for get a
     * ServiceSpecificException, which KeyStore.get turns into null; list gives the names after the prefix asked for. The keys
     * of keymaster (generateKey, begin...) are not here: an app's AndroidKeyStore is megler.KeyStoreProvider's. Before,
     * every call answered nothing, and getState's 0 is no state KeyStore knows: Settings' VPN dialog ended at its onResume
     * (KeyStore.isUnlocked: "AssertionError: 1", 0.1.0.799), and a VPN profile saved would have been gone at once.
     */
    public static final class Keystore {
        /* keystore's ResponseCode */
        private static final int NO_ERROR = 1, SYSTEM_ERROR = 4, KEY_NOT_FOUND = 7;
        private static final Object LOCK = new Object();
        private static java.io.File dir() { return new java.io.File(Native.dataDir(), "keystore"); }
        /* KeyStore.UID_SELF (-1): the caller's own */
        private static int uid(long uid) { return uid == -1 ? android.os.Process.myUid() : (int) uid; }
        private static String hex(String name) {
            StringBuilder s = new StringBuilder();
            for (byte b : name.getBytes(java.nio.charset.StandardCharsets.UTF_8)) s.append(String.format("%02x", b & 0xff));
            return s.toString();
        }
        private static String unhex(String h) {
            if (h.length() % 2 != 0) return null;
            byte[] b = new byte[h.length() / 2];
            try {
                for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(h.substring(2 * i, 2 * i + 2), 16);
            } catch (NumberFormatException e) {
                return null;
            }
            return new String(b, java.nio.charset.StandardCharsets.UTF_8);
        }
        private static java.io.File file(String name, int uid) { return new java.io.File(dir(), uid(uid) + "_" + hex(name == null ? "" : name)); }

        public int getState(int user) { return NO_ERROR; }
        public int isEmpty(int user) {
            String[] names = dir().list();
            return names == null || names.length == 0 ? 1 : 0;
        }
        public byte[] get(String name, int uid) {
            synchronized (LOCK) {
                java.io.File f = file(name, uid);
                if (f.isFile()) {
                    try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
                        java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
                        byte[] buf = new byte[4096];
                        for (int n; (n = in.read(buf)) > 0; ) bytes.write(buf, 0, n);
                        return bytes.toByteArray();
                    } catch (java.io.IOException e) {
                        android.util.Log.w("Megler", "keystore: " + name + " could not be read: " + e);
                        throw new android.os.ServiceSpecificException(SYSTEM_ERROR);
                    }
                }
            }
            /* (With no frames: KeyStore.get logs it, and Settings' VPN screen asks for the lockdown VPN's name every second.) */
            android.os.ServiceSpecificException none = new android.os.ServiceSpecificException(KEY_NOT_FOUND);
            none.setStackTrace(new StackTraceElement[0]);
            throw none;
        }
        public int insert(String name, byte[] item, int uid, int flags) {
            synchronized (LOCK) {
                java.io.File f = file(name, uid), part = new java.io.File(f.getPath() + ".new");
                dir().mkdirs();
                try (java.io.FileOutputStream out = new java.io.FileOutputStream(part)) {
                    out.write(item == null ? new byte[0] : item);
                } catch (java.io.IOException e) {
                    android.util.Log.w("Megler", "keystore: " + name + " could not be kept: " + e);
                    part.delete();
                    return SYSTEM_ERROR;
                }
                f.delete();
                return part.renameTo(f) ? NO_ERROR : SYSTEM_ERROR;
            }
        }
        public int del(String name, int uid) {
            synchronized (LOCK) { return file(name, uid).delete() ? NO_ERROR : KEY_NOT_FOUND; }
        }
        public int exist(String name, int uid) {
            synchronized (LOCK) { return file(name, uid).isFile() ? NO_ERROR : KEY_NOT_FOUND; }
        }
        public String[] list(String prefix, int uid) {
            ArrayList<String> out = new ArrayList<>();
            String own = uid(uid) + "_", p = prefix == null ? "" : prefix;
            synchronized (LOCK) {
                String[] names = dir().list();
                if (names != null) {
                    for (String n : names) {
                        if (!n.startsWith(own) || n.endsWith(".new")) continue;
                        String name = unhex(n.substring(own.length()));
                        if (name != null && name.startsWith(p)) out.add(name.substring(p.length()));
                    }
                }
            }
            java.util.Collections.sort(out);
            return out.toArray(new String[0]);
        }
        /* (In seconds, as keystore gives a file's st_mtime; -1 for none.) */
        public long getmtime(String name, int uid) {
            java.io.File f = file(name, uid);
            return f.isFile() ? f.lastModified() / 1000 : -1;
        }
        public int clear_uid(long uid) {
            String own = uid(uid) + "_";
            synchronized (LOCK) {
                String[] names = dir().list();
                if (names != null) for (String n : names) if (n.startsWith(own)) new java.io.File(dir(), n).delete();
            }
            return NO_ERROR;
        }
        public int reset() {
            synchronized (LOCK) {
                String[] names = dir().list();
                if (names != null) for (String n : names) new java.io.File(dir(), n).delete();
            }
            return NO_ERROR;
        }
        /* The user's password guards nothing here: each answered as keystore answers for a user it has. */
        public int lock(int user) { return NO_ERROR; }
        public int unlock(int user, String password) { return NO_ERROR; }
        public int onUserPasswordChanged(int user, String password) { return NO_ERROR; }
        public int onUserAdded(int user, int parent) { return NO_ERROR; }
        public int onUserRemoved(int user) { return NO_ERROR; }
    }

    /**
     * ILockSettings: the screen lock Android's Settings sets (LockPatternUtils), kept as its lock settings service keeps it --
     * the credential's kind and a salted PBKDF2 hash of it, never the credential itself, and the service's own settings
     * (lockscreen.password_type...) -- in the store all of Megler's packages share (megler.Defaults, "lock."), so that
     * Settings shows the lock it was given, asks for it before it is changed and checks it as Android's does. It locks
     * nothing: the phone's lock is Windows' own, which an app can neither set nor read, and the user is told so as a lock
     * is set. Before, every call answered nothing: a lock "saved" was gone at once and Settings said None.
     */
    public static final class LockSettings {
        private static final String PREFIX = "lock.", TYPE = "lock.credential_type", HASH = "lock.credential_hash";
        public boolean getBoolean(String key, boolean def, int user) { String v = Defaults.get(PREFIX + key); return v != null ? Boolean.parseBoolean(v) : def; }
        public long getLong(String key, long def, int user) {
            String v = Defaults.get(PREFIX + key);
            try { return v != null ? Long.parseLong(v) : def; } catch (NumberFormatException e) { return def; }
        }
        public String getString(String key, String def, int user) { String v = Defaults.get(PREFIX + key); return v != null ? v : def; }
        public void setBoolean(String key, boolean value, int user) { Defaults.set(PREFIX + key, Boolean.toString(value)); }
        public void setLong(String key, long value, int user) { Defaults.set(PREFIX + key, Long.toString(value)); }
        public void setString(String key, String value, int user) { Defaults.set(PREFIX + key, value); }
        public boolean havePassword(int user) { return "2".equals(Defaults.get(TYPE)); }
        public boolean havePattern(int user) { return "1".equals(Defaults.get(TYPE)); }
        public boolean getSeparateProfileChallengeEnabled(int user) { return false; }
        public boolean checkVoldPassword(int user) { return false; }
        /* (Android 9's: the credential, its kind -- -1 none, 1 a pattern, 2 a password or PIN -- the one before, the quality, the user) */
        public void setLockCredential(String credential, int type, String saved, int quality, int user) {
            if (type == -1 || credential == null) {
                Defaults.set(TYPE, null);
                Defaults.set(HASH, null);
                android.util.Log.i("Megler", "Android's screen lock: none");
                return;
            }
            Defaults.set(HASH, hash(credential, null));
            Defaults.set(TYPE, Integer.toString(type));
            android.util.Log.i("Megler", "Android's screen lock: a " + (type == 1 ? "pattern" : "password") + ", kept for Android's apps; the phone is locked by Windows");
            String text = "Megler keeps this screen lock for Android's apps and asks for it before it is changed. It doesn't lock the phone: Windows does, with its own PIN.";
            new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> android.widget.Toast.makeText(ContextImpl.app(), text, android.widget.Toast.LENGTH_LONG).show());
        }
        public Object checkCredential(String credential, int type, int user, Object progress) { return verify(credential); }
        public Object verifyCredential(String credential, int type, long challenge, int user) { return verify(credential); }
        private static Object verify(String credential) {
            String kept = Defaults.get(HASH);
            boolean ok = kept == null ? credential == null || credential.isEmpty() : credential != null && kept.equals(hash(credential, kept));
            try {
                Class<?> r = Class.forName("com.android.internal.widget.VerifyCredentialResponse");
                return r.getField(ok ? "OK" : "ERROR").get(null);
            } catch (ReflectiveOperationException e) {
                android.util.Log.w("Megler", "platform: no VerifyCredentialResponse: " + e);
                return null;
            }
        }
        /* salt:hash of the credential (PBKDF2 with HMAC-SHA1, 20000 rounds), the salt new or that of `kept` */
        private static String hash(String credential, String kept) {
            try {
                byte[] salt;
                if (kept != null && kept.indexOf(':') > 0) salt = android.util.Base64.decode(kept.substring(0, kept.indexOf(':')), android.util.Base64.NO_WRAP);
                else { salt = new byte[16]; new java.security.SecureRandom().nextBytes(salt); }
                javax.crypto.SecretKeyFactory f = javax.crypto.SecretKeyFactory.getInstance("PBKDF2WithHmacSHA1");
                byte[] h = f.generateSecret(new javax.crypto.spec.PBEKeySpec(credential.toCharArray(), salt, 20000, 256)).getEncoded();
                return android.util.Base64.encodeToString(salt, android.util.Base64.NO_WRAP) + ":" + android.util.Base64.encodeToString(h, android.util.Base64.NO_WRAP);
            } catch (java.security.GeneralSecurityException e) {
                throw new IllegalStateException("no PBKDF2 here", e);
            }
        }
    }

    /** IActivityManager: the phone's one user, running; the activity that started this one unknown. */
    public static final class Activities {
        public android.content.pm.UserInfo getCurrentUser() { return android.content.pm.UserInfo.owner(); }
        public boolean isUserRunning(int user, int flags) { return user == 0; }
        public int getProcessLimit() { return -1; }
        public int getLaunchedFromUid(IBinder token) { return android.os.Process.myUid(); }
        public String getLaunchedFromPackage(IBinder token) { return Native.packageName(); }
        public boolean switchUser(int user) { return user == 0; }
        public long[] getProcessPss(int[] pids) { return new long[pids == null ? 0 : pids.length]; }
        /* The configuration every app has, and its languages as Android's Settings sets them (LocalePicker.updateLocales):
           every app's (megler.Look). */
        public android.content.res.Configuration getConfiguration() { return new android.content.res.Configuration(Screen.configuration()); }
        public void updatePersistentConfiguration(android.content.res.Configuration c) {
            if (c != null && !c.getLocales().isEmpty()) Look.setLocales(c.getLocales());
        }
    }

    /**
     * INetworkStatsService: the phone's data usage, as a statistics service with nothing counted answers -- a session whose
     * summaries and histories are empty (Windows' own count of the phone's data is not read here). The service answered
     * nothing: Android's Settings' Data usage, started by its intent, found no session (DataUsageController: "no stats
     * session") and ended on the null it made of it.
     */
    public static final class NetStats {
        public Object openSession() { return local("android.net.INetworkStatsSession"); }
        public Object openSessionForUsageStats(int flags, String callingPackage) { return openSession(); }
        public String[] getMobileIfaces() { return new String[0]; }
    }
    /** INetworkStatsSession: empty statistics (NetworkStats) and histories (Android 9's NetworkStatsHistory, of hour buckets). */
    public static final class NetStatsSession {
        public Object getSummaryForNetwork(Object template, long start, long end) { return new android.net.NetworkStats(android.os.SystemClock.elapsedRealtime(), 0); }
        public Object getSummaryForAllUid(Object template, long start, long end, boolean includeTags) { return new android.net.NetworkStats(android.os.SystemClock.elapsedRealtime(), 0); }
        public Object getHistoryForNetwork(Object template, int fields) { return history(); }
        public Object getHistoryForUid(Object template, int uid, int set, int tag, int fields) { return history(); }
        public Object getHistoryIntervalForUid(Object template, int uid, int set, int tag, int fields, long start, long end) { return history(); }
        public int[] getRelevantUids() { return new int[0]; }
        public void close() {}
        private static Object history() {
            try {
                return Class.forName("android.net.NetworkStatsHistory").getConstructor(long.class).newInstance(3600000L);
            } catch (ReflectiveOperationException e) {
                android.util.Log.w("Megler", "platform: no NetworkStatsHistory: " + e);
                return null;
            }
        }
    }

    /** IWindowManager: the animation scales of every app (megler.Look), as Developer options shows and sets them. */
    public static final class Windows {
        public float getAnimationScale(int which) { return Look.animationScale(which); }
        public float[] getAnimationScales() { return new float[] { Look.animationScale(0), Look.animationScale(1), Look.animationScale(2) }; }
        public void setAnimationScale(int which, float scale) { Look.setAnimationScale(which, scale); }
        public void setAnimationScales(float[] scales) {
            for (int i = 0; scales != null && i < scales.length && i < 3; i++) Look.setAnimationScale(i, scales[i]);
        }
        public float getCurrentAnimatorScale() { return Look.animationScale(2); }
        /* Display size (Android's Settings' ScreenZoomSettings, DisplayDensityUtils): the screen's own density, the one every
           app is given (Settings.Secure display_density_forced, megler.PhoneSettings), and Display size's choice of it. */
        public int getInitialDisplayDensity(int display) { return Native.screenDpi(); }
        public int getBaseDisplayDensity(int display) { int f = PhoneSettings.forcedDensity(); return f > 0 ? f : Native.screenDpi(); }
        public void setForcedDisplayDensityForUser(int display, int density, int user) {
            android.provider.Settings.Secure.putString(ContextImpl.app().getContentResolver(), "display_density_forced", density == Native.screenDpi() ? null : Integer.toString(density));
        }
        public void clearForcedDisplayDensityForUser(int display, int user) {
            android.provider.Settings.Secure.putString(ContextImpl.app().getContentResolver(), "display_density_forced", null);
        }
    }

    /**
     * IBatteryStats: the battery's statistics as the service gives them, a parcel of Android 9's BatteryStatsImpl -- one made
     * now, with its counters and timers made and nothing counted (Megler counts no use of the battery by app). Without it the
     * platform's BatteryStatsHelper made an empty BatteryStatsImpl, whose timers are made only by the service's constructor
     * or by a parcel, and Android's Settings ended on its null phone timer at an app's battery use.
     */
    public static final class Battery {
        public android.os.ParcelFileDescriptor getStatisticsStream() { return handedOver("batterystats", "the battery's statistics", getStatistics()); }
        public byte[] getStatistics() {
            try {
                Class<?> impl = Class.forName("com.android.internal.os.BatteryStatsImpl");
                Class<?> idle = Class.forName("com.android.internal.os.BatteryStatsImpl$PlatformIdleStateCallback");
                Class<?> users = Class.forName("com.android.internal.os.BatteryStatsImpl$UserInfoProvider");
                Object stats = impl.getConstructor(java.io.File.class, android.os.Handler.class, idle, users)
                        .newInstance(null, new android.os.Handler(android.os.Looper.getMainLooper()), null, null);
                android.os.Parcel p = android.os.Parcel.obtain();
                ((android.os.Parcelable) stats).writeToParcel(p, 0);
                byte[] bytes = p.marshall();
                p.recycle();
                return bytes;
            } catch (Throwable t) {
                android.util.Log.w("Megler", "platform: no battery statistics: " + t);
                return null;
            }
        }
        public long computeBatteryTimeRemaining() { return -1; }
        public long computeChargeTimeRemaining() { return -1; }
    }

    /**
     * IProcessStats ("procstats"): the processes' use of memory over time as the service hands it over, a parcel of Android 9's
     * ProcessStats -- one made now, as the service's own is at the start of a period, with nothing counted yet (Megler keeps
     * no such statistics). The service always gives one: Android's Settings reads the descriptor of getStatsOverTime without
     * looking for null, and Developer options ended there (ProcStatsData.load, for its Memory item).
     */
    public static final class Processes {
        public android.os.ParcelFileDescriptor getStatsOverTime(long minTime) { return handedOver("procstats", "the processes' statistics", getCurrentStats(null)); }
        /** (The periods before this one, which the service adds to the list as files: none.) */
        public byte[] getCurrentStats(List<?> historic) {
            try {
                // (not running: the constructor that is the running service's asks Debug.MemoryInfo for what it does not have here)
                Object stats = Class.forName("com.android.internal.app.procstats.ProcessStats").getConstructor(boolean.class).newInstance(false);
                Class<?> c = stats.getClass();
                long now = android.os.SystemClock.uptimeMillis();
                // As ProcessStatsService.getStatsOverTime: the period ends now.
                c.getField("mTimePeriodEndRealtime").setLong(stats, android.os.SystemClock.elapsedRealtime());
                c.getField("mTimePeriodEndUptime").setLong(stats, now);
                android.os.Parcel p = android.os.Parcel.obtain();
                c.getMethod("writeToParcel", android.os.Parcel.class, long.class, int.class).invoke(stats, p, now, 0);
                byte[] bytes = p.marshall();
                p.recycle();
                return bytes;
            } catch (Throwable t) {
                android.util.Log.w("Megler", "platform: no statistics of the processes: " + (t instanceof InvocationTargetException ? t.getCause() : t));
                return null;
            }
        }
        /** ProcessStats.ADJ_MEM_FACTOR_NORMAL: memory is not short. */
        public int getCurrentMemoryState() { return 0; }
    }

    /**
     * IWebViewUpdateService ("webviewupdate", android.webkit.WebViewFactory.getUpdateService): the WebView of the Android
     * root, the one there is (WebView.getCurrentWebViewPackage), as the current package and the only valid one. Android's
     * Settings' Developer options show it as the WebView implementation.
     */
    public static final class WebViews {
        public PackageInfo getCurrentWebViewPackage() { return android.webkit.WebView.getCurrentWebViewPackage(); }
        public String getCurrentWebViewPackageName() { PackageInfo p = getCurrentWebViewPackage(); return p == null ? null : p.packageName; }
        public Object getValidWebViewPackages() { return providers(); }
        public Object getAllWebViewPackages() { return providers(); }
        /** Android 9's WebViewProviderInfo[] of that one package (the platform's class: Megler's framework has none). */
        private Object providers() {
            PackageInfo p = getCurrentWebViewPackage();
            try {
                Class<?> c = Class.forName("android.webkit.WebViewProviderInfo");
                Object a = java.lang.reflect.Array.newInstance(c, p == null ? 0 : 1);
                if (p != null) {
                    Object info = c.getConstructor(String.class, String.class, boolean.class, boolean.class, String[].class)
                            .newInstance(p.packageName, "Android System WebView", true, false, null);
                    java.lang.reflect.Array.set(a, 0, info);
                }
                return a;
            } catch (Throwable t) {
                return null;
            }
        }
    }

    /** Those bytes as a service hands them over to be read: a descriptor of a file that has them (null where there are none). */
    private static android.os.ParcelFileDescriptor handedOver(String name, String what, byte[] bytes) {
        if (bytes == null) return null;
        try {
            java.io.File f = java.io.File.createTempFile(name, ".parcel", ContextImpl.app().getCacheDir());
            try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) { out.write(bytes); }
            android.os.ParcelFileDescriptor pfd = android.os.ParcelFileDescriptor.open(f, android.os.ParcelFileDescriptor.MODE_READ_ONLY);
            f.delete();
            return pfd;
        } catch (java.io.IOException e) {
            android.util.Log.w("Megler", "platform: " + what + " could not be handed over: " + e);
            return null;
        }
    }

    /**
     * IUsbManager and Android 11's IAdbManager, for USB debugging's part of Developer options: "Revoke USB debugging
     * authorizations" (Settings 9's ClearAdbKeysPreferenceController calls clearUsbDebuggingKeys) forgets the computers'
     * keys Megler's adb daemon keeps (docs/ADB.md). USB debugging's switch itself is Settings.Global's adb_enabled.
     */
    public static final class Usb {
        public void clearUsbDebuggingKeys() { Native.adbClearKeys(); }
        public void clearDebuggingKeys() { Native.adbClearKeys(); }
    }

    /** INotificationManager: every app may post notifications, in its one default channel. */
    public static final class Notifications {
        public boolean areNotificationsEnabledForPackage(String pkg, int uid) { return true; }
        public boolean areNotificationsEnabled(String pkg) { return true; }
        public boolean canShowBadge(String pkg, int uid) { return true; }
        public boolean onlyHasDefaultChannel(String pkg, int uid) { return true; }
        public int getNumNotificationChannelsForPackage(String pkg, int uid, boolean includeDeleted) { return 0; }
        public int getBlockedAppCount(int user) { return 0; }
        public int getBlockedChannelCount(String pkg, int uid) { return 0; }
        public int getDeletedChannelCount(String pkg, int uid) { return 0; }
        public List<Object> getRecentNotifyingAppsForUser(int user) { return new ArrayList<>(); }
        public List<Object> getNotificationChannelGroupsForPackage(String pkg, int uid, boolean includeDeleted) { return new ArrayList<>(); }
    }
}
