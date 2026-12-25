// Megler: a class of this framework's own, new. Android's external storage documents provider (ExternalStorageProvider,
// authority com.android.externalstorage.documents), served in the app's process over the app's shared storage (/sdcard:
// the layer's folder and the phone's folders linked into it, megler_storage_host): one root, "primary", whose documents are
// "primary:<path under /sdcard>", as Android names them. A tree of it is what Android's documents UI gives an app that asks
// for a folder (Intent.ACTION_OPEN_DOCUMENT_TREE: megler.Pickers, Windows' folder picker), and the app goes on with
// DocumentsContract -- or AndroidX's DocumentFile over it -- on that tree: its children listed, files read and written,
// made, renamed, moved, copied and deleted, as on Android (android.provider.DocumentsProvider dispatches the URIs).
//
// Why. There was no such provider, nor a picker of folders: Material Files' "Add storage > External storage" asks for a tree
// of it, and an app that kept a tree's URI found nothing behind it (issue #37).
package megler;

import android.content.pm.ProviderInfo;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.LinkedList;
import java.util.Locale;

public final class ExternalStorage extends DocumentsProvider {
    public static final String AUTHORITY = "com.android.externalstorage.documents";
    /** The root of the phone's own storage and its documents' ids' prefix, as Android's provider names them. */
    public static final String ROOT = "primary";
    private static final String[] ROOT_COLUMNS = { Root.COLUMN_ROOT_ID, Root.COLUMN_FLAGS, Root.COLUMN_ICON, Root.COLUMN_TITLE,
        Root.COLUMN_DOCUMENT_ID, Root.COLUMN_AVAILABLE_BYTES, Root.COLUMN_CAPACITY_BYTES };
    private static final String[] DOCUMENT_COLUMNS = { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_MIME_TYPE, Document.COLUMN_DISPLAY_NAME,
        Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS, Document.COLUMN_SIZE };
    /* The most a search gives, as Android's provider. */
    private static final int SEARCH_MAX = 23;

    private static ExternalStorage sProvider;

    /** The provider, made and attached the first time its authority is asked for (ContentResolver). */
    public static synchronized ExternalStorage provider() {
        if (sProvider == null) {
            ExternalStorage p = new ExternalStorage();
            ProviderInfo info = new ProviderInfo();
            info.authority = AUTHORITY;
            info.packageName = "com.android.externalstorage";
            info.name = "com.android.externalstorage.ExternalStorageProvider";
            info.exported = true;
            info.grantUriPermissions = true;
            p.attachInfo(ContextImpl.app(), info);
            sProvider = p;
        }
        return sProvider;
    }

    @Override public boolean onCreate() { return true; }

    /** The phone's shared storage, /sdcard, as the app sees it. */
    static File top() { return android.os.Environment.getExternalStorageDirectory(); }

    /** The document id of a path under /sdcard ("" for /sdcard itself). */
    public static String idOf(String relative) { return ROOT + ":" + relative; }

    /** The path under /sdcard of a document id; null for one that is not of this root. */
    public static String relativeOf(String id) {
        if (id == null || !id.startsWith(ROOT + ":")) return null;
        String rel = id.substring(ROOT.length() + 1);
        while (rel.startsWith("/")) rel = rel.substring(1);
        while (rel.endsWith("/")) rel = rel.substring(0, rel.length() - 1);
        for (String part : rel.split("/")) if (part.equals("..")) return null;
        return rel;
    }

    private static File fileOf(String id) throws FileNotFoundException {
        String rel = relativeOf(id);
        if (rel == null) throw new FileNotFoundException("No root for " + id);
        return rel.isEmpty() ? top() : new File(top(), rel);
    }

    private static String idOf(File f) {
        String base = top().getPath(), path = f.getPath();
        if (path.equals(base)) return idOf("");
        if (!path.startsWith(base + File.separator)) throw new IllegalArgumentException("not in the shared storage");
        return idOf(path.substring(base.length() + 1).replace(File.separatorChar, '/'));
    }

    @Override public Cursor queryRoots(String[] projection) {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : ROOT_COLUMNS);
        File top = top();
        MatrixCursor.RowBuilder row = c.newRow();
        row.add(Root.COLUMN_ROOT_ID, ROOT);
        row.add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD | Root.FLAG_SUPPORTS_SEARCH);
        row.add(Root.COLUMN_TITLE, "Internal shared storage");
        row.add(Root.COLUMN_DOCUMENT_ID, idOf(""));
        row.add(Root.COLUMN_AVAILABLE_BYTES, top.getUsableSpace());
        row.add(Root.COLUMN_CAPACITY_BYTES, top.getTotalSpace());
        return c;
    }

    @Override public Cursor queryDocument(String documentId, String[] projection) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        File f = fileOf(documentId);
        if (!f.exists()) throw new FileNotFoundException("Missing file for " + documentId);
        include(c, documentId, f);
        return c;
    }

    @Override public Cursor queryChildDocuments(String parentDocumentId, String[] projection, String sortOrder) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        File parent = fileOf(parentDocumentId);
        File[] children = parent.listFiles();
        if (children == null) {
            if (!parent.isDirectory()) throw new FileNotFoundException("Not a directory: " + parentDocumentId);
            return c;
        }
        String prefix = parentDocumentId.endsWith(":") ? parentDocumentId : parentDocumentId + "/";
        for (File child : children) include(c, prefix + child.getName(), child);
        return c;
    }

    @Override public Cursor querySearchDocuments(String rootId, String query, String[] projection) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        if (!ROOT.equals(rootId) || query == null) return c;
        String q = query.toLowerCase(Locale.ROOT);
        ArrayDeque<File> pending = new ArrayDeque<>();
        pending.add(top());
        while (!pending.isEmpty() && c.getCount() < SEARCH_MAX) {
            File[] files = pending.removeFirst().listFiles();
            if (files == null) continue;
            for (File f : files) {
                if (f.isDirectory()) pending.add(f);
                if (f.getName().toLowerCase(Locale.ROOT).contains(q) && c.getCount() < SEARCH_MAX) include(c, idOf(f), f);
            }
        }
        return c;
    }

    /* A row of a file or folder, with Android's flags for it. */
    private static void include(MatrixCursor c, String id, File f) {
        int flags = 0;
        boolean dir = f.isDirectory(), writable = f.canWrite(), top = id.equals(idOf(""));
        if (dir) {
            if (writable) flags |= Document.FLAG_DIR_SUPPORTS_CREATE;
        } else {
            if (writable) flags |= Document.FLAG_SUPPORTS_WRITE;
        }
        if (!top && writable) flags |= Document.FLAG_SUPPORTS_DELETE | Document.FLAG_SUPPORTS_RENAME | Document.FLAG_SUPPORTS_MOVE
            | Document.FLAG_SUPPORTS_COPY;
        String name = top ? "Internal shared storage" : f.getName();
        MatrixCursor.RowBuilder row = c.newRow();
        row.add(Document.COLUMN_DOCUMENT_ID, id);
        row.add(Document.COLUMN_DISPLAY_NAME, name);
        row.add(Document.COLUMN_SIZE, dir ? 0L : f.length());
        row.add(Document.COLUMN_MIME_TYPE, mimeOf(f));
        row.add(Document.COLUMN_FLAGS, flags);
        row.add(Document.COLUMN_LAST_MODIFIED, f.lastModified());
    }

    private static String mimeOf(File f) {
        if (f.isDirectory()) return Document.MIME_TYPE_DIR;
        String name = f.getName();
        int dot = name.lastIndexOf('.');
        String type = dot >= 0 ? MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT)) : null;
        return type != null ? type : "application/octet-stream";
    }

    @Override public String getDocumentType(String documentId) throws FileNotFoundException {
        File f = fileOf(documentId);
        if (!f.exists()) throw new FileNotFoundException("Missing file for " + documentId);
        return mimeOf(f);
    }

    @Override public boolean isChildDocument(String parentDocumentId, String documentId) {
        String parent = relativeOf(parentDocumentId), child = relativeOf(documentId);
        if (parent == null || child == null) return false;
        return parent.isEmpty() ? !child.isEmpty() : child.startsWith(parent + "/");
    }

    /*
     * A name for a new document in `parent`, as Android's FileUtils.buildUniqueFile makes it: the type's extension added to a
     * name that has none of that type (a folder's name as it is), and " (1)", " (2)"... before the extension while the name is
     * taken.
     */
    private static File unique(File parent, String mimeType, String displayName) throws FileNotFoundException {
        String name = displayName == null || displayName.isEmpty() ? "untitled" : displayName.replace('/', '_');
        String base = name, ext = "";
        if (!Document.MIME_TYPE_DIR.equals(mimeType)) {
            int dot = name.lastIndexOf('.');
            String has = dot > 0 ? name.substring(dot + 1).toLowerCase(Locale.ROOT) : null;
            // A generic binary stream conveys no filename extension. In particular,
            // PPSSPP creates .nomedia, .ini and game assets with this same MIME type.
            String wanted = mimeType == null || "application/octet-stream".equals(mimeType)
                    ? null : MimeTypeMap.getSingleton().getExtensionFromMimeType(mimeType);
            String hasType = has == null ? null : MimeTypeMap.getSingleton().getMimeTypeFromExtension(has);
            if (has != null && (wanted == null || mimeType.equals(hasType))) {
                base = name.substring(0, dot);
                ext = "." + name.substring(dot + 1);
            } else if (wanted != null) {
                ext = "." + wanted;
            }
        }
        File f = new File(parent, base + ext);
        for (int n = 1; f.exists(); n++) {
            if (n > 32) throw new FileNotFoundException("Failed to create unique file");
            f = new File(parent, base + " (" + n + ")" + ext);
        }
        return f;
    }

    @Override public String createDocument(String parentDocumentId, String mimeType, String displayName) throws FileNotFoundException {
        File parent = fileOf(parentDocumentId);
        if (!parent.isDirectory()) throw new IllegalArgumentException("Parent document isn't a directory");
        File f = unique(parent, mimeType, displayName);
        boolean made;
        if (Document.MIME_TYPE_DIR.equals(mimeType)) {
            made = f.mkdir();
        } else {
            try { made = f.createNewFile(); } catch (IOException e) { made = false; }
        }
        if (!made) throw new IllegalStateException("Failed to create " + (Document.MIME_TYPE_DIR.equals(mimeType) ? "directory" : "file") + " in " + parentDocumentId);
        return idOf(f);
    }

    @Override public String renameDocument(String documentId, String displayName) throws FileNotFoundException {
        File f = fileOf(documentId);
        if (!f.exists()) throw new FileNotFoundException("Missing file for " + documentId);
        File to = unique(f.getParentFile(), f.isDirectory() ? Document.MIME_TYPE_DIR : mimeOf(f), displayName);
        if (!f.renameTo(to)) throw new IllegalStateException("Failed to rename to " + to.getName());
        String id = idOf(to);
        return id.equals(documentId) ? null : id;
    }

    @Override public void deleteDocument(String documentId) throws FileNotFoundException {
        File f = fileOf(documentId);
        if (!f.exists()) throw new FileNotFoundException("Missing file for " + documentId);
        if (relativeOf(documentId).isEmpty() || !deleteTree(f)) throw new IllegalStateException("Failed to delete " + documentId);
    }

    private static boolean deleteTree(File f) {
        File[] inside = f.isDirectory() ? f.listFiles() : null;
        if (inside != null) for (File i : inside) if (!deleteTree(i)) return false;
        return f.delete();
    }

    @Override public void removeDocument(String documentId, String parentDocumentId) throws FileNotFoundException {
        deleteDocument(documentId);
    }

    @Override public String moveDocument(String sourceDocumentId, String sourceParentDocumentId, String targetParentDocumentId) throws FileNotFoundException {
        File from = fileOf(sourceDocumentId), into = fileOf(targetParentDocumentId);
        if (!from.exists()) throw new FileNotFoundException("Missing file for " + sourceDocumentId);
        File to = new File(into, from.getName());
        if (to.exists() || !from.renameTo(to)) throw new IllegalStateException("Failed to move to " + targetParentDocumentId);
        return idOf(to);
    }

    @Override public String copyDocument(String sourceDocumentId, String targetParentDocumentId) throws FileNotFoundException {
        File from = fileOf(sourceDocumentId), into = fileOf(targetParentDocumentId);
        if (!from.exists()) throw new FileNotFoundException("Missing file for " + sourceDocumentId);
        File to = unique(into, from.isDirectory() ? Document.MIME_TYPE_DIR : mimeOf(from), from.getName());
        try {
            copyTree(from, to);
        } catch (IOException e) {
            throw new IllegalStateException("Failed to copy " + sourceDocumentId + ": " + e);
        }
        return idOf(to);
    }

    private static void copyTree(File from, File to) throws IOException {
        if (from.isDirectory()) {
            if (!to.mkdir()) throw new IOException("could not make " + to.getName());
            File[] inside = from.listFiles();
            if (inside != null) for (File i : inside) copyTree(i, new File(to, i.getName()));
            return;
        }
        try (FileInputStream in = new FileInputStream(from); FileOutputStream out = new FileOutputStream(to)) {
            byte[] b = new byte[64 * 1024];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
        }
    }

    @Override public DocumentsContract.Path findDocumentPath(String parentDocumentId, String childDocumentId) throws FileNotFoundException {
        String from = parentDocumentId != null ? relativeOf(parentDocumentId) : "", to = relativeOf(childDocumentId);
        if (from == null || to == null || !(from.isEmpty() || to.equals(from) || to.startsWith(from + "/")))
            throw new FileNotFoundException(childDocumentId + " is not found under " + parentDocumentId);
        LinkedList<String> path = new LinkedList<>();
        for (String at = to; ; at = at.contains("/") ? at.substring(0, at.lastIndexOf('/')) : "") {
            path.addFirst(idOf(at));
            if (at.equals(from)) break;
        }
        return new DocumentsContract.Path(parentDocumentId == null ? ROOT : null, path);
    }

    @Override public ParcelFileDescriptor openDocument(String documentId, String mode, CancellationSignal signal) throws FileNotFoundException {
        File f = fileOf(documentId);
        if (f.isDirectory()) throw new FileNotFoundException(documentId + " is a directory");
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.parseMode(mode));
    }
}
