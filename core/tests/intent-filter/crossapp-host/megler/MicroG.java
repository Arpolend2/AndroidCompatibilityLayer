package megler;

public final class MicroG {
    public static boolean queueMain;
    public static final java.util.ArrayList<Runnable> pending = new java.util.ArrayList<>();
    public static void onMain(Runnable runnable) {
        if (queueMain) pending.add(runnable); else runnable.run();
    }
    public static String bindKey(android.content.Intent intent) {
        return intent.getComponent() == null ? intent.getAction() : intent.getComponent().flattenToString();
    }
    public static final String SHARED = System.getProperty("acl.crossapp.results");
}
