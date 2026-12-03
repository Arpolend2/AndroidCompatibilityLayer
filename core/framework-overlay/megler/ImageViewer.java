// Native image viewing uses the caller's ContentResolver, not a provider's private _data path.
package megler;

import android.content.ContentResolver;
import android.content.Intent;
import android.net.Uri;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Locale;

public final class ImageViewer {
    private ImageViewer() {}
    static final long MAX_BYTES = 64L * 1024 * 1024;

    static String mimeType(Intent intent) {
        if (intent == null || (!Intent.ACTION_VIEW.equals(intent.getAction()) &&
                !"com.android.camera.action.REVIEW".equals(intent.getAction()))) return null;
        Uri uri = intent.getData();
        if (uri == null || (!ContentResolver.SCHEME_CONTENT.equals(uri.getScheme()) &&
                !ContentResolver.SCHEME_FILE.equals(uri.getScheme()))) return null;
        String type = intent.getType();
        if (type == null) {
            try { type = ContentResolver.self().getType(uri); }
            catch (IllegalArgumentException | SecurityException e) {
                android.util.Log.w("MeglerGallery", "Gallery: cannot resolve image MIME type");
                return null;
            }
        }
        if (type == null) type = MediaFiles.mimeOf(uri.getLastPathSegment());
        type = type == null ? null : type.toLowerCase(Locale.ROOT);
        return type != null && type.startsWith("image/") ? type : null;
    }

    static void copy(InputStream input, OutputStream output) throws IOException {
        byte[] buffer = new byte[64 * 1024];
        long total = 0;
        int read;
        while ((read = input.read(buffer)) != -1) {
            total += read;
            if (total > MAX_BYTES) throw new IOException("Image exceeds the native viewer size limit");
            output.write(buffer, 0, read);
        }
        if (total == 0) throw new IOException("Image is empty");
        output.flush();
    }

    static void copy(Uri uri, File destination) throws IOException {
        try (InputStream input = ContentResolver.self().openInputStream(uri)) {
            if (input == null) throw new FileNotFoundException("Image provider returned no stream");
            try (OutputStream output = new FileOutputStream(destination)) { copy(input, output); }
        }
    }
}
