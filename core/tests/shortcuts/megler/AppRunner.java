package megler;

import android.app.Activity;
import android.app.Application;

public final class AppRunner {
    public static Application app;
    public static Activity current;
    public static boolean paused;
    public static Application application() { return app; }
    public static Activity top() { return current; }
    static boolean pausedByHost() { return paused; }
}
