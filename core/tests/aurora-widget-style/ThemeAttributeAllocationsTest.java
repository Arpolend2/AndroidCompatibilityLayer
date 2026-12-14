package android.content.res;

import android.util.TypedValue;
import java.lang.management.ManagementFactory;

public final class ThemeAttributeAllocationsTest {
    private static final int STYLE = 0x7f030001, FIRST = 0x7f040100, ALIAS = 0x7f040400;
    private static final int REFERENCE = 0x7f050000, REFERENCE_ALIAS = 0x7f040500;
    private static final class FakeResources extends Resources {
        final Bag bag = new Bag();
        FakeResources() { super((ClassLoader) null); }
        @Override public Bag meglerBag(int id) { return id == STYLE ? bag : null; }
        @Override public boolean meglerValue(int id, TypedValue out, boolean resolveRefs) {
            if (id < REFERENCE || id >= REFERENCE + 64) return super.meglerValue(id, out, resolveRefs);
            check(out.type == 0 && out.data == 0 && out.assetCookie == 0 && out.resourceId == 0
                    && out.density == 0 && out.changingConfigurations == 0
                    && out.sourceResourceId == 0 && out.string == null && !out.usesFeatureFlags,
                    "resource scratch value was not cleared");
            int index = id - REFERENCE;
            out.type = index % 3 == 0 ? TypedValue.TYPE_ATTRIBUTE : TypedValue.TYPE_INT_DEC;
            out.data = index % 3 == 0 ? REFERENCE_ALIAS : index;
            if ((index & 1) == 0) {
                out.assetCookie = out.resourceId = out.density = out.changingConfigurations =
                        out.sourceResourceId = 1;
                out.string = "previous value";
                out.usesFeatureFlags = true;
            }
            return true;
        }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        FakeResources resources = new FakeResources();
        for (int i = 0; i < 512; i++)
            resources.bag.put(FIRST + i, TypedValue.TYPE_INT_DEC, i, null, 0, STYLE);
        resources.bag.put(ALIAS, TypedValue.TYPE_ATTRIBUTE, FIRST + 42, null, 0, STYLE);
        Resources.Theme theme = resources.newTheme();
        theme.applyStyle(STYLE, true);
        TypedValue value = new TypedValue();
        check(theme.resolveAttribute(ALIAS, value, false) && value.data == 42, "attribute chain");
        Resources.Theme copy = resources.newTheme();
        copy.setTo(theme);
        resources.bag.put(FIRST + 42, TypedValue.TYPE_INT_DEC, 1234, null, 0, STYLE);
        theme.applyStyle(STYLE, false);
        check(theme.resolveAttribute(ALIAS, value, false) && value.data == 42, "force false");
        theme.applyStyle(STYLE, true);
        check(theme.resolveAttribute(ALIAS, value, false) && value.data == 1234, "force true");
        check(copy.resolveAttribute(ALIAS, value, false) && value.data == 42, "independent copied map");
        copy.rebase();
        check(copy.resolveAttribute(ALIAS, value, false) && value.data == 1234, "rebase");

        int[] attrs = new int[64];
        for (int i = 0; i < attrs.length; i++) attrs[i] = FIRST + i * 7;
        TypedArray active = theme.obtainStyledAttributes(attrs);
        TypedArray concurrent = theme.obtainStyledAttributes(attrs);
        check(active != concurrent, "an active TypedArray was reused");
        active.recycle();
        concurrent.recycle();
        TypedArray reused = theme.obtainStyledAttributes(new int[attrs.length]);
        if (Boolean.parseBoolean(System.getProperty("megler.typedarray.pool", "true")))
            check(reused == active, "a recycled TypedArray was not reused");
        check(reused.length() == attrs.length && !reused.hasValue(0), "reused TypedArray retained prior values");
        reused.recycle();
        TypedArray resized = theme.obtainStyledAttributes(new int[] { FIRST + 600 });
        check(resized.length() == 1 && !resized.hasValue(0), "resized TypedArray retained prior values");
        resized.recycle();
        for (int i = 0; i < 10000; i++) theme.obtainStyledAttributes(attrs).recycle();
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), before = bean.getThreadAllocatedBytes(id);
        long start = System.nanoTime();
        int count = 30000;
        for (int i = 0; i < count; i++) {
            TypedArray values = theme.obtainStyledAttributes(attrs);
            if (values.getInt(6, -1) != 1234) throw new AssertionError("incorrect resolved value");
            values.recycle();
        }
        long elapsed = System.nanoTime() - start;
        long bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("theme: %.1f ns/call, %.1f bytes/call (%d attributes, %d calls)%n",
                (double) elapsed / count, (double) bytes / count, attrs.length, count);

        resources.bag.put(REFERENCE_ALIAS, TypedValue.TYPE_INT_DEC, 909, null, 0, STYLE);
        for (int i = 0; i < attrs.length; i++)
            resources.bag.put(attrs[i], TypedValue.TYPE_REFERENCE, REFERENCE + i, null, 0, STYLE);
        theme.applyStyle(STYLE, true);
        for (int i = 0; i < 10000; i++) theme.obtainStyledAttributes(attrs).recycle();
        before = bean.getThreadAllocatedBytes(id);
        start = System.nanoTime();
        for (int i = 0; i < count; i++) {
            TypedArray values = theme.obtainStyledAttributes(attrs);
            for (int j = 0; j < attrs.length; j++)
                check(values.getInt(j, -1) == (j % 3 == 0 ? 909 : j), "incorrect referenced value");
            values.recycle();
        }
        elapsed = System.nanoTime() - start;
        bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("referenced theme: %.1f ns/call, %.1f bytes/call (%d attributes, %d calls)%n",
                (double) elapsed / count, (double) bytes / count, attrs.length, count);
        System.out.println("ThemeAttributeAllocationsTest passed");
    }
}
