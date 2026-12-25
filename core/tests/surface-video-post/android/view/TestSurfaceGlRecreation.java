package android.view;

import java.lang.reflect.Field;

public class TestSurfaceGlRecreation {
    private static class TestView extends SurfaceView {
        Runnable pending;
        int invalidations;

        TestView() { super(null); }
        @Override public boolean post(Runnable action) { pending = action; return true; }
        @Override public void invalidate() { invalidations++; }
        void runPosted() { Runnable action = pending; pending = null; action.run(); }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Field f = sun.misc.Unsafe.class.getDeclaredField("theUnsafe");
        f.setAccessible(true);
        TestView view = (TestView) ((sun.misc.Unsafe) f.get(null)).allocateInstance(TestView.class);
        view.meglerSetGL(true);
        view.runPosted();
        check(view.invalidations == 1, "first EGL surface must redraw the view");
        view.meglerSetGL(true);
        view.runPosted();
        check(view.invalidations == 2, "recreated EGL surface must redraw and replace its layer");
        view.meglerSetGL(false);
        view.runPosted();
        check(view.invalidations == 3, "removing EGL must redraw the view");
        view.meglerSetGL(false);
        view.runPosted();
        check(view.invalidations == 3, "unchanged non-EGL state must not redraw");
        System.out.println("Surface GL recreation checks passed");
    }
}
