package android.webkit;

import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Picture;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.net.http.SslCertificate;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.print.PrintDocumentAdapter;
import android.util.Log;
import android.view.DragEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewStructure;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import java.io.BufferedWriter;
import java.io.File;
import java.io.UnsupportedEncodingException;
import java.net.URLDecoder;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.Executor;
import megler.AuroraWebViewSession;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Android adapter for one GPU browser in Aurora's shared profile. */
@SuppressWarnings("deprecation")
final class AuroraWebViewProvider implements WebViewProvider, AuroraWebViewSession.Owner,
        AuroraWebViewSession.Client, WebViewProvider.ViewDelegate, WebViewProvider.ScrollDelegate {
    private WebView view;
    private WebView.PrivateAccess access;
    private WebViewClient client = new WebViewClient();
    private WebChromeClient chrome;
    private DownloadListener downloadListener;
    private AuroraWebViewSession session;
    private AuroraWebSettings settings;
    private final int density;
    private int progress = 100;
    private int contentWidth, contentHeight;
    private int rendererPriority = WebView.RENDERER_PRIORITY_IMPORTANT;
    private boolean paused;
    private boolean attached;
    private boolean windowVisible = true, viewVisible = true, rendering = true;
    private float lastTouchX, lastTouchY;
    private AuroraWebViewInputConnection inputConnection;
    private WebView.FindListener findListener;
    private String findText = "";
    private WebView.HitTestResult hitTestResult = new WebView.HitTestResult();
    private WebView.PictureListener pictureListener;
    private final Map<Integer, AuroraPort> webMessagePorts = new HashMap<>();
    private final Map<String, String[]> messageListenerRules = new HashMap<>();
    private final Map<String, java.lang.reflect.InvocationHandler> messageListeners = new HashMap<>();
    private int nextPort = 1;

    private static final Set<String> reported = Collections.synchronizedSet(new HashSet<String>());
    private static final Map<String, String[]> httpAuth = Collections.synchronizedMap(new HashMap<String, String[]>());

    private final class AuroraPort extends WebMessagePort {
        final int id;
        final String token = UUID.randomUUID().toString();
        final ArrayList<String> queued = new ArrayList<>();
        AuroraPort peer;
        WebMessageCallback callback;
        Handler callbackHandler;
        boolean transferred;
        boolean closed;

        AuroraPort(int id) { this.id = id; }

        @Override public void postMessage(WebMessage message) {
            if (closed || transferred) throw new IllegalStateException("WebMessagePort is closed or transferred");
            if (message == null) { ignored("null WebMessage"); return; }
            WebMessagePort[] transferredPorts = message.getPorts();
            if (transferredPorts != null && transferredPorts.length != 0) {
                ignored("nested WebMessagePort transfer");
                return;
            }
            if (peer == null || peer.closed) return;
            if (peer.transferred) session.postWebMessagePort(peer.id, peer.token, message.getData());
            else peer.deliver(message.getData());
        }

        @Override public void close() {
            if (closed) return;
            closed = true;
            webMessagePorts.remove(id);
            if (transferred && session != null && session.id() != 0)
                session.unregisterWebMessagePort(id, token);
            queued.clear();
        }

        @Override public void setWebMessageCallback(WebMessageCallback value) {
            setWebMessageCallback(value, value == null ? null : new Handler(Looper.getMainLooper()));
        }

        @Override public void setWebMessageCallback(WebMessageCallback value, Handler handler) {
            if (closed || transferred) { ignored("WebMessage callback on closed or transferred port"); return; }
            ArrayList<String> pending;
            synchronized (this) {
                callback = value;
                callbackHandler = value == null ? null
                        : (handler != null ? handler : new Handler(Looper.getMainLooper()));
                pending = new ArrayList<>(queued);
                queued.clear();
            }
            for (String item : pending) deliver(item);
        }

        boolean transferToPage() {
            if (closed || transferred || session == null || session.id() == 0) return false;
            if (!session.registerWebMessagePort(id, token)) return false;
            transferred = true;
            return true;
        }

        boolean belongsTo(AuroraWebViewProvider provider) { return AuroraWebViewProvider.this == provider; }

        void deliver(final String data) {
            final WebMessageCallback receiver;
            final Handler target;
            synchronized (this) {
                if (closed) return;
                receiver = callback;
                target = callbackHandler;
                if (receiver == null) {
                    queued.add(data);
                    return;
                }
            }
            Runnable delivery = new Runnable() {
                @Override public void run() {
                    synchronized (AuroraPort.this) {
                        if (closed || callback != receiver) return;
                    }
                    receiver.onMessage(AuroraPort.this, new WebMessage(data));
                }
            };
            if (target == null) Log.w("WebView", "Native WebView: WebMessage callback Looper has stopped");
            else if (Looper.myLooper() == target.getLooper()) delivery.run();
            else if (!target.post(delivery)) Log.w("WebView", "Native WebView: WebMessage callback Looper has stopped");
        }
    }

    AuroraWebViewProvider(WebView view, WebView.PrivateAccess access) {
        this.view = view;
        this.access = access;
        this.density = view.getResources().getDisplayMetrics().densityDpi;
    }

    @Override public void init(Map<String, Object> interfaces, boolean privateBrowsing) {
        if (view == null || session != null) throw new IllegalStateException("WebView already initialized or destroyed");
        if (privateBrowsing) ignored("private browsing uses the shared system profile");
        session = new AuroraWebViewSession(this, AuroraWebSettings.defaultUserAgent());
        settings = new AuroraWebSettings(session);
        view.setWillNotDraw(false);
        view.setFocusable(true);
        view.setFocusableInTouchMode(true);
        if (interfaces != null)
            for (Map.Entry<String, Object> entry : interfaces.entrySet())
                session.addJavascriptInterface(entry.getValue(), entry.getKey());
        updateRendering();
    }

    @Override public AuroraWebViewSession auroraWebViewSession() { return session; }
    @Override public ViewDelegate getViewDelegate() { return this; }
    @Override public ScrollDelegate getScrollDelegate() { return this; }

    @Override public void destroy() {
        releaseInput();
        for (AuroraPort port : new ArrayList<>(webMessagePorts.values())) port.close();
        webMessagePorts.clear();
        messageListenerRules.clear();
        messageListeners.clear();
        view = null;
        access = null;
        client = null;
        chrome = null;
        findListener = null;
        if (session != null) session.close();
    }

    @Override public WebViewClient getWebViewClient() { return client; }
    @Override public void setWebViewClient(WebViewClient value) { client = value != null ? value : new WebViewClient(); }
    @Override public WebChromeClient getWebChromeClient() { return chrome; }
    @Override public void setWebChromeClient(WebChromeClient value) { chrome = value; }
    @Override public void pageStarted(String url) {
        progress = 0;
        if (view != null) client.onPageStarted(view, url, null);
    }
    @Override public void pageFinished(String url, int httpStatus) {
        progress = 100;
        if (view != null && httpStatus >= 400 && httpStatus <= 599) {
            WebResourceResponse response = new WebResourceResponse(null, null, httpStatus,
                    "HTTP " + httpStatus, null, null);
            client.onReceivedHttpError(view, document(url), response);
        }
        // An application can replace its client or destroy this view from the HTTP callback.
        if (view != null) {
            client.onPageFinished(view, url);
            if (session != null && session.id() != 0) {
                session.evaluateJavaScript("Math.max(document.documentElement.scrollWidth,document.body?document.body.scrollWidth:0)+','+Math.max(document.documentElement.scrollHeight,document.body?document.body.scrollHeight:0)",
                        value -> updateContentSize(value));
            }
        }
    }
    @Override public void progressChanged(int value) {
        progress = value;
        if (view != null && chrome != null) chrome.onProgressChanged(view, value);
    }
    @Override public void titleChanged(String value) {
        if (view != null && chrome != null) chrome.onReceivedTitle(view, value);
    }
    @Override public boolean overrideNavigation(String url, boolean gesture, boolean redirect) {
        // Like Chromium's provider, call the request overload; its default delegates to the String one.
        if (view == null) return false;
        boolean result = client.shouldOverrideUrlLoading(view, document(url, gesture, redirect));
        Log.i("WebView", "Native WebView: diag shouldOverrideUrlLoading " + client.getClass().getName()
                + " returned " + result);
        return result;
    }
    @Override public void findResult(int ordinal, int count, boolean complete) {
        if (view != null && findListener != null) findListener.onFindResultReceived(ordinal, count, complete);
    }
    private static WebResourceRequest document(String url) { return document(url, false, false); }
    private static WebResourceRequest document(String url, final boolean gesture, final boolean redirect) {
        final Uri uri = Uri.parse(url);
        return new WebResourceRequest() {
            public Uri getUrl() { return uri; }
            public boolean isForMainFrame() { return true; }
            public boolean isRedirect() { return redirect; }
            public boolean hasGesture() { return gesture; }
            public String getMethod() { return "GET"; }
            public Map<String, String> getRequestHeaders() { return Collections.emptyMap(); }
        };
    }
    private static int androidError(int code) {
        switch (code) {
            case -6: return WebViewClient.ERROR_FILE_NOT_FOUND;
            case -7: case -118: return WebViewClient.ERROR_TIMEOUT;
            case -105: case -137: return WebViewClient.ERROR_HOST_LOOKUP;
            case -100: case -101: case -102: case -103: case -104: case -106: case -109:
                return WebViewClient.ERROR_CONNECT;
            case -107: case -113: return WebViewClient.ERROR_FAILED_SSL_HANDSHAKE;
            case -300: return WebViewClient.ERROR_BAD_URL;
            case -301: case -302: return WebViewClient.ERROR_UNSUPPORTED_SCHEME;
            case -310: return WebViewClient.ERROR_REDIRECT_LOOP;
            default: return WebViewClient.ERROR_UNKNOWN;
        }
    }
    @Override public void loadError(String url, final int code) {
        if (code == -3) return;
        if (view != null) client.onReceivedError(view, document(url), new WebResourceError() {
            public int getErrorCode() { return androidError(code); }
            public CharSequence getDescription() { return "Aurora WebView: network error " + code; }
        });
    }
    @Override public void hostLost() {
        if (inputConnection != null) {
            inputConnection.invalidate();
            inputConnection = null;
        }
        if (view != null) {
            megler.InputMethods.nativeWebViewKeyboardChanged(view, false);
            view.invalidate();
            Log.e("WebView", "Native WebView: browser session lost");
            // Host/GPU/transport rejection is not evidence that the renderer crashed.
            client.onReceivedError(view, WebViewClient.ERROR_UNKNOWN, "Native WebView unavailable", getUrl());
        }
    }
    @Override public void editorState(JSONObject state) throws JSONException {
        if (view == null) return;
        boolean editable = state.getBoolean("editable");
        int generation = state.getInt("generation");
        if (editable && generation <= 0) throw new JSONException("Invalid native editor generation");
        if (!editable) {
            if (inputConnection != null) inputConnection.invalidate();
            inputConnection = null;
        } else {
            if (!rendering || (!view.hasFocus() && !view.requestFocus())) {
                session.blur();
                return;
            }
            if (inputConnection == null || inputConnection.generation != generation) {
                if (inputConnection != null) inputConnection.invalidate();
                inputConnection = new AuroraWebViewInputConnection(view, session, generation);
                Log.i("WebView", "Native WebView: native IME editor connected");
            }
            inputConnection.update(state);
        }
        megler.InputMethods.nativeWebViewKeyboardChanged(view, editable);
    }
    @Override public void inputError(int generation) {
        if (inputConnection == null || (generation != 0 && inputConnection.generation != generation)) return;
        inputConnection.invalidate();
        inputConnection = null;
        if (view != null) megler.InputMethods.nativeWebViewKeyboardChanged(view, false);
    }

    private void releaseInput() {
        if (inputConnection != null) {
            inputConnection.closeConnection();
            inputConnection = null;
        }
        if (view != null) megler.InputMethods.nativeWebViewKeyboardChanged(view, false);
        if (session != null && session.id() != 0 && !session.blur())
            Log.w("WebView", "Native WebView: focus release could not be delivered");
    }

    private void ignored(String feature) {
        synchronized (reported) {
            if (reported.add(feature))
                Log.w("WebView", "Native WebView: unsupported API ignored: " + feature);
        }
    }

    private void updateContentSize(String value) {
        if (value == null) return;
        try {
            String decoded = (String) new org.json.JSONTokener(value).nextValue();
            String[] dimensions = decoded.split(",", -1);
            if (dimensions.length != 2) throw new NumberFormatException();
            contentWidth = Math.max(0, Integer.parseInt(dimensions[0]));
            contentHeight = Math.max(0, Integer.parseInt(dimensions[1]));
        } catch (org.json.JSONException | ClassCastException | NumberFormatException error) {
            Log.w("WebView", "Native WebView: invalid document dimensions");
        }
    }

    private void updateHitTest(float x, float y) {
        if (session == null || session.id() == 0) return;
        String script = "(function(){var e=document.elementFromPoint(" + x + "," + y + ");"
                + "if(!e)return JSON.stringify({type:0});"
                + "var a=e.closest?e.closest('a'):null,img=e.tagName==='IMG'?e:(e.querySelector?e.querySelector('img'):null);"
                + "var type=0;if(a&&img)type=8;else if(a)type=7;else if(img)type=5;"
                + "else if(e.isContentEditable||/^(INPUT|TEXTAREA|SELECT)$/.test(e.tagName))type=9;"
                + "else if(e.href&&/^mailto:/i.test(e.href))type=4;else if(e.href&&/^tel:/i.test(e.href))type=2;"
                + "else if(e.href&&/^geo:/i.test(e.href))type=3;"
                + "return JSON.stringify({type:type,extra:a?a.href:(img?img.src:''),url:a?a.href:'',"
                + "title:a?a.textContent:(img?(img.alt||img.title):''),src:img?img.src:''});})()";
        session.evaluateJavaScript(script, value -> {
            if (value == null) return;
            try {
                String json = (String) new org.json.JSONTokener(value).nextValue();
                JSONObject result = new JSONObject(json);
                hitTestResult.setType(result.getInt("type"));
                hitTestResult.setExtra(result.optString("extra", ""));
            } catch (org.json.JSONException | ClassCastException error) {
                Log.w("WebView", "Native WebView: hit test result unavailable");
            }
        });
    }

    private static String quote(String value) {
        String encoded = new org.json.JSONArray().put(value == null ? "" : value).toString();
        return encoded.substring(1, encoded.length() - 1);
    }

    private void updateRendering() {
        boolean active = !paused && attached && windowVisible && viewVisible;
        if (session == null || session.id() == 0 || rendering == active) return;
        if (active) session.resume();
        else {
            releaseInput();
            session.pause();
        }
        rendering = active;
    }

    @Override public void loadUrl(String url) {
        if (url == null) { ignored("null URL"); return; }
        if (url.regionMatches(true, 0, "javascript:", 0, 11)) {
            try {
                session.evaluateJavaScript(URLDecoder.decode(url.substring(11).replace("+", "%2B"), "UTF-8"), null);
            } catch (IllegalArgumentException | UnsupportedEncodingException error) {
                ignored("invalid javascript URL");
            }
            return;
        }
        session.loadUrl(url);
    }
    @Override public void loadUrl(String url, Map<String, String> headers) {
        if (headers != null && !headers.isEmpty()) ignored("request headers");
        loadUrl(url);
    }
    @Override public void loadData(String data, String mime, String encoding) {
        if (mime != null && !mime.isEmpty() && !"text/html".equalsIgnoreCase(mime))
            ignored("loadData MIME type; using text/html");
        session.loadUrl("data:text/html" + ("base64".equalsIgnoreCase(encoding) ? ";base64," : ",")
                + (data == null ? "" : data));
    }
    @Override public void loadDataWithBaseURL(String base, String data, String mime, String encoding, String history) {
        if (base != null && base.regionMatches(true, 0, "data:", 0, 5)) {
            loadData(data, mime, encoding);
            return;
        }
        String html = data == null ? "" : data;
        if (base != null && (base.startsWith("http://") || base.startsWith("https://"))) {
            ignored("base URL origin; relative URLs use the supplied base only");
            String escaped = base.replace("&", "&amp;").replace("\"", "&quot;").replace("<", "&lt;").replace(">", "&gt;");
            java.util.regex.Matcher head = java.util.regex.Pattern.compile("(?is)<head(?:\\s[^>]*)?>").matcher(html);
            if (head.find()) html = html.substring(0, head.end()) + "<base href=\"" + escaped + "\">" + html.substring(head.end());
            else html = "<head><base href=\"" + escaped + "\"></head>" + html;
        }
        if (history != null && !history.isEmpty() && !"about:blank".equals(history))
            ignored("history URL");
        if (mime != null && !mime.isEmpty() && !"text/html".equalsIgnoreCase(mime))
            ignored("loadDataWithBaseURL MIME type; using text/html");
        session.loadHtml(html);
    }
    @Override public void evaluateJavaScript(String script, ValueCallback<String> result) { session.evaluateJavaScript(script, result); }
    @Override public void stopLoading() { session.stopLoading(); }
    @Override public void reload() { session.reload(); }
    @Override public void goBack() { session.goBack(); }
    @Override public void goForward() { session.goForward(); }
    @Override public boolean canGoBack() { return session.canGoBack(); }
    @Override public boolean canGoForward() { return session.canGoForward(); }
    @Override public boolean canGoBackOrForward(int steps) {
        if (steps == 0) return true;
        return steps == -1 ? canGoBack() : steps == 1 && canGoForward();
    }
    @Override public void goBackOrForward(int steps) {
        if (steps == -1) goBack();
        else if (steps == 1) goForward();
        else if (steps != 0) session.evaluateJavaScript("history.go(" + steps + ")", null);
    }
    @Override public String getUrl() { return session.url(); }
    @Override public String getTitle() { return session.title(); }
    @Override public int getProgress() { return progress; }
    @Override public boolean isPrivateBrowsingEnabled() { return false; }
    @Override public void clearView() { loadUrl("about:blank"); }

    // The Android view owns layout, focus, clipping and hit testing; the scene owns the pixels.
    @Override public boolean setFrame(int l, int t, int r, int b) { return access.super_setFrame(l, t, r, b); }
    @Override public void setLayoutParams(ViewGroup.LayoutParams params) { access.super_setLayoutParams(params); }
    @Override public boolean requestFocus(int dir, Rect rect) { return access.super_requestFocus(dir, rect); }
    @Override public boolean dispatchKeyEvent(KeyEvent event) { return access.super_dispatchKeyEvent(event); }
    @Override public boolean onGenericMotionEvent(MotionEvent event) {
        return (session != null && session.onGenericMotionEvent(event)) || access.super_onGenericMotionEvent(event);
    }
    @Override public boolean onHoverEvent(MotionEvent event) { return access.super_onHoverEvent(event); }
    @Override public boolean performLongClick() { return access.super_performLongClick(); }
    @Override public boolean performAccessibilityAction(int action, Bundle args) { return access.super_performAccessibilityAction(action, args); }
    @Override public void onDrawVerticalScrollBar(Canvas c, Drawable bar, int l, int t, int r, int b) {
        access.super_onDrawVerticalScrollBar(c, bar, l, t, r, b);
    }
    @Override public void computeScroll() { access.super_computeScroll(); }
    @Override public int computeHorizontalScrollRange() { return view.getWidth(); }
    @Override public int computeVerticalScrollRange() { return view.getHeight(); }
    @Override public int computeVerticalScrollExtent() { return view.getHeight(); }
    @Override public int computeHorizontalScrollOffset() { return view.getScrollX(); }
    @Override public int computeVerticalScrollOffset() { return view.getScrollY(); }
    @Override public Handler getHandler(Handler original) { return original; }
    @Override public View findFocus(View original) { return original; }
    @Override public boolean onTouchEvent(MotionEvent event) {
        if (view != null && event.getActionMasked() == MotionEvent.ACTION_DOWN) {
            view.requestFocus();
            lastTouchX = event.getX();
            lastTouchY = event.getY();
            updateHitTest(lastTouchX, lastTouchY);
        }
        return session != null && session.onTouchEvent(event);
    }
    @Override public boolean shouldDelayChildPressedState() { return false; }
    @Override public boolean onDragEvent(DragEvent event) { return false; }
    @Override public boolean onKeyMultiple(int key, int count, KeyEvent event) { return false; }
    @Override public boolean onKeyDown(int key, KeyEvent event) {
        return inputConnection != null && inputConnection.sendKeyEvent(event);
    }
    @Override public boolean onKeyUp(int key, KeyEvent event) {
        return inputConnection != null && inputConnection.sendKeyEvent(event);
    }
    @Override public boolean onTrackballEvent(MotionEvent event) { return false; }
    @Override public boolean requestChildRectangleOnScreen(View child, Rect rect, boolean immediate) { return false; }
    @Override public boolean onCheckIsTextEditor() { return inputConnection != null && inputConnection.active(); }
    @Override public InputConnection onCreateInputConnection(EditorInfo attrs) {
        if (!onCheckIsTextEditor()) return null;
        inputConnection.describe(attrs);
        return inputConnection;
    }
    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() { return null; }
    @Override public void onProvideVirtualStructure(ViewStructure structure) {}
    @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {}
    @Override public void onInitializeAccessibilityEvent(AccessibilityEvent event) {}
    @Override public void setOverScrollMode(int mode) {}
    @Override public void setScrollBarStyle(int style) {}
    @Override public void onOverScrolled(int x, int y, boolean cx, boolean cy) {}
    @Override public void onWindowVisibilityChanged(int visibility) {
        windowVisible = visibility == View.VISIBLE;
        updateRendering();
    }
    @Override public void onDraw(Canvas canvas) {} // WebView.onDraw emits the scene marker itself.
    @Override public void onConfigurationChanged(Configuration config) {}
    @Override public void onAttachedToWindow() { attached = true; updateRendering(); }
    @Override public void onDetachedFromWindow() { attached = false; updateRendering(); }
    @Override public void onVisibilityChanged(View changed, int visibility) {
        viewVisible = visibility == View.VISIBLE && view != null && view.getVisibility() == View.VISIBLE;
        updateRendering();
    }
    @Override public void onWindowFocusChanged(boolean focus) { if (!focus) releaseInput(); }
    @Override public void onFocusChanged(boolean focus, int dir, Rect rect) { if (!focus) releaseInput(); }
    @Override public void onSizeChanged(int w, int h, int ow, int oh) {}
    @Override public void onScrollChanged(int x, int y, int ox, int oy) {}
    @Override public void onMeasure(int width, int height) {}
    @Override public void setLayerType(int type, Paint paint) {}
    @Override public void preDispatchDraw(Canvas canvas) {}
    @Override public void onStartTemporaryDetach() { onDetachedFromWindow(); }
    @Override public void onFinishTemporaryDetach() { onAttachedToWindow(); }
    @Override public void onActivityResult(int request, int result, Intent data) {}

    @Override public WebSettings getSettings() { return settings; }
    @Override public void addJavascriptInterface(Object obj, String name) {
        if (session != null) session.addJavascriptInterface(obj, name);
        else ignored("JavaScript interface before initialization");
    }
    @Override public void removeJavascriptInterface(String name) {
        if (session != null) session.removeJavascriptInterface(name);
    }
    @Override public void postUrl(String url, byte[] data) {
        try {
            String body = StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
                    .onUnmappableCharacter(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(data == null ? new byte[0] : data)).toString();
            org.json.JSONArray fields = new org.json.JSONArray();
            if (!body.isEmpty()) {
                for (String item : body.split("&", -1)) {
                    int equals = item.indexOf('=');
                    String key = equals < 0 ? item : item.substring(0, equals);
                    String value = equals < 0 ? "" : item.substring(equals + 1);
                    fields.put(new org.json.JSONArray().put(URLDecoder.decode(key, "UTF-8"))
                            .put(URLDecoder.decode(value, "UTF-8")));
                }
            }
            session.postUrl(url, fields);
        } catch (CharacterCodingException | IllegalArgumentException | UnsupportedEncodingException error) {
            ignored("invalid POST body; falling back to GET");
            loadUrl(url);
        }
    }
    @Override public void setBackgroundColor(int color) { ignored("page background color"); }
    @Override public void setNetworkAvailable(boolean up) { ignored("network availability"); }
    @Override public WebBackForwardList saveState(Bundle state) {
        if (state == null) return null;
        state.putString("megler.nativeWebView.url", getUrl());
        return copyBackForwardList();
    }
    @Override public WebBackForwardList restoreState(Bundle state) {
        if (state == null) return null;
        String restored = state.getString("megler.nativeWebView.url");
        if (restored == null) return null;
        loadUrl(restored);
        return copyBackForwardList();
    }
    @Override public void saveWebArchive(String filename) { ignored("web archives"); }
    @Override public void saveWebArchive(String basename, boolean auto, ValueCallback<String> cb) {
        ignored("web archives");
        if (cb != null && session != null) session.post(() -> cb.onReceiveValue(null));
    }
    @Override public boolean pageUp(boolean top) {
        if (session == null || session.id() == 0) return false;
        if (top) session.evaluateJavaScript("window.scrollTo(0,0)", null);
        else session.evaluateJavaScript("window.scrollBy(0,-window.innerHeight)", null);
        return true;
    }
    @Override public boolean pageDown(boolean bottom) {
        if (session == null || session.id() == 0) return false;
        if (bottom) session.evaluateJavaScript("window.scrollTo(0,document.documentElement.scrollHeight)", null);
        else session.evaluateJavaScript("window.scrollBy(0,window.innerHeight)", null);
        return true;
    }
    @Override public void insertVisualStateCallback(long id, WebView.VisualStateCallback cb) {
        if (cb == null) return;
        session.evaluateJavaScript("0", value -> { if (value != null) cb.onComplete(id); });
    }
    @Override public PrintDocumentAdapter createPrintDocumentAdapter(String name) { ignored("printing"); return null; }
    @Override public float getScale() { return density / 160.0f; }
    @Override public void setInitialScale(int scale) { ignored("initial scale"); }
    @Override public WebView.HitTestResult getHitTestResult() { return hitTestResult; }
    @Override public void requestFocusNodeHref(Message msg) {
        if (msg == null || msg.getTarget() == null) return;
        requestHitTestDetails(msg, false);
    }
    @Override public void requestImageRef(Message msg) {
        if (msg == null || msg.getTarget() == null) return;
        requestHitTestDetails(msg, true);
    }
    private void requestHitTestDetails(Message msg, boolean imageOnly) {
        String script = "(function(){var e=document.elementFromPoint(" + lastTouchX + "," + lastTouchY + "),a=e&&e.closest?e.closest('a'):null,"
                + "img=e&&e.tagName==='IMG'?e:(e&&e.querySelector?e.querySelector('img'):null);"
                + "return JSON.stringify({url:" + (imageOnly ? "''" : "a?a.href:''")
                + ",title:" + (imageOnly ? "''" : "a?a.textContent:''") + ",src:img?img.src:''});})()";
        session.evaluateJavaScript(script, value -> {
            if (value == null) return;
            try {
                JSONObject result = new JSONObject((String) new org.json.JSONTokener(value).nextValue());
                Bundle data = msg.getData();
                data.putString("url", result.optString("url", ""));
                data.putString("title", result.optString("title", ""));
                data.putString("src", result.optString("src", ""));
                msg.sendToTarget();
            } catch (org.json.JSONException | ClassCastException error) {
                Log.w("WebView", "Native WebView: hit test details unavailable");
            }
        });
    }
    @Override public String getOriginalUrl() { return getUrl(); }
    @Override public Bitmap getFavicon() { return null; }
    @Override public String getTouchIconUrl() { return null; }
    @Override public int getContentHeight() { return contentHeight; }
    @Override public int getContentWidth() { return contentWidth; }
    @Override public void pauseTimers() { ignored("global timer control"); }
    @Override public void resumeTimers() { ignored("global timer control"); }
    @Override public void onPause() {
        paused = true;
        updateRendering();
    }
    @Override public void onResume() {
        paused = false;
        updateRendering();
    }
    @Override public boolean isPaused() { return paused; }
    @Override public void clearCache(boolean disk) {
        if (session == null || !session.clearCache())
            Log.w("WebView", "Native WebView: cache clearing unavailable");
    }
    @Override public void clearFormData() { ignored("form data"); }
    @Override public void clearHistory() { ignored("history clearing"); }
    @Override public void clearSslPreferences() { ignored("SSL preferences"); }
    @Override public WebBackForwardList copyBackForwardList() {
        final String current = getUrl();
        return new WebBackForwardList() {
            private final WebHistoryItem item = current == null ? null : new WebHistoryItem() {
                @Override public int getId() { return 0; }
                @Override public String getUrl() { return current; }
                @Override public String getOriginalUrl() { return current; }
                @Override public String getTitle() { return AuroraWebViewProvider.this.getTitle(); }
                @Override public Bitmap getFavicon() { return null; }
                @Override protected WebHistoryItem clone() { return this; }
            };
            @Override public WebHistoryItem getCurrentItem() { return item; }
            @Override public int getCurrentIndex() { return item == null ? -1 : 0; }
            @Override public WebHistoryItem getItemAtIndex(int index) { return index == 0 ? item : null; }
            @Override public int getSize() { return item == null ? 0 : 1; }
            @Override protected WebBackForwardList clone() { return this; }
        };
    }
    @Override public void setFindListener(WebView.FindListener value) { findListener = value; }
    @Override public void findNext(boolean forward) { session.find(findText, forward, true); }
    @Override public int findAll(String text) { findAllAsync(text); return 0; }
    @Override public void findAllAsync(String text) {
        findText = text == null ? "" : text;
        if (findText.isEmpty()) clearMatches();
        else session.find(findText, true, false);
    }
    @Override public void clearMatches() {
        findText = "";
        session.clearMatches();
    }
    @Override public void documentHasImages(Message msg) {
        if (msg == null || msg.getTarget() == null) return;
        session.evaluateJavaScript("JSON.stringify(!!(document.images&&document.images.length))", value -> {
            if (value == null) return;
            try {
                String result = (String) new org.json.JSONTokener(value).nextValue();
                msg.arg1 = Boolean.parseBoolean(result) ? 1 : 0;
                msg.sendToTarget();
            } catch (org.json.JSONException | ClassCastException error) {
                Log.w("WebView", "Native WebView: image discovery unavailable");
            }
        });
    }
    @Override public WebViewRenderProcess getWebViewRenderProcess() { return null; }
    @Override public void setWebViewRenderProcessClient(Executor exec, WebViewRenderProcessClient value) { ignored("renderer client"); }
    @Override public WebViewRenderProcessClient getWebViewRenderProcessClient() { return null; }
    @Override public void setDownloadListener(DownloadListener listener) { downloadListener = listener; }
    @Override public void flingScroll(int vx, int vy) {
        if (session != null) session.evaluateJavaScript("window.scrollBy(" + vx / 10 + "," + vy / 10 + ")", null);
    }
    @Override public boolean canZoomIn() { return false; }
    @Override public boolean canZoomOut() { return false; }
    @Override public boolean zoomBy(float factor) { return false; }
    @Override public boolean zoomIn() { return false; }
    @Override public boolean zoomOut() { return false; }
    @Override public void dumpViewHierarchyWithProperties(BufferedWriter out, int level) { ignored("HTML hierarchy"); }
    @Override public View findHierarchyView(String name, int hash) { return null; }
    @Override public void setRendererPriorityPolicy(int priority, boolean waived) {
        rendererPriority = priority;
        if (waived) ignored("renderer priority waiver");
    }
    @Override public int getRendererRequestedPriority() { return rendererPriority; }
    @Override public boolean getRendererPriorityWaivedWhenNotVisible() { return false; }
    @Override public SslCertificate getCertificate() { return null; }
    private static String authKey(String host, String realm) { return String.valueOf(host) + '\n' + String.valueOf(realm); }
    @Override public void setHttpAuthUsernamePassword(String host, String realm, String user, String pass) {
        if (user == null || pass == null) httpAuth.remove(authKey(host, realm));
        else httpAuth.put(authKey(host, realm), new String[]{user, pass});
    }
    @Override public String[] getHttpAuthUsernamePassword(String host, String realm) {
        String[] credentials = httpAuth.get(authKey(host, realm));
        return credentials == null ? null : credentials.clone();
    }
    @Override public void setCertificate(SslCertificate cert) { ignored("certificate substitution"); }
    @Override public void savePassword(String host, String user, String pass) { ignored("password storage"); }
    @Override public boolean savePicture(Bundle state, File file) { return false; }
    @Override public boolean restorePicture(Bundle state, File file) { return false; }
    @Override public Picture capturePicture() { ignored("software snapshots"); return new Picture(); }
    @Override public void setPictureListener(WebView.PictureListener listener) { pictureListener = listener; ignored("picture callbacks"); }
    @Override public void setHorizontalScrollbarOverlay(boolean overlay) {}
    @Override public void setVerticalScrollbarOverlay(boolean overlay) {}
    @Override public boolean overlayHorizontalScrollbar() { return true; }
    @Override public boolean overlayVerticalScrollbar() { return true; }
    @Override public int getVisibleTitleHeight() { return 0; }
    @Override public void invokeZoomPicker() {}
    @Override public void freeMemory() {}
    @Override public void setMapTrackballToArrowKeys(boolean set) {}
    @Override public View getZoomControls() { return null; }
    @Override public boolean showFindDialog(String text, boolean ime) { return false; }
    @Override public void notifyFindDialogDismissed() {}

    @Override public void downloadRequested(String url, String userAgent, String contentDisposition,
                                            String mimeType, long contentLength) {
        if (downloadListener == null) {
            ignored("download ignored; no DownloadListener");
            return;
        }
        Log.i("WebView", "Native WebView: download handed to Android app");
        downloadListener.onDownloadStart(url, userAgent, contentDisposition, mimeType, contentLength);
    }
    @Override public void webMessage(int port, String token, String data) {
        AuroraPort transferred = webMessagePorts.get(port);
        if (transferred == null || !transferred.transferred || !transferred.token.equals(token) || transferred.peer == null) {
            ignored("invalid WebMessagePort event");
            return;
        }
        transferred.peer.deliver(data);
    }

    /** androidx.webkit WebViewCompat.addWebMessageListener: a page object `name` with postMessage, in matching origins. */
    void addWebMessageListener(String name, String[] rules, java.lang.reflect.InvocationHandler listener) {
        if (name == null || name.isEmpty() || listener == null) throw new IllegalArgumentException("Invalid WebMessageListener");
        if (rules == null) throw new IllegalArgumentException("allowedOriginRules is null");
        for (String rule : rules)
            if (!AuroraSupportLib.validRule(rule)) throw new IllegalArgumentException("Invalid origin rule: " + rule);
        if (messageListeners.containsKey(name)) throw new IllegalArgumentException(name + " is already registered");
        if (session == null || session.id() == 0 || !session.addWebMessageListener(name, rules)) {
            ignored("WebMessageListener without active WebView");
            return;
        }
        messageListenerRules.put(name, rules.clone());
        messageListeners.put(name, listener);
        Log.i("WebView", "Native WebView: page message listener " + name + " registered for " + rules.length + " origin rule(s)");
    }
    void removeWebMessageListener(String name) {
        if (messageListeners.remove(name) == null) return;
        messageListenerRules.remove(name);
        if (session != null && session.id() != 0) session.removeWebMessageListener(name);
        Log.i("WebView", "Native WebView: page message listener " + name + " removed");
    }
    @Override public void webMessageListener(final String name, String data, String origin, boolean mainFrame) {
        java.lang.reflect.InvocationHandler listener = messageListeners.get(name);
        Uri source = origin == null ? null : Uri.parse(origin);
        if (listener == null || view == null || !AuroraSupportLib.originAllowed(messageListenerRules.get(name), source)) {
            ignored("page message for unregistered listener or origin");
            return;
        }
        Log.i("WebView", "Native WebView: page message listener " + name + " message delivered from " + origin);
        AuroraSupportLib.deliver(view, listener, data, source, mainFrame, new AuroraSupportLib.Replier() {
            @Override public void reply(String value) {
                if (session != null && session.id() != 0 && messageListeners.containsKey(name))
                    session.replyWebMessageListener(name, value);
            }
        });
    }

    @Override public WebMessagePort[] createWebMessageChannel() {
        if (session == null || session.id() == 0) {
            ignored("WebMessageChannel without active WebView");
            return new WebMessagePort[0];
        }
        if (nextPort <= 0 || nextPort == Integer.MAX_VALUE) {
            ignored("WebMessageChannel ID space exhausted");
            return new WebMessagePort[0];
        }
        AuroraPort first = new AuroraPort(nextPort++);
        AuroraPort second = new AuroraPort(nextPort++);
        first.peer = second;
        second.peer = first;
        webMessagePorts.put(first.id, first);
        webMessagePorts.put(second.id, second);
        return new WebMessagePort[]{first, second};
    }

    @Override public void postMessageToMainFrame(WebMessage message, Uri origin) {
        if (message == null || origin == null || session == null || session.id() == 0) {
            ignored("invalid WebMessage request");
            return;
        }
        JSONArray transferred = new JSONArray();
        WebMessagePort[] ports = message.getPorts();
        if (ports != null) {
            for (WebMessagePort candidate : ports) {
                if (!(candidate instanceof AuroraWebViewProvider.AuroraPort)) {
                    ignored("foreign WebMessagePort transfer");
                    continue;
                }
                AuroraPort port = (AuroraPort) candidate;
                if (!port.belongsTo(this) || !webMessagePorts.containsKey(port.id) || !port.transferToPage()) {
                    ignored("WebMessagePort transfer unavailable");
                    continue;
                }
                try {
                    transferred.put(new JSONObject().put("port", port.id).put("token", port.token));
                } catch (JSONException error) {
                    ignored("invalid WebMessagePort transfer");
                }
            }
        }
        session.postWebMessageToMainFrame(message.getData(), origin.toString(), transferred);
    }

    static void setHttpAuth(String host, String realm, String user, String pass) {
        if (user == null || pass == null) httpAuth.remove(authKey(host, realm));
        else httpAuth.put(authKey(host, realm), new String[]{user, pass});
    }
    static String[] getHttpAuth(String host, String realm) {
        String[] credentials = httpAuth.get(authKey(host, realm));
        return credentials == null ? null : credentials.clone();
    }
    static boolean hasHttpAuth() { return !httpAuth.isEmpty(); }
    static void clearHttpAuth() { httpAuth.clear(); }
}
