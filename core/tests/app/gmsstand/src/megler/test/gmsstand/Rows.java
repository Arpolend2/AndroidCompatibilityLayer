package megler.test.gmsstand;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Bundle;

/** A provider: rows of every type, who asks (getCallingPackage), a call's Bundle, an insert's values and their uri back. */
public class Rows extends ContentProvider {
    private ContentValues last;
    @Override public boolean onCreate() { return true; }
    @Override public Cursor query(Uri u, String[] projection, String selection, String[] args, String sort) {
        MatrixCursor m = new MatrixCursor(new String[] { "name", "n", "f", "b", "none", "caller" });
        m.addRow(new Object[] { "one", 1L, 1.5, new byte[] { 1, 2, 3 }, null, getCallingPackage() });
        m.addRow(new Object[] { "two", 2L, 2.5, new byte[0], null, selection });
        return m;
    }
    @Override public String getType(Uri u) { return "vnd.android.cursor.dir/megler.rows"; }
    @Override public Uri insert(Uri u, ContentValues v) { last = v; return Uri.withAppendedPath(u, String.valueOf(v.getAsInteger("n"))); }
    @Override public int update(Uri u, ContentValues v, String selection, String[] args) { return last == null ? 0 : 1; }
    @Override public int delete(Uri u, String selection, String[] args) { return 3; }
    @Override public Bundle call(String method, String arg, Bundle extras) {
        Bundle b = new Bundle();
        b.putString("method", method);
        b.putString("arg", arg);
        b.putInt("got", extras == null ? -1 : extras.getInt("x"));
        b.putString("caller", getCallingPackage());
        return b;
    }
}
