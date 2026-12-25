// Megler: Android's download provider (content://downloads/my_downloads, the system's DownloadProvider), into which an app
// enqueues downloads by inserting a row -- what android.app.DownloadManager does, and Play Store's own old downloader, with
// which it updates itself. Each download runs on a thread of its own over HTTP (the row's headers, cookies, user agent and
// referer, redirects followed), into the file the row names (a file: hint) or one of the app's cache; the row's status and
// bytes are what a query gives, a change of them is told to the row's and the provider's URI (ContentResolver.notifyChange:
// a cursor that set its notification URI hears it), and at the end the receiver the row names is told
// android.intent.action.DOWNLOAD_COMPLETE with the download's id. openFile gives the file. A row of a file the app already
// has (DownloadManager.addCompletedDownload's destination) is complete as it is inserted, and a row whose status is made
// pending again after it ended is downloaded again (DownloadManager.restartDownload). A try that fails on the network is
// tried again, up to five times, from the byte it ended at (Range), as Android's DownloadThread does; the bytes go to a file
// beside the row's, renamed to it only when all came (issue #83: a 62 MB APK cut at 9.5 MB was left under its own name).
//
// Why. There was no such provider: an insert gave null, and Play Store's self-update ended at once ("null uri for
// com.android.vending", "Self-update failed because of HTTP error code: 0").
//
// Not here: a download kept across the app's runs (the rows are the app's while it runs), the network types and roaming
// a row allows (any network is taken), pausing by the app, notifications, the public downloads folder's listing.
package megler;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.LinkedHashMap;

public final class Downloads extends ContentProvider {
    public static final Downloads INSTANCE = new Downloads();
    static final Uri CONTENT = Uri.parse("content://downloads/my_downloads");
    /* Downloads.Impl's statuses. */
    static final int PENDING = 190, RUNNING = 192, SUCCESS = 200, CANNOT_RESUME = 489, CANCELED = 490, UNKNOWN_ERROR = 491, FILE_ERROR = 492,
        UNHANDLED_HTTP_CODE = 494, HTTP_DATA_ERROR = 495, TOO_MANY_REDIRECTS = 497, WAITING_TO_RETRY = 194;
    /* The tries of a download (Android's Constants.MAX_RETRIES), the wait before the second (doubled for each after it), and
       the longest wait for a server's answer to a request. */
    static final int ATTEMPTS = 5;
    static final long FIRST_RETRY_MS = 3000, ANSWER_MS = 90000;
    /* Downloads.Impl's destinations: the file the row's hint names, else the app's cache. */
    static final int DESTINATION_FILE_URI = 4;
    /* A file the app has, added as a complete download (DownloadManager.addCompletedDownload): Downloads.Impl's own. */
    static final int DESTINATION_NON_DOWNLOADMANAGER_DOWNLOAD = 6;
    private static final String[] COLUMNS = { "_id", "uri", "status", "current_bytes", "total_bytes", "_data", "hint", "destination", "title",
        "description", "mimetype", "visibility", "notificationpackage", "notificationclass", "allowed_network_types", "lastmod", "deleted",
        "etag", "errorMsg", "control", "otheruid", "is_public_api", "allow_roaming", "allow_metered", "is_visible_in_downloads_ui" };

    private Downloads() {}

    /** A download: what it was given, and how it is going. */
    private static final class Row {
        final long id;
        final ContentValues values;
        volatile int status = PENDING;
        volatile long current, total = -1, lastmod = System.currentTimeMillis();
        volatile String data, mimetype, error, validator;
        volatile boolean canceled, restarting;
        Row(long id, ContentValues values) { this.id = id; this.values = values; mimetype = values.getAsString("mimetype"); }
        Uri uri() { return Uri.withAppendedPath(CONTENT, Long.toString(id)); }
    }

    private final LinkedHashMap<Long, Row> mRows = new LinkedHashMap<>();
    private long mNext = 1;

    @Override public boolean onCreate() { return true; }

    @Override public Uri insert(Uri uri, ContentValues values) {
        if (values == null || values.getAsString("uri") == null) throw new IllegalArgumentException("a download needs a uri");
        Row r;
        synchronized (mRows) { r = new Row(mNext++, new ContentValues(values)); mRows.put(r.id, r); }
        Integer dest = r.values.getAsInteger("destination");
        if (dest != null && dest == DESTINATION_NON_DOWNLOADMANAGER_DOWNLOAD) {
            /* A file the app has, put among its downloads as complete (DownloadManager.addCompletedDownload): nothing to fetch. */
            r.data = r.values.getAsString("_data");
            Long total = r.values.getAsLong("total_bytes");
            r.total = r.current = total != null ? total : r.data != null ? new File(r.data).length() : 0;
            r.status = SUCCESS;
            android.util.Log.i("Megler", "downloads: " + r.id + " added as complete (" + r.data + ")");
            changed(r);
            return r.uri();
        }
        android.util.Log.i("Megler", "downloads: " + r.id + " enqueued (" + Uri.parse(r.values.getAsString("uri")).getHost() + ")");
        start(r);
        changed(r);
        return r.uri();
    }

    private void start(Row r) {
        Thread t = new Thread(() -> run(r), "download-" + r.id);
        t.setDaemon(true);
        t.start();
    }

    /* The rows a URI and a selection name: the URI's one, or those a simple selection of DownloadManager's or Play Store's
       names (by _id, by notificationclass), or all. */
    private ArrayList<Row> rows(Uri uri, String selection, String[] args) {
        ArrayList<Row> l = new ArrayList<>();
        Long only = null;
        if (uri.getPathSegments().size() > 1) try { only = Long.parseLong(uri.getLastPathSegment()); } catch (NumberFormatException e) {}
        String sel = selection == null ? "" : selection.replace(" ", "");
        java.util.HashSet<Long> ids = null;
        String cls = null;
        if (args != null && sel.contains("_id")) {
            ids = new java.util.HashSet<>();
            for (String a : args) try { ids.add(Long.parseLong(a)); } catch (NumberFormatException e) {}
            if (ids.isEmpty()) ids = null;
        }
        if (args != null && args.length > 0 && sel.startsWith("notificationclass=?")) cls = args[0];
        synchronized (mRows) {
            for (Row r : mRows.values()) {
                if (only != null && r.id != only) continue;
                if (ids != null && !ids.contains(r.id)) continue;
                if (cls != null && !cls.equals(r.values.getAsString("notificationclass"))) continue;
                l.add(r);
            }
        }
        return l;
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] args, String order) {
        String[] cols = projection != null ? projection : COLUMNS;
        MatrixCursor c = new MatrixCursor(cols);
        for (Row r : rows(uri, selection, args)) {
            Object[] row = new Object[cols.length];
            for (int i = 0; i < cols.length; i++) row[i] = value(r, cols[i]);
            c.addRow(row);
        }
        c.setNotificationUri(ContextImpl.app().getContentResolver(), uri);
        return c;
    }

    private static Object value(Row r, String col) {
        switch (col) {
        case "_id": return r.id;
        case "status": return r.status;
        case "current_bytes": return r.current;
        case "total_bytes": return r.total;
        case "_data": return r.data;
        case "mimetype": return r.mimetype;
        case "lastmod": return r.lastmod;
        case "deleted": return 0;
        case "errorMsg": return r.error;
        case "local_uri": return r.data != null ? Uri.fromFile(new File(r.data)).toString() : null;
        case "local_filename": return r.data;
        default: return r.values.get(col);
        }
    }

    @Override public int update(Uri uri, ContentValues values, String selection, String[] args) {
        ArrayList<Row> l = rows(uri, selection, args);
        for (Row r : l) {
            Integer deleted = values.getAsInteger("deleted"), status = values.getAsInteger("status");
            if (deleted != null && deleted != 0) remove(r);
            else if (status != null && status == PENDING && r.status >= SUCCESS && !r.restarting) restart(r, values);
            else { r.values.putAll(values); r.lastmod = System.currentTimeMillis(); changed(r); }
        }
        return l.size();
    }

    @Override public int delete(Uri uri, String selection, String[] args) {
        ArrayList<Row> l = rows(uri, selection, args);
        for (Row r : l) remove(r);
        return l.size();
    }

    /* A download that ended, run again from the start (DownloadManager.restartDownload: its status pending once more). */
    private void restart(Row r, ContentValues values) {
        r.restarting = true;
        for (String key : values.keySet())
            if (!key.equals("status") && !key.equals("current_bytes") && !key.equals("total_bytes") && !key.equals("_data")) r.values.put(key, values.getAsString(key));
        r.current = 0;
        r.total = -1;
        r.data = null;
        r.error = null;
        r.status = PENDING;
        r.lastmod = System.currentTimeMillis();
        android.util.Log.i("Megler", "downloads: " + r.id + " restarted");
        changed(r);
        r.restarting = false;
        start(r);
    }

    private void remove(Row r) {
        r.canceled = true;
        synchronized (mRows) { mRows.remove(r.id); }
        Integer dest = r.values.getAsInteger("destination");
        if (r.data != null && (dest == null || dest != DESTINATION_FILE_URI)) new File(r.data).delete();
        changed(r);
    }

    @Override public String getType(Uri uri) {
        for (Row r : rows(uri, null, null)) if (r.mimetype != null) return r.mimetype;
        return "vnd.android.cursor.item/download";
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws java.io.FileNotFoundException {
        for (Row r : rows(uri, null, null))
            if (r.data != null) return ParcelFileDescriptor.open(new File(r.data), ParcelFileDescriptor.parseMode(mode));
        throw new java.io.FileNotFoundException("no downloaded file for " + uri);
    }

    /* The row and the provider's URI told of a change. */
    private static void changed(Row r) {
        android.content.ContentResolver cr = ContextImpl.app().getContentResolver();
        cr.notifyChange(r.uri(), null);
        cr.notifyChange(CONTENT, null);
    }

    private static File target(Row r) {
        Integer dest = r.values.getAsInteger("destination");
        String hint = r.values.getAsString("hint");
        if (dest != null && dest == DESTINATION_FILE_URI && hint != null) {
            Uri h = Uri.parse(hint);
            if (h.getPath() != null) return new File(h.getPath());
        }
        File dir = new File(ContextImpl.app().getCacheDir(), "megler-downloads");
        dir.mkdirs();
        return new File(dir, r.id + ".download");
    }

    /* A failure of the file, not of the network: not tried again (FILE_ERROR). */
    private static final class FileError extends java.io.IOException {
        FileError(java.io.IOException cause) { super(String.valueOf(cause), cause); }
    }

    /* An answer worth another try (a server's 5xx, 408 or 429): the status the row ends with if none is left. */
    private static final class Retry extends java.io.IOException {
        final int status;
        Retry(int status, String why) { super(why); this.status = status; }
    }

    private static final java.util.Timer WATCHDOG = new java.util.Timer("downloads-watchdog", true);

    /* A download, tried up to ATTEMPTS times as Android's DownloadThread tries it, the later tries waiting FIRST_RETRY_MS,
       twice that, and so on (the row WAITING_TO_RETRY meanwhile: DownloadManager's STATUS_PAUSED) and asking only for the
       bytes still missing (Range, with If-Range the first answer's ETag or Last-Modified: a file that changed comes whole).
       The bytes go into a file beside the one the row names, renamed to it only when all came; a download that failed leaves
       neither, and its row no _data, as Android's cleanupDestination does. */
    private void run(Row r) {
        File out = target(r);
        File part = new File(out.getPath() + ".megler-part");
        part.delete();
        r.data = out.getPath();
        r.validator = null;
        int status = HTTP_DATA_ERROR;
        String why = null;
        for (int attempt = 1; ; attempt++) {
            if (r.canceled) { part.delete(); return; }
            try {
                transfer(r, out, part);
                if (r.canceled) part.delete();
                return;
            } catch (FileError e) {
                status = FILE_ERROR;
                why = e.getMessage();
                attempt = ATTEMPTS;
            } catch (Retry e) {
                status = e.status;
                why = e.getMessage();
            } catch (java.io.IOException e) {
                status = HTTP_DATA_ERROR;
                why = String.valueOf(e);
            } catch (Throwable t) {
                status = UNKNOWN_ERROR;
                why = String.valueOf(t);
                attempt = ATTEMPTS;
            }
            if (r.canceled) { part.delete(); return; }
            if (attempt >= ATTEMPTS) {
                part.delete();
                r.data = null;
                finish(r, status, why);
                return;
            }
            long wait = FIRST_RETRY_MS << (attempt - 1);
            android.util.Log.i("Megler", "downloads: " + r.id + "'s try " + attempt + " ended at " + r.current + " bytes (" + why + "), again in "
                               + wait / 1000 + " s");
            r.status = WAITING_TO_RETRY;
            r.lastmod = System.currentTimeMillis();
            changed(r);
            try { Thread.sleep(wait); } catch (InterruptedException e) {}
        }
    }

    /* One try: done when the row ended (finish told) or was canceled; an IOException when another try may do better. */
    private void transfer(Row r, File out, File part) throws java.io.IOException {
        String url = r.values.getAsString("uri");
        int redirects = 0;
        long have = part.length();
        HttpURLConnection c = null;
        try {
            int code;
            for (;;) {
                if (r.canceled) return;
                c = (HttpURLConnection) new URL(url).openConnection();
                c.setInstanceFollowRedirects(false);
                c.setConnectTimeout(30000);
                c.setReadTimeout(60000);
                for (String key : r.values.keySet()) {
                    if (!key.startsWith("http_header_")) continue;
                    String h = r.values.getAsString(key);
                    int colon = h != null ? h.indexOf(':') : -1;
                    if (colon > 0) c.addRequestProperty(h.substring(0, colon).trim(), h.substring(colon + 1).trim());
                }
                if (r.values.getAsString("cookiedata") != null) c.addRequestProperty("Cookie", r.values.getAsString("cookiedata"));
                if (r.values.getAsString("useragent") != null) c.setRequestProperty("User-Agent", r.values.getAsString("useragent"));
                if (r.values.getAsString("referer") != null) c.setRequestProperty("Referer", r.values.getAsString("referer"));
                if (have > 0) {
                    c.setRequestProperty("Range", "bytes=" + have + "-");
                    if (r.validator != null) c.setRequestProperty("If-Range", r.validator);
                }
                r.status = RUNNING;
                changed(r);
                code = answer(r, c, url);
                if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
                    String to = c.getHeaderField("Location");
                    c.disconnect();
                    if (to == null || ++redirects > 7) { finish(r, TOO_MANY_REDIRECTS, "redirected too many times"); return; }
                    url = new URL(new URL(url), to).toString();
                    continue;
                }
                break;
            }
            long from = code == 206 && have > 0 ? rangeStart(c.getHeaderField("Content-Range")) : -1;
            android.util.Log.i("Megler", "downloads: " + r.id + " answered HTTP " + code + " (" + new URL(url).getHost() + ", "
                               + c.getContentLengthLong() + " bytes" + (from >= 0 ? " from " + from : "") + ")");
            if (code == 206 && from == have) {
                long length = c.getContentLengthLong();
                r.total = length >= 0 ? have + length : r.total;
            } else if (code == 200) {
                have = 0;
                r.total = c.getContentLengthLong();
                String etag = c.getHeaderField("ETag"), modified = c.getHeaderField("Last-Modified");
                r.validator = etag != null && !etag.startsWith("W/") ? etag : modified;
            } else if (code == 416 || code == 206) {
                /* The part kept is not what the server has now: the next try starts over. */
                part.delete();
                have = 0;
                throw new Retry(HTTP_DATA_ERROR, "HTTP " + code + " for the bytes from " + r.current);
            } else if (code >= 500 && code < 600 || code == 408 || code == 429) {
                throw new Retry(code, "HTTP " + code);
            } else {
                part.delete();
                r.data = null;
                finish(r, code >= 400 && code < 600 ? code : UNHANDLED_HTTP_CODE, "HTTP " + code);
                return;
            }
            if (r.mimetype == null && c.getContentType() != null) r.mimetype = c.getContentType().split(";")[0].trim();
            if (part.getParentFile() != null) part.getParentFile().mkdirs();
            r.current = have;
            long told = 0, toldAt = 0;
            FileOutputStream o;
            try { o = new FileOutputStream(part, have > 0); } catch (java.io.IOException e) { throw new FileError(e); }
            try (InputStream in = c.getInputStream()) {
                byte[] chunk = new byte[1 << 16];
                for (int n; (n = in.read(chunk)) > 0; ) {
                    if (r.canceled) { o.close(); part.delete(); return; }
                    try { o.write(chunk, 0, n); } catch (java.io.IOException e) { throw new FileError(e); }
                    r.current += n;
                    long now = android.os.SystemClock.uptimeMillis();
                    if (r.current - told >= (1 << 20) || now - toldAt >= 500) { told = r.current; toldAt = now; r.lastmod = System.currentTimeMillis(); changed(r); }
                }
            } finally {
                try { o.close(); } catch (java.io.IOException e) { throw new FileError(e); }
            }
            if (r.total >= 0 && r.current != r.total) throw new java.io.IOException("ended after " + r.current + " of " + r.total + " bytes");
            if (r.total < 0) r.total = r.current;
            if (out.exists() && !out.delete() || !part.renameTo(out)) throw new FileError(new java.io.IOException("could not be renamed to " + out));
            finish(r, SUCCESS, null);
        } finally {
            if (c != null) c.disconnect();
        }
    }

    /* The server's answer (status line and headers): within ANSWER_MS of asking, else the connection is dropped and the try
       ends -- a server or route that accepts and then says nothing (or stalls in its TLS) does not hold the row RUNNING with
       nothing in the log. */
    private static int answer(Row r, HttpURLConnection c, String url) throws java.io.IOException {
        final boolean[] late = { false };
        java.util.TimerTask watch = new java.util.TimerTask() {
            @Override public void run() {
                late[0] = true;
                android.util.Log.i("Megler", "downloads: " + r.id + ": no answer in " + ANSWER_MS / 1000 + " s, the connection dropped");
                try { c.disconnect(); } catch (Throwable t) {}
            }
        };
        WATCHDOG.schedule(watch, ANSWER_MS);
        try {
            return c.getResponseCode();
        } catch (java.io.IOException e) {
            if (late[0]) throw new java.net.SocketTimeoutException("no answer from " + new URL(url).getHost() + " in " + ANSWER_MS / 1000 + " s");
            throw e;
        } finally {
            watch.cancel();
        }
    }

    /* The first byte a Content-Range ("bytes 100-199/200") names, or -1. */
    static long rangeStart(String range) {
        if (range == null) return -1;
        String s = range.trim();
        if (s.startsWith("bytes")) s = s.substring(5).trim();
        int dash = s.indexOf('-');
        try { return dash > 0 ? Long.parseLong(s.substring(0, dash).trim()) : -1; } catch (NumberFormatException e) { return -1; }
    }

    /* The download ended: its status told, and the receiver it names told DOWNLOAD_COMPLETE. */
    private static void finish(Row r, int status, String error) {
        if (r.canceled) return;
        r.status = status;
        r.error = error;
        r.lastmod = System.currentTimeMillis();
        android.util.Log.i("Megler", "downloads: " + r.id + " ended with " + status + ", " + r.current + " bytes" + (error != null ? " (" + error + ")" : ""));
        changed(r);
        String pkg = r.values.getAsString("notificationpackage"), cls = r.values.getAsString("notificationclass");
        Intent done = new Intent("android.intent.action.DOWNLOAD_COMPLETE").putExtra("extra_download_id", r.id);
        if (pkg != null && cls != null) done.setClassName(pkg, cls);
        else done.setPackage(pkg != null ? pkg : Native.packageName());
        try { ContextImpl.app().sendBroadcast(done); } catch (Throwable t) { android.util.Log.w("Megler", "downloads: " + r.id + "'s end could not be told: " + t); }
    }
}
