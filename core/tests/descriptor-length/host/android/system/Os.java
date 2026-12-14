package android.system;

import java.io.FileDescriptor;
import java.io.IOException;
import java.lang.reflect.Field;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Map;

public final class Os {
    public static final class Stat {
        public final int st_mode;
        public final long st_size;
        Stat(Map<String, Object> values) {
            st_mode = (Integer) values.get("mode");
            st_size = (Long) values.get("size");
        }
    }

    public static Stat fstat(FileDescriptor fd) throws IOException, ReflectiveOperationException {
        Field number = FileDescriptor.class.getDeclaredField("fd");
        number.setAccessible(true);
        return new Stat(Files.readAttributes(Paths.get("/proc/self/fd", Integer.toString(number.getInt(fd))), "unix:mode,size"));
    }
}
