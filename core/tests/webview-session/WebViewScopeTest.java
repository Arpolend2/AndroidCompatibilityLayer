package android.webkit;

import android.app.ActivityThread;
import java.io.File;

public final class WebViewScopeTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void rejectsInitialized(Runnable action) {
        try {
            action.run();
            throw new AssertionError("initializing process changed the active WebView configuration");
        } catch (IllegalStateException expected) {}
    }

    public static void main(String[] args) {
        ActivityThread.process = "fixture";
        WebViewFactory.setDataDirectorySuffix("main");
        ActivityThread.process = "fixture:worker";
        check(WebViewFactory.getDataDirectorySuffix() == null, "startup suffix leaked to worker");
        WebViewFactory.setDataDirectorySuffix("worker");
        WebViewFactory.disableWebView();
        ActivityThread.process = "fixture";
        WebViewFactoryProvider provider = WebViewFactory.getProvider();
        check(provider instanceof AuroraWebViewFactoryProvider, "provider selection changed");
        check("main".equals(WebViewFactory.getDataDirectorySuffix()), "wrong suffix selected during startup");
        rejectsInitialized(WebViewFactory::disableWebView);
        rejectsInitialized(() -> WebViewFactory.setDataDirectorySuffix("late"));
        ActivityThread.process = "fixture:worker";
        WebViewFactory.disableWebView();
        WebViewFactory.setDataDirectorySuffix("late-worker");
        try {
            WebViewFactory.setDataDirectorySuffix("outside" + File.separator + "dir");
            throw new AssertionError("accepted a path as a directory suffix");
        } catch (IllegalArgumentException expected) {}
        check(provider == WebViewFactory.getProvider(), "worker replaced the active provider");
        check("main".equals(WebViewFactory.getDataDirectorySuffix()), "late worker changed the active suffix");
        ActivityThread.process = null;
        rejectsInitialized(WebViewFactory::disableWebView);
    }
}
