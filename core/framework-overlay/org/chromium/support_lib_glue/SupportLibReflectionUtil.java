// Megler: differs from the original's class of this name (core/framework/src), which returned the original's glue
// (android.webkit.MeglerSupportLib). Here the WebView is the native Aurora one (android.webkit.AuroraWebViewProvider), and
// androidx.webkit, which looks for this class through WebView.getWebViewClassLoader(), gets its glue,
// android.webkit.AuroraSupportLib: without it apps saw no WEB_MESSAGE_LISTENER and YouTube's consent page, which reports
// the choice through WebViewCompat.addWebMessageListener("youtubewebview"), did nothing. This is the glue in every mode:
// Android's Chromium WebView has been removed (docs/JAVA.md, "The WebView").
package org.chromium.support_lib_glue;

/** Where androidx.webkit looks for the WebView's support-library glue. */
public class SupportLibReflectionUtil {
    public static java.lang.reflect.InvocationHandler createWebViewProviderFactory() { return android.webkit.AuroraSupportLib.factory(); }
}
