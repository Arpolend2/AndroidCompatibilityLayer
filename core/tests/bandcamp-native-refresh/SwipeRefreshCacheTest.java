import android.view.View;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Map;
import megler.SwipeRefreshTarget;

public final class SwipeRefreshCacheTest {
    interface Nested {
        boolean start(View child, View target, int axes);
        void scroll(View target, int dx, int dy, int unusedX, int unusedY);
    }
    interface Inherited extends Nested {}
    static class Parent implements Inherited {
        public boolean start(View child, View target, int axes) { return false; }
        public void scroll(View target, int dx, int dy, int unusedX, int unusedY) {}
    }
    static class NotParent {}
    static class OtherParent extends Parent {}
    static class RunnableParent implements Runnable {
        public void run() {}
    }
    static class OtherRunnableParent extends RunnableParent {}

    public static void main(String[] args) throws Exception {
        Method nestedParent = SwipeRefreshTarget.class.getDeclaredMethod("nestedParent", Class.class);
        nestedParent.setAccessible(true);
        Field field = SwipeRefreshTarget.class.getDeclaredField("NESTED_PARENTS");
        field.setAccessible(true);
        Map<?, ?> cache = (Map<?, ?>) field.get(null);
        for (int i = 0; i < 10; ++i) {
            if (!((Boolean) nestedParent.invoke(null, Parent.class)) ||
                    ((Boolean) nestedParent.invoke(null, NotParent.class)) ||
                    cache.size() != 2) throw new AssertionError("incorrect cached class recognition");
        }
        Field interfacesField = SwipeRefreshTarget.class.getDeclaredField("NESTED_INTERFACES");
        interfacesField.setAccessible(true);
        Map<?, ?> interfaces = (Map<?, ?>) interfacesField.get(null);
        if (!Boolean.TRUE.equals(interfaces.get(Inherited.class)) ||
                !Boolean.TRUE.equals(interfaces.get(Nested.class)))
            throw new AssertionError("inherited interface recognition was not retained");
        if ((Boolean) nestedParent.invoke(null, RunnableParent.class) ||
                !Boolean.FALSE.equals(interfaces.get(Runnable.class)))
            throw new AssertionError("negative interface recognition was not retained");
        Field scans = null;
        long before = 0;
        if (Boolean.getBoolean("swipe.instrument")) {
            scans = SwipeRefreshTarget.class.getDeclaredField("testMethodScans");
            scans.setAccessible(true);
            before = scans.getLong(null);
        }
        if (!((Boolean) nestedParent.invoke(null, OtherParent.class)) ||
                ((Boolean) nestedParent.invoke(null, OtherRunnableParent.class)))
            throw new AssertionError("shared interface changed class recognition");
        if (scans != null && scans.getLong(null) != before)
            throw new AssertionError("shared interfaces were scanned again for another class");
        System.out.println("SwipeRefreshCacheTest passed");
    }
}
