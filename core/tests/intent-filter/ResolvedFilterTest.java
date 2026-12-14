package megler;

import android.content.ComponentName;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.net.Uri;
import android.os.PatternMatcher;
import java.lang.reflect.Field;
import java.util.List;

public final class ResolvedFilterTest {
    private static final String PKG = "megler.test.resolved";
    private static final String ACTION = PKG + ".QUERY";

    private static void check(boolean value, String label) {
        if (!value) throw new AssertionError(label);
    }

    private static Manifest.Component component(String name, boolean uri) {
        Manifest.Component component = new Manifest.Component();
        component.name = PKG + "." + name;
        component.splitName = "feature";
        Manifest.Filter mismatch = new Manifest.Filter();
        mismatch.priority = 99;
        mismatch.actions.add("other");
        component.filters.add(mismatch);
        Manifest.Filter match = new Manifest.Filter();
        match.priority = 17;
        match.actions.add(ACTION);
        component.filters.add(match);
        if (uri) {
            match.schemes.add("https");
            match.hosts.add("example.org");
            match.ports.add("8443");
            match.paths.add(new PatternMatcher("/articles/", PatternMatcher.PATTERN_PREFIX));
        }
        return component;
    }

    private static ResolveInfo one(List<ResolveInfo> answers) {
        check(answers.size() == 1, "expected exactly one component");
        return answers.get(0);
    }

    private static void matched(ResolveInfo info) {
        check(info.priority == 17 && info.filter != null && info.filter.getPriority() == 17 &&
              info.filter.hasAction(ACTION), "filter or priority from the wrong manifest entry");
    }

    private static void intentValues() {
        java.util.Locale previous = java.util.Locale.getDefault();
        try {
            java.util.Locale.setDefault(new java.util.Locale("tr"));
            check("image/png".equals(Intent.normalizeMimeType(" IMAGE/PNG; charset=binary ")),
                  "MIME normalization depended on the system locale or kept parameters");
        } finally {
            java.util.Locale.setDefault(previous);
        }
        Intent link = new Intent(Intent.ACTION_VIEW, Uri.parse("https://example.org/article"));
        check(link.toUri(0).equals(link.toURI()), "legacy URI accessor discarded the intent");
        ComponentName component = new ComponentName(PKG, PKG + ".Activity");
        link.putExtra("components", new ComponentName[] { component, null });
        link.putExtra("notParcelables", new String[] { "other" });
        ComponentName[] values = link.getParcelableArrayExtra("components", ComponentName.class);
        check(values != null && values.length == 2 && component.equals(values[0]) && values[1] == null,
              "typed extra lost its elements");
        check(link.getParcelableArrayExtra("components", Intent.class) == null &&
              link.getParcelableArrayExtra("notParcelables", Object.class) == null &&
              link.getParcelableArrayExtra("missing", ComponentName.class) == null,
              "typed getter accepted the wrong stored value");
    }

    public static void main(String[] args) throws Exception {
        intentValues();
        Field read = Manifest.class.getDeclaredField("sRead");
        read.setAccessible(true);
        read.setBoolean(null, true);
        Field self = ApplicationInfo.class.getDeclaredField("sSelf");
        self.setAccessible(true);
        ApplicationInfo app = new ApplicationInfo();
        app.packageName = PKG;
        self.set(null, app);
        Manifest.activities.add(component("Activity", true));
        Manifest.services.add(component("Service", false));
        Manifest.receivers.add(component("Receiver", false));

        PackageManager manager = PackageManager.self();
        int flags = PackageManager.GET_RESOLVED_FILTER;
        PackageManager.ResolveInfoFlags typed = PackageManager.ResolveInfoFlags.of(flags);
        Intent plain = new Intent(ACTION).setPackage(PKG);
        ResolveInfo receiver = one(manager.queryBroadcastReceivers(plain, typed));
        ResolveInfo service = one(manager.queryIntentServices(plain, typed));
        matched(receiver);
        matched(service);
        check("feature".equals(receiver.activityInfo.splitName) && "feature".equals(service.serviceInfo.splitName),
              "PackageManager lost the split identity");
        ResolveInfo result = one(manager.queryBroadcastReceivers(plain, 0));
        check(result.priority == 17 && result.filter == null, "filter was supplied without its flag");
        result = one(manager.queryBroadcastReceivers(new Intent().setClassName(PKG, PKG + ".Receiver"), flags));
        check(result.priority == 0 && result.filter == null, "explicit intent returned a filter");

        Intent link = new Intent(ACTION, Uri.parse("https://example.org:8443/articles/example")).setPackage(PKG);
        result = manager.resolveActivity(link, typed);
        matched(result);
        check("feature".equals(result.activityInfo.splitName), "activity split identity missing");
        IntentFilter filter = result.filter;
        check(filter.getDataAuthority(0).getPort() == 8443 &&
              filter.getDataPath(0).match("/articles/example"), "URI constraints missing from result");
        filter.addAction("mutated result");
        check(!manager.resolveActivity(link, flags).filter.hasAction("mutated result"), "result filter is not independent");
    }
}
