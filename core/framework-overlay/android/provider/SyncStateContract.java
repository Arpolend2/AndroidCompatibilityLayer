// Overlay of core/framework/gen-src/android/provider/SyncStateContract.java, the generated stub (tools/build-framework.sh).
// It differs in Helpers, which were signatures answering null and doing nothing: now Android's, a sync adapter's state
// of an account read and written through a provider's syncstate table (megler.ContactsProvider's for the contacts).
package android.provider;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class SyncStateContract {
    public SyncStateContract() {}
    public interface Columns extends android.provider.BaseColumns {
        java.lang.String ACCOUNT_NAME = "account_name";
        java.lang.String ACCOUNT_TYPE = "account_type";
        java.lang.String DATA = "data";
    }
    public static class Constants implements android.provider.SyncStateContract.Columns {
        public static final java.lang.String CONTENT_DIRECTORY = "syncstate";
        public Constants() {}
    }
    public static final class Helpers {
        private static final String[] DATA_PROJECTION = { Columns.DATA, Columns._ID };
        private static final String SELECT_BY_ACCOUNT = Columns.ACCOUNT_NAME + "=? AND " + Columns.ACCOUNT_TYPE + "=?";
        public Helpers() {}
        public static byte[] get(android.content.ContentProviderClient provider, android.net.Uri uri, android.accounts.Account account) throws android.os.RemoteException {
            android.database.Cursor c = provider.query(uri, DATA_PROJECTION, SELECT_BY_ACCOUNT, new String[] { account.name, account.type }, null);
            if (c == null) throw new android.os.RemoteException();
            try { return c.moveToNext() ? c.getBlob(c.getColumnIndexOrThrow(Columns.DATA)) : null; } finally { c.close(); }
        }
        public static void set(android.content.ContentProviderClient provider, android.net.Uri uri, android.accounts.Account account, byte[] data) throws android.os.RemoteException {
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(Columns.DATA, data);
            values.put(Columns.ACCOUNT_NAME, account.name);
            values.put(Columns.ACCOUNT_TYPE, account.type);
            provider.insert(uri, values);
        }
        public static android.net.Uri insert(android.content.ContentProviderClient provider, android.net.Uri uri, android.accounts.Account account, byte[] data) throws android.os.RemoteException {
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(Columns.DATA, data);
            values.put(Columns.ACCOUNT_NAME, account.name);
            values.put(Columns.ACCOUNT_TYPE, account.type);
            return provider.insert(uri, values);
        }
        public static void update(android.content.ContentProviderClient provider, android.net.Uri uri, byte[] data) throws android.os.RemoteException {
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(Columns.DATA, data);
            provider.update(uri, values, null, null);
        }
        public static android.util.Pair getWithUri(android.content.ContentProviderClient provider, android.net.Uri uri, android.accounts.Account account) throws android.os.RemoteException {
            android.database.Cursor c = provider.query(uri, DATA_PROJECTION, SELECT_BY_ACCOUNT, new String[] { account.name, account.type }, null);
            if (c == null) throw new android.os.RemoteException();
            try {
                if (!c.moveToNext()) return null;
                long id = c.getLong(1);
                byte[] blob = c.getBlob(c.getColumnIndexOrThrow(Columns.DATA));
                return android.util.Pair.create(android.content.ContentUris.withAppendedId(uri, id), blob);
            } finally {
                c.close();
            }
        }
        public static android.content.ContentProviderOperation newSetOperation(android.net.Uri uri, android.accounts.Account account, byte[] data) {
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(Columns.DATA, data);
            return android.content.ContentProviderOperation.newInsert(uri).withValue(Columns.ACCOUNT_NAME, account.name)
                .withValue(Columns.ACCOUNT_TYPE, account.type).withValues(values).build();
        }
        public static android.content.ContentProviderOperation newUpdateOperation(android.net.Uri uri, byte[] data) {
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(Columns.DATA, data);
            return android.content.ContentProviderOperation.newUpdate(uri).withValues(values).build();
        }
    }
}
