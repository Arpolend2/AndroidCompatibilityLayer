package android.system;

import java.io.FileDescriptor;

public final class Os {
    public static FileDescriptor seen;
    public static long size;
    public static boolean fail;

    public static Stat fstat(FileDescriptor fd) throws ErrnoException {
        seen = fd;
        if (fail) throw new ErrnoException();
        return new Stat(size);
    }

    public static final class Stat {
        public final long st_size;
        Stat(long size) { st_size = size; }
    }
}
