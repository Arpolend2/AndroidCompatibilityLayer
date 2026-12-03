package megler;

/** The lifecycle fixture exercises the original process-local path; durable storage has separate tests. */
public final class PersistentAlarms {
    public static final class Record {
        public String key;
        public long revision, due, interval;
    }
    public static Record save(android.app.PendingIntent operation, long delay, long interval) { return null; }
    public static void cancel(android.app.PendingIntent operation) {}
    public static Record complete(Record record) throws java.io.IOException { return null; }
}
