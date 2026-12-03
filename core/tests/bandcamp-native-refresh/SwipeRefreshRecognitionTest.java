import android.animation.Animator;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.management.ManagementFactory;
import java.lang.ref.WeakReference;
import java.lang.reflect.Field;
import java.util.Map;
import megler.SwipeRefreshTarget;

public final class SwipeRefreshRecognitionTest {
    public interface Nested {
        boolean start(View child, View target, int axes);
        void scroll(View target, int dx, int dy, int unusedX, int unusedY);
    }
    public interface Inherited extends Nested {}
    static class Ring { Paint one, two; RectF rect; Path path; }
    static class BadRing { Paint one; RectF rect; Path path; }
    static class Circle extends Drawable implements Animatable { Animator animator; Ring ring; }
    static class OtherCircle extends Circle {}
    static class BadCircle extends Drawable implements Animatable { Animator animator; BadRing ring; }
    static class Animated extends Drawable implements Animatable {}
    static class ParentBase extends ViewGroup implements Inherited {
        ImageView indicator;
        Drawable drawable;
        public boolean start(View child, View target, int axes) { return false; }
        public void scroll(View target, int dx, int dy, int unusedX, int unusedY) {}
    }
    static class Parent extends ParentBase {
        ImageView extraIndicator;
        Drawable extraDrawable;
        static ImageView ignored;
    }
    static class NotParent extends ViewGroup { ImageView indicator; Drawable drawable; }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static Parent parent() {
        Parent parent = new Parent();
        parent.indicator = new ImageView();
        parent.drawable = new Circle();
        parent.indicator.drawable = parent.drawable;
        parent.children = new View[] { new View(), parent.indicator };
        return parent;
    }

    private static Map<?, ?> cache(String name) throws Exception {
        Field field = SwipeRefreshTarget.class.getDeclaredField(name);
        field.setAccessible(true);
        return (Map<?, ?>) field.get(null);
    }

    private static void recognition(boolean optimized) throws Exception {
        Parent p = parent();
        check(SwipeRefreshTarget.findIndicator(p) == p.indicator, "inherited positive");
        NotParent other = new NotParent();
        other.children = p.children;
        check(SwipeRefreshTarget.findIndicator(other) == null, "missing nested parent");
        p.indicator.drawable = new BadCircle();
        check(SwipeRefreshTarget.findIndicator(p) == null, "incomplete ring");
        p.indicator.drawable = new Drawable();
        check(SwipeRefreshTarget.findIndicator(p) == null, "non-animated drawable");
        p.indicator.drawable = new OtherCircle();
        check(SwipeRefreshTarget.findIndicator(p) == null, "changed drawable reference");
        p.drawable = p.indicator.drawable;
        check(SwipeRefreshTarget.findIndicator(p) == p.indicator, "inherited drawable shape");
        p.extraIndicator = p.indicator;
        check(SwipeRefreshTarget.findIndicator(p) == null, "ambiguous indicator references");
        p.extraIndicator = null;
        p.extraDrawable = p.drawable;
        check(SwipeRefreshTarget.findIndicator(p) == null, "ambiguous drawable references");
        p.extraDrawable = null;
        ImageView second = new ImageView();
        second.drawable = new Animated();
        p.children[0] = second;
        check(SwipeRefreshTarget.findIndicator(p) == null, "second animated child");
        p.children[0] = new View();
        p.children = new View[] { p.indicator };
        check(SwipeRefreshTarget.findIndicator(p) == null, "changed child count");
        ImageView replacement = new ImageView();
        replacement.drawable = p.drawable;
        p.children = new View[] { new View(), replacement };
        check(SwipeRefreshTarget.findIndicator(p) == null, "changed indicator reference");
        p.indicator = replacement;
        check(SwipeRefreshTarget.findIndicator(p) == replacement, "replacement indicator");
        if (optimized) {
            Map<?, ?> fields = cache("PARENT_FIELDS");
            Object value = fields.get(Parent.class);
            check(value instanceof WeakReference, "field values must not strongly retain classes");
            WeakReference<?> reference = (WeakReference<?>) value;
            Object retained = reference.get();
            check(retained != null, "cached fields available");
            for (int i = 0; i < 10; ++i) {
                check(SwipeRefreshTarget.findIndicator(p) == replacement, "cached recognition");
                check(reference.get() == retained, "cached fields reused");
            }
            reference.clear();
            check(SwipeRefreshTarget.findIndicator(p) == replacement, "cleared weak value rebuilt");
            check(fields.get(Parent.class) != reference, "field metadata replaced");
            check(Boolean.TRUE.equals(cache("CIRCULAR_DRAWABLES").get(OtherCircle.class)),
                    "positive drawable shape cached");
            check(Boolean.FALSE.equals(cache("CIRCULAR_DRAWABLES").get(BadCircle.class)),
                    "negative drawable shape cached");
            check(Boolean.TRUE.equals(cache("RING_TYPES").get(Ring.class)), "ring shape cached");
            cache("NESTED_PARENTS").clear();
            cache("CIRCULAR_DRAWABLES").clear();
            cache("RING_TYPES").clear();
            fields.clear();
            check(SwipeRefreshTarget.findIndicator(p) == replacement, "cleared caches rebuilt");
        }
    }

    private static WeakReference<?>[] unloadableClass() throws Exception {
        byte[] bytes;
        try (InputStream input = SwipeRefreshRecognitionTest.class.getResourceAsStream("/UnloadableParent.class");
             ByteArrayOutputStream output = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[1024];
            int count;
            while ((count = input.read(buffer)) != -1) output.write(buffer, 0, count);
            bytes = output.toByteArray();
        }
        ClassLoader loader = new ClassLoader(SwipeRefreshRecognitionTest.class.getClassLoader()) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (!name.equals("UnloadableParent")) return super.loadClass(name, resolve);
                synchronized (getClassLoadingLock(name)) {
                    Class<?> type = findLoadedClass(name);
                    if (type == null) type = defineClass(name, bytes, 0, bytes.length);
                    if (resolve) resolveClass(type);
                    return type;
                }
            }
        };
        Class<?> type = loader.loadClass("UnloadableParent");
        ViewGroup p = (ViewGroup) type.getDeclaredConstructor().newInstance();
        ImageView indicator = new ImageView();
        Drawable drawable = new Circle();
        indicator.drawable = drawable;
        p.children = new View[] { new View(), indicator };
        type.getField("indicator").set(p, indicator);
        type.getField("drawable").set(p, drawable);
        check(SwipeRefreshTarget.findIndicator(p) == indicator, "unloadable parent recognition");
        return new WeakReference<?>[] { new WeakReference<>(loader), new WeakReference<>(type) };
    }

    private static void classLifecycle() throws Exception {
        WeakReference<?>[] refs = unloadableClass();
        for (int i = 0; i < 30 && (refs[0].get() != null || refs[1].get() != null); ++i) {
            System.gc();
            Thread.sleep(20);
        }
        check(refs[0].get() == null && refs[1].get() == null, "cache retains class loader");
    }

    private static void benchmark(boolean optimized) throws Exception {
        Parent p = parent();
        for (int i = 0; i < 50000; ++i) {
            if (SwipeRefreshTarget.findIndicator(p) != p.indicator) throw new AssertionError();
        }
        Field scans = null;
        Field access = null;
        if (Boolean.getBoolean("swipe.instrument")) {
            scans = SwipeRefreshTarget.class.getDeclaredField("testFieldScans");
            access = SwipeRefreshTarget.class.getDeclaredField("testAccessCalls");
            scans.setAccessible(true);
            access.setAccessible(true);
            scans.setLong(null, 0);
            access.setLong(null, 0);
        }
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "thread allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId();
        long bytesBefore = bean.getThreadAllocatedBytes(id);
        long start = System.nanoTime();
        int count = 200000;
        for (int i = 0; i < count; ++i) {
            if (SwipeRefreshTarget.findIndicator(p) != p.indicator) throw new AssertionError();
        }
        long elapsed = System.nanoTime() - start;
        long bytes = bean.getThreadAllocatedBytes(id) - bytesBefore;
        System.out.printf("recognition: %.1f ns/call, %.1f bytes/call (%d calls)%n",
                (double) elapsed / count, (double) bytes / count, count);
        if (scans != null) {
            long scanCount = scans.getLong(null);
            long accessCount = access.getLong(null);
            System.out.printf("reflection: %d getDeclaredFields, %d setAccessible (%d calls)%n",
                    scanCount, accessCount, count);
            check(optimized ? scanCount == 0 && accessCount == 0 :
                    scanCount > 0 && accessCount > 0, "reflection instrumentation");
        }
    }

    public static void main(String[] args) throws Exception {
        boolean optimized = args.length == 0;
        recognition(optimized);
        classLifecycle();
        benchmark(optimized);
        System.out.println("SwipeRefreshRecognitionTest passed");
    }
}
