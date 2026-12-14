package android.database.sqlite;

import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import megler.Sqlite;

public final class SQLiteSessionTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void canWrite(SQLiteDatabase db) {
        db.beginTransactionNonExclusive();
        try {
            check(Sqlite.exec(db.handle(), "INSERT INTO test VALUES (2)") == 0, "writer holds the write lock");
        } finally {
            db.endTransaction();
        }
    }

    public static void main(String[] args) throws Exception {
        Path path = Files.createTempFile("session", ".sqlite");
        try (SQLiteDatabase reader = SQLiteDatabase.openOrCreateDatabase(path.toFile(), null);
             SQLiteDatabase writer = SQLiteDatabase.openOrCreateDatabase(path.toFile(), null)) {
            check(Sqlite.exec(reader.handle(), "CREATE TABLE test (x INTEGER)") == 0, "test table");
            Method accessor = SQLiteDatabase.class.getDeclaredMethod("getThreadSession");
            accessor.setAccessible(true);
            SQLiteSession session = (SQLiteSession) accessor.invoke(reader);
            session.beginTransaction(SQLiteSession.TRANSACTION_MODE_DEFERRED, null, 0, null);
            try {
                check(session.hasTransaction() && !session.hasNestedTransaction() && session.hasConnection(), "session owns outer transaction");
                check(Sqlite.exec(reader.handle(), "SELECT * FROM test") == 0, "reader established a snapshot");
                canWrite(writer);
                session.beginTransaction(SQLiteSession.TRANSACTION_MODE_EXCLUSIVE, null, 0, null);
                check(session.hasNestedTransaction(), "nested transaction shares the connection");
                session.setTransactionSuccessful();
                session.endTransaction(null);
                reader.setTransactionSuccessful();
            } finally {
                reader.endTransaction();
            }
            reader.beginTransactionNonExclusive();
            try {
                try {
                    canWrite(writer);
                    throw new AssertionError("immediate transaction did not reserve the write lock");
                } catch (SQLiteDatabaseLockedException expected) {}
            } finally {
                reader.endTransaction();
            }

            AtomicReference<Throwable> failure = new AtomicReference<>();
            Thread waiting = new Thread(() -> {
                try {
                    check(!session.hasTransaction() && !session.hasConnection(), "another thread does not own the session lock");
                    reader.acquire();
                    reader.release();
                } catch (Throwable t) {
                    failure.set(t);
                }
            });
            reader.beginTransactionReadOnly();
            try {
                canWrite(writer);
                waiting.start();
                long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);
                while (!reader.mLock.hasQueuedThread(waiting) && System.nanoTime() < deadline) Thread.yield();
                check(reader.mLock.hasQueuedThread(waiting), "another thread queued on the connection");
                check(session.yieldTransaction(0, true, null), "yield handed the connection to the waiter");
                canWrite(writer);
            } finally {
                reader.endTransaction();
                waiting.join(5000);
            }
            check(!waiting.isAlive() && failure.get() == null && !session.hasTransaction(), "transaction released cleanly");
        } finally {
            Files.delete(path);
        }
    }
}
