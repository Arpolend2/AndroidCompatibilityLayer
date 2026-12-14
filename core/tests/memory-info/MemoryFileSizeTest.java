import android.os.MemoryFile;
import android.system.Os;
import java.io.FileDescriptor;
import java.io.RandomAccessFile;
import java.nio.file.Files;
import java.nio.file.Path;

public final class MemoryFileSizeTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Path path = Files.createTempFile("memory-file-size", ".test");
        try (RandomAccessFile file = new RandomAccessFile(path.toFile(), "rw")) {
            file.write(new byte[] {1, 2, 3});
            file.seek(1);
            FileDescriptor fd = file.getFD();
            Os.size = file.length();
            check(MemoryFile.getSize(fd) == 3 && Os.seen == fd, "fstat uses the original descriptor");
            check(file.getFilePointer() == 1 && file.readByte() == 2, "fstat leaves ownership and offset alone");
            Os.size = (long) Integer.MAX_VALUE + 2;
            check(MemoryFile.getSize(fd) == -1, "unrepresentable size is not truncated");
            Os.fail = true;
            check(MemoryFile.getSize(fd) == -1 && fd.valid(), "fstat failure leaves the descriptor open");
        } finally {
            Files.delete(path);
        }
        Os.seen = null;
        check(MemoryFile.getSize(new FileDescriptor()) == -1 && Os.seen == null, "invalid fd is not queried");
    }
}
