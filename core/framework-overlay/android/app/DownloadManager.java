package android.app;

import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.List;

/**
 * Megler: Android's DownloadManager, over the system's download provider Megler has (megler.Downloads,
 * content://downloads/my_downloads), as Android's is over its DownloadProvider: enqueue inserts the request's row -- its URI,
 * where the file goes (a file: URI of the request's destination, else the provider's cache), its headers as
 * "http_header_<n>", title, description, MIME type, the app's package for the broadcast -- and gives the row's id; the
 * provider downloads it over the network and broadcasts ACTION_DOWNLOAD_COMPLETE with that id to the app. query gives the
 * rows as DownloadManager's columns (status, reason, local_uri, local_filename, bytes_so_far, total_size...), translated
 * from the provider's as Android's CursorTranslator translates them; remove, restartDownload, openDownloadedFile,
 * getUriForDownloadedFile, getMimeTypeForDownloadedFile and addCompletedDownload act on those rows.
 *
 * Why. The original was the generated signatures alone: enqueue gave 0, query null, and nothing was downloaded or
 * broadcast. DevilutionX downloads its shareware data and its fonts so, and its "download" button did nothing, its game
 * data missing for good (issue #40).
 *
 * The query is made on the provider's rows of the app (all of them: they are the app's own) and filtered and ordered here
 * by the Query's ids, statuses, title and order; the cursor is told of the provider's changes (its notification URI).
 */
public class DownloadManager {
    public static final java.lang.String ACTION_DOWNLOAD_COMPLETE = "android.intent.action.DOWNLOAD_COMPLETE";
    public static final java.lang.String ACTION_DOWNLOAD_COMPLETED = "android.intent.action.DOWNLOAD_COMPLETED";
    public static final java.lang.String ACTION_NOTIFICATION_CLICKED = "android.intent.action.DOWNLOAD_NOTIFICATION_CLICKED";
    public static final java.lang.String ACTION_VIEW_DOWNLOADS = "android.intent.action.VIEW_DOWNLOADS";
    public static final java.lang.String COLUMN_ALLOW_WRITE = "allow_write";
    public static final java.lang.String COLUMN_BYTES_DOWNLOADED_SO_FAR = "bytes_so_far";
    public static final java.lang.String COLUMN_DESCRIPTION = "description";
    public static final java.lang.String COLUMN_DESTINATION = "destination";
    public static final java.lang.String COLUMN_FILE_NAME_HINT = "hint";
    public static final java.lang.String COLUMN_ID = "_id";
    public static final java.lang.String COLUMN_LAST_MODIFIED_TIMESTAMP = "last_modified_timestamp";
    public static final java.lang.String COLUMN_LOCAL_FILENAME = "local_filename";
    public static final java.lang.String COLUMN_LOCAL_URI = "local_uri";
    public static final java.lang.String COLUMN_MEDIAPROVIDER_URI = "mediaprovider_uri";
    public static final java.lang.String COLUMN_MEDIASTORE_URI = "mediastore_uri";
    public static final java.lang.String COLUMN_MEDIA_TYPE = "media_type";
    public static final java.lang.String COLUMN_REASON = "reason";
    public static final java.lang.String COLUMN_STATUS = "status";
    public static final java.lang.String COLUMN_TITLE = "title";
    public static final java.lang.String COLUMN_TOTAL_SIZE_BYTES = "total_size";
    public static final java.lang.String COLUMN_URI = "uri";
    public static final int ERROR_BLOCKED = 1010;
    public static final int ERROR_CANNOT_RESUME = 1008;
    public static final int ERROR_DEVICE_NOT_FOUND = 1007;
    public static final int ERROR_FILE_ALREADY_EXISTS = 1009;
    public static final int ERROR_FILE_ERROR = 1001;
    public static final int ERROR_HTTP_DATA_ERROR = 1004;
    public static final int ERROR_INSUFFICIENT_SPACE = 1006;
    public static final int ERROR_TOO_MANY_REDIRECTS = 1005;
    public static final int ERROR_UNHANDLED_HTTP_CODE = 1002;
    public static final int ERROR_UNKNOWN = 1000;
    public static final java.lang.String EXTRA_DOWNLOAD_ID = "extra_download_id";
    public static final java.lang.String EXTRA_NOTIFICATION_CLICK_DOWNLOAD_IDS = "extra_click_download_ids";
    public static final java.lang.String INTENT_EXTRAS_SORT_BY_SIZE = "android.app.DownloadManager.extra_sortBySize";
    public static final int PAUSED_MANUAL = 5;
    public static final int PAUSED_QUEUED_FOR_WIFI = 3;
    public static final int PAUSED_UNKNOWN = 4;
    public static final int PAUSED_WAITING_FOR_NETWORK = 2;
    public static final int PAUSED_WAITING_TO_RETRY = 1;
    public static final int STATUS_FAILED = 16;
    public static final int STATUS_PAUSED = 4;
    public static final int STATUS_PENDING = 1;
    public static final int STATUS_RUNNING = 2;
    public static final int STATUS_SUCCESSFUL = 8;
    public static java.lang.String[] UNDERLYING_COLUMNS = { COLUMN_ID, COLUMN_LOCAL_FILENAME, COLUMN_MEDIAPROVIDER_URI, COLUMN_DESTINATION, COLUMN_TITLE,
        COLUMN_DESCRIPTION, COLUMN_URI, COLUMN_STATUS, COLUMN_FILE_NAME_HINT, COLUMN_MEDIA_TYPE, COLUMN_TOTAL_SIZE_BYTES, COLUMN_LAST_MODIFIED_TIMESTAMP,
        COLUMN_BYTES_DOWNLOADED_SO_FAR, COLUMN_ALLOW_WRITE, COLUMN_LOCAL_URI, COLUMN_REASON };

    /* The download provider's: its URIs, the statuses of Downloads.Impl, and its destinations. */
    private static final Uri CONTENT_URI = Uri.parse("content://downloads/my_downloads");
    private static final Uri ALL_DOWNLOADS_CONTENT_URI = Uri.parse("content://downloads/all_downloads");
    private static final int IMPL_PENDING = 190, IMPL_RUNNING = 192, IMPL_PAUSED_BY_APP = 193, IMPL_WAITING_TO_RETRY = 194, IMPL_WAITING_FOR_NETWORK = 195,
        IMPL_QUEUED_FOR_WIFI = 196, IMPL_INSUFFICIENT_SPACE = 198, IMPL_DEVICE_NOT_FOUND = 199, IMPL_SUCCESS = 200, IMPL_FILE_ALREADY_EXISTS = 488,
        IMPL_CANNOT_RESUME = 489, IMPL_FILE_ERROR = 492, IMPL_UNHANDLED_REDIRECT = 493, IMPL_UNHANDLED_HTTP_CODE = 494, IMPL_HTTP_DATA_ERROR = 495,
        IMPL_TOO_MANY_REDIRECTS = 497;
    private static final int DESTINATION_EXTERNAL = 0, DESTINATION_CACHE_PARTITION_PURGEABLE = 2, DESTINATION_FILE_URI = 4,
        DESTINATION_NON_DOWNLOADMANAGER_DOWNLOAD = 6;
    private static final String NON_DOWNLOADMANAGER_DOWNLOAD = "non-dwnldmngr-download-dont-retry2download";
    /* The provider's columns a query reads. */
    private static final String[] PROVIDER_COLUMNS = { "_id", "status", "current_bytes", "total_bytes", "_data", "hint", "destination", "title",
        "description", "uri", "mimetype", "lastmod", "allow_write", "is_visible_in_downloads_ui" };

    private final ContentResolver mResolver;
    private final String mPackageName;

    public DownloadManager(Context context) {
        mResolver = context.getContentResolver();
        mPackageName = context.getPackageName();
    }

    public long enqueue(Request request) {
        Uri row = mResolver.insert(CONTENT_URI, request.toContentValues(mPackageName));
        return row != null ? Long.parseLong(row.getLastPathSegment()) : -1;
    }

    public int markRowDeleted(long... ids) {
        if (ids == null || ids.length == 0) throw new IllegalArgumentException("input param 'ids' can't be null");
        ContentValues values = new ContentValues();
        values.put("deleted", 1);
        return mResolver.update(CONTENT_URI, values, whereForIds(ids), argsForIds(ids));
    }

    public int remove(long... ids) {
        return markRowDeleted(ids);
    }

    public Cursor query(Query query) {
        return query(query, UNDERLYING_COLUMNS);
    }

    public Cursor query(Query query, String[] projection) {
        Cursor rows = mResolver.query(CONTENT_URI, PROVIDER_COLUMNS, null, null, null);
        if (rows == null) return null;
        ArrayList<Object[]> kept = new ArrayList<>();
        String[] cols = projection != null ? projection : UNDERLYING_COLUMNS;
        try {
            while (rows.moveToNext()) {
                if (!query.matches(rows)) continue;
                Object[] row = new Object[cols.length + 2];
                for (int i = 0; i < cols.length; i++) row[i] = translated(rows, cols[i]);
                row[cols.length] = longOf(rows, "lastmod");
                row[cols.length + 1] = longOf(rows, "total_bytes");
                kept.add(row);
            }
        } finally {
            rows.close();
        }
        query.order(kept, cols.length);
        MatrixCursor c = new MatrixCursor(cols, kept.size());
        for (Object[] row : kept) c.addRow(java.util.Arrays.copyOf(row, cols.length));
        c.setNotificationUri(mResolver, CONTENT_URI);
        return c;
    }

    /* A column of DownloadManager's from the provider's row, as CursorTranslator gives it. */
    private static Object translated(Cursor rows, String column) {
        int status = (int) longOf(rows, "status");
        switch (column) {
        case COLUMN_ID: return longOf(rows, "_id");
        case COLUMN_STATUS: return translateStatus(status);
        case COLUMN_REASON: return reason(status);
        case COLUMN_LOCAL_URI: return localUri(rows);
        case COLUMN_LOCAL_FILENAME: return stringOf(rows, "_data");
        case COLUMN_MEDIA_TYPE: return stringOf(rows, "mimetype");
        case COLUMN_TOTAL_SIZE_BYTES: return longOf(rows, "total_bytes");
        case COLUMN_BYTES_DOWNLOADED_SO_FAR: return longOf(rows, "current_bytes");
        case COLUMN_LAST_MODIFIED_TIMESTAMP: return longOf(rows, "lastmod");
        case COLUMN_DESTINATION: return longOf(rows, "destination");
        case COLUMN_ALLOW_WRITE: return longOf(rows, "allow_write");
        case COLUMN_MEDIAPROVIDER_URI: case COLUMN_MEDIASTORE_URI: return null;
        default: {
            int i = rows.getColumnIndex(column);
            return i < 0 || rows.isNull(i) ? null : rows.getString(i);
        }
        }
    }

    private static long longOf(Cursor c, String column) {
        int i = c.getColumnIndex(column);
        if (i < 0 || c.isNull(i)) return column.equals("total_bytes") ? -1 : 0;
        try {
            return c.getLong(i);
        } catch (RuntimeException e) {
            // (a value the app gave as a boolean or a string)
            String s = c.getString(i);
            return "true".equalsIgnoreCase(s) ? 1 : 0;
        }
    }

    private static String stringOf(Cursor c, String column) {
        int i = c.getColumnIndex(column);
        return i < 0 || c.isNull(i) ? null : c.getString(i);
    }

    private static String localUri(Cursor rows) {
        long destination = longOf(rows, "destination");
        if (destination == DESTINATION_FILE_URI || destination == DESTINATION_EXTERNAL || destination == DESTINATION_NON_DOWNLOADMANAGER_DOWNLOAD) {
            String path = stringOf(rows, "_data");
            return path == null ? null : Uri.fromFile(new File(path)).toString();
        }
        return ContentUris.withAppendedId(ALL_DOWNLOADS_CONTENT_URI, longOf(rows, "_id")).toString();
    }

    private static int translateStatus(int status) {
        switch (status) {
        case IMPL_PENDING: return STATUS_PENDING;
        case IMPL_RUNNING: return STATUS_RUNNING;
        case IMPL_PAUSED_BY_APP: case IMPL_WAITING_TO_RETRY: case IMPL_WAITING_FOR_NETWORK: case IMPL_QUEUED_FOR_WIFI: return STATUS_PAUSED;
        case IMPL_SUCCESS: return STATUS_SUCCESSFUL;
        default: return STATUS_FAILED;
        }
    }

    private static long reason(int status) {
        switch (translateStatus(status)) {
        case STATUS_FAILED: return errorCode(status);
        case STATUS_PAUSED:
            switch (status) {
            case IMPL_WAITING_TO_RETRY: return PAUSED_WAITING_TO_RETRY;
            case IMPL_WAITING_FOR_NETWORK: return PAUSED_WAITING_FOR_NETWORK;
            case IMPL_QUEUED_FOR_WIFI: return PAUSED_QUEUED_FOR_WIFI;
            case IMPL_PAUSED_BY_APP: return PAUSED_MANUAL;
            default: return PAUSED_UNKNOWN;
            }
        default: return 0;
        }
    }

    private static long errorCode(int status) {
        // An HTTP status is the reason itself.
        if ((400 <= status && status < IMPL_FILE_ALREADY_EXISTS) || (500 <= status && status < 600)) return status;
        switch (status) {
        case IMPL_FILE_ERROR: return ERROR_FILE_ERROR;
        case IMPL_UNHANDLED_HTTP_CODE: case IMPL_UNHANDLED_REDIRECT: return ERROR_UNHANDLED_HTTP_CODE;
        case IMPL_HTTP_DATA_ERROR: return ERROR_HTTP_DATA_ERROR;
        case IMPL_TOO_MANY_REDIRECTS: return ERROR_TOO_MANY_REDIRECTS;
        case IMPL_INSUFFICIENT_SPACE: return ERROR_INSUFFICIENT_SPACE;
        case IMPL_DEVICE_NOT_FOUND: return ERROR_DEVICE_NOT_FOUND;
        case IMPL_CANNOT_RESUME: return ERROR_CANNOT_RESUME;
        case IMPL_FILE_ALREADY_EXISTS: return ERROR_FILE_ALREADY_EXISTS;
        default: return ERROR_UNKNOWN;
        }
    }

    public ParcelFileDescriptor openDownloadedFile(long id) throws FileNotFoundException {
        return mResolver.openFileDescriptor(getDownloadUri(id), "r");
    }

    public Uri getUriForDownloadedFile(long id) {
        try (Cursor c = query(new Query().setFilterById(id))) {
            if (c != null && c.moveToFirst() && c.getInt(c.getColumnIndexOrThrow(COLUMN_STATUS)) == STATUS_SUCCESSFUL)
                return ContentUris.withAppendedId(ALL_DOWNLOADS_CONTENT_URI, id);
        }
        return null;
    }

    public String getMimeTypeForDownloadedFile(long id) {
        try (Cursor c = query(new Query().setFilterById(id))) {
            if (c != null && c.moveToFirst()) return c.getString(c.getColumnIndexOrThrow(COLUMN_MEDIA_TYPE));
        }
        return null;
    }

    /* Each download again from the start, once it has ended (successfully or not), as Android's: the provider runs it again
       when its status is pending once more (megler.Downloads.update). */
    public void restartDownload(long... ids) {
        try (Cursor c = query(new Query().setFilterById(ids))) {
            for (c.moveToFirst(); !c.isAfterLast(); c.moveToNext()) {
                int status = c.getInt(c.getColumnIndex(COLUMN_STATUS));
                if (status != STATUS_SUCCESSFUL && status != STATUS_FAILED)
                    throw new IllegalArgumentException("Cannot restart incomplete download: " + c.getLong(c.getColumnIndex(COLUMN_ID)));
            }
        }
        ContentValues values = new ContentValues();
        values.put("current_bytes", 0);
        values.put("total_bytes", -1);
        values.putNull("_data");
        values.put("status", IMPL_PENDING);
        mResolver.update(CONTENT_URI, values, whereForIds(ids), argsForIds(ids));
    }

    public Uri getDownloadUri(long id) {
        return ContentUris.withAppendedId(CONTENT_URI, id);
    }

    public long addCompletedDownload(String title, String description, boolean isMediaScannerScannable, String mimeType, String path, long length,
                                     boolean showNotification) {
        return addCompletedDownload(title, description, isMediaScannerScannable, mimeType, path, length, showNotification, false, null, null);
    }

    public long addCompletedDownload(String title, String description, boolean isMediaScannerScannable, String mimeType, String path, long length,
                                     boolean showNotification, Uri uri, Uri referer) {
        return addCompletedDownload(title, description, isMediaScannerScannable, mimeType, path, length, showNotification, false, uri, referer);
    }

    public long addCompletedDownload(String title, String description, boolean isMediaScannerScannable, String mimeType, String path, long length,
                                     boolean showNotification, boolean allowWrite) {
        return addCompletedDownload(title, description, isMediaScannerScannable, mimeType, path, length, showNotification, allowWrite, null, null);
    }

    /* A file the app has itself, put among its downloads as one that is complete, as Android's does it (validated the same way). */
    public long addCompletedDownload(String title, String description, boolean isMediaScannerScannable, String mimeType, String path, long length,
                                     boolean showNotification, boolean allowWrite, Uri uri, Uri referer) {
        if (title == null || title.isEmpty()) throw new IllegalArgumentException("title can't be null");
        if (description == null || description.isEmpty()) throw new IllegalArgumentException("description can't be null");
        if (path == null || path.isEmpty()) throw new IllegalArgumentException("path can't be null");
        if (mimeType == null || mimeType.isEmpty()) throw new IllegalArgumentException("mimeType can't be null");
        if (length < 0) throw new IllegalArgumentException(" invalid value for param: totalBytes");
        ContentValues values = new ContentValues();
        values.put("uri", uri != null ? uri.toString() : NON_DOWNLOADMANAGER_DOWNLOAD);
        if (referer != null) values.put("referer", referer.toString());
        values.put("title", title);
        values.put("description", description);
        values.put("mimetype", mimeType);
        values.put("notificationpackage", mPackageName);
        values.put("destination", DESTINATION_NON_DOWNLOADMANAGER_DOWNLOAD);
        values.put("_data", path);
        values.put("status", IMPL_SUCCESS);
        values.put("total_bytes", length);
        values.put("visibility", showNotification ? Request.VISIBILITY_VISIBLE_NOTIFY_ONLY_COMPLETION : Request.VISIBILITY_HIDDEN);
        values.put("allow_write", allowWrite ? 1 : 0);
        Uri row = mResolver.insert(CONTENT_URI, values);
        return row != null ? Long.parseLong(row.getLastPathSegment()) : -1;
    }

    /* No limit of the mobile network's is set, as on a phone whose settings have none. */
    public static Long getMaxBytesOverMobile(Context context) { return null; }
    public static Long getRecommendedMaxBytesOverMobile(Context context) { return null; }
    public static boolean isActiveNetworkExpensive(Context context) { return false; }
    public static long getActiveNetworkWarningBytes(Context context) { return -1; }

    private static String whereForIds(long[] ids) {
        StringBuilder where = new StringBuilder("(");
        for (int i = 0; i < ids.length; i++) where.append(i > 0 ? "OR " : "").append("_id = ? ");
        return where.append(")").toString();
    }

    private static String[] argsForIds(long[] ids) {
        String[] args = new String[ids.length];
        for (int i = 0; i < ids.length; i++) args[i] = Long.toString(ids[i]);
        return args;
    }

    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public void forceDownload(long[] p0) {}
    public void onMediaStoreDownloadsDeleted(android.util.LongSparseArray p0) {}
    public int pauseDownload(long p0) { return 0; }
    public boolean rename(android.content.Context p0, long p1, java.lang.String p2) { return false; }
    public int resumeDownload(long p0) { return 0; }
    public void setAccessAllDownloads(boolean p0) {}
    public void setAccessFilename(boolean p0) {}
    // ---- end of generated members

    /** Which downloads a query gives, and in what order: Android's. */
    public static class Query {
        public static final int ORDER_ASCENDING = 1;
        public static final int ORDER_DESCENDING = 2;
        private long[] mIds;
        private Integer mStatusFlags;
        private String mFilterString;
        private String mOrderByColumn = COLUMN_LAST_MODIFIED_TIMESTAMP;
        private int mOrderDirection = ORDER_DESCENDING;
        private boolean mOnlyIncludeVisibleInDownloadsUi;

        public Query() {}

        public Query setFilterById(long... ids) {
            mIds = ids;
            return this;
        }

        public Query setFilterByString(String filter) {
            mFilterString = filter;
            return this;
        }

        public Query setFilterByStatus(int flags) {
            mStatusFlags = flags;
            return this;
        }

        public Query setOnlyIncludeVisibleInDownloadsUi(boolean value) {
            mOnlyIncludeVisibleInDownloadsUi = value;
            return this;
        }

        public Query orderBy(String column, int direction) {
            if (direction != ORDER_ASCENDING && direction != ORDER_DESCENDING) throw new IllegalArgumentException("Invalid direction: " + direction);
            if (!COLUMN_LAST_MODIFIED_TIMESTAMP.equals(column) && !COLUMN_TOTAL_SIZE_BYTES.equals(column))
                throw new IllegalArgumentException("Cannot order by " + column);
            mOrderByColumn = column;
            mOrderDirection = direction;
            return this;
        }

        /* Whether the provider's row is one this query gives. */
        boolean matches(Cursor row) {
            long id = longOf(row, "_id");
            if (mIds != null) {
                boolean in = false;
                for (long i : mIds) in |= i == id;
                if (!in) return false;
            }
            if (mStatusFlags != null && (translateStatus((int) longOf(row, "status")) & mStatusFlags) == 0) return false;
            if (mFilterString != null) {
                String title = stringOf(row, "title");
                if (title == null || !title.toLowerCase(java.util.Locale.ROOT).contains(mFilterString.toLowerCase(java.util.Locale.ROOT))) return false;
            }
            if (mOnlyIncludeVisibleInDownloadsUi) {
                int i = row.getColumnIndex("is_visible_in_downloads_ui");
                if (i >= 0 && !row.isNull(i) && "0".equals(row.getString(i))) return false;
            }
            return true;
        }

        /* The rows in the query's order: by their time of last change or their size (kept after the columns, at `extra`). */
        void order(List<Object[]> rows, int extra) {
            final int at = COLUMN_TOTAL_SIZE_BYTES.equals(mOrderByColumn) ? extra + 1 : extra;
            final int sign = mOrderDirection == ORDER_ASCENDING ? 1 : -1;
            java.util.Collections.sort(rows, (a, b) -> sign * Long.compare((Long) a[at], (Long) b[at]));
        }
    }

    /** What to download, and how: Android's, made into the download provider's row (toContentValues). */
    public static class Request {
        public static final int NETWORK_BLUETOOTH = 4;
        public static final int NETWORK_MOBILE = 1;
        public static final int NETWORK_WIFI = 2;
        public static final int VISIBILITY_HIDDEN = 2;
        public static final int VISIBILITY_VISIBLE = 0;
        public static final int VISIBILITY_VISIBLE_NOTIFY_COMPLETED = 1;
        public static final int VISIBILITY_VISIBLE_NOTIFY_ONLY_COMPLETION = 3;
        private final Uri mUri;
        private Uri mDestinationUri;
        private final List<String[]> mRequestHeaders = new ArrayList<>();
        private CharSequence mTitle, mDescription;
        private String mMimeType;
        private int mAllowedNetworkTypes = ~0;
        private boolean mRoamingAllowed = true, mMeteredAllowed = true, mIsVisibleInDownloadsUi = true, mScannable;
        private int mNotificationVisibility = VISIBILITY_VISIBLE;
        private int mFlags;

        public Request(Uri uri) {
            if (uri == null) throw new NullPointerException();
            String scheme = uri.getScheme();
            if (scheme == null || (!scheme.equals("http") && !scheme.equals("https")))
                throw new IllegalArgumentException("Can only download HTTP/HTTPS URIs: " + uri);
            mUri = uri;
        }

        Request(String uriString) {
            mUri = Uri.parse(uriString);
        }

        public Request setDestinationUri(Uri uri) {
            mDestinationUri = uri;
            return this;
        }

        public Request setDestinationInExternalFilesDir(Context context, String dirType, String subPath) {
            File file = context.getExternalFilesDir(dirType);
            if (file == null) throw new IllegalStateException("Failed to get external storage files directory");
            directory(file);
            setDestinationFromBase(file, subPath);
            return this;
        }

        public Request setDestinationInExternalPublicDir(String dirType, String subPath) {
            File file = Environment.getExternalStoragePublicDirectory(dirType);
            if (file == null) throw new IllegalStateException("Failed to get external storage public directory");
            directory(file);
            setDestinationFromBase(file, subPath);
            return this;
        }

        private static void directory(File file) {
            if (file.exists()) {
                if (!file.isDirectory()) throw new IllegalStateException(file.getAbsolutePath() + " already exists and is not a directory");
            } else if (!file.mkdirs()) {
                throw new IllegalStateException("Unable to create directory: " + file.getAbsolutePath());
            }
        }

        private void setDestinationFromBase(File base, String subPath) {
            if (subPath == null) throw new NullPointerException("subPath cannot be null");
            mDestinationUri = Uri.withAppendedPath(Uri.fromFile(base), subPath);
        }

        public void allowScanningByMediaScanner() {
            mScannable = true;
        }

        public Request addRequestHeader(String header, String value) {
            if (header == null) throw new NullPointerException("header cannot be null");
            if (header.contains(":")) throw new IllegalArgumentException("header may not contain ':'");
            mRequestHeaders.add(new String[] { header, value == null ? "" : value });
            return this;
        }

        public Request setTitle(CharSequence title) {
            mTitle = title;
            return this;
        }

        public Request setDescription(CharSequence description) {
            mDescription = description;
            return this;
        }

        public Request setMimeType(String mimeType) {
            mMimeType = mimeType;
            return this;
        }

        @Deprecated
        public Request setShowRunningNotification(boolean show) {
            return show ? setNotificationVisibility(VISIBILITY_VISIBLE) : setNotificationVisibility(VISIBILITY_HIDDEN);
        }

        public Request setNotificationVisibility(int visibility) {
            mNotificationVisibility = visibility;
            return this;
        }

        public Request setAllowedNetworkTypes(int flags) {
            mAllowedNetworkTypes = flags;
            return this;
        }

        public Request setAllowedOverRoaming(boolean allowed) {
            mRoamingAllowed = allowed;
            return this;
        }

        public Request setAllowedOverMetered(boolean allow) {
            mMeteredAllowed = allow;
            return this;
        }

        /* Android's flags of the job that runs it (Downloads.Impl.FLAG_REQUIRES_CHARGING, FLAG_REQUIRES_DEVICE_IDLE): kept in the
           row; the provider here runs a download at once. */
        public Request setRequiresCharging(boolean requiresCharging) {
            mFlags = requiresCharging ? mFlags | 1 : mFlags & ~1;
            return this;
        }

        public Request setRequiresDeviceIdle(boolean requiresDeviceIdle) {
            mFlags = requiresDeviceIdle ? mFlags | 2 : mFlags & ~2;
            return this;
        }

        @Deprecated
        public Request setVisibleInDownloadsUi(boolean isVisible) {
            mIsVisibleInDownloadsUi = isVisible;
            return this;
        }

        ContentValues toContentValues(String packageName) {
            ContentValues values = new ContentValues();
            values.put("uri", mUri.toString());
            values.put("is_public_api", true);
            values.put("notificationpackage", packageName);
            if (mDestinationUri != null) {
                values.put("destination", DESTINATION_FILE_URI);
                values.put("hint", mDestinationUri.toString());
            } else {
                values.put("destination", DESTINATION_CACHE_PARTITION_PURGEABLE);
            }
            values.put("scanned", mScannable ? 0 : 2);
            for (int i = 0; i < mRequestHeaders.size(); i++) values.put("http_header_" + i, mRequestHeaders.get(i)[0] + ": " + mRequestHeaders.get(i)[1]);
            if (mTitle != null) values.put("title", mTitle.toString());
            if (mDescription != null) values.put("description", mDescription.toString());
            if (mMimeType != null) values.put("mimetype", mMimeType);
            values.put("visibility", mNotificationVisibility);
            values.put("allowed_network_types", mAllowedNetworkTypes);
            values.put("allow_roaming", mRoamingAllowed);
            values.put("allow_metered", mMeteredAllowed);
            values.put("flags", mFlags);
            values.put("is_visible_in_downloads_ui", mIsVisibleInDownloadsUi);
            return values;
        }
    }
}
