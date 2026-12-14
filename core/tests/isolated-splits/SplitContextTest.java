package megler;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.pm.PackageManager;
import android.content.res.Resources;
import java.lang.reflect.Constructor;

public final class SplitContextTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    public static void main(String[] args) throws Exception {
        Constructor<ContextImpl> create = ContextImpl.class.getDeclaredConstructor(Resources.class);
        create.setAccessible(true);
        Context base = create.newInstance((Resources) null);
        Context wrapped = new ContextWrapper(base);
        if (Boolean.getBoolean("fixture.shared")) {
            check(!Splits.isolated() && wrapped.createContextForSplit("child") == base, "shared route retains its original context");
            return;
        }

        Context child = wrapped.createContextForSplit("child");
        Context parent = base.createContextForSplit("feature");
        ClassLoader childLoader = child.getClassLoader(), parentLoader = parent.getClassLoader();
        check(childLoader.getParent() == parentLoader && parentLoader.getParent() == base.getClassLoader(), "parent-first chain");
        check(childLoader != parentLoader && base.createContextForSplit("child").getClassLoader() == childLoader, "one loader per feature");
        check(base.createContextForSplit("config.feature").getClassLoader() == parentLoader, "feature config belongs to its owner");
        check(base.createContextForSplit("config.base").getClassLoader() == base.getClassLoader(), "base config has the base loader");
        Context device = child.createDeviceProtectedStorageContext();
        check(device.isDeviceProtectedStorage() && device.getClassLoader() == childLoader, "device-protected copy preserves isolated loader");
        check(device.createContextForSplit("feature").isDeviceProtectedStorage(), "split context preserves device protection");
        try {
            base.createContextForSplit("missing");
            throw new AssertionError("an absent split cannot reuse the base's loader");
        } catch (PackageManager.NameNotFoundException expected) {}
    }
}
