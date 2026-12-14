// Overlay of core/framework/gen-src/android/util/EventLog.java (tools/build-framework.sh).
// It differs in writeEvent, which the generated stub took and dropped: an event is said in the log, its tag's name (the
// platform's event-log-tags, those known here) and its values, as logcat's events buffer would show it ("I/EventLog:
// sqlite_db_corrupt: /data/data/.../viber_messages"), and the count of bytes Android's would have written is answered.
// SQLite's Android bindings say so of a database whose file is malformed (SQLiteDatabase.onCorruption: EVENT_DB_CORRUPT,
// 75004, with its path), and nothing else in Viber's log named the database whose corruption had Viber restart itself at
// every start (0.1.0.758): its error handler only counts it. Reading the events back (readEvents) still finds none, and
// getTagCode and getTagName know only the tags below. Everything else is the stub's, unchanged.
package android.util;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class EventLog {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public EventLog() {}

    /* The platform's tags an app's or the platform's code is known to write here, by number (system/core's event-log-tags,
       frameworks/base's EventLogTags): the rest are said by their number. */
    private static final int[] CODES = { 75000, 75001, 75002, 75003, 75004, 1397638484 };
    private static final String[] NAMES = { "sqlite_mem_alarm_current", "sqlite_mem_alarm_max", "sqlite_mem_alarm_alloc_attempt",
        "sqlite_mem_released", "sqlite_db_corrupt", "snet_event_log" };

    public static int getTagCode(java.lang.String name) {
        for (int k = 0; k < NAMES.length; k++) if (NAMES[k].equals(name)) return CODES[k];
        return -1;
    }
    public static java.lang.String getTagName(int tag) {
        for (int k = 0; k < CODES.length; k++) if (CODES[k] == tag) return NAMES[k];
        return null;
    }
    public static void readEvents(int[] p0, java.util.Collection p1) {}
    public static void readEventsOnWrapping(int[] p0, long p1, java.util.Collection p2) {}

    /* An event said, at most 200 a run: a loop of them would fill the log. */
    private static int sSaid;
    private static int said(int tag, String value, int bytes) {
        synchronized (EventLog.class) {
            if (sSaid >= 200) return bytes;
            if (++sSaid == 200) value += " (the last event said: more are not)";
        }
        String name = getTagName(tag);
        Log.i("EventLog", (name != null ? name : String.valueOf(tag)) + ": " + value);
        return bytes;
    }

    public static int writeEvent(int tag, float value) { return said(tag, String.valueOf(value), 9); }
    public static int writeEvent(int tag, int value) { return said(tag, String.valueOf(value), 9); }
    public static int writeEvent(int tag, long value) { return said(tag, String.valueOf(value), 13); }
    public static int writeEvent(int tag, java.lang.String value) {
        return said(tag, String.valueOf(value), 9 + (value == null ? 0 : value.length()));
    }
    public static int writeEvent(int tag, java.lang.Object... values) {
        StringBuilder b = new StringBuilder("[");
        if (values != null) for (int k = 0; k < values.length; k++) b.append(k == 0 ? "" : ",").append(values[k]);
        return said(tag, b.append(']').toString(), 4 + b.length());
    }

    public static final class Event {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static android.util.EventLog.Event fromBytes(byte[] p0) { return new Event(); }
        public void clearError() {}
        public byte[] getBytes() { return (byte[]) meglerProps.get("Bytes"); }
        public java.lang.Object getData() { return (java.lang.Object) meglerProps.get("Data"); }
        public java.lang.Exception getLastError() { return (java.lang.Exception) meglerProps.get("LastError"); }
        public int getProcessId() { return (meglerProps.get("ProcessId") instanceof Integer ? (Integer) meglerProps.get("ProcessId") : 0); }
        public int getTag() { return (meglerProps.get("Tag") instanceof Integer ? (Integer) meglerProps.get("Tag") : 0); }
        public int getThreadId() { return (meglerProps.get("ThreadId") instanceof Integer ? (Integer) meglerProps.get("ThreadId") : 0); }
        public long getTimeNanos() { return (meglerProps.get("TimeNanos") instanceof Long ? (Long) meglerProps.get("TimeNanos") : 0L); }
        public int getUid() { return (meglerProps.get("Uid") instanceof Integer ? (Integer) meglerProps.get("Uid") : 0); }
        public android.util.EventLog.Event withNewData(java.lang.Object p0) { return this; }
        protected Event() {}
    }
}
