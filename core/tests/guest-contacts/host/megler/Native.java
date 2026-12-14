package megler;

public final class Native {
    public static String packageName() { return "fixture.contacts"; }
    public static String dataDir() { return System.getProperty("contacts.data"); }
    public static long uptimeNanos() { return System.nanoTime(); }
    public static void log(int priority, String tag, String message) { System.out.println(tag + ": " + message); }
}
