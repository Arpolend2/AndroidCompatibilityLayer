import android.app.ActivityManager;
import android.os.Debug;
import android.os.Process;
import java.util.Map;
import megler.Native;

public final class MemoryInfoTest {
    private static void check(boolean ok, String label) {
        if (!ok) throw new AssertionError(label);
    }

    public static void main(String[] args) {
        Debug.MemoryInfo info = new Debug.MemoryInfo();
        info.otherPss = info.otherSharedDirty = 77;
        Debug.getMemoryInfo(info);
        check(info.dalvikPss > 0 && info.nativePss > 0, "missing measured heap category");
        check(info.getTotalPss() == 256 * 1024 && info.getTotalRss() == info.getTotalPss() &&
              info.getTotalSharedDirty() == 0, "RSS estimate or stale category");
        Map<String, String> summaries = info.getMemoryStats();
        check(summaries.size() == 9 && summaries.get("summary.java-heap").equals(Integer.toString(info.dalvikPss)) &&
              "262144".equals(summaries.get("summary.total-pss")) && info.getMemoryStat("unknown") == null,
              "incorrect memory summary keys");
        int pid = Process.myPid();
        check(!Debug.getMemoryInfo(pid + 1, info) && info.getTotalPss() == 256 * 1024,
              "foreign PID exposed memory or modified the output");
        Debug.MemoryInfo[] processes = new ActivityManager().getProcessMemoryInfo(new int[] { pid + 1, pid });
        check(processes[0].getTotalPss() == 0 && processes[1].getTotalPss() == 256 * 1024,
              "ActivityManager did not limit measurement to the caller");
        Native.bytes = 0;
        Debug.getMemoryInfo(info);
        check(info.nativePss == 0 && info.getTotalPss() == info.dalvikPss && info.dalvikPss > 0,
              "unavailable native sample hid the Java heap");
    }
}
