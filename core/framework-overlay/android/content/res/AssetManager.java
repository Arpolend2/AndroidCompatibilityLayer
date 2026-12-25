// Overlay of core/framework/src/android/content/res/AssetManager.java (tools/build-framework.sh).
// It differs in shared libraries: addAssetPathAsSharedLibrary, addAssetPath, getAssignedPackageIdentifiers, getApkPaths
// and findCookieForPath answer, where the original's were signatures answering 0 or null; and open, openFd, openNonAsset,
// openNonAssetFd and list look in such a library's APK too, after the app's own. openXmlResourceParser reads a compiled
// XML file of the cookie's APK, where the original's answered null.
//
// Why. Android's WebView is an APK of its own whose code runs in the app (android.webkit.WebViewFactory loads it), and its
// resources and assets are added to the app's AssetManager as a shared library: WebViewFactory and
// WebViewDelegate.addWebViewAssetPath call addAssetPathAsSharedLibrary with the WebView APK's path, the WebView's code asks
// getAssignedPackageIdentifiers for the package id its resources were given (WebViewDelegate.getPackageId) and renumbers
// its R class to it, and Chromium maps icudtl.dat, its .pak files and V8's snapshot out of the WebView APK with
// openNonAssetFd on the app's AssetManager (org.chromium.base.ApkAssets). With the original's every one of those failed.
//
// How. A library's APK is opened by the core beside the app's (megler.Native.addApk: its number among the APKs the core
// reads, as the framework-res's is 1), its resources.arsc is read by Resources.meglerAddLibrary, which gives its package the
// next free package id from 0x02 up, as Android's AssetManager2 does, and its files are read through the same calls as the
// app's own. There is one AssetManager's worth of APKs for the process, as there is one app: the list is static. A cookie is
// 1 for the app's APK and 2 on for the libraries, in the order they were added.
//
// And one of the platform's own resources alone (meglerForPlatform), for Resources.meglerPlatform: its Resources have no app
// package, and it names the platform's package alone.
//
// And another package's with its splits (meglerForPackage with splits: Google Play services as Play Store installs them, a
// base and splits of the phone's density and languages), as Android's AssetManager has an installed app's base and splits:
// their tables are one package's (Resources.meglerPackageTable), and a file the base has not is looked for in each split in
// turn. With the base alone, a resource whose every value is a density's (the Google logo of Google Play services' account
// screens) was not there, and "Manage your Google Account" ended Play Store (0.1.0.685). Everything else is the original's.
package android.content.res;

import java.io.*;

/** The APK's assets/ folder, read through Megler (the APK is a zip Megler already has open); and shared libraries' APKs beside it. */
public final class AssetManager implements AutoCloseable {
    public static final int ACCESS_UNKNOWN = 0, ACCESS_RANDOM = 1, ACCESS_STREAMING = 2, ACCESS_BUFFER = 3;
    private Library mPackage;
    public AssetManager() {}
    /** A package with its own 0x7f resources, not a shared resource library. */
    public static AssetManager meglerForPackage(String path, String name) { return meglerForPackage(path, name, null); }
    /**
     * A package with its own 0x7f resources and its splits, as Android has an installed app in several APKs (see the top of
     * the file); a split that cannot be read is said in the log and left out.
     */
    public static AssetManager meglerForPackage(String path, String name, String[] splits) {
        int apk = megler.Native.addApk(path);
        if (apk < 0) throw new IllegalArgumentException("Cannot open package " + path);
        AssetManager a = new AssetManager();
        a.mPackage = new Library(path, apk);
        a.mPackage.packageName = name;
        if (splits != null && splits.length > 0) {
            java.util.ArrayList<String> paths = new java.util.ArrayList<>();
            int[] apks = new int[splits.length];
            for (String s : splits) {
                int k = s == null ? -1 : megler.Native.addApk(s);
                if (k < 0) {
                    android.util.Log.w("AssetManager", "the split " + s + " of " + name + " cannot be read, and is left out (the log says why)");
                    continue;
                }
                apks[paths.size()] = k;
                paths.add(s);
            }
            a.mPackage.splitApks = java.util.Arrays.copyOf(apks, paths.size());
            a.mPackage.splitPaths = paths.toArray(new String[0]);
        }
        return a;
    }
    int meglerPackageApk() { return mPackage == null ? 0 : mPackage.apk; }
    /** The core's numbers of the package's splits (meglerForPackage), none for the app's own resources or a package in one APK. */
    int[] meglerPackageSplits() { return mPackage == null ? Library.NO_SPLITS : mPackage.splitApks; }
    /** The platform's own resources alone, no app package (Resources.meglerPlatform: getResourcesForApplication("android")). */
    private boolean mPlatformOnly;
    public static AssetManager meglerForPlatform() {
        AssetManager a = new AssetManager();
        a.mPlatformOnly = true;
        return a;
    }
    boolean meglerPlatformOnly() { return mPlatformOnly; }
    String meglerPackageName() { return mPackage == null ? megler.Native.packageName() : mPackage.packageName; }
    private InputStream packageFile(String name) throws IOException {
        byte[] b = mPackage.read(name);
        if (b == null) throw new FileNotFoundException(name);
        return new ByteArrayInputStream(b);
    }
    private static String norm(String p) { while (p.startsWith("/")) p = p.substring(1); while (p.startsWith("./")) p = p.substring(2); return p; }
    public InputStream open(String name) throws IOException { return open(name, ACCESS_STREAMING); }
    public InputStream open(String name, int mode) throws IOException {
        String n = norm(name);
        if (mPackage != null) return packageFile("assets/" + n);
        long len = megler.Native.assetLength(n);
        // a large asset stored uncompressed is read from the APK as it is consumed, not copied whole into memory (a game's
        // repacked data, hundreds of MB, unpacked through this stream on first launch)
        if (len > (8 << 20)) {
            long fdoff = megler.Native.assetFd(n);
            if (fdoff != -1) return new StoredAssetStream((int) (fdoff >>> 40), fdoff & 0xFFFFFFFFFFL, len);
        }
        // a large asset the APK deflates is inflated as it is consumed, not into one byte[] whole: WhatsApp opened five of
        // 20 MB as it started, and the arrays stayed, held through stale words of stacks
        if (len > (2 << 20)) {
            long[] d = megler.Native.assetDeflated(n);
            if (d != null) return new InflatedAssetStream((int) d[0], d[1], d[2], len);
        }
        byte[] b = megler.Native.readAsset(n);
        if (b == null) b = libraryFile("assets/" + n);
        if (b == null) throw new FileNotFoundException(name);
        return new ByteArrayInputStream(b);
    }
    public String[] list(String path) throws IOException {
        if (mPackage != null) {
            String prefix = "assets/" + norm(path);
            if (!prefix.endsWith("/")) prefix += "/";
            return mPackage.list(prefix).toArray(new String[0]);
        }
        String[] l = megler.Native.listAssets(norm(path));
        if (l == null) l = new String[0];
        synchronized (sLibs) {
            if (sLibs.isEmpty()) return l;
        }
        // a library's assets are listed too, each name once
        java.util.LinkedHashSet<String> all = new java.util.LinkedHashSet<>(java.util.Arrays.asList(l));
        String prefix = "assets/" + norm(path);
        if (!prefix.endsWith("/")) prefix += "/";
        for (Library lib : libraries()) all.addAll(lib.list(prefix));
        return all.toArray(new String[0]);
    }
    public AssetFileDescriptor openFd(String name) throws IOException { return fd(norm(name), name); }
    /** A file from the APK's root rather than assets/ (SoLoader reads lib/<abi>/*.so this way) */
    public AssetFileDescriptor openNonAssetFd(String name) throws IOException { return fd("/" + norm(name), name); }
    public AssetFileDescriptor openNonAssetFd(int cookie, String name) throws IOException {
        Library lib = mPackage != null ? mPackage : library(cookie);
        if (lib != null) {
            AssetFileDescriptor afd = lib.fd(norm(name));
            if (afd == null) throw new FileNotFoundException("This file can not be opened as a file descriptor; it is probably compressed: " + name);
            return afd;
        }
        return openNonAssetFd(name);
    }
    public InputStream openNonAsset(String name) throws IOException {
        if (mPackage != null) return packageFile(norm(name));
        byte[] b = megler.Native.readAsset("/" + norm(name));
        if (b == null) b = libraryFile(norm(name));
        if (b == null) throw new FileNotFoundException(name);
        return new ByteArrayInputStream(b);
    }
    public InputStream openNonAsset(int cookie, String name) throws IOException {
        Library lib = mPackage != null ? mPackage : library(cookie);
        if (lib != null) {
            byte[] b = lib.read(norm(name));
            if (b == null) throw new FileNotFoundException(name);
            return new ByteArrayInputStream(b);
        }
        return openNonAsset(name);
    }
    public InputStream openNonAsset(String name, int mode) throws IOException { return openNonAsset(name); }
    public InputStream openNonAsset(int cookie, String name, int mode) throws IOException { return openNonAsset(cookie, name); }
    private AssetFileDescriptor fd(String n, String name) throws IOException {
        if (mPackage != null) {
            AssetFileDescriptor afd = mPackage.fd(n.startsWith("/") ? n.substring(1) : "assets/" + n);
            if (afd == null) throw new FileNotFoundException(name);
            return afd;
        }
        long fdoff = megler.Native.assetFd(n);
        if (fdoff == -1) {
            // not the app's: a library's (n is "x" for assets/x, "/x" for x from the APK's root)
            String inApk = n.startsWith("/") ? n.substring(1) : "assets/" + n;
            for (Library lib : libraries()) {
                AssetFileDescriptor afd = lib.fd(inApk);
                if (afd != null) return afd;
            }
            throw new FileNotFoundException("This file can not be opened as a file descriptor; it is probably compressed: " + name);
        }
        long len = megler.Native.assetLength(n);
        return new AssetFileDescriptor(n, descriptor((int) (fdoff >>> 40)), fdoff & 0xFFFFFFFFFFL, len);
    }
    private static FileDescriptor descriptor(int number) {
        FileDescriptor fd = new FileDescriptor();
        try { java.lang.reflect.Field f = FileDescriptor.class.getDeclaredField("descriptor"); f.setAccessible(true); f.setInt(fd, number); } catch (Exception e) { }
        return fd;
    }
    public String[] getLocales() { return new String[] { "en-US" }; }

    /**
     * A compiled XML file of an APK, the cookie's: 1 the app's, 2 on a library's, any this package's own; with cookie 0 the
     * first APK that has it. Google Play services 26 adds each of its modules' APKs to an AssetManager of its own and reads
     * the module's AndroidManifest.xml so (whether the module's native libraries are to be extracted); this answered null,
     * and its Application ended with a NullPointerException as it was made.
     */
    public XmlResourceParser openXmlResourceParser(int cookie, String fileName) throws IOException {
        String n = norm(fileName);
        byte[] b;
        Library lib = mPackage != null ? mPackage : library(cookie);
        if (lib != null) b = lib.read(n);
        else if (cookie == 0 || cookie == 1) {
            b = megler.Native.readAsset("/" + n);
            if (b == null && cookie == 0) b = libraryFile(n);
        } else b = null;
        if (b == null) throw new FileNotFoundException("Asset XML file " + fileName + " does not exist");
        try {
            return new XmlBlock(b, fileName).newParser();
        } catch (org.xmlpull.v1.XmlPullParserException e) {
            throw new IOException("Asset XML file " + fileName + " is not compiled XML: " + e.getMessage());
        }
    }
    public XmlResourceParser openXmlResourceParser(int cookie, String fileName, boolean ignored) throws IOException { return openXmlResourceParser(cookie, fileName); }
    public XmlResourceParser openXmlResourceParser(String fileName) throws IOException { return openXmlResourceParser(0, fileName); }

    // ---- Megler: shared libraries (see the top of the file)

    /**
     * A shared library's APK, or another package's: where it is, the core's number for it, the package id its resources were
     * given (0: none), and a package's splits (meglerForPackage), whose files are looked for after the base's.
     */
    private static final class Library {
        static final int[] NO_SPLITS = new int[0];
        final String path;
        final int apk;
        int packageId;
        String packageName;
        int[] splitApks = NO_SPLITS;
        String[] splitPaths = new String[0];
        Library(String path, int apk) { this.path = path; this.apk = apk; }
        /** A file of the APK, else of the first of its splits that has it; null when none has. */
        byte[] read(String inApk) {
            byte[] b = megler.Native.readApkFile(apk, inApk);
            for (int i = 0; b == null && i < splitApks.length; i++) b = megler.Native.readApkFile(splitApks[i], inApk);
            return b;
        }
        /** A file of the APK (else of a split) as a descriptor and where it starts, or null when it is not there or is compressed. */
        AssetFileDescriptor fd(String inApk) {
            AssetFileDescriptor afd = fdIn(apk, inApk);
            for (int i = 0; afd == null && i < splitApks.length; i++) afd = fdIn(splitApks[i], inApk);
            return afd;
        }
        private static AssetFileDescriptor fdIn(int apk, String inApk) {
            long fdoff = megler.Native.apkFileFd(apk, inApk);
            if (fdoff == -1) return null;
            java.io.FileDescriptor fd = descriptor((int) (fdoff >>> 40));
            long offset = fdoff & 0xFFFFFFFFFFL;
            long length = offset == 0 ? megler.DescriptorStat.fileSize(fd) : -1;
            if (length < 0) length = megler.Native.apkFileLength(apk, inApk);
            return new AssetFileDescriptor(inApk, fd, offset, length);
        }
        java.util.List<String> list(String prefix) {
            String[] all = megler.Native.listApkFiles(apk, prefix);
            if (splitApks.length == 0) return all == null ? java.util.Collections.<String>emptyList() : java.util.Arrays.asList(all);
            // the base's, then what the splits have besides, each name once (as the app's own: Native.listAssets)
            java.util.LinkedHashSet<String> names = new java.util.LinkedHashSet<>();
            if (all != null) names.addAll(java.util.Arrays.asList(all));
            for (int s : splitApks) {
                String[] more = megler.Native.listApkFiles(s, prefix);
                if (more != null) names.addAll(java.util.Arrays.asList(more));
            }
            return new java.util.ArrayList<>(names);
        }
    }
    private static final java.util.ArrayList<Library> sLibs = new java.util.ArrayList<>();

    private static java.util.List<Library> libraries() { synchronized (sLibs) { return new java.util.ArrayList<>(sLibs); } }
    /** The library of a cookie: 2 is the first library, 1 the app's own APK (null here). */
    private static Library library(int cookie) { synchronized (sLibs) { return cookie >= 2 && cookie - 2 < sLibs.size() ? sLibs.get(cookie - 2) : null; } }
    private static byte[] libraryFile(String inApk) {
        for (Library lib : libraries()) {
            byte[] b = megler.Native.readApkFile(lib.apk, inApk);
            if (b != null) return b;
        }
        return null;
    }

    /**
     * Adds an APK whose resources are a shared library (package id 0 in its table, given an id here) and whose files join the
     * app's: Android's WebView APK. Its cookie, or 0 when it cannot be read. Adding the same path again gives the same cookie.
     */
    public int addAssetPathAsSharedLibrary(String path) {
        if (path == null) return 0;
        synchronized (sLibs) {
            for (int i = 0; i < sLibs.size(); i++) if (sLibs.get(i).path.equals(path)) return i + 2;
            int apk = megler.Native.addApk(path);
            if (apk < 0) {
                android.util.Log.w("AssetManager", "cannot add " + path + ": it cannot be read, or there is no room for it (the log says which)");
                return 0;
            }
            Library lib = new Library(path, apk);
            sLibs.add(lib);
            int[] id = new int[1];
            String[] name = new String[1];
            Resources.meglerAddLibrary(apk, id, name);
            lib.packageId = id[0];
            lib.packageName = name[0];
            android.util.Log.i("AssetManager", "added " + path + (lib.packageId != 0 ? ": package " + lib.packageName + " as 0x" + Integer.toHexString(lib.packageId) : ": no resources"));
            return sLibs.size() + 1;
        }
    }
    /** The app's own APK is cookie 1; any other is added as above (the only kind an app adds is a library's). */
    public int addAssetPath(String path) {
        if (path == null) return 0;
        if (path.equals(megler.Native.apkPath())) return 1;
        return addAssetPathAsSharedLibrary(path);
    }
    public int addOverlayPath(String path) { return 0; }
    /** Package id to package name of every package the resources have: the platform's, the app's, and each library's. */
    public android.util.SparseArray<String> getAssignedPackageIdentifiers() { return getAssignedPackageIdentifiers(true, true); }
    public android.util.SparseArray<String> getAssignedPackageIdentifiers(boolean includeOverlays, boolean includeLoaders) {
        android.util.SparseArray<String> ids = new android.util.SparseArray<>();
        ids.put(0x01, "android");
        if (mPlatformOnly) return ids;
        ids.put(0x7f, meglerPackageName());
        if (mPackage != null) return ids;
        for (Library lib : libraries()) if (lib.packageId != 0) ids.put(lib.packageId, lib.packageName);
        return ids;
    }
    public String[] getApkPaths() {
        if (mPackage != null) {
            String[] paths = new String[1 + mPackage.splitPaths.length];
            paths[0] = mPackage.path;
            System.arraycopy(mPackage.splitPaths, 0, paths, 1, mPackage.splitPaths.length);
            return paths;
        }
        java.util.List<Library> libs = libraries();
        String[] paths = new String[1 + libs.size()];
        paths[0] = megler.Native.apkPath();
        for (int i = 0; i < libs.size(); i++) paths[i + 1] = libs.get(i).path;
        return paths;
    }
    public int findCookieForPath(String path) {
        if (mPackage != null) {
            if (mPackage.path.equals(path)) return 1;
            for (int i = 0; i < mPackage.splitPaths.length; i++) if (mPackage.splitPaths[i].equals(path)) return i + 2;
            return 0;
        }
        if (path == null) return 0;
        if (path.equals(megler.Native.apkPath())) return 1;
        synchronized (sLibs) { for (int i = 0; i < sLibs.size(); i++) if (sLibs.get(i).path.equals(path)) return i + 2; }
        return 0;
    }

    /** An uncompressed asset read in place from the APK through its own descriptor. */
    private static final class StoredAssetStream extends AssetInputStream {
        private final FileInputStream file;
        private final java.nio.channels.FileChannel ch;
        private final long start, len;
        private long pos, mark;
        StoredAssetStream(int fdNum, long start, long len) {
            file = new FileInputStream(descriptor(fdNum)); ch = file.getChannel();
            this.start = start; this.len = len;
        }
        @Override public int read() throws IOException { byte[] one = new byte[1]; return read(one, 0, 1) == 1 ? one[0] & 0xff : -1; }
        @Override public int read(byte[] b, int off, int n) throws IOException {
            if (n == 0) return 0;
            if (pos >= len) return -1;
            if (n > len - pos) n = (int) (len - pos);
            int r = ch.read(java.nio.ByteBuffer.wrap(b, off, n), start + pos);
            if (r <= 0) return -1;
            pos += r;
            return r;
        }
        @Override public long skip(long n) { if (n <= 0) return 0; if (n > len - pos) n = len - pos; pos += n; return n; }
        @Override public int available() { long a = len - pos; return a > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) a; }
        @Override public boolean markSupported() { return true; }
        @Override public void mark(int limit) { mark = pos; }
        @Override public void reset() { pos = mark; }
        @Override public void close() throws IOException { file.close(); }
        void rewind() { pos = 0; mark = 0; }
    }
    /** An asset the APK deflates, inflated from the APK as it is read (the deflated bytes a StoredAssetStream of them). */
    private static final class InflatedAssetStream extends AssetInputStream {
        private final StoredAssetStream raw;
        private final long size;
        private Inflating in;
        private long pos, mark;
        InflatedAssetStream(int fdNum, long start, long deflated, long size) {
            raw = new StoredAssetStream(fdNum, start, deflated);
            this.size = size;
            restart();
        }
        private void restart() {
            if (in != null) in.end();
            raw.rewind();
            in = new Inflating(raw);
            pos = 0;
        }
        @Override public int read() throws IOException { int b = in.read(); if (b >= 0) pos++; return b; }
        @Override public int read(byte[] b, int off, int n) throws IOException { int r = in.read(b, off, n); if (r > 0) pos += r; return r; }
        @Override public long skip(long n) throws IOException { long s = in.skip(n); if (s > 0) pos += s; return s; }
        @Override public int available() { long a = size - pos; return a <= 0 ? 0 : a > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) a; }
        @Override public boolean markSupported() { return true; }
        @Override public void mark(int limit) { mark = pos; }
        /* Back to the mark: inflated again from the start, as a deflated stream can only be read forwards. */
        @Override public void reset() throws IOException {
            long to = mark;
            restart();
            while (pos < to) { long s = skip(to - pos); if (s <= 0) break; }
        }
        @Override public void close() throws IOException { in.end(); raw.close(); }
        /* Raw deflate (no zlib header), with the one byte past the end that java.util.zip.Inflater wants then, as ZipFile gives it. */
        private static final class Inflating extends java.util.zip.InflaterInputStream {
            private boolean eof;
            Inflating(java.io.InputStream src) { super(src, new java.util.zip.Inflater(true), 65536); }
            @Override protected void fill() throws IOException {
                if (eof) throw new java.io.EOFException("an asset's deflated bytes ended early");
                len = in.read(buf, 0, buf.length);
                if (len == -1) { buf[0] = 0; len = 1; eof = true; }
                inf.setInput(buf, 0, len);
            }
            void end() { inf.end(); }
        }
    }
    public void close() {}
    // ---- generated by tools/compat/genstubs.py: signatures only
    public static abstract class AssetInputStream extends java.io.InputStream {
        protected AssetInputStream() { super(); }
        // ---- generated by tools/compat/fillmembers.py (AssetInputStream): the platform's members this class does not write (signatures only)
        public int getAssetInt() { return 0; }
        public long getNativeAsset() { return 0L; }
        // ---- end of generated members (AssetInputStream)
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int COOKIE_UNKNOWN = -1;
    public static java.lang.String FRAMEWORK_APK_PATH;
    public static void createSystemAssetsInZygoteLocked(boolean p0, java.lang.String p1) {}
    public static java.lang.String getAssetAllocations() { return null; }
    public static int getGlobalAssetCount() { return 0; }
    public static int getGlobalAssetManagerCount() { return 0; }
    public static android.content.res.AssetManager getSystem() { return null; }
    public void addApkKeys(java.util.List p0, boolean p1) {}
    public boolean containsAllocatedTable() { return false; }
    public android.content.res.ApkAssets[] getApkAssets() { return (android.content.res.ApkAssets[]) megler.Fill.get(meglerFill, "ApkAssets"); }
    public java.lang.String getLastResourceResolution() { return null; }
    public java.util.List getLoaders() { return new java.util.ArrayList(); }
    public java.lang.String[] getNonSystemLocales() { return null; }
    public java.util.Map getOverlayableMap(java.lang.String p0) { return new java.util.HashMap(); }
    public java.lang.String getOverlayablesToString(java.lang.String p0) { return null; }
    public boolean isUpToDate() { return false; }
    public void setApkAssets(android.content.res.ApkAssets[] p0, boolean p1) {}
    public void setConfiguration(int p0, int p1, java.lang.String p2, java.lang.String[] p3, int p4, int p5, int p6, int p7, int p8, int p9, int p10, int p11, int p12, int p13, int p14, int p15, int p16, int p17, int p18, int p19) {}
    public void setOverlayConstraints(int p0, int p1) {}
    public void setResourceResolutionLoggingEnabled(boolean p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public Builder() {}
        public android.content.res.AssetManager.Builder addApkAssets(android.content.res.ApkAssets p0) { return this; }
        public android.content.res.AssetManager.Builder addLoader(android.content.res.loader.ResourcesLoader p0) { return this; }
        public android.content.res.AssetManager build() { return null; }
        public android.content.res.AssetManager.Builder setNoInit() { return this; }
    }
    // ---- end of generated nested classes
}
