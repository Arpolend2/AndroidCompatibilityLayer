import android.content.ContentProviderClient;
import android.content.ContentProviderOperation;
import android.content.ContentProviderResult;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.OperationApplicationException;
import android.database.ContentObserver;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteException;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.Parcel;
import android.provider.ContactsContract;
import android.provider.ContactsContract.Contacts;
import android.provider.ContactsContract.RawContacts;
import android.provider.ContactsContract.Data;
import java.io.File;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import megler.Permissions;

public final class ContactsStoreTest {
    private static final ContentResolver resolver = ContentResolver.self();
    private static final String NAME = ContactsContract.CommonDataKinds.StructuredName.CONTENT_ITEM_TYPE;
    private static final String PHONE = ContactsContract.CommonDataKinds.Phone.CONTENT_ITEM_TYPE;

    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static ContentValues values(String... pairs) {
        ContentValues result = new ContentValues();
        for (int i = 0; i < pairs.length; i += 2) result.put(pairs[i], pairs[i + 1]);
        return result;
    }

    private static int count(Uri uri) {
        try (Cursor rows = resolver.query(uri, new String[] { "_id" }, null, null, null)) {
            return rows.getCount();
        }
    }

    private static void lookup() {
        Uri numbers = Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, "5551234");
        try (Cursor rows = resolver.query(numbers, new String[] { "display_name", "number", "lookup" }, null, null, null)) {
            check(rows.moveToFirst() && "Example Guest".equals(rows.getString(0))
                    && "+1 202 555 1234".equals(rows.getString(1)) && rows.getString(2) != null,
                    "phone lookup lost the computed name or returned unrelated data");
        }
    }

    private static void parcelValue() {
        ContactsContract.SimAccount account = new ContactsContract.SimAccount("test", "guest", 1, 3);
        Parcel p = Parcel.obtain();
        try {
            account.writeToParcel(p, 0);
            p.setDataPosition(0);
            ContactsContract.SimAccount copy = ContactsContract.SimAccount.CREATOR.createFromParcel(p);
            check("test".equals(copy.getAccountName()) && "guest".equals(copy.getAccountType())
                    && copy.getSimSlotIndex() == 1 && copy.getEfType() == 3, "SIM account value was not preserved");
        } finally {
            p.recycle();
        }
    }

    public static void main(String[] args) throws Exception {
        System.load(args[0]);
        File dbFile = new File(megler.Native.dataDir(), ".megler_contacts.db");
        if ("reopen".equals(args[1])) {
            Permissions.read = true;
            lookup();
            return;
        }
        try (ContentProviderClient client = resolver.acquireContentProviderClient(ContactsContract.AUTHORITY)) {
            check(client != null, "contacts provider cannot be acquired");
            try {
                count(RawContacts.CONTENT_URI);
                throw new AssertionError("contacts read was allowed without permission");
            } catch (SecurityException expected) {}
            try {
                client.insert(RawContacts.CONTENT_URI, new ContentValues());
                throw new AssertionError("contacts write was allowed without permission");
            } catch (SecurityException expected) {}
            check(!dbFile.exists(), "denied contact call opened a database");
            Permissions.read = Permissions.write = true;
            if ("future-schema".equals(args[1])) {
                try (SQLiteDatabase db = SQLiteDatabase.openOrCreateDatabase(dbFile, null)) {
                    db.execSQL("CREATE TABLE preserved (value INTEGER)");
                    db.execSQL("INSERT INTO preserved VALUES (17)");
                    db.setVersion(9);
                }
                try {
                    count(RawContacts.CONTENT_URI);
                    throw new AssertionError("accepted an unsupported existing schema");
                } catch (SQLiteException expected) {}
                try (SQLiteDatabase db = SQLiteDatabase.openDatabase(dbFile.getPath(), null, SQLiteDatabase.OPEN_READONLY);
                     Cursor rows = db.rawQuery("SELECT value FROM preserved", null)) {
                    check(db.getVersion() == 9 && rows.moveToFirst() && rows.getInt(0) == 17, "existing data was overwritten");
                }
                return;
            }

            check(count(Contacts.CONTENT_URI) == 0, "fresh guest sees existing contacts");
            int[] notifications = { 0 };
            ContentObserver observer = new ContentObserver(null) {
                @Override public void onChange(boolean self, Uri uri) { notifications[0]++; }
            };
            resolver.registerContentObserver(Contacts.CONTENT_URI, true, observer);
            try {
                ArrayList<ContentProviderOperation> batch = new ArrayList<>();
                batch.add(ContentProviderOperation.newInsert(RawContacts.CONTENT_URI)
                        .withValue("account_name", "fixture").withValue("account_type", "guest").build());
                batch.add(ContentProviderOperation.newInsert(Data.CONTENT_URI).withValue("mimetype", NAME)
                        .withValue("data2", "Example").withValue("data3", "Guest").withValueBackReference("raw_contact_id", 0).build());
                batch.add(ContentProviderOperation.newInsert(Data.CONTENT_URI).withValue("mimetype", PHONE)
                        .withValue("data1", "+1 202 555 1234").withValueBackReference("raw_contact_id", 0).build());
                ContentProviderResult[] results = client.applyBatch(batch);
                check(notifications[0] == 1 && count(Data.CONTENT_URI) == 2, "committed batch was not atomic and observable");
                lookup();

                batch.clear();
                batch.add(ContentProviderOperation.newInsert(RawContacts.CONTENT_URI).withValues(new ContentValues()).build());
                batch.add(ContentProviderOperation.newDelete(ContentUris.withAppendedId(Data.CONTENT_URI, 99999))
                        .withExpectedCount(1).build());
                try {
                    client.applyBatch(batch);
                    throw new AssertionError("invalid batch succeeded");
                } catch (OperationApplicationException expected) {}
                check(count(RawContacts.CONTENT_URI) == 1 && notifications[0] == 1, "failed batch committed or notified");
                Uri wrongKey = Contacts.getLookupUri(1, "unknown");
                check(resolver.delete(wrongKey, null, null) == 0 && count(Contacts.CONTENT_URI) == 1,
                        "lookup ID hint deleted an unrelated contact");
                try {
                    resolver.update(Uri.withAppendedPath(RawContacts.CONTENT_URI, "wrong"),
                            values("starred", "1"), null, null);
                    throw new AssertionError("non-item URI treated as a collection");
                } catch (IllegalArgumentException expected) {}

                ContentValues picture = values("mimetype", ContactsContract.CommonDataKinds.Photo.CONTENT_ITEM_TYPE);
                picture.put("raw_contact_id", ContentUris.parseId(results[0].uri));
                picture.put("data15", new byte[] { 1, 2, 3 });
                Uri photo = resolver.insert(Data.CONTENT_URI, picture);
                Uri photoFile = Uri.parse("content://com.android.contacts/display_photo/" + ContentUris.parseId(photo));
                try (InputStream input = resolver.openTypedAssetFile(photoFile, "image/jpeg", null, new CancellationSignal()).createInputStream()) {
                    check(input.read() == 1 && input.read() == 2 && input.read() == 3 && input.read() == -1, "photo descriptor lost its bytes");
                }
                File cache = new File(megler.Native.dataDir(), "cache/.megler_contacts_photos");
                check(cache.isDirectory() && Arrays.equals(cache.list(), new String[0]), "private photo snapshot not unlinked");
                int previous = notifications[0];
                check(resolver.bulkInsert(RawContacts.CONTENT_URI, new ContentValues[] { new ContentValues(), new ContentValues() }) == 2
                        && notifications[0] == previous + 1 && count(RawContacts.CONTENT_URI) == 3,
                        "resolver bulk insertion split its transaction or notifications");
            } finally {
                resolver.unregisterContentObserver(observer);
            }
        }
        parcelValue();
    }
}
