package android.os;

import android.system.ErrnoException;
import android.util.Log;
import java.io.FileDescriptor;
import java.lang.reflect.InvocationTargetException;
import java.util.HashMap;

public class MemoryFile {
    private final HashMap<String, Object> meglerProps = new HashMap<>();
    public MemoryFile(String name, int length) {}

    public static int getSize(FileDescriptor fd) {
        if (fd == null || !fd.valid()) return -1;
        try {
            Object stat = Class.forName("android.system.Os").getMethod("fstat", FileDescriptor.class).invoke(null, fd);
            long size = stat.getClass().getField("st_size").getLong(stat);
            return size >= 0 && size <= Integer.MAX_VALUE ? (int) size : -1;
        } catch (InvocationTargetException e) {
            Throwable cause = e.getCause();
            if (cause instanceof ErrnoException) return -1;
            if (cause instanceof RuntimeException) throw (RuntimeException) cause;
            if (cause instanceof Error) throw (Error) cause;
            Log.w("Megler", "MemoryFile: fstat failed", e);
            return -1;
        } catch (ReflectiveOperationException e) {
            Log.w("Megler", "MemoryFile: libcore fstat is unavailable", e);
            return -1;
        }
    }

    public boolean allowPurging(boolean p0) { return false; }
    public void close() {}
    public FileDescriptor getFileDescriptor() { return (FileDescriptor) meglerProps.get("FileDescriptor"); }
    public java.io.InputStream getInputStream() { return (java.io.InputStream) meglerProps.get("InputStream"); }
    public java.io.OutputStream getOutputStream() { return (java.io.OutputStream) meglerProps.get("OutputStream"); }
    public boolean isPurgingAllowed() { return Boolean.TRUE.equals(meglerProps.get("PurgingAllowed")); }
    public int length() { return 0; }
    public int readBytes(byte[] p0, int p1, int p2, int p3) { return 0; }
    public void writeBytes(byte[] p0, int p1, int p2, int p3) {}
    MemoryFile() { this(null, 0); }
}
