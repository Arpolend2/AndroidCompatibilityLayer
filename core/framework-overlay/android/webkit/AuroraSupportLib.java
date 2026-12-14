package android.webkit;

import android.net.Uri;
import android.util.Log;
import java.lang.reflect.Array;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.util.concurrent.Callable;

/**
 * Megler: the native Aurora WebView's end of androidx.webkit (WebViewCompat, WebViewFeature). androidx finds it through
 * org.chromium.support_lib_glue.SupportLibReflectionUtil in WebView.getWebViewClassLoader() and talks to it only through
 * InvocationHandlers standing for its boundary interfaces (org.chromium.support_lib_boundary.*, which the app carries).
 * Only features the Aurora provider really implements are listed; androidx never calls into unlisted ones, and anything
 * else asked answers its return type's zero.
 */
public final class AuroraSupportLib {
    private static final String TAG = "WebView";
    private static final String BOUNDARY = "org.chromium.support_lib_boundary.";
    private static final String[] FEATURES = { "WEB_MESSAGE_LISTENER", "MULTI_PROCESS" };
    private static final Object NONE = new Object();

    private AuroraSupportLib() {}

    private abstract static class Boundary implements InvocationHandler {
        @Override public final Object invoke(Object proxy, Method m, Object[] a) throws Throwable {
            String n = m.getName();
            if (a == null) a = new Object[0];
            if (n.equals("hashCode") && a.length == 0) return System.identityHashCode(this);
            if (n.equals("equals") && a.length == 1) return a[0] == proxy;
            if (n.equals("toString") && a.length == 0) return getClass().getName();
            Object r = call(n, a);
            return r != NONE ? r : zero(m.getReturnType());
        }
        abstract Object call(String n, Object[] a) throws Throwable;
    }
    private static final InvocationHandler EMPTY = new Boundary() { Object call(String n, Object[] a) { return NONE; } };

    private static Object zero(Class<?> t) {
        if (t == InvocationHandler.class) return EMPTY;
        if (!t.isPrimitive()) return t.isArray() ? Array.newInstance(t.getComponentType(), 0) : null;
        if (t == boolean.class) return Boolean.FALSE;
        if (t == int.class) return 0;
        if (t == long.class) return 0L;
        if (t == float.class) return 0f;
        if (t == double.class) return 0d;
        if (t == short.class) return (short) 0;
        if (t == byte.class) return (byte) 0;
        if (t == char.class) return (char) 0;
        return null;
    }

    /** WebViewProviderFactoryBoundaryInterface; no features unless the Aurora provider is the active one. */
    public static InvocationHandler factory() {
        final boolean aurora = WebViewFactory.getProvider() instanceof AuroraWebViewFactoryProvider;
        Log.i(TAG, "Native WebView: androidx.webkit glue " + (aurora ? "ready: WEB_MESSAGE_LISTENER" : "unavailable for this provider"));
        return new Boundary() {
            Object call(String n, Object[] a) {
                switch (n) {
                case "getSupportedFeatures": return aurora ? FEATURES.clone() : new String[0];
                case "createWebView": return provider((WebView) a[0]);
                case "getStatics": return STATICS;
                }
                return NONE;
            }
        };
    }

    private static final InvocationHandler STATICS = new Boundary() {
        Object call(String n, Object[] a) {
            switch (n) {
            case "isMultiProcessEnabled": return false;
            case "getVariationsHeader": return "";
            }
            return NONE;
        }
    };

    private static InvocationHandler provider(final WebView w) {
        return new Boundary() {
            Object call(String n, Object[] a) {
                WebViewProvider p = w.getWebViewProvider();
                switch (n) {
                case "addWebMessageListener":
                    if (!(p instanceof AuroraWebViewProvider)) throw new UnsupportedOperationException("WebMessageListener needs the Aurora WebView");
                    ((AuroraWebViewProvider) p).addWebMessageListener((String) a[0], (String[]) a[1], (InvocationHandler) a[2]);
                    return null;
                case "removeWebMessageListener":
                    if (p instanceof AuroraWebViewProvider) ((AuroraWebViewProvider) p).removeWebMessageListener((String) a[0]);
                    return null;
                case "getWebViewClient": return w.getWebViewClient();
                case "getWebChromeClient": return w.getWebChromeClient();
                }
                return NONE;
            }
        };
    }

    /** Sends a reply to the page's object, through the provider that received the message. */
    interface Replier { void reply(String data); }

    /** A page's postMessage, to the app's WebMessageListener (on the WebView's thread). */
    static void deliver(WebView w, InvocationHandler listener, final String data, Uri origin, boolean mainFrame, final Replier replier) {
        InvocationHandler message = new Boundary() {
            Object call(String n, Object[] a) {
                switch (n) {
                case "getData": return data;
                case "getMessagePayload": return payload(data);
                case "getPorts": return new InvocationHandler[0];
                case "getSupportedFeatures": return new String[0];
                }
                return NONE;
            }
        };
        InvocationHandler reply = new Boundary() {
            private Object mPeer;
            Object call(String n, Object[] a) throws Exception {
                switch (n) {
                case "getOrCreatePeer": synchronized (this) { if (mPeer == null) mPeer = ((Callable<?>) a[0]).call(); return mPeer; }
                case "postMessage": replier.reply((String) a[0]); return null;
                case "postMessageWithPayload": {
                    Object s = callBack((InvocationHandler) a[0], "WebMessagePayloadBoundaryInterface", "getAsString", new Class<?>[0]);
                    replier.reply(s instanceof String ? (String) s : null);
                    return null;
                }
                }
                return NONE;
            }
        };
        callBack(listener, "WebMessageListenerBoundaryInterface", "onPostMessage",
                 new Class<?>[] { WebView.class, InvocationHandler.class, Uri.class, boolean.class, InvocationHandler.class },
                 w, message, origin, mainFrame, reply);
    }
    private static InvocationHandler payload(final String s) {
        return new Boundary() {
            Object call(String n, Object[] a) {
                switch (n) {
                case "getType": return 0;
                case "getAsString": return s;
                case "getSupportedFeatures": return new String[0];
                }
                return NONE;
            }
        };
    }

    private static Object callBack(InvocationHandler h, String iface, String method, Class<?>[] types, Object... args) {
        if (h == null) return null;
        try {
            Class<?> c = Class.forName(BOUNDARY + iface, false, h.getClass().getClassLoader());
            return h.invoke(null, c.getMethod(method, types), args);
        } catch (Throwable t) {
            Log.e(TAG, "Native WebView: androidx.webkit " + iface + "." + method + " failed", t);
            return null;
        }
    }

    /** Chromium's origin rule syntax: "*", or scheme://host[:port] where host may start with "*." (any subdomain). */
    static boolean validRule(String r) {
        if (r == null || r.isEmpty()) return false;
        if (r.equals("*")) return true;
        Uri u = Uri.parse(r);
        if (u.getScheme() == null) return false;
        String path = u.getPath();
        if (path != null && !path.isEmpty() && !path.equals("/")) return false;
        if (u.getQuery() != null || u.getFragment() != null || u.getUserInfo() != null) return false;
        String scheme = u.getScheme().toLowerCase();
        if (scheme.equals("http") || scheme.equals("https")) return u.getHost() != null && !u.getHost().isEmpty();
        return u.getHost() == null;
    }

    static boolean originAllowed(String[] rules, Uri origin) {
        if (rules == null || origin == null) return false;
        String scheme = origin.getScheme(), host = origin.getHost();
        int port = defaultPort(scheme, origin.getPort());
        for (String r : rules) {
            if (r == null) continue;
            if (r.equals("*")) return true;
            Uri u = Uri.parse(r);
            if (u.getScheme() == null || scheme == null || !u.getScheme().equalsIgnoreCase(scheme)) continue;
            String rh = u.getHost();
            if (rh == null || host == null) { if (rh == null && host == null) return true; continue; }
            if (defaultPort(u.getScheme(), u.getPort()) != port) continue;
            rh = rh.toLowerCase(); String h = host.toLowerCase();
            if (rh.equals(h) || (rh.startsWith("*.") && h.endsWith(rh.substring(1)))) return true;
        }
        return false;
    }
    private static int defaultPort(String scheme, int port) {
        if (port >= 0) return port;
        return "https".equalsIgnoreCase(scheme) ? 443 : "http".equalsIgnoreCase(scheme) ? 80 : -1;
    }
}
