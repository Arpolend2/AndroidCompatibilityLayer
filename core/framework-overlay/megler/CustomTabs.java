// Megler: new in the overlay. The browsers' Custom Tabs connection, as an app's androidx.browser finds and binds it.
//
// Why. An app that signs in through a browser's Custom Tab first asks which browser has one: androidx.browser's
// CustomTabsClient.getPackageName resolves the default handler of http:// links and asks whether that package has a service
// for android.support.customtabs.action.CustomTabsService; an app may ask every browser so (queryIntentServices of that
// action). Windows' browser, Android's "com.android.browser" here (megler.Resolver), had no such service, and the browsers the
// phone has are other apps whose services do not run in this one (megler.HostedApps: Firefox's APK alone is far past what it
// hosts). So nothing answered: GitHub's sign-in said "install a browser such as Chrome or Firefox" with Fennec and Via there,
// and never opened its page (issue #70).
//
// Now each browser -- Windows', and every app the phone has that declares the service -- answers for that action with a
// connection of Megler's, which is the service's binder as androidx.browser speaks to it (ICustomTabsService's transactions):
// warmup, a new session, mayLaunchUrl and the like said done, what needs the browser's own process (post messages, a
// relationship's check, engagement signals) refused as a browser without them refuses. The tab itself is the browser's
// ACTION_VIEW, which the app then starts with the browser's package: Windows' browser opens the address (megler.AppRunner),
// another app's is started by the shell with the intent (megler.PhoneApps), Custom Tab extras and all, and the page's redirect
// back to the app comes as that browser's own startActivity of the app's link. The services of a browser's own are never run
// here (megler.HostedApps would have hosted a small one's in the asking app).
package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.os.Binder;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import java.util.ArrayList;
import java.util.List;

public final class CustomTabs {
    private CustomTabs() {}

    /** CustomTabsService.ACTION_CUSTOM_TABS_CONNECTION. */
    public static final String ACTION = "android.support.customtabs.action.CustomTabsService";
    /** The service's name in Windows' browser (Resolver.WINDOWS_PACKAGE), which has none of its own. */
    static final String WINDOWS_SERVICE = "com.android.browser.CustomTabsService";
    private static final String DESCRIPTOR = "android.support.customtabs.ICustomTabsService";

    private static final ArrayList<ServiceConnection> sConnections = new ArrayList<>();
    private static int sSaid;

    /* The intent's package, by its component or its package; null for none. */
    private static String packageOf(Intent i) {
        return i.getComponent() != null ? i.getComponent().getPackageName() : i.getPackage();
    }

    /** Whether the intent is for a browser's Custom Tabs connection: the action, or a browser's service of it by name. */
    static boolean applies(Intent i) {
        if (i.getComponent() != null) return !services(i).isEmpty();
        return ACTION.equals(i.getAction());
    }

    /* The browsers' services the intent reaches: Windows' first, then each app's of the phone that declares the action. */
    private static List<ServiceInfo> services(Intent i) {
        ArrayList<ServiceInfo> l = new ArrayList<>();
        String pkg = packageOf(i);
        String cls = i.getComponent() != null ? i.getComponent().getClassName() : null;
        if (pkg == null || Resolver.WINDOWS_PACKAGE.equals(pkg)) {
            if (cls == null || WINDOWS_SERVICE.equals(cls)) l.add(windowsService());
            if (pkg != null) return l;
        }
        if (pkg != null && (pkg.equals(Native.packageName()) || GooglePackages.is(pkg))) return l;
        Intent asked = new Intent(ACTION);
        for (PhoneApps.App a : PhoneApps.all()) {
            if (pkg != null ? !pkg.equals(a.packageName) : GooglePackages.is(a.packageName)) continue;
            for (PhoneApps.Service s : PhoneApps.services(a)) {
                if (!s.enabled || !s.takes(asked)) continue;
                if (cls != null && !cls.equals(s.name) && !cls.equals(a.packageName + s.name)) continue;
                l.add(PhoneApps.serviceInfo(a, s));
                break;
            }
        }
        return l;
    }

    private static ServiceInfo windowsService() {
        ServiceInfo s = new ServiceInfo();
        s.packageName = Resolver.WINDOWS_PACKAGE;
        s.name = WINDOWS_SERVICE;
        s.processName = Resolver.WINDOWS_PACKAGE;
        s.exported = true;
        s.enabled = true;
        s.nonLocalizedLabel = "Browser";
        try { s.applicationInfo = android.content.pm.PackageManager.meglerWindowsBrowser(); } catch (Throwable t) { }
        return s;
    }

    /** PackageManager.queryIntentServices for the action: the browsers' services; null where the intent is not for one. */
    public static List<ResolveInfo> queryServices(Intent i) {
        if (!applies(i)) return null;
        ArrayList<ResolveInfo> l = new ArrayList<>();
        for (ServiceInfo s : services(i)) {
            ResolveInfo r = new ResolveInfo();
            r.serviceInfo = s;
            r.isDefault = true;
            l.add(r);
        }
        return l;
    }

    /** Context.bindService of a browser's Custom Tabs connection (megler.Services.bind): Megler's, told on the main thread. */
    static boolean bind(Context from, Intent i, final ServiceConnection conn) {
        if (!applies(i)) return false;
        List<ServiceInfo> l = services(i);
        if (l.isEmpty()) return false;
        final ComponentName cn = new ComponentName(l.get(0).packageName, l.get(0).name);
        synchronized (sConnections) { sConnections.add(conn); }
        if (sSaid < 5) {
            sSaid++;
            android.util.Log.i("Megler", "custom tabs: " + Native.packageName() + " bound " + cn.flattenToShortString() + ": Megler's connection, the tab opens in that browser");
        }
        new Handler(Looper.getMainLooper()).post(() -> {
            synchronized (sConnections) { if (!sConnections.contains(conn)) return; }
            conn.onServiceConnected(cn, new Connection());
        });
        return true;
    }

    /** Context.unbindService of one of those connections: false where it is none of them. */
    static boolean unbind(ServiceConnection conn) {
        synchronized (sConnections) { return sConnections.remove(conn); }
    }

    /**
     * The connection's binder: ICustomTabsService's transactions (androidx.browser's numbering), answered as a browser that has
     * no more than what Megler can do answers them.
     */
    static final class Connection extends Binder {
        /* androidx.browser's CustomTabsService results */
        private static final int RESULT_FAILURE_MESSAGING_ERROR = -3;

        Connection() { attachInterface(null, DESCRIPTOR); }

        @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws android.os.RemoteException {
            if (code == INTERFACE_TRANSACTION) {
                if (reply != null) reply.writeString(DESCRIPTOR);
                return true;
            }
            if (code < FIRST_CALL_TRANSACTION || code > LAST_CALL_TRANSACTION) return super.onTransact(code, data, reply, flags);
            // (one-way calls -- prefetch and the like -- have no reply)
            if (reply == null || (flags & FLAG_ONEWAY) != 0) return true;
            reply.writeNoException();
            switch (code) {
                case 1:   // warmup(long)
                case 2:   // newSession(callback)
                case 3:   // mayLaunchUrl(callback, url, extras, others)
                case 9:   // newSessionWithExtras(callback, extras)
                    reply.writeInt(1);
                    break;
                case 4:   // extraCommand(name, args): no Bundle
                    reply.writeInt(0);
                    break;
                case 7:   // postMessage(callback, message, extras)
                    reply.writeInt(RESULT_FAILURE_MESSAGING_ERROR);
                    break;
                default:  // updateVisuals, requestPostMessageChannel, validateRelationship, receiveFile, engagement signals
                    reply.writeInt(0);
                    break;
            }
            return true;
        }
    }
}
