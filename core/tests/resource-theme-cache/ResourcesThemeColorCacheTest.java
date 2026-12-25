package android.content.res;

import android.util.TypedValue;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.HashMap;
import sun.misc.Unsafe;

public final class ResourcesThemeColorCacheTest {
    private static final int RESOURCE_ID = 0x7f060001;

    private static final class CountingResources extends Resources {
        int xmlLoads;

        CountingResources() { super((ClassLoader) null); }

        @Override public XmlResourceParser meglerXml(String path, int id) {
            xmlLoads++;
            throw new NotFoundException("Synthetic host cache miss");
        }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static Unsafe unsafe() throws Exception {
        Field field = Unsafe.class.getDeclaredField("theUnsafe");
        field.setAccessible(true);
        return (Unsafe) field.get(null);
    }

    private static void setField(Object target, String name, Object value) throws Exception {
        Field field = target.getClass().getDeclaredField(name);
        field.setAccessible(true);
        field.set(target, value);
    }

    private static long generation(ResourcesImpl impl) throws Exception {
        try {
            Field field = ResourcesImpl.class.getDeclaredField("mCacheGeneration");
            field.setAccessible(true);
            return field.getLong(impl);
        } catch (NoSuchFieldException baseline) {
            return 0;
        }
    }

    private static boolean cacheApi(Resources.Theme theme, int id, ColorStateList value, long generation) throws Exception {
        try {
            Method method = theme.getClass().getDeclaredMethod(
                    "meglerPutColorStateList", int.class, ColorStateList.class, long.class);
            method.setAccessible(true);
            method.invoke(theme, id, value, generation);
            return true;
        } catch (NoSuchMethodException baseline) {
            return false;
        }
    }

    private static ColorStateList load(CountingResources resources, TypedValue value, Resources.Theme theme) {
        try {
            return resources.loadColorStateList(value, RESOURCE_ID, theme);
        } catch (Resources.NotFoundException expected) {
            return null;
        }
    }

    private static void runBaseline(CountingResources resources, TypedValue value, Resources.Theme theme) {
        for (int i = 0; i < 3; i++) check(load(resources, value, theme) == null, "uncached XML load should reach parser");
        check(resources.xmlLoads == 3, "baseline repeats XML loads");
        System.out.println("baseline: repeated themed lookup reached XML " + resources.xmlLoads + " times");
    }

    private static void runCached(CountingResources resources, ResourcesImpl impl, TypedValue value,
            Resources.Theme theme, ColorStateList color) throws Exception {
        long generation = generation(impl);
        check(cacheApi(theme, RESOURCE_ID, color, generation), "theme color cache API");
        for (int i = 0; i < 3; i++)
            check(load(resources, value, theme) == color, "cached themed lookup returns same color state list");
        check(resources.xmlLoads == 0, "warm cache avoids XML reads and inflation");

        impl.meglerFlush();
        check(load(resources, value, theme) == null, "resource flush invalidates cached value");
        check(resources.xmlLoads == 1, "resource flush reaches XML parser");

        generation = generation(impl);
        check(cacheApi(theme, RESOURCE_ID, color, generation), "reseed after generation change");
        theme.setTo(resources.newTheme());
        check(load(resources, value, theme) == null, "theme replacement invalidates cached value");
        check(resources.xmlLoads == 2, "theme change reaches XML parser");
        System.out.println("optimized: warm repeated lookup reached XML 0 times; resource/theme invalidations each reloaded");
    }

    private static void testThemeSnapshots(CountingResources resources) throws Exception {
        Resources.Theme first = resources.newTheme(), second = resources.newTheme();
        Resources.Theme shared = resources.newTheme(), snapshot = resources.newTheme();
        Field originsField = first.getClass().getDeclaredField("mAttrOrigins");
        originsField.setAccessible(true);
        for (Resources.Theme theme : new Resources.Theme[] { first, second }) {
            int marker = theme == first ? 1 : 2;
            android.util.SparseIntArray origins = (android.util.SparseIntArray) originsField.get(theme);
            for (int i = 1; i <= 256; i++) {
                TypedValue v = new TypedValue();
                v.type = TypedValue.TYPE_INT_DEC;
                v.data = marker;
                theme.mAttrs.put(i, v);
                origins.put(i, marker);
            }
        }
        shared.setTo(first);
        java.util.concurrent.atomic.AtomicReference<Throwable> failure = new java.util.concurrent.atomic.AtomicReference<>();
        Thread writer = new Thread(() -> {
            try {
                for (int i = 0; i < 2000; i++) shared.setTo((i & 1) == 0 ? second : first);
            } catch (Throwable t) { failure.set(t); }
        });
        writer.start();
        try {
            for (int n = 0; n < 2000; n++) {
                snapshot.setTo(shared);
                android.util.SparseIntArray origins = (android.util.SparseIntArray) originsField.get(snapshot);
                int marker = snapshot.mAttrs.get(1).data;
                for (int i = 1; i <= 256; i++)
                    check(snapshot.mAttrs.get(i).data == marker && origins.get(i) == marker,
                            "theme copy must retain one coherent set of values and origins");
            }
        } finally {
            writer.join();
        }
        if (failure.get() != null) throw new AssertionError("theme writer failed", failure.get());
    }

    public static void main(String[] args) throws Exception {
        boolean baseline = args.length != 0 && "baseline".equals(args[0]);
        CountingResources resources = new CountingResources();
        ResourcesImpl impl = (ResourcesImpl) unsafe().allocateInstance(ResourcesImpl.class);
        setField(impl, "mColorCache", new HashMap<Integer, ColorStateList>());
        setField(impl, "mDrawableCache", new HashMap<Integer, android.graphics.drawable.Drawable.ConstantState>());
        setField(impl, "mFontCache", new HashMap<Integer, android.graphics.Typeface>());
        Field resourcesImpl = Resources.class.getDeclaredField("mResourcesImpl");
        resourcesImpl.setAccessible(true);
        resourcesImpl.set(resources, impl);

        Resources.Theme theme = resources.newTheme();
        TypedValue value = new TypedValue();
        value.type = TypedValue.TYPE_STRING;
        value.string = "res/color/host-test.xml";
        ColorStateList color = ColorStateList.valueOf(0xff123456);

        boolean hasCache = cacheApi(theme, RESOURCE_ID, color, generation(impl));
        if (baseline) {
            check(!hasCache, "baseline source must not contain the themed color cache");
            resources.xmlLoads = 0;
            runBaseline(resources, value, theme);
        } else {
            check(hasCache, "optimized source must contain the themed color cache");
            resources.xmlLoads = 0;
            runCached(resources, impl, value, theme, color);
            testThemeSnapshots(resources);
        }
    }
}
