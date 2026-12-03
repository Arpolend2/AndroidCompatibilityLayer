package android.webkit;

import android.util.Log;
import java.util.HashSet;
import java.util.HashMap;
import java.util.Map;
import megler.AuroraWebViewSession;
import megler.Native;

/** Android-facing settings snapshot; Aurora profile flags are read-only and shared by the system engine. */
@SuppressWarnings("deprecation")
final class AuroraWebSettings extends WebSettings {
    private final AuroraWebViewSession session;
    private final HashSet<String> reported = new HashSet<>();
    private final Map<String, Object> values = new HashMap<>();
    private int profileFlags = -1;

    AuroraWebSettings(AuroraWebViewSession session) { this.session = session; }

    static String defaultUserAgent() {
        String version = Native.webViewEngineVersion();
        if (version == null || version.isEmpty()) throw new IllegalStateException("Missing Aurora WebView engine version");
        return WebViewFactory.meglerAndroidUserAgent(version);
    }

    private void ignored(String setting) {
        if (session.id() != 0 && reported.add(setting))
            Log.w("WebView", "Native WebView: per-view setting ignored: " + setting);
    }

    private void set(String setting, Object value) {
        synchronized (values) { values.put(setting, value); }
        ignored(setting);
    }

    private Object get(String setting, Object fallback) {
        synchronized (values) {
            Object value = values.get(setting);
            return value == null ? fallback : value;
        }
    }

    private boolean profile(int bit, boolean fallback) {
        int id = session.id();
        if (id != 0) {
            int current = Native.webViewProfile(id);
            if (current >= 0) profileFlags = current;
            else Log.w("WebView", "Native WebView: system profile unavailable; using last known settings");
        }
        return profileFlags < 0 ? fallback : (profileFlags & bit) != 0;
    }

    @Override public String getUserAgentString() { return session.userAgent(); }
    @Override public void setUserAgentString(String ua) {
        if (ua != null) {
            for (int i = 0; i < ua.length(); ++i)
                if (ua.charAt(i) < 32 || ua.charAt(i) == 127)
                    throw new IllegalArgumentException("Invalid control character in User-Agent");
        }
        if (!session.setUserAgent(ua)) ignored("UserAgentString");
    }
    @Override public int getUserAgent() { return getUserAgentString().equals(defaultUserAgent()) ? 0 : -1; }
    @Override public void setUserAgent(int mode) {
        if (mode == 0) setUserAgentString(null); else ignored("UserAgentMode");
    }
    @Override public boolean getJavaScriptEnabled() { return profile(1, false); }
    @Override public boolean getLoadsImagesAutomatically() { return profile(2, true); }
    @Override public boolean getAcceptThirdPartyCookies() { return profile(4, false); }
    @Override public void setJavaScriptEnabled(boolean v) { ignored("JavaScriptEnabled"); }
    @Override public void setLoadsImagesAutomatically(boolean v) { ignored("LoadsImagesAutomatically"); }
    @Override public void setAcceptThirdPartyCookies(boolean v) { ignored("AcceptThirdPartyCookies"); }

    @Override public void setAllowContentAccess(boolean v) { set("AllowContentAccess", v); }
    @Override public boolean getAllowContentAccess() { return (Boolean) get("AllowContentAccess", true); }
    @Override public void setAllowFileAccess(boolean v) { set("AllowFileAccess", v); }
    @Override public boolean getAllowFileAccess() { return (Boolean) get("AllowFileAccess", true); }
    @Override public void setAllowFileAccessFromFileURLs(boolean v) { set("AllowFileAccessFromFileURLs", v); }
    @Override public boolean getAllowFileAccessFromFileURLs() { return (Boolean) get("AllowFileAccessFromFileURLs", false); }
    @Override public void setAllowUniversalAccessFromFileURLs(boolean v) { set("AllowUniversalAccessFromFileURLs", v); }
    @Override public boolean getAllowUniversalAccessFromFileURLs() { return (Boolean) get("AllowUniversalAccessFromFileURLs", false); }
    @Override public void setBlockNetworkLoads(boolean v) { set("BlockNetworkLoads", v); }
    @Override public boolean getBlockNetworkLoads() { return (Boolean) get("BlockNetworkLoads", false); }
    @Override public void setBlockNetworkImage(boolean v) { set("BlockNetworkImage", v); }
    @Override public boolean getBlockNetworkImage() { return (Boolean) get("BlockNetworkImage", false); }
    @Override public void setMixedContentMode(int v) { set("MixedContentMode", v); }
    @Override public int getMixedContentMode() { return (Integer) get("MixedContentMode", MIXED_CONTENT_NEVER_ALLOW); }
    @Override public void setSafeBrowsingEnabled(boolean v) { set("SafeBrowsingEnabled", v); }
    @Override public boolean getSafeBrowsingEnabled() { return (Boolean) get("SafeBrowsingEnabled", true); }
    @Override public void setJavaScriptCanOpenWindowsAutomatically(boolean v) { set("JavaScriptCanOpenWindowsAutomatically", v); }
    @Override public boolean getJavaScriptCanOpenWindowsAutomatically() { return (Boolean) get("JavaScriptCanOpenWindowsAutomatically", false); }
    @Override public void setDomStorageEnabled(boolean v) { set("DomStorageEnabled", v); }
    @Override public boolean getDomStorageEnabled() { return (Boolean) get("DomStorageEnabled", false); }
    @Override public void setGeolocationEnabled(boolean v) { set("GeolocationEnabled", v); }
    @Override public void setMediaPlaybackRequiresUserGesture(boolean v) { set("MediaPlaybackRequiresUserGesture", v); }
    @Override public boolean getMediaPlaybackRequiresUserGesture() { return (Boolean) get("MediaPlaybackRequiresUserGesture", true); }
    @Override public void setCacheMode(int v) { set("CacheMode", v); }
    @Override public int getCacheMode() { return (Integer) get("CacheMode", LOAD_DEFAULT); }
    @Override public void setDatabaseEnabled(boolean v) { set("DatabaseEnabled", v); }
    @Override public boolean getDatabaseEnabled() { return (Boolean) get("DatabaseEnabled", false); }
    @Override public void setDatabasePath(String v) { set("DatabasePath", v); }
    @Override public String getDatabasePath() { return (String) get("DatabasePath", ""); }
    @Override public void setGeolocationDatabasePath(String v) { set("GeolocationDatabasePath", v); }
    @Override public void setSaveFormData(boolean v) { set("SaveFormData", v); }
    @Override public boolean getSaveFormData() { return (Boolean) get("SaveFormData", true); }
    @Override public void setSavePassword(boolean v) { set("SavePassword", v); }
    @Override public boolean getSavePassword() { return (Boolean) get("SavePassword", true); }
    @Override public void setSupportMultipleWindows(boolean v) { set("SupportMultipleWindows", v); }
    @Override public boolean supportMultipleWindows() { return (Boolean) get("SupportMultipleWindows", false); }
    @Override public void setSupportZoom(boolean v) { set("SupportZoom", v); }
    @Override public boolean supportZoom() { return (Boolean) get("SupportZoom", true); }
    @Override public void setTextZoom(int v) { set("TextZoom", v); }
    @Override public int getTextZoom() { return (Integer) get("TextZoom", 100); }
    @Override public void setBuiltInZoomControls(boolean v) { set("BuiltInZoomControls", v); }
    @Override public boolean getBuiltInZoomControls() { return (Boolean) get("BuiltInZoomControls", false); }
    @Override public void setDisplayZoomControls(boolean v) { set("DisplayZoomControls", v); }
    @Override public boolean getDisplayZoomControls() { return (Boolean) get("DisplayZoomControls", true); }
    @Override public void setDefaultZoom(ZoomDensity v) { set("DefaultZoom", v); }
    @Override public ZoomDensity getDefaultZoom() { return (ZoomDensity) get("DefaultZoom", ZoomDensity.MEDIUM); }
    @Override public void setUseWideViewPort(boolean v) { set("UseWideViewPort", v); }
    @Override public boolean getUseWideViewPort() { return (Boolean) get("UseWideViewPort", false); }
    @Override public void setLoadWithOverviewMode(boolean v) { set("LoadWithOverviewMode", v); }
    @Override public boolean getLoadWithOverviewMode() { return (Boolean) get("LoadWithOverviewMode", false); }
    @Override public void setLayoutAlgorithm(LayoutAlgorithm v) { set("LayoutAlgorithm", v); }
    @Override public LayoutAlgorithm getLayoutAlgorithm() { return (LayoutAlgorithm) get("LayoutAlgorithm", LayoutAlgorithm.NARROW_COLUMNS); }
    @Override public void setDisabledActionModeMenuItems(int v) { set("DisabledActionModeMenuItems", v); }
    @Override public int getDisabledActionModeMenuItems() { return (Integer) get("DisabledActionModeMenuItems", MENU_ITEM_NONE); }
    @Override public void setEnableSmoothTransition(boolean v) { set("EnableSmoothTransition", v); }
    @Override public boolean enableSmoothTransition() { return (Boolean) get("EnableSmoothTransition", false); }
    @Override public void setUseWebViewBackgroundForOverscrollBackground(boolean v) { set("UseWebViewBackgroundForOverscrollBackground", v); }
    @Override public boolean getUseWebViewBackgroundForOverscrollBackground() { return (Boolean) get("UseWebViewBackgroundForOverscrollBackground", true); }
    @Override public void setLightTouchEnabled(boolean v) { set("LightTouchEnabled", v); }
    @Override public boolean getLightTouchEnabled() { return (Boolean) get("LightTouchEnabled", false); }
    @Override public void setNavDump(boolean v) { set("NavDump", v); }
    @Override public boolean getNavDump() { return (Boolean) get("NavDump", false); }
    @Override public void setPluginState(PluginState v) { set("PluginState", v); }
    @Override public PluginState getPluginState() { return (PluginState) get("PluginState", PluginState.OFF); }
    @Override public void setPluginsEnabled(boolean v) { set("PluginsEnabled", v); }
    @Override public boolean getPluginsEnabled() { return (Boolean) get("PluginsEnabled", false); }
    @Override public void setDefaultTextEncodingName(String v) { set("DefaultTextEncodingName", v); }
    @Override public String getDefaultTextEncodingName() { return (String) get("DefaultTextEncodingName", "UTF-8"); }
    @Override public void setCursiveFontFamily(String v) { set("CursiveFontFamily", v); }
    @Override public String getCursiveFontFamily() { return (String) get("CursiveFontFamily", "cursive"); }
    @Override public void setFantasyFontFamily(String v) { set("FantasyFontFamily", v); }
    @Override public String getFantasyFontFamily() { return (String) get("FantasyFontFamily", "fantasy"); }
    @Override public void setFixedFontFamily(String v) { set("FixedFontFamily", v); }
    @Override public String getFixedFontFamily() { return (String) get("FixedFontFamily", "monospace"); }
    @Override public void setSansSerifFontFamily(String v) { set("SansSerifFontFamily", v); }
    @Override public String getSansSerifFontFamily() { return (String) get("SansSerifFontFamily", "sans-serif"); }
    @Override public void setSerifFontFamily(String v) { set("SerifFontFamily", v); }
    @Override public String getSerifFontFamily() { return (String) get("SerifFontFamily", "serif"); }
    @Override public void setStandardFontFamily(String v) { set("StandardFontFamily", v); }
    @Override public String getStandardFontFamily() { return (String) get("StandardFontFamily", "sans-serif"); }
    @Override public void setDefaultFontSize(int v) { set("DefaultFontSize", v); }
    @Override public int getDefaultFontSize() { return (Integer) get("DefaultFontSize", 16); }
    @Override public void setDefaultFixedFontSize(int v) { set("DefaultFixedFontSize", v); }
    @Override public int getDefaultFixedFontSize() { return (Integer) get("DefaultFixedFontSize", 13); }
    @Override public void setMinimumFontSize(int v) { set("MinimumFontSize", v); }
    @Override public int getMinimumFontSize() { return (Integer) get("MinimumFontSize", 8); }
    @Override public void setMinimumLogicalFontSize(int v) { set("MinimumLogicalFontSize", v); }
    @Override public int getMinimumLogicalFontSize() { return (Integer) get("MinimumLogicalFontSize", 8); }
    @Override public void setRenderPriority(RenderPriority v) { set("RenderPriority", v); }
    @Override public void setNeedInitialFocus(boolean v) { set("NeedInitialFocus", v); }
    @Override public void setVideoOverlayForEmbeddedEncryptedVideoEnabled(boolean v) { set("VideoOverlayForEmbeddedEncryptedVideoEnabled", v); }
    @Override public boolean getVideoOverlayForEmbeddedEncryptedVideoEnabled() { return (Boolean) get("VideoOverlayForEmbeddedEncryptedVideoEnabled", false); }
    @Override public void setOffscreenPreRaster(boolean v) { set("OffscreenPreRaster", v); }
    @Override public boolean getOffscreenPreRaster() { return (Boolean) get("OffscreenPreRaster", false); }
    @Override public void setForceDark(int v) { set("ForceDark", v); }
    @Override public int getForceDark() { return (Integer) get("ForceDark", FORCE_DARK_AUTO); }
    @Override public void setAlgorithmicDarkeningAllowed(boolean v) { set("AlgorithmicDarkeningAllowed", v); }
    @Override public boolean isAlgorithmicDarkeningAllowed() { return (Boolean) get("AlgorithmicDarkeningAllowed", false); }
}
