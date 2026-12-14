package libcore.util;

public final class ZoneInfoDB {
    private static final TzData data = new TzData();

    public static TzData getInstance() { return data; }

    public static final class TzData {
        public String version;
        public String getVersion() { return version; }
    }
}
