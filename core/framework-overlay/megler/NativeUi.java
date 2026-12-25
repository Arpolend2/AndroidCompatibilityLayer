package megler;

/**
 * Whether the app's UI is replaced by native Aurora elements (the manager's settings, megler_set_native_ui): native control
 * drawing, menus, dialogs, toasts, app bars and text overlays. Off, those keep Android's own path;
 * mapped theme icons and android.webkit use Aurora's system resources either way. Read once: the shell sets it
 * before the app starts and it holds for the process.
 */
public final class NativeUi {
    private NativeUi() {}
    private static volatile int sState;

    public static boolean enabled() {
        int state = sState;
        if (state == 0) {
            boolean value = true;
            try { value = Native.nativeUiEnabled(); }
            catch (LinkageError ignored) {} // no native method (host tests, older shells): the native default
            sState = state = value ? 1 : 2;
            android.util.Log.i("AuroraStyle", value ? "ACL native-ui: Aurora elements and Aurora WebView"
                    : "ACL native-ui: off, Android elements and Aurora WebView");
        }
        return state == 1;
    }

    /** For tests: forget the cached answer. */
    static void reset() { sState = 0; }
}
