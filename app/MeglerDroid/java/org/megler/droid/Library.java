package org.megler.droid;

import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Build;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * The apps Megler has on this phone, in the shell's own folder (files/):
 *
 *   apps/<package>/base.apk     the app; splits/ its split APKs where it came as a bundle (.apks, .xapk, .apkm)
 *   apps/<package>/report.json  what the core read of it (megler_apk_report); icon.png its icon
 *   apps/<package>/data/        the core's data folder for it: the app's own files, flags/, props.txt
 *   apps/<package>/profile.json its own settings (Profile); profiles/default.json everyone's
 *   apps/<package>/megler.log   the last run's log
 *   root/                       the Android root Java apps run on (libcore, the framework, fonts, ICU, WebView),
 *                               unpacked from Megler's own APK (unpackRoot)
 *   launcher/                   apps.txt and the icons, for an app that lists the others (megler_run_config.apps_dir)
 *
 * Each app runs in a process of its own, one of {@link #SLOTS} (PlayerActivity's :app0 ...), chosen when it starts.
 */
final class Library {
    static final int SLOTS = 4;

    final Context context;
    final File files;

    Library(Context context) {
        this.context = context.getApplicationContext();
        this.files = context.getFilesDir();
    }

    File appDir(String pkg) { return new File(files, "apps/" + pkg); }
    File rootDir() { return new File(files, "root"); }
    File launcherDir() { return new File(files, "launcher"); }

    /** Whether Java apps can run: the root has the framework. */
    boolean hasRoot() { return new File(rootDir(), "framework").isDirectory(); }

    /** The core in this process, for reading APKs (the library's own process runs no app). */
    boolean core() {
        if (!Native.load(context)) return false;
        File data = new File(files, "library");
        data.mkdirs();
        Native.init(data.getPath(), context.getApplicationInfo().nativeLibraryDir, storageDir().getPath(),
                    new File(data, "megler.log").getPath(), Build.VERSION.SDK_INT);
        return true; // (The APK functions work even where Android code cannot run.)
    }

    /** The apps' shared storage, their /sdcard: on the phone's own shared storage where it has one. */
    File storageDir() {
        File ext = context.getExternalFilesDir(null);
        File f = ext != null ? new File(ext, "storage") : new File(files, "storage");
        f.mkdirs();
        return f;
    }

    // ------------------------------------------------------------- apps

    static final class App {
        final String pkg, label, versionName, activity, reason, engine;
        final long versionCode;
        final int minSdk, targetSdk;
        final boolean runnable;
        final File dir;

        App(File dir, JSONObject r) {
            this.dir = dir;
            pkg = r.optString("package", dir.getName());
            label = r.optString("label", pkg);
            versionName = r.optString("versionName", "");
            versionCode = r.optLong("versionCode", 0);
            activity = r.optString("activity", "");
            minSdk = r.optInt("minSdk", 0);
            targetSdk = r.optInt("targetSdk", 0);
            runnable = r.optBoolean("runnable", true);
            reason = r.optString("reason", "");
            engine = r.optString("engine", "");
        }

        File apk() { return new File(dir, "base.apk"); }
        File splits() { return new File(dir, "splits"); }
        boolean hasSplits() {
            String[] s = splits().list();
            return s != null && s.length > 0;
        }
        File icon() { return new File(dir, "icon.png"); }
        File data() { return new File(dir, "data"); }
        File log() { return new File(dir, "megler.log"); }
    }

    List<App> apps() {
        List<App> out = new ArrayList<App>();
        File[] dirs = new File(files, "apps").listFiles();
        if (dirs != null) {
            for (File d : dirs) {
                File r = new File(d, "report.json");
                if (r.isFile() && new File(d, "base.apk").isFile()) out.add(new App(d, Files.readJson(r)));
            }
        }
        Collections.sort(out, new Comparator<App>() {
            @Override public int compare(App a, App b) { return a.label.compareToIgnoreCase(b.label); }
        });
        return out;
    }

    App app(String pkg) {
        File d = appDir(pkg);
        File r = new File(d, "report.json");
        return r.isFile() ? new App(d, Files.readJson(r)) : null;
    }

    Bitmap icon(App a) {
        return a.icon().isFile() ? BitmapFactory.decodeFile(a.icon().getPath()) : null;
    }

    /**
     * Installs what `uri` is -- an APK, or a bundle of split APKs (.apks, .xapk, .apkm) -- and returns its package, or
     * throws with why not. Long: not on the UI thread.
     */
    String install(Uri uri, String name) throws IOException {
        InputStream in = context.getContentResolver().openInputStream(uri);
        if (in == null) throw new IOException("the file cannot be opened");
        File incoming = new File(context.getCacheDir(), "incoming");
        try {
            Files.copyTo(in, incoming);
        } finally {
            in.close();
        }
        try {
            return installFile(incoming, name);
        } finally {
            incoming.delete();
        }
    }

    String installFile(File file, String name) throws IOException {
        if (!core()) throw new IOException("Megler's core did not load: " + Native.loadError());
        String lower = name == null ? "" : name.toLowerCase(Locale.ROOT);
        boolean bundle = lower.endsWith(".apks") || lower.endsWith(".xapk") || lower.endsWith(".apkm") || isBundle(file);
        File staging = newStaging();
        File apk = new File(staging, "base.apk");
        File splits = new File(staging, "splits");
        if (bundle) {
            int dpi = context.getResources().getDisplayMetrics().densityDpi;
            String lang = Locale.getDefault().getLanguage();
            JSONObject r = json(Native.bundleUnpack(file.getPath(), apk.getPath(), splits.getPath(), dpi, "en".equals(lang) ? "en" : "en," + lang));
            if (!r.optBoolean("ok")) throw new IOException(r.optString("error", "the bundle cannot be unpacked"));
        } else {
            InputStream in = new FileInputStream(file);
            try {
                Files.copyTo(in, apk);
            } finally {
                in.close();
            }
        }
        return finishInstall(staging);
    }

    /** An APK read from a stream -- one that Megler's own APK brings (installBundled) -- added to the library as installFile adds one. */
    String installApk(InputStream in) throws IOException {
        if (!core()) throw new IOException("Megler's core did not load: " + Native.loadError());
        File staging = newStaging();
        Files.copyTo(in, new File(staging, "base.apk"));
        return finishInstall(staging);
    }

    private File newStaging() {
        File staging = new File(files, "apps/.staging");
        Files.deleteTree(staging);
        staging.mkdirs();
        return staging;
    }

    /** The APK in `staging` (base.apk, splits/) read by the core and moved into its app's folder. */
    private String finishInstall(File staging) throws IOException {
        File apk = new File(staging, "base.apk");
        File splits = new File(staging, "splits");
        JSONObject report = json(Native.apkReport(apk.getPath(), splits.isDirectory() ? splits.getPath() : null));
        if (!report.optBoolean("ok")) throw new IOException(report.optString("error", "this is not an APK Megler can read"));
        String pkg = report.optString("package");
        if (pkg.length() == 0 || pkg.indexOf('/') >= 0 || pkg.startsWith(".")) throw new IOException("the APK names no package");
        byte[] icon = Native.apkIcon(apk.getPath(), splits.isDirectory() ? splits.getPath() : null);
        if (icon != null) Files.writeBytes(new File(staging, "icon.png"), icon);
        Files.writeText(new File(staging, "report.json"), report.toString());
        // The new version in place of the old: the app's code and splits replaced, its data and profile kept.
        File dir = appDir(pkg);
        dir.mkdirs();
        new File(dir, "base.apk").delete();
        Files.deleteTree(new File(dir, "splits"));
        for (String n : new String[] { "base.apk", "splits", "icon.png", "report.json" }) {
            File from = new File(staging, n);
            if (from.exists() && !from.renameTo(new File(dir, n))) throw new IOException("cannot move " + n + " into place");
        }
        Files.deleteTree(staging);
        writeLauncher();
        return pkg;
    }

    /** A ZIP of APKs rather than an APK: it has no AndroidManifest.xml of its own, and .apk files. */
    private static boolean isBundle(File f) {
        try {
            ZipFile z = new ZipFile(f);
            try {
                if (z.getEntry("AndroidManifest.xml") != null) return false;
                return z.getEntry("base.apk") != null || z.getEntry("manifest.json") != null || z.getEntry("info.json") != null;
            } finally {
                z.close();
            }
        } catch (IOException e) {
            return false;
        }
    }

    void remove(String pkg) {
        Files.deleteTree(appDir(pkg));
        writeLauncher();
    }

    /** Clears an app's own files, keeping the app and its profile. */
    void clearData(String pkg) { Files.deleteTree(new File(appDir(pkg), "data")); }

    /** apps.txt and the icons, for an app that lists the others (megler_run_config.apps_dir). */
    void writeLauncher() {
        File dir = launcherDir();
        dir.mkdirs();
        StringBuilder b = new StringBuilder();
        for (App a : apps()) {
            b.append(a.pkg).append('\t').append(a.activity).append('\t').append(a.label.replace('\t', ' ')).append('\t')
             .append(a.versionName.replace('\t', ' ')).append('\t').append(a.versionCode).append('\n');
            File icon = a.icon();
            if (icon.isFile()) {
                try {
                    InputStream in = new FileInputStream(icon);
                    try { Files.copyTo(in, new File(dir, a.pkg + ".png")); } finally { in.close(); }
                } catch (IOException ignored) {
                }
            }
        }
        try {
            Files.writeText(new File(dir, "apps.txt"), b.toString());
        } catch (IOException ignored) {
        }
    }

    // ------------------------------------------------------------- root

    /*
     * The Android root comes in Megler's own APK, as assets/root/ (tools/build-android-apk.sh), and is unpacked from it into
     * files/root at the first start and after an update that brings another root: the core opens its files by their paths.
     * assets/root/megler-root.txt says which root it is (its ABI and a digest of its files); the unpacked root keeps a copy.
     */
    private static final String ROOT_ASSETS = "assets/root/";
    private static final String ROOT_STAMP = "megler-root.txt";

    /** What unpackRoot and installBundled have done so far, for a dialog: what (null: the root), and how far of how much. */
    interface Progress {
        void at(String what, int done, int total);
    }

    private File apkFile() { return new File(context.getApplicationInfo().sourceDir); }

    /** The stamp of the root this APK carries; null where it carries none. */
    String bundledRootStamp() {
        ZipFile z = null;
        try {
            z = new ZipFile(apkFile());
            ZipEntry e = z.getEntry(ROOT_ASSETS + ROOT_STAMP);
            if (e == null) return null;
            InputStream in = z.getInputStream(e);
            try {
                return new String(Files.readAll(in), "UTF-8");
            } finally {
                in.close();
            }
        } catch (IOException e) {
            return null;
        } finally {
            if (z != null) try { z.close(); } catch (IOException ignored) {}
        }
    }

    /** Whether the root in files/root is the one this APK carries (or, where it carries none, whether there is one). */
    boolean rootCurrent() {
        String want = bundledRootStamp();
        if (want == null) return hasRoot();
        return hasRoot() && want.equals(Files.readText(new File(rootDir(), ROOT_STAMP)));
    }

    /** Unpacks the APK's root into files/root, in place of what was there. Long: some thousands of files. */
    int unpackRoot(Progress progress) throws IOException {
        File staging = new File(files, "root.new");
        Files.deleteTree(staging);
        staging.mkdirs();
        String base = staging.getCanonicalPath() + File.separator;
        ZipFile z = new ZipFile(apkFile());
        int n = 0;
        try {
            List<ZipEntry> entries = new ArrayList<ZipEntry>();
            for (Enumeration<? extends ZipEntry> en = z.entries(); en.hasMoreElements();) {
                ZipEntry e = en.nextElement();
                if (!e.isDirectory() && e.getName().startsWith(ROOT_ASSETS)) entries.add(e);
            }
            if (entries.isEmpty()) throw new IOException("this APK carries no Android root");
            for (ZipEntry e : entries) {
                File f = new File(staging, e.getName().substring(ROOT_ASSETS.length()));
                if (!f.getCanonicalPath().startsWith(base)) continue;
                InputStream in = z.getInputStream(e);
                try {
                    Files.copyTo(in, f);
                } finally {
                    in.close();
                }
                n++;
                if (progress != null && (n % 25 == 0 || n == entries.size())) progress.at(null, n, entries.size());
            }
        } finally {
            z.close();
        }
        if (!new File(staging, "framework").isDirectory()) {
            Files.deleteTree(staging);
            throw new IOException("the APK's root has no framework/");
        }
        Files.deleteTree(rootDir());
        if (!staging.renameTo(rootDir())) throw new IOException("cannot move the root into place");
        return n;
    }

    // ------------------------------------------------- what Megler's APK brings

    /*
     * Google's apps and Android's own Settings come in Megler's APK as they come in Megler's Windows package
     * (tools/build-android-apk.sh, assets/bundled/; app/Megler/shell/BundledApks.cpp, ui/AndroidSettings.cpp there):
     *
     *   services/gsf/GoogleServicesFramework.apk  Google Services Framework, for every app (megler_run_config.gsf_apk_path):
     *                                             files/services/gsf, not an app of the library (it has no activity)
     *   services/microg/GmsCore.apk               microG's Google Play services, for the apps set to them (Profile "gms"):
     *                                             files/services/microg
     *   apps/*.apk                                Google Play services, Google Play Store, Android's Settings and the demos:
     *                                             added to the library, once each
     *
     * bundled.txt keeps what was done, an entry and its CRC-32 a line: an app the user removes is not put back, until a
     * Megler brings another version of it; a service is copied again where Megler brings another.
     */
    private static final String BUNDLED = "assets/bundled/";

    File gsfApk() {
        File f = new File(files, "services/gsf/GoogleServicesFramework.apk");
        return f.isFile() ? f : null;
    }

    File microgApk() {
        File f = new File(files, "services/microg/GmsCore.apk");
        return f.isFile() ? f : null;
    }

    private File bundledStamp() { return new File(files, "bundled.txt"); }

    private java.util.Map<String, String> bundledDone() {
        java.util.Map<String, String> done = new java.util.HashMap<String, String>();
        for (String line : Files.readText(bundledStamp()).split("\n")) {
            int sp = line.lastIndexOf(' ');
            if (sp > 0) done.put(line.substring(0, sp), line.substring(sp + 1).trim());
        }
        return done;
    }

    /** The APKs Megler's APK brings that are not done here yet (their entries in it). */
    List<ZipEntry> bundledPending(ZipFile z) {
        java.util.Map<String, String> done = bundledDone();
        List<ZipEntry> out = new ArrayList<ZipEntry>();
        for (Enumeration<? extends ZipEntry> en = z.entries(); en.hasMoreElements();) {
            ZipEntry e = en.nextElement();
            String name = e.getName();
            if (e.isDirectory() || !name.startsWith(BUNDLED) || !name.endsWith(".apk")) continue;
            String rel = name.substring(BUNDLED.length());
            String crc = Long.toHexString(e.getCrc());
            if (crc.equals(done.get(rel)) && (!rel.startsWith("services/") || new File(files, rel).isFile())) continue;
            out.add(e);
        }
        // (Google Play services before the apps that want them, the services first of all.)
        Collections.sort(out, new Comparator<ZipEntry>() {
            @Override public int compare(ZipEntry a, ZipEntry b) { return rank(a.getName()) - rank(b.getName()); }
        });
        return out;
    }

    private static int rank(String entry) {
        if (entry.contains("/services/")) return 0;
        if (entry.endsWith("/PrebuiltGmsCore.apk")) return 1;
        if (entry.endsWith("/Phonesky.apk")) return 2;
        if (entry.endsWith("/AndroidSettings.apk")) return 3;
        return 4;
    }

    /** Whether Megler's APK brings anything not done here yet. */
    boolean bundledWanted() {
        ZipFile z = null;
        try {
            z = new ZipFile(apkFile());
            return !bundledPending(z).isEmpty();
        } catch (IOException e) {
            return false;
        } finally {
            if (z != null) try { z.close(); } catch (IOException ignored) {}
        }
    }

    /** What Megler's APK brings, put in place: the services copied, the apps added to the library. The names of what failed. */
    List<String> installBundled(Progress progress) throws IOException {
        List<String> failed = new ArrayList<String>();
        ZipFile z = new ZipFile(apkFile());
        try {
            List<ZipEntry> pending = bundledPending(z);
            int i = 0;
            for (ZipEntry e : pending) {
                String rel = e.getName().substring(BUNDLED.length());
                String crc = Long.toHexString(e.getCrc());
                String name = rel.substring(rel.lastIndexOf('/') + 1);
                if (progress != null) progress.at(name, ++i, pending.size());
                InputStream in = z.getInputStream(e);
                try {
                    if (rel.startsWith("services/")) {
                        File target = new File(files, rel), part = new File(files, rel + ".part");
                        Files.copyTo(in, part);
                        target.delete();
                        if (!part.renameTo(target)) throw new IOException("cannot move " + rel + " into place");
                    } else {
                        installApk(in);
                    }
                    bundledMark(rel, crc);
                } catch (IOException x) {
                    failed.add(name + ": " + x.getMessage());
                    android.util.Log.w("Megler", "bundled " + rel + ": " + x);
                } finally {
                    in.close();
                }
            }
        } finally {
            z.close();
        }
        return failed;
    }

    private void bundledMark(String rel, String crc) throws IOException {
        java.util.Map<String, String> done = bundledDone();
        done.put(rel, crc);
        StringBuilder b = new StringBuilder();
        for (java.util.Map.Entry<String, String> d : done.entrySet()) b.append(d.getKey()).append(' ').append(d.getValue()).append('\n');
        Files.writeText(bundledStamp(), b.toString());
    }

    // ------------------------------------------------------------ slots

    /**
     * The process slot an app runs in: the one it runs in already; else a slot with nothing running, the one used longest
     * ago; else the slot started longest ago, whose app is ended for this one (a process of this app's own may be killed).
     */
    int slotFor(String pkg) {
        int[] pids = new int[SLOTS];
        ActivityManager am = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        List<ActivityManager.RunningAppProcessInfo> procs = am.getRunningAppProcesses();
        String base = context.getPackageName() + ":app";
        if (procs != null) {
            for (ActivityManager.RunningAppProcessInfo p : procs) {
                if (!p.processName.startsWith(base)) continue;
                try {
                    int slot = Integer.parseInt(p.processName.substring(base.length()));
                    if (slot >= 0 && slot < SLOTS) pids[slot] = p.pid;
                } catch (NumberFormatException ignored) {
                }
            }
        }
        File slots = new File(files, "slots");
        slots.mkdirs();
        for (int i = 0; i < SLOTS; i++) {
            if (pids[i] != 0 && pkg.equals(Files.readText(new File(slots, String.valueOf(i))).trim())) return i;
        }
        int free = -1, oldest = 0;
        for (int i = 0; i < SLOTS; i++) {
            long when = new File(slots, String.valueOf(i)).lastModified();
            if (pids[i] == 0 && (free < 0 || when < new File(slots, String.valueOf(free)).lastModified())) free = i;
            if (when < new File(slots, String.valueOf(oldest)).lastModified()) oldest = i;
        }
        int slot = free;
        if (slot < 0) {
            slot = oldest;
            android.os.Process.killProcess(pids[slot]);
        }
        try {
            Files.writeText(new File(slots, String.valueOf(slot)), pkg);
        } catch (IOException ignored) {
        }
        return slot;
    }

    static Class<?> slotActivity(int slot) {
        switch (slot) {
            case 1: return PlayerActivity.Slot1.class;
            case 2: return PlayerActivity.Slot2.class;
            case 3: return PlayerActivity.Slot3.class;
            default: return PlayerActivity.Slot0.class;
        }
    }

    /** Starts an app in its slot's process, as a task of its own. */
    void launch(Context from, String pkg, String activity) {
        int slot = slotFor(pkg);
        Intent i = new Intent(from, slotActivity(slot));
        i.putExtra(PlayerActivity.EXTRA_PACKAGE, pkg);
        if (activity != null) i.putExtra(PlayerActivity.EXTRA_ACTIVITY, activity);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        from.startActivity(i);
    }

    static JSONObject json(String s) {
        try {
            return s == null ? new JSONObject() : new JSONObject(s);
        } catch (Exception e) {
            return new JSONObject();
        }
    }
}
