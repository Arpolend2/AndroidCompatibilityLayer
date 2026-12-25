package megler;

// Host fixture for application metadata only; resolver UI and defaults are not exercised here.
public final class Resolver {
    public static boolean hasDomainUrls(String pkg) {
        if (Native.packageName().equals(pkg)) {
            Manifest.read();
            for (Manifest.Component component : Manifest.activities)
                if (hasDomainUrls(component.filters)) return true;
            return false;
        }
        PhoneApps.App app = PhoneApps.find(pkg);
        java.util.List<PhoneApps.Activity> activities = app == null ? null : PhoneApps.activities(app);
        if (activities != null)
            for (PhoneApps.Activity activity : activities)
                if (hasDomainUrls(activity.filters())) return true;
        return false;
    }

    private static boolean hasDomainUrls(java.util.List<Manifest.Filter> filters) {
        for (Manifest.Filter filter : filters)
            if (filter.actions.contains(android.content.Intent.ACTION_VIEW) &&
                    (filter.schemes.contains("http") || filter.schemes.contains("https"))) return true;
        return false;
    }
}
