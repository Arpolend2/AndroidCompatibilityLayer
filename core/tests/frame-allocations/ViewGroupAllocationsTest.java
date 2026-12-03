package android.view;

import android.graphics.Canvas;
import java.lang.management.ManagementFactory;
import java.lang.reflect.Field;
import java.util.Arrays;
import java.util.Random;

/** Exercise the real dispatchDraw, with drawing/native initialization excluded from the allocation counter. */
public final class ViewGroupAllocationsTest {
    private static final boolean BASELINE = Boolean.getBoolean("frame.allocations.baseline");
    private static final sun.misc.Unsafe UNSAFE;
    private static int checks;
    static {
        try {
            Field field = sun.misc.Unsafe.class.getDeclaredField("theUnsafe");
            field.setAccessible(true);
            UNSAFE = (sun.misc.Unsafe) field.get(null);
        } catch (ReflectiveOperationException e) { throw new ExceptionInInitializerError(e); }
    }
    private static final class Child extends View {
        int id;
        float z;
        Child() { super(null); }
        @Override public float getZ() { return z; }
        @Override public int getVisibility() { return VISIBLE; }
    }
    private static final class Group extends ViewGroup {
        int[] seen;
        int used;
        boolean customOrder, mutate, reenter, fail;
        View[] replacement;
        Group() { super(null); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
        @Override protected int getChildDrawingOrder(int count, int position) { return customOrder ? count - 1 - position : position; }
        @Override public long getDrawingTime() { return 0; }
        @Override protected boolean drawChild(Canvas canvas, View view, long time) {
            Child child = (Child) view;
            if (seen != null) seen[used++] = child.id;
            if (child.id == 0 && mutate) {
                mutate = false;
                try { children(this, replacement); }
                catch (ReflectiveOperationException e) { throw new AssertionError(e); }
                if (reenter) dispatchDraw(canvas);
                if (fail) throw new IllegalStateException("test draw");
            }
            return false;
        }
        void frame(Canvas canvas) { used = 0; dispatchDraw(canvas); }
    }
    private static void check(boolean value, String message) {
        checks++;
        if (!value) throw new AssertionError(message);
    }
    private static void set(Object object, Class<?> owner, String name, Object value) throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name); field.setAccessible(true); field.set(object, value);
    }
    private static Object get(Object object, Class<?> owner, String name) throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name); field.setAccessible(true); return field.get(object);
    }
    private static void children(Group group, View[] children) throws ReflectiveOperationException {
        set(group, ViewGroup.class, "mChildren", children);
        set(group, ViewGroup.class, "mChildrenCount", children.length);
    }
    private static View[] list(int count) throws InstantiationException {
        View[] result = new View[count];
        for (int i = 0; i < count; i++) {
            Child child = (Child) UNSAFE.allocateInstance(Child.class);
            child.id = i; result[i] = child;
        }
        return result;
    }
    private static void orderTests(Group group, Canvas canvas) throws Exception {
        final View[] kids = list(80);
        children(group, kids);
        group.seen = new int[200];
        group.frame(canvas);
        for (int i = 0; i < kids.length; i++) check(group.seen[i] == i, "default drawing order");
        Random random = new Random(42);
        for (int round = 0; round < 20; round++) {
            group.customOrder = round % 2 == 0;
            set(group, ViewGroup.class, "mChildrenDrawingOrder", group.customOrder);
            for (View child : kids) ((Child) child).z = random.nextInt(7) - 3;
            ((Child) kids[0]).z = Float.NaN;
            ((Child) kids[1]).z = -0.0f;
            ((Child) kids[2]).z = +0.0f;
            Integer[] reference = new Integer[kids.length];
            for (int i = 0; i < kids.length; i++) reference[i] = group.customOrder ? kids.length - 1 - i : i;
            Arrays.sort(reference, (a, b) -> Float.compare(kids[a].getZ(), kids[b].getZ()));
            group.frame(canvas);
            for (int i = 0; i < kids.length; i++) check(group.seen[i] == reference[i], "stable Z ordering including ties/NaN/signed zero");
        }
        group.customOrder = false;
        set(group, ViewGroup.class, "mChildrenDrawingOrder", false);
        View[] small = list(3);
        children(group, small);
        group.replacement = list(5);
        group.mutate = true;
        group.frame(canvas);
        check(group.used == 3 && group.seen[0] == 0 && group.seen[1] == 1 && group.seen[2] == 2, "child mutation preserves snapshot");
        group.frame(canvas);
        check(group.used == 5, "next frame observes added children");

        children(group, small);
        group.mutate = group.reenter = true;
        group.frame(canvas);
        check(group.used == 8 && group.seen[6] == 1 && group.seen[7] == 2, "reentrant draw preserves outer snapshot");
        View[] snapshot = (View[]) get(group, ViewGroup.class, "mDrawChildren");
        for (View child : snapshot) check(child == null, "released snapshot retains no views");

        children(group, small);
        group.mutate = group.fail = true; group.reenter = false;
        try { group.frame(canvas); throw new AssertionError("draw exception swallowed"); }
        catch (IllegalStateException expected) { check(expected.getMessage().equals("test draw"), "draw exception propagated"); }
        check(!(Boolean) get(group, ViewGroup.class, "mDrawSnapshotInUse"), "failed draw releases buffers");
        group.fail = false;
        group.frame(canvas);
        check(group.used == 5, "draw after failure works");
    }
    private static void benchmark(Group group, Canvas canvas, String name) {
        group.seen = null;
        com.sun.management.ThreadMXBean memory = (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        if (!memory.isThreadAllocatedMemorySupported()) throw new AssertionError("allocation counters unavailable");
        memory.setThreadAllocatedMemoryEnabled(true);
        long thread = Thread.currentThread().getId();
        for (int i = 0; i < 20000; i++) group.frame(canvas);
        long before = memory.getThreadAllocatedBytes(thread);
        for (int i = 0; i < 20000; i++) group.frame(canvas);
        double bytes = (memory.getThreadAllocatedBytes(thread) - before) / 20000.0;
        System.out.printf("%s: %.2f bytes/frame%n", name, bytes);
        if (!BASELINE) check(bytes <= 1, name + " allocation budget exceeded");
    }
    public static void main(String[] args) throws Exception {
        Group group = (Group) UNSAFE.allocateInstance(Group.class);
        Canvas canvas = (Canvas) UNSAFE.allocateInstance(Canvas.class);
        if (!BASELINE) orderTests(group, canvas);
        View[] kids = list(80);
        children(group, kids);
        benchmark(group, canvas, "ViewGroup 80 children, Z=0");
        for (int i = 0; i < kids.length; i++) ((Child) kids[i]).z = i % 4;
        benchmark(group, canvas, "ViewGroup 80 children, mixed Z");
        System.out.println("ViewGroup allocations: " + checks + " checks passed" + (BASELINE ? " (baseline measurement only)" : ""));
    }
}
