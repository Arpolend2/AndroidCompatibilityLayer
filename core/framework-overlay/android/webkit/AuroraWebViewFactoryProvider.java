package android.webkit;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.util.Log;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.concurrent.Executor;

/** Production entry point. The Android Chromium loader remains separate and is not initialized. */
final class AuroraWebViewFactoryProvider implements WebViewFactoryProvider {
    private static final CookieManager cookies = new AuroraCookieManager();
    private static final GeolocationPermissions geolocation = new GeolocationPermissions();
    private static final WebStorage storage = new WebStorage();
    private static final WebViewDatabase database = new WebViewDatabase() {
        @Override public boolean hasUsernamePassword() { return false; }
        @Override public void clearUsernamePassword() {}
        @Override public boolean hasHttpAuthUsernamePassword() { return AuroraWebViewProvider.hasHttpAuth(); }
        @Override public void clearHttpAuthUsernamePassword() { AuroraWebViewProvider.clearHttpAuth(); }
        @Override public void setHttpAuthUsernamePassword(String host, String realm, String username, String password) {
            AuroraWebViewProvider.setHttpAuth(host, realm, username, password);
        }
        @Override public String[] getHttpAuthUsernamePassword(String host, String realm) {
            return AuroraWebViewProvider.getHttpAuth(host, realm);
        }
        @Override public boolean hasFormData() { return false; }
        @Override public void clearFormData() {}
    };
    private static final WebIconDatabase icons = new WebIconDatabase() {
        @Override public void open(String path) { unsupported("legacy icon database"); }
        @Override public void close() {}
        @Override public void removeAllIcons() { unsupported("legacy icon database"); }
        @Override public void requestIconForPageUrl(String url, IconListener listener) {}
        @Override public void bulkRequestIconForPageUrl(ContentResolver resolver, String where, IconListener listener) {}
        @Override public void retainIconForPageUrl(String url) {}
        @Override public void releaseIconForPageUrl(String url) {}
    };
    private static final ServiceWorkerWebSettings serviceWorkerSettings = new ServiceWorkerWebSettings() {
        @Override public void setCacheMode(int mode) { unsupported("service worker cache settings"); }
        @Override public int getCacheMode() { return WebSettings.LOAD_DEFAULT; }
        @Override public void setAllowContentAccess(boolean allow) { unsupported("service worker settings"); }
        @Override public boolean getAllowContentAccess() { return false; }
        @Override public void setAllowFileAccess(boolean allow) { unsupported("service worker settings"); }
        @Override public boolean getAllowFileAccess() { return false; }
        @Override public void setBlockNetworkLoads(boolean block) { unsupported("service worker settings"); }
        @Override public boolean getBlockNetworkLoads() { return false; }
    };
    private static final ServiceWorkerController serviceWorkers = new ServiceWorkerController() {
        @Override public ServiceWorkerWebSettings getServiceWorkerWebSettings() { return serviceWorkerSettings; }
        @Override public void setServiceWorkerClient(ServiceWorkerClient client) { unsupported("service worker interception"); }
    };
    private static final TracingController tracing = new TracingController() {
        @Override public void start(TracingConfig config) { unsupported("Android tracing"); }
        @Override public boolean stop(OutputStream output, Executor executor) { unsupported("Android tracing"); return false; }
        @Override public boolean isTracing() { return false; }
    };

    private final Statics statics = new Statics() {
        @Override public String findAddress(String text) { return FindAddress.findAddress(text); }
        @Override public String getDefaultUserAgent(Context context) { return AuroraWebSettings.defaultUserAgent(); }
        @Override public void freeMemoryForTests() {}
        @Override public void setWebContentsDebuggingEnabled(boolean enabled) {
            if (enabled) unsupported("remote debugging");
        }
        @Override public void clearClientCertPreferences(Runnable callback) {
            if (callback != null) callback.run();
        }
        @Override public void enableSlowWholeDocumentDraw() {
            unsupported("whole-document software drawing");
        }
        @Override public Uri[] parseFileChooserResult(int result, Intent intent) {
            if (result != Activity.RESULT_OK || intent == null) return null;
            ArrayList<Uri> uris = new ArrayList<>();
            ClipData clip = intent.getClipData();
            if (clip != null) {
                for (int i = 0; i < clip.getItemCount(); ++i)
                    if (clip.getItemAt(i).getUri() != null) uris.add(clip.getItemAt(i).getUri());
            } else if (intent.getData() != null) uris.add(intent.getData());
            return uris.isEmpty() ? null : uris.toArray(new Uri[uris.size()]);
        }
        @Override public void initSafeBrowsing(Context context, ValueCallback<Boolean> callback) {
            unsupported("Android Safe Browsing");
            if (callback != null) callback.onReceiveValue(false);
        }
        @Override public void setSafeBrowsingWhitelist(List<String> hosts, ValueCallback<Boolean> callback) {
            unsupported("Safe Browsing allowlist");
            if (callback != null) callback.onReceiveValue(false);
        }
        @Override public Uri getSafeBrowsingPrivacyPolicyUrl() {
            return Uri.parse("https://policies.google.com/privacy");
        }
    };

    @Override public Statics getStatics() { return statics; }
    @Override public WebViewProvider createWebView(WebView view, WebView.PrivateAccess access) {
        return new AuroraWebViewProvider(view, access);
    }
    @Override public CookieManager getCookieManager() { return cookies; }
    @Override public TokenBindingService getTokenBindingService() { return null; }
    @Override public ClassLoader getWebViewClassLoader() { return getClass().getClassLoader(); }
    @Override public GeolocationPermissions getGeolocationPermissions() { return geolocation; }
    @Override public WebStorage getWebStorage() { return storage; }
    @Override public WebViewDatabase getWebViewDatabase(Context context) { return database; }
    @Override public WebIconDatabase getWebIconDatabase() { return icons; }
    @Override public ServiceWorkerController getServiceWorkerController() { return serviceWorkers; }
    @Override public TracingController getTracingController() { return tracing; }

    private static void unsupported(String feature) {
        Log.w("AuroraWebView", "Native WebView: unsupported API ignored: " + feature);
    }
}
