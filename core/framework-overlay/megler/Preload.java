/*
 * Megler: what Android's zygote has warm before an app's first line, warmed here beside the app's start.
 *
 * On Android every app process is forked from the zygote, which has made the locale's data (libcore's LocaleData: the
 * number symbols, the calendar's names, the date and time patterns, out of ICU's resource bundles) and java.util.Formatter's
 * and java.text's classes before any app starts (ZygoteInit.preload). Megler starts each app's runtime fresh, and the first
 * String.format of an app paid for all of it on its main thread: 265 ms on the BlackBerry Leap with nothing else running,
 * most of a second while the app was starting (the sound test's own timing, 2026-12-17).
 *
 * So a thread of Megler's does it as the app starts, once the languages are set (megler.Look): the app's first
 * String.format, NumberFormat and DateFormat find the locale's data made, or wait for the rest of it (LocaleData.get is
 * synchronized), never longer than they would have taken alone. A process whose code changes the locale before its first
 * format pays only for the new locale's data, as it would have anyway. The flag no-preload leaves it out.
 */
package megler;

import java.util.Locale;

public final class Preload {
    private Preload() {}

    /** The locale's formats made on a thread of their own; returns at once. */
    public static void started() {
        if (Native.flag("no-preload")) return;
        Thread t = new Thread(Preload::formats, "Megler preload");
        t.setDaemon(true);
        t.setPriority(Thread.NORM_PRIORITY - 1);
        t.start();
    }

    private static void formats() {
        long t0 = android.os.SystemClock.uptimeMillis();
        try {
            Locale l = Locale.getDefault();
            String.format(l, "%d %.2f %s", 1234, 1.5, "x");
            java.text.NumberFormat.getInstance(l).format(1234.5);
            java.text.NumberFormat.getPercentInstance(l).format(0.5);
            java.text.DateFormat.getDateTimeInstance(java.text.DateFormat.MEDIUM, java.text.DateFormat.SHORT, l).format(new java.util.Date());
        } catch (Throwable e) {
            // (a locale's data that cannot be made: the app's own first use says so as it would have)
        }
        android.util.Log.i("Megler", "preload: the locale's formats made in " + (android.os.SystemClock.uptimeMillis() - t0) + " ms");
        trust();
    }

    /*
     * The system's trusted certificates, read and parsed once, as Android's zygote has them read (its preloaded classes and
     * Conscrypt's store): a TrustManagerFactory made over the system's KeyStore and the AndroidCAStore loaded, which the first
     * certificate check of every HTTPS stack in the process does on the spot otherwise -- Chromium's WebView (X509Util) among
     * them, whose first check of accounts.google.com's certificate took 10-16 s on the BlackBerry Leap, the TLS handshake
     * stood that long, and Google's server closed it: Google's sign-in page never loaded. The flag no-preload-trust leaves
     * this out.
     */
    private static void trust() {
        if (Native.flag("no-preload-trust")) return;
        long t0 = android.os.SystemClock.uptimeMillis();
        int n = 0;
        try {
            javax.net.ssl.TrustManagerFactory f = javax.net.ssl.TrustManagerFactory.getInstance(javax.net.ssl.TrustManagerFactory.getDefaultAlgorithm());
            f.init((java.security.KeyStore) null);
            for (javax.net.ssl.TrustManager m : f.getTrustManagers())
                if (m instanceof javax.net.ssl.X509TrustManager) n += ((javax.net.ssl.X509TrustManager) m).getAcceptedIssuers().length;
            java.security.KeyStore ca = java.security.KeyStore.getInstance("AndroidCAStore");
            ca.load(null);
            java.security.cert.CertificateFactory.getInstance("X.509");
        } catch (Throwable e) {
            android.util.Log.w("Megler", "preload: the system's trusted certificates could not be read: " + e);
            return;
        }
        android.util.Log.i("Megler", "preload: the system's trusted certificates read (" + n + ") in " + (android.os.SystemClock.uptimeMillis() - t0) + " ms");
    }
}
