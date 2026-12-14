package android.database.sqlite;

import android.os.CancellationSignal;

/** Transaction view of Megler's single connection, whose lock is owned by the calling thread. */
public final class SQLiteSession {
    public static final int TRANSACTION_MODE_DEFERRED = 0;
    public static final int TRANSACTION_MODE_IMMEDIATE = 1;
    public static final int TRANSACTION_MODE_EXCLUSIVE = 2;

    private final SQLiteDatabase database;

    SQLiteSession(SQLiteDatabase database) { this.database = database; }

    public boolean hasTransaction() { return database.inTransaction(); }
    public boolean hasNestedTransaction() { return database.inNestedTransaction(); }
    public boolean hasConnection() { return database.isDbLockedByCurrentThread(); }

    public void beginTransaction(int mode, SQLiteTransactionListener listener, int connectionFlags,
                                 CancellationSignal cancellationSignal) {
        if (cancellationSignal != null) cancellationSignal.throwIfCanceled();
        database.beginTransaction(listener, mode);
    }

    public void setTransactionSuccessful() { database.setTransactionSuccessful(); }
    public void endTransaction(CancellationSignal cancellationSignal) { database.endTransaction(); }

    public boolean yieldTransaction(long sleepMillis, boolean throwIfUnsafe, CancellationSignal cancellationSignal) {
        if (throwIfUnsafe) {
            if (!hasTransaction()) throw new IllegalStateException("There is no current transaction");
            if (hasNestedTransaction()) throw new IllegalStateException("A nested transaction is in progress");
        }
        if (cancellationSignal != null) cancellationSignal.throwIfCanceled();
        return database.yieldIfContendedSafely(sleepMillis);
    }
}
