import android.util.TimeUtils;
import libcore.util.ZoneInfoDB;

public final class TimeUtilsTest {
    public static void main(String[] args) {
        for (String version : new String[] {"2018e", "2026a"}) {
            ZoneInfoDB.getInstance().version = version;
            if (!version.equals(TimeUtils.getTimeZoneDatabaseVersion()))
                throw new AssertionError("version must come from the active libcore database");
        }
    }
}
