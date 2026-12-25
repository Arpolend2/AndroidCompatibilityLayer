package org.megler.droid;

import android.content.Context;

import java.io.File;

/**
 * Megler's core in this process (libmegler.so: the core and jni/droid_*.c), and what the app running in it asks of the
 * phone: jni/droid_jni.c calls the on* methods here from the app's threads, and they go to the {@link PlayerActivity}
 * that shows it.
 */
final class Native {
    private Native() {}

    private static boolean loaded;
    private static String loadError;
    private static File cache;
    /** The activity showing this process's app, or null. */
    static volatile Host host;

    /** What the shell does for the app: the player activity. */
    interface Host {
        void keyboard(boolean show, int kind, int flags, int enter);
        void orientation(int requested);
        void keepAwake(boolean on);
        void bars(int bars);
        void openUrl(String uri);
        void shareText(String text, String subject);
        boolean launchApp(String pkg, String activity);
        boolean installApk(String path, String name);
        int permission(String group, boolean ask);
        void exited(int status, String reason);
    }

    static synchronized boolean load(Context context) {
        if (loaded) return true;
        cache = context.getCacheDir();
        try {
            System.loadLibrary("megler");
            loaded = true;
        } catch (Throwable t) {
            loadError = t.toString();
        }
        return loaded;
    }

    static synchronized boolean loaded() { return loaded; }

    static String loadError() { return loadError; }

    static File cacheDir() { return cache; }

    // ------------------------------------------------- the core (natives)

    private static Boolean initialized;

    /** megler_init, once a process (a later call says what the first did). */
    static synchronized boolean init(String dataDir, String packageDir, String storageDir, String logPath, int api) {
        if (initialized == null) initialized = initCore(dataDir, packageDir, storageDir, logPath, api);
        return initialized;
    }

    private static native boolean initCore(String dataDir, String packageDir, String storageDir, String logPath, int api);
    static native String version();
    static native String abi();
    static native String apkReport(String apk, String splitsDir);
    static native byte[] apkIcon(String apk, String splitsDir);
    static native String bundleUnpack(String bundle, String apk, String splitsDir, int densityDpi, String languages);
    static native boolean run(String apk, String splitsDir, String root, String appsDir, String gmsApk, String gmsSplitsDir, String gsfApk,
                              int width, int height, int densityDpi, int rotation, String[] fonts, boolean hostGles);
    static native String lastError();
    static native void surfaceCreated(android.view.Surface surface);
    static native void surfaceDestroyed();
    static native void setSurface(int width, int height, int densityDpi, int rotation);
    static native void touch(int phase, int pointerId, float x, float y);
    static native void key(int androidKeyCode, boolean down, int metaState);
    static native void mouse(int what, float x, float y, float amount);
    static native int back();
    static native void textCommit(String text);
    static native void textKey(int key);
    static native void keyboardClosed();
    static native void keyboardHeight(int pixels);
    static native void insets(int left, int top, int right, int bottom);
    static native void paused(boolean paused);
    static native void focused(boolean focused);
    static native void stop();
    static native boolean running();
    static native void setLocale(String tag);
    static native void setTimezone(String id);
    static native void startActivity(String activityClass);
    static native int selfTest();

    // --------------------------------- what the app asks (from droid_jni.c)

    static void onKeyboard(boolean show, int kind, int flags, int enter) {
        Host h = host;
        if (h != null) h.keyboard(show, kind, flags, enter);
    }

    static void onOrientation(int requested) {
        Host h = host;
        if (h != null) h.orientation(requested);
    }

    static void onKeepAwake(boolean on) {
        Host h = host;
        if (h != null) h.keepAwake(on);
    }

    static void onBars(int bars) {
        Host h = host;
        if (h != null) h.bars(bars);
    }

    static void onOpenUrl(String uri) {
        Host h = host;
        if (h != null) h.openUrl(uri);
    }

    static void onShareText(String text, String subject) {
        Host h = host;
        if (h != null) h.shareText(text, subject);
    }

    static boolean onLaunchApp(String pkg, String activity) {
        Host h = host;
        return h != null && h.launchApp(pkg, activity);
    }

    static boolean onInstallApk(String path, String name) {
        Host h = host;
        return h != null && h.installApk(path, name);
    }

    static int onPermission(String group, boolean ask) {
        Host h = host;
        return h != null ? h.permission(group, ask) : 1;
    }

    /** The app's media session: what keeps it playing out of sight (MediaKeeper), whatever activity shows it. */
    static void onMediaState(int state, long actions) {
        MediaKeeper.state(state, actions);
    }

    static void onMediaMetadata(String title, String artist, String album, int[] art, int w, int h) {
        MediaKeeper.metadata(title, artist, album, art, w, h);
    }

    static void onExit(int status, String reason) {
        Host h = host;
        if (h != null) h.exited(status, reason);
    }
}
