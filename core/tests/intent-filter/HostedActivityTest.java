package megler;

import android.content.ComponentName;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.Map;

public final class HostedActivityTest {
    private static final String PACKAGE = "example.plugin";

    private static void check(boolean value, String description) {
        if (!value) throw new AssertionError(description);
    }

    private static Manifest.Component component(String name, boolean exported) {
        Manifest.Component component = new Manifest.Component();
        component.kind = "activity";
        component.name = PACKAGE + "." + name;
        component.exported = exported;
        return component;
    }

    private static Intent explicit(String name) {
        return new Intent().setComponent(new ComponentName(PACKAGE, "." + name));
    }

    @SuppressWarnings("unchecked")
    public static void main(String[] args) throws Exception {
        Manifest.read();
        Context caller = new ContextWrapper(null) {
            @Override public String getPackageName() { return Native.packageName(); }
        };
        Context own = new ContextWrapper(null) {
            @Override public String getPackageName() { return PACKAGE; }
        };
        check(HostedApps.activity(caller, explicit("Panel")) == null, "activity alone creates no host");
        Class<?> hostClass = Class.forName("megler.HostedApps$Host");
        // Host construction needs the native APK/class scope. Inject only its registry metadata to test resolution policy.
        Field unsafeField = sun.misc.Unsafe.class.getDeclaredField("theUnsafe");
        unsafeField.setAccessible(true);
        Object host = ((sun.misc.Unsafe) unsafeField.get(null)).allocateInstance(hostClass);
        Field packageField = hostClass.getDeclaredField("pkg");
        packageField.setAccessible(true);
        packageField.set(host, PACKAGE);
        Manifest.Component panel = component("Panel", true), inner = component("Inner", false);
        Manifest.Component disabled = component("Disabled", true), protectedActivity = component("Protected", true);
        disabled.enabled = false;
        protectedActivity.permission = "example.permission.PANEL";
        Manifest.Component alias = component("Alias", true);
        alias.kind = "activity-alias";
        alias.parentActivity = panel.name;
        Manifest.Filter filter = new Manifest.Filter();
        filter.actions.add("example.plugin.OPEN");
        panel.filters.add(filter);
        ArrayList<Manifest.Component> activities = new ArrayList<>();
        java.util.Collections.addAll(activities, panel, inner, disabled, protectedActivity, alias);
        Field activitiesField = hostClass.getDeclaredField("activities");
        activitiesField.setAccessible(true);
        activitiesField.set(host, activities);
        Field hostsField = HostedApps.class.getDeclaredField("sHosts");
        hostsField.setAccessible(true);
        Map<String, Object> hosts = (Map<String, Object>) hostsField.get(null);
        hosts.put(PACKAGE, host);
        try {
            check(HostedApps.activity(caller, explicit("Panel")) == panel, "caller opens exported activity");
            check(HostedApps.activity(caller, explicit("Inner")) == null, "private activity refused to caller");
            check(HostedApps.activity(own, explicit("Inner")) == inner, "own package opens private activity");
            check(HostedApps.activity(own, explicit("Disabled")) == null, "disabled activity refused to own package");
            check(HostedApps.activity(caller, explicit("Protected")) == null, "permission required");
            Manifest.permissions.add(protectedActivity.permission);
            check(HostedApps.activity(caller, explicit("Protected")) == protectedActivity, "requested permission");
            Manifest.permissions.remove(protectedActivity.permission);
            check(HostedApps.activity(caller, explicit("Alias")) == alias && alias.parentActivity.equals(panel.name), "alias metadata retained");
            Intent implicit = new Intent("example.plugin.OPEN");
            check(HostedApps.activity(own, implicit) == panel, "own implicit action");
            check(HostedApps.activity(caller, implicit) == null, "caller implicit action is not captured");
            check(HostedApps.activity(own, new Intent(Intent.ACTION_VIEW)) == null, "Android action is not captured");
            check(HostedApps.activity(caller, new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
                .setPackage(PACKAGE)) == null, "launcher uses standalone process");
            Manifest.Component collision = component("HostPanel", true);
            collision.filters.add(filter);
            Manifest.activities.add(collision);
            check(HostedApps.activity(own, implicit) == null, "own host app action takes precedence");
            Manifest.activities.remove(collision);
        } finally {
            hosts.clear();
            Manifest.permissions.remove(protectedActivity.permission);
        }
        System.out.println("Hosted activity resolution and access policy OK");
    }
}
