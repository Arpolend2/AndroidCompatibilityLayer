package megler;

import android.app.Activity;
import android.app.Application;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.os.Handler;
import android.os.Looper;
import java.util.Collections;

public final class BridgeJavaTest {
    private static void check(boolean value, String message) { if (!value) throw new AssertionError(message); }
    private static final class TestPm extends PackageManager {
        @Override public int getComponentEnabledSetting(ComponentName name) { return COMPONENT_ENABLED_STATE_DEFAULT; }
    }
    private static final class App extends Application {
        final TestPm pm = new TestPm();
        final ShortcutManager manager = new ShortcutManager(this);
        Intent started;
        @Override public String getPackageName() { return "test.app"; }
        @Override public Object getSystemService(String name) { return Context.SHORTCUT_SERVICE.equals(name) ? manager : null; }
        @Override public PackageManager getPackageManager() { return pm; }
        @Override public void startActivity(Intent intent) { started = intent; }
    }
    public static void main(String[] args) {
        Looper.prepareMainLooper();
        App app = new App();
        AppRunner.app = app;
        AppRunner.current = new Activity();
        AppRunner.paused = true;
        Manifest.target = new Manifest.Component();
        Manifest.target.name = "test.app.Screen";
        Intent intent = new Intent("test.open").setClassName("test.app", "test.app.Screen").putExtra("value", "original");
        app.manager.setDynamicShortcuts(Collections.singletonList(
                new ShortcutInfo.Builder(app, "one").setShortLabel("One").setIntent(intent).build()));
        Handler handler = new Handler(Looper.getMainLooper());
        handler.postDelayed(() -> {
            check(ShortcutsNative.entries.length == 2, "snapshot published");
            ShortcutsNative.enqueue("one");
        }, 100);
        handler.postDelayed(() -> {
            check(app.started == null && ShortcutsNative.queued, "request waits for resume");
            if ("stale".equals(args[0])) app.manager.removeAllDynamicShortcuts();
            AppRunner.paused = false;
        }, 350);
        handler.postDelayed(() -> {
            if ("stale".equals(args[0])) {
                check(app.started == null && ShortcutsNative.result == 3, "stale request rejected");
                check(ShortcutsNative.entries.length == 0, "snapshot cleared");
            } else {
                check(app.started != null && ShortcutsNative.result == 2, "resumed request dispatched");
                check("original".equals(app.started.getStringExtra("value")), "intent extras retained");
                check((app.started.getFlags() & Intent.FLAG_ACTIVITY_NEW_TASK) != 0, "new task");
            }
            Looper.myLooper().quit();
        }, 750);
        Looper.loop();
        System.out.println("shortcut Java bridge checks passed");
    }
}
