package megler;

final class ShortcutsNative {
    static long generation;
    static String[] entries = new String[0];
    static String queuedId;
    static boolean queued, taken;
    static int result;
    static void invalidate() { generation++; entries = new String[0]; if (queued) { queued = false; result = 3; } }
    static long revision() { return generation; }
    static void publish(long revision, String[] value) { if (revision == generation) entries = value.clone(); }
    static String[] take() { if (!queued || taken) return null; taken = true; return new String[] { "1", queuedId }; }
    static boolean valid(long request) { return request == 1 && queued; }
    static boolean claim(long request) { return valid(request) && taken; }
    static void finish(long request, int status) { if (valid(request)) { queued = false; result = status; } }
    static void enqueue(String id) { queuedId = id; queued = true; taken = false; result = 0; }
}
