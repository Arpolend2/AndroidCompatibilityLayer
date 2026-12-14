package megler;

public final class Native {
    public static final java.util.ArrayList<String> messages = new java.util.ArrayList<>();
    public static void log(int priority, String tag, String message) { messages.add(message); }
    public static int screenWidth() { return 1280; }
    public static int screenHeight() { return 720; }
    public static int displayRotation() { return 1; }
}
