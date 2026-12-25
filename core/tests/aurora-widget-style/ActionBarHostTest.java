import android.app.ActionBar;
import android.app.Activity;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.drawable.ColorDrawable;
import android.widget.Toolbar;
import java.lang.reflect.Method;
import megler.SimpleActionBar;

public final class ActionBarHostTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static final class TestActivity extends Activity {
        private final Context base;
        TestActivity(Context base) { this.base = base; }
        @Override public Resources getResources() { return base.getResources(); }
        @Override public Resources.Theme getTheme() { return base.getTheme(); }
        @Override public Object getSystemService(String name) { return base.getSystemService(name); }
    }

    private static final class TestToolbar extends Toolbar {
        TestToolbar(Context context) { super(context); }
        @Override public boolean post(Runnable action) { return true; }
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Class<?> fixture = Class.forName("android.widget.AuroraSurfaceStyleTest");
        Method factory = fixture.getDeclaredMethod("context");
        factory.setAccessible(true);
        Context context = (Context) factory.invoke(null);
        TestActivity activity = new TestActivity(context);
        activity.setTitle("Window");

        TestToolbar toolbar = new TestToolbar(context);
        ColorDrawable icon = new ColorDrawable(0xff123456);
        toolbar.setTitle("Own");
        toolbar.setNavigationIcon(icon);
        SimpleActionBar bar = new SimpleActionBar(activity, null, toolbar);
        bar.setWindowTitle("Other window");
        check("Own".contentEquals(toolbar.getTitle()), "own title replaced");
        check((bar.getDisplayOptions() & ActionBar.DISPLAY_HOME_AS_UP) != 0, "navigation not enabled");
        bar.setDisplayHomeAsUpEnabled(false);
        check(toolbar.getNavigationIcon() == null, "navigation not hidden");
        bar.setDisplayHomeAsUpEnabled(true);
        check(toolbar.getNavigationIcon() == icon, "navigation icon not restored");
        bar.setDisplayShowTitleEnabled(false);
        check(toolbar.getTitle() == null, "title not hidden");
        bar.setDisplayShowTitleEnabled(true);
        check("Own".contentEquals(toolbar.getTitle()), "title not restored");
        bar.setTitle("Explicit");
        bar.setWindowTitle("Another window");
        check("Explicit".contentEquals(toolbar.getTitle()), "explicit title replaced");

        TestToolbar inherited = new TestToolbar(context);
        SimpleActionBar inheritedBar = new SimpleActionBar(activity, null, inherited);
        check("Window".contentEquals(inherited.getTitle()), "window title not inherited");
        inheritedBar.setWindowTitle("Updated");
        check("Updated".contentEquals(inherited.getTitle()), "window title not updated");
        System.out.println("ActionBarHostTest passed");
    }
}
