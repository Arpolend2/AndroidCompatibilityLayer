import android.app.Activity;
import android.app.Application;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import java.util.Arrays;
import java.util.Collections;
import megler.AppRunner;
import megler.Manifest;
import megler.Shortcuts;

public final class ShortcutTest {
    private static void check(boolean value, String message) { if (!value) throw new AssertionError(message); }
    private static final class TestPm extends PackageManager {
        int state;
        @Override public int getComponentEnabledSetting(ComponentName name) { return state; }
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
    private static ShortcutInfo shortcut(App app, String id, Intent intent) {
        return new ShortcutInfo.Builder(app, id).setShortLabel("Label " + id).setIntent(intent).build();
    }
    private static Intent target(String pkg) { return new Intent("test.open").setClassName(pkg, "test.app.Screen"); }
    public static void main(String[] args) {
        App app = new App();
        AppRunner.app = app;
        AppRunner.current = new Activity();
        Manifest.target = new Manifest.Component();
        Manifest.target.name = "test.app.Screen";
        ShortcutInfo safe = shortcut(app, "safe", target("test.app").putExtra("value", "original"));
        check(app.manager.setDynamicShortcuts(Collections.singletonList(safe)), "publish");
        check(Arrays.equals(Shortcuts.list("test.app"), new String[] { "safe", "Label safe" }), "visible");
        check(Shortcuts.list("other.app").length == 0, "package boundary");
        try {
            app.manager.setDynamicShortcuts(Arrays.asList(safe, new ShortcutInfo.Builder(app, "bad").build()));
            throw new AssertionError("invalid publication accepted");
        } catch (IllegalArgumentException expected) {
            check(Shortcuts.list("test.app").length == 2, "publication is atomic");
        }
        Intent leaked = ((ShortcutInfo) app.manager.getDynamicShortcuts().get(0)).getIntent();
        leaked.setClassName("other.app", "test.app.Screen");
        check(Shortcuts.list("test.app").length == 2, "defensive intent copy");
        app.manager.addDynamicShortcuts(Collections.singletonList(shortcut(app, "foreign", target("other.app"))));
        app.manager.addDynamicShortcuts(Collections.singletonList(shortcut(app, "missing", new Intent("test.open").setClassName("test.app", "test.app.Missing"))));
        app.manager.addDynamicShortcuts(Collections.singletonList(shortcut(app, "platform", new Intent(Intent.ACTION_VIEW).setClassName("test.app", "test.app.Screen"))));
        app.manager.addDynamicShortcuts(Collections.singletonList(new ShortcutInfo.Builder(app, "excluded").setShortLabel("Excluded")
                .setIntent(target("test.app")).setExcludedFromSurfaces(ShortcutInfo.SURFACE_LAUNCHER).build()));
        app.manager.addDynamicShortcuts(Collections.singletonList(new ShortcutInfo.Builder(app, "stack").setShortLabel("Stack")
                .setIntents(new Intent[] { target("test.app"), target("test.app") }).build()));
        check(Shortcuts.list("test.app").length == 2, "unsafe targets filtered");
        app.pm.state = PackageManager.COMPONENT_ENABLED_STATE_DISABLED;
        check(Shortcuts.list("test.app").length == 0, "disabled component");
        app.pm.state = PackageManager.COMPONENT_ENABLED_STATE_DEFAULT;
        Manifest.target.enabled = false;
        check(Shortcuts.list("test.app").length == 0, "manifest disabled component");
        Manifest.target.enabled = true;
        Manifest.target.process = "test.app:other";
        check(Shortcuts.list("test.app").length == 0, "other process");
        Manifest.target.process = null;
        app.manager.updateShortcuts(Collections.singletonList(new ShortcutInfo.Builder(app, "safe").setShortLabel("Updated").build()));
        check("Updated".equals(Shortcuts.list("test.app")[1]), "partial update");
        System.out.println("shortcut regression checks passed");
    }
}
