package megler;

import android.content.Context;
import android.content.ContextWrapper;
import java.io.File;

public final class ContextImpl {
    public static File directory;
    private static final Context context = new ContextWrapper(null) {
        @Override public String getPackageName() { return "example.app"; }
        @Override public File getFilesDir() { return directory; }
    };
    public static Context app() { return context; }
}
