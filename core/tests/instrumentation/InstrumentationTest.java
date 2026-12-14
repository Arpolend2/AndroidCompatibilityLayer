import android.app.Activity;
import android.app.ActivityThread;
import android.app.Application;
import android.app.Instrumentation;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.os.Bundle;
import android.os.Looper;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class InstrumentationTest {
    private static final List<String> events = new ArrayList<>();
    private static final ActivityThread thread = ActivityThread.currentActivityThread();
    private static final Instrumentation platform = thread.getInstrumentation();

    private static void replace(Instrumentation value) {
        try {
            Field field = ActivityThread.class.getDeclaredField("mInstrumentation");
            field.setAccessible(true);
            field.set(thread, value);
        } catch (ReflectiveOperationException e) {
            throw new AssertionError(e);
        }
    }

    public static final class TestApp extends Application {
        @Override protected void attachBaseContext(Context base) {
            if (ActivityThread.currentApplication() != this)
                throw new AssertionError("initial application unavailable in attachBaseContext");
            super.attachBaseContext(base);
            replace(new Hook());
        }
        @Override public void onCreate() { events.add("app"); }
    }

    public static final class TestActivity extends Activity {
        @Override protected void onStart() { super.onStart(); events.add("start"); }
        @Override protected void onStop() { super.onStop(); events.add("stop"); }
        @Override protected void onSaveInstanceState(Bundle out) { out.putInt("value", 42); events.add("save"); }
        @Override protected void onRestoreInstanceState(Bundle state) {
            if (state.getInt("value") != 42) throw new AssertionError("state lost");
            events.add("restore");
        }
    }

    private static final class Hook extends Instrumentation {
        @Override public void callApplicationOnCreate(Application app) { events.add("hook-app"); platform.callApplicationOnCreate(app); }
        @Override public Activity newActivity(ClassLoader loader, String name, Intent intent)
                throws InstantiationException, IllegalAccessException, ClassNotFoundException {
            events.add("hook-new");
            return platform.newActivity(loader, TestActivity.class.getName(), intent);
        }
        @Override public void callActivityOnStart(Activity a) { events.add("hook-start"); platform.callActivityOnStart(a); }
        @Override public void callActivityOnStop(Activity a) { events.add("hook-stop"); platform.callActivityOnStop(a); }
        @Override public void callActivityOnSaveInstanceState(Activity a, Bundle state) {
            events.add("hook-save"); platform.callActivityOnSaveInstanceState(a, state);
        }
        @Override public void callActivityOnRestoreInstanceState(Activity a, Bundle state) {
            events.add("hook-restore"); platform.callActivityOnRestoreInstanceState(a, state);
        }
    }

    public static void main(String[] args) throws Exception {
        Looper.prepareMainLooper();
        Method make = megler.AppRunner.class.getDeclaredMethod("makeApplication", String.class, Context.class);
        make.setAccessible(true);
        Application app = (Application) make.invoke(null, TestApp.class.getName(), new ContextWrapper(null));
        Instrumentation hook = thread.getInstrumentation();
        if (hook == platform) throw new AssertionError("replacement from attachBaseContext ignored");
        hook.callApplicationOnCreate(app);
        Activity activity = hook.newActivity(InstrumentationTest.class.getClassLoader(), "missing.DynamicActivity", new Intent());
        activity.meglerStart();
        activity.meglerRestoreState(activity.meglerSaveState());
        activity.meglerStop(true);
        TestActivity hosted = new TestActivity();
        hosted.meglerOtherProcess();
        hosted.meglerStart();
        hosted.meglerStop(true);
        if (!events.equals(Arrays.asList("hook-app", "app", "hook-new", "hook-start", "start", "hook-save", "save",
                "hook-restore", "restore", "hook-stop", "stop", "start", "stop")))
            throw new AssertionError(events);
        replace(null);
        if (ActivityThread.meglerInstrumentation() != platform) throw new AssertionError("platform fallback missing");
    }
}
