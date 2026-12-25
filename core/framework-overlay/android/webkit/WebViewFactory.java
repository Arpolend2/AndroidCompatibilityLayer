/*
 * Copyright (C) 2012 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Overlay: AOSP's android/webkit/WebViewFactory.java at android-15.0.0_r36 (frameworks/base/core/java), in the
// place of the original's generated signature (tools/build-framework.sh; docs/JAVA.md, "The WebView").
//
// The provider is always AuroraWebViewFactoryProvider over the host's native Aurora WebView and its shared CEF profile, in
// every mode of the manager's settings ("Android elements only" too). Android's own Chromium WebView (the provider loaded
// from a webview.apk) has been removed: the Android root carries no WebView package. AOSP's flags
// (updateServiceIpcWrapper, registerResourcePaths) are off here, as they are on an Android 15 phone.
//
// And disableWebView is said in the log and left undone: here one process is an app's processes and its services' too.
package android.webkit;

import android.app.ActivityThread;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.os.SystemClock;
import android.util.Log;

import java.io.File;
import java.util.HashMap;

/**
 * Top level factory, used creating all the main WebView implementation classes.
 *
 * @hide
 */
public final class WebViewFactory {
    private static final String LOGTAG = "WebViewFactory";

    // Cache the factory both for efficiency, and ensure any one process gets all webviews from the
    // same provider.
    private static WebViewFactoryProvider sProviderInstance;
    private static final Object sProviderLock = new Object();
    private static PackageInfo sPackageInfo;
    private static Boolean sWebViewSupported;
    private static boolean sWebViewDisabled;
    private static final HashMap<String, String> sPendingSuffixes = new HashMap<>();
    private static boolean sProviderStarting;
    private static String sProviderProcess;
    private static String sDataDirectorySuffix;
    private static boolean sReportedOtherProcess;

    // Error codes for loadWebViewNativeLibraryFromPackage
    public static final int LIBLOAD_SUCCESS = 0;
    public static final int LIBLOAD_WRONG_PACKAGE_NAME = 1;
    public static final int LIBLOAD_ADDRESS_SPACE_NOT_RESERVED = 2;

    // error codes for waiting for WebView preparation
    public static final int LIBLOAD_FAILED_WAITING_FOR_RELRO = 3;
    public static final int LIBLOAD_FAILED_LISTING_WEBVIEW_PACKAGES = 4;

    // native relro loading error codes
    public static final int LIBLOAD_FAILED_TO_OPEN_RELRO_FILE = 5;
    public static final int LIBLOAD_FAILED_TO_LOAD_LIBRARY = 6;
    public static final int LIBLOAD_FAILED_JNI_CALL = 7;

    // more error codes for waiting for WebView preparation
    public static final int LIBLOAD_FAILED_WAITING_FOR_WEBVIEW_REASON_UNKNOWN = 8;

    // error for namespace lookup
    public static final int LIBLOAD_FAILED_TO_FIND_NAMESPACE = 10;

    // generic error for future use
    static final int LIBLOAD_FAILED_OTHER = 11;

    /**
     * Stores the timestamps at which various WebView startup events occurred in this process.
     */
    public static class StartupTimestamps {
        long mWebViewLoadStart;
        long mCreateContextStart;
        long mCreateContextEnd;
        long mAddAssetsStart;
        long mAddAssetsEnd;
        long mGetClassLoaderStart;
        long mGetClassLoaderEnd;
        long mNativeLoadStart;
        long mNativeLoadEnd;
        long mProviderClassForNameStart;
        long mProviderClassForNameEnd;

        StartupTimestamps() {}

        /** When the overall WebView provider load began. */
        public long getWebViewLoadStart() {
            return mWebViewLoadStart;
        }

        /** Before creating the WebView APK Context. */
        public long getCreateContextStart() {
            return mCreateContextStart;
        }

        /** After creating the WebView APK Context. */
        public long getCreateContextEnd() {
            return mCreateContextEnd;
        }

        /** Before adding WebView assets to AssetManager. */
        public long getAddAssetsStart() {
            return mAddAssetsStart;
        }

        /** After adding WebView assets to AssetManager. */
        public long getAddAssetsEnd() {
            return mAddAssetsEnd;
        }

        /** Before creating the WebView ClassLoader. */
        public long getGetClassLoaderStart() {
            return mGetClassLoaderStart;
        }

        /** After creating the WebView ClassLoader. */
        public long getGetClassLoaderEnd() {
            return mGetClassLoaderEnd;
        }

        /** Before preloading the WebView native library. */
        public long getNativeLoadStart() {
            return mNativeLoadStart;
        }

        /** After preloading the WebView native library. */
        public long getNativeLoadEnd() {
            return mNativeLoadEnd;
        }

        /** Before looking up the WebView provider class. */
        public long getProviderClassForNameStart() {
            return mProviderClassForNameStart;
        }

        /** After looking up the WebView provider class. */
        public long getProviderClassForNameEnd() {
            return mProviderClassForNameEnd;
        }
    }

    static final StartupTimestamps sTimestamps = new StartupTimestamps();

    static StartupTimestamps getStartupTimestamps() {
        return sTimestamps;
    }

    /** The CEF-linked host advertises availability before starting the Android runtime. */
    static boolean isWebViewSupported() {
        return megler.Native.webViewAvailable();
    }

    /**
     * @hide
     * Megler: said and left undone. On Android a process that is never to show a web page disables the WebView for itself
     * alone; here an app's processes and the services it uses (Google Play services') are one process. Google Play
     * services 26 disables it in one of its own, and with that Play Store's sign-in, whose page (MinuteMaid) is a WebView in
     * Google Play services' sign-in process, could not start: Play Store went back to its first screen.
     */
    static void disableWebView() {
        synchronized (sProviderLock) {
            if (!canConfigureProvider(ActivityThread.currentProcessName(), "disable WebView")) return;
        }
        android.util.Log.w(LOGTAG, "WebView.disableWebView(): left enabled, as the process that asks is this one, which others share here", new Throwable());
    }

    /**
     * @hide
     */
    static void setDataDirectorySuffix(String suffix) {
        synchronized (sProviderLock) {
            String process = ActivityThread.currentProcessName();
            boolean canConfigure = canConfigureProvider(process, "set data directory suffix");
            if (suffix.indexOf(File.separatorChar) >= 0) {
                throw new IllegalArgumentException("Suffix " + suffix
                                                   + " contains a path separator");
            }
            if (canConfigure) sPendingSuffixes.put(process, suffix);
        }
    }

    private static boolean canConfigureProvider(String process, String operation) {
        if (sProviderInstance == null && !sProviderStarting) return true;
        if (process == null || sProviderProcess == null || sProviderProcess.equals(process))
            throw new IllegalStateException("Can't " + operation + ": WebView already initialized");
        if (!sReportedOtherProcess) {
            sReportedOtherProcess = true;
            Log.i(LOGTAG, "ACL WebView: kept the active provider when another guest process configured WebView");
        }
        return false;
    }

    /**
     * @hide
     */
    static String getDataDirectorySuffix() {
        synchronized (sProviderLock) {
            return sProviderStarting || sProviderInstance != null ? sDataDirectorySuffix
                    : sPendingSuffixes.get(ActivityThread.currentProcessName());
        }
    }

    /**
     * @hide
     */
    public static String getWebViewLibrary(ApplicationInfo ai) {
        if (ai.metaData != null)
            return ai.metaData.getString("com.android.webview.WebViewLibrary");
        return null;
    }

    public static PackageInfo getLoadedPackageInfo() {
        synchronized (sProviderLock) {
            return sPackageInfo;
        }
    }

    /**
     * Megler: the WebView package, the host's native Aurora WebView, whether or not it is loaded
     * (WebView.getCurrentWebViewPackage asks the update service for this on Android); null when the host has none.
     */
    static PackageInfo getCurrentWebViewPackage() {
        synchronized (sProviderLock) {
            if (sPackageInfo != null) return sPackageInfo;
            if (!isWebViewSupported()) return null;
            PackageInfo info = new PackageInfo();
            info.packageName = "ru.auroraos.webview";
            info.versionName = megler.Native.webViewEngineVersion();
            info.applicationInfo = new ApplicationInfo();
            info.applicationInfo.packageName = info.packageName;
            info.applicationInfo.targetSdkVersion = android.os.Build.VERSION.SDK_INT;
            info.applicationInfo.enabled = true;
            return info;
        }
    }

    /** Megler: whether the WebView's provider is made in this process (its library loaded): megler.LazyWebView. */
    static boolean meglerLoaded() {
        synchronized (sProviderLock) {
            return sProviderInstance != null;
        }
    }

    /** Megler: WebSettings.getDefaultUserAgent, without starting the WebView: the native Aurora WebView's Android one. */
    static String meglerDefaultUserAgent(android.content.Context context) {
        return AuroraWebSettings.defaultUserAgent();
    }

    static String meglerAndroidUserAgent(String engineVersion) {
        return "Mozilla/5.0 (Linux; Android " + android.os.Build.VERSION.RELEASE + "; " + android.os.Build.MODEL + " Build/" + android.os.Build.ID
               + "; wv) AppleWebKit/537.36 (KHTML, like Gecko) Version/4.0 Chrome/" + engineVersion + " Mobile Safari/537.36";
    }

    /**
     * @hide
     */
    public static Class<WebViewFactoryProvider> getWebViewProviderClass(ClassLoader clazzLoader)
            throws ClassNotFoundException {
        return (Class<WebViewFactoryProvider>) Class.forName(
                WebViewFactoryProvider.getWebViewFactoryClassName(), true, clazzLoader);
    }

    /**
     * Load the native library for the given package name if that package
     * name is the same as the one providing the webview.
     */
    public static int loadWebViewNativeLibraryFromPackage(String packageName,
                                                          ClassLoader clazzLoader) {
        PackageInfo nativePackage = getCurrentWebViewPackage();
        return nativePackage != null && nativePackage.packageName.equals(packageName)
                ? LIBLOAD_SUCCESS : LIBLOAD_WRONG_PACKAGE_NAME;
    }

    static WebViewFactoryProvider getProvider() {
        synchronized (sProviderLock) {
            if (sProviderInstance != null) return sProviderInstance;
            if (sProviderStarting) throw new IllegalStateException("Recursive WebView provider initialization");
            sProviderProcess = ActivityThread.currentProcessName();
            sDataDirectorySuffix = sPendingSuffixes.get(sProviderProcess);
            sProviderStarting = true;
            try {
                if (!isWebViewSupported())
                    throw new UnsupportedOperationException("Native Aurora WebView host is unavailable");
                sTimestamps.mWebViewLoadStart = SystemClock.uptimeMillis();
                sPackageInfo = getCurrentWebViewPackage();
                sProviderInstance = new AuroraWebViewFactoryProvider();
                Log.i(LOGTAG, "Native WebView: Aurora provider selected");
                return sProviderInstance;
            } finally {
                sProviderStarting = false;
                if (sProviderInstance != null) sPendingSuffixes.clear();
                else {
                    sProviderProcess = null;
                    sDataDirectorySuffix = null;
                }
            }
        }
    }

    /**
     * Perform any WebView loading preparations that must happen in the zygote.
     * Currently, this means allocating address space to load the real JNI library later.
     */
    public static void prepareWebViewInZygote() {
        // There is no zygote or Android Chromium library to preload.
    }

    /**
     * @hide
     */
    public static int onWebViewProviderChanged(PackageInfo packageInfo) {
        // Megler: there is no system server to call this; the WebView package is the Android root's.
        return 0;
    }
}
