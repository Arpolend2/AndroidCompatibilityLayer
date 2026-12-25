package megler;

public final class AppRunner {
    public static void backgroundWorkChanged() {}
    public static android.app.Application application() { return null; }
    public static android.app.Activity top() { return null; }
    public static ClassLoader classLoader() { return AppRunner.class.getClassLoader(); }
    public static void startActivity(android.content.Context from, android.content.Intent intent, int request, android.os.Bundle options) {
        throw new UnsupportedOperationException("UI dispatch is not provided by this host fixture");
    }
}
