package megler;

public final class Native {
    public static int warnings;
    public static float density() { return 1f; }
    public static void log(int priority, String tag, String message) { warnings++; }
}
