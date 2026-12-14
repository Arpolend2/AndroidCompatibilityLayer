import android.content.res.AssetFileDescriptor;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

public final class DescriptorLengthTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    public static void main(String[] args) throws Exception {
        Path scratch = Files.createTempDirectory("descriptor-length");
        Path original = scratch.resolve("original");
        Path moved = scratch.resolve("moved");
        try {
            Files.write(original, new byte[17]);
            ParcelFileDescriptor fd = ParcelFileDescriptor.open(original.toFile(), ParcelFileDescriptor.MODE_READ_ONLY);
            try (AssetFileDescriptor asset = new AssetFileDescriptor(fd, 0, AssetFileDescriptor.UNKNOWN_LENGTH)) {
                Files.move(original, moved);
                Files.write(original, new byte[1]);
                check(fd.getStatSize() == 17 && asset.getLength() == 17, "size follows the descriptor, not the replaced path");
                check(asset.getDeclaredLength() == -1, "media still sees an unspecified length");
                AssetFileDescriptor slice = new AssetFileDescriptor(fd, 3, 5);
                check(slice.getLength() == 5 && slice.getDeclaredLength() == 5, "declared slice overrides the file size");
                Files.delete(moved);
                check(fd.getStatSize() == 17, "unlinked file still has a size while open");
            }
            check(fd.getStatSize() == -1, "closed descriptor has no length");
            try (ParcelFileDescriptor device = ParcelFileDescriptor.open(new File("/dev/null"), ParcelFileDescriptor.MODE_READ_ONLY)) {
                AssetFileDescriptor unknown = new AssetFileDescriptor(device, 0, AssetFileDescriptor.UNKNOWN_LENGTH);
                check(unknown.getLength() == AssetFileDescriptor.UNKNOWN_LENGTH, "non-regular descriptor has no length");
            }
        } finally {
            Files.deleteIfExists(original);
            Files.deleteIfExists(moved);
            Files.delete(scratch);
        }
    }
}
