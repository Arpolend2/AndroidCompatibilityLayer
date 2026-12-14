package megler;

public final class Native {
    static boolean accept = true;
    static boolean nativeUi = true;
    public static boolean nativeUiEnabled() { return nativeUi; }
    static int operation, id, calls;
    static String payload;
    public static String webViewWaitCall(int timeoutMs) {
        try { Thread.sleep(timeoutMs); }
        catch (InterruptedException failure) { Thread.currentThread().interrupt(); }
        return null;
    }
    public static void webViewReplyCall(int id, String reply) {}
    static boolean cookieSuccess = true;
    public static String webViewProfileRequest(String request) {
        return "{\"ok\":true,\"value\":" + cookieSuccess + "}";
    }
    public static int screenWidth() { return 800; }
    public static int screenHeight() { return 300; }
    public static boolean uiRequest(int op, int requestId, String data) {
        operation = op;
        id = requestId;
        payload = data;
        calls++;
        return accept;
    }
}
