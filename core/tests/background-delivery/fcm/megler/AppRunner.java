package megler;

import android.app.Application;
import android.app.AppComponentFactory;

public final class AppRunner {
    public static Application app;
    public static Application application() { return app; }
    public static void backgroundWorkChanged() {}
    public static AppComponentFactory componentFactory() { return new AppComponentFactory(); }
    public static ClassLoader classLoader() { return AppRunner.class.getClassLoader(); }
    public static void startSharedMicrogActivity(android.content.Intent intent, long channel, long generation) {
        throw new UnsupportedOperationException("No GUI in this fixture");
    }
    public static void startSharedMicrogActivity(android.content.Intent intent, long channel, long generation,
            android.content.ComponentName caller, SharedMicrogSignIn.Completion result) {
        throw new UnsupportedOperationException("No GUI in this fixture");
    }
}
