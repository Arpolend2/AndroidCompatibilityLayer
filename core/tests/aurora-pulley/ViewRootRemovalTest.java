package megler;

import android.content.ContextWrapper;
import android.view.View;
import android.view.WindowManager;
import android.view.WindowManagerImpl;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;

public final class ViewRootRemovalTest {
    private static final class RemovingView extends View {
        final WindowManager manager;
        boolean detached, fail;

        RemovingView(WindowManager manager) {
            super(new ContextWrapper(null));
            this.manager = manager;
        }

        @Override protected void onDetachedFromWindow() {
            if (!ViewRoot.removing(this)) throw new AssertionError("removal marker missing");
            manager.removeView(this);
            detached = true;
            if (fail) throw new IllegalStateException("detach failed");
        }
    }

    private static void setFlag(Class<?> type, String name) throws Exception {
        Field field = type.getDeclaredField(name);
        field.setAccessible(true);
        field.setBoolean(null, true);
    }

    private static void addRoot(RemovingView view) throws Exception {
        Constructor<ViewRoot> constructor = ViewRoot.class.getDeclaredConstructor(
                View.class, WindowManager.LayoutParams.class);
        constructor.setAccessible(true);
        ViewRoot root = constructor.newInstance(view, new WindowManager.LayoutParams());
        ViewRoot.roots().add(root);
        view.meglerAttach(root);
    }

    public static void main(String[] args) throws Exception {
        setFlag(PhoneSettings.class, "sAwakePosted");
        setFlag(ViewRoot.class, "sScheduled");
        WindowManager manager = new WindowManagerImpl();
        RemovingView view = new RemovingView(manager);
        addRoot(view);
        manager.removeView(view);
        if (!view.detached || ViewRoot.removing(view) || ViewRoot.of(view) != null)
            throw new AssertionError("reentrant removal was not completed");
        try {
            manager.removeView(view);
            throw new AssertionError("removal after detach should fail");
        } catch (IllegalArgumentException expected) {}

        RemovingView failing = new RemovingView(manager);
        failing.fail = true;
        addRoot(failing);
        try {
            manager.removeView(failing);
            throw new AssertionError("detach exception was swallowed");
        } catch (IllegalStateException expected) {
            if (!"detach failed".equals(expected.getMessage())) throw expected;
        }
        if (ViewRoot.removing(failing)) throw new AssertionError("removal marker leaked");
        System.out.println("ViewRootRemovalTest passed");
    }
}
