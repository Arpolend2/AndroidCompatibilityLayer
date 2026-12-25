package megler;

import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewProvider;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;

/**
 * A WebView whose provider -- all of Chromium: its library, 72 MB of a 32-bit process's 2 GB of addresses, its threads, its
 * heaps -- is made only once something is asked of the WebView but its user agent. Gameloft's games make one at their start
 * for that alone (GLUtils.Device: new WebView(context).getSettings().getUserAgentString(), the WebView dropped at once), and
 * on Asphalt 9 the whole of Chromium stayed loaded for it while the game ran out of addresses in its races (0.1.0.840, 841).
 *
 * The WebView's provider is a stand-in (a Proxy of WebViewProvider) until then. While the WebView's constructor runs (the
 * View's included, which sets the over-scroll mode and the scroll bars' style through the provider's view delegate), what it
 * hands the provider and the view delegate that returns nothing is kept, and handed to the real provider, in its order, once
 * that is made. After the constructor every call but getSettings() makes the real provider and goes to it; the settings
 * (LazyWebSettings) answer getUserAgentString with the WebView's default user agent until then and make the provider at any
 * other call. WebView.getWebViewProvider() makes it too, and gives the real one (androidx.webkit casts it to Chromium's).
 *
 * Only in a 32-bit process, and only while the WebView is loaded nowhere in it (once it is, a WebView costs no more addresses
 * made at once); the flag webview-eager makes every WebView's provider at once, as before.
 */
public final class LazyWebView {
    private LazyWebView() {}

    /** What makes the real provider: WebViewFactory's, called on the WebView's thread. */
    public interface Maker {
        WebViewProvider make();
    }

    private static int sWanted = -1;

    /** Whether a WebView made now waits for its provider, the WebView loaded nowhere yet (`loaded`, WebViewFactory's word). */
    public static synchronized boolean wanted(boolean loaded) {
        if (sWanted < 0) sWanted = !Abis.IS_64 && !Native.flag("webview-eager") ? 1 : 0;
        return sWanted == 1 && !loaded;
    }

    /** A stand-in provider for `view`, which makes the real one with `maker` when it is wanted. */
    public static WebViewProvider provider(WebView view, Maker maker) {
        Lazy l = new Lazy(view, maker);
        l.proxy = (WebViewProvider) Proxy.newProxyInstance(WebViewProvider.class.getClassLoader(), new Class<?>[] { WebViewProvider.class }, l);
        return l.proxy;
    }

    /** The WebView's constructor is over: from now on whatever is asked of `p` but the user agent makes the real provider. */
    public static void constructed(WebViewProvider p) {
        Lazy l = of(p);
        if (l != null) l.constructed();
    }

    /** The real provider behind `p` (itself where it is no stand-in), made now if it is not yet. */
    public static WebViewProvider real(WebViewProvider p) {
        Lazy l = of(p);
        return l == null ? p : l.real();
    }

    /** Whether `p` is a stand-in whose real provider is not made yet (the tests). */
    public static boolean waiting(WebViewProvider p) {
        Lazy l = of(p);
        return l != null && !l.made();
    }

    private static Lazy of(Object p) {
        if (p == null || !Proxy.isProxyClass(p.getClass())) return null;
        InvocationHandler h = Proxy.getInvocationHandler(p);
        return h instanceof Lazy ? (Lazy) h : null;
    }

    private static Object call(Object target, Method m, Object[] args) throws Throwable {
        try {
            return m.invoke(target, args);
        } catch (InvocationTargetException e) {
            throw e.getCause() != null ? e.getCause() : e;
        }
    }

    /** What a proxy answers of Object's own methods: its identity, as a provider's. */
    private static Object own(Object proxy, Method m, Object[] args) {
        switch (m.getName()) {
            case "equals": return proxy == args[0];
            case "hashCode": return System.identityHashCode(proxy);
            default: return "megler.LazyWebView@" + Integer.toHexString(System.identityHashCode(proxy));
        }
    }

    private static final class Lazy implements InvocationHandler, LazyWebSettings.Real {
        final WebView view;
        final Maker maker;
        final long since = android.os.SystemClock.uptimeMillis();
        WebViewProvider proxy;
        private WebViewProvider made;
        private boolean constructing = true;
        /** What the constructor handed on before the provider was made: {Boolean (the view delegate's), Method, args}. */
        private final ArrayList<Object[]> kept = new ArrayList<>();
        private Object viewDelegate;
        private LazyWebSettings settings;

        Lazy(WebView view, Maker maker) {
            this.view = view;
            this.maker = maker;
        }

        synchronized void constructed() { constructing = false; }

        @Override public synchronized boolean made() { return made != null; }

        @Override public WebSettings settings() { return real().getSettings(); }

        private boolean making;

        synchronized WebViewProvider real() {
            if (made == null) {
                Throwable why = new Throwable();
                /* (Asked again while it is being made, as AOSP's WebView, whose provider is null then, would have failed too.) */
                if (making) throw new IllegalStateException("the WebView's provider is asked for while it is being made");
                making = true;
                try {
                    made = maker.make();
                } finally {
                    making = false;
                }
                android.util.Log.i("Megler", "a WebView made " + (android.os.SystemClock.uptimeMillis() - since) + " ms ago has its provider now, "
                        + "for " + asker(why) + " (until then it had none: Chromium is loaded for a WebView that is used beyond its user agent)");
                for (Object[] k : kept) {
                    try {
                        call((Boolean) k[0] ? made.getViewDelegate() : made, (Method) k[1], (Object[]) k[2]);
                    } catch (Throwable t) {
                        android.util.Log.w("Megler", "a WebView's " + ((Method) k[1]).getName() + " handed on to its provider failed: " + t);
                    }
                }
                kept.clear();
            }
            return made;
        }

        @Override public Object invoke(Object proxy, Method m, Object[] args) throws Throwable {
            if (m.getDeclaringClass() == Object.class) return own(proxy, m, args);
            synchronized (this) {
                if (made == null) {
                    String n = m.getName();
                    if (n.equals("getSettings") && (args == null || args.length == 0)) {
                        if (settings == null) settings = new LazyWebSettings(this, view.getContext());
                        return settings;
                    }
                    if (n.equals("getViewDelegate") && (args == null || args.length == 0)) return viewDelegate();
                    if (constructing && m.getReturnType() == void.class) {
                        kept.add(new Object[] { Boolean.FALSE, m, args });
                        return null;
                    }
                }
            }
            return call(real(), m, args);
        }

        /** The view delegate's stand-in: what returns nothing kept while the constructor runs, the rest the real one's. */
        private Object viewDelegate() {
            if (viewDelegate == null) {
                viewDelegate = Proxy.newProxyInstance(WebViewProvider.ViewDelegate.class.getClassLoader(),
                        new Class<?>[] { WebViewProvider.ViewDelegate.class }, (p, m, args) -> {
                            if (m.getDeclaringClass() == Object.class) return own(p, m, args);
                            synchronized (Lazy.this) {
                                if (made == null && constructing && m.getReturnType() == void.class) {
                                    kept.add(new Object[] { Boolean.TRUE, m, args });
                                    return null;
                                }
                            }
                            return call(real().getViewDelegate(), m, args);
                        });
            }
            return viewDelegate;
        }
    }

    /** Who asked, for the log: the first frames of the stack that are not the framework's. */
    private static String asker(Throwable t) {
        StringBuilder b = new StringBuilder();
        int n = 0;
        for (StackTraceElement e : t.getStackTrace()) {
            String c = e.getClassName();
            if (c.startsWith("android.") || c.startsWith("java.") || c.startsWith("megler.") || c.startsWith("dalvik.") || c.startsWith("com.android.")
                    || c.startsWith("$Proxy") || c.startsWith("libcore.")) continue;
            if (n++ > 0) b.append(" < ");
            b.append(c).append('.').append(e.getMethodName());
            if (n == 3) break;
        }
        return n > 0 ? b.toString() : "the framework";
    }
}
