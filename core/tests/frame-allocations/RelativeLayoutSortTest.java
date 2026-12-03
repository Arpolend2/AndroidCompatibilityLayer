package android.widget;

import android.content.Context;
import android.content.ContextWrapper;
import android.view.View;
import java.lang.management.ManagementFactory;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

public final class RelativeLayoutSortTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void sort(Method method, RelativeLayout layout) throws Exception {
        try { method.invoke(layout); }
        catch (InvocationTargetException e) {
            if (e.getCause() instanceof IllegalStateException) throw (IllegalStateException) e.getCause();
            throw e;
        }
    }

    private static int position(View[] views, View wanted) {
        for (int i = 0; i < views.length; i++) if (views[i] == wanted) return i;
        return -1;
    }

    public static void main(String[] args) throws Exception {
        Context context = new ContextWrapper(null);
        RelativeLayout layout = new RelativeLayout(context);
        View a = new View(context), b = new View(context), c = new View(context);
        a.setId(101); b.setId(102); c.setId(103);
        RelativeLayout.LayoutParams pa = new RelativeLayout.LayoutParams(10, 10);
        RelativeLayout.LayoutParams pb = new RelativeLayout.LayoutParams(10, 10);
        RelativeLayout.LayoutParams pc = new RelativeLayout.LayoutParams(10, 10);
        pb.addRule(RelativeLayout.RIGHT_OF, 101);
        pc.addRule(RelativeLayout.BELOW, 102);
        layout.addView(a, pa); layout.addView(b, pb); layout.addView(c, pc);
        Method method = RelativeLayout.class.getDeclaredMethod("sortChildren");
        method.setAccessible(true);
        Field horizontal = RelativeLayout.class.getDeclaredField("mSortedHorizontal");
        Field vertical = RelativeLayout.class.getDeclaredField("mSortedVertical");
        horizontal.setAccessible(true); vertical.setAccessible(true);
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), a) < position((View[]) horizontal.get(layout), b), "horizontal dependency");
        check(position((View[]) vertical.get(layout), b) < position((View[]) vertical.get(layout), c), "vertical dependency");
        pb.getRules()[RelativeLayout.RIGHT_OF] = 103;
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), c) < position((View[]) horizontal.get(layout), b), "direct rule mutation");
        c.setId(104);
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), b) < position((View[]) horizontal.get(layout), c), "changed anchor id");
        pa.addRule(RelativeLayout.RIGHT_OF, 102);
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), b) < position((View[]) horizontal.get(layout), a), "changed id and rule");
        pb.addRule(RelativeLayout.RIGHT_OF, 101);
        boolean cycle = false;
        try { sort(method, layout); } catch (IllegalStateException expected) { cycle = true; }
        check(cycle, "cycle detected after cached sort");
        pb.removeRule(RelativeLayout.RIGHT_OF);
        sort(method, layout);
        layout.removeView(c);
        layout.addView(c, 0, pc);
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), c) == 0, "child reorder");
        layout.removeView(c);
        View replacement = new View(context);
        replacement.setId(104);
        layout.addView(replacement, 0, pc);
        sort(method, layout);
        check(position((View[]) horizontal.get(layout), replacement) == 0
                && position((View[]) horizontal.get(layout), c) < 0, "child replacement");
        for (int i = 0; i < 10000; i++) sort(method, layout);
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), before = bean.getThreadAllocatedBytes(id);
        int count = 30000;
        for (int i = 0; i < count; i++) sort(method, layout);
        long bytes = bean.getThreadAllocatedBytes(id) - before;
        System.out.printf("unchanged dependency sort: %.1f bytes/call (%d calls)%n", (double) bytes / count, count);
        System.out.println("RelativeLayoutSortTest passed");
    }
}
