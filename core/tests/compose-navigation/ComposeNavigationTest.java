package megler;

import android.app.Activity;
import android.content.Context;
import androidx.navigation.NavController;
import androidx.navigation3.runtime.NavBackStack;
import com.aurora.store.compose.navigation.Holder;
import dalvik.system.DexFile;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.ListIterator;

public final class ComposeNavigationTest {
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message + ": " + ViewRoot.events);
    }

    private static void expect(String... events) {
        require(ViewRoot.events.equals(Arrays.asList(events)), "unexpected transitions");
        ViewRoot.events.clear();
    }

    public static void main(String[] args) throws Exception {
        testDiscovery();
        if (args.length != 0 && args[0].equals("failure")) {
            Hooks.failClass = NavBackStack.class;
            ComposeNavigation.install(ComposeNavigationTest.class.getClassLoader());
            require(!Hooks.contexts.containsKey(NavBackStack.class), "failed hook not enabled");
            require(Hooks.contexts.containsKey(NavController.class), "other adapter remains available");
            testNavigation2();
            System.out.println("Compose hook failure fallback passed");
            return;
        }
        ComposeNavigation.install(ComposeNavigationTest.class.getClassLoader());
        require(Hooks.contexts.containsKey(NavBackStack.class), "Nav3 hook installed");
        require(Hooks.contexts.containsKey(NavController.class), "Nav2 hook installed");
        if (args.length != 0 && args[0].equals("nav2")) {
            testNavigation2();
            System.out.println("Compose Navigation 2 tests passed");
            return;
        }

        NavBackStack.Backing backing = new NavBackStack.Backing();
        Object home = new Object(), first = new Object(), second = new Object();
        backing.add(home);
        NavBackStack stack = new NavBackStack(backing);
        register(NavBackStack.class, stack, backing);
        try {
            register(NavBackStack.class, stack, null);
            throw new AssertionError("constructor failure was swallowed");
        } catch (InvocationTargetException e) {
            require(e.getCause() instanceof IllegalStateException, "constructor failure preserved");
        }
        Activity activity = new Activity();
        ComposeNavigation.beforeFrame(activity);
        expect();

        stack.add(first);
        ComposeNavigation.beforeFrame(activity);
        expect("push");
        ComposeNavigation.beforeFrame(activity);
        expect();
        stack.add(second);
        ComposeNavigation.beforeFrame(activity);
        expect("push");
        backing.subList(1, 3).clear();
        ComposeNavigation.beforeFrame(activity);
        expect("pop:2", "pop:1");
        backing.add(first);
        ComposeNavigation.beforeFrame(activity);
        expect("push");
        ListIterator<Object> iterator = backing.listIterator(1);
        iterator.next();
        iterator.set(second);
        ComposeNavigation.beforeFrame(activity);
        expect("reset");
        backing.add(first);
        backing.add(second);
        ComposeNavigation.beforeFrame(activity);
        expect("reset");

        NavBackStack.Backing otherBacking = new NavBackStack.Backing();
        otherBacking.add(home);
        NavBackStack other = new NavBackStack(otherBacking);
        register(NavBackStack.class, other, otherBacking);
        ComposeNavigation.beforeFrame(activity);
        expect("reset");
        otherBacking.add(first);
        ComposeNavigation.beforeFrame(activity);
        expect();

        testTracker();
        System.out.println("Compose navigation tests passed");
    }

    private static void testDiscovery() throws Exception {
        Method discovery = ComposeNavigation.class.getDeclaredMethod("findStoreStack", ClassLoader.class);
        discovery.setAccessible(true);
        DexFile.names = new String[]{Holder.class.getName()};
        require(discovery.invoke(null, ComposeNavigationTest.class.getClassLoader()) == Holder.Stack.class,
            "unique Store stack discovery");
        DexFile.names = new String[]{Holder.class.getName(), Holder.Another.class.getName()};
        require(discovery.invoke(null, ComposeNavigationTest.class.getClassLoader()) == null,
            "ambiguous Store stacks rejected");
    }

    private static void register(Class<?> type, Object receiver, Object argument) throws Exception {
        Hooks.callbacks.get(type).invoke(Hooks.contexts.get(type),
            new Object[]{new Object[]{receiver, argument}});
    }

    private static void testNavigation2() throws Exception {
        Context context = new Context();
        NavController controller = new NavController(context);
        register(NavController.class, controller, context);
        Activity activity = new Activity();
        Object home = new Object(), details = new Object();
        controller.replace(Arrays.asList(home));
        ComposeNavigation.beforeFrame(activity);
        expect();
        controller.replace(Arrays.asList(home, details));
        ComposeNavigation.beforeFrame(activity);
        expect("push");
        controller.replace(Arrays.asList(home));
        ComposeNavigation.beforeFrame(activity);
        expect("pop:1");
        controller.replace(Arrays.asList(home, details));
        ComposeNavigation.beforeFrame(activity);
        expect("push");
        controller.failRead = true;
        ComposeNavigation.beforeFrame(activity);
        expect("reset");
        controller.failRead = false;
        controller.replace(Arrays.asList(home));
        ComposeNavigation.beforeFrame(activity);
        expect();
    }

    private static void testTracker() {
        final ArrayList<String> events = new ArrayList<>();
        ComposeBackStackTracker tracker = new ComposeBackStackTracker(new ComposeBackStackTracker.Listener() {
            long token;
            public long push(Object owner) { events.add("push"); return ++token; }
            public void pop(Object owner, long value) { events.add("pop:" + value); }
            public void reset(Object owner) { events.add("reset"); }
        });
        Object activity = new Object(), otherActivity = new Object();
        Object a = new Object(), b = new Object();
        List<Object> stack = new ArrayList<>();
        stack.add(a);
        tracker.beforeFrame(activity, stack);
        stack.add(b);
        tracker.beforeFrame(activity, stack);
        stack.remove(1);
        tracker.beforeFrame(activity, stack);
        require(events.equals(Arrays.asList("push", "pop:1")), "push and pop");
        events.clear();
        tracker.beforeFrame(activity, null);
        require(events.equals(Arrays.asList("reset")), "lost stack invalidates history");
        events.clear();
        tracker.beforeFrame(otherActivity, stack);
        require(events.isEmpty(), "new activity starts without stale history");
        List<Object> tooDeep = new ArrayList<>();
        for (int i = 0; i < 257; i++) tooDeep.add(new Object());
        tracker.beforeFrame(otherActivity, tooDeep);
        require(events.equals(Arrays.asList("reset")), "oversized stack is invalidated");
    }
}
