package android.app;

import android.view.View;
import android.view.ViewGroup;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Arrays;
import megler.AppRunner;
import megler.Native;
import megler.ViewRoot;
import sun.misc.Unsafe;

public final class FragmentNavigationTest {
    private static final Unsafe UNSAFE;
    private static final Method FRAME;
    private static final Field PARENT;
    static {
        try {
            Field unsafe = Unsafe.class.getDeclaredField("theUnsafe");
            unsafe.setAccessible(true);
            UNSAFE = (Unsafe) unsafe.get(null);
            FRAME = ViewRoot.class.getDeclaredMethod("activityFrame", boolean.class);
            FRAME.setAccessible(true);
            PARENT = View.class.getDeclaredField("mParent");
            PARENT.setAccessible(true);
        } catch (ReflectiveOperationException e) { throw new ExceptionInInitializerError(e); }
    }
    // Bypass native UI constructors only for fixtures; the real transaction and frame-tracking code runs unchanged.
    private static <T> T allocate(Class<T> type) {
        try { return type.cast(UNSAFE.allocateInstance(type)); }
        catch (InstantiationException e) { throw new AssertionError(e); }
    }
    private static void field(String name, Object value) {
        try {
            Field f = ViewRoot.class.getDeclaredField(name);
            f.setAccessible(true);
            f.set(null, value);
        } catch (ReflectiveOperationException e) { throw new AssertionError(e); }
    }
    private static void render(Activity activity) {
        AppRunner.current = activity;
        try { FRAME.invoke(null, true); }
        catch (ReflectiveOperationException e) { throw new AssertionError(e); }
        field("sPresentedAny", true);
    }
    private static void require(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }
    public static final class Host extends Activity {
        Container container;
        public View findViewById(int id) { return container; }
        public android.view.LayoutInflater getLayoutInflater() { return null; }
        public void onAttachFragment(Fragment fragment) {}
    }
    public static class Surface extends View {
        boolean shown;
        private Surface() { super(null); }
        public int getVisibility() { return View.VISIBLE; }
        public boolean isShown() { return shown; }
    }
    public static final class Container extends ViewGroup {
        private Container() { super(null); }
        protected void onLayout(boolean changed, int left, int top, int right, int bottom) {}
        public void addView(View child) {
            try { PARENT.set(child, this); }
            catch (IllegalAccessException e) { throw new AssertionError(e); }
        }
        public void removeView(View child) {
            try { PARENT.set(child, null); }
            catch (IllegalAccessException e) { throw new AssertionError(e); }
        }
    }
    public static final class Page extends Fragment {
        boolean headless, fail, shown = true;
        Runnable create;
        public View onCreateView(android.view.LayoutInflater inflater, ViewGroup container, android.os.Bundle state) {
            Native.events.add("create");
            if (create != null) create.run();
            if (fail) throw new IllegalStateException("fixture create failure");
            if (headless) return null;
            Surface view = allocate(Surface.class);
            view.shown = shown;
            return view;
        }
        public void onDestroyView() { Native.events.add("destroy"); }
    }
    private static final class Fixture {
        final Host host = allocate(Host.class);
        final FragmentManager manager;
        final Page old = new Page();
        Fixture(boolean presented) {
            AppRunner.current = null;
            AppRunner.stack.clear();
            field("sFrameActivity", null);
            field("sActivityFrameGeneration", 0);
            field("sFrameRevision", 0L);
            field("sPresentedAny", false);
            host.container = allocate(Container.class);
            try {
                Field state = Activity.class.getDeclaredField("mFragmentHost");
                state.setAccessible(true);
                state.set(host, FragmentManager.HOST_CREATED);
            } catch (ReflectiveOperationException e) { throw new AssertionError(e); }
            manager = new FragmentManager(host);
            manager.beginTransaction().add(1, old).commit();
            manager.executePendingTransactions();
            if (presented) render(host);
            Native.observer = null;
            Native.events.clear();
        }
        void replace(Page next, boolean backStack) {
            FragmentTransaction tx = manager.beginTransaction().replace(1, next);
            if (backStack) tx.addToBackStack(null);
            tx.commit();
            manager.executePendingTransactions();
        }
        void noCapture(String name) {
            require(!Native.events.contains("capture"), name + " must use blur");
        }
    }
    public static void main(String[] args) {
        Fixture f = new Fixture(true);
        Page next = new Page();
        final Fixture committed = f;
        final Page committedPage = next;
        Native.observer = () -> require(committed.manager.getBackStackEntryCount() == 1 &&
            committed.old.mView == null && committedPage.mView != null, "capture before committed view change");
        f.replace(next, true);
        require(Native.events.equals(Arrays.asList("wait", "destroy", "create", "wait", "capture")),
            "wait/commit/capture ordering: " + Native.events);
        Native.events.clear();
        f.manager.beginTransaction().runOnCommit(() -> {}).commit();
        f.manager.executePendingTransactions();
        require(Native.events.isEmpty(), "non-view transaction must preserve the frame");
        require(f.manager.popBackStackImmediate(), "back stack pop");
        require(Native.events.get(Native.events.size() - 1).equals("pop:1"), "pop advances the previous-page chain");
        require(f.old.mView != null && f.manager.getBackStackEntryCount() == 0, "restored old fragment");

        f = new Fixture(true);
        f.replace(new Page(), true);
        render(f.host);
        f.replace(new Page(), true);
        render(f.host);
        Native.events.clear();
        require(f.manager.popBackStackImmediate() && f.manager.popBackStackImmediate(),
            "two fragment entries must pop");
        require(java.util.Collections.frequency(Native.events, "pop:1") == 2,
            "each fragment pop advances one history entry: " + Native.events);

        f = new Fixture(true);
        Host a = f.host, b = allocate(Host.class), c = allocate(Host.class);
        AppRunner.stack.add(a);
        AppRunner.stack.add(b);
        render(b);
        AppRunner.stack.add(c);
        render(c);
        Native.events.clear();
        AppRunner.stack.remove(c);
        AppRunner.stack.remove(b);
        render(a);
        require(Native.events.contains("pop:2"), "skipped Activities must pop both scenes");

        f = new Fixture(true);
        a = f.host; b = allocate(Host.class);
        AppRunner.stack.add(a);
        f.replace(new Page(), true);
        render(a);
        AppRunner.stack.add(b);
        render(b);
        Native.events.clear();
        AppRunner.stack.remove(b);
        render(a);
        require(f.manager.popBackStackImmediate(), "fragment pop after returning from another Activity");
        require(java.util.Collections.frequency(Native.events, "pop:1") == 2,
            "mixed Activity and fragment history must pop in order: " + Native.events);

        f = new Fixture(false); f.replace(new Page(), true); f.noCapture("unpresented initial page");
        f = new Fixture(true); ((Surface) f.old.mView).shown = false;
        f.replace(new Page(), true); f.noCapture("hidden old page");
        f = new Fixture(true); f.replace(new Page(), false); f.noCapture("no back-stack entry");
        require(Native.events.contains("invalidate"), "unsupported navigation invalidates previous");
        f = new Fixture(true); next = new Page(); next.headless = true;
        f.replace(next, true); f.noCapture("headless destination");
        f = new Fixture(true); next = new Page(); next.shown = false;
        f.replace(next, true); f.noCapture("hidden destination");
        f = new Fixture(true);
        f.manager.beginTransaction().replace(1, new Page()).hide(f.old).addToBackStack(null).commit();
        f.manager.executePendingTransactions(); f.noCapture("multi-operation transaction");
        f = new Fixture(true);
        f.manager.beginTransaction().add(1, new Page()).commit();
        f.manager.executePendingTransactions();
        render(f.host); Native.events.clear();
        f.replace(new Page(), true); f.noCapture("multiple old fragments in one container");
        f = new Fixture(true); next = new Page(); next.fail = true;
        boolean threw = false;
        try { f.replace(next, true); }
        catch (IllegalStateException expected) { threw = true; }
        require(threw && f.manager.getBackStackEntryCount() == 0, "failure must propagate without commit");
        f.noCapture("failed transaction");
        require(Native.events.contains("invalidate"), "failed transaction invalidates previous");
        f = new Fixture(true); next = new Page();
        final Host redrawn = f.host;
        next.create = () -> render(redrawn);
        f.replace(next, true); f.noCapture("intervening same-Activity frame");
        f = new Fixture(true); next = new Page();
        final FragmentManager reentrant = f.manager;
        next.create = () -> {
            reentrant.beginTransaction().runOnCommit(() -> {}).addToBackStack(null).commit();
            reentrant.executePendingTransactions();
        };
        f.replace(next, true); f.noCapture("reentrant back-stack entry");
        require(f.manager.getBackStackEntryCount() == 2, "both reentrant entries committed");
        f = new Fixture(true); next = new Page();
        final Host switched = allocate(Host.class);
        next.create = () -> render(switched);
        f.replace(next, true); f.noCapture("different Activity during transaction");
        f = new Fixture(true);
        ViewRoot.FragmentFrame stale = ViewRoot.beforeFragmentNavigation(f.host);
        ViewRoot.afterFragmentNavigation(f.host, null, false);
        Native.events.clear();
        ViewRoot.afterFragmentNavigation(f.host, stale, true);
        f.noCapture("changed scene generation");
        System.out.println("Fragment navigation commit, frame ownership, reentrancy and fallback passed");
    }
}
