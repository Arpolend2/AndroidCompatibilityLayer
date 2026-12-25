package android.provider;

import android.content.ContentProvider;
import android.content.ContentProviderClient;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ResolveInfo;
import android.content.res.AssetFileDescriptor;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.Parcelable;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Objects;

/**
 * Megler: the Storage Access Framework's contract between an app and a documents provider, as Android's (API 29, with the
 * members of later ones the platform's framework.jar has): the URIs of roots, documents, children, recent documents,
 * searches and trees -- content://authority/root/..., /document/<id>, /tree/<id>/document/<id> -- built and taken apart,
 * and the provider's methods (create, rename, delete, copy, move, remove, is-child, eject, find the path, the metadata)
 * called through ContentResolver.call with the same method names and extras Android's DocumentsProvider answers.
 *
 * Why. The original was the generated signatures alone: every builder said null. Material Files builds the tree URIs of
 * Android/data and Android/obb in a class's static initializer (buildTreeDocumentUri, then buildDocumentUriUsingTree), and
 * the null failed that initialiser, so its "Add storage" dialog ended the whole app (issue #37).
 *
 * Which authorities are documents providers' (isDocumentUri, isRootUri, isRootsUri): those the package manager answers for
 * the provider interface, a provider of the app's that is a DocumentsProvider, and the system's own three -- external
 * storage's, downloads' and media's -- whose URIs apps are given by Android's documents UI.
 */
public final class DocumentsContract {
    private static final String TAG = "DocumentsContract";
    public static final java.lang.String ACTION_DOCUMENT_ROOT_SETTINGS = "android.provider.action.DOCUMENT_ROOT_SETTINGS";
    public static final java.lang.String ACTION_DOCUMENT_SETTINGS = "android.provider.action.DOCUMENT_SETTINGS";
    public static final java.lang.String ACTION_MANAGE_DOCUMENT = "android.provider.action.MANAGE_DOCUMENT";
    public static final java.lang.String DOWNLOADS_PROVIDER_AUTHORITY = "downloads";
    public static final java.lang.String EXTERNAL_STORAGE_PRIMARY_EMULATED_ROOT_ID = "primary";
    public static final java.lang.String EXTERNAL_STORAGE_PROVIDER_AUTHORITY = "com.android.externalstorage.documents";
    public static final java.lang.String EXTRA_ERROR = "error";
    public static final java.lang.String EXTRA_EXCLUDED_USERS = "android.provider.extra.EXCLUDED_USERS";
    public static final java.lang.String EXTRA_EXCLUDE_SELF = "android.provider.extra.EXCLUDE_SELF";
    public static final java.lang.String EXTRA_INFO = "info";
    public static final java.lang.String EXTRA_INITIAL_URI = "android.provider.extra.INITIAL_URI";
    public static final java.lang.String EXTRA_LOADING = "loading";
    public static final java.lang.String EXTRA_OPTIONS = "options";
    public static final java.lang.String EXTRA_ORIENTATION = "android.provider.extra.ORIENTATION";
    public static final java.lang.String EXTRA_PACKAGE_NAME = "android.intent.extra.PACKAGE_NAME";
    public static final java.lang.String EXTRA_PARENT_URI = "parentUri";
    public static final java.lang.String EXTRA_PROMPT = "android.provider.extra.PROMPT";
    public static final java.lang.String EXTRA_RESULT = "result";
    public static final java.lang.String EXTRA_SHOW_ADVANCED = "android.provider.extra.SHOW_ADVANCED";
    public static final java.lang.String EXTRA_TARGET_URI = "android.content.extra.TARGET_URI";
    public static final java.lang.String EXTRA_URI = "uri";
    public static final java.lang.String EXTRA_URI_PERMISSIONS = "uriPermissions";
    public static final java.lang.String METADATA_EXIF = "android:documentExif";
    public static final java.lang.String METADATA_TREE_COUNT = "android:metadataTreeCount";
    public static final java.lang.String METADATA_TREE_SIZE = "android:metadataTreeSize";
    public static final java.lang.String METADATA_TYPES = "android:documentMetadataTypes";
    public static final java.lang.String METHOD_COPY_DOCUMENT = "android:copyDocument";
    public static final java.lang.String METHOD_CREATE_DOCUMENT = "android:createDocument";
    public static final java.lang.String METHOD_CREATE_WEB_LINK_INTENT = "android:createWebLinkIntent";
    public static final java.lang.String METHOD_DELETE_DOCUMENT = "android:deleteDocument";
    public static final java.lang.String METHOD_EJECT_ROOT = "android:ejectRoot";
    public static final java.lang.String METHOD_FIND_DOCUMENT_PATH = "android:findDocumentPath";
    public static final java.lang.String METHOD_GET_DOCUMENT_METADATA = "android:getDocumentMetadata";
    public static final java.lang.String METHOD_IS_CHILD_DOCUMENT = "android:isChildDocument";
    public static final java.lang.String METHOD_MOVE_DOCUMENT = "android:moveDocument";
    public static final java.lang.String METHOD_REMOVE_DOCUMENT = "android:removeDocument";
    public static final java.lang.String METHOD_RENAME_DOCUMENT = "android:renameDocument";
    public static final java.lang.String METHOD_RESTORE_DOCUMENT_FROM_TRASH = "android:restoreDocumentFromTrash";
    public static final java.lang.String METHOD_TRASH_DOCUMENT = "android:trashDocument";
    public static final java.lang.String PACKAGE_DOCUMENTS_UI = "com.android.documentsui";
    public static final java.lang.String PROVIDER_INTERFACE = "android.content.action.DOCUMENTS_PROVIDER";
    public static final java.lang.String QUERY_ARG_DISPLAY_NAME = "android:query-arg-display-name";
    public static final java.lang.String QUERY_ARG_EXCLUDE_MEDIA = "android:query-arg-exclude-media";
    public static final java.lang.String QUERY_ARG_FILE_SIZE_OVER = "android:query-arg-file-size-over";
    public static final java.lang.String QUERY_ARG_LAST_MODIFIED_AFTER = "android:query-arg-last-modified-after";
    public static final java.lang.String QUERY_ARG_MIME_TYPES = "android:query-arg-mime-types";

    /* The paths of Android's documents URIs, and their query parameters. */
    private static final String PATH_ROOT = "root", PATH_RECENT = "recent", PATH_DOCUMENT = "document", PATH_CHILDREN = "children",
        PATH_SEARCH = "search", PATH_TREE = "tree", PARAM_QUERY = "query", PARAM_MANAGE = "manage";
    /* The documents providers of Android's own that an app is given URIs of by the documents UI. */
    private static final String[] SYSTEM_AUTHORITIES = { EXTERNAL_STORAGE_PROVIDER_AUTHORITY, "com.android.providers.downloads.documents",
        "com.android.providers.media.documents" };

    protected DocumentsContract() {}

    public static Uri buildRootsUri(String authority) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_ROOT).build();
    }

    public static Uri buildRootUri(String authority, String rootId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_ROOT).appendPath(rootId).build();
    }

    public static Uri buildRecentDocumentsUri(String authority, String rootId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_ROOT).appendPath(rootId)
            .appendPath(PATH_RECENT).build();
    }

    public static Uri buildTreeDocumentUri(String authority, String documentId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_TREE).appendPath(documentId).build();
    }

    public static Uri buildDocumentUri(String authority, String documentId) {
        return baseDocumentUri(authority).appendPath(documentId).build();
    }

    /* A single user here: the URI of the one user's document, as ContentProvider.maybeAddUserId leaves the caller's own. */
    public static Uri buildDocumentUriAsUser(String authority, String documentId, android.os.UserHandle user) {
        return buildDocumentUri(authority, documentId);
    }

    public static Uri buildBaseDocumentUri(String authority) {
        return baseDocumentUri(authority).build();
    }

    private static Uri.Builder baseDocumentUri(String authority) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_DOCUMENT);
    }

    public static Uri buildDocumentUriUsingTree(Uri treeUri, String documentId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(treeUri.getAuthority()).appendPath(PATH_TREE)
            .appendPath(getTreeDocumentId(treeUri)).appendPath(PATH_DOCUMENT).appendPath(documentId).build();
    }

    public static Uri buildDocumentUriMaybeUsingTree(Uri baseUri, String documentId) {
        return isTreeUri(baseUri) ? buildDocumentUriUsingTree(baseUri, documentId) : buildDocumentUri(baseUri.getAuthority(), documentId);
    }

    public static Uri buildChildDocumentsUri(String authority, String parentDocumentId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_DOCUMENT)
            .appendPath(parentDocumentId).appendPath(PATH_CHILDREN).build();
    }

    public static Uri buildChildDocumentsUriUsingTree(Uri treeUri, String parentDocumentId) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(treeUri.getAuthority()).appendPath(PATH_TREE)
            .appendPath(getTreeDocumentId(treeUri)).appendPath(PATH_DOCUMENT).appendPath(parentDocumentId).appendPath(PATH_CHILDREN).build();
    }

    public static Uri buildSearchDocumentsUri(String authority, String rootId, String query) {
        return new Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT).authority(authority).appendPath(PATH_ROOT).appendPath(rootId)
            .appendPath(PATH_SEARCH).appendQueryParameter(PARAM_QUERY, query).build();
    }

    public static boolean isDocumentUri(Context context, Uri uri) {
        if (isContentUri(uri) && isDocumentsProvider(context, uri.getAuthority())) {
            List<String> paths = uri.getPathSegments();
            if (paths.size() == 2) return PATH_DOCUMENT.equals(paths.get(0));
            if (paths.size() == 4) return PATH_TREE.equals(paths.get(0)) && PATH_DOCUMENT.equals(paths.get(2));
        }
        return false;
    }

    public static boolean isRootsUri(Context context, Uri uri) {
        return isContentUri(uri) && isDocumentsProvider(context, uri.getAuthority()) && uri.getPathSegments().size() == 1
            && PATH_ROOT.equals(uri.getPathSegments().get(0));
    }

    public static boolean isRootUri(Context context, Uri uri) {
        if (isContentUri(uri) && isDocumentsProvider(context, uri.getAuthority())) {
            List<String> paths = uri.getPathSegments();
            return paths.size() == 2 && PATH_ROOT.equals(paths.get(0));
        }
        return false;
    }

    public static boolean isContentUri(Uri uri) {
        return uri != null && ContentResolver.SCHEME_CONTENT.equals(uri.getScheme());
    }

    public static boolean isTreeUri(Uri uri) {
        List<String> paths = uri.getPathSegments();
        return paths.size() >= 2 && PATH_TREE.equals(paths.get(0));
    }

    private static boolean isDocumentsProvider(Context context, String authority) {
        if (authority == null) return false;
        for (String a : SYSTEM_AUTHORITIES) if (a.equals(authority)) return true;
        if (context != null) {
            try {
                List<ResolveInfo> infos = context.getPackageManager().queryIntentContentProviders(new Intent(PROVIDER_INTERFACE), 0);
                if (infos != null)
                    for (ResolveInfo info : infos)
                        if (info.providerInfo != null && authority.equals(info.providerInfo.authority)) return true;
            } catch (RuntimeException e) {
                // (the package manager's answer is only one of the ways to know)
            }
            ContentProviderClient client = context.getContentResolver().acquireUnstableContentProviderClient(authority);
            if (client != null) {
                try {
                    ContentProvider p = client.getLocalContentProvider();
                    return p instanceof DocumentsProvider;
                } finally {
                    client.close();
                }
            }
        }
        return false;
    }

    public static String getRootId(Uri rootUri) {
        List<String> paths = rootUri.getPathSegments();
        if (paths.size() >= 2 && PATH_ROOT.equals(paths.get(0))) return paths.get(1);
        throw new IllegalArgumentException("Invalid URI: " + rootUri);
    }

    public static String getDocumentId(Uri documentUri) {
        List<String> paths = documentUri.getPathSegments();
        if (paths.size() >= 2 && PATH_DOCUMENT.equals(paths.get(0))) return paths.get(1);
        if (paths.size() >= 4 && PATH_TREE.equals(paths.get(0)) && PATH_DOCUMENT.equals(paths.get(2))) return paths.get(3);
        throw new IllegalArgumentException("Invalid URI: " + documentUri);
    }

    public static String getTreeDocumentId(Uri documentUri) {
        List<String> paths = documentUri.getPathSegments();
        if (paths.size() >= 2 && PATH_TREE.equals(paths.get(0))) return paths.get(1);
        throw new IllegalArgumentException("Invalid URI: " + documentUri);
    }

    public static String getSearchDocumentsQuery(Uri searchDocumentsUri) {
        return searchDocumentsUri.getQueryParameter(PARAM_QUERY);
    }

    public static String getSearchDocumentsQuery(Bundle bundle) {
        Objects.requireNonNull(bundle, "bundle can not be null");
        return bundle.getString(QUERY_ARG_DISPLAY_NAME, "");
    }

    public static String[] getHandledQueryArguments(Bundle queryArgs) {
        if (queryArgs == null) return new String[0];
        ArrayList<String> args = new ArrayList<>();
        for (String a : new String[] { QUERY_ARG_EXCLUDE_MEDIA, QUERY_ARG_DISPLAY_NAME, QUERY_ARG_FILE_SIZE_OVER, QUERY_ARG_LAST_MODIFIED_AFTER,
                QUERY_ARG_MIME_TYPES })
            if (queryArgs.keySet().contains(a)) args.add(a);
        return args.toArray(new String[0]);
    }

    public static boolean matchSearchQueryArguments(Bundle queryArgs, String displayName, String mimeType, long lastModified, long size) {
        if (queryArgs == null) return true;
        String name = queryArgs.getString(QUERY_ARG_DISPLAY_NAME, "");
        if (!name.isEmpty() && (displayName == null || !displayName.toLowerCase(Locale.ROOT).contains(name.toLowerCase(Locale.ROOT)))) return false;
        long over = queryArgs.getLong(QUERY_ARG_FILE_SIZE_OVER, -1);
        if (over != -1 && size < over) return false;
        long after = queryArgs.getLong(QUERY_ARG_LAST_MODIFIED_AFTER, -1);
        if (after != -1 && lastModified < after) return false;
        String[] types = queryArgs.getStringArray(QUERY_ARG_MIME_TYPES);
        if (types != null && types.length > 0) {
            String mime = normalize(mimeType);
            for (String t : types) if (mimeMatches(mime, normalize(t))) return true;
            return false;
        }
        return true;
    }

    /* Intent.normalizeMimeType's: lower case, without parameters. */
    private static String normalize(String type) {
        if (type == null) return null;
        type = type.trim().toLowerCase(Locale.ROOT);
        int semi = type.indexOf(';');
        return semi >= 0 ? type.substring(0, semi) : type;
    }

    /* MimeTypeFilter.matches: "type/subtype" against a filter whose either part may be "*". */
    private static boolean mimeMatches(String mime, String filter) {
        if (mime == null || filter == null) return false;
        String[] m = mime.split("/"), f = filter.split("/");
        if (m.length != 2 || f.length != 2) return false;
        return ("*".equals(f[0]) || f[0].equals(m[0])) && ("*".equals(f[1]) || f[1].equals(m[1]));
    }

    public static Uri setManageMode(Uri uri) {
        return uri.buildUpon().appendQueryParameter(PARAM_MANAGE, "true").build();
    }

    public static boolean isManageMode(Uri uri) {
        return uri.getBooleanQueryParameter(PARAM_MANAGE, false);
    }

    public static android.graphics.Bitmap getDocumentThumbnail(ContentResolver content, Uri documentUri, android.graphics.Point size,
                                                               android.os.CancellationSignal signal) throws FileNotFoundException {
        Bundle opts = new Bundle();
        opts.putParcelable(ContentResolver.EXTRA_SIZE, size);
        try (AssetFileDescriptor afd = content.openTypedAssetFileDescriptor(documentUri, "image/*", opts)) {
            if (afd == null) return null;
            try (java.io.InputStream in = afd.createInputStream()) {
                return android.graphics.BitmapFactory.decodeStream(in);
            }
        } catch (FileNotFoundException e) {
            throw e;
        } catch (java.io.IOException | RuntimeException e) {
            android.util.Log.w(TAG, "Failed to load thumbnail for " + documentUri + ": " + e);
            return null;
        }
    }

    /* The provider's method through ContentResolver.call, with the document's URI as EXTRA_URI, as Android's calls it; what
       the provider threw is logged and null said, but a FileNotFoundException, which is thrown on (rethrowIfNecessary). */
    private static Bundle call(ContentResolver content, Uri uri, String method, Bundle in) throws FileNotFoundException {
        in.putParcelable(EXTRA_URI, uri);
        try {
            return content.call(uri, method, null, in);
        } catch (RuntimeException e) {
            if (e.getCause() instanceof FileNotFoundException) throw (FileNotFoundException) e.getCause();
            android.util.Log.w(TAG, "Failed " + method + " of " + uri, e);
            return null;
        }
    }

    public static Uri createDocument(ContentResolver content, Uri parentDocumentUri, String mimeType, String displayName) throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putString(Document.COLUMN_MIME_TYPE, mimeType);
        in.putString(Document.COLUMN_DISPLAY_NAME, displayName);
        Bundle out = call(content, parentDocumentUri, METHOD_CREATE_DOCUMENT, in);
        return out != null ? (Uri) out.getParcelable(EXTRA_URI) : null;
    }

    public static boolean isChildDocument(ContentResolver content, Uri parentDocumentUri, Uri childDocumentUri) throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putParcelable(EXTRA_TARGET_URI, childDocumentUri);
        Bundle out = call(content, parentDocumentUri, METHOD_IS_CHILD_DOCUMENT, in);
        // (no answer, or one without the result: Android's RemoteException, logged, and false)
        if (out == null || !out.containsKey(EXTRA_RESULT)) {
            android.util.Log.w(TAG, "Failed to get a response from isChildDocument query of " + parentDocumentUri);
            return false;
        }
        return out.getBoolean(EXTRA_RESULT);
    }

    public static Uri renameDocument(ContentResolver content, Uri documentUri, String displayName) throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putString(Document.COLUMN_DISPLAY_NAME, displayName);
        Bundle out = call(content, documentUri, METHOD_RENAME_DOCUMENT, in);
        if (out == null) return null;
        Uri renamed = out.getParcelable(EXTRA_URI);
        return renamed != null ? renamed : documentUri;
    }

    public static boolean deleteDocument(ContentResolver content, Uri documentUri) throws FileNotFoundException {
        return call(content, documentUri, METHOD_DELETE_DOCUMENT, new Bundle()) != null;
    }

    public static Uri copyDocument(ContentResolver content, Uri sourceDocumentUri, Uri targetParentDocumentUri) throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putParcelable(EXTRA_TARGET_URI, targetParentDocumentUri);
        Bundle out = call(content, sourceDocumentUri, METHOD_COPY_DOCUMENT, in);
        return out != null ? (Uri) out.getParcelable(EXTRA_URI) : null;
    }

    public static Uri moveDocument(ContentResolver content, Uri sourceDocumentUri, Uri sourceParentDocumentUri, Uri targetParentDocumentUri)
            throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putParcelable(EXTRA_PARENT_URI, sourceParentDocumentUri);
        in.putParcelable(EXTRA_TARGET_URI, targetParentDocumentUri);
        Bundle out = call(content, sourceDocumentUri, METHOD_MOVE_DOCUMENT, in);
        return out != null ? (Uri) out.getParcelable(EXTRA_URI) : null;
    }

    public static boolean removeDocument(ContentResolver content, Uri documentUri, Uri parentDocumentUri) throws FileNotFoundException {
        Bundle in = new Bundle();
        in.putParcelable(EXTRA_PARENT_URI, parentDocumentUri);
        return call(content, documentUri, METHOD_REMOVE_DOCUMENT, in) != null;
    }

    public static void ejectRoot(ContentResolver content, Uri rootUri) {
        try {
            call(content, rootUri, METHOD_EJECT_ROOT, new Bundle());
        } catch (FileNotFoundException e) {
            throw new IllegalStateException(e);
        }
    }

    public static Bundle getDocumentMetadata(ContentResolver content, Uri documentUri) throws FileNotFoundException {
        return call(content, documentUri, METHOD_GET_DOCUMENT_METADATA, new Bundle());
    }

    public static Path findDocumentPath(ContentResolver content, Uri treeUri) throws FileNotFoundException {
        Bundle out = call(content, treeUri, METHOD_FIND_DOCUMENT_PATH, new Bundle());
        return out != null ? (Path) out.getParcelable(EXTRA_RESULT) : null;
    }

    public static android.content.IntentSender createWebLinkIntent(ContentResolver content, Uri uri, Bundle options) throws FileNotFoundException {
        Bundle in = new Bundle();
        if (options != null) in.putBundle(EXTRA_OPTIONS, options);
        Bundle out = call(content, uri, METHOD_CREATE_WEB_LINK_INTENT, in);
        return out != null ? (android.content.IntentSender) out.getParcelable(EXTRA_RESULT) : null;
    }

    /* A picture file as its own thumbnail: Android gives the EXIF thumbnail's range where the file has one, else the whole
       file, which is what is given here. */
    public static AssetFileDescriptor openImageThumbnail(File file) throws FileNotFoundException {
        return new AssetFileDescriptor(ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY), 0, AssetFileDescriptor.UNKNOWN_LENGTH);
    }

    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static android.net.Uri buildTrashDocumentsUri(java.lang.String p0) { return null; }
    public static android.net.Uri restoreDocumentFromTrash(android.content.ContentResolver p0, android.net.Uri p1, android.net.Uri p2) { return null; }
    public static android.net.Uri trashDocument(android.content.ContentResolver p0, android.net.Uri p1) { return null; }
    // ---- end of generated members

    public static final class Document {
        public static final java.lang.String COLUMN_DISPLAY_NAME = "_display_name";
        public static final java.lang.String COLUMN_DOCUMENT_ID = "document_id";
        public static final java.lang.String COLUMN_FLAGS = "flags";
        public static final java.lang.String COLUMN_ICON = "icon";
        public static final java.lang.String COLUMN_LAST_MODIFIED = "last_modified";
        public static final java.lang.String COLUMN_MIME_TYPE = "mime_type";
        public static final java.lang.String COLUMN_SIZE = "_size";
        public static final java.lang.String COLUMN_SUMMARY = "summary";
        public static final int FLAG_DIR_BLOCKS_OPEN_DOCUMENT_TREE = 32768;
        public static final int FLAG_DIR_PREFERS_GRID = 16;
        public static final int FLAG_DIR_PREFERS_LAST_MODIFIED = 32;
        public static final int FLAG_DIR_SUPPORTS_CREATE = 8;
        public static final int FLAG_PARTIAL = 8192;
        public static final int FLAG_SUPPORTS_COPY = 128;
        public static final int FLAG_SUPPORTS_DELETE = 4;
        public static final int FLAG_SUPPORTS_METADATA = 16384;
        public static final int FLAG_SUPPORTS_MOVE = 256;
        public static final int FLAG_SUPPORTS_REMOVE = 1024;
        public static final int FLAG_SUPPORTS_RENAME = 64;
        public static final int FLAG_SUPPORTS_RESTORE = 131072;
        public static final int FLAG_SUPPORTS_SETTINGS = 2048;
        public static final int FLAG_SUPPORTS_THUMBNAIL = 1;
        public static final int FLAG_SUPPORTS_TRASH = 65536;
        public static final int FLAG_SUPPORTS_WRITE = 2;
        public static final int FLAG_VIRTUAL_DOCUMENT = 512;
        public static final int FLAG_WEB_LINKABLE = 4096;
        public static final java.lang.String MIME_TYPE_DIR = "vnd.android.document/directory";
        protected Document() {}
    }

    /** A document's path from a root (findDocumentPath): the root's id, where the provider knows it, and the documents' ids. */
    public static final class Path implements Parcelable {
        private final String mRootId;
        private final List<String> mPath;

        public Path(String rootId, List<String> path) {
            if (path == null || path.isEmpty()) throw new IllegalArgumentException("path can't be empty");
            for (String id : path) if (id == null || id.isEmpty()) throw new IllegalArgumentException("Empty id in path");
            mRootId = rootId;
            mPath = path;
        }

        public String getRootId() { return mRootId; }
        public List<String> getPath() { return mPath; }

        @Override public boolean equals(Object o) {
            if (this == o) return true;
            if (!(o instanceof Path)) return false;
            Path p = (Path) o;
            return Objects.equals(mRootId, p.mRootId) && Objects.equals(mPath, p.mPath);
        }

        @Override public int hashCode() { return Objects.hash(mRootId, mPath); }

        @Override public String toString() {
            return "DocumentsContract.Path{rootId=" + mRootId + ", path=" + mPath + "}";
        }

        @Override public int describeContents() { return 0; }

        @Override public void writeToParcel(Parcel dest, int flags) {
            dest.writeString(mRootId);
            dest.writeStringList(mPath);
        }

        public static final Creator<Path> CREATOR = new Creator<Path>() {
            @Override public Path createFromParcel(Parcel in) {
                String rootId = in.readString();
                List<String> path = new ArrayList<>();
                in.readStringList(path);
                return new Path(rootId, path);
            }
            @Override public Path[] newArray(int size) { return new Path[size]; }
        };
    }

    public static final class Root {
        public static final java.lang.String COLUMN_AVAILABLE_BYTES = "available_bytes";
        public static final java.lang.String COLUMN_CAPACITY_BYTES = "capacity_bytes";
        public static final java.lang.String COLUMN_DOCUMENT_ID = "document_id";
        public static final java.lang.String COLUMN_FLAGS = "flags";
        public static final java.lang.String COLUMN_ICON = "icon";
        public static final java.lang.String COLUMN_MIME_TYPES = "mime_types";
        public static final java.lang.String COLUMN_QUERY_ARGS = "query_args";
        public static final java.lang.String COLUMN_ROOT_ID = "root_id";
        public static final java.lang.String COLUMN_SUMMARY = "summary";
        public static final java.lang.String COLUMN_TITLE = "title";
        public static final int FLAG_ADVANCED = 65536;
        public static final int FLAG_EMPTY = 64;
        public static final int FLAG_HAS_SETTINGS = 131072;
        public static final int FLAG_LOCAL_ONLY = 2;
        public static final int FLAG_REMOVABLE_SD = 262144;
        public static final int FLAG_REMOVABLE_USB = 524288;
        public static final int FLAG_SUPPORTS_CREATE = 1;
        public static final int FLAG_SUPPORTS_EJECT = 32;
        public static final int FLAG_SUPPORTS_IS_CHILD = 16;
        public static final int FLAG_SUPPORTS_RECENTS = 4;
        public static final int FLAG_SUPPORTS_SEARCH = 8;
        public static final java.lang.String MIME_TYPE_ITEM = "vnd.android.document/root";
        protected Root() {}
    }
}
