// Megler: android.content.CursorEntityIterator, as Android's (the stubs had no such class): entities read from a cursor by
// a subclass's getEntityAndIncrementCursor, which the platform's newEntityIterator methods are made of
// (ContactsContract.RawContacts, Groups) and which a sync adapter may subclass.
package android.content;

import android.database.Cursor;
import android.os.RemoteException;

public abstract class CursorEntityIterator implements EntityIterator {
    private final Cursor mCursor;
    private boolean mIsClosed;

    public CursorEntityIterator(Cursor cursor) {
        mIsClosed = false;
        mCursor = cursor;
        mCursor.moveToFirst();
    }

    /** The entity the cursor's position begins, the cursor left at the first row after it. */
    public abstract Entity getEntityAndIncrementCursor(Cursor cursor) throws RemoteException;

    public final boolean hasNext() {
        if (mIsClosed) throw new IllegalStateException("calling hasNext() when the iterator is closed");
        return !mCursor.isAfterLast();
    }

    public Entity next() {
        if (mIsClosed) throw new IllegalStateException("calling next() when the iterator is closed");
        if (!hasNext()) throw new IllegalStateException("you may only call next() if hasNext() is true");
        try {
            return getEntityAndIncrementCursor(mCursor);
        } catch (RemoteException e) {
            throw new RuntimeException("caught a remote exception, this process will die soon", e);
        }
    }

    public void remove() { throw new UnsupportedOperationException("remove not supported by EntityIterators"); }

    public final void reset() {
        if (mIsClosed) throw new IllegalStateException("calling reset() when the iterator is closed");
        mCursor.moveToFirst();
    }

    public final void close() {
        if (mIsClosed) throw new IllegalStateException("closing when already closed");
        mIsClosed = true;
        mCursor.close();
    }
}
