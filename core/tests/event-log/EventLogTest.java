import android.util.EventLog;
import android.util.Log;

public final class EventLogTest {
    public static void main(String[] args) {
        String path = "/data/data/test/databases/example";
        int written = EventLog.writeEvent(75004, path);
        if (written != 9 + path.length() || !("EventLog: sqlite_db_corrupt: " + path).equals(Log.last))
            throw new AssertionError(Log.last);
        if (EventLog.getTagCode("sqlite_db_corrupt") != 75004 || EventLog.getTagCode("unknown") != -1)
            throw new AssertionError("incorrect tag lookup");
        EventLog.writeEvent(23, 12, "value");
        if (!"EventLog: 23: [12,value]".equals(Log.last))
            throw new AssertionError(Log.last);
        for (int i = 0; i < 205; i++) EventLog.writeEvent(23, 1);
        if (Log.calls != 200 || !Log.last.contains("last event"))
            throw new AssertionError("missing event throttling");
    }
}
