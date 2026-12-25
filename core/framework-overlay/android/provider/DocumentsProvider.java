package android.provider;

import android.content.ContentProvider;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.IntentSender;
import android.content.UriMatcher;
import android.content.pm.ProviderInfo;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.graphics.Point;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Path;
import java.io.FileNotFoundException;
import java.util.List;

/**
 * Megler: Android's base of a documents provider, the provider side of DocumentsContract (core/framework-overlay/android/
 * provider/DocumentsContract.java): the contract's URIs -- roots, a root's recent documents and searches, a document, its
 * children, and the same under a tree -- matched for the provider's authority and handed to the provider's queryRoots,
 * queryRecentDocuments, querySearchDocuments, queryDocument and queryChildDocuments; getType, openFile and the typed and
 * thumbnail opens to getDocumentType, openDocument, openTypedDocument and openDocumentThumbnail; and the contract's methods
 * through call (create, rename, delete, copy, move, remove, is-child, eject, find the path, the metadata) to the provider's
 * methods of those names, their answers in the extras DocumentsContract reads. A document of a tree must be the tree's or
 * under it (isChildDocument), as Android enforces.
 *
 * Why. The original was the generated signatures alone: a query or call of a documents provider of an app's own answered
 * nothing, as DocumentsContract had built nothing (issue #37).
 *
 * Not here: Android's permission checks of the documents UI's grants (a single app runs here, and asks its own provider).
 */
public abstract class DocumentsProvider extends ContentProvider {
    private static final int MATCH_ROOTS = 1, MATCH_ROOT = 2, MATCH_RECENT = 3, MATCH_SEARCH = 4, MATCH_DOCUMENT = 5, MATCH_CHILDREN = 6,
        MATCH_DOCUMENT_TREE = 7, MATCH_CHILDREN_TREE = 8;
    private String mAuthority;
    private UriMatcher mMatcher;

    public DocumentsProvider() { super(); }

    @Override
    public void attachInfo(Context context, ProviderInfo info) {
        registerAuthority(info != null ? info.authority : null);
        super.attachInfo(context, info);
    }

    public void attachInfoForTesting(Context context, ProviderInfo info) {
        attachInfo(context, info);
    }

    private void registerAuthority(String authority) {
        if (authority == null) return;
        // (a provider of several authorities is matched for the first, as Android's ProviderInfo names one)
        mAuthority = authority.split(";")[0].trim();
        mMatcher = new UriMatcher(UriMatcher.NO_MATCH);
        mMatcher.addURI(mAuthority, "root", MATCH_ROOTS);
        mMatcher.addURI(mAuthority, "root/*", MATCH_ROOT);
        mMatcher.addURI(mAuthority, "root/*/recent", MATCH_RECENT);
        mMatcher.addURI(mAuthority, "root/*/search", MATCH_SEARCH);
        mMatcher.addURI(mAuthority, "document/*", MATCH_DOCUMENT);
        mMatcher.addURI(mAuthority, "document/*/children", MATCH_CHILDREN);
        mMatcher.addURI(mAuthority, "tree/*/document/*", MATCH_DOCUMENT_TREE);
        mMatcher.addURI(mAuthority, "tree/*/document/*/children", MATCH_CHILDREN_TREE);
    }

    private int match(Uri uri) {
        if (mMatcher == null) registerAuthority(uri.getAuthority());
        return mMatcher.match(uri);
    }

    /* A document of a tree must be the tree's own or under it, as Android's enforceTree has it. */
    private void enforceTree(Uri documentUri) {
        if (!DocumentsContract.isTreeUri(documentUri)) return;
        String parent = DocumentsContract.getTreeDocumentId(documentUri), child = DocumentsContract.getDocumentId(documentUri);
        if (java.util.Objects.equals(parent, child)) return;
        if (!isChildDocument(parent, child))
            throw new SecurityException("Document " + child + " is not a descendant of " + parent);
    }

    private String checkedDocumentId(String authority, Uri uri) {
        if (uri == null || !authority.equals(uri.getAuthority()))
            throw new SecurityException("Document must belong to " + authority);
        enforceTree(uri);
        return DocumentsContract.getDocumentId(uri);
    }

    public boolean isChildDocument(String parentDocumentId, String documentId) { return false; }

    public abstract Cursor queryRoots(String[] projection) throws FileNotFoundException;

    public Cursor queryRecentDocuments(String rootId, String[] projection) throws FileNotFoundException {
        throw new UnsupportedOperationException("Recent not supported");
    }

    public Cursor queryRecentDocuments(String rootId, String[] projection, Bundle queryArgs, CancellationSignal signal) throws FileNotFoundException {
        return queryRecentDocuments(rootId, projection);
    }

    public abstract Cursor queryDocument(String documentId, String[] projection) throws FileNotFoundException;

    public abstract Cursor queryChildDocuments(String parentDocumentId, String[] projection, String sortOrder) throws FileNotFoundException;

    public Cursor queryChildDocuments(String parentDocumentId, String[] projection, Bundle queryArgs) throws FileNotFoundException {
        return queryChildDocuments(parentDocumentId, projection, queryArgs != null ? queryArgs.getString(ContentResolver.QUERY_ARG_SQL_SORT_ORDER) : null);
    }

    public Cursor queryChildDocumentsForManage(String parentDocumentId, String[] projection, String sortOrder) throws FileNotFoundException {
        throw new UnsupportedOperationException("Manage not supported");
    }

    public Cursor querySearchDocuments(String rootId, String query, String[] projection) throws FileNotFoundException {
        throw new UnsupportedOperationException("Search not supported");
    }

    public Cursor querySearchDocuments(String rootId, String[] projection, Bundle queryArgs) throws FileNotFoundException {
        return querySearchDocuments(rootId, DocumentsContract.getSearchDocumentsQuery(queryArgs), projection);
    }

    public String getDocumentType(String documentId) throws FileNotFoundException {
        try (Cursor c = queryDocument(documentId, null)) {
            if (c != null && c.moveToFirst()) {
                int i = c.getColumnIndex(Document.COLUMN_MIME_TYPE);
                return i >= 0 ? c.getString(i) : null;
            }
            return null;
        }
    }

    public String createDocument(String parentDocumentId, String mimeType, String displayName) throws FileNotFoundException {
        throw new UnsupportedOperationException("Create not supported");
    }

    public String renameDocument(String documentId, String displayName) throws FileNotFoundException {
        throw new UnsupportedOperationException("Rename not supported");
    }

    public void deleteDocument(String documentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("Delete not supported");
    }

    public String copyDocument(String sourceDocumentId, String targetParentDocumentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("Copy not supported");
    }

    public String moveDocument(String sourceDocumentId, String sourceParentDocumentId, String targetParentDocumentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("Move not supported");
    }

    public void removeDocument(String documentId, String parentDocumentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("Remove not supported");
    }

    public Path findDocumentPath(String parentDocumentId, String childDocumentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("findDocumentPath not supported.");
    }

    public IntentSender createWebLinkIntent(String documentId, Bundle options) throws FileNotFoundException {
        throw new UnsupportedOperationException("createWebLink is not supported.");
    }

    public void ejectRoot(String rootId) {
        throw new UnsupportedOperationException("Eject not supported");
    }

    public Bundle getDocumentMetadata(String documentId) throws FileNotFoundException {
        throw new UnsupportedOperationException("Metadata not supported");
    }

    public void revokeDocumentPermission(String documentId) {}

    public abstract ParcelFileDescriptor openDocument(String documentId, String mode, CancellationSignal signal) throws FileNotFoundException;

    public AssetFileDescriptor openDocumentThumbnail(String documentId, Point sizeHint, CancellationSignal signal) throws FileNotFoundException {
        throw new UnsupportedOperationException("Thumbnails not supported");
    }

    public AssetFileDescriptor openTypedDocument(String documentId, String mimeTypeFilter, Bundle opts, CancellationSignal signal) throws FileNotFoundException {
        throw new FileNotFoundException("The requested MIME type is not supported.");
    }

    public String[] getDocumentStreamTypes(String documentId, String mimeTypeFilter) {
        return null;
    }

    @Override
    public final Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        try {
            switch (match(uri)) {
            case MATCH_ROOTS: return queryRoots(projection);
            case MATCH_RECENT: return queryRecentDocuments(DocumentsContract.getRootId(uri), projection);
            case MATCH_SEARCH: return querySearchDocuments(DocumentsContract.getRootId(uri), DocumentsContract.getSearchDocumentsQuery(uri), projection);
            case MATCH_DOCUMENT: case MATCH_DOCUMENT_TREE:
                enforceTree(uri);
                return queryDocument(DocumentsContract.getDocumentId(uri), projection);
            case MATCH_CHILDREN: case MATCH_CHILDREN_TREE:
                enforceTree(uri);
                return DocumentsContract.isManageMode(uri) ? queryChildDocumentsForManage(DocumentsContract.getDocumentId(uri), projection, sortOrder)
                    : queryChildDocuments(DocumentsContract.getDocumentId(uri), projection, sortOrder);
            default: throw new UnsupportedOperationException("Unsupported Uri " + uri);
            }
        } catch (FileNotFoundException e) {
            android.util.Log.w("DocumentsProvider", "Failed during query", e);
            return null;
        }
    }

    @Override
    public Cursor query(Uri uri, String[] projection, Bundle queryArgs, CancellationSignal signal) {
        try {
            switch (match(uri)) {
            case MATCH_RECENT: return queryRecentDocuments(DocumentsContract.getRootId(uri), projection, queryArgs, signal);
            case MATCH_SEARCH: return querySearchDocuments(DocumentsContract.getRootId(uri), projection, queryArgs);
            case MATCH_CHILDREN: case MATCH_CHILDREN_TREE:
                enforceTree(uri);
                if (!DocumentsContract.isManageMode(uri)) return queryChildDocuments(DocumentsContract.getDocumentId(uri), projection, queryArgs);
                break;
            default: break;
            }
        } catch (FileNotFoundException e) {
            android.util.Log.w("DocumentsProvider", "Failed during query", e);
            return null;
        }
        return super.query(uri, projection, queryArgs, signal);
    }

    @Override
    public final String getType(Uri uri) {
        try {
            switch (match(uri)) {
            case MATCH_ROOT: return DocumentsContract.Root.MIME_TYPE_ITEM;
            case MATCH_DOCUMENT: case MATCH_DOCUMENT_TREE:
                enforceTree(uri);
                return getDocumentType(DocumentsContract.getDocumentId(uri));
            default: return null;
            }
        } catch (FileNotFoundException e) {
            android.util.Log.w("DocumentsProvider", "Failed during getType", e);
            return null;
        }
    }

    public String getTypeAnonymous(Uri uri) {
        return getType(uri);
    }

    @Override
    public final Uri insert(Uri uri, ContentValues values) {
        throw new UnsupportedOperationException("Insert not supported");
    }

    @Override
    public final int delete(Uri uri, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("Delete not supported");
    }

    @Override
    public final int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("Update not supported");
    }

    /* The contract's methods (DocumentsContract.createDocument and the rest), as Android's callUnchecked answers them. */
    @Override
    public Bundle call(String method, String arg, Bundle extras) {
        if (method == null || !method.startsWith("android:")) return super.call(method, arg, extras);
        try {
            return callUnchecked(method, arg, extras);
        } catch (FileNotFoundException e) {
            throw new IllegalStateException("Failed call " + method, e);
        }
    }

    private Bundle callUnchecked(String method, String arg, Bundle extras) throws FileNotFoundException {
        Bundle out = new Bundle();
        if (DocumentsContract.METHOD_EJECT_ROOT.equals(method)) {
            Uri rootUri = extras.getParcelable(DocumentsContract.EXTRA_URI);
            ejectRoot(DocumentsContract.getRootId(rootUri));
            return out;
        }
        Uri documentUri = extras.getParcelable(DocumentsContract.EXTRA_URI);
        String authority = documentUri.getAuthority(), documentId = DocumentsContract.getDocumentId(documentUri);
        if (mAuthority != null && !mAuthority.equals(authority))
            throw new SecurityException("Requested authority " + authority + " doesn't match provider " + mAuthority);
        enforceTree(documentUri);
        if (DocumentsContract.METHOD_IS_CHILD_DOCUMENT.equals(method)) {
            Uri childUri = extras.getParcelable(DocumentsContract.EXTRA_TARGET_URI);
            out.putBoolean(DocumentsContract.EXTRA_RESULT, authority.equals(childUri.getAuthority())
                && isChildDocument(documentId, DocumentsContract.getDocumentId(childUri)));
        } else if (DocumentsContract.METHOD_CREATE_DOCUMENT.equals(method)) {
            String created = createDocument(documentId, extras.getString(Document.COLUMN_MIME_TYPE), extras.getString(Document.COLUMN_DISPLAY_NAME));
            out.putParcelable(DocumentsContract.EXTRA_URI, DocumentsContract.buildDocumentUriMaybeUsingTree(documentUri, created));
        } else if (DocumentsContract.METHOD_RENAME_DOCUMENT.equals(method)) {
            String renamed = renameDocument(documentId, extras.getString(Document.COLUMN_DISPLAY_NAME));
            if (renamed != null) out.putParcelable(DocumentsContract.EXTRA_URI, DocumentsContract.buildDocumentUriMaybeUsingTree(documentUri, renamed));
        } else if (DocumentsContract.METHOD_DELETE_DOCUMENT.equals(method)) {
            deleteDocument(documentId);
        } else if (DocumentsContract.METHOD_COPY_DOCUMENT.equals(method)) {
            Uri target = extras.getParcelable(DocumentsContract.EXTRA_TARGET_URI);
            String copied = copyDocument(documentId, checkedDocumentId(authority, target));
            if (copied != null) out.putParcelable(DocumentsContract.EXTRA_URI, DocumentsContract.buildDocumentUriMaybeUsingTree(target, copied));
        } else if (DocumentsContract.METHOD_MOVE_DOCUMENT.equals(method)) {
            Uri parent = extras.getParcelable(DocumentsContract.EXTRA_PARENT_URI), target = extras.getParcelable(DocumentsContract.EXTRA_TARGET_URI);
            String moved = moveDocument(documentId, checkedDocumentId(authority, parent), checkedDocumentId(authority, target));
            if (moved != null) out.putParcelable(DocumentsContract.EXTRA_URI, DocumentsContract.buildDocumentUriMaybeUsingTree(target, moved));
        } else if (DocumentsContract.METHOD_REMOVE_DOCUMENT.equals(method)) {
            Uri parent = extras.getParcelable(DocumentsContract.EXTRA_PARENT_URI);
            removeDocument(documentId, DocumentsContract.getDocumentId(parent));
        } else if (DocumentsContract.METHOD_FIND_DOCUMENT_PATH.equals(method)) {
            boolean tree = DocumentsContract.isTreeUri(documentUri);
            Path path = findDocumentPath(tree ? DocumentsContract.getTreeDocumentId(documentUri) : null, documentId);
            // (under a tree, the path from the tree's own document, with no root)
            if (tree && path != null) path = new Path(null, path.getPath());
            out.putParcelable(DocumentsContract.EXTRA_RESULT, path);
        } else if (DocumentsContract.METHOD_CREATE_WEB_LINK_INTENT.equals(method)) {
            out.putParcelable(DocumentsContract.EXTRA_RESULT, createWebLinkIntent(documentId, extras.getBundle(DocumentsContract.EXTRA_OPTIONS)));
        } else if (DocumentsContract.METHOD_GET_DOCUMENT_METADATA.equals(method)) {
            return getDocumentMetadata(documentId);
        } else {
            throw new UnsupportedOperationException("Method not supported " + method);
        }
        return out;
    }

    @Override
    public final ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        enforceTree(uri);
        return openDocument(DocumentsContract.getDocumentId(uri), mode, null);
    }

    @Override
    public final ParcelFileDescriptor openFile(Uri uri, String mode, CancellationSignal signal) throws FileNotFoundException {
        enforceTree(uri);
        return openDocument(DocumentsContract.getDocumentId(uri), mode, signal);
    }

    @Override
    public final AssetFileDescriptor openAssetFile(Uri uri, String mode) throws FileNotFoundException {
        enforceTree(uri);
        ParcelFileDescriptor fd = openDocument(DocumentsContract.getDocumentId(uri), mode, null);
        return fd != null ? new AssetFileDescriptor(fd, 0, -1) : null;
    }

    @Override
    public final AssetFileDescriptor openTypedAssetFile(Uri uri, String mimeTypeFilter, Bundle opts) throws FileNotFoundException {
        return openTypedAssetFile(uri, mimeTypeFilter, opts, null);
    }

    /* A thumbnail where the options ask a size (ContentResolver.EXTRA_SIZE), the whole document where any type will do or
       its own type is one asked for, else the provider's conversion (openTypedDocument), as Android's. */
    public AssetFileDescriptor openTypedAssetFile(Uri uri, String mimeTypeFilter, Bundle opts, CancellationSignal signal) throws FileNotFoundException {
        enforceTree(uri);
        String documentId = DocumentsContract.getDocumentId(uri);
        if (opts != null && opts.containsKey(ContentResolver.EXTRA_SIZE)) {
            Point size = opts.getParcelable(ContentResolver.EXTRA_SIZE);
            return openDocumentThumbnail(documentId, size, signal);
        }
        if ("*/*".equals(mimeTypeFilter) || mimeTypeFilter == null) return openAssetFile(uri, "r");
        String type = getType(uri);
        if (type != null && matches(type, mimeTypeFilter)) return openAssetFile(uri, "r");
        return openTypedDocument(documentId, mimeTypeFilter, opts, signal);
    }

    private static boolean matches(String type, String filter) {
        String[] t = type.split("/"), f = filter.split("/");
        return t.length == 2 && f.length == 2 && ("*".equals(f[0]) || f[0].equals(t[0])) && ("*".equals(f[1]) || f[1].equals(t[1]));
    }

    public String[] getStreamTypes(Uri uri, String mimeTypeFilter) {
        try {
            switch (match(uri)) {
            case MATCH_DOCUMENT: case MATCH_DOCUMENT_TREE:
                return getDocumentStreamTypes(DocumentsContract.getDocumentId(uri), mimeTypeFilter);
            default: return null;
            }
        } catch (RuntimeException e) {
            return null;
        }
    }

    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public android.database.Cursor queryTrashDocuments(java.lang.String[] p0) { return null; }
    public java.lang.String restoreDocumentFromTrash(java.lang.String p0, java.lang.String p1) { return null; }
    public java.lang.String trashDocument(java.lang.String p0) { return null; }
    // ---- end of generated members
}
