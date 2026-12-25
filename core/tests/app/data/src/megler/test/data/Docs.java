package megler.test.data;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.TreeMap;

/**
 * A documents provider of the app's own, for the step documents-provider: one root, "home", whose document "root" holds
 * files made in it (ids "root/<name>"), each a file of the app's cache.
 */
public class Docs extends DocumentsProvider {
    private final TreeMap<String, String> mTypes = new TreeMap<>();

    @Override
    public boolean onCreate() {
        mTypes.put("root", Document.MIME_TYPE_DIR);
        return true;
    }

    private File file(String id) {
        return new File(getContext().getCacheDir(), "docs-" + id.replace('/', '_'));
    }

    @Override
    public Cursor queryRoots(String[] projection) {
        MatrixCursor c = new MatrixCursor(new String[] { Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE, Root.COLUMN_FLAGS });
        c.addRow(new Object[] { "home", "root", "Home", Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD });
        return c;
    }

    private void row(MatrixCursor c, String id) {
        String name = id.equals("root") ? "Home" : id.substring(id.indexOf('/') + 1);
        c.addRow(new Object[] { id, name, mTypes.get(id), id.equals("root") ? 0 : file(id).length() });
    }

    private static MatrixCursor cursor() {
        return new MatrixCursor(new String[] { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE });
    }

    @Override
    public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        if (!mTypes.containsKey(id)) throw new FileNotFoundException(id);
        MatrixCursor c = cursor();
        row(c, id);
        return c;
    }

    @Override
    public Cursor queryChildDocuments(String parent, String[] projection, String sortOrder) {
        MatrixCursor c = cursor();
        for (String id : mTypes.keySet()) if (id.startsWith(parent + "/")) row(c, id);
        return c;
    }

    @Override
    public boolean isChildDocument(String parent, String id) {
        return id.startsWith(parent + "/");
    }

    @Override
    public String createDocument(String parent, String mimeType, String displayName) {
        String id = parent + "/" + displayName;
        mTypes.put(id, mimeType);
        return id;
    }

    @Override
    public String renameDocument(String id, String displayName) throws FileNotFoundException {
        if (!mTypes.containsKey(id)) throw new FileNotFoundException(id);
        String renamed = id.substring(0, id.indexOf('/') + 1) + displayName;
        mTypes.put(renamed, mTypes.remove(id));
        file(id).renameTo(file(renamed));
        return renamed;
    }

    @Override
    public void deleteDocument(String id) {
        mTypes.remove(id);
        file(id).delete();
    }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal) throws FileNotFoundException {
        if (!mTypes.containsKey(id)) throw new FileNotFoundException(id);
        return ParcelFileDescriptor.open(file(id), ParcelFileDescriptor.parseMode(mode));
    }
}
