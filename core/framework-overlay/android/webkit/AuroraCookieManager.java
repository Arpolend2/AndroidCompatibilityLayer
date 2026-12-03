package android.webkit;

import android.util.Log;
import megler.AuroraWebViewProfile;
import org.json.JSONException;
import org.json.JSONObject;

/** Cookie API for the same global CEF store used by Aurora's native browser. */
@SuppressWarnings("deprecation")
final class AuroraCookieManager extends CookieManager {
    @Override public void setCookie(String url, String value) { setCookie(url, value, null); }
    @Override public void setCookie(String url, String value, ValueCallback<Boolean> callback) {
        AuroraWebViewProfile.setCookie(url, value, callback);
    }
    @Override public String getCookie(String url) {
        if (url == null) throw new IllegalArgumentException("Cookie URL is required");
        try {
            JSONObject result = AuroraWebViewProfile.requestCookie(
                    AuroraWebViewProfile.command("getCookie").put("url", url));
            if (result == null) return null;
            return result.isNull("value") ? null : result.getString("value");
        } catch (JSONException failure) {
            Log.w("AuroraWebView", "Invalid native cookie response", failure);
            return null;
        }
    }
    @Override public String getCookie(String url, boolean privateBrowsing) {
        requireSharedProfile(privateBrowsing);
        return getCookie(url);
    }
    @Override public boolean hasCookies() {
        try {
            JSONObject result = AuroraWebViewProfile.requestCookie(AuroraWebViewProfile.command("hasCookies"));
            return result != null && result.getBoolean("value");
        } catch (JSONException failure) {
            Log.w("AuroraWebView", "Invalid native cookie response", failure);
            return false;
        }
    }
    @Override public boolean hasCookies(boolean privateBrowsing) {
        requireSharedProfile(privateBrowsing);
        return hasCookies();
    }
    @Override public void removeAllCookie() { removeAllCookies(null); }
    @Override public void removeAllCookies(ValueCallback<Boolean> callback) {
        AuroraWebViewProfile.change(AuroraWebViewProfile.command("removeAllCookies"), callback);
    }
    @Override public void removeSessionCookie() { removeSessionCookies(null); }
    @Override public void removeSessionCookies(ValueCallback<Boolean> callback) {
        AuroraWebViewProfile.change(AuroraWebViewProfile.command("removeSessionCookies"), callback);
    }
    @Override public void removeExpiredCookie() {
        Log.i("AuroraWebView", "Native cookie expiry is managed by CEF");
    }
    @Override public void flush() {
        AuroraWebViewProfile.requestCookie(AuroraWebViewProfile.command("flushCookies"));
    }
    @Override public boolean acceptCookie() { return true; }
    @Override public void setAcceptCookie(boolean accept) {
        if (!accept) Log.w("AuroraWebView", "Native WebView: shared cookie policy remains enabled");
    }
    @Override public void setAcceptThirdPartyCookies(WebView view, boolean accept) {
        if (view == null) throw new IllegalArgumentException("WebView is required");
        view.getSettings().setAcceptThirdPartyCookies(accept);
    }
    @Override public boolean acceptThirdPartyCookies(WebView view) {
        if (view == null) throw new IllegalArgumentException("WebView is required");
        return view.getSettings().getAcceptThirdPartyCookies();
    }
    @Override protected boolean allowFileSchemeCookiesImpl() { return false; }
    @Override protected void setAcceptFileSchemeCookiesImpl(boolean accept) {
        if (accept) Log.w("AuroraWebView", "Native WebView: file cookies are not allowed");
    }
    private static void requireSharedProfile(boolean privateBrowsing) {
        if (privateBrowsing) throw new UnsupportedOperationException("Aurora WebView uses the shared system profile");
    }
}
