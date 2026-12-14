package megler;

import android.app.Activity;
import android.app.Application;
import android.app.Service;
import android.content.ComponentCallbacks2;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.IBinder;
import android.os.Looper;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Map;

public final class HiddenUiTrimTest {
    private static Field field(Class<?> owner, String name) throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name);
        field.setAccessible(true);
        return field;
    }

    private abstract static class Callback implements ComponentCallbacks2 {
        public void onLowMemory() {}
        public void onConfigurationChanged(Configuration configuration) {}
    }

    @SuppressWarnings("unchecked")
    public static void main(String[] args) throws Exception {
        Looper.prepareMainLooper();
        List<String> events = new ArrayList<>();
        Application app = new Application();
        Activity activity = new Activity() {
            @Override public void onTrimMemory(int level) {
                checkLevel(level);
                events.add("activity");
            }
        };
        Service service = new Service() {
            @Override public IBinder onBind(Intent intent) { return null; }
            @Override public void onTrimMemory(int level) {
                checkLevel(level);
                events.add("service");
                throw new IllegalStateException("test service");
            }
        };
        app.registerComponentCallbacks(new Callback() {
            @Override public void onTrimMemory(int level) {
                checkLevel(level);
                app.unregisterComponentCallbacks(this);
                events.add("once");
                throw new IllegalStateException("test listener");
            }
        });
        app.registerComponentCallbacks(new Callback() {
            @Override public void onTrimMemory(int level) {
                checkLevel(level);
                events.add("app");
            }
        });
        field(AppRunner.class, "sApp").set(null, app);
        List<Activity> stack = (List<Activity>) field(AppRunner.class, "sStack").get(null);
        stack.add(activity);
        Map<String, Service> running = (Map<String, Service>) field(Services.class, "sRunning").get(null);
        running.put("test", service);
        Method pause = AppRunner.class.getDeclaredMethod("hostPause", boolean.class);
        pause.setAccessible(true);
        pause.invoke(null, true);
        pause.invoke(null, true);
        if (!events.equals(Arrays.asList("activity", "service", "once", "app")))
            throw new AssertionError("wrong trim dispatch for first hide: " + events);

        stack.clear();
        running.clear();
        pause.invoke(null, false);
        pause.invoke(null, true);
        if (!events.equals(Arrays.asList("activity", "service", "once", "app", "app")))
            throw new AssertionError("wrong trim dispatch after showing and hiding again: " + events);
    }

    private static void checkLevel(int level) {
        if (level != ComponentCallbacks2.TRIM_MEMORY_UI_HIDDEN) throw new AssertionError("wrong trim level: " + level);
    }
}
