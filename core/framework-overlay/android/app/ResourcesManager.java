// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's hidden
// ResourcesManager, as Android 7 to 9 have it, as far as apps reach into it: the process's one instance (getInstance), and
// the Resources it knows (mResourceReferences, weak references of Android's ArrayList), which it updates when the
// configuration changes. Here that list begins with the app's own Resources, the ones its activities share; a Resources an
// app adds to it is kept there. The updating is the implementations' (android.content.res.ResourcesImpl: every one takes the
// screen's changes), and a Resources an app adds has the implementation of the platform's that it copied, as Facebook's do.
//
// Why. Facebook makes Resources of its own over the activity's (Resources.getImpl, setImpl) and adds them to
// mResourceReferences, by reflection, at an activity's first getResources -- Class.forName("android.app.ResourcesManager"),
// getInstance, the field -- and with no such class its main activity ended the app with ClassNotFoundException as it was
// attached (ContextThemeWrapper.setTheme, issue #33).
package android.app;

import android.content.res.Configuration;
import android.content.res.Resources;
import android.util.DisplayMetrics;
import java.lang.ref.WeakReference;
import java.util.ArrayList;

/** The process's resources, as Android's hidden ResourcesManager has them for the apps that reflect into it. */
public class ResourcesManager {
    private static ResourcesManager sResourcesManager;
    /* Android's: the Resources made so far (and those an app adds), weakly. */
    private final ArrayList<WeakReference<Resources>> mResourceReferences = new ArrayList<>();

    private ResourcesManager() {
        Resources app = megler.ContextImpl.app().getResources();
        if (app != null) mResourceReferences.add(new WeakReference<>(app));
    }

    public static ResourcesManager getInstance() {
        synchronized (ResourcesManager.class) {
            if (sResourcesManager == null) sResourcesManager = new ResourcesManager();
            return sResourcesManager;
        }
    }

    /** The configuration the process's resources have: the app's own. */
    public Configuration getConfiguration() {
        synchronized (this) {
            return megler.ContextImpl.app().getResources().getConfiguration();
        }
    }

    DisplayMetrics getDisplayMetrics() {
        return megler.ContextImpl.app().getResources().getDisplayMetrics();
    }
}
