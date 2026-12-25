package megler;

import android.app.Activity;
import android.content.Context;
import android.content.ContextWrapper;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayList;
import java.util.HashMap;

/** Requests for native UI and actions returned on the Android main thread. */
public final class UiActions {
    public static final int OPEN = 1, UPDATE = 2, CLOSE = 3;
    public static final int TOAST_OPEN = 4, TOAST_CLOSE = 5;
    public static final int APPBAR_OPEN = 6, APPBAR_UPDATE = 7, APPBAR_CLOSE = 8;
    public static final int WEBVIEW_OPEN = 9, WEBVIEW_UPDATE = 10, WEBVIEW_CLOSE = 11;
    public static final int SELECT = 1, DISMISS = 2, BACK = 3, FAILED = 4;

    public interface Listener {
        void onAction(int action, int value);
    }
    public interface TextListener extends Listener {
        void onText(String payload);
    }

    private static final class Entry {
        Listener listener;
        Activity owner;
        Runnable ownerStopped;
        boolean closing;
        int closeOperation;
    }

    private static final HashMap<Integer, Entry> listeners = new HashMap<>();
    private static Handler handler;
    private static int nextId = 1;
    private static android.graphics.Point appBarTouch;

    private UiActions() {}

    public static int open(String payload, Listener listener) {
        return open(payload, listener, null, null);
    }

    public static int open(String payload, Listener listener, Activity owner, Runnable ownerStopped) {
        return openRequest(OPEN, CLOSE, payload, listener, owner, ownerStopped);
    }

    public static int openToast(String payload, Listener listener) {
        return openRequest(TOAST_OPEN, TOAST_CLOSE, payload, listener, null, null);
    }

    public static int openAppBar(String payload, Listener listener, Activity owner, Runnable ownerStopped) {
        if (listener == null) throw new IllegalArgumentException("UI request requires listener");
        return openRequest(APPBAR_OPEN, APPBAR_CLOSE, payload, new TextListener() {
            public void onAction(int action, int value) {
                HeldTouch.clearNativeRelease();
                listener.onAction(action, value);
            }
            public void onText(String text) {
                HeldTouch.clearNativeRelease();
                final int value, x, y;
                try {
                    org.json.JSONObject data = new org.json.JSONObject(text);
                    value = data.getInt("value");
                    x = data.getInt("x");
                    y = data.getInt("y");
                    if (value < 0 || x < 0 || y < 0 || x >= Native.screenWidth() || y >= Native.screenHeight()
                            || data.getDouble("value") != value || data.getDouble("x") != x
                            || data.getDouble("y") != y) throw new org.json.JSONException("Invalid AppBar point");
                } catch (org.json.JSONException failure) {
                    android.util.Log.w("UiActions", "Invalid native AppBar action", failure);
                    listener.onAction(FAILED, 0);
                    return;
                }
                android.graphics.Point previous = appBarTouch;
                appBarTouch = new android.graphics.Point(x, y);
                try { listener.onAction(SELECT, value); }
                finally { appBarTouch = previous; }
            }
        }, owner, ownerStopped);
    }

    /** Called only after the AppBar listener has validated its action and current revision. */
    public static void noteAppBarTouch() {
        if (appBarTouch == null) return;
        HeldTouch.nativeRelease(appBarTouch.x, appBarTouch.y);
        android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native action touch point recorded");
    }

    public static boolean updateAppBar(int id, String payload) {
        if (payload == null) throw new IllegalArgumentException("UI update requires payload");
        Entry entry = listeners.get(id);
        return entry != null && !entry.closing && entry.closeOperation == APPBAR_CLOSE
                && Native.uiRequest(APPBAR_UPDATE, id, payload);
    }

    public static int openWebView(String payload, TextListener listener) {
        return openRequest(WEBVIEW_OPEN, WEBVIEW_CLOSE, payload, listener, null, null);
    }

    public static boolean updateWebView(int id, String payload) {
        if (payload == null) throw new IllegalArgumentException("UI update requires payload");
        Entry entry = listeners.get(id);
        return entry != null && !entry.closing && entry.closeOperation == WEBVIEW_CLOSE
                && Native.uiRequest(WEBVIEW_UPDATE, id, payload);
    }

    private static int openRequest(int operation, int closeOperation, String payload, Listener listener,
                                   Activity owner, Runnable ownerStopped) {
        if (payload == null || listener == null) throw new IllegalArgumentException("UI request requires payload and listener");
        if (operation != WEBVIEW_OPEN && !NativeUi.enabled()) return 0;
        int first = nextId;
        int id;
        do {
            id = nextId;
            nextId = nextId == Integer.MAX_VALUE ? 1 : nextId + 1;
            if (!listeners.containsKey(id)) break;
        } while (nextId != first);
        if (listeners.containsKey(id)) throw new IllegalStateException("UI request IDs exhausted");
        Entry entry = new Entry();
        entry.listener = listener;
        entry.owner = owner;
        entry.ownerStopped = ownerStopped;
        entry.closeOperation = closeOperation;
        listeners.put(id, entry);
        if (Native.uiRequest(operation, id, payload)) return id;
        listeners.remove(id);
        return 0;
    }

    public static boolean update(int id, String payload) {
        if (payload == null) throw new IllegalArgumentException("UI update requires payload");
        Entry entry = listeners.get(id);
        return entry != null && !entry.closing && entry.closeOperation == CLOSE
                && Native.uiRequest(UPDATE, id, payload);
    }

    public static void close(int id) {
        Entry entry = listeners.get(id);
        if (entry == null || entry.closing) return;
        entry.closing = true;
        entry.listener = null;
        entry.owner = null;
        entry.ownerStopped = null;
        sendClose(id, entry);
    }

    private static void sendClose(int id, Entry entry) {
        if (listeners.get(id) != entry) return;
        if (Native.uiRequest(entry.closeOperation, id, "")) {
            listeners.remove(id);
        } else {
            android.util.Log.w("UiActions", "Native UI close was not accepted; retrying: " + id);
            if (handler == null) handler = new Handler(Looper.getMainLooper());
            handler.postDelayed(() -> sendClose(id, entry), 100);
        }
    }

    public static Activity ownerOf(Context context) {
        while (context instanceof ContextWrapper) {
            if (context instanceof Activity) return (Activity) context;
            Context next = ((ContextWrapper) context).getBaseContext();
            if (next == context) break;
            context = next;
        }
        return null;
    }

    public static void ownerStopped(Activity owner) {
        if (owner == null) return;
        for (Entry entry : new ArrayList<>(listeners.values())) {
            if (!entry.closing && entry.owner == owner && entry.ownerStopped != null)
                entry.ownerStopped.run();
        }
    }

    static void deliver(int id, int action, int value) {
        Entry entry = listeners.get(id);
        if (entry == null || entry.closing) return;
        if (action < SELECT || action > FAILED) {
            android.util.Log.w("UiActions", "Invalid native UI action: " + action);
            return;
        }
        entry.listener.onAction(action, value);
    }

    static void deliverText(int id, String payload) {
        Entry entry = listeners.get(id);
        if (entry == null || entry.closing) return;
        if (payload == null || !(entry.listener instanceof TextListener)) {
            android.util.Log.w("UiActions", "Invalid native text action: " + id);
            entry.listener.onAction(FAILED, 0);
            return;
        }
        ((TextListener) entry.listener).onText(payload);
    }
}
