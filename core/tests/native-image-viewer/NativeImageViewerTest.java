package megler;

import android.content.Intent;
import android.net.Uri;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;

public final class NativeImageViewerTest {
    private static void check(boolean value) {
        if (!value) throw new AssertionError();
    }

    private static void fails(InputStream input) {
        try {
            ImageViewer.copy(input, new OutputStream() { public void write(int b) {} });
            throw new AssertionError("Invalid image stream was accepted");
        } catch (IOException expected) {}
    }

    public static void main(String[] args) throws Exception {
        Intent view = new Intent(Intent.ACTION_VIEW)
            .setDataAndType(Uri.parse("content://media/external/images/media/42"), "image/jpeg");
        check("image/jpeg".equals(ImageViewer.mimeType(view)));
        check(Pickers.types(view, Pickers.IMAGE_VIEW).equals(Arrays.asList("image/jpeg")));
        Intent review = new Intent("com.android.camera.action.REVIEW")
            .setDataAndType(Uri.parse("content://camera.provider/photo/42"), "image/*");
        check("image/*".equals(ImageViewer.mimeType(review)));
        Intent file = new Intent(Intent.ACTION_VIEW)
            .setDataAndType(Uri.parse("file:///storage/emulated/0/DCIM/photo%20one.jpg"), "image/jpeg");
        check("image/jpeg".equals(ImageViewer.mimeType(file)));
        check(ImageViewer.mimeType(new Intent(Intent.ACTION_VIEW)
            .setDataAndType(Uri.parse("https://example.org/photo.jpg"), "image/jpeg")) == null);
        check(ImageViewer.mimeType(new Intent(Intent.ACTION_VIEW)
            .setDataAndType(Uri.parse("content://media/external/video/media/42"), "video/mp4")) == null);
        check(Pickers.types(new Intent(Intent.ACTION_VIEW).setDataAndType(view.getData(), "video/mp4"),
            Pickers.IMAGE_VIEW).isEmpty());
        check(ImageViewer.mimeType(new Intent(Intent.ACTION_SEND)
            .setDataAndType(file.getData(), "image/jpeg")) == null);

        byte[] bytes = {(byte) 0xff, (byte) 0xd8, 1, 2, 3, (byte) 0xff, (byte) 0xd9};
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        ImageViewer.copy(new ByteArrayInputStream(bytes), output);
        check(Arrays.equals(bytes, output.toByteArray()));
        fails(new ByteArrayInputStream(new byte[0]));
        fails(new InputStream() {
            public int read() throws IOException { throw new IOException("Permission denied"); }
        });
        fails(new InputStream() {
            long remaining = ImageViewer.MAX_BYTES + 1;
            public int read() { throw new AssertionError(); }
            public int read(byte[] b, int offset, int length) {
                if (remaining == 0) return -1;
                int size = (int) Math.min(remaining, length);
                remaining -= size;
                return size;
            }
        });
        System.out.println("NativeImageViewerTest OK");
    }
}
