package megler;

public final class AppRunner {
    public static android.app.Activity current;
    public static final java.util.ArrayList<android.app.Activity> stack = new java.util.ArrayList<>();
    public static android.app.Activity top() { return current; }
    public static boolean isAbove(android.app.Activity next, android.app.Activity previous) {
        int a = stack.indexOf(next), b = stack.indexOf(previous);
        return a >= 0 && b >= 0 && a > b;
    }
    public static android.app.Application application() { return null; }
}
