package megler.test.hello;

import android.accounts.Account;
import android.content.ContentProviderClient;
import android.content.ContentProviderOperation;
import android.content.ContentProviderResult;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.content.Entity;
import android.content.EntityIterator;
import android.database.Cursor;
import android.net.Uri;
import android.provider.ContactsContract;
import android.provider.ContactsContract.CommonDataKinds;
import android.provider.ContactsContract.RawContacts;
import android.util.Log;
import java.util.ArrayList;
import java.util.Arrays;

/**
 * The phone's contacts as an app's sync adapter writes and reads them (Viber's and WhatsApp's): a provider client of
 * com.android.contacts, a batch that inserts a raw contact of the app's account and its data by back references, the contact
 * it makes with the name, phone and lookup key Android computes, a phone lookup, the dirty mark a change not of the sync
 * adapter sets and the adapter clears, the raw contact as an entity with its data, the adapter's sync state, and deletes:
 * by the app (marked deleted, the contact gone) and by the adapter (the raw contact gone). One line says how it went.
 */
final class Contacts {
    private Contacts() {}

    static void check(Context c) {
        String result;
        try {
            result = run(c);
        } catch (Throwable t) {
            result = "failed " + t;
            Log.w("HelloTest", "contacts", t);
        }
        Log.i("HelloTest", "contacts " + result);
    }

    private static String run(Context c) throws Exception {
        ContentResolver r = c.getContentResolver();
        ContentProviderClient client = r.acquireContentProviderClient(ContactsContract.AUTHORITY);
        if (client == null) return "client=false";
        Account account = new Account("hello@example.test", "megler.test.hello");
        Uri rawUri = RawContacts.CONTENT_URI.buildUpon().appendQueryParameter(RawContacts.ACCOUNT_NAME, account.name)
            .appendQueryParameter(RawContacts.ACCOUNT_TYPE, account.type).build();
        ArrayList<ContentProviderOperation> ops = new ArrayList<>();
        ops.add(ContentProviderOperation.newInsert(RawContacts.CONTENT_URI).withValue(RawContacts.ACCOUNT_NAME, account.name)
            .withValue(RawContacts.ACCOUNT_TYPE, account.type).withValue(RawContacts.SOURCE_ID, "s1").build());
        ops.add(ContentProviderOperation.newInsert(ContactsContract.Data.CONTENT_URI).withValueBackReference(ContactsContract.Data.RAW_CONTACT_ID, 0)
            .withValue(ContactsContract.Data.MIMETYPE, CommonDataKinds.StructuredName.CONTENT_ITEM_TYPE)
            .withValue(CommonDataKinds.StructuredName.GIVEN_NAME, "John").withValue(CommonDataKinds.StructuredName.FAMILY_NAME, "Smith").build());
        ops.add(ContentProviderOperation.newInsert(ContactsContract.Data.CONTENT_URI).withValueBackReference(ContactsContract.Data.RAW_CONTACT_ID, 0)
            .withValue(ContactsContract.Data.MIMETYPE, CommonDataKinds.Phone.CONTENT_ITEM_TYPE)
            .withValue(CommonDataKinds.Phone.NUMBER, "+1 555 123-4567").withValue(CommonDataKinds.Phone.TYPE, CommonDataKinds.Phone.TYPE_MOBILE).build());
        ops.add(ContentProviderOperation.newInsert(ContactsContract.Data.CONTENT_URI).withValueBackReference(ContactsContract.Data.RAW_CONTACT_ID, 0)
            .withValue(ContactsContract.Data.MIMETYPE, CommonDataKinds.Email.CONTENT_ITEM_TYPE)
            .withValue(CommonDataKinds.Email.ADDRESS, "john@example.test").build());
        ContentProviderResult[] results = client.applyBatch(ops);
        int inserted = 0;
        for (ContentProviderResult x : results) if (x != null && x.uri != null) inserted++;
        long raw = ContentUris.parseId(results[0].uri);

        // The contact Android made of it: its name, the alternative name, a phone, a lookup key that finds it again.
        String name = null, alt = null, lookup = null;
        int phone = -1;
        long contact = -1;
        try (Cursor q = r.query(ContactsContract.Contacts.CONTENT_URI, new String[] { ContactsContract.Contacts._ID, ContactsContract.Contacts.DISPLAY_NAME,
                "display_name_alt", ContactsContract.Contacts.HAS_PHONE_NUMBER, ContactsContract.Contacts.LOOKUP_KEY }, null, null, null)) {
            if (q.moveToFirst()) {
                contact = q.getLong(0); name = q.getString(1); alt = q.getString(2); phone = q.getInt(3); lookup = q.getString(4);
            }
        }
        Uri lookupUri = ContactsContract.Contacts.getLookupUri(contact, lookup);
        Uri found = ContactsContract.Contacts.lookupContact(r, lookupUri);
        boolean lookedUp = found != null && ContentUris.parseId(found) == contact;
        int phoneLookup = 0;
        try (Cursor q = r.query(Uri.withAppendedPath(ContactsContract.PhoneLookup.CONTENT_FILTER_URI, Uri.encode("(555) 123 4567")),
                new String[] { ContactsContract.PhoneLookup.DISPLAY_NAME, ContactsContract.PhoneLookup.NUMBER }, null, null, null)) {
            while (q.moveToNext()) if ("John Smith".equals(q.getString(0))) phoneLookup++;
        }

        // Dirty: the app's batch changed it; the sync adapter's update clears the mark.
        int dirty = dirtyOf(r, rawUri, raw);
        Uri asAdapter = rawUri.buildUpon().appendQueryParameter(ContactsContract.CALLER_IS_SYNCADAPTER, "true").build();
        ContentValues clean = new ContentValues();
        clean.put(RawContacts.DIRTY, 0);
        r.update(ContentUris.withAppendedId(asAdapter, raw), clean, null, null);
        int synced = dirtyOf(r, rawUri, raw);

        // The raw contact as an entity: its data rows as sub-values.
        int sub = -1;
        try (Cursor q = r.query(ContactsContract.RawContactsEntity.CONTENT_URI, null, RawContacts._ID + "=?", new String[] { Long.toString(raw) }, null)) {
            EntityIterator it = RawContacts.newEntityIterator(q);
            if (it.hasNext()) sub = ((Entity) it.next()).getSubValues().size();
        }

        // The sync adapter's state of its account.
        byte[] state = { 1, 2, 3 };
        ContactsContract.SyncState.set(client, account, state);
        boolean kept = Arrays.equals(state, ContactsContract.SyncState.get(client, account));

        // The label Android gives a mobile phone.
        CharSequence label = CommonDataKinds.Phone.getTypeLabel(c.getResources(), CommonDataKinds.Phone.TYPE_MOBILE, null);

        // Deleted by the app: marked so for its adapter, the contact gone; by the adapter: gone.
        r.delete(ContentUris.withAppendedId(RawContacts.CONTENT_URI, raw), null, null);
        int deleted = -1, contacts = -1, left = -1;
        try (Cursor q = r.query(rawUri, new String[] { RawContacts.DELETED }, RawContacts._ID + "=" + raw, null, null)) {
            if (q.moveToFirst()) deleted = q.getInt(0);
        }
        try (Cursor q = r.query(ContactsContract.Contacts.CONTENT_URI, null, null, null, null)) { contacts = q.getCount(); }
        r.delete(ContentUris.withAppendedId(asAdapter, raw), null, null);
        try (Cursor q = r.query(rawUri, null, null, null, null)) { left = q.getCount(); }
        client.release();
        return "client=true batch=" + inserted + " name=" + name + " alt=" + alt + " phone=" + phone + " lookup=" + lookedUp + " phonelookup=" + phoneLookup
            + " dirty=" + dirty + " synced=" + synced + " entity=" + sub + " syncstate=" + kept + " label=" + label + " deleted=" + deleted
            + " contacts=" + contacts + " left=" + left;
    }

    private static int dirtyOf(ContentResolver r, Uri rawUri, long raw) {
        try (Cursor q = r.query(rawUri, new String[] { RawContacts.DIRTY }, RawContacts._ID + "=?", new String[] { Long.toString(raw) }, null)) {
            return q.moveToFirst() ? q.getInt(0) : -1;
        }
    }
}
