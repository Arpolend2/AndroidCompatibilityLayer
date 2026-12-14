package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.PackageManager;
import java.util.Map;

public final class HostedAppsTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    @SuppressWarnings("unchecked")
    public static void main(String[] args) throws Exception {
        Native.apps = "MEGLER_INSTALL_STATUS_V1\nexample.other\t\tOther\t1\t42\n";
        Native.services = "{\"services\":["
            + "{\"name\":\"example.other.Work\",\"permission\":\"example.permission.WORK\",\"filters\":["
            + "{\"actions\":[\"example.WORK\"],\"categories\":[],\"schemes\":[\"https\"],"
            + "\"hosts\":[\"example.org\"],\"ports\":[443],\"paths\":[{\"kind\":\"prefix\",\"value\":\"/work\"}]}]},"
            + "{\"name\":\"example.other.System\",\"permission\":\"android.permission.BIND_JOB_SERVICE\"},"
            + "{\"name\":\"example.other.Disabled\",\"enabled\":false},"
            + "{\"name\":\"example.other.Open\"}]}";
        PhoneApps.App app = PhoneApps.find("example.other");
        Intent request = new Intent("example.WORK").setPackage(app.packageName)
            .setData(android.net.Uri.parse("https://example.org:443/work/item"));
        PhoneApps.Service service = PhoneApps.service(app, request);
        check(service != null && service.name.equals("example.other.Work"), "service filter");
        check(PhoneApps.serviceInfo(app, service).permission.equals("example.permission.WORK"), "permission metadata");
        check(PhoneApps.packageInfo(app, PackageManager.GET_SERVICES).services.length == 4, "GET_SERVICES");
        check(HostedApps.refusal(app, service).contains("does not ask"), "permission refusal");
        check(HostedApps.refusal(app, PhoneApps.service(app,
            new Intent().setComponent(new ComponentName(app.packageName, ".System")))).contains("only the system"), "BIND permission");
        check(HostedApps.refusal(app, PhoneApps.service(app,
            new Intent().setComponent(new ComponentName(app.packageName, ".Disabled")))).contains("disabled"), "disabled refusal");
        PhoneApps.Service open = PhoneApps.service(app,
            new Intent().setComponent(new ComponentName(app.packageName, ".Open")));
        java.lang.reflect.Field sizesField = HostedApps.class.getDeclaredField("sSizes");
        sizesField.setAccessible(true);
        Map<String, long[]> sizes = (Map<String, long[]>) sizesField.get(null);
        sizes.put(app.packageName, new long[] { app.versionCode, 16L << 20 });
        Manifest.permissions.add("example.permission.WORK");
        check(PhoneApps.queryServices(request).size() == 1, "service query");
        check(PhoneApps.queryServices(new Intent(request).setData(android.net.Uri.parse("https://example.org:444/work/item"))).isEmpty(), "service port");
        Manifest.permissions.remove("example.permission.WORK");
        check(HostedApps.refusal(app, open) == null, "16 MiB APK accepted");
        sizes.put(app.packageName, new long[] { app.versionCode, (16L << 20) + 1 });
        check(HostedApps.refusal(app, open).contains("only up to"), "oversize APK refused");
        sizes.remove(app.packageName);
        check(HostedApps.refusal(app, open).contains("cannot be read"), "absent APK refused");
        check(!HostedApps.hasBackgroundWork(), "no hosted background work");
        java.lang.reflect.Field bindingsField = HostedApps.class.getDeclaredField("sBindings");
        bindingsField.setAccessible(true);
        Map<android.content.ServiceConnection, Object> bindings =
            (Map<android.content.ServiceConnection, Object>) bindingsField.get(null);
        Class<?> hostClass = Class.forName("megler.HostedApps$Host");
        Class<?> bindingClass = Class.forName("megler.HostedApps$Binding");
        java.lang.reflect.Constructor<?> constructor = bindingClass.getDeclaredConstructor(hostClass, Intent.class);
        constructor.setAccessible(true);
        android.content.ServiceConnection connection = new android.content.ServiceConnection() {
            public void onServiceConnected(ComponentName name, android.os.IBinder binder) {}
            public void onServiceDisconnected(ComponentName name) {}
        };
        bindings.put(connection, constructor.newInstance(null, new Intent()));
        check(HostedApps.hasBackgroundWork(), "pending binding holds process");
        MicroG.queueMain = true;
        check(HostedApps.unbind(connection) && bindings.isEmpty(), "pending binding cancelled");
        check(HostedApps.hasBackgroundWork(), "queued cleanup holds process");
        MicroG.pending.remove(0).run();
        MicroG.queueMain = false;
        check(!HostedApps.hasBackgroundWork() && !HostedApps.unbind(connection), "cleanup releases process once");
        System.out.println("HostedApps metadata and refusal OK");
    }
}
