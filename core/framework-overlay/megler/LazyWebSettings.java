package megler;

import android.content.Context;
import android.webkit.WebSettings;

/**
 * The settings of a WebView whose provider waits (megler.LazyWebView): each method forwards to the real provider's
 * settings, made at its first call -- the WebView's provider made then -- but getUserAgentString, which until then is the
 * WebView's default user agent, as a new WebView's is (WebSettings.getDefaultUserAgent, which loads nothing). Every public
 * instance method of WebSettings is here (written by a script from the overlay's WebSettings.java, one line each).
 */
final class LazyWebSettings extends WebSettings {
    interface Real {
        WebSettings settings();
        boolean made();
    }

    private final Real mReal;
    private final Context mContext;

    LazyWebSettings(Real real, Context context) {
        mReal = real;
        mContext = context;
    }

    private WebSettings real() { return mReal.settings(); }

    private boolean made() { return mReal.made(); }

    @Override public void setNavDump(boolean enabled) { real().setNavDump(enabled); }
    @Override public boolean getNavDump() { return real().getNavDump(); }
    @Override public void setSupportZoom(boolean support) { real().setSupportZoom(support); }
    @Override public boolean supportZoom() { return real().supportZoom(); }
    @Override public void setMediaPlaybackRequiresUserGesture(boolean require) { real().setMediaPlaybackRequiresUserGesture(require); }
    @Override public boolean getMediaPlaybackRequiresUserGesture() { return real().getMediaPlaybackRequiresUserGesture(); }
    @Override public void setBuiltInZoomControls(boolean enabled) { real().setBuiltInZoomControls(enabled); }
    @Override public boolean getBuiltInZoomControls() { return real().getBuiltInZoomControls(); }
    @Override public void setDisplayZoomControls(boolean enabled) { real().setDisplayZoomControls(enabled); }
    @Override public boolean getDisplayZoomControls() { return real().getDisplayZoomControls(); }
    @Override public void setAllowFileAccess(boolean allow) { real().setAllowFileAccess(allow); }
    @Override public boolean getAllowFileAccess() { return real().getAllowFileAccess(); }
    @Override public void setAllowContentAccess(boolean allow) { real().setAllowContentAccess(allow); }
    @Override public boolean getAllowContentAccess() { return real().getAllowContentAccess(); }
    @Override public void setLoadWithOverviewMode(boolean overview) { real().setLoadWithOverviewMode(overview); }
    @Override public boolean getLoadWithOverviewMode() { return real().getLoadWithOverviewMode(); }
    @Override public void setEnableSmoothTransition(boolean enable) { real().setEnableSmoothTransition(enable); }
    @Override public boolean enableSmoothTransition() { return real().enableSmoothTransition(); }
    @Override public void setUseWebViewBackgroundForOverscrollBackground(boolean view) { real().setUseWebViewBackgroundForOverscrollBackground(view); }
    @Override public boolean getUseWebViewBackgroundForOverscrollBackground() { return real().getUseWebViewBackgroundForOverscrollBackground(); }
    @Override public void setSaveFormData(boolean save) { real().setSaveFormData(save); }
    @Override public boolean getSaveFormData() { return real().getSaveFormData(); }
    @Override public void setSavePassword(boolean save) { real().setSavePassword(save); }
    @Override public boolean getSavePassword() { return real().getSavePassword(); }
    @Override public void setTextZoom(int textZoom) { real().setTextZoom(textZoom); }
    @Override public int getTextZoom() { return real().getTextZoom(); }
    @Override public void setAcceptThirdPartyCookies(boolean accept) { real().setAcceptThirdPartyCookies(accept); }
    @Override public boolean getAcceptThirdPartyCookies() { return real().getAcceptThirdPartyCookies(); }
    @Override public void setTextSize(android.webkit.WebSettings.TextSize t) { real().setTextSize(t); }
    @Override public android.webkit.WebSettings.TextSize getTextSize() { return real().getTextSize(); }
    @Override public void setDefaultZoom(android.webkit.WebSettings.ZoomDensity zoom) { real().setDefaultZoom(zoom); }
    @Override public android.webkit.WebSettings.ZoomDensity getDefaultZoom() { return real().getDefaultZoom(); }
    @Override public void setLightTouchEnabled(boolean enabled) { real().setLightTouchEnabled(enabled); }
    @Override public boolean getLightTouchEnabled() { return real().getLightTouchEnabled(); }
    @Override public void setUseDoubleTree(boolean use) { real().setUseDoubleTree(use); }
    @Override public boolean getUseDoubleTree() { return real().getUseDoubleTree(); }
    @Override public void setUserAgent(int ua) { real().setUserAgent(ua); }
    @Override public int getUserAgent() { return real().getUserAgent(); }
    @Override public void setUseWideViewPort(boolean use) { real().setUseWideViewPort(use); }
    @Override public boolean getUseWideViewPort() { return real().getUseWideViewPort(); }
    @Override public void setSupportMultipleWindows(boolean support) { real().setSupportMultipleWindows(support); }
    @Override public boolean supportMultipleWindows() { return real().supportMultipleWindows(); }
    @Override public void setLayoutAlgorithm(android.webkit.WebSettings.LayoutAlgorithm l) { real().setLayoutAlgorithm(l); }
    @Override public android.webkit.WebSettings.LayoutAlgorithm getLayoutAlgorithm() { return real().getLayoutAlgorithm(); }
    @Override public void setStandardFontFamily(String font) { real().setStandardFontFamily(font); }
    @Override public String getStandardFontFamily() { return real().getStandardFontFamily(); }
    @Override public void setFixedFontFamily(String font) { real().setFixedFontFamily(font); }
    @Override public String getFixedFontFamily() { return real().getFixedFontFamily(); }
    @Override public void setSansSerifFontFamily(String font) { real().setSansSerifFontFamily(font); }
    @Override public String getSansSerifFontFamily() { return real().getSansSerifFontFamily(); }
    @Override public void setSerifFontFamily(String font) { real().setSerifFontFamily(font); }
    @Override public String getSerifFontFamily() { return real().getSerifFontFamily(); }
    @Override public void setCursiveFontFamily(String font) { real().setCursiveFontFamily(font); }
    @Override public String getCursiveFontFamily() { return real().getCursiveFontFamily(); }
    @Override public void setFantasyFontFamily(String font) { real().setFantasyFontFamily(font); }
    @Override public String getFantasyFontFamily() { return real().getFantasyFontFamily(); }
    @Override public void setMinimumFontSize(int size) { real().setMinimumFontSize(size); }
    @Override public int getMinimumFontSize() { return real().getMinimumFontSize(); }
    @Override public void setMinimumLogicalFontSize(int size) { real().setMinimumLogicalFontSize(size); }
    @Override public int getMinimumLogicalFontSize() { return real().getMinimumLogicalFontSize(); }
    @Override public void setDefaultFontSize(int size) { real().setDefaultFontSize(size); }
    @Override public int getDefaultFontSize() { return real().getDefaultFontSize(); }
    @Override public void setDefaultFixedFontSize(int size) { real().setDefaultFixedFontSize(size); }
    @Override public int getDefaultFixedFontSize() { return real().getDefaultFixedFontSize(); }
    @Override public void setLoadsImagesAutomatically(boolean flag) { real().setLoadsImagesAutomatically(flag); }
    @Override public boolean getLoadsImagesAutomatically() { return real().getLoadsImagesAutomatically(); }
    @Override public void setBlockNetworkImage(boolean flag) { real().setBlockNetworkImage(flag); }
    @Override public boolean getBlockNetworkImage() { return real().getBlockNetworkImage(); }
    @Override public void setBlockNetworkLoads(boolean flag) { real().setBlockNetworkLoads(flag); }
    @Override public boolean getBlockNetworkLoads() { return real().getBlockNetworkLoads(); }
    @Override public void setJavaScriptEnabled(boolean flag) { real().setJavaScriptEnabled(flag); }
    @Override public void setAllowUniversalAccessFromFileURLs(boolean flag) { real().setAllowUniversalAccessFromFileURLs(flag); }
    @Override public void setAllowFileAccessFromFileURLs(boolean flag) { real().setAllowFileAccessFromFileURLs(flag); }
    @Override public void setPluginsEnabled(boolean flag) { real().setPluginsEnabled(flag); }
    @Override public void setPluginState(android.webkit.WebSettings.PluginState state) { real().setPluginState(state); }
    @Override public void setPluginsPath(String pluginsPath) { real().setPluginsPath(pluginsPath); }
    @Override public void setDatabasePath(String databasePath) { real().setDatabasePath(databasePath); }
    @Override public void setGeolocationDatabasePath(String databasePath) { real().setGeolocationDatabasePath(databasePath); }
    @Override public void setAppCacheEnabled(boolean flag) { real().setAppCacheEnabled(flag); }
    @Override public void setAppCachePath(String appCachePath) { real().setAppCachePath(appCachePath); }
    @Override public void setAppCacheMaxSize(long appCacheMaxSize) { real().setAppCacheMaxSize(appCacheMaxSize); }
    @Override public void setDatabaseEnabled(boolean flag) { real().setDatabaseEnabled(flag); }
    @Override public void setDomStorageEnabled(boolean flag) { real().setDomStorageEnabled(flag); }
    @Override public boolean getDomStorageEnabled() { return real().getDomStorageEnabled(); }
    @Override public String getDatabasePath() { return real().getDatabasePath(); }
    @Override public boolean getDatabaseEnabled() { return real().getDatabaseEnabled(); }
    @Override public void setGeolocationEnabled(boolean flag) { real().setGeolocationEnabled(flag); }
    @Override public boolean getJavaScriptEnabled() { return real().getJavaScriptEnabled(); }
    @Override public boolean getAllowUniversalAccessFromFileURLs() { return real().getAllowUniversalAccessFromFileURLs(); }
    @Override public boolean getAllowFileAccessFromFileURLs() { return real().getAllowFileAccessFromFileURLs(); }
    @Override public boolean getPluginsEnabled() { return real().getPluginsEnabled(); }
    @Override public android.webkit.WebSettings.PluginState getPluginState() { return real().getPluginState(); }
    @Override public String getPluginsPath() { return real().getPluginsPath(); }
    @Override public void setJavaScriptCanOpenWindowsAutomatically(boolean flag) { real().setJavaScriptCanOpenWindowsAutomatically(flag); }
    @Override public boolean getJavaScriptCanOpenWindowsAutomatically() { return real().getJavaScriptCanOpenWindowsAutomatically(); }
    @Override public void setDefaultTextEncodingName(String encoding) { real().setDefaultTextEncodingName(encoding); }
    @Override public String getDefaultTextEncodingName() { return real().getDefaultTextEncodingName(); }
    @Override public void setUserAgentString(String ua) { real().setUserAgentString(ua); }
    @Override public String getUserAgentString() { return made() ? real().getUserAgentString() : android.webkit.WebSettings.getDefaultUserAgent(mContext); }
    @Override public void setNeedInitialFocus(boolean flag) { real().setNeedInitialFocus(flag); }
    @Override public void setRenderPriority(android.webkit.WebSettings.RenderPriority priority) { real().setRenderPriority(priority); }
    @Override public void setCacheMode(int mode) { real().setCacheMode(mode); }
    @Override public int getCacheMode() { return real().getCacheMode(); }
    @Override public void setMixedContentMode(int mode) { real().setMixedContentMode(mode); }
    @Override public int getMixedContentMode() { return real().getMixedContentMode(); }
    @Override public void setVideoOverlayForEmbeddedEncryptedVideoEnabled(boolean flag) { real().setVideoOverlayForEmbeddedEncryptedVideoEnabled(flag); }
    @Override public boolean getVideoOverlayForEmbeddedEncryptedVideoEnabled() { return real().getVideoOverlayForEmbeddedEncryptedVideoEnabled(); }
    @Override public void setOffscreenPreRaster(boolean enabled) { real().setOffscreenPreRaster(enabled); }
    @Override public boolean getOffscreenPreRaster() { return real().getOffscreenPreRaster(); }
    @Override public void setSafeBrowsingEnabled(boolean enabled) { real().setSafeBrowsingEnabled(enabled); }
    @Override public boolean getSafeBrowsingEnabled() { return real().getSafeBrowsingEnabled(); }
    @Override public void setForceDark(int forceDark) { real().setForceDark(forceDark); }
    @Override public int getForceDark() { return real().getForceDark(); }
    @Override public void setAlgorithmicDarkeningAllowed(boolean allow) { real().setAlgorithmicDarkeningAllowed(allow); }
    @Override public boolean isAlgorithmicDarkeningAllowed() { return real().isAlgorithmicDarkeningAllowed(); }
    @Override public void setDisabledActionModeMenuItems(int menuItems) { real().setDisabledActionModeMenuItems(menuItems); }
    @Override public int getDisabledActionModeMenuItems() { return real().getDisabledActionModeMenuItems(); }
}
