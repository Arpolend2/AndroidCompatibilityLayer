package megler;

import android.util.Log;
import java.io.FileDescriptor;
import java.lang.reflect.InvocationTargetException;

public final class DescriptorStat {
    private DescriptorStat() {}

    public static long fileSize(FileDescriptor fd) {
        if (fd == null || !fd.valid()) return -1;
        try {
            Object stat = Class.forName("android.system.Os").getMethod("fstat", FileDescriptor.class).invoke(null, fd);
            int kind = stat.getClass().getField("st_mode").getInt(stat) & 0170000;
            return kind == 0100000 || kind == 0120000 ? stat.getClass().getField("st_size").getLong(stat) : -1;
        } catch (InvocationTargetException e) {
            Throwable cause = e.getCause();
            if (cause.getClass().getName().equals("android.system.ErrnoException")) return -1;
            if (cause instanceof RuntimeException) throw (RuntimeException) cause;
            if (cause instanceof Error) throw (Error) cause;
            Log.w("Megler", "Descriptor stat failed", e);
            return -1;
        } catch (ReflectiveOperationException e) {
            Log.w("Megler", "libcore descriptor stat unavailable", e);
            return -1;
        }
    }
}
