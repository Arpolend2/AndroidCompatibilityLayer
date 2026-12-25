package megler;

public final class Native {
    public static int calls, operation, id, flags, max, progress, importance, visibility;
    public static boolean indeterminate, silent, classifiedUnavailable, visibleUnavailable, invalidateUnavailable;
    public static int legacyCalls, warnings, coverInvalidations, invalidatedId;
    public static String invalidatedTag;
    public static String tag, title, body;
    public static final java.util.Set<String> active = new java.util.HashSet<>();
    public static final java.util.Set<String> tracked = new java.util.HashSet<>();
    public static final java.util.List<String> logMessages = new java.util.ArrayList<>();
    public static String packageName() { return "org.example.app"; }
    public static String dataDir() { return System.getProperty("java.io.tmpdir"); }
    public static boolean installActivityBegin() { return true; }
    public static boolean notificationTracked(String tag, int id, String title, String text,
                                               int flags, int max, int progress, boolean indeterminate) {
        String key = (tag == null ? "null:" : "tag:" + tag + ":") + id;
        if ((flags & (2 | 32 | 64)) != 0 || max > 0 || indeterminate) tracked.add(key);
        else tracked.remove(key);
        return true;
    }
    public static int[] battery() { return new int[8]; }
    public static String batteryTechnology() { return ""; }
    public static void log(int priority, String tag, String message) {
        if (priority >= 5) warnings++;
        logMessages.add(message);
    }
    public static boolean notification(int op, String t, int i, String summary, String text) {
        if (op == 4) {
            coverInvalidations++;
            invalidatedTag = t;
            invalidatedId = i;
            return !invalidateUnavailable;
        }
        calls++;
        operation = op;
        id = i;
        tag = t;
        title = summary;
        body = text;
        String key = (t == null ? "null:" : "tag:" + t + ":") + i;
        if (op == 1) active.add(key);
        else if (op == 2) { active.remove(key); tracked.remove(key); }
        else if (op == 3) { active.clear(); tracked.clear(); }
        return true;
    }
    public static boolean notificationClassified(String t, int i, String summary, String text,
                                                 int f, int m, int p, boolean ind, int imp, boolean quiet) {
        if (classifiedUnavailable) throw new UnsatisfiedLinkError("old runtime");
        flags = f;
        max = m;
        progress = p;
        indeterminate = ind;
        importance = imp;
        silent = quiet;
        return notification(1, t, i, summary, text);
    }
    public static boolean notificationVisible(String t, int i, String summary, String text,
                                             int f, int m, int p, boolean ind, int imp, boolean quiet, int vis) {
        if (visibleUnavailable) throw new UnsatisfiedLinkError("old runtime");
        visibility = vis;
        return notificationClassified(t, i, summary, text, f, m, p, ind, imp, quiet);
    }
    public static boolean notificationDetailed(String t, int i, String summary, String text,
                                               int f, int m, int p, boolean ind) {
        legacyCalls++;
        return notification(1, t, i, summary, text);
    }
}
