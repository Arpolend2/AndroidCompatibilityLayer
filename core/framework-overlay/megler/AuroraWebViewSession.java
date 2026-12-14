package megler;

import android.util.Log;
import android.os.Handler;
import android.os.Looper;
import android.view.MotionEvent;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Android UI-thread endpoint for one browser. Its request ID is also the GPU scene control ID. */
public final class AuroraWebViewSession implements UiActions.TextListener {
    private static final Object bridgeLock = new Object();
    private static final Map<Integer, AuroraWebViewSession> bridgeSessions = new HashMap<>();
    private static Thread bridgeThread;

    private static final class JavaScriptInterfaceObject {
        final Object target;
        final Map<String, List<Method>> methods;

        JavaScriptInterfaceObject(Object target) {
            this.target = target;
            HashMap<String, List<Method>> found = new HashMap<>();
            Method[] declared = target.getClass().getMethods();
            ArrayList<Method> ordered = new ArrayList<>();
            Collections.addAll(ordered, declared);
            Collections.sort(ordered, new Comparator<Method>() {
                @Override public int compare(Method a, Method b) {
                    int byName = a.getName().compareTo(b.getName());
                    return byName != 0 ? byName : a.toGenericString().compareTo(b.toGenericString());
                }
            });
            for (Method method : ordered) {
                if (!Modifier.isPublic(method.getModifiers()) || Modifier.isStatic(method.getModifiers())
                        || method.isBridge() || method.isSynthetic()
                        || !method.isAnnotationPresent(JavascriptInterface.class)
                        || !supportedReturnType(method.getReturnType())) continue;
                boolean supported = true;
                for (Class<?> parameter : method.getParameterTypes())
                    if (!supportedValueType(parameter)) supported = false;
                if (!supported) continue;
                // Public annotated methods of anonymous/non-public app classes are valid Android interfaces too.
                method.setAccessible(true);
                List<Method> overloads = found.get(method.getName());
                if (overloads == null) {
                    overloads = new ArrayList<>();
                    found.put(method.getName(), overloads);
                }
                overloads.add(method);
            }
            HashMap<String, List<Method>> immutable = new HashMap<>();
            for (Map.Entry<String, List<Method>> entry : found.entrySet())
                immutable.put(entry.getKey(), Collections.unmodifiableList(entry.getValue()));
            methods = Collections.unmodifiableMap(immutable);
        }

        JSONArray methodNames() throws JSONException {
            ArrayList<String> names = new ArrayList<>(methods.keySet());
            Collections.sort(names);
            JSONArray result = new JSONArray();
            for (String name : names) result.put(name);
            return result;
        }
    }

    public interface Owner {
        AuroraWebViewSession auroraWebViewSession();
    }

    public interface Client {
        void pageStarted(String url);
        void pageFinished(String url, int httpStatus);
        void loadError(String url, int nativeCode);
        void progressChanged(int percent);
        void titleChanged(String title);
        void hostLost();
        default void editorState(JSONObject state) throws JSONException {}
        default void inputError(int generation) {}
        default boolean overrideNavigation(String url) { return false; }
        default boolean overrideNavigation(String url, boolean gesture, boolean redirect) {
            return overrideNavigation(url);
        }
        default void findResult(int ordinal, int count, boolean complete) {}
        default void downloadRequested(String url, String userAgent, String contentDisposition,
                                       String mimeType, long contentLength) {}
        default void webMessage(int port, String token, String data) {}
        default void webMessageListener(String name, String data, String origin, boolean mainFrame) {}
    }

    /** Native_uiRequest rejects JNI modified-UTF-8 payloads longer than MEGLER_UI_MAX_PAYLOAD_BYTES. */
    static final int MAX_COMMAND_BYTES = 1024 * 1024;

    private final Client client;
    private final Handler owner;
    private final String defaultUserAgent;
    private String userAgent;
    private final Map<String, JavaScriptInterfaceObject> javascriptInterfaces = new HashMap<>();
    private final LinkedHashMap<Integer, ValueCallback<String>> pending = new LinkedHashMap<>();
    private volatile int id;
    private int nextCallback = 1;
    private String url, title;
    private boolean back, forward;
    private boolean closedReported;

    public AuroraWebViewSession(Client client, String defaultUserAgent) {
        if (client == null) throw new IllegalArgumentException("WebView client required");
        if (defaultUserAgent == null || defaultUserAgent.isEmpty()) throw new IllegalArgumentException("Android User-Agent required");
        this.client = client;
        if (Looper.myLooper() == null) throw new IllegalStateException("WebView requires a Looper");
        owner = new Handler(Looper.myLooper());
        this.defaultUserAgent = userAgent = defaultUserAgent;
        id = UiActions.openWebView(put(new JSONObject(), "userAgent", defaultUserAgent).toString(), this);
        if (id == 0) throw new IllegalStateException("Native WebView host unavailable");
        synchronized (bridgeLock) {
            bridgeSessions.put(id, this);
            if (bridgeThread == null) {
                bridgeThread = new Thread(new Runnable() {
                    @Override public void run() { bridgeLoop(); }
                }, "AuroraWebViewBridge");
                bridgeThread.setDaemon(true);
                bridgeThread.start();
            }
        }
    }

    private static void bridgeLoop() {
        for (;;) {
            synchronized (bridgeLock) {
                if (bridgeSessions.isEmpty()) {
                    bridgeThread = null;
                    return;
                }
            }
            String call = Native.webViewWaitCall(250);
            if (call == null) continue;
            int newline = call.indexOf('\n');
            if (newline <= 0) {
                Log.w("AuroraWebView", "Invalid JavaScript interface request");
                continue;
            }
            final int callId;
            try {
                callId = Integer.parseInt(call.substring(0, newline));
                if (callId <= 0) throw new NumberFormatException();
            } catch (NumberFormatException e) {
                Log.w("AuroraWebView", "Invalid JavaScript interface request ID");
                continue;
            }
            String request = call.substring(newline + 1);
            String response = errorResult();
            try {
                JSONObject message = new JSONObject(request);
                AuroraWebViewSession session;
                synchronized (bridgeLock) {
                    session = bridgeSessions.get(message.getInt("sessionId"));
                }
                if (session != null) response = session.dispatchBridgeCall(message);
            } catch (JSONException e) {
                Log.w("AuroraWebView", "Invalid JavaScript interface request");
            }
            Native.webViewReplyCall(callId, response);
        }
    }

    private static boolean supportedValueType(Class<?> type) {
        return type == String.class || type == Boolean.TYPE || type == Boolean.class
                || type == Byte.TYPE || type == Byte.class || type == Short.TYPE || type == Short.class
                || type == Integer.TYPE || type == Integer.class || type == Long.TYPE || type == Long.class
                || type == Float.TYPE || type == Float.class || type == Double.TYPE || type == Double.class
                || type == Character.TYPE || type == Character.class;
    }

    private static boolean supportedReturnType(Class<?> type) {
        return type == Void.TYPE || supportedValueType(type);
    }

    private static Object convertArgument(Object value, Class<?> type) {
        if (value == JSONObject.NULL) {
            if (type.isPrimitive()) throw new IllegalArgumentException();
            return null;
        }
        if (type == String.class) {
            if (!(value instanceof String)) throw new IllegalArgumentException();
            return value;
        }
        if (type == Boolean.TYPE || type == Boolean.class) {
            if (!(value instanceof Boolean)) throw new IllegalArgumentException();
            return value;
        }
        if (type == Character.TYPE || type == Character.class) {
            if (!(value instanceof String) || ((String) value).length() != 1) throw new IllegalArgumentException();
            return ((String) value).charAt(0);
        }
        if (!(value instanceof Number)) throw new IllegalArgumentException();
        double number = ((Number) value).doubleValue();
        if (Double.isNaN(number) || Double.isInfinite(number)) throw new IllegalArgumentException();
        if (type == Byte.TYPE || type == Byte.class) {
            if (number != Math.rint(number) || number < Byte.MIN_VALUE || number > Byte.MAX_VALUE) throw new IllegalArgumentException();
            return (byte) number;
        }
        if (type == Short.TYPE || type == Short.class) {
            if (number != Math.rint(number) || number < Short.MIN_VALUE || number > Short.MAX_VALUE) throw new IllegalArgumentException();
            return (short) number;
        }
        if (type == Integer.TYPE || type == Integer.class) {
            if (number != Math.rint(number) || number < Integer.MIN_VALUE || number > Integer.MAX_VALUE) throw new IllegalArgumentException();
            return (int) number;
        }
        if (type == Long.TYPE || type == Long.class) {
            if (number != Math.rint(number) || Math.abs(number) > 9007199254740991d) throw new IllegalArgumentException();
            return (long) number;
        }
        if (type == Float.TYPE || type == Float.class) {
            float converted = (float) number;
            if (Float.isInfinite(converted) || Float.isNaN(converted)) throw new IllegalArgumentException();
            return converted;
        }
        if (type == Double.TYPE || type == Double.class) return number;
        throw new IllegalArgumentException();
    }

    private static String errorResult() {
        return "{\"ok\":false}";
    }

    private static String valueResult(Object value) {
        try {
            JSONObject result = new JSONObject().put("ok", true);
            result.put("value", value == null ? JSONObject.NULL : value);
            return result.toString();
        } catch (JSONException e) {
            return errorResult();
        }
    }

    String dispatchBridgeCall(JSONObject request) {
        String kind = request.optString("kind");
        if ("navigation".equals(kind)) return dispatchNavigation(request);
        if ("webMessage".equals(kind)) return dispatchWebMessage(request);
        if ("webMessageListener".equals(kind)) return dispatchWebMessageListener(request);
        return dispatchJavascriptInterface(request);
    }

    private String dispatchWebMessageListener(JSONObject request) {
        try {
            final int expected = request.getInt("sessionId");
            final String name = request.getString("name");
            final String data = request.isNull("data") ? null : request.getString("data");
            final String origin = request.getString("origin");
            final boolean mainFrame = request.optBoolean("mainFrame", true);
            if (id == 0 || id != expected || name.isEmpty()) return errorResult();
            boolean queued = owner.post(new Runnable() {
                @Override public void run() {
                    if (id == expected) client.webMessageListener(name, data, origin, mainFrame);
                }
            });
            return queued ? valueResult(null) : errorResult();
        } catch (JSONException error) {
            Log.w("AuroraWebView", "Native WebView: invalid page message");
            return errorResult();
        }
    }

    private String dispatchWebMessage(JSONObject request) {
        try {
            final int expected = request.getInt("sessionId");
            final int port = request.getInt("port");
            final String token = request.getString("token");
            final String data = request.isNull("data") ? null : request.getString("data");
            if (id == 0 || id != expected || port <= 0) return errorResult();
            boolean queued = owner.post(new Runnable() {
                @Override public void run() {
                    if (id == expected) client.webMessage(port, token, data);
                }
            });
            return queued ? valueResult(null) : errorResult();
        } catch (JSONException error) {
            Log.w("AuroraWebView", "Native WebView: invalid web message");
            return errorResult();
        }
    }

    private String dispatchNavigation(JSONObject request) {
        try {
            final int expected = request.getInt("sessionId");
            final String address = request.getString("url");
            final boolean gesture = request.optBoolean("gesture", false);
            final boolean redirect = request.optBoolean("redirect", false);
            if (id == 0 || id != expected) return errorResult();
            FutureTask<Boolean> callback = new FutureTask<>(new Callable<Boolean>() {
                @Override public Boolean call() {
                    if (id != expected) throw new IllegalStateException("WebView closed");
                    return client.overrideNavigation(address, gesture, redirect);
                }
            });
            if (Looper.myLooper() == owner.getLooper()) callback.run();
            else if (!owner.post(callback)) {
                Log.w("AuroraWebView", "Native WebView: navigation owner Looper stopped");
                return errorResult();
            }
            try {
                return valueResult(callback.get(4000, TimeUnit.MILLISECONDS));
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
                Log.w("AuroraWebView", "Native WebView: navigation callback interrupted");
            } catch (ExecutionException | TimeoutException error) {
                Log.w("AuroraWebView", "Native WebView: navigation callback failed or timed out");
            } finally {
                callback.cancel(false);
            }
        } catch (JSONException error) {
            Log.w("AuroraWebView", "Native WebView: invalid navigation callback");
        }
        return errorResult();
    }

    String dispatchJavascriptInterface(JSONObject request) {
        try {
            if (id == 0 || request.getInt("sessionId") != id) return errorResult();
            String name = request.getString("name");
            String methodName = request.getString("method");
            JSONArray args = request.getJSONArray("args");
            JavaScriptInterfaceObject bridge;
            synchronized (javascriptInterfaces) {
                bridge = javascriptInterfaces.get(name);
            }
            if (bridge == null) return errorResult();
            List<Method> candidates = bridge.methods.get(methodName);
            if (candidates == null) return errorResult();
            for (Method method : candidates) {
                Class<?>[] types = method.getParameterTypes();
                if (types.length != args.length()) continue;
                Object[] converted = new Object[types.length];
                try {
                    for (int i = 0; i < types.length; i++) converted[i] = convertArgument(args.get(i), types[i]);
                } catch (IllegalArgumentException e) {
                    continue;
                }
                Object result = method.invoke(bridge.target, converted);
                return valueResult(result);
            }
        } catch (JSONException | IllegalAccessException | InvocationTargetException e) {
            Log.w("AuroraWebView", "JavaScript interface invocation failed");
        }
        return errorResult();
    }

    public int id() { return id; }
    public String url() { return url; }
    public String title() { return title; }
    public boolean canGoBack() { return back; }
    public boolean canGoForward() { return forward; }

    private static JSONObject put(JSONObject object, String key, Object value) {
        if (value == null) throw new IllegalArgumentException(key + " must not be null");
        try {
            return object.put(key, value);
        } catch (JSONException e) {
            throw new IllegalArgumentException(key, e);
        }
    }

    private static JSONObject command(String action) { return put(new JSONObject(), "action", action); }

    static long modifiedUtf8Length(String value) {
        long length = 0;
        for (int i = 0; i < value.length(); ++i) {
            char c = value.charAt(i);
            length += c != 0 && c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
        }
        return length;
    }

    /** False when the command was not delivered; a lost host closes this browser and reports it asynchronously. */
    private boolean send(JSONObject command) {
        if (id == 0) {
            if (!closedReported) {
                closedReported = true;
                Log.w("AuroraWebView", "Native WebView: call ignored after the browser closed");
            }
            return false;
        }
        String payload = command.toString();
        if (modifiedUtf8Length(payload) > MAX_COMMAND_BYTES) {
            Log.w("AuroraWebView", "Native WebView: command too large");
            return false;
        }
        if (UiActions.updateWebView(id, payload)) return true;
        Log.w("AuroraWebView", "Native WebView: command rejected; browser session lost");
        close();
        owner.post(new Runnable() {
            @Override public void run() { client.hostLost(); }
        });
        return false;
    }

    public boolean post(Runnable task) { return owner.post(task); }

    public boolean loadUrl(String url) { return navigate(put(command("loadUrl"), "url", url)); }

    public void setCookie(String url, String value, ValueCallback<Boolean> callback) {
        AuroraWebViewProfile.setCookie(url, value, callback);
    }

    private int nextCallbackId() {
        do {
            int token = nextCallback;
            nextCallback = token == Integer.MAX_VALUE ? 1 : token + 1;
            if (!pending.containsKey(token)) return token;
        } while (true);
    }

    private boolean navigate(JSONObject request) {
        if (id != 0) AuroraWebViewProfile.awaitCookies();
        return send(request);
    }
    public boolean loadHtml(String html) { return navigate(put(command("loadHtml"), "html", html)); }
    /** Form fields are [name, value] string pairs submitted as application/x-www-form-urlencoded. */
    public boolean postUrl(String url, JSONArray fields) {
        return navigate(put(put(command("postUrl"), "url", url), "fields", fields));
    }
    public boolean registerWebMessagePort(int port, String token) {
        if (port <= 0 || token == null || token.isEmpty()) return false;
        return send(put(put(command("registerWebMessagePort"), "port", port), "token", token));
    }
    public boolean unregisterWebMessagePort(int port, String token) {
        if (port <= 0 || token == null || token.isEmpty()) return false;
        return send(put(put(command("unregisterWebMessagePort"), "port", port), "token", token));
    }
    public boolean postWebMessageToMainFrame(String data, String origin, JSONArray ports) {
        JSONObject request = put(put(command("postWebMessage"), "origin", origin), "ports", ports);
        try {
            request.put("data", data == null ? JSONObject.NULL : data);
            return send(request);
        } catch (JSONException error) {
            throw new IllegalArgumentException("Invalid WebMessage", error);
        }
    }
    public boolean postWebMessagePort(int port, String token, String data) {
        if (port <= 0 || token == null || token.isEmpty()) return false;
        JSONObject request = put(put(put(command("postWebMessagePort"), "port", port), "token", token),
                "data", data == null ? JSONObject.NULL : data);
        return send(request);
    }
    public boolean addWebMessageListener(String name, String[] rules) {
        if (name == null || name.isEmpty() || rules == null) return false;
        JSONArray list = new JSONArray();
        for (String rule : rules) list.put(rule);
        return send(put(put(command("addWebMessageListener"), "name", name), "rules", list));
    }
    public boolean removeWebMessageListener(String name) {
        if (name == null || name.isEmpty()) return false;
        return send(put(command("removeWebMessageListener"), "name", name));
    }
    public boolean replyWebMessageListener(String name, String data) {
        if (name == null || name.isEmpty()) return false;
        return send(put(put(command("replyWebMessageListener"), "name", name),
                "data", data == null ? JSONObject.NULL : data));
    }
    public boolean reload() { return navigate(command("reload")); }
    public boolean stopLoading() { return send(command("stop")); }
    public boolean pause() { return send(command("pause")); }
    public boolean resume() { return send(command("resume")); }
    public boolean clearCache() { return send(command("clearCache")); }
    public boolean input(JSONObject input) { return send(put(input, "action", "input")); }
    public boolean blur() { return input(put(new JSONObject(), "operation", "blur")); }
    public boolean keyboard(boolean visible) {
        return input(put(put(new JSONObject(), "operation", "keyboard"), "visible", visible));
    }
    public boolean find(String text, boolean forward, boolean next) {
        return send(put(put(put(command("find"), "text", text), "forward", forward), "next", next));
    }
    public boolean clearMatches() { return send(command("clearMatches")); }
    public boolean goBack() { return navigate(command("back")); }
    public boolean goForward() { return navigate(command("forward")); }
    public boolean addJavascriptInterface(Object object, String name) {
        if (object == null) return false;
        if (name == null || name.isEmpty()) {
            Log.w("AuroraWebView", "Native WebView: JavaScript interface without a name ignored");
            return false;
        }
        JavaScriptInterfaceObject bridge = new JavaScriptInterfaceObject(object);
        final JSONObject request;
        try {
            request = put(put(command("addJavascriptInterface"), "name", name), "methods", bridge.methodNames());
        } catch (JSONException error) {
            Log.w("AuroraWebView", "Native WebView: invalid JavaScript interface ignored");
            return false;
        }
        JavaScriptInterfaceObject previous;
        synchronized (javascriptInterfaces) {
            previous = javascriptInterfaces.put(name, bridge);
        }
        if (send(request)) return true;
        synchronized (javascriptInterfaces) {
            if (previous == null) javascriptInterfaces.remove(name);
            else javascriptInterfaces.put(name, previous);
        }
        return false;
    }

    public boolean removeJavascriptInterface(String name) {
        if (name == null || name.isEmpty()) return false;
        synchronized (javascriptInterfaces) {
            javascriptInterfaces.remove(name);
        }
        return send(put(command("removeJavascriptInterface"), "name", name));
    }
    public String userAgent() { return userAgent; }
    public boolean setUserAgent(String value) {
        String next = value == null || value.isEmpty() ? defaultUserAgent : value;
        if (!send(put(command("userAgent"), "value", next))) return false;
        userAgent = next;
        return true;
    }

    public boolean onGenericMotionEvent(MotionEvent event) {
        if (id == 0 || event.getActionMasked() != MotionEvent.ACTION_SCROLL ||
                !event.isFromSource(android.view.InputDevice.SOURCE_CLASS_POINTER)) return false;
        float vertical = event.getAxisValue(MotionEvent.AXIS_VSCROLL);
        float horizontal = event.getAxisValue(MotionEvent.AXIS_HSCROLL);
        if (horizontal == 0 && (event.getMetaState() & android.view.KeyEvent.META_SHIFT_ON) != 0) {
            horizontal = vertical;
            vertical = 0;
        }
        float x = event.getX(), y = event.getY();
        if (!Float.isFinite(x) || !Float.isFinite(y) || !Float.isFinite(vertical) ||
                !Float.isFinite(horizontal) || (vertical == 0 && horizontal == 0)) return false;
        JSONObject request = put(put(command("wheel"), "x", x), "y", y);
        return send(put(put(request, "vertical", vertical), "horizontal", horizontal));
    }

    public boolean onTouchEvent(MotionEvent event) {
        if (id == 0) return false;
        int index = event.getActionIndex(), start = index, end = index + 1;
        String phase;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: phase = "begin"; break;
            case MotionEvent.ACTION_POINTER_DOWN: phase = "press"; break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: phase = "release"; break;
            case MotionEvent.ACTION_MOVE: phase = "move"; start = 0; end = event.getPointerCount(); break;
            case MotionEvent.ACTION_CANCEL: phase = "cancel"; start = end = 0; break;
            default: return false;
        }
        JSONArray points = new JSONArray();
        for (int i = start; i < end; i++) {
            JSONObject point = put(new JSONObject(), "id", event.getPointerId(i));
            points.put(put(put(point, "x", event.getX(i)), "y", event.getY(i)));
        }
        return send(put(put(command("touch"), "phase", phase), "points", points));
    }

    /** The callback always runs once: with the result, or null when the script could not be evaluated. */
    public boolean evaluateJavaScript(String script, final ValueCallback<String> callback) {
        JSONObject request = put(command("evaluateJavaScript"), "script", script == null ? "" : script);
        boolean registered = callback != null && id != 0;
        int token = registered ? nextCallbackId() : 0;
        if (registered) pending.put(token, callback);
        if (send(put(request, "callbackId", token))) return true;
        // A lost host already completed every registered callback in close().
        if (registered && pending.remove(token) == null) return false;
        if (callback != null) owner.post(new Runnable() {
            @Override public void run() { callback.onReceiveValue(null); }
        });
        return false;
    }
    public void close() {
        if (id == 0) return;
        int oldId = id;
        id = 0;
        synchronized (bridgeLock) {
            bridgeSessions.remove(oldId);
        }
        synchronized (javascriptInterfaces) {
            javascriptInterfaces.clear();
        }
        UiActions.close(oldId);
        ArrayList<ValueCallback<String>> callbacks = new ArrayList<>(pending.values());
        pending.clear();
        for (ValueCallback<String> callback : callbacks) callback.onReceiveValue(null);
    }

    @Override public void onAction(int action, int value) {
        if (id == 0) return;
        if (action == UiActions.FAILED) {
            close();
            client.hostLost();
        } else Log.w("AuroraWebView", "Unexpected native WebView action");
    }

    @Override public void onText(String payload) {
        if (id == 0) return;
        try {
            JSONObject message = new JSONObject(payload);
            String type = message.getString("type");
            switch (type) {
                case "urlChanged":
                case "loadFinished":
                    url = message.getString("url");
                    back = message.getBoolean("back");
                    forward = message.getBoolean("forward");
                    if ("loadFinished".equals(type)) client.pageFinished(url, message.getInt("statusCode"));
                    break;
                case "loadStart":
                    url = message.getString("url");
                    client.pageStarted(url);
                    break;
                case "titleChanged":
                    title = message.getString("title");
                    client.titleChanged(title);
                    break;
                case "loadError": client.loadError(message.getString("url"), message.getInt("code")); break;
                case "editorState": client.editorState(message); break;
                case "inputError":
                    Log.w("AuroraWebView", "Native WebView: editor input rejected");
                    client.inputError(message.getInt("generation"));
                    break;
                case "findResult":
                    int count = message.getInt("count"), ordinal = message.getInt("ordinal");
                    if (count < 0 || ordinal < 0 || (count > 0 && ordinal >= count))
                        throw new JSONException("Invalid find result");
                    client.findResult(ordinal, count, message.getBoolean("complete"));
                    break;
                case "download":
                    client.downloadRequested(message.getString("url"), message.optString("userAgent", userAgent),
                            message.optString("contentDisposition", ""), message.optString("mimeType", ""),
                            message.optLong("contentLength", -1));
                    break;
                case "progress":
                    client.progressChanged((int) Math.round(100 * Math.max(0, Math.min(1, message.getDouble("progress")))));
                    break;
                case "javascriptResult":
                case "javascriptError":
                    String result = "javascriptResult".equals(type) ? message.getString("result") : null;
                    ValueCallback<String> callback = pending.remove(message.getInt("callbackId"));
                    if (callback != null) callback.onReceiveValue(result);
                    break;
                default: Log.w("AuroraWebView", "Unknown native WebView event");
            }
        } catch (JSONException e) {
            Log.w("AuroraWebView", "Invalid native WebView event");
            onAction(UiActions.FAILED, 0);
        }
    }
}
