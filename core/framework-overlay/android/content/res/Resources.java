// Overlay of core/framework/src/android/content/res/Resources.java (tools/build-framework.sh).
// It differs in these things. The class Bag (a style's items): put and indexOf find a key by hashing. And the configuration
// resources are chosen for (ResourcesImpl.updateCfg, the original's updateCfg): the API level of the platform's own resources
// (PLATFORM_RESOURCES_SDK), not Build.VERSION.SDK_INT.
// And a theme attribute whose value names an attribute that names another, with no end -- a style's item that names
// itself, as Android's TextAppearance does with textColorHighlight -- is not there: resolveAttribute says false, as
// AssetManager2's Theme::GetAttribute gives up after twenty steps, and obtainStyledAttributes leaves out such a value of the
// theme's own. One that the XML or a style gives and the theme does not resolve stays the attribute it names
// (TYPE_ATTRIBUTE), as AttributeResolution leaves it -- BiP reads its colours so from a style in its activity's theme and
// resolves them in the style's own -- and TypedArray's getters give their default for it where Android's throw: GeckoView's
// getSystemColors (Firefox 152) applies android.R.style.TextAppearance to a theme and asks its colours, and Gecko ended on the
// Java exception when getColor threw (MOZ_CRASH(JNI exception)). Everything else is the original's, unchanged, and so are a
// bag's contents and their order.
//
// Why the second. The framework says it is Android 14 (SDK_INT 34); the platform's resources here are Android 9's
// framework-res.apk, because libcore is Android 9's (tools/dvm-android-root.sh). An app's resources qualified -v29 to -v34 are
// written against the platform resources of those versions: Material 3 keeps its dynamic colours in color-v31 and values-v31,
// where they refer to @android:color/system_neutral2_700 and its like by number. Android 9 has no such resources, and has
// private ones of its own under the same numbers: 0x01060064, a system colour in Android 12, is the selector
// control_checkable_material in Android 9, which asks the theme for a colour, which a -v31 theme answers with a colour that
// refers to 0x01060064. Device Info's first layout with a MaterialCardView recursed 6095 frames deep through that circle
// and ended the app. On a phone that really has Android 9, -v31 resources are never chosen; choosing as that phone does is
// the only choice that fits the resources that are here. (The app's Java still sees SDK_INT 34.) An app's resource that has
// no choice of that level at all (font-v29, values-v31 alone) is taken from the newest up to 34 instead (ResTable.find), the
// app having asked for it because SDK_INT said so. But an app's layouts, menus and
// XML documents are chosen for 34, as Android 14 chooses them (ResTable.find): the app's code, told 34, looks in them for
// the views, items and keys that level's choice has, and the Settings library's main switch bar ended Google Play
// services' Location accuracy screen when a frame of its -v31 layout was not there.
//
// Why. The original's Bag.put walks the whole bag for the key before adding it, and a style's bag is built by putting the
// parent's items in one by one and then its own; indexOf walks it again for every attribute a view asks of its style. A
// theme has some nine hundred items and half a dozen ancestors, so a theme cost millions of comparisons: Bag.put alone
// was 2.4 of the 6.3 million bytecode instructions of an app's start, and 2.1 of the 5.5 million of its first dialog
// (docs/JAVA.md, "What an AlertDialog cost").
//
// And shared libraries: the resources of an APK added with AssetManager.addAssetPathAsSharedLibrary -- Android's WebView --
// are a table of their own (meglerAddLibrary), whose package is given the next package id from 0x02, as Android's
// AssetManager2 gives a dynamic package; an id of that package is looked up there (table), its files are read out of that
// APK (apkOf), and getIdentifier finds its names when asked for that package. The original knew two tables, the app's and
// the platform's, and every id that was not the platform's went to the app's.
//
// And Android 12's system colours (android.R.color.system_*, 0x0106001d to 0x010600d1: megler.MaterialYouColors), which Android 9's
// resources do not have: Material 3 asks for them by number once SDK_INT is 31 or more, and Android 9 has colours of its own
// under most of those numbers and nothing under some. getColor, getColorStateList, getValue and so getDrawable give Material
// You's colours when the app's code asks (by Context.getColor, ContextCompat and AndroidX's ResourcesCompat, Compose's
// colorResource and dynamic colour schemes), getResourceEntryName their names, and getIdentifier finds them by name; an
// app's styles, values and XML that name one (a layout's attribute, a colour state list's item: XmlBlock.Parser's
// meglerPlatform) mean that colour; when a reference of the platform's own resources is being resolved (a theme's
// attribute, an XML of the platform's: TypedArray, megler.ResInflate), the number means what Android 9's resources mean by
// it, as before. And a lookup of the platform's gets one where Android 9 has nothing under such a number at all: Aurora
// Store's first screen ended on "Resource ID #0x1060091", which is a watch's colour in Android 9.
//
// And the platform's preloaded drawables, sPreloadedDrawables (one LongSparseArray per layout direction) and
// sPreloadedColorDrawables, which Android 7 to 9 keep in ResourcesImpl and look in before a drawable's file is read, by the
// key Android makes of the value: its asset cookie in the high word and its data (a string's index in the pool) in the low.
// Nothing is preloaded here, so they start empty; but apps put arrays of their own in by reflection, taking ResourcesImpl's
// field (Resources's where there is no ResourcesImpl). Instagram swaps each for a LongSparseArray that answers its vector
// icons, whose values ("I1801B8") are no file: without the field it said "Could not enable custom drawable support" and
// ended in its main activity's layout with "File I1801B8 not found". They are ResourcesImpl's now, as on Android 7 to 9.
//
// And what Resources are made of -- the AssetManager, the configuration and metrics and the configuration chosen for, the app
// package's table, the loaders, the caches -- is a ResourcesImpl of its own (mResourcesImpl), as on Android 7 and later, which
// getImpl gives and setImpl replaces; Resources(ClassLoader) makes Resources with none until setImpl. Every lookup goes
// through it, and Resources given the same implementation answer alike; the themes made of them are rebased onto the one
// setImpl gives (Theme.rebase applies their styles again). Apps make Resources of their own over the platform's so, by
// reflection: Tuya Smart's dynamic strings ended the app at its first activity on "NoSuchMethodException: getImpl []".
// (ResourcesImpl.java says more.)
//
// Android framework and application theme resources, including colorAccent, are resolved as authored; the shell's accent
// is not substituted into Android widgets' themes.
//
// And the platform's Theme.DeviceDefault.Settings by night (nightSettings): dark, as Android 10 and later define it in their
// values-night -- Theme.DeviceDefault with the Settings' dark colours (primary_dark_device_default_settings, Android 9 has it
// too) -- where Android 9's resources have it light alone. Android's own Settings (AOSP 9), which Megler carries, is of that
// theme (its Theme.SettingsBase): the night mode chosen in it (Developer options > Night mode, Display > Device theme) turned
// every app of Megler's dark but Settings itself. Megler tells apps it is Android 14, whose Settings theme follows the night.
//
// And the tables (tableOf): a resources.arsc that its APK stores rather than deflates -- as an app built for Android 11 or
// later must -- is read where it lies in the APK, through a buffer over the file (megler.Native.mapApkFile), not copied into
// the heap. Spotify's is 49.8 MB: read, it was a fifth of the heap on a Lumia 650, and the collector, keeping within what the
// phone had free, ran every second or two (package 664).
//
// And another package's splits (megler.MicroG: Google Play services as Play Store installs them, a base and splits of the
// phone's density and languages): their tables are merged into the package's (meglerPackageTable), as an app's own splits'
// are into the app's, and a file the base has not is read from the split that has it (meglerFile). Google Play services'
// account screens' Google logo has values of densities alone (four densities' PNGs, a vector of anydpi), in the density's
// split, and an app that hosted them looked it up in the base's table: "Manage your Google Account" ended Play Store on
// "Resource ID #0x7f0804bc" (0.1.0.685, a Lumia 650).
//
// And the screen's changes (megler.Screen: the shell resized or turned the app's surface): every Resources the app has --
// its own, the system's, those of configuration contexts and of the packages it hosts -- is known (sAll) and takes the
// screen's new orientation, sizes, layout and density, and DisplayMetrics of the new size, as Android's ResourcesManager
// applies a new configuration to all of an app's resources (meglerScreenChanged). And the sizes the app's resources are made
// for (w600dp, h480dp, sw720dp, the screen layout's size and length), which Android's SizeConfigurationBuckets keeps for
// deciding whether a change of size relaunches an activity (meglerSizeBuckets); getSizeConfigurations says them too.
//
// And resources loaders (Android 11's addLoaders, removeLoaders, clearLoaders, getLoaders; android.content.res.loader): the
// resources of a loader's providers -- APKs, each a package of its own (meglerLoaderTable) -- come before these Resources'
// own, the last loader added first and in it the last provider: an id one of them has is its value and its file, and its
// names are found by getIdentifier. Only the Resources a loader is added to have it. And the platform's own resources
// (meglerPlatform: PackageManager.getResourcesForApplication("android")) are a Resources of their own, with no app package:
// an id of 0x7f is not found there unless a loader has it. Google Play services' DynamiteLoader makes a module's resources
// so on Android 11 and later -- the platform's, and a loader of the module's APK -- and the stubs kept nothing, while
// getResourcesForApplication("android") gave the app's own Resources: the Google Maps module's 0x7f ids were looked up in
// the app's table, its textures were not there, and the map's GL thread ended on a null Bitmap (Transit, 0.1.0.671).
package android.content.res;

import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import java.io.ByteArrayInputStream;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Iterator;
import java.util.LinkedHashMap;

/**
 * The app's resources: its resources.arsc and the platform's (framework-res, package 0x01), looked up for the device's configuration.
 * Files (layouts, drawables, raw) are read out of the APK they belong to. Drawable and colour inflation is in megler.ResInflate.
 */
public class Resources {
    public static final int ID_NULL = 0;
    public static class NotFoundException extends RuntimeException {
        public NotFoundException() {} public NotFoundException(String s) { super(s); } public NotFoundException(String s, Exception e) { super(s, e); }
    }

    // ---- the tables, shared by every Resources of the app
    static ResTable sApp, sFramework;
    static final Object sLock = new Object();
    /*
     * (Read without sLock once made: getSystem. A thread reading another package's table or a library's held sLock for
     * seconds on a Lumia 650, and TikTok Lite's main thread waited there for the system's Resources, made long before: 27
     * percent of its first ten seconds, 0.1.0.677.)
     */
    private static volatile Resources sSystem;
    private static final int XML_CACHE_LIMIT = 2 * 1024 * 1024;
    private static int sXmlCacheBytes;
    private static long sXmlCacheGeneration;
    private static boolean sXmlCacheHitReported;
    private Boolean mDefaultXmlReader;
    private static final LinkedHashMap<String, XmlBlock> sXmlCache =
            new LinkedHashMap<String, XmlBlock>(16, 0.75f, true);

    static void clearXmlBlocks() {
        synchronized (sXmlCache) {
            sXmlCache.clear();
            sXmlCacheBytes = 0;
            sXmlCacheGeneration++;
        }
    }

    private static long xmlCacheCost(XmlBlock block) {
        // Budget for the bytes, UTF-16 text, resource map and decoded string objects.
        return 3L * block.b.capacity() + 4L * block.resMap.length +
                (block.strings == null ? 0 : 64L * block.strings.size());
    }

    private static XmlBlock apkXmlBlock(int apk, String path) throws org.xmlpull.v1.XmlPullParserException {
        String key = apk + "\n" + path;
        long generation;
        synchronized (sXmlCache) {
            XmlBlock existing = sXmlCache.get(key);
            if (existing != null) {
                if (!sXmlCacheHitReported) {
                    sXmlCacheHitReported = true;
                    android.util.Log.i("MeglerResources", "ACL resources: XML cache hit");
                }
                return existing;
            }
            generation = sXmlCacheGeneration;
        }
        byte[] data = megler.Native.readApkFile(apk, path);
        if (data == null) return null;
        XmlBlock block = new XmlBlock(data, path);
        long cost = xmlCacheCost(block);
        if (cost > XML_CACHE_LIMIT) return block;
        synchronized (sXmlCache) {
            if (generation != sXmlCacheGeneration) return block;
            XmlBlock existing = sXmlCache.get(key);
            if (existing != null) return existing;
            sXmlCache.put(key, block);
            sXmlCacheBytes += (int) cost;
            Iterator<XmlBlock> entries = sXmlCache.values().iterator();
            while (sXmlCacheBytes > XML_CACHE_LIMIT || sXmlCache.size() > 128) {
                sXmlCacheBytes -= (int) xmlCacheCost(entries.next());
                entries.remove();
            }
        }
        return block;
    }

    private boolean usesApkXmlReader() {
        if (getClass() == Resources.class) return true;
        if (mDefaultXmlReader == null) {
            try {
                mDefaultXmlReader = getClass().getMethod("meglerFile", String.class, int.class)
                        .getDeclaringClass() == Resources.class;
            } catch (NoSuchMethodException | SecurityException inaccessible) {
                return false;
            }
        }
        return mDefaultXmlReader;
    }

    /**
     * What these Resources are made of: the AssetManager, the configuration and metrics, the tables, the loaders and the caches
     * (see the top of the file). Android's field, which apps also reach by reflection; null until setImpl for Resources made with
     * Resources(ClassLoader), as on Android.
     */
    private ResourcesImpl mResourcesImpl;
    /** The themes made of these Resources (newTheme), which setImpl rebases onto the implementation it gives, as Android's mThemeRefs. */
    private final java.util.ArrayList<java.lang.ref.WeakReference<Theme>> mThemeRefs = new java.util.ArrayList<>();
    /** The class loader for the app's classes, as Android's Resources keeps it (apps' own Resources subclasses set it by reflection). */
    private ClassLoader mClassLoader = Resources.class.getClassLoader();
    public ClassLoader getClassLoader() { return mClassLoader; }

    public Resources(AssetManager a) { this(a, null, null); }
    public Resources(AssetManager a, DisplayMetrics m, Configuration c) {
        /* a configuration given here overrides the device's only where it says something (Android's updateFrom) */
        setImpl(new ResourcesImpl(a, m, c, new android.view.DisplayAdjustments()));
    }
    /**
     * Android's hidden constructor (7 and later): Resources with no implementation until setImpl gives them one -- an app's own
     * Resources over the implementation of others, answering some lookups itself. The class loader is the one given, else the
     * system's, as on Android.
     */
    public Resources(ClassLoader classLoader) {
        mClassLoader = classLoader != null ? classLoader : ClassLoader.getSystemClassLoader();
    }
    /** The implementation these Resources are made of (Android's hidden getImpl). */
    public ResourcesImpl getImpl() { return mResourcesImpl; }
    /**
     * These Resources made of another implementation (Android's hidden setImpl): its assets, configuration, metrics, tables,
     * loaders and caches. The themes made of them are rebased onto it, as Android rebases them.
     */
    public void setImpl(ResourcesImpl impl) {
        if (impl == mResourcesImpl) return;
        mResourcesImpl = impl;
        java.util.ArrayList<Theme> themes = new java.util.ArrayList<>();
        synchronized (mThemeRefs) {
            for (java.util.Iterator<java.lang.ref.WeakReference<Theme>> i = mThemeRefs.iterator(); i.hasNext();) {
                Theme t = i.next().get();
                if (t == null) i.remove();
                else themes.add(t);
            }
        }
        for (Theme t : themes) t.rebase();
    }
    /** The adjustments of the display these Resources are for (Android's hidden getDisplayAdjustments). */
    public android.view.DisplayAdjustments getDisplayAdjustments() { return mResourcesImpl.getDisplayAdjustments(); }

    // ---- Megler: the screen's changes (see the top of the file)
    /**
     * The screen was resized or turned: every implementation of resources there is takes `screen` (a configuration of the
     * screen's fields alone, the others undefined) and the metrics of the new size (ResourcesImpl.meglerScreenChanged).
     */
    public static void meglerScreenChanged(Configuration screen, DisplayMetrics m) { ResourcesImpl.meglerScreenChanged(screen, m); }
    private static int[][] sBuckets;
    /**
     * The sizes the app's resources are made for, as Android's SizeConfigurationBuckets keeps them: the widths (w<N>dp), the
     * heights (h<N>dp) and the smallest widths (sw<N>dp) its configurations name, each sorted, and whether any names a screen
     * layout size (small, large...) or length (long, notlong) -- { widths, heights, smallest, { size, long } }.
     */
    public static int[][] meglerSizeBuckets() {
        synchronized (sLock) {
            loadTables();
            if (sBuckets == null) sBuckets = sApp.meglerSizeBuckets();
            return sBuckets;
        }
    }
    /*
     * Another package's table (Google Play services', its framework's: megler.MicroG, megler.Gsf), read once for each of
     * the APKs, and only with the resources of no language, English and the phone's languages. It was read whole for every
     * Resources made of it, and Google Play services 26's is 84 MB, 58 MB of it the strings of 75 languages: in the Java
     * heap of every app it runs in, and of its 2 GB of addresses, which Yandex Maps ran out of (package 489).
     */
    private static final java.util.HashMap<Integer, ResTable> sPackageTables = new java.util.HashMap<>();
    /**
     * That package's table (ResourcesImpl: the table of an AssetManager of another package's), with its splits' merged into
     * it, read once for the base (Google Play services as Play Store installs them, a base and splits of the phone's density
     * and languages; AssetManager.meglerForPackage). A split's table has the base's package with its own configurations of
     * its entries, as an app's own split's has (loadTables): a density's pictures, a language's strings -- and of a resource
     * whose every value is a density's, the only values there are. Each split's table is cut to the languages as the base's
     * is.
     */
    static ResTable meglerPackageTable(int apk, int[] splits) { return packageTable(apk, splits); }
    /*
     * Each read under a lock of that APK's own, not sLock: Google Play services' takes seconds on a phone, and sLock is the
     * one every Resources of the app takes for its tables (getSystem, the libraries, the size buckets).
     */
    private static final java.util.HashMap<Integer, Object> sPackageTableLocks = new java.util.HashMap<>();
    private static ResTable packageTable(int apk, int[] splits) {
        Object own;
        synchronized (sLock) {
            ResTable t = sPackageTables.get(apk);
            if (t != null) return t;
            own = sPackageTableLocks.get(apk);
            if (own == null) sPackageTableLocks.put(apk, own = new Object());
        }
        synchronized (own) {
            synchronized (sLock) {
                ResTable t = sPackageTables.get(apk);
                if (t != null) return t;
            }
            String[] languages = tableLanguages();
            byte[] data = megler.Native.readApkResourceTable(apk, languages);
            ResTable t = new ResTable(data == null ? emptyTable() : data);
            if (splits != null) for (int s : splits) {
                byte[] sd = megler.Native.readApkResourceTable(s, languages);
                if (sd == null) continue;
                try { t.merge(new ResTable(sd)); }
                catch (RuntimeException e) { android.util.Log.w("Resources", "the resources.arsc of a split of " + meglerDescribeTable(t) + " (APK " + s + "): " + e); }
            }
            synchronized (sLock) {
                sPackageTables.put(apk, t);
            }
            return t;
        }
    }
    /** English and the phone's languages, by the codes resource tables use. */
    private static String[] tableLanguages() {
        java.util.LinkedHashSet<String> l = new java.util.LinkedHashSet<>();
        try {
            android.os.LocaleList list = android.os.LocaleList.getDefault();
            for (int i = 0; i < list.size(); i++) l.add(list.get(i).getLanguage());
        } catch (Throwable t) {}
        l.add(java.util.Locale.getDefault().getLanguage());
        l.add("en");
        l.remove("");
        return l.toArray(new String[0]);
    }
    /** The API level of the framework-res.apk in the Android root: Android 9's. It must follow that file (see the head of this file). */
    static final int PLATFORM_RESOURCES_SDK = 28;
    /** The app's tables and the platform's, read once (ResourcesImpl). */
    static void meglerLoadTables() { loadTables(); }
    private static void loadTables() {
        synchronized (sLock) {
            if (sApp == null) {
                ResTable t = tableOf(0, 0);
                sApp = t != null ? t : new ResTable(emptyTable());
                // a Play install's split APKs (config.xxhdpi, config.en, feature splits) carry their own tables for the same package
                for (int k = 2, end = 2 + megler.Native.splitCount(); k < end; k++) {
                    try {
                        ResTable st = tableOf(k, 0);
                        if (st != null) sApp.merge(st);
                    } catch (RuntimeException e) { android.util.Log.w("Resources", "split " + k + "'s resources.arsc: " + e); }
                }
            }
            if (sFramework == null) {
                ResTable t = tableOf(1, 0);
                sFramework = t != null ? t : new ResTable(emptyTable());
            }
        }
    }
    /*
     * Megler: the resources.arsc of the core's APK number `apk` (0 the app's, 1 the platform's, 2 onward the app's splits, then
     * shared libraries), or null when it has none: read where it lies in the APK when the APK stores it (megler.Native.mapApkFile),
     * as an app built for Android 11 or later must, else into the heap. Spotify's is 49.8 MB, a fifth of its heap on a Lumia
     * 650 when it was read: memory the phone did not have, and a collection every second or two (package 664).
     */
    private static ResTable tableOf(int apk, int dynamicId) {
        java.nio.ByteBuffer v = megler.Native.mapApkFile(apk, "resources.arsc");
        if (v != null) return new ResTable(v.asReadOnlyBuffer(), dynamicId);
        byte[] d = megler.Native.readApkFile(apk, "resources.arsc");
        return d != null ? new ResTable(d, dynamicId) : null;
    }
    private static byte[] emptyTable() { return new byte[] { 2, 0, 12, 0, 12, 0, 0, 0, 0, 0, 0, 0 }; }
    /** A table with nothing in it: the app package of the platform's own resources (meglerPlatform). */
    private static ResTable sNone;
    private static ResTable none() { synchronized (sLock) { if (sNone == null) sNone = new ResTable(emptyTable()); return sNone; } }
    private ResTable appTable() { ResourcesImpl i = mResourcesImpl; return i.mPackageTable != null ? i.mPackageTable : i.mPlatformOnly ? none() : sApp; }
    ResTable table(int id) {
        ResourcesImpl i = mResourcesImpl;
        if (i.mLoaders.length != 0) {
            android.content.res.loader.ResourcesProvider p = loaderOf(id);
            if (p != null) return p.meglerTable();
        }
        int p = id >>> 24;
        if (p == 0x7f && i.mPackageTable != null) return i.mPackageTable;
        if (p == 1) return sFramework;
        ResTable lib = sLibs[p];
        return lib != null ? lib : i.mPlatformOnly ? none() : sApp;
    }

    // ---- Megler: resources loaders (see the top of the file); they are the implementation's (ResourcesImpl.mLoaders)
    /** The provider of a loader whose table has this id, the last loader and provider added first; null when none has. */
    private android.content.res.loader.ResourcesProvider loaderOf(int id) {
        ResourcesImpl impl = mResourcesImpl;
        android.content.res.loader.ResourcesLoader[] loaders = impl.mLoaders;
        for (int i = loaders.length - 1; i >= 0; i--) {
            android.content.res.loader.ResourcesProvider[] ps = loaders[i].meglerProviders();
            for (int k = ps.length - 1; k >= 0; k--) {
                ResTable t = ps[k].meglerTable();
                if (t != null && t.find(id, impl.mCfg) != null) return ps[k];
            }
        }
        return null;
    }
    /** The id of a resource of a loader's by its name, in the package named (null: any), the last added first; 0 for none. */
    private int loaderIdentifier(String pkg, String type, String name) {
        android.content.res.loader.ResourcesLoader[] loaders = mResourcesImpl.mLoaders;
        for (int i = loaders.length - 1; i >= 0; i--) {
            android.content.res.loader.ResourcesProvider[] ps = loaders[i].meglerProviders();
            for (int k = ps.length - 1; k >= 0; k--) {
                ResTable t = ps[k].meglerTable();
                if (t == null || t.packages.isEmpty()) continue;
                if (pkg != null && !pkg.equals(t.packages.get(0).name)) continue;
                int id = t.identifier(null, type, name);
                if (id != 0) return id;
            }
        }
        return 0;
    }
    /**
     * Adds loaders whose resources come before these Resources' own, the last added first; one already there stays where it
     * is. As Android's, only the Resources of this implementation have them (Android's AssetManagerUpdateHandler puts them in
     * the implementation's AssetManager).
     */
    public void addLoaders(android.content.res.loader.ResourcesLoader... loaders) {
        ResourcesImpl impl = mResourcesImpl;
        synchronized (impl) {
            java.util.ArrayList<android.content.res.loader.ResourcesLoader> now = new java.util.ArrayList<>(java.util.Arrays.asList(impl.mLoaders));
            for (android.content.res.loader.ResourcesLoader l : loaders) {
                if (l == null || now.contains(l)) continue;
                now.add(l);
                l.registerOnProvidersChangedCallback(impl, impl.mLoaderChanged);
            }
            impl.mLoaders = now.toArray(ResourcesImpl.NO_LOADERS);
        }
        impl.meglerFlush();
    }
    public void removeLoaders(android.content.res.loader.ResourcesLoader... loaders) {
        ResourcesImpl impl = mResourcesImpl;
        synchronized (impl) {
            java.util.ArrayList<android.content.res.loader.ResourcesLoader> now = new java.util.ArrayList<>(java.util.Arrays.asList(impl.mLoaders));
            for (android.content.res.loader.ResourcesLoader l : loaders) {
                if (l != null && now.remove(l)) l.unregisterOnProvidersChangedCallback(impl);
            }
            impl.mLoaders = now.toArray(ResourcesImpl.NO_LOADERS);
        }
        impl.meglerFlush();
    }
    public void clearLoaders() {
        ResourcesImpl impl = mResourcesImpl;
        synchronized (impl) {
            for (android.content.res.loader.ResourcesLoader l : impl.mLoaders) l.unregisterOnProvidersChangedCallback(impl);
            impl.mLoaders = ResourcesImpl.NO_LOADERS;
        }
        impl.meglerFlush();
    }
    public java.util.List getLoaders() { return java.util.Collections.unmodifiableList(new java.util.ArrayList<>(java.util.Arrays.asList(mResourcesImpl.mLoaders))); }
    /** The table of an APK a ResourcesProvider has opened (megler.Native.addApk): its package as it is, 0x7f, read once. */
    public static ResTable meglerLoaderTable(int apk) { return packageTable(apk, null); }
    /** For the log: a table's package and how many types it has. */
    public static String meglerDescribeTable(ResTable t) {
        if (t == null || t.packages.isEmpty()) return "no resources";
        ResTable.Package p = t.packages.get(0);
        return "package " + p.name + " (0x" + Integer.toHexString(p.id) + ")";
    }
    /**
     * The platform's own resources, a Resources of their own of the app's display and configuration, with no app package:
     * PackageManager.getResourcesForApplication("android"), as Android's gives a Resources of framework-res.apk alone. A
     * loader added to them puts its package where the app's would be (Google Play services' modules: see the top).
     */
    public static Resources meglerPlatform() {
        Resources app = megler.ContextImpl.app() != null ? megler.ContextImpl.app().getResources() : getSystem();
        return new Resources(AssetManager.meglerForPlatform(), app.getDisplayMetrics(), app.getConfiguration());
    }

    // ---- Megler: shared libraries (see the top of the file)
    /** The tables of shared libraries by the package id each was given, and the core's number of each one's APK. */
    private static final ResTable[] sLibs = new ResTable[256];
    private static final int[] sLibApks = new int[256];
    private static int sNextLibraryId = 0x02;
    /**
     * Reads the resources.arsc of the APK the core has as number `apk` (megler.Native.addApk) as a shared library: its package
     * (id 0 in the table, a dynamic one) is given the next free package id from 0x02 on, which is put in id[0], and its name in
     * name[0]. id[0] stays 0 when the APK has no resources. AssetManager.addAssetPathAsSharedLibrary calls this.
     */
    static void meglerAddLibrary(int apk, int[] id, String[] name) {
        int given;
        synchronized (sLock) {
            loadTables();
            if (sNextLibraryId >= 0x7f) return;
            given = sNextLibraryId++;
        }
        // (Read with the id it is given, outside sLock as another package's table is: an id of a library with no resources
        // is left unused, which no table names.)
        ResTable t = tableOf(apk, given);
        if (t == null || t.packages.isEmpty()) return;
        synchronized (sLock) {
            sLibs[given] = t;
            sLibApks[given] = apk;
        }
        id[0] = given;
        name[0] = t.packages.get(0).name;
    }
    /** The core's number of the APK that holds the files of a resource id: the platform's (1), a library's, or the app's (0). */
    private int apkOf(int id) {
        ResourcesImpl impl = mResourcesImpl;
        if (impl.mLoaders.length != 0) {
            android.content.res.loader.ResourcesProvider lp = loaderOf(id);
            if (lp != null) return lp.meglerApk();
        }
        int p = id >>> 24;
        if (p == 0x7f && impl.mPackageTable != null) return impl.mAssets.meglerPackageApk();
        return p == 1 ? 1 : sLibs[p] != null ? sLibApks[p] : 0;
    }
    /** The table of the shared library of that package name, or null. */
    private static ResTable library(String packageName) {
        if (packageName == null) return null;
        synchronized (sLock) {
            for (ResTable t : sLibs) if (t != null && !t.packages.isEmpty() && packageName.equals(t.packages.get(0).name)) return t;
        }
        return null;
    }

    public static Resources getSystem() {
        Resources r = sSystem;
        if (r != null) return r;
        synchronized (sLock) { if (sSystem == null) sSystem = new Resources(new AssetManager()); return sSystem; }
    }
    public final AssetManager getAssets() { return mResourcesImpl.mAssets; }
    public DisplayMetrics getDisplayMetrics() { return mResourcesImpl.mMetrics; }
    public Configuration getConfiguration() { return mResourcesImpl.mConfiguration; }
    public void updateConfiguration(Configuration c, DisplayMetrics m) { mResourcesImpl.updateConfiguration(c, m); }
    public final void flushLayoutCache() { clearXmlBlocks(); }
    public ResTable.Config meglerConfig() { return mResourcesImpl.mCfg; }

    // ---- raw lookups
    /** The entry's value, references followed (when resolveRefs), into out; false when there is none. */
    public boolean meglerValue(int id, TypedValue out, boolean resolveRefs) {
        ResTable.Config cfg = mResourcesImpl.mCfg;
        for (int depth = 0; depth < 20; depth++) {
            ResTable t = table(id);
            ResTable.Entry e = t.find(id, cfg);
            if (e == null) return false;
            out.resourceId = id;
            out.changingConfigurations = 0;
            out.assetCookie = (id >>> 24) == 1 ? 1 : 0;
            out.sourceResourceId = id;
            if (e.complex()) { out.type = TypedValue.TYPE_NULL; out.data = 0; out.string = null; out.density = e.density; return true; }
            t.value(e, out);
            out.resourceId = id;
            if (!resolveRefs || out.type != TypedValue.TYPE_REFERENCE || out.data == 0) return true;
            if (materialReference(out.data, id, out)) return true;
            id = out.data;
        }
        return false;
    }
    public void getValue(int id, TypedValue out, boolean resolveRefs) throws NotFoundException {
        if (!fromResources() && materialReference(id, 0, out)) return;
        resolvedValue(id, out, resolveRefs);
    }
    private void resolvedValue(int id, TypedValue out, boolean resolveRefs) {
        if (meglerValue(id, out, resolveRefs)) return;
        if (materialReference(id, 0, out)) return;
        throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id));
    }
    // Android 9 has private colours under these public Android 12+ numbers. Keep the two namespaces separate by origin.
    private boolean materialReference(int id, int origin, TypedValue out) {
        if ((origin >>> 24) == 1 || !megler.MaterialYouColors.has(id)) return false;
        out.data = megler.MaterialYouColors.color(id);
        out.type = TypedValue.TYPE_INT_COLOR_ARGB8;
        out.string = null;
        out.resourceId = id;
        out.sourceResourceId = id;
        out.assetCookie = 1;
        out.changingConfigurations = out.density = 0;
        return true;
    }
    private static boolean fromResources() {
        StackTraceElement[] stack = new Throwable().getStackTrace();
        for (int i = 1; i < stack.length && i < 8; i++) {
            String c = stack[i].getClassName();
            if (c.equals("android.content.res.Resources")) continue;
            return c.equals("android.content.res.TypedArray") || c.startsWith("megler.Res") || c.equals("android.content.res.ColorStateList");
        }
        return false;
    }
    public void getValueForDensity(int id, int density, TypedValue out, boolean resolveRefs) { getValue(id, out, resolveRefs); }
    public void getValue(String name, TypedValue out, boolean resolveRefs) { int id = getIdentifier(name, "string", null); getValue(id, out, resolveRefs); }

    /** A bag (style, array, plurals, attr): its items with parents' first; null when the id is not a bag. */
    public Bag meglerBag(int id) {
        if (id == 0) return null;
        HashMap<Integer, Bag> cache = bagCache();
        Bag cached = cache.get(id);
        if (cached != null) return cached;
        ResTable t = table(id);
        ResTable.Entry e = t.find(id, mResourcesImpl.mCfg);
        if (e == null || !e.complex()) return null;
        Bag b = new Bag();
        // (The platform's Theme.DeviceDefault.Settings by night, as Android 10 and later have it: see the top.)
        if (t == sFramework && id == megler.IR.style.Theme_DeviceDefault_Settings && mResourcesImpl.mCfg.night()) {
            nightSettings(b);
            cache.put(id, b);
            return b;
        }
        int parent = t.bagParent(e);
        if (parent != 0 && parent != id) {
            Bag pb = meglerBag(parent);
            if (pb != null) { for (int i = 0; i < pb.n; i++) b.put(pb.keys[i], pb.types[i], pb.data[i], pb.strings[i], pb.dens[i], pb.origins[i]); }
        }
        int n = t.bagCount(e);
        TypedValue v = new TypedValue();
        for (int i = 0; i < n; i++) {
            int name = t.bagItem(e, i, v);
            if (name == 0) name = 0x02000000 | i;
            b.put(name, v.type, v.data, v.string, v.density, id);
        }
        cache.put(id, b);
        return b;
    }
    /*
     * Theme.DeviceDefault.Settings by night, as Android 10 and later define it (core/res/res/values-night/
     * themes_device_defaults.xml): Theme.DeviceDefault's items -- the dark theme -- with the Settings' dark colours over them,
     * the bars not light. Android 9's resources have it light alone; the colours are Android 9's own resources of the same names.
     */
    private void nightSettings(Bag b) {
        Bag pb = meglerBag(megler.IR.style.Theme_DeviceDefault);
        if (pb != null) for (int i = 0; i < pb.n; i++) b.put(pb.keys[i], pb.types[i], pb.data[i], pb.strings[i], pb.dens[i], pb.origins[i]);
        int ref = TypedValue.TYPE_REFERENCE, bool = TypedValue.TYPE_INT_BOOLEAN, dark = megler.IR.color.primary_dark_device_default_settings;
        int origin = 0x01000000;
        b.put(android.R.attr.windowLightStatusBar, bool, 0, null, 0, origin);
        b.put(android.R.attr.navigationBarColor, ref, android.R.color.black, null, 0, origin);
        b.put(android.R.attr.windowLightNavigationBar, bool, 0, null, 0, origin);
        b.put(android.R.attr.colorPrimary, ref, dark, null, 0, origin);
        b.put(android.R.attr.colorPrimaryDark, ref, dark, null, 0, origin);
        b.put(android.R.attr.colorBackground, ref, dark, null, 0, origin);
        // (edge_effect_device_default_dark, Android 10's, is white)
        b.put(android.R.attr.colorEdgeEffect, ref, android.R.color.white, null, 0, origin);
    }
    /** The implementation's bags by id (ResourcesImpl.mBags: Resources that share it share them, as an AssetManager's). */
    private HashMap<Integer, Bag> bagCache() { ResourcesImpl i = mResourcesImpl; HashMap<Integer, Bag> b = i.mBags; if (b == null) i.mBags = b = new HashMap<>(); return b; }
    /** A bag's items, keyed by attribute (or array index). */
    public static final class Bag {
        public int n; public int[] keys = new int[8], types = new int[8], data = new int[8], dens = new int[8], origins = new int[8]; public CharSequence[] strings = new CharSequence[8];
        // Megler: where each key is in the arrays (its index + 1; 0 for an empty place), found by hashing, so that put and
        // indexOf do not walk the arrays. See the top of the file.
        private int[] slots = new int[16];
        /** The index of a key, or -(place + 1) of the empty place it would take. */
        private int find(int k) {
            int mask = slots.length - 1, h = ((k * 0x9E3779B1) >>> 12) & mask;
            for (;;) {
                int s = slots[h];
                if (s == 0) return -(h + 1);
                if (keys[s - 1] == k) return s - 1;
                h = (h + 1) & mask;
            }
        }
        void put(int k, int t, int d, CharSequence s, int density, int origin) {
            int i = find(k);
            if (i >= 0) { types[i] = t; data[i] = d; strings[i] = s; dens[i] = density; origins[i] = origin; return; }
            if (n == keys.length) { keys = java.util.Arrays.copyOf(keys, n * 2); types = java.util.Arrays.copyOf(types, n * 2); data = java.util.Arrays.copyOf(data, n * 2); strings = java.util.Arrays.copyOf(strings, n * 2); dens = java.util.Arrays.copyOf(dens, n * 2); origins = java.util.Arrays.copyOf(origins, n * 2); }
            keys[n] = k; types[n] = t; data[n] = d; strings[n] = s; dens[n] = density; origins[n] = origin; n++;
            if (n * 2 <= slots.length) { slots[-i - 1] = n; return; }
            // more than half full: twice the places, every key put in again
            slots = new int[slots.length * 2];
            for (int j = 0; j < n; j++) slots[-find(keys[j]) - 1] = j + 1;
        }
        public int indexOf(int k) { int i = find(k); return i < 0 ? -1 : i; }
    }

    // ---- names
    public int getIdentifier(String name, String defType, String defPackage) {
        if (name == null) return 0;
        String pkg = defPackage, type = defType, n = name;
        if (n.startsWith("@")) n = n.substring(1);
        int colon = n.indexOf(':');
        if (colon >= 0) { pkg = n.substring(0, colon); n = n.substring(colon + 1); }
        int slash = n.indexOf('/');
        if (slash >= 0) { type = n.substring(0, slash); n = n.substring(slash + 1); }
        if (type == null) return 0;
        try { return Integer.parseInt(n); } catch (NumberFormatException e) {}
        if ("android".equals(pkg)) {
            int material = "color".equals(type) ? megler.MaterialYouColors.identifier(n) : 0;
            return material != 0 ? material : sFramework.identifier("android", type, n);
        }
        // Megler: a loader's package first (see the top of the file)
        if (mResourcesImpl.mLoaders.length != 0) {
            int fromLoader = loaderIdentifier(pkg, type, n);
            if (fromLoader != 0) return fromLoader;
        }
        // addAssetPath can also add a same-package resource archive (GMS's locale-filtered resources).
        // Its partial table must not hide styles and attributes still present in the base APK.
        if (pkg == null || pkg.equals(mResourcesImpl.mAssets.meglerPackageName())) {
            int own = appTable().identifier(null, type, n);
            if (own != 0) return own;
        }
        ResTable lib = library(pkg);
        if (lib != null) return lib.identifier(pkg, type, n);
        int id = appTable().identifier(null, type, n);
        if (id == 0 && pkg == null) {
            if ("color".equals(type)) id = megler.MaterialYouColors.identifier(n);
            if (id == 0) id = sFramework.identifier("android", type, n);
        }
        return id;
    }
    public String getResourceName(int id) { String t = getResourceTypeName(id), e = getResourceEntryName(id); return getResourcePackageName(id) + ":" + t + "/" + e; }
    public String getResourcePackageName(int id) {
        if (megler.MaterialYouColors.has(id)) return "android";
        ResTable t = table(id);
        ResTable.Package p = t.pkg(id);
        if (p == null) throw new NotFoundException("Unable to find resource ID #0x" + Integer.toHexString(id));
        // (A loader's resource is its own package's, as Android names it.)
        ResourcesImpl i = mResourcesImpl;
        return (id >>> 24) == 0x7f && (t == sApp || t == i.mPackageTable) ? i.mAssets.meglerPackageName() : p.name;
    }
    public String getResourceTypeName(int id) { if (megler.MaterialYouColors.has(id)) return "color"; String s = table(id).typeName(id); if (s == null) throw new NotFoundException("Unable to find resource ID #0x" + Integer.toHexString(id)); return s; }
    public String getResourceEntryName(int id) { String material = megler.MaterialYouColors.name(id); if (material != null) return material; String s = table(id).keyName(id, mResourcesImpl.mCfg); if (s == null) throw new NotFoundException("Unable to find resource ID #0x" + Integer.toHexString(id)); return s; }

    // ---- values
    private TypedValue value(int id) { TypedValue v = new TypedValue(); getValue(id, v, true); return v; }
    public CharSequence getText(int id) { return textOf(id); }
    private CharSequence textOf(int id) {
        TypedValue v = value(id);
        if (v.type == TypedValue.TYPE_STRING) return v.string;
        CharSequence s = v.coerceToString();
        if (s != null) return s;
        throw new NotFoundException("String resource ID #0x" + Integer.toHexString(id));
    }
    public CharSequence getText(int id, CharSequence def) { try { return id != 0 ? getText(id) : def; } catch (NotFoundException e) { return def; } }
    public String getString(int id) { return getText(id).toString(); }
    public String getString(int id, Object... args) { return String.format(mResourcesImpl.mConfiguration.locale, getString(id), args); }
    public CharSequence getQuantityText(int id, int quantity) {
        Bag b = meglerBag(id);
        if (b == null) return textOf(id);
        int key = quantity == 1 ? 0x01000006 : quantity == 0 ? 0x01000005 : 0x01000004;
        int i = b.indexOf(key);
        if (i < 0) i = b.indexOf(0x01000004);
        if (i < 0 && b.n > 0) i = 0;
        if (i < 0) throw new NotFoundException("Plural resource ID #0x" + Integer.toHexString(id));
        return itemText(b, i);
    }
    private CharSequence itemText(Bag b, int i) {
        if (b.types[i] == TypedValue.TYPE_STRING) return b.strings[i];
        if (b.types[i] == TypedValue.TYPE_REFERENCE) return textOf(b.data[i]);
        return TypedValue.coerceToString(b.types[i], b.data[i]);
    }
    public String getQuantityString(int id, int quantity) { return getQuantityText(id, quantity).toString(); }
    public String getQuantityString(int id, int quantity, Object... args) { return String.format(mResourcesImpl.mConfiguration.locale, getQuantityString(id, quantity), args); }
    public CharSequence[] getTextArray(int id) { return textArrayOf(id); }
    private static final java.util.concurrent.atomic.AtomicBoolean sReportedSubclassArray = new java.util.concurrent.atomic.AtomicBoolean();
    private CharSequence[] textArrayOf(int id) {
        Bag b = meglerBag(id);
        if (b == null) throw new NotFoundException("Text array resource ID #0x" + Integer.toHexString(id));
        CharSequence[] r = new CharSequence[b.n];
        for (int i = 0; i < b.n; i++) r[i] = itemText(b, i);
        if (getClass() != Resources.class && sReportedSubclassArray.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL resources: resolved text array in subclass");
        return r;
    }
    public String[] getStringArray(int id) { CharSequence[] t = textArrayOf(id); String[] r = new String[t.length]; for (int i = 0; i < t.length; i++) r[i] = t[i] == null ? null : t[i].toString(); return r; }
    public int[] getIntArray(int id) {
        Bag b = meglerBag(id);
        if (b == null) throw new NotFoundException("Int array resource ID #0x" + Integer.toHexString(id));
        int[] r = new int[b.n];
        for (int i = 0; i < b.n; i++) {
            if (b.types[i] == TypedValue.TYPE_REFERENCE) {
                TypedValue v = new TypedValue();
                if (!materialReference(b.data[i], b.origins[i], v) && !meglerValue(b.data[i], v, true))
                    throw new NotFoundException("Resource ID #0x" + Integer.toHexString(b.data[i]));
                r[i] = v.data;
            } else r[i] = b.data[i];
        }
        return r;
    }
    public TypedArray obtainTypedArray(int id) {
        Bag b = meglerBag(id);
        if (b == null) throw new NotFoundException("Array resource ID #0x" + Integer.toHexString(id));
        TypedArray a = TypedArray.obtain(this, null, b.n);
        for (int i = 0; i < b.n; i++) {
            TypedValue v = new TypedValue();
            v.type = b.types[i]; v.data = b.data[i]; v.string = b.strings[i]; v.density = b.dens[i];
            if (v.type == TypedValue.TYPE_REFERENCE && v.data != 0) { int ref = v.data; if (materialReference(ref, b.origins[i], v) || meglerValue(ref, v, true)) { if (v.type == TypedValue.TYPE_NULL) { v.type = TypedValue.TYPE_REFERENCE; v.data = ref; } } }
            a.set(i, v);
        }
        return a;
    }
    public int getInteger(int id) { TypedValue v = value(id); if (v.type >= TypedValue.TYPE_FIRST_INT && v.type <= TypedValue.TYPE_LAST_INT) return v.data; throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " type #0x" + Integer.toHexString(v.type) + " is not valid"); }
    public boolean getBoolean(int id) { TypedValue v = value(id); if (v.type >= TypedValue.TYPE_FIRST_INT && v.type <= TypedValue.TYPE_LAST_INT) return v.data != 0; throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a boolean"); }
    public float getFloat(int id) { TypedValue v = value(id); if (v.type == TypedValue.TYPE_FLOAT) return v.getFloat(); throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a float"); }
    public float getDimension(int id) { TypedValue v = value(id); if (v.type == TypedValue.TYPE_DIMENSION) return TypedValue.complexToDimension(v.data, mResourcesImpl.mMetrics); throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " type #0x" + Integer.toHexString(v.type) + " is not valid"); }
    public int getDimensionPixelOffset(int id) { TypedValue v = value(id); if (v.type == TypedValue.TYPE_DIMENSION) return TypedValue.complexToDimensionPixelOffset(v.data, mResourcesImpl.mMetrics); throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a dimension"); }
    public int getDimensionPixelSize(int id) { TypedValue v = value(id); if (v.type == TypedValue.TYPE_DIMENSION) return TypedValue.complexToDimensionPixelSize(v.data, mResourcesImpl.mMetrics); throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a dimension"); }
    public float getFraction(int id, int base, int pbase) { TypedValue v = value(id); if (v.type == TypedValue.TYPE_FRACTION) return TypedValue.complexToFraction(v.data, base, pbase); throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a fraction"); }
    @Deprecated public int getColor(int id) { return getColor(id, null); }
    public int getColor(int id, Theme theme) {
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        if (v.type >= TypedValue.TYPE_FIRST_INT && v.type <= TypedValue.TYPE_LAST_INT) return v.data;
        if (v.type == TypedValue.TYPE_ATTRIBUTE && theme != null) { TypedValue r = new TypedValue(); if (theme.resolveAttribute(v.data, r, true)) return r.data; }
        if (v.type == TypedValue.TYPE_STRING) return loadColorStateList(v, id, theme).getDefaultColor();
        throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " type #0x" + Integer.toHexString(v.type) + " is not valid");
    }
    @Deprecated public ColorStateList getColorStateList(int id) { return getColorStateList(id, null); }
    public ColorStateList getColorStateList(int id, Theme theme) {
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        if (v.type >= TypedValue.TYPE_FIRST_COLOR_INT && v.type <= TypedValue.TYPE_LAST_COLOR_INT) return ColorStateList.valueOf(v.data);
        if (v.type == TypedValue.TYPE_ATTRIBUTE && theme != null) { TypedValue r = new TypedValue(); if (theme.resolveAttribute(v.data, r, true)) return r.type == TypedValue.TYPE_STRING ? loadColorStateList(r, r.resourceId, theme) : ColorStateList.valueOf(r.data); }
        return loadColorStateList(v, id, theme);
    }
    /** A colour value: an int, or a colour XML file (a selector). */
    public ColorStateList loadColorStateList(TypedValue v, int id, Theme theme) {
        if (v.type >= TypedValue.TYPE_FIRST_INT && v.type <= TypedValue.TYPE_LAST_INT) return ColorStateList.valueOf(v.data);
        if (v.type != TypedValue.TYPE_STRING || v.string == null) throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a color");
        HashMap<Integer, ColorStateList> cache = mResourcesImpl.mColorCache;
        long generation = mResourcesImpl.meglerSyncMaterialColors();
        ColorStateList c = theme == null ? cache.get(id) : id != 0 ? theme.meglerGetColorStateList(id, generation) : null;
        if (c != null) return c;
        String file = v.string.toString();
        try {
            XmlResourceParser p = meglerXml(file, (v.resourceId != 0 ? v.resourceId : id));
            c = megler.ResInflate.colorStateList(this, p, theme);
        } catch (Exception e) {
            throw new NotFoundException("File " + file + " from color state list resource ID #0x" + Integer.toHexString(id), e);
        }
        if (id != 0) {
            if (theme == null) cache.put(id, c);
            else theme.meglerPutColorStateList(id, c, generation);
        }
        return c;
    }

    // ---- drawables
    @Deprecated public Drawable getDrawable(int id) { return getDrawable(id, null); }
    public Drawable getDrawable(int id, Theme theme) { return getDrawableForDensity(id, 0, theme); }
    @Deprecated public Drawable getDrawableForDensity(int id, int density) { return getDrawableForDensity(id, density, null); }
    public Drawable getDrawableForDensity(int id, int density, Theme theme) {
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        return loadDrawable(v, id, theme);
    }
    /** A drawable value: a colour, an image file, or a drawable XML file. */
    public Drawable loadDrawable(TypedValue v, int id, Theme theme) {
        return AuroraThemeIcons.replace(this, id, loadOriginalDrawable(v, id, theme));
    }
    private Drawable loadOriginalDrawable(TypedValue v, int id, Theme theme) {
        if (v.type >= TypedValue.TYPE_FIRST_COLOR_INT && v.type <= TypedValue.TYPE_LAST_COLOR_INT) {
            Drawable p = meglerPreloaded(ResourcesImpl.sPreloadedColorDrawables, v.data, theme);
            return p != null ? p : new android.graphics.drawable.ColorDrawable(v.data);
        }
        if (v.type == TypedValue.TYPE_ATTRIBUTE && theme != null) { TypedValue r = new TypedValue(); if (theme.resolveAttribute(v.data, r, true)) return loadDrawable(r, r.resourceId, theme); }
        if (v.type != TypedValue.TYPE_STRING || v.string == null) {
            if (v.type == TypedValue.TYPE_NULL) return null;
            throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " type #0x" + Integer.toHexString(v.type) + " is not valid");
        }
        int rid = v.resourceId != 0 ? v.resourceId : id;
        HashMap<Integer, Drawable.ConstantState> cache = mResourcesImpl.mDrawableCache;
        Drawable.ConstantState cs = cache.get(rid);
        if (cs != null) return cs.newDrawable(this, theme);
        android.util.LongSparseArray<Drawable.ConstantState>[] preloaded = ResourcesImpl.sPreloadedDrawables;
        int dir = mResourcesImpl.mConfiguration.getLayoutDirection();
        if (preloaded != null && dir >= 0 && dir < preloaded.length) {
            Drawable p = meglerPreloaded(preloaded[dir], (((long) v.assetCookie) << 32) | v.data, theme);
            if (p != null) return p;
        }
        String file = v.string.toString();
        Drawable d;
        try {
            if (file.endsWith(".xml")) d = megler.ResInflate.drawable(this, meglerXml(file, rid), theme);
            else d = megler.ResInflate.image(this, meglerFile(file, rid), file, v.density);
        } catch (NotFoundException e) { throw e; }
        catch (Exception e) {
            NotFoundException n = new NotFoundException("File " + file + " from drawable resource ID #0x" + Integer.toHexString(id));
            n.initCause(e);
            throw n;
        }
        if (d != null && !file.endsWith(".xml")) { Drawable.ConstantState s = d.getConstantState(); if (s != null) cache.put(rid, s); }
        return d;
    }
    /** A preloaded drawable of that key, made for these resources and given the theme, as ResourcesImpl.loadDrawable does; null when there is none. */
    private Drawable meglerPreloaded(android.util.LongSparseArray<Drawable.ConstantState> preloaded, long key, Theme theme) {
        Object o = preloaded != null ? preloaded.get(key) : null;
        if (!(o instanceof Drawable.ConstantState)) return null;
        Drawable d = ((Drawable.ConstantState) o).newDrawable(this);
        if (d != null && theme != null && d.canApplyTheme()) {
            d = d.mutate();
            d.applyTheme(theme);
        }
        return d;
    }
    public Drawable meglerInflateDrawable(org.xmlpull.v1.XmlPullParser p, Theme t) throws org.xmlpull.v1.XmlPullParserException, java.io.IOException {
        return megler.ResInflate.drawable(this, p, t);
    }
    public android.graphics.Movie getMovie(int id) { return null; }

    // ---- files
    /** The bytes of a file in the APK that holds resource id (res/...). */
    public byte[] meglerFile(String path, int id) {
        int apk = apkOf(id);
        byte[] d = megler.Native.readApkFile(apk, path);
        if (d == null && apk == 0) {
            // a split APK may hold it
            for (int k = 2, end = 2 + megler.Native.splitCount(); k < end && d == null; k++) d = megler.Native.readApkFile(k, path);
        }
        // and another package's split (Google Play services': a density's pictures are in its split alone), as the app's own
        if (d == null && apk != 0 && apk == mResourcesImpl.mAssets.meglerPackageApk())
            for (int s : mResourcesImpl.mAssets.meglerPackageSplits()) if ((d = megler.Native.readApkFile(s, path)) != null) break;
        if (d == null) throw new NotFoundException("File " + path + " not found (resource ID #0x" + Integer.toHexString(id) + ")");
        return d;
    }
    /** The core's number of the APK that has the file of resource id: apkOf(id), else the package's split that has it (meglerFile). */
    private int fileApk(String path, int id) {
        int apk = apkOf(id);
        if (apk == 0) {
            if (megler.Native.apkFileLength(apk, path) >= 0) return apk;
            for (int split = 2, end = 2 + megler.Native.splitCount(); split < end; split++)
                if (megler.Native.apkFileLength(split, path) >= 0) return split;
            return apk;
        }
        if (apk != mResourcesImpl.mAssets.meglerPackageApk() ||
            megler.Native.apkFileLength(apk, path) >= 0) return apk;
        for (int s : mResourcesImpl.mAssets.meglerPackageSplits()) if (megler.Native.apkFileLength(s, path) >= 0) return s;
        return apk;
    }
    public XmlResourceParser meglerXml(String path, int id) {
        try {
            boolean choiceLayout = id == android.R.layout.simple_list_item_single_choice
                    || id == android.R.layout.simple_list_item_multiple_choice
                    || id == android.R.layout.simple_list_item_checked
                    || id == android.R.layout.simple_spinner_dropdown_item
                    || id == android.R.layout.select_dialog_singlechoice
                    || id == android.R.layout.select_dialog_multichoice
                    || id == megler.IR.layout.select_dialog_singlechoice_holo
                    || id == megler.IR.layout.select_dialog_multichoice_holo
                    || id == megler.IR.layout.select_dialog_singlechoice_material
                    || id == megler.IR.layout.select_dialog_multichoice_material;
            XmlBlock block = choiceLayout && meglerCanClassifyPlatformDefaults() ? apkXmlBlock(1, path) : null;
            boolean platformChoiceLayout = block != null;
            if (block == null && usesApkXmlReader())
                block = apkXmlBlock(fileApk(path, id), path);
            // Subclasses may supply different bytes for the same APK path. Do not share those blocks.
            if (block == null) block = new XmlBlock(meglerFile(path, id), path);
            XmlBlock.Parser p = block.newParser();
            p.mRes = this;
            p.mMeglerResourceId = platformChoiceLayout ? id : 0;
            p.meglerPlatform = (id >>> 24) == 1;
            // (A shared library's XML names its own resources with package 0: the id its resources were given here.)
            if ((id >>> 24) > 1) p.meglerPackageId = id >>> 24;
            return p;
        } catch (org.xmlpull.v1.XmlPullParserException e) { throw new NotFoundException(e.getMessage()); }
    }
    public XmlResourceParser getXml(int id) { return getLayoutOrXml(id, "xml"); }
    public XmlResourceParser getLayout(int id) { return getLayoutOrXml(id, "layout"); }
    public XmlResourceParser getAnimation(int id) { return getLayoutOrXml(id, "anim"); }
    private XmlResourceParser getLayoutOrXml(int id, String type) {
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        if (v.type != TypedValue.TYPE_STRING) throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " type #0x" + Integer.toHexString(v.type) + " is not valid");
        return meglerXml(v.string.toString(), v.resourceId != 0 ? v.resourceId : id);
    }
    public InputStream openRawResource(int id) { TypedValue v = new TypedValue(); return openRawResource(id, v); }
    public InputStream openRawResource(int id, TypedValue v) {
        getValue(id, v, true);
        if (v.type != TypedValue.TYPE_STRING) throw new NotFoundException("Resource ID #0x" + Integer.toHexString(id) + " is not a file");
        return new ByteArrayInputStream(meglerFile(v.string.toString(), v.resourceId != 0 ? v.resourceId : id));
    }
    public AssetFileDescriptor openRawResourceFd(int id) {
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        String path = v.string.toString();
        int apk = fileApk(path, v.resourceId != 0 ? v.resourceId : id);
        long fdoff = megler.Native.apkFileFd(apk, path);
        if (fdoff == -1) throw new NotFoundException("File " + path + " is compressed and cannot be opened as a file descriptor");
        java.io.FileDescriptor fd = new java.io.FileDescriptor();
        try { java.lang.reflect.Field f = java.io.FileDescriptor.class.getDeclaredField("descriptor"); f.setAccessible(true); f.setInt(fd, (int) (fdoff >>> 40)); } catch (Exception e) {}
        long offset = fdoff & 0xFFFFFFFFFFL;
        long length = offset == 0 ? megler.DescriptorStat.fileSize(fd) : -1;
        if (length < 0) length = megler.Native.apkFileLength(apk, path);
        return new AssetFileDescriptor(path, fd, offset, length);
    }
    /** The density a drawable resource's image was made for. */
    public int meglerDrawableDensity(int id) { TypedValue v = new TypedValue(); return meglerValue(id, v, true) ? (v.density == 0 ? 160 : v.density == 0xffff ? mResourcesImpl.mMetrics.densityDpi : v.density) : 160; }
    public Typeface getFont(int id) {
        HashMap<Integer, Typeface> cache = mResourcesImpl.mFontCache;
        Typeface t = cache.get(id);
        if (t != null) return t;
        TypedValue v = new TypedValue();
        getValue(id, v, true);
        String file = v.string == null ? "" : v.string.toString();
        if (file.endsWith(".xml")) t = megler.ResInflate.fontFamily(this, meglerXml(file, id));
        else t = Typeface.meglerFromData(meglerFile(file, id));
        cache.put(id, t);
        return t;
    }

    // ---- animations (megler.ResInflate)
    public android.view.animation.Animation meglerLoadAnimation(int id) { return megler.ResInflate.animation(this, getAnimation(id)); }
    public android.view.animation.Interpolator meglerLoadInterpolator(int id) { return megler.ResInflate.interpolator(this, getAnimation(id)); }
    public android.animation.Animator meglerLoadAnimator(int id) { return megler.ResInflate.animator(this, getAnimation(id)); }

    // ---- themes and attributes
    public final Theme newTheme() {
        Theme t = new Theme();
        synchronized (mThemeRefs) {
            // (Those gone are dropped as the list grows, as in ResourcesImpl's list.)
            if (mThemeRefs.size() >= 32 && (mThemeRefs.size() & 31) == 0) mThemeRefs.removeIf(r -> r.get() == null);
            mThemeRefs.add(new java.lang.ref.WeakReference<>(t));
        }
        return t;
    }
    public TypedArray obtainAttributes(android.util.AttributeSet set, int[] attrs) { return new Theme().obtainStyledAttributes(set, attrs, 0, 0, false); }
    public int getConfigurationChangesMegler() { return 0; }
    boolean meglerCanClassifyPlatformDefaults() {
        return getClass() == Resources.class && mResourcesImpl != null && mResourcesImpl.mLoaders.length == 0;
    }

    /**
     * A theme: attribute values from the styles applied to it, each later style overriding (or not, without force). Its values
     * and their origins are guarded by the theme's lock: apps make
     * themes on several threads, and one copied (setTo) while another thread applied a style to it threw
     * ConcurrentModificationException from HashMap.putAll -- Instagram's main thread ended so at its tab buttons.
     */
    public final class Theme {
        final android.util.SparseArray<TypedValue> mAttrs = new android.util.SparseArray<>();
        private final android.util.SparseIntArray mAttrOrigins = new android.util.SparseIntArray();
        private final HashMap<Integer, ColorStateList> mColorStateListCache = new HashMap<>();
        private long mColorStateListCacheGeneration = Long.MIN_VALUE;
        private int mKey;
        private final java.util.ArrayList<int[]> mApplied = new java.util.ArrayList<>();
        Theme() {}
        public Resources getResources() { return Resources.this; }
        private void clearColorStateListCache() {
            mColorStateListCache.clear();
            mColorStateListCacheGeneration = Long.MIN_VALUE;
        }
        private void syncColorStateListCache(long generation) {
            if (mColorStateListCacheGeneration != generation) {
                mColorStateListCache.clear();
                mColorStateListCacheGeneration = generation;
            }
        }
        synchronized ColorStateList meglerGetColorStateList(int id, long generation) {
            syncColorStateListCache(generation);
            return mColorStateListCache.get(id);
        }
        synchronized void meglerPutColorStateList(int id, ColorStateList color, long generation) {
            syncColorStateListCache(generation);
            mColorStateListCache.put(id, color);
        }
        public void applyStyle(int resId, boolean force) {
            if (resId == 0) return;
            Bag b = meglerBag(resId);
            if (b == null) return;
            synchronized (this) { applyBag(resId, b, force); }
        }
        private void applyBag(int resId, Bag b, boolean force) {
            clearColorStateListCache();
            mApplied.add(new int[] { resId, force ? 1 : 0 });
            for (int i = 0; i < b.n; i++) {
                if (!force && mAttrs.indexOfKey(b.keys[i]) >= 0) continue;
                TypedValue v = new TypedValue();
                v.type = b.types[i]; v.data = b.data[i]; v.string = b.strings[i]; v.density = b.dens[i];
                mAttrs.put(b.keys[i], v);
                mAttrOrigins.put(b.keys[i], b.origins[i]);
            }
            mKey = mKey * 31 + resId;
        }
        public void setTo(Theme o) {
            if (o == this) return;
            android.util.SparseArray<TypedValue> attrs = new android.util.SparseArray<>();
            android.util.SparseIntArray origins = new android.util.SparseIntArray();
            java.util.ArrayList<int[]> applied;
            int key;
            synchronized (o) {
                attrs.putAll(o.mAttrs);
                for (int i = 0; i < o.mAttrOrigins.size(); i++)
                    origins.put(o.mAttrOrigins.keyAt(i), o.mAttrOrigins.valueAt(i));
                applied = new java.util.ArrayList<>(o.mApplied);
                key = o.mKey;
            }
            synchronized (this) {
                clearColorStateListCache();
                mAttrs.clear();
                mAttrs.putAll(attrs);
                mAttrOrigins.clear();
                for (int i = 0; i < origins.size(); i++)
                    mAttrOrigins.put(origins.keyAt(i), origins.valueAt(i));
                mApplied.clear();
                mApplied.addAll(applied);
                mKey = key;
            }
        }
        /**
         * As Android's: the styles applied to the theme, in their order and with their force, applied again to its Resources as
         * they are now -- their configuration, and the implementation setImpl gave them. It did nothing.
         */
        public synchronized void rebase() {
            java.util.ArrayList<int[]> applied = new java.util.ArrayList<>(mApplied);
            clearColorStateListCache();
            mAttrs.clear();
            mAttrOrigins.clear();
            mApplied.clear();
            mKey = 0;
            for (int[] a : applied) applyStyle(a[0], a[1] != 0);
        }
        @Override public synchronized String toString() {
            String probe = System.getenv("TL_RES_PROBE");
            if (probe != null) for (String x : probe.split(",")) { int id = (int) Long.parseLong(x.replace("0x", ""), 16); ResTable t = table(id); ResTable.Entry e = t.find(id, mResourcesImpl.mCfg); android.util.Log.d("ResProbe", x + ": " + t.meglerDescribe(id) + " table " + (t == sFramework ? "framework" : "app") + " entry " + (e == null ? "null" : "complex=" + e.complex() + " parent=0x" + Integer.toHexString(e.complex() ? t.bagParent(e) : 0) + " count=" + (e.complex() ? t.bagCount(e) : 0)) + " bag " + (meglerBag(id) == null ? "null" : meglerBag(id).n)); } StringBuilder b = new StringBuilder("Theme{"); for (int[] a : mApplied) { Bag g = meglerBag(a[0]); b.append("0x").append(Integer.toHexString(a[0])).append('(').append(g == null ? "missing" : g.n + " attrs").append(") "); } return b.append(mAttrs.size()).append(" attrs}").toString(); }
        public int getChangingConfigurations() { return 0; }
        public int[] getAttributeResolutionStack(int defStyleAttr, int defStyleRes, int explicitStyleRes) { return new int[0]; }
        public int getExplicitStyle(android.util.AttributeSet set) { return set == null ? 0 : set.getStyleAttribute(); }
        public void dump(int priority, String tag, String prefix) {}
        public Drawable getDrawable(int id) { return Resources.this.getDrawable(id, this); }
        public synchronized int meglerKey() { return mKey; }
        /** The attribute's value in this theme, attributes followed, and references when resolveRefs. */
        public synchronized boolean resolveAttribute(int attr, TypedValue out, boolean resolveRefs) {
            int originAttr = attr;
            TypedValue v = mAttrs.get(attr);
            for (int depth = 0; v != null && v.type == TypedValue.TYPE_ATTRIBUTE && depth < 20; depth++) {
                originAttr = v.data;
                v = mAttrs.get(originAttr);
            }
            if (v == null || v.type == TypedValue.TYPE_ATTRIBUTE) return false;    /* (a chain with no end: unresolved, as Android has it) */
            out.setTo(v);
            out.resourceId = 0;
            if (resolveRefs && out.type == TypedValue.TYPE_REFERENCE && out.data != 0) {
                int ref = out.data;
                if (materialReference(ref, mAttrOrigins.get(originAttr), out) || meglerValue(ref, out, true)) {
                    if (out.type == TypedValue.TYPE_NULL) { out.type = TypedValue.TYPE_REFERENCE; out.data = ref; out.resourceId = ref; }
                } else { out.type = TypedValue.TYPE_REFERENCE; out.data = ref; out.resourceId = ref; }
            } else if (out.type == TypedValue.TYPE_REFERENCE) out.resourceId = out.data;
            return true;
        }
        public TypedArray obtainStyledAttributes(int[] attrs) { return obtainStyledAttributes(null, attrs, 0, 0); }
        public TypedArray obtainStyledAttributes(int resId, int[] attrs) throws NotFoundException {
            TypedArray a = obtainStyledAttributes(null, attrs, 0, resId);
            return a;
        }
        public TypedArray obtainStyledAttributes(android.util.AttributeSet set, int[] attrs, int defStyleAttr, int defStyleRes) { return obtainStyledAttributes(set, attrs, defStyleAttr, defStyleRes, true); }
        private boolean platformAttributeChain(int attr, boolean requireStyle) {
            for (int depth = 0; depth < 20; depth++) {
                int origin = mAttrOrigins.get(attr);
                TypedValue v = mAttrs.get(attr);
                if ((origin >>> 24) != 0x01 || v == null) return false;
                if (v.type != TypedValue.TYPE_ATTRIBUTE)
                    return !requireStyle || v.type == TypedValue.TYPE_REFERENCE && (v.data >>> 24) == 0x01;
                attr = v.data;
            }
            return false;
        }
        /** Returns 1/2 for list, 3/4 for dialog, 5 for a checked list item, 6 for a spinner item, or 0 when unproven. */
        public synchronized int meglerPlatformChoiceIndicator(android.util.AttributeSet set, TypedArray values, int index, int requestedDrawableAttr) {
            if (!(set instanceof XmlBlock.Parser) || !meglerCanClassifyPlatformDefaults()) return 0;
            XmlBlock.Parser parser = (XmlBlock.Parser) set;
            if (parser.mRes != Resources.this) return 0;
            boolean spinner = parser.mMeglerResourceId == android.R.layout.simple_spinner_dropdown_item;
            if (spinner) {
                if (!parser.meglerStyleIsAttr() || set.getStyleAttribute() != android.R.attr.spinnerDropDownItemStyle
                        || !platformAttributeChain(android.R.attr.spinnerDropDownItemStyle, true)) return 0;
            } else if (set.getStyleAttribute() != 0) return 0;
            int kind, attr, drawableAttr;
            if (parser.mMeglerResourceId == android.R.layout.simple_list_item_single_choice) {
                kind = 1; attr = android.R.attr.listChoiceIndicatorSingle; drawableAttr = android.R.attr.checkMark;
            } else if (parser.mMeglerResourceId == android.R.layout.simple_list_item_multiple_choice) {
                kind = 2; attr = android.R.attr.listChoiceIndicatorMultiple; drawableAttr = android.R.attr.checkMark;
            } else if (parser.mMeglerResourceId == android.R.layout.simple_list_item_checked) {
                kind = 5; attr = android.R.attr.textCheckMark; drawableAttr = android.R.attr.checkMark;
            } else if (spinner) {
                kind = 6; attr = android.R.attr.listChoiceIndicatorSingle; drawableAttr = android.R.attr.checkMark;
            } else if (parser.mMeglerResourceId == android.R.layout.select_dialog_singlechoice
                    || parser.mMeglerResourceId == megler.IR.layout.select_dialog_singlechoice_holo) {
                kind = 3; attr = android.R.attr.listChoiceIndicatorSingle; drawableAttr = android.R.attr.checkMark;
            } else if (parser.mMeglerResourceId == android.R.layout.select_dialog_multichoice
                    || parser.mMeglerResourceId == megler.IR.layout.select_dialog_multichoice_holo) {
                kind = 4; attr = android.R.attr.listChoiceIndicatorMultiple; drawableAttr = android.R.attr.checkMark;
            } else if (parser.mMeglerResourceId == megler.IR.layout.select_dialog_singlechoice_material) {
                kind = 3; attr = android.R.attr.listChoiceIndicatorSingle; drawableAttr = android.R.attr.drawableStart;
            } else if (parser.mMeglerResourceId == megler.IR.layout.select_dialog_multichoice_material) {
                kind = 4; attr = android.R.attr.listChoiceIndicatorMultiple; drawableAttr = android.R.attr.drawableStart;
            } else return 0;
            if (requestedDrawableAttr != drawableAttr) return 0;
            boolean matchingAttribute = false, explicitAttribute = false;
            for (int i = 0; i < set.getAttributeCount(); i++) {
                if (set.getAttributeNameResource(i) == drawableAttr) {
                    explicitAttribute = true;
                    matchingAttribute = parser.getAttributeDataType(i) == TypedValue.TYPE_ATTRIBUTE
                            && parser.getAttributeData(i) == attr;
                    break;
                }
            }
            if (spinner) {
                if (explicitAttribute) return 0;
                TypedValue style = new TypedValue();
                if (!resolveAttribute(android.R.attr.spinnerDropDownItemStyle, style, false)
                        || style.type != TypedValue.TYPE_REFERENCE || (style.data >>> 24) != 0x01) return 0;
                Bag bag = meglerBag(style.data);
                int at = bag != null ? bag.indexOf(drawableAttr) : -1;
                matchingAttribute = at >= 0 && (bag.origins[at] >>> 24) == 0x01
                        && bag.types[at] == TypedValue.TYPE_ATTRIBUTE && bag.data[at] == attr;
            }
            if (!matchingAttribute || !platformAttributeChain(attr, false)) return 0;
            TypedValue value = new TypedValue(), resolved = new TypedValue();
            if (!resolveAttribute(attr, value, false) || value.type != TypedValue.TYPE_REFERENCE
                    || (value.data >>> 24) != 0x01 || values.getResourceId(index, 0) != value.data
                    || !meglerValue(value.data, resolved, true) || resolved.resourceId != value.data)
                return 0;
            return kind;
        }
        /**
         * As AttributeResolution::ApplyStyle: for each attribute, the XML's value, else the style named in the XML, else the default
         * style the theme gives for defStyleAttr, else defStyleRes, else the theme's own value; then attribute references are resolved in
         * this theme and plain references to simple values followed.
         */
        synchronized TypedArray obtainStyledAttributes(android.util.AttributeSet set, int[] attrs, int defStyleAttr, int defStyleRes, boolean useTheme) {
            TypedArray a = TypedArray.obtain(Resources.this, useTheme ? this : null, attrs.length);
            XmlBlock.Parser xp = set instanceof XmlBlock.Parser ? (XmlBlock.Parser) set : null;
            Bag xmlStyle = null, defStyle = null;
            boolean platformDefStyle = useTheme && defStyleAttr != 0 && defStyleRes == 0 &&
                    (set == null || set.getStyleAttribute() == 0) &&
                    meglerCanClassifyPlatformDefaults() &&
                    platformAttributeChain(defStyleAttr, true);
            if (set != null) {
                int st = set.getStyleAttribute();
                if (st != 0 && xp != null && xp.meglerStyleIsAttr()) { TypedValue r = new TypedValue(); st = useTheme && resolveAttribute(st, r, false) && r.type == TypedValue.TYPE_REFERENCE ? r.data : 0; }
                if (st != 0) xmlStyle = meglerBag(st);
            }
            if (useTheme && defStyleAttr != 0) {
                TypedValue v = new TypedValue();
                if (resolveAttribute(defStyleAttr, v, false) && (v.type == TypedValue.TYPE_REFERENCE)) defStyle = meglerBag(v.data);
            }
            if (defStyle == null && defStyleRes != 0) defStyle = meglerBag(defStyleRes);
            // the XML's attributes by resource id
            int[] xmlIdx = null;
            if (set != null) {
                int n = set.getAttributeCount();
                xmlIdx = new int[attrs.length];
                java.util.Arrays.fill(xmlIdx, -1);
                for (int i = 0; i < n; i++) {
                    int rid = set.getAttributeNameResource(i);
                    if (rid == 0) {
                        // a text parser (no compiled ids): match android attributes by name
                        if (xp == null) { String nm = set.getAttributeName(i); int id = nm == null ? 0 : sFramework.identifier("android", "attr", nm); if (id != 0) rid = id; }
                        if (rid == 0) continue;
                    }
                    for (int k = 0; k < attrs.length; k++) if (attrs[k] == rid) { xmlIdx[k] = i; break; }
                }
            }
            TypedValue v = new TypedValue(), resolved = null, resolvedTheme = null;
            for (int k = 0; k < attrs.length; k++) {
                int attr = attrs[k];
                boolean found = false;
                boolean platformDefault = false;
                int origin = xp != null && xp.meglerPlatform ? 0x01000000 : 0;
                v.type = TypedValue.TYPE_NULL; v.data = 0; v.string = null; v.resourceId = 0; v.density = 0;
                if (xmlIdx != null && xmlIdx[k] >= 0) {
                    int i = xmlIdx[k];
                    if (xp != null) xp.getAttributeTypedValue(i, v);
                    else { v.type = TypedValue.TYPE_STRING; v.string = set.getAttributeValue(i); }
                    // (An app's XML that names one of Android 12's system colours -- a layout's
                    // android:background="@android:color/system_accent1_100", a colour state list's item -- means that
                    // colour, as its styles' and values' references do (meglerBag, meglerValue); the platform's own XML
                    // means Android 9's resource under the number.)
                    if (xp != null && !xp.meglerPlatform && v.type == TypedValue.TYPE_REFERENCE) materialReference(v.data, 0, v);
                    found = true;
                }
                if (!found && xmlStyle != null) { int i = xmlStyle.indexOf(attr); if (i >= 0) { fromBag(xmlStyle, i, v); origin = xmlStyle.origins[i]; found = true; } }
                if (!found && defStyle != null) { int i = defStyle.indexOf(attr); if (i >= 0) { fromBag(defStyle, i, v); origin = defStyle.origins[i]; found = true; platformDefault = platformDefStyle && (defStyle.origins[i] >>> 24) == 0x01; } }
                boolean fromTheme = false;
                if (!found && useTheme) { TypedValue tv = mAttrs.get(attr); if (tv != null) { v.setTo(tv); origin = mAttrOrigins.get(attr); found = true; fromTheme = true; } }
                if (!found) continue;
                // ?attr: from this theme, through attributes that name others up to twenty deep, as Theme::GetAttribute.
                if (v.type == TypedValue.TYPE_ATTRIBUTE) {
                    int named = v.data, at = named;
                    platformDefault = platformDefault && platformAttributeChain(named, false);
                    TypedValue tv = null;
                    for (int depth = 0; useTheme && depth <= 20; depth++) {
                        tv = mAttrs.get(at);
                        if (tv == null || tv.type != TypedValue.TYPE_ATTRIBUTE) break;
                        at = tv.data;
                        tv = null;
                    }
                    if (tv != null && (tv.type != TypedValue.TYPE_NULL || tv.data == TypedValue.DATA_NULL_EMPTY)) {
                        v.setTo(tv);
                        origin = mAttrOrigins.get(at);
                    } else if (fromTheme) {
                        continue;
                    } else {
                        // One the theme does not give stays the attribute it names, as Android's AttributeResolution leaves it:
                        // there (an index, hasValue), of TYPE_ATTRIBUTE, for the app to resolve in a theme of its own choosing.
                        // BiP reads its theme colours so from a style in its activity's theme, resolves them in the style's,
                        // and stopped at its first activity when they were not there.
                        v.type = TypedValue.TYPE_ATTRIBUTE;
                        v.data = named;
                        v.string = null;
                        v.resourceId = 0;
                        a.set(k, v);
                        continue;
                    }
                }
                // @null: a reference to nothing, set explicitly (it hides whatever a style or the theme says)
                if (v.type == TypedValue.TYPE_REFERENCE && v.data == 0) { v.type = TypedValue.TYPE_NULL; v.data = TypedValue.DATA_NULL_UNDEFINED; }
                if (v.type == TypedValue.TYPE_NULL && v.data != TypedValue.DATA_NULL_EMPTY) continue;
                // @ref: to a simple value; references to files or bags stay references (with their file path when it is a file)
                if (v.type == TypedValue.TYPE_REFERENCE && v.data != 0) {
                    int ref = v.data;
                    platformDefault = platformDefault && (ref >>> 24) == 0x01;
                    if (resolved == null) resolved = new TypedValue();
                    else clearScratchValue(resolved);
                    TypedValue r = resolved;
                    if (materialReference(ref, origin, r) || meglerValue(ref, r, true)) {
                        platformDefault = platformDefault && r.resourceId == ref;
                        if (r.type == TypedValue.TYPE_NULL) { v.resourceId = ref; }
                        else if (r.type == TypedValue.TYPE_ATTRIBUTE && useTheme) {
                            // A resource alias through the theme may resolve to an app-supplied value.
                            platformDefault = false;
                            if (resolvedTheme == null) resolvedTheme = new TypedValue();
                            else clearScratchValue(resolvedTheme);
                            TypedValue t2 = resolvedTheme;
                            if (resolveAttribute(r.data, t2, true)) { v.setTo(t2); v.resourceId = t2.resourceId != 0 ? t2.resourceId : ref; }
                        }
                        else { v.setTo(r); v.resourceId = r.resourceId != 0 ? r.resourceId : ref; }
                    } else { v.resourceId = ref; platformDefault = false; }
                }
                // A reference that came to @null -- a colour that is @null by day, as the one WhatsApp tints an image of its
                // settings with -- is no value: Android's ApplyStyle turns it back to TYPE_NULL once resolved, so hasValue says
                // no and no resource id is told. Left a reference with the colour's id, it sent AppCompat to getXml of the colour.
                if (v.type == TypedValue.TYPE_REFERENCE && v.data == 0) continue;
                a.set(k, v, platformDefault);
            }
            if (xp != null) a.mXml = xp;
            return a;
        }
        private void clearScratchValue(TypedValue value) {
            value.type = value.data = value.assetCookie = value.resourceId = value.density =
                    value.changingConfigurations = value.sourceResourceId = 0;
            value.string = null;
            value.usesFeatureFlags = false;
        }
        private void fromBag(Bag b, int i, TypedValue v) { v.type = b.types[i]; v.data = b.data[i]; v.string = b.strings[i]; v.density = b.dens[i]; v.resourceId = 0; }
        // ---- generated by tools/compat/fillmembers.py (Theme): the platform's members this class does not write (signatures only)
        public void encode(android.view.ViewHierarchyEncoder p0) {}
        public int[] getAllAttributes() { return null; }
        public java.lang.String[] getTheme() { return null; }
        public android.content.res.TypedArray resolveAttributes(int[] p0, int[] p1) { return null; }
        // ---- end of generated members (Theme)
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static void dumpHistory(java.io.PrintWriter p0, java.lang.String p1) {}
    public static int getAttributeSetSourceResId(android.util.AttributeSet p0) { return 0; }
    public static android.content.res.TypedArray obtainAttributes(android.content.res.Resources p0, android.content.res.Resources.Theme p1, android.util.AttributeSet p2, int[] p3) { return null; }
    public static void preloadResources() {}
    public static void registerResourcePaths(java.lang.String p0, android.content.pm.ApplicationInfo p1) {}
    public static void resetPreloadDrawableStateCache() {}
    public static boolean resourceHasPackage(int p0) { return false; }
    public static int selectDefaultTheme(int p0, int p1) { return 0; }
    public static int selectSystemTheme(int p0, int p1, int p2, int p3, int p4, int p5) { return 0; }
    public int applyConfigChanges(android.content.res.Configuration p0) { return 0; }
    public void dump(java.io.PrintWriter p0, java.lang.String p1) {}
    public void finishPreloading() {}
    public java.lang.String getLastResourceResolution() { return null; }
    public android.util.LongSparseArray getPreloadedDrawables() { return mResourcesImpl.getPreloadedDrawables(); }
    public android.content.res.Configuration[] getSizeAndUiModeConfigurations() { return getSizeConfigurations(); }
    /* The sizes the app's resources are made for, one configuration for each (meglerSizeBuckets), as Android's AssetManager lists them. */
    public android.content.res.Configuration[] getSizeConfigurations() {
        int[][] b = meglerSizeBuckets();
        java.util.ArrayList<Configuration> list = new java.util.ArrayList<>();
        for (int w : b[0]) { Configuration c = new Configuration(); c.screenWidthDp = w; list.add(c); }
        for (int h : b[1]) { Configuration c = new Configuration(); c.screenHeightDp = h; list.add(c); }
        for (int sw : b[2]) { Configuration c = new Configuration(); c.smallestScreenWidthDp = sw; list.add(c); }
        return list.toArray(new Configuration[0]);
    }
    public boolean hasOverrideDisplayAdjustments() { return false; }
    public android.content.res.XmlResourceParser loadXmlResourceParser(java.lang.String p0, int p1, int p2, java.lang.String p3, boolean p4) { return null; }
    public void parseBundleExtra(java.lang.String p0, android.util.AttributeSet p1, android.os.Bundle p2) {}
    public void parseBundleExtras(android.content.res.XmlResourceParser p0, android.os.Bundle p1) {}
    public void preloadFonts(int p0) {}
    public void setCallbacks(android.content.res.Resources.UpdateCallbacks p0) {}
    public void setLocaleConfig(android.app.LocaleConfig p0) {}
    public void startPreloading() {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class AssetManagerUpdateHandler implements android.content.res.Resources.UpdateCallbacks {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public AssetManagerUpdateHandler(android.content.res.Resources p0) {}
        public void onLoaderUpdated(android.content.res.loader.ResourcesLoader p0) {}
        public void onLoadersChanged(android.content.res.Resources p0, java.util.List p1) {}
        AssetManagerUpdateHandler() { this((android.content.res.Resources) null); }
    }
    public interface UpdateCallbacks extends android.content.res.loader.ResourcesLoader.UpdateCallbacks {
        void onLoadersChanged(android.content.res.Resources p0, java.util.List p1);
    }
    // ---- end of generated nested classes
}
