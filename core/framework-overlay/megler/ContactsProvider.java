// Megler: the phone's contacts, content://com.android.contacts, as Android's ContactsProvider2 answers an app on a phone
// with no account of its own: empty at first, and real -- what an app or its sync adapter writes is kept, aggregated and
// read back with Android's columns.
//
// Why. There was no provider of the authority: queries were answered with no rows, inserts with null, and
// acquireContentProviderClient("com.android.contacts") with null, so that every sync adapter of contacts ended at once
// with a database error (Viber's AccountContactbookService, WhatsApp's ContactsSyncAdapterService: "synced
// com.android.contacts ... with errors: SyncResult: databaseError: true", reports #37 #39), and whatever an app put in its
// raw contacts was gone.
//
// What it is. One SQLite database of the app's own (<data dir>/.megler_contacts.db): on a phone the contacts are the
// phone's, here each app has its own phone. The tables are Android's (raw_contacts, contacts, data, groups, settings,
// _sync_state, deleted_contacts, agg_exceptions) with their columns, and views of them as Android's ContactsDatabaseHelper
// makes them (view_contacts, view_raw_contacts, view_data, view_entities, view_contact_entities, view_groups), so an
// app's projections, selections and sort orders find what they name. A column of Android's that is not kept here is
// answered as null rather than refused.
//
// What it does as Android's does: a raw contact inserted gets a contact (one contact for each raw contact: no
// aggregation of two raw contacts into one, which agg_exceptions are kept for but do not do), whose display name, its
// source, sort keys, phonebook label, has_phone_number and photo_id follow the raw contact's data (a structured name, a
// nickname, an organization, a phone, an e-mail, in that order); a change that is not the sync adapter's
// (caller_is_syncadapter) marks the raw contact dirty and raises its version, and a delete that is not the sync adapter's
// marks it deleted for the adapter to see; a batch is one transaction; READ_CONTACTS and WRITE_CONTACTS are asked for, a
// SecurityException without them. Phone lookups compare the last seven digits, as Android's loose comparison does.
// Not done: the profile (empty), directories other than the two local ones, stream items, writing a display photo.
package megler;

import android.content.ContentProvider;
import android.content.ContentProviderOperation;
import android.content.ContentProviderResult;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.OperationApplicationException;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteException;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.util.Log;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;

public final class ContactsProvider extends ContentProvider {
    public static final String AUTHORITY = "com.android.contacts";
    public static final ContactsProvider INSTANCE = new ContactsProvider();
    private static final String TAG = "MeglerContacts";
    private static final Uri AUTHORITY_URI = Uri.parse("content://" + AUTHORITY);
    private static final int SCHEMA = 1;
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_WRITE = new java.util.concurrent.atomic.AtomicBoolean();

    static final String READ = "android.permission.READ_CONTACTS", WRITE = "android.permission.WRITE_CONTACTS";
    static final String NAME = "vnd.android.cursor.item/name", NICKNAME = "vnd.android.cursor.item/nickname",
        ORGANIZATION = "vnd.android.cursor.item/organization", PHONE = "vnd.android.cursor.item/phone_v2",
        EMAIL = "vnd.android.cursor.item/email_v2", PHOTO = "vnd.android.cursor.item/photo",
        POSTAL = "vnd.android.cursor.item/postal-address_v2", MEMBERSHIP = "vnd.android.cursor.item/group_membership",
        SIP = "vnd.android.cursor.item/sip_address";

    private ContactsProvider() {}
    @Override public boolean onCreate() { return true; }

    // ----------------------------------------------------------------------------------------------------- the database

    private SQLiteDatabase mDb;
    private final HashMap<String, HashSet<String>> mColumns = new HashMap<>();
    private static final class BatchChanges {
        boolean changed;
        boolean bySync = true;
    }
    private final ThreadLocal<BatchChanges> mBatch = new ThreadLocal<>();

    private synchronized SQLiteDatabase db() {
        if (mDb != null) return mDb;
        File f = new File(Native.dataDir(), ".megler_contacts.db");
        SQLiteDatabase d = SQLiteDatabase.openOrCreateDatabase(f.getPath(), null,
                ignored -> Log.e(TAG, "Contacts database is corrupt; existing files were preserved"));
        try {
            ensureSchema(d);
            for (String v : new String[] { "raw_contacts", "view_contacts", "view_raw_contacts", "view_data", "view_entities", "view_contact_entities",
                                           "groups", "view_groups", "view_phone_lookup", "settings", "_sync_state", "deleted_contacts", "agg_exceptions" }) {
                HashSet<String> cols = new HashSet<>();
                try (Cursor c = d.rawQuery("PRAGMA table_info(" + v + ")", null)) {
                    while (c.moveToNext()) cols.add(c.getString(1));
                }
                if (cols.isEmpty()) throw new SQLiteException("Missing contacts schema object: " + v);
                mColumns.put(v, cols);
            }
            mDb = d;
            return mDb;
        } finally {
            if (mDb == null) d.close();
        }
    }

    private static final String SYNC = "sync1 TEXT, sync2 TEXT, sync3 TEXT, sync4 TEXT";
    private static String dataColumns(String prefix) {
        StringBuilder b = new StringBuilder();
        for (int i = 1; i <= 15; i++) b.append(", ").append(prefix).append("data").append(i).append(" AS data").append(i);
        for (int i = 1; i <= 4; i++) b.append(", ").append(prefix).append("data_sync").append(i).append(" AS data_sync").append(i);
        return b.toString();
    }

    private static void ensureSchema(SQLiteDatabase d) {
        d.beginTransaction();
        try {
            int version = d.getVersion();
            if (version == SCHEMA) {
                d.setTransactionSuccessful();
                return;
            }
            if (version != 0) throw new SQLiteException("Unsupported contacts schema version: " + version);
            try (Cursor c = d.rawQuery("SELECT name FROM sqlite_master LIMIT 1", null)) {
                if (c.moveToFirst()) throw new SQLiteException("Refusing to overwrite an unversioned contacts database");
            }
            d.execSQL("CREATE TABLE raw_contacts (_id INTEGER PRIMARY KEY AUTOINCREMENT, contact_id INTEGER, account_name TEXT, account_type TEXT,"
                + " data_set TEXT, sourceid TEXT, backup_id TEXT, version INTEGER NOT NULL DEFAULT 1, dirty INTEGER NOT NULL DEFAULT 0,"
                + " deleted INTEGER NOT NULL DEFAULT 0, metadata_dirty INTEGER NOT NULL DEFAULT 0, aggregation_mode INTEGER NOT NULL DEFAULT 0,"
                + " custom_ringtone TEXT, send_to_voicemail INTEGER NOT NULL DEFAULT 0, times_contacted INTEGER NOT NULL DEFAULT 0,"
                + " last_time_contacted INTEGER, starred INTEGER NOT NULL DEFAULT 0, pinned INTEGER NOT NULL DEFAULT 0, display_name TEXT,"
                + " display_name_alt TEXT, display_name_source INTEGER NOT NULL DEFAULT 0, phonetic_name TEXT, phonetic_name_style TEXT,"
                + " sort_key TEXT, phonebook_label TEXT, phonebook_bucket INTEGER, sort_key_alt TEXT, phonebook_label_alt TEXT,"
                + " phonebook_bucket_alt INTEGER, name_verified INTEGER NOT NULL DEFAULT 0, " + SYNC + ")");
            d.execSQL("CREATE INDEX raw_contacts_contact ON raw_contacts (contact_id)");
            d.execSQL("CREATE TABLE contacts (_id INTEGER PRIMARY KEY AUTOINCREMENT, name_raw_contact_id INTEGER, photo_id INTEGER,"
                + " photo_file_id INTEGER, custom_ringtone TEXT, send_to_voicemail INTEGER NOT NULL DEFAULT 0, times_contacted INTEGER NOT NULL DEFAULT 0,"
                + " last_time_contacted INTEGER, starred INTEGER NOT NULL DEFAULT 0, pinned INTEGER NOT NULL DEFAULT 0,"
                + " has_phone_number INTEGER NOT NULL DEFAULT 0, lookup TEXT, status_update_id INTEGER, contact_last_updated_timestamp INTEGER)");
            StringBuilder data = new StringBuilder("CREATE TABLE data (_id INTEGER PRIMARY KEY AUTOINCREMENT, package_id INTEGER, mimetype TEXT NOT NULL,"
                + " raw_contact_id INTEGER NOT NULL, hash_id TEXT, is_read_only INTEGER NOT NULL DEFAULT 0, is_primary INTEGER NOT NULL DEFAULT 0,"
                + " is_super_primary INTEGER NOT NULL DEFAULT 0, data_version INTEGER NOT NULL DEFAULT 0");
            for (int i = 1; i <= 15; i++) data.append(", data").append(i).append(" TEXT");
            for (int i = 1; i <= 4; i++) data.append(", data_sync").append(i).append(" TEXT");
            data.append(", carrier_presence INTEGER NOT NULL DEFAULT 0, preferred_phone_account_component_name TEXT, preferred_phone_account_id TEXT,"
                + " megler_digits TEXT)");
            d.execSQL(data.toString());
            d.execSQL("CREATE INDEX data_raw_contact ON data (raw_contact_id)");
            d.execSQL("CREATE INDEX data_mimetype ON data (mimetype, data1)");
            d.execSQL("CREATE TABLE groups (_id INTEGER PRIMARY KEY AUTOINCREMENT, package_id INTEGER, account_name TEXT, account_type TEXT,"
                + " data_set TEXT, sourceid TEXT, version INTEGER NOT NULL DEFAULT 1, dirty INTEGER NOT NULL DEFAULT 0, title TEXT, title_res INTEGER,"
                + " notes TEXT, system_id TEXT, deleted INTEGER NOT NULL DEFAULT 0, group_visible INTEGER NOT NULL DEFAULT 0,"
                + " should_sync INTEGER NOT NULL DEFAULT 1, auto_add INTEGER NOT NULL DEFAULT 0, favorites INTEGER NOT NULL DEFAULT 0,"
                + " group_is_read_only INTEGER NOT NULL DEFAULT 0, res_package TEXT, " + SYNC + ")");
            d.execSQL("CREATE TABLE settings (account_name TEXT, account_type TEXT, data_set TEXT, ungrouped_visible INTEGER NOT NULL DEFAULT 0,"
                + " should_sync INTEGER NOT NULL DEFAULT 1)");
            d.execSQL("CREATE TABLE _sync_state (_id INTEGER PRIMARY KEY AUTOINCREMENT, account_name TEXT NOT NULL, account_type TEXT NOT NULL,"
                + " data BLOB, UNIQUE (account_name, account_type))");
            d.execSQL("CREATE TABLE deleted_contacts (contact_id INTEGER PRIMARY KEY, contact_deleted_timestamp INTEGER NOT NULL DEFAULT 0)");
            d.execSQL("CREATE TABLE agg_exceptions (_id INTEGER PRIMARY KEY AUTOINCREMENT, type INTEGER NOT NULL, raw_contact_id1 INTEGER,"
                + " raw_contact_id2 INTEGER)");

            String accountTypeAndDataSet = "CASE WHEN r.data_set IS NULL THEN r.account_type ELSE r.account_type || '/' || r.data_set END";
            String photoUri = "CASE WHEN c.photo_id IS NULL THEN NULL ELSE 'content://com.android.contacts/contacts/' || c._id || '/photo' END";
            // The contact's own columns, as view_contacts and the views with joins name them.
            String contact = "c.name_raw_contact_id AS name_raw_contact_id, c.photo_id AS photo_id, c.photo_file_id AS photo_file_id,"
                + " c.custom_ringtone AS custom_ringtone, c.send_to_voicemail AS send_to_voicemail, c.times_contacted AS times_contacted,"
                + " c.last_time_contacted AS last_time_contacted, c.starred AS starred, c.pinned AS pinned, c.has_phone_number AS has_phone_number,"
                + " c.lookup AS lookup, c.status_update_id AS status_update_id, c.contact_last_updated_timestamp AS contact_last_updated_timestamp,"
                + " n.display_name AS display_name, n.display_name_alt AS display_name_alt, n.display_name_source AS display_name_source,"
                + " n.phonetic_name AS phonetic_name, n.phonetic_name_style AS phonetic_name_style, n.sort_key AS sort_key, n.sort_key_alt AS sort_key_alt,"
                + " n.phonebook_label AS phonebook_label, n.phonebook_bucket AS phonebook_bucket, n.phonebook_label_alt AS phonebook_label_alt,"
                + " n.phonebook_bucket_alt AS phonebook_bucket_alt, 1 AS in_visible_group, 1 AS in_default_directory, 0 AS is_user_profile,"
                + " " + photoUri + " AS photo_uri, " + photoUri + " AS photo_thumb_uri, NULL AS contact_presence, NULL AS contact_chat_capability,"
                + " NULL AS contact_status, NULL AS contact_status_ts, NULL AS contact_status_res_package, NULL AS contact_status_label,"
                + " NULL AS contact_status_icon";
            d.execSQL("CREATE VIEW view_contacts AS SELECT c._id AS _id, " + contact
                + " FROM contacts c LEFT JOIN raw_contacts n ON n._id = c.name_raw_contact_id");
            d.execSQL("CREATE VIEW view_raw_contacts AS SELECT r.*, " + accountTypeAndDataSet + " AS account_type_and_data_set,"
                + " 0 AS raw_contact_is_read_only, 0 AS raw_contact_is_user_profile FROM raw_contacts r");
            String rawJoin = "r.contact_id AS contact_id, r.account_name AS account_name, r.account_type AS account_type, r.data_set AS data_set,"
                + " " + accountTypeAndDataSet + " AS account_type_and_data_set, r.sourceid AS sourceid, r.version AS version, r.dirty AS dirty,"
                + " r.sync1 AS sync1, r.sync2 AS sync2, r.sync3 AS sync3, r.sync4 AS sync4, r.aggregation_mode AS aggregation_mode,"
                + " r.deleted AS deleted, r.backup_id AS backup_id, r.metadata_dirty AS metadata_dirty, 0 AS raw_contact_is_read_only,"
                + " 0 AS raw_contact_is_user_profile";
            String dataOwn = "d.package_id AS package_id, NULL AS res_package, d.mimetype AS mimetype, d.raw_contact_id AS raw_contact_id,"
                + " d.hash_id AS hash_id, d.is_read_only AS is_read_only, d.is_primary AS is_primary, d.is_super_primary AS is_super_primary,"
                + " d.data_version AS data_version" + dataColumns("d.") + ", d.carrier_presence AS carrier_presence,"
                + " d.preferred_phone_account_component_name AS preferred_phone_account_component_name,"
                + " d.preferred_phone_account_id AS preferred_phone_account_id, 0 AS times_used, 0 AS last_time_used,"
                + " (SELECT g.sourceid FROM groups g WHERE d.mimetype = '" + MEMBERSHIP + "' AND g._id = d.data1) AS group_sourceid";
            d.execSQL("CREATE VIEW view_data AS SELECT d._id AS _id, " + dataOwn + ", " + rawJoin + ", " + contact
                + " FROM data d JOIN raw_contacts r ON r._id = d.raw_contact_id LEFT JOIN contacts c ON c._id = r.contact_id"
                + " LEFT JOIN raw_contacts n ON n._id = c.name_raw_contact_id");
            d.execSQL("CREATE VIEW view_entities AS SELECT r._id AS _id, " + rawJoin + ", r.starred AS starred, r.custom_ringtone AS custom_ringtone,"
                + " r.send_to_voicemail AS send_to_voicemail, r.display_name AS display_name, d._id AS data_id, " + dataOwn
                .replace("d.raw_contact_id AS raw_contact_id,", "")
                + " FROM raw_contacts r LEFT JOIN data d ON d.raw_contact_id = r._id");
            d.execSQL("CREATE VIEW view_contact_entities AS SELECT c._id AS _id, r._id AS raw_contact_id, " + rawJoin.replace("r.contact_id AS contact_id,", "")
                + ", " + contact + ", d._id AS data_id, " + dataOwn.replace("d.raw_contact_id AS raw_contact_id,", "")
                + " FROM contacts c JOIN raw_contacts r ON r.contact_id = c._id LEFT JOIN raw_contacts n ON n._id = c.name_raw_contact_id"
                + " LEFT JOIN data d ON d.raw_contact_id = r._id");
            d.execSQL("CREATE VIEW view_groups AS SELECT g.*, CASE WHEN g.data_set IS NULL THEN g.account_type ELSE g.account_type || '/' || g.data_set END"
                + " AS account_type_and_data_set,"
                + " (SELECT COUNT(DISTINCT r.contact_id) FROM data m JOIN raw_contacts r ON r._id = m.raw_contact_id"
                + " WHERE m.mimetype = '" + MEMBERSHIP + "' AND m.data1 = g._id AND r.deleted = 0) AS summ_count,"
                + " (SELECT COUNT(DISTINCT r.contact_id) FROM data m JOIN raw_contacts r ON r._id = m.raw_contact_id JOIN contacts c ON c._id = r.contact_id"
                + " WHERE m.mimetype = '" + MEMBERSHIP + "' AND m.data1 = g._id AND r.deleted = 0 AND c.has_phone_number = 1) AS summ_phones,"
                + " 0 AS group_count_per_account FROM groups g");
            d.execSQL("CREATE VIEW view_phone_lookup AS SELECT c._id AS _id, c._id AS contact_id, " + contact
                + ", d.data1 AS number, d.data2 AS type, d.data3 AS label, d.data4 AS normalized_number, d._id AS data_id, d.megler_digits AS megler_digits"
                + " FROM data d JOIN raw_contacts r ON r._id = d.raw_contact_id JOIN contacts c ON c._id = r.contact_id"
                + " LEFT JOIN raw_contacts n ON n._id = c.name_raw_contact_id WHERE d.mimetype = '" + PHONE + "' AND r.deleted = 0");
            d.setVersion(SCHEMA);
            d.setTransactionSuccessful();
        } finally {
            d.endTransaction();
        }
    }

    // ------------------------------------------------------------------------------------------------------ permissions

    private static boolean holds(String permission) {
        return !SharedMicrogIdentity.isWorker() && Permissions.check(permission) == Permissions.GRANTED;
    }

    private static void need(String permission) {
        if (!holds(permission)) throw new SecurityException("Guest contacts require " + permission);
    }

    private static List<String> checkedPath(Uri u) {
        if (u == null || !ContentResolver.SCHEME_CONTENT.equals(u.getScheme()) || !AUTHORITY.equals(u.getAuthority()))
            throw new IllegalArgumentException("Expected a contacts provider URI");
        return u.getPathSegments();
    }

    private static List<String> mutationPath(Uri u) {
        List<String> path = checkedPath(u);
        int size = path.size();
        if (size == 1) return path;
        if (size >= 3 && size <= 4 && "contacts".equals(path.get(0)) && "lookup".equals(path.get(1)) &&
                (size == 3 || isNumber(path.get(3)))) return path;
        if (size == 2 && isNumber(path.get(1))) {
            switch (path.get(0)) {
            case "contacts": case "raw_contacts": case "data": case "groups": case "syncstate":
                return path;
            default:
                break;
            }
        }
        throw new IllegalArgumentException("Invalid contacts mutation path");
    }

    private String contactTarget(List<String> path, String id) {
        if (path.size() == 1) return null;
        if (id != null) return "_id = " + id;
        long resolved = lookup(path, 2);
        return resolved >= 0 ? "_id = " + resolved : "0";
    }

    // ---------------------------------------------------------------------------------------------------------- queries

    private static boolean syncAdapter(Uri u) {
        String s = u.getQueryParameter("caller_is_syncadapter");
        return s != null && !"false".equals(s) && !"0".equals(s);
    }
    private static boolean isNumber(String s) { return s != null && s.matches("[0-9]+"); }
    private static String quote(String s) { return android.database.DatabaseUtils.sqlEscapeString(s); }
    private static String and(String a, String b) {
        if (a == null || a.trim().isEmpty()) return b;
        if (b == null || b.trim().isEmpty()) return a;
        return "(" + a + ") AND (" + b + ")";
    }
    /* The account a URI's parameters name (RawContacts.ACCOUNT_NAME, ACCOUNT_TYPE, DATA_SET), as a condition on `prefix`'s columns. */
    private static String accountOf(Uri u, String prefix) {
        String name = u.getQueryParameter("account_name"), type = u.getQueryParameter("account_type"), set = u.getQueryParameter("data_set");
        if (name == null && type == null) return null;
        String w = prefix + "account_name" + (name == null ? " IS NULL" : " = " + quote(name)) + " AND " + prefix + "account_type"
            + (type == null ? " IS NULL" : " = " + quote(type));
        if (set != null) w += " AND " + prefix + "data_set = " + quote(set);
        return w;
    }

    /* A query of a view: the app's projection with the columns not kept here as nulls, its selection after ours. */
    private Cursor select(String view, String[] proj, String where, String sel, String[] args, String order, String limit) {
        HashSet<String> have = mColumns.get(view);
        StringBuilder b = new StringBuilder("SELECT ");
        if (proj == null || proj.length == 0) {
            b.append("*");
        } else {
            for (int i = 0; i < proj.length; i++) {
                String c = proj[i];
                if (i > 0) b.append(", ");
                if (c == null) b.append("NULL");
                else if (have != null && !have.contains(c) && c.matches("[A-Za-z_][A-Za-z0-9_]*")) b.append("NULL AS ").append(c);
                else b.append(c);
            }
        }
        b.append(" FROM ").append(view);
        String w = and(where, sel);
        if (w != null && !w.trim().isEmpty()) b.append(" WHERE ").append(w);
        if (order != null && !order.trim().isEmpty()) b.append(" ORDER BY ").append(order);
        if (limit != null && isNumber(limit)) b.append(" LIMIT ").append(limit);
        return db().rawQuery(b.toString(), args);
    }

    /* The contact a lookup URI's segments after "lookup" name: the key, and the id when it is the key's. */
    private long lookup(List<String> seg, int at) {
        String key = seg.size() > at ? seg.get(at) : null;
        long id = seg.size() > at + 1 && isNumber(seg.get(at + 1)) ? Long.parseLong(seg.get(at + 1)) : -1;
        if (key == null) return -1;
        SQLiteDatabase d = db();
        if (id >= 0 && key.equals(stringFor(d, "SELECT lookup FROM contacts WHERE _id = " + id))) return id;
        String found = stringFor(d, "SELECT _id FROM contacts WHERE lookup = " + quote(key));
        if (found != null) return Long.parseLong(found);
        // A key of a raw contact that has moved to another contact since ("0r<raw id>"): that raw contact's contact.
        if (key.startsWith("0r") && isNumber(key.substring(2))) {
            found = stringFor(d, "SELECT contact_id FROM raw_contacts WHERE _id = " + key.substring(2));
            if (found != null) return Long.parseLong(found);
        }
        return -1;
    }
    private static String stringFor(SQLiteDatabase d, String sql) {
        Cursor c = d.rawQuery(sql, null);
        try { return c.moveToFirst() ? c.getString(0) : null; } finally { c.close(); }
    }
    private static long longFor(SQLiteDatabase d, String sql) {
        String s = stringFor(d, sql);
        return s == null ? -1 : Long.parseLong(s);
    }

    private static String digits(String s) {
        if (s == null) return null;
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); i++) { char c = s.charAt(i); if (c >= '0' && c <= '9') b.append(c); }
        return b.toString();
    }
    /* A phone's number as compared: its last seven digits, all of a shorter one (PhoneNumberUtils' loose comparison). */
    private static String phoneMatch(String number) {
        String d = digits(number);
        if (d == null || d.isEmpty()) return "0";
        return d.length() < 7 ? "megler_digits = " + quote(d) : "substr(megler_digits, -7) = " + quote(d.substring(d.length() - 7));
    }
    private static String nameMatch(String q, String column) {
        String like = quote(q.replace("%", "").replace("_", "") + "%"), word = quote("% " + q.replace("%", "").replace("_", "") + "%");
        return column + " LIKE " + like + " OR " + column + " LIKE " + word;
    }
    /* The contacts a filter's text finds, Contacts.CONTENT_FILTER_URI's: by name, nickname, e-mail, or the digits of a phone. */
    private static String contactFilter(String q) {
        if (q == null || q.trim().isEmpty()) return null;
        q = q.trim();
        String digits = digits(q);
        StringBuilder w = new StringBuilder("_id IN (SELECT r.contact_id FROM raw_contacts r WHERE r.deleted = 0 AND (" + nameMatch(q, "r.display_name") + "))"
            + " OR _id IN (SELECT r.contact_id FROM data d JOIN raw_contacts r ON r._id = d.raw_contact_id WHERE r.deleted = 0 AND"
            + " ((d.mimetype IN ('" + EMAIL + "', '" + NICKNAME + "') AND (" + nameMatch(q, "d.data1") + "))");
        if (!digits.isEmpty() && digits.length() * 2 >= q.replaceAll("[^0-9A-Za-z]", "").length())
            w.append(" OR (d.mimetype = '").append(PHONE).append("' AND d.megler_digits LIKE ").append(quote("%" + digits + "%")).append(")");
        return w.append("))").toString();
    }

    @Override public Cursor query(Uri u, String[] proj, String sel, String[] args, String sort) {
        need(READ);
        List<String> seg = checkedPath(u);
        String first = seg.isEmpty() ? "" : seg.get(0), limit = u.getQueryParameter("limit");
        int n = seg.size();
        db();
        switch (first) {
        case "contacts": {
            String order = sort != null ? sort : null;
            if (n == 1) return select("view_contacts", proj, "1", sel, args, order, limit);
            if (isNumber(seg.get(1))) {
                long id = Long.parseLong(seg.get(1));
                return contactPart(id, n > 2 ? seg.get(2) : null, proj, sel, args, sort, limit);
            }
            if ("lookup".equals(seg.get(1))) {
                long id = lookup(seg, 2);
                int part = isNumber(n > 3 ? seg.get(3) : null) ? 4 : 3;
                return contactPart(id, n > part ? seg.get(part) : null, proj, sel, args, sort, limit);
            }
            if ("filter".equals(seg.get(1)) || "filter_enterprise".equals(seg.get(1)))
                return select("view_contacts", proj, n > 2 ? contactFilter(seg.get(2)) : "1", sel, args, order, limit);
            if ("strequent".equals(seg.get(1)))
                return select("view_contacts", proj, "starred = 1 OR times_contacted > 0", sel, args, sort != null ? sort : "starred DESC, times_contacted DESC", limit);
            if ("group".equals(seg.get(1)) && n > 2)
                return select("view_contacts", proj, "_id IN (SELECT r.contact_id FROM data d JOIN raw_contacts r ON r._id = d.raw_contact_id JOIN groups g"
                    + " ON g._id = d.data1 WHERE d.mimetype = '" + MEMBERSHIP + "' AND g.title = " + quote(seg.get(2)) + ")", sel, args, order, limit);
            return select("view_contacts", proj, "0", sel, args, order, limit);
        }
        case "raw_contacts": {
            String w = and("1", accountOf(u, ""));
            if (n == 1) return select("view_raw_contacts", proj, w, sel, args, sort, limit);
            if (!isNumber(seg.get(1))) return select("view_raw_contacts", proj, "0", sel, args, sort, limit);
            String id = seg.get(1);
            if (n == 2) return select("view_raw_contacts", proj, "_id = " + id, sel, args, sort, limit);
            if ("data".equals(seg.get(2))) return select("view_data", proj, "raw_contact_id = " + id, sel, args, sort, limit);
            if ("entity".equals(seg.get(2))) return select("view_entities", proj, "_id = " + id, sel, args, sort, limit);
            return select("view_raw_contacts", proj, "0", sel, args, sort, limit);
        }
        case "raw_contact_entities":
            return select("view_entities", proj, and("1", accountOf(u, "")), sel, args, sort, limit);
        case "data":
            return data(u, seg, proj, sel, args, sort, limit);
        case "phone_lookup":
        case "phone_lookup_enterprise": {
            String number = n > 1 ? seg.get(1) : null;
            if ("true".equals(u.getQueryParameter("sip")) || number == null)
                return select("view_phone_lookup", proj, "0", sel, args, sort, limit);
            return select("view_phone_lookup", proj, phoneMatch(number), sel, args, sort, limit);
        }
        case "groups":
            if (n > 1 && isNumber(seg.get(1))) return select("view_groups", proj, "_id = " + seg.get(1), sel, args, sort, limit);
            return select("view_groups", proj, and("1", accountOf(u, "")), sel, args, sort, limit);
        case "groups_summary":
            return select("view_groups", proj, and("1", accountOf(u, "")), sel, args, sort, limit);
        case "settings":
            return select("settings", proj, and("1", accountOf(u, "")), sel, args, sort, limit);
        case "syncstate":
            return select("_sync_state", proj, n > 1 && isNumber(seg.get(1)) ? "_id = " + seg.get(1) : "1", sel, args, sort, limit);
        case "deleted_contacts":
            return select("deleted_contacts", proj, n > 1 && isNumber(seg.get(1)) ? "contact_id = " + seg.get(1) : "1", sel, args, sort, limit);
        case "aggregation_exceptions":
            return select("agg_exceptions", proj, "1", sel, args, sort, limit);
        case "directories":
        case "directories_enterprise":
            return directories(proj, n > 1 && isNumber(seg.get(1)) ? Long.parseLong(seg.get(1)) : -1);
        case "provider_status": {
            MatrixCursor c = new MatrixCursor(proj != null ? proj : new String[] { "status", "database_creation_timestamp" });
            int status = longFor(db(), "SELECT COUNT(*) FROM raw_contacts WHERE deleted = 0") > 0 ? 0 : 2;   /* STATUS_NORMAL, STATUS_EMPTY */
            Object[] row = new Object[c.getColumnCount()];
            for (int i = 0; i < row.length; i++) row[i] = "status".equals(c.getColumnName(i)) ? (Object) status : "database_creation_timestamp".equals(c.getColumnName(i)) ? (Object) 0L : null;
            c.addRow(row);
            return c;
        }
        case "photo_dimensions": {
            MatrixCursor c = new MatrixCursor(proj != null ? proj : new String[] { "display_max_dim", "thumbnail_max_dim" });
            Object[] row = new Object[c.getColumnCount()];
            for (int i = 0; i < row.length; i++) row[i] = "display_max_dim".equals(c.getColumnName(i)) ? (Object) 720 : "thumbnail_max_dim".equals(c.getColumnName(i)) ? (Object) 96 : null;
            c.addRow(row);
            return c;
        }
        default:
            // The profile, stream items, status updates, search suggestions: none here.
            return new MatrixCursor(proj != null && proj.length > 0 ? proj : new String[] { "_id" });
        }
    }

    private Cursor contactPart(long id, String part, String[] proj, String sel, String[] args, String sort, String limit) {
        if (part == null) return select("view_contacts", proj, "_id = " + id, sel, args, sort, limit);
        switch (part) {
        case "data": return select("view_data", proj, "contact_id = " + id + " AND deleted = 0", sel, args, sort, limit);
        case "entities": return select("view_contact_entities", proj, "_id = " + id, sel, args, sort, limit);
        case "photo": case "display_photo":
            return select("view_data", proj, "_id = (SELECT photo_id FROM contacts WHERE _id = " + id + ")", sel, args, sort, limit);
        default: return select("view_contacts", proj, "0", sel, args, sort, limit);
        }
    }

    private Cursor data(Uri u, List<String> seg, String[] proj, String sel, String[] args, String sort, String limit) {
        int n = seg.size();
        String w = and("deleted = 0", accountOf(u, ""));
        if (n == 1) return select("view_data", proj, accountOf(u, "") == null ? "1" : accountOf(u, ""), sel, args, sort, limit);
        String kind = seg.get(1);
        if (isNumber(kind)) return select("view_data", proj, "_id = " + kind, sel, args, sort, limit);
        String mime;
        switch (kind) {
        case "phones": mime = "mimetype = '" + PHONE + "'"; break;
        case "emails": mime = "mimetype = '" + EMAIL + "'"; break;
        case "postals": mime = "mimetype = '" + POSTAL + "'"; break;
        case "callables": mime = "mimetype IN ('" + PHONE + "', '" + SIP + "')"; break;
        case "contactables": mime = "mimetype IN ('" + PHONE + "', '" + EMAIL + "')"; break;
        default: return select("view_data", proj, "0", sel, args, sort, limit);
        }
        w = and(w, mime);
        if (n == 2) return select("view_data", proj, w, sel, args, sort, limit);
        String how = seg.get(2), q = n > 3 ? seg.get(3) : null;
        if (isNumber(how)) return select("view_data", proj, and(mime, "_id = " + how), sel, args, sort, limit);
        if ("lookup".equals(how) && "emails".equals(kind))
            return select("view_data", proj, q == null ? "0" : and(w, "data1 = " + quote(q) + " COLLATE NOCASE"), sel, args, sort, limit);
        if ("filter".equals(how) || "filter_enterprise".equals(how)) {
            if (q == null || q.trim().isEmpty()) return select("view_data", proj, "0", sel, args, sort, limit);
            String f = "contact_id IN (SELECT r.contact_id FROM raw_contacts r WHERE r.deleted = 0 AND (" + nameMatch(q.trim(), "r.display_name") + "))";
            String dg = digits(q);
            if (!"emails".equals(kind) && !dg.isEmpty()) f += " OR _id IN (SELECT _id FROM data WHERE megler_digits LIKE " + quote("%" + dg + "%") + ")";
            if (!"phones".equals(kind) && !"callables".equals(kind)) f += " OR data1 LIKE " + quote(q.trim() + "%");
            return select("view_data", proj, and(w, f), sel, args, sort, limit);
        }
        return select("view_data", proj, "0", sel, args, sort, limit);
    }

    private Cursor directories(String[] proj, long only) {
        String[] cols = proj != null ? proj : new String[] { "_id", "packageName", "typeResourceId", "displayName", "authority", "accountType",
                                                              "accountName", "exportSupport", "shortcutSupport", "photoSupport" };
        MatrixCursor c = new MatrixCursor(cols);
        for (long id = 0; id <= 1; id++) {
            if (only >= 0 && only != id) continue;
            Object[] row = new Object[cols.length];
            for (int i = 0; i < cols.length; i++) {
                switch (cols[i]) {
                case "_id": row[i] = id; break;
                case "packageName": row[i] = "com.android.providers.contacts"; break;
                case "typeResourceId": row[i] = 0; break;
                case "authority": row[i] = AUTHORITY; break;
                case "exportSupport": row[i] = 0; break;           /* EXPORT_SUPPORT_NONE */
                case "shortcutSupport": row[i] = 2; break;         /* SHORTCUT_SUPPORT_FULL */
                case "photoSupport": row[i] = 3; break;            /* PHOTO_SUPPORT_FULL */
                default: row[i] = null;
                }
            }
            c.addRow(row);
        }
        return c;
    }

    // ---------------------------------------------------------------------------------------------------------- changes

    /* The values a table keeps, of those given. */
    private ContentValues kept(String table, ContentValues v, String... not) {
        HashSet<String> have = mColumns.get(table);
        ContentValues out = new ContentValues();
        if (v == null) return out;
        HashSet<String> skip = new HashSet<>();
        for (String s : not) skip.add(s);
        for (String k : v.keySet()) {
            if (skip.contains(k) || k.equals("_id") || have != null && !have.contains(k)) continue;
            putValue(out, k, v.get(k));
        }
        return out;
    }
    private static void putValue(ContentValues out, String k, Object o) {
        if (o == null) out.putNull(k);
        else if (o instanceof byte[]) out.put(k, (byte[]) o);
        else if (o instanceof Long) out.put(k, (Long) o);
        else if (o instanceof Integer) out.put(k, (Integer) o);
        else if (o instanceof Boolean) out.put(k, ((Boolean) o) ? 1 : 0);
        else if (o instanceof Double) out.put(k, (Double) o);
        else if (o instanceof Float) out.put(k, (Float) o);
        else if (o instanceof Short) out.put(k, (Short) o);
        else if (o instanceof Byte) out.put(k, (Byte) o);
        else out.put(k, o.toString());
    }

    private void changed(Uri u) {
        boolean bySync = syncAdapter(u);
        BatchChanges batch = mBatch.get();
        if (batch != null) {
            batch.changed = true;
            batch.bySync &= bySync;
            return;
        }
        notifyCommittedChange(bySync);
    }

    private static void notifyCommittedChange(boolean bySync) {
        if (REPORTED_WRITE.compareAndSet(false, true))
            Log.i(TAG, "ACL contacts: committed a change in the private guest store");
        ContentResolver.self().notifyChange(AUTHORITY_URI, null, !bySync);
    }

    @Override public Uri insert(Uri u, ContentValues values) {
        need(WRITE);
        List<String> seg = checkedPath(u);
        String first = seg.isEmpty() ? "" : seg.get(0);
        if (seg.size() != 1 && !(seg.size() == 3 && first.equals("raw_contacts") &&
                isNumber(seg.get(1)) && "data".equals(seg.get(2))))
            throw new IllegalArgumentException("Invalid contacts insert path");
        boolean sync = syncAdapter(u);
        SQLiteDatabase d = db();
        Uri out = null;
        synchronized (this) {
            d.beginTransaction();
            try {
                switch (first) {
                case "raw_contacts":
                    if (seg.size() == 3 && isNumber(seg.get(1)) && "data".equals(seg.get(2))) {
                        long id = insertData(Long.parseLong(seg.get(1)), values, sync);
                        out = ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/data"), id);
                    } else if (seg.size() == 1) {
                        long id = insertRaw(u, values, sync);
                        out = ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/raw_contacts"), id);
                    }
                    break;
                case "data": {
                    Long raw = values == null ? null : values.getAsLong("raw_contact_id");
                    if (raw == null) throw new IllegalArgumentException("raw_contact_id is required");
                    long id = insertData(raw, values, sync);
                    out = ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/data"), id);
                    break;
                }
                case "groups": {
                    ContentValues v = kept("groups", values);
                    account(u, v);
                    if (!sync) v.put("dirty", 1);
                    v.put("version", 1);
                    long id = d.insertOrThrow("groups", null, v);
                    out = ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/groups"), id);
                    break;
                }
                case "settings": {
                    ContentValues v = kept("settings", values);
                    account(u, v);
                    String w = "account_name IS ? AND account_type IS ? AND data_set IS ?";
                    String[] a = { v.getAsString("account_name"), v.getAsString("account_type"), v.getAsString("data_set") };
                    if (d.update("settings", v, w, a) == 0) d.insertOrThrow("settings", null, v);
                    out = Uri.parse("content://com.android.contacts/settings");
                    break;
                }
                case "syncstate": {
                    ContentValues v = kept("_sync_state", values);
                    long id = d.replaceOrThrow("_sync_state", null, v);
                    out = ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/syncstate"), id);
                    break;
                }
                default:
                    throw new IllegalArgumentException("Unsupported contacts insertion");
                }
                d.setTransactionSuccessful();
            } finally {
                d.endTransaction();
            }
        }
        if (out != null) changed(u);
        return out;
    }

    private static void account(Uri u, ContentValues v) {
        for (String k : new String[] { "account_name", "account_type", "data_set" }) {
            String p = u.getQueryParameter(k);
            if (p != null && !v.containsKey(k)) v.put(k, p);
        }
    }

    private long insertRaw(Uri u, ContentValues values, boolean sync) {
        SQLiteDatabase d = db();
        ContentValues v = kept("raw_contacts", values, "contact_id", "display_name", "display_name_alt", "display_name_source", "sort_key",
                               "sort_key_alt", "phonebook_label", "phonebook_bucket", "phonebook_label_alt", "phonebook_bucket_alt");
        account(u, v);
        v.put("version", 1);
        if (!sync) v.put("dirty", 1);
        long raw = d.insertOrThrow("raw_contacts", null, v);
        ContentValues c = new ContentValues();
        c.put("name_raw_contact_id", raw);
        c.put("lookup", "0r" + raw);
        c.put("starred", v.containsKey("starred") ? v.getAsInteger("starred") : Integer.valueOf(0));
        c.put("pinned", v.containsKey("pinned") ? v.getAsInteger("pinned") : Integer.valueOf(0));
        if (v.containsKey("custom_ringtone")) c.put("custom_ringtone", v.getAsString("custom_ringtone"));
        if (v.containsKey("send_to_voicemail")) c.put("send_to_voicemail", v.getAsInteger("send_to_voicemail"));
        c.put("contact_last_updated_timestamp", System.currentTimeMillis());
        long contact = d.insertOrThrow("contacts", null, c);
        d.execSQL("UPDATE raw_contacts SET contact_id = " + contact + " WHERE _id = " + raw);
        return raw;
    }

    private long insertData(long raw, ContentValues values, boolean sync) {
        SQLiteDatabase d = db();
        if (values == null || values.getAsString("mimetype") == null) throw new IllegalArgumentException("mimetype is required");
        if (longFor(d, "SELECT COUNT(*) FROM raw_contacts WHERE deleted = 0 AND _id = " + raw) <= 0)
            throw new IllegalArgumentException("Data requires an existing raw contact");
        String mime = values.getAsString("mimetype");
        ContentValues v = dataValues(values, mime, raw);
        v.put("raw_contact_id", raw);
        long id = d.insertOrThrow("data", null, v);
        superPrimary(raw, id, mime, v);
        touch(raw, sync);
        return id;
    }

    /* The values of a data row, of those given: the data's own columns, the group a membership names by its source id, the
       digits of a phone (and its normalized number when it is international), a structured name's parts and whole. */
    private ContentValues dataValues(ContentValues values, String mime, long raw) {
        HashSet<String> own = new HashSet<>();
        for (String c : new String[] { "mimetype", "is_read_only", "is_primary", "is_super_primary", "data_version", "carrier_presence",
                                       "preferred_phone_account_component_name", "preferred_phone_account_id", "hash_id" }) own.add(c);
        for (int i = 1; i <= 15; i++) own.add("data" + i);
        for (int i = 1; i <= 4; i++) own.add("data_sync" + i);
        ContentValues v = new ContentValues();
        for (String k : values.keySet()) if (own.contains(k)) putValue(v, k, values.get(k));
        if (mime == null) return v;
        if (MEMBERSHIP.equals(mime) && values.getAsString("group_sourceid") != null && raw >= 0) {
            long g = longFor(db(), "SELECT g._id FROM groups g, raw_contacts r WHERE r._id = " + raw + " AND g.sourceid = "
                + quote(values.getAsString("group_sourceid")) + " AND g.account_name IS r.account_name AND g.account_type IS r.account_type");
            if (g >= 0) v.put("data1", g);
        }
        if (PHONE.equals(mime) && v.containsKey("data1")) {
            String number = v.getAsString("data1");
            v.put("megler_digits", digits(number));
            if (!v.containsKey("data4") && number != null && number.trim().startsWith("+")) v.put("data4", "+" + digits(number));
        }
        if (NAME.equals(mime)) {
            String whole = v.getAsString("data1");
            boolean parts = false;
            for (String k : new String[] { "data2", "data3", "data4", "data5", "data6" }) if (v.getAsString(k) != null && !v.getAsString(k).isEmpty()) parts = true;
            if ((whole == null || whole.isEmpty()) && parts) {
                StringBuilder b = new StringBuilder();
                for (String k : new String[] { "data4", "data2", "data5", "data3", "data6" }) {   /* prefix, given, middle, family, suffix */
                    String p = v.getAsString(k);
                    if (p != null && !p.isEmpty()) b.append(b.length() == 0 ? "" : " ").append(p);
                }
                v.put("data1", b.toString());
            } else if (whole != null && !whole.isEmpty() && !parts) {
                String[] w = whole.trim().split("\\s+");
                if (w.length == 1) v.put("data2", w[0]);
                else {
                    v.put("data2", whole.trim().substring(0, whole.trim().lastIndexOf(' ')).trim());
                    v.put("data3", w[w.length - 1]);
                }
            }
        }
        return v;
    }

    /* A row made the super primary of its kind is the primary of its raw contact, and the only super primary of its contact. */
    private void superPrimary(long raw, long id, String mime, ContentValues v) {
        Integer sp = v.getAsInteger("is_super_primary"), p = v.getAsInteger("is_primary");
        SQLiteDatabase d = db();
        if (sp != null && sp != 0) {
            d.execSQL("UPDATE data SET is_super_primary = 0 WHERE _id != " + id + " AND mimetype = " + quote(mime)
                + " AND raw_contact_id IN (SELECT _id FROM raw_contacts WHERE contact_id = (SELECT contact_id FROM raw_contacts WHERE _id = " + raw + "))");
            d.execSQL("UPDATE data SET is_primary = 1 WHERE _id = " + id);
            p = 1;
        }
        if (p != null && p != 0)
            d.execSQL("UPDATE data SET is_primary = 0 WHERE _id != " + id + " AND mimetype = " + quote(mime) + " AND raw_contact_id = " + raw);
    }

    /* A raw contact whose data changed: dirty and of a new version unless its sync adapter changed it, its names and its
       contact's computed columns made again. */
    private void touch(long raw, boolean sync) {
        SQLiteDatabase d = db();
        if (!sync) d.execSQL("UPDATE raw_contacts SET dirty = 1, version = version + 1 WHERE _id = " + raw);
        else d.execSQL("UPDATE raw_contacts SET version = version + 1 WHERE _id = " + raw);
        names(raw);
        long contact = longFor(d, "SELECT contact_id FROM raw_contacts WHERE _id = " + raw);
        if (contact >= 0) contact(contact);
    }

    private void names(long raw) {
        SQLiteDatabase d = db();
        String name = null, alt = null;
        int source = 0;
        Cursor c = d.rawQuery("SELECT mimetype, data1, data2, data3, data4, data5, data6 FROM data WHERE raw_contact_id = " + raw
            + " AND mimetype IN ('" + NAME + "', '" + NICKNAME + "', '" + ORGANIZATION + "', '" + PHONE + "', '" + EMAIL + "')"
            + " ORDER BY is_super_primary DESC, is_primary DESC, _id", null);
        try {
            while (c.moveToNext()) {
                String mime = c.getString(0);
                int s = NAME.equals(mime) ? 40 : NICKNAME.equals(mime) ? 35 : ORGANIZATION.equals(mime) ? 30 : PHONE.equals(mime) ? 20 : 10;
                String n = c.getString(1);
                if (ORGANIZATION.equals(mime) && (n == null || n.isEmpty())) n = c.getString(4);   /* the company, else the title */
                if (n == null || n.trim().isEmpty() || s <= source) continue;
                source = s;
                name = n.trim();
                alt = name;
                if (s == 40) {
                    String given = c.getString(2), family = c.getString(3);
                    if (given != null && !given.isEmpty() && family != null && !family.isEmpty()) alt = family + ", " + given;
                }
            }
        } finally {
            c.close();
        }
        ContentValues v = new ContentValues();
        v.put("display_name", name);
        v.put("display_name_alt", alt);
        v.put("display_name_source", source);
        v.put("sort_key", name);
        v.put("sort_key_alt", alt);
        v.put("phonebook_label", label(name));
        v.put("phonebook_bucket", bucket(name));
        v.put("phonebook_label_alt", label(alt));
        v.put("phonebook_bucket_alt", bucket(alt));
        d.update("raw_contacts", v, "_id = " + raw, null);
    }
    /* The phonebook's index letter of a name: its first letter, capital; '#' for what begins otherwise, last. */
    private static String label(String name) {
        if (name == null || name.isEmpty()) return null;
        int cp = name.codePointAt(0);
        if (!Character.isLetter(cp)) return "#";
        String s = new String(Character.toChars(cp)).toUpperCase(Locale.ROOT);
        String plain = java.text.Normalizer.normalize(s, java.text.Normalizer.Form.NFD).replaceAll("\\p{M}", "");
        return plain.isEmpty() ? s : plain.substring(0, 1);
    }
    private static Integer bucket(String name) {
        String l = label(name);
        if (l == null) return null;
        if (l.equals("#")) return 999;
        char ch = l.charAt(0);
        return ch >= 'A' && ch <= 'Z' ? ch - 'A' + 1 : 500 + (ch % 400);
    }

    /* A contact's computed columns: its name raw contact (its first that is not deleted), whether it has a phone, its photo. */
    private void contact(long contact) {
        SQLiteDatabase d = db();
        long name = longFor(d, "SELECT _id FROM raw_contacts WHERE contact_id = " + contact + " AND deleted = 0 ORDER BY display_name_source DESC, _id LIMIT 1");
        if (name < 0) {
            d.execSQL("DELETE FROM contacts WHERE _id = " + contact);
            d.execSQL("INSERT OR REPLACE INTO deleted_contacts (contact_id, contact_deleted_timestamp) VALUES (" + contact + ", " + System.currentTimeMillis() + ")");
            return;
        }
        String raws = "(SELECT _id FROM raw_contacts WHERE contact_id = " + contact + " AND deleted = 0)";
        long photo = longFor(d, "SELECT _id FROM data WHERE raw_contact_id IN " + raws + " AND mimetype = '" + PHOTO + "' AND data15 IS NOT NULL"
            + " ORDER BY is_super_primary DESC, is_primary DESC, _id LIMIT 1");
        long phones = longFor(d, "SELECT COUNT(*) FROM data WHERE raw_contact_id IN " + raws + " AND mimetype = '" + PHONE + "'");
        ContentValues v = new ContentValues();
        v.put("name_raw_contact_id", name);
        if (photo >= 0) v.put("photo_id", photo); else v.putNull("photo_id");
        v.put("has_phone_number", phones > 0 ? 1 : 0);
        v.put("contact_last_updated_timestamp", System.currentTimeMillis());
        d.update("contacts", v, "_id = " + contact, null);
    }

    @Override public int update(Uri u, ContentValues values, String sel, String[] args) {
        need(WRITE);
        List<String> seg = mutationPath(u);
        String first = seg.get(0);
        boolean sync = syncAdapter(u);
        String id = seg.size() > 1 && isNumber(seg.get(1)) ? seg.get(1) : null;
        SQLiteDatabase d = db();
        int count = 0;
        synchronized (this) {
            d.beginTransaction();
            try {
                switch (first) {
                case "raw_contacts": {
                    ContentValues v = kept("raw_contacts", values, "contact_id", "display_name", "display_name_alt", "display_name_source", "sort_key",
                                           "sort_key_alt", "phonebook_label", "phonebook_bucket", "phonebook_label_alt", "phonebook_bucket_alt", "version");
                    if (!sync && !v.containsKey("dirty")) v.put("dirty", 1);
                    for (long raw : ids("raw_contacts", "_id", and(id != null ? "_id = " + id : null, and(accountOf(u, ""), sel)), args)) {
                        count += d.update("raw_contacts", v, "_id = " + raw, null);
                        d.execSQL("UPDATE raw_contacts SET version = version + 1 WHERE _id = " + raw);
                        long contact = longFor(d, "SELECT contact_id FROM raw_contacts WHERE _id = " + raw);
                        if (contact >= 0) {
                            if (v.containsKey("starred")) d.execSQL("UPDATE contacts SET starred = " + (v.getAsInteger("starred") != null && v.getAsInteger("starred") != 0 ? 1 : 0) + " WHERE _id = " + contact);
                            contact(contact);
                        }
                    }
                    break;
                }
                case "contacts": {
                    ContentValues v = new ContentValues();
                    for (String k : new String[] { "starred", "pinned", "custom_ringtone", "send_to_voicemail", "times_contacted", "last_time_contacted" })
                        if (values != null && values.containsKey(k)) putValue(v, k, values.get(k));
                    if (v.size() == 0) break;
                    for (long c : ids("view_contacts", "_id", and(contactTarget(seg, id), sel), args)) {
                        count += d.update("contacts", v, "_id = " + c, null);
                        ContentValues r = new ContentValues(v);
                        r.remove("pinned");
                        if (!sync) r.put("dirty", 1);
                        d.update("raw_contacts", r, "contact_id = " + c, null);
                    }
                    break;
                }
                case "data": {
                    String w = id != null ? "_id = " + id : null;
                    for (long row : ids("view_data", "_id", and(w, sel), args)) {
                        Cursor c = d.rawQuery("SELECT raw_contact_id, mimetype FROM data WHERE _id = " + row, null);
                        long raw; String mime;
                        try { if (!c.moveToFirst()) continue; raw = c.getLong(0); mime = c.getString(1); } finally { c.close(); }
                        String newMime = values.getAsString("mimetype") != null ? values.getAsString("mimetype") : mime;
                        ContentValues v = dataValues(values, newMime, raw);
                        if (v.size() == 0) continue;
                        if (v.containsKey("data1") || v.containsKey("data2") || v.containsKey("data3") || v.containsKey("data15")) v.put("data_version", longFor(d, "SELECT data_version FROM data WHERE _id = " + row) + 1);
                        count += d.update("data", v, "_id = " + row, null);
                        superPrimary(raw, row, newMime, v);
                        touch(raw, sync);
                    }
                    break;
                }
                case "groups": {
                    ContentValues v = kept("groups", values, "version");
                    if (!sync && !v.containsKey("dirty")) v.put("dirty", 1);
                    for (long g : ids("groups", "_id", and(id != null ? "_id = " + id : null, and(accountOf(u, ""), sel)), args)) {
                        count += d.update("groups", v, "_id = " + g, null);
                        d.execSQL("UPDATE groups SET version = version + 1 WHERE _id = " + g);
                    }
                    break;
                }
                case "settings":
                    count = d.update("settings", kept("settings", values), and(accountOf(u, ""), sel), args);
                    break;
                case "syncstate":
                    count = d.update("_sync_state", kept("_sync_state", values), and(id != null ? "_id = " + id : null, sel), args);
                    break;
                case "aggregation_exceptions": {
                    Long r1 = values.getAsLong("raw_contact_id1"), r2 = values.getAsLong("raw_contact_id2");
                    Integer type = values.getAsInteger("type");
                    if (r1 == null || r2 == null || type == null) break;
                    long a = Math.min(r1, r2), b = Math.max(r1, r2);
                    d.execSQL("DELETE FROM agg_exceptions WHERE raw_contact_id1 = " + a + " AND raw_contact_id2 = " + b);
                    if (type != 0) d.execSQL("INSERT INTO agg_exceptions (type, raw_contact_id1, raw_contact_id2) VALUES (" + type + ", " + a + ", " + b + ")");
                    count = 1;
                    break;
                }
                default:
                    throw new IllegalArgumentException("Unsupported contacts update");
                }
                d.setTransactionSuccessful();
            } finally {
                d.endTransaction();
            }
        }
        if (count > 0) changed(u);
        return count;
    }

    private ArrayList<Long> ids(String table, String column, String where, String[] args) {
        ArrayList<Long> out = new ArrayList<>();
        Cursor c = db().rawQuery("SELECT " + column + " FROM " + table + (where == null || where.trim().isEmpty() ? "" : " WHERE " + where), args);
        try { while (c.moveToNext()) out.add(c.getLong(0)); } finally { c.close(); }
        return out;
    }

    @Override public int delete(Uri u, String sel, String[] args) {
        need(WRITE);
        List<String> seg = mutationPath(u);
        String first = seg.get(0);
        boolean sync = syncAdapter(u);
        String id = seg.size() > 1 && isNumber(seg.get(1)) ? seg.get(1) : null;
        SQLiteDatabase d = db();
        int count = 0;
        synchronized (this) {
            d.beginTransaction();
            try {
                switch (first) {
                case "raw_contacts":
                    for (long raw : ids("raw_contacts", "_id", and(id != null ? "_id = " + id : null, and(accountOf(u, ""), sel)), args))
                        count += deleteRaw(raw, sync);
                    break;
                case "contacts": {
                    for (long c : ids("view_contacts", "_id", and(contactTarget(seg, id), sel), args)) {
                        for (long raw : ids("raw_contacts", "_id", "contact_id = " + c, null)) deleteRaw(raw, sync);
                        count++;
                    }
                    break;
                }
                case "data": {
                    String w = id != null ? "_id = " + id : null;
                    HashSet<Long> raws = new HashSet<>();
                    for (long row : ids("view_data", "_id", and(w, sel), args)) {
                        raws.add(longFor(d, "SELECT raw_contact_id FROM data WHERE _id = " + row));
                        count += d.delete("data", "_id = " + row, null);
                    }
                    for (long raw : raws) touch(raw, sync);
                    break;
                }
                case "groups":
                    for (long g : ids("groups", "_id", and(id != null ? "_id = " + id : null, and(accountOf(u, ""), sel)), args)) {
                        if (sync) {
                            d.execSQL("DELETE FROM data WHERE mimetype = '" + MEMBERSHIP + "' AND data1 = " + g);
                            count += d.delete("groups", "_id = " + g, null);
                        } else {
                            d.execSQL("UPDATE groups SET deleted = 1, dirty = 1 WHERE _id = " + g);
                            count++;
                        }
                    }
                    break;
                case "settings":
                    count = d.delete("settings", and(accountOf(u, ""), sel), args);
                    break;
                case "syncstate":
                    count = d.delete("_sync_state", and(id != null ? "_id = " + id : null, sel), args);
                    break;
                default:
                    throw new IllegalArgumentException("Unsupported contacts deletion");
                }
                d.setTransactionSuccessful();
            } finally {
                d.endTransaction();
            }
        }
        if (count > 0) changed(u);
        return count;
    }

    /* A raw contact deleted: by its sync adapter, gone with its data; by anyone else, marked deleted and dirty for the
       adapter to see, out of its contact. A contact left without raw contacts goes, into deleted_contacts. */
    private int deleteRaw(long raw, boolean sync) {
        SQLiteDatabase d = db();
        long contact = longFor(d, "SELECT contact_id FROM raw_contacts WHERE _id = " + raw);
        if (sync) {
            d.execSQL("DELETE FROM data WHERE raw_contact_id = " + raw);
            d.execSQL("DELETE FROM raw_contacts WHERE _id = " + raw);
        } else {
            d.execSQL("UPDATE raw_contacts SET deleted = 1, dirty = 1, version = version + 1 WHERE _id = " + raw);
        }
        if (contact >= 0) contact(contact);
        return 1;
    }

    /* A batch, as Android's: one transaction, its change told once at its end. */
    @Override public ContentProviderResult[] applyBatch(ArrayList<ContentProviderOperation> ops) throws OperationApplicationException {
        for (ContentProviderOperation op : ops) {
            checkedPath(op.getUri());
            if (op.isWriteOperation()) need(WRITE);
            else if (op.isReadOperation()) need(READ);
            else throw new OperationApplicationException("Unsupported contacts batch operation");
        }
        return inBatch(() -> {
            ContentProviderResult[] results = super.applyBatch(ops);
            for (ContentProviderResult result : results)
                if (result.exception != null)
                    throw new OperationApplicationException("Contacts batch rolled back", result.exception);
            return results;
        });
    }

    @Override public int bulkInsert(Uri u, ContentValues[] values) {
        need(WRITE);
        return inBatch(() -> {
            int n = 0;
            for (ContentValues v : values) if (insert(u, v) != null) n++;
            return n;
        });
    }

    private interface Batch<T, E extends Exception> { T run() throws E; }

    private <T, E extends Exception> T inBatch(Batch<T, E> action) throws E {
        if (mBatch.get() != null) throw new IllegalStateException("Nested contacts batch");
        SQLiteDatabase d = db();
        BatchChanges batch = new BatchChanges();
        T result;
        synchronized (this) {
            d.beginTransaction();
            mBatch.set(batch);
            try {
                result = action.run();
                d.setTransactionSuccessful();
            } finally {
                try { d.endTransaction(); } finally { mBatch.remove(); }
            }
        }
        if (batch.changed) notifyCommittedChange(batch.bySync);
        return result;
    }

    @Override public String getType(Uri u) {
        List<String> seg = checkedPath(u);
        int n = seg.size();
        String first = n == 0 ? "" : seg.get(0);
        switch (first) {
        case "contacts":
            if (n >= 3 && ("photo".equals(seg.get(n - 1)) || "display_photo".equals(seg.get(n - 1)))) return "image/jpeg";
            if (n >= 3 && "as_vcard".equals(seg.get(1))) return "text/x-vcard";
            return n == 1 || n >= 2 && "filter".equals(seg.get(1)) || n >= 2 && "strequent".equals(seg.get(1)) ? "vnd.android.cursor.dir/contact" : "vnd.android.cursor.item/contact";
        case "raw_contacts":
            if (n >= 3 && "display_photo".equals(seg.get(2))) return "image/jpeg";
            return n == 1 ? "vnd.android.cursor.dir/raw_contact" : "vnd.android.cursor.item/raw_contact";
        case "raw_contact_entities": return "vnd.android.cursor.dir/raw_contact_entity";
        case "data":
            if (n == 1) return "vnd.android.cursor.dir/data";
            if (isNumber(seg.get(1))) {
                if (!holds(READ)) return null;
                return stringFor(db(), "SELECT mimetype FROM data WHERE _id = " + seg.get(1));
            }
            String kind = seg.get(1).equals("phones") ? "phone_v2" : seg.get(1).equals("emails") ? "email_v2" : seg.get(1).equals("postals") ? "postal-address_v2" : null;
            if (kind == null) return "vnd.android.cursor.dir/data";
            return (n >= 3 && isNumber(seg.get(2)) ? "vnd.android.cursor.item/" : "vnd.android.cursor.dir/") + kind;
        case "phone_lookup": return "vnd.android.cursor.dir/phone_lookup";
        case "groups": return n == 1 ? "vnd.android.cursor.dir/group" : "vnd.android.cursor.item/group";
        case "settings": return "vnd.android.cursor.dir/setting";
        case "aggregation_exceptions": return "vnd.android.cursor.dir/aggregation_exception";
        case "directories": return n == 1 ? "vnd.android.cursor.dir/contact_directories" : "vnd.android.cursor.item/contact_directory";
        case "provider_status": return "vnd.android.cursor.dir/provider_status";
        default: return null;
        }
    }

    /* A contact's photo, contacts/<id>/photo and display_photo (or by its lookup key), raw_contacts/<id>/display_photo: the
       picture its photo row holds, read from a file it is written to. Writing one is not done here. */
    @Override public AssetFileDescriptor openAssetFile(Uri u, String mode) throws FileNotFoundException {
        need(READ);
        if (!"r".equals(mode)) throw new FileNotFoundException("Contacts photo descriptors are read-only");
        List<String> seg = checkedPath(u);
        long photo = -1;
        int n = seg.size();
        SQLiteDatabase d = db();
        if (n >= 3 && "contacts".equals(seg.get(0)) && ("photo".equals(seg.get(n - 1)) || "display_photo".equals(seg.get(n - 1)))) {
            long contact = isNumber(seg.get(1)) ? Long.parseLong(seg.get(1)) : "lookup".equals(seg.get(1)) ? lookup(seg, 2) : -1;
            photo = longFor(d, "SELECT photo_id FROM contacts WHERE _id = " + contact);
        } else if (n == 3 && "raw_contacts".equals(seg.get(0)) && isNumber(seg.get(1)) && "display_photo".equals(seg.get(2))) {
            photo = longFor(d, "SELECT _id FROM data WHERE raw_contact_id = " + seg.get(1) + " AND mimetype = '" + PHOTO + "' AND data15 IS NOT NULL LIMIT 1");
        } else if (n == 2 && "display_photo".equals(seg.get(0)) && isNumber(seg.get(1))) {
            photo = Long.parseLong(seg.get(1));
        }
        byte[] bytes = null;
        if (photo >= 0) {
            String sql = "SELECT d.data15 FROM data d JOIN raw_contacts r ON r._id = d.raw_contact_id"
                    + " WHERE d._id = " + photo + " AND r.deleted = 0 AND d.mimetype = " + quote(PHOTO);
            try (Cursor c = d.rawQuery(sql, null)) {
                if (c.moveToFirst()) bytes = c.getBlob(0);
            }
        }
        if (bytes == null) throw new FileNotFoundException("No photo for the requested contact");
        File dir = new File(Native.dataDir(), "cache/.megler_contacts_photos");
        File f = null;
        try {
            if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory())
                throw new java.io.IOException("Cannot create contacts photo cache");
            f = File.createTempFile("photo-", ".jpg", dir);
            try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
                out.write(bytes);
            }
            return new AssetFileDescriptor(ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY), 0, bytes.length);
        } catch (java.io.IOException e) {
            FileNotFoundException failure = new FileNotFoundException("Could not open contacts photo");
            failure.initCause(e);
            throw failure;
        } finally {
            if (f != null && !f.delete())
                Log.w(TAG, "Could not unlink a private contacts photo snapshot");
        }
    }
    @Override public ParcelFileDescriptor openFile(Uri u, String mode) throws FileNotFoundException {
        AssetFileDescriptor a = openAssetFile(u, mode);
        return a.getParcelFileDescriptor();
    }

    // ------------------------------------------------------------------------------- ContactsContract's helpers (static)

    /** Contacts.getLookupUri(contactId, lookupKey), as Android's: content://com.android.contacts/contacts/lookup/<key>/<id>. */
    public static Uri lookupUri(long id, String key) {
        if (key == null || key.isEmpty()) return null;
        return ContentUris.withAppendedId(Uri.withAppendedPath(Uri.parse("content://com.android.contacts/contacts/lookup"), Uri.encode(key)), id);
    }
    /** The lookup URI of the contact a URI's row belongs to, by the columns that name it there (Contacts' _id or the
     *  views' contact_id, and lookup). */
    public static Uri lookupUriOf(ContentResolver r, Uri u, String idColumn) {
        Cursor c = r.query(u, new String[] { idColumn, "lookup" }, null, null, null);
        if (c == null) return null;
        try {
            if (c.moveToFirst()) return lookupUri(c.getLong(0), c.getString(1));
        } finally {
            c.close();
        }
        return null;
    }
    /** Contacts.lookupContact: the contact's content URI. */
    public static Uri lookupContact(ContentResolver r, Uri lookupUri) {
        if (lookupUri == null) return null;
        Cursor c = r.query(lookupUri, new String[] { "_id" }, null, null, null);
        if (c == null) return null;
        try {
            if (c.moveToFirst()) return ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/contacts"), c.getLong(0));
        } finally {
            c.close();
        }
        return null;
    }
    /** RawContacts.getContactLookupUri: the lookup URI of a raw contact's contact. */
    public static Uri rawContactLookupUri(ContentResolver r, Uri rawContactUri) {
        Cursor c = r.query(rawContactUri, new String[] { "contact_id" }, null, null, null);
        if (c == null) return null;
        long contact;
        try {
            if (!c.moveToFirst()) return null;
            contact = c.getLong(0);
        } finally {
            c.close();
        }
        return lookupUriOf(r, ContentUris.withAppendedId(Uri.parse("content://com.android.contacts/contacts"), contact), "_id");
    }
    /** Contacts.openContactPhotoInputStream: the photo, the display photo first when it is preferred. */
    public static java.io.InputStream photo(ContentResolver r, Uri contactUri, boolean highRes) {
        if (highRes) {
            try {
                AssetFileDescriptor fd = r.openAssetFileDescriptor(Uri.withAppendedPath(contactUri, "display_photo"), "r");
                if (fd != null) return fd.createInputStream();
            } catch (java.io.IOException e) {
                /* none: the thumbnail */
            }
        }
        Cursor c = r.query(Uri.withAppendedPath(contactUri, "photo"), new String[] { "data15" }, null, null, null);
        if (c == null) return null;
        try {
            if (!c.moveToFirst()) return null;
            byte[] b = c.getBlob(0);
            return b == null ? null : new java.io.ByteArrayInputStream(b);
        } finally {
            c.close();
        }
    }

    /** The resource id of one of Android's labels of a kind of contact data ("phoneTypeMobile" and the like), 0 if none. */
    public static int labelId(String name) {
        try { return android.content.res.Resources.getSystem().getIdentifier(name, "string", "android"); } catch (RuntimeException e) { return 0; }
    }
    /** A type's label, as the CommonDataKinds' getTypeLabel: the custom label for a custom type, else Android's text of it. */
    public static CharSequence typeLabel(android.content.res.Resources res, String name, boolean custom, CharSequence label) {
        if (custom && label != null && label.length() > 0) return label;
        int id = labelId(name);
        if (id != 0) {
            try { return res != null ? res.getText(id) : android.content.res.Resources.getSystem().getText(id); } catch (RuntimeException e) { /* below */ }
            try { return android.content.res.Resources.getSystem().getText(id); } catch (RuntimeException e) { /* below */ }
        }
        // Not in the system's resources: the name's words ("phoneTypeWorkMobile": "Work Mobile").
        String words = name.replaceFirst("^[a-z]+(Type|Protocol)", "");
        return words.replaceAll("([a-z])([A-Z])", "$1 $2");
    }
    private static final String[] PHONE_TYPES = { "Custom", "Home", "Mobile", "Work", "FaxWork", "FaxHome", "Pager", "Other", "Callback", "Car",
        "CompanyMain", "Isdn", "Main", "OtherFax", "Radio", "Telex", "TtyTdd", "WorkMobile", "WorkPager", "Assistant", "Mms" };
    public static String phoneTypeName(int type) { return "phoneType" + (type > 0 && type < PHONE_TYPES.length ? PHONE_TYPES[type] : "Custom"); }
    public static String emailTypeName(int type) { return "emailType" + (type == 1 ? "Home" : type == 2 ? "Work" : type == 3 ? "Other" : type == 4 ? "Mobile" : "Custom"); }
    public static String postalTypeName(int type) { return "postalType" + (type == 1 ? "Home" : type == 2 ? "Work" : type == 3 ? "Other" : "Custom"); }
    public static String orgTypeName(int type) { return "orgType" + (type == 1 ? "Work" : type == 2 ? "Other" : "Custom"); }
    public static String eventTypeName(Integer type) {
        if (type == null) return "eventTypeOther";
        return "eventType" + (type == 1 ? "Anniversary" : type == 2 ? "Other" : type == 3 ? "Birthday" : "Custom");
    }
    public static String imTypeName(int type) { return "imType" + (type == 1 ? "Home" : type == 2 ? "Work" : type == 3 ? "Other" : "Custom"); }
    private static final String[] IM_PROTOCOLS = { "Aim", "Msn", "Yahoo", "Skype", "Qq", "GoogleTalk", "Icq", "Jabber", "NetMeeting" };
    public static String imProtocolName(int p) { return "imProtocol" + (p >= 0 && p < IM_PROTOCOLS.length ? IM_PROTOCOLS[p] : "Custom"); }
    private static final String[] RELATIONS = { "Custom", "Assistant", "Brother", "Child", "DomesticPartner", "Father", "Friend", "Manager", "Mother",
        "Parent", "Partner", "ReferredBy", "Relative", "Sister", "Spouse" };
    public static String relationTypeName(int type) { return type > 0 && type < RELATIONS.length ? "relationType" + RELATIONS[type] : "orgTypeCustom"; }
    public static String sipTypeName(int type) { return "sipAddressType" + (type == 1 ? "Home" : type == 2 ? "Work" : type == 3 ? "Other" : "Custom"); }

    // ----------------------------------------------------------------------------------------- entities (newEntityIterator)

    private static final String[] RAW_COLUMNS = { "_id", "account_name", "account_type", "data_set", "dirty", "version", "sourceid", "sync1",
        "sync2", "sync3", "sync4", "deleted", "contact_id", "starred" };
    private static final String[] DATA_COLUMNS;
    static {
        ArrayList<String> c = new ArrayList<>();
        for (String s : new String[] { "res_package", "mimetype", "is_primary", "is_super_primary", "data_version", "group_sourceid" }) c.add(s);
        for (int i = 1; i <= 15; i++) c.add("data" + i);
        for (int i = 1; i <= 4; i++) c.add("data_sync" + i);
        DATA_COLUMNS = c.toArray(new String[0]);
    }
    private static final String[] GROUP_COLUMNS = { "_id", "account_name", "account_type", "data_set", "dirty", "version", "sourceid", "res_package",
        "title", "title_res", "group_visible", "sync1", "sync2", "sync3", "sync4", "system_id", "deleted", "notes", "should_sync", "favorites", "auto_add" };

    private static void copy(Cursor c, ContentValues v, String col) {
        int i = c.getColumnIndex(col);
        if (i < 0) return;
        switch (c.getType(i)) {
        case Cursor.FIELD_TYPE_NULL: v.putNull(col); break;
        case Cursor.FIELD_TYPE_INTEGER: v.put(col, c.getLong(i)); break;
        case Cursor.FIELD_TYPE_FLOAT: v.put(col, c.getDouble(i)); break;
        case Cursor.FIELD_TYPE_BLOB: v.put(col, c.getBlob(i)); break;
        default: v.put(col, c.getString(i));
        }
    }

    /** RawContacts.newEntityIterator: a raw contact, its data rows as its sub-values, from a cursor of raw_contact_entities. */
    public static android.content.EntityIterator rawContactEntities(Cursor cursor) {
        return new android.content.CursorEntityIterator(cursor) {
            @Override public android.content.Entity getEntityAndIncrementCursor(Cursor c) {
                int idAt = c.getColumnIndexOrThrow("_id");
                long id = c.getLong(idAt);
                ContentValues v = new ContentValues();
                for (String col : RAW_COLUMNS) copy(c, v, col);
                android.content.Entity e = new android.content.Entity(v);
                Uri dataUri = Uri.parse("content://com.android.contacts/data");
                int dataAt = c.getColumnIndex("data_id");
                do {
                    if (id != c.getLong(idAt)) break;
                    if (dataAt >= 0 && !c.isNull(dataAt)) {
                        ContentValues d = new ContentValues();
                        d.put("_id", c.getLong(dataAt));
                        for (String col : DATA_COLUMNS) copy(c, d, col);
                        e.addSubValue(dataUri, d);
                    }
                } while (c.moveToNext());
                return e;
            }
        };
    }

    /** Groups.newEntityIterator: each group, without sub-values. */
    public static android.content.EntityIterator groupEntities(Cursor cursor) {
        return new android.content.CursorEntityIterator(cursor) {
            @Override public android.content.Entity getEntityAndIncrementCursor(Cursor c) {
                ContentValues v = new ContentValues();
                for (String col : GROUP_COLUMNS) copy(c, v, col);
                c.moveToNext();
                return new android.content.Entity(v);
            }
        };
    }
}
