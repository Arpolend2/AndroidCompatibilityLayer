package megler;

import android.content.Context;
import android.content.pm.PackageManager;

/** Class loaders for the installed split dependency graph validated by the APK reader. */
public final class Splits {
    private static final int[] GRAPH = Native.isolatedSplitGraph();
    private static final String[] PATHS = GRAPH != null ? Native.splitPaths() : null;
    private static final ClassLoader[] LOADERS = PATHS != null ? new ClassLoader[PATHS.length] : null;

    private Splits() {}

    public static boolean isolated() { return GRAPH != null; }

    public static String of(Manifest.Component component) {
        if (component == null) return null;
        if ("activity-alias".equals(component.kind) && component.parentActivity != null) {
            Manifest.Component target = Manifest.activity(component.parentActivity);
            if (target != null) return target.splitName;
        }
        return component.splitName;
    }

    private static int indexOf(String name) throws PackageManager.NameNotFoundException {
        String file = "/split_" + name + ".apk";
        for (int i = 0; i < PATHS.length; i++)
            if (PATHS[i].endsWith(file)) return i;
        throw new PackageManager.NameNotFoundException("Split name '" + name + "' is not installed");
    }

    public static synchronized ClassLoader classLoader(String name) throws PackageManager.NameNotFoundException {
        return name == null || !isolated() ? AppRunner.classLoader() : loader(indexOf(name));
    }

    private static ClassLoader loader(int index) {
        if (index < 0) return AppRunner.classLoader();
        int parentIndex = GRAPH[index * 2 + 1];
        if (GRAPH[index * 2] == 0) return loader(parentIndex);
        if (LOADERS[index] != null) return LOADERS[index];
        ClassLoader parent = loader(parentIndex);
        try {
            ClassLoader l = (ClassLoader) Class.forName("dalvik.system.PathClassLoader")
                    .getConstructor(String.class, String.class, ClassLoader.class)
                    .newInstance(PATHS[index], Native.dataDir() + "/lib", parent);
            if (!Native.isolatedSplitLoaded(index, l)) throw new IllegalStateException("Split DEX could not be opened: " + PATHS[index]);
            LOADERS[index] = l;
            return l;
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException("Cannot create the split class loader for " + PATHS[index], e);
        }
    }

    public static ClassLoader loaderOf(Manifest.Component component) {
        try {
            return classLoader(of(component));
        } catch (PackageManager.NameNotFoundException e) {
            android.util.Log.w("Megler", "Component split is unavailable; using the base class loader", e);
            return AppRunner.classLoader();
        }
    }

    public static Context contextOf(Context base, Manifest.Component component) {
        String name = of(component);
        if (name == null || !isolated()) return base;
        try {
            return base.createContextForSplit(name);
        } catch (PackageManager.NameNotFoundException e) {
            android.util.Log.w("Megler", "Component split is unavailable; using the base context", e);
            return base;
        }
    }
}
