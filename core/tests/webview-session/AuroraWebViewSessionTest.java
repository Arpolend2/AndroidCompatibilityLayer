package megler;

import android.view.MotionEvent;
import android.webkit.JavascriptInterface;
import java.util.ArrayList;
import org.json.JSONArray;
import org.json.JSONObject;

public final class AuroraWebViewSessionTest implements AuroraWebViewSession.Client {
    private static final class TestBridge {
        @JavascriptInterface public String echo(String value) { return value; }
        public String hidden(String value) { return value; }
    }

    private int hostLosses;
    private final ArrayList<String> events = new ArrayList<>();
    public void pageStarted(String url) {}
    public void pageFinished(String url, int status) { check(status == 200); }
    public void loadError(String url, int code) { throw new AssertionError(); }
    public void progressChanged(int percent) { check(percent == 25); }
    public void titleChanged(String title) {}
    public void hostLost() { hostLosses++; }
    @Override public boolean overrideNavigation(String url) { return url.startsWith("test:"); }
    @Override public void downloadRequested(String url, String userAgent, String disposition, String mime, long length) {
        events.add("download:" + url + ":" + length);
    }
    @Override public void webMessage(int port, String token, String data) {
        events.add("message:" + port + ":" + token + ":" + data);
    }

    private static void check(boolean ok) {
        check(ok, "check failed");
    }

    private static void check(boolean ok, String why) {
        if (!ok) throw new AssertionError(why);
    }

    private static void reply(int id, int token, String value) throws Exception {
        UiActions.deliverText(id, new JSONObject().put("type", "javascriptResult").put("callbackId", token)
                .put("result", JSONObject.quote(value)).toString());
    }

    public static void main(String[] args) throws Exception {
        AuroraWebViewSessionTest client = new AuroraWebViewSessionTest();
        Native.accept = false;
        try {
            new AuroraWebViewSession(client, "Android test UA");
            throw new AssertionError("A rejected open returned a session");
        } catch (IllegalStateException expected) {
            check(client.hostLosses == 0);
        }
        Native.accept = true;
        AuroraWebViewSession a = new AuroraWebViewSession(client, "Android A");
        AuroraWebViewSession b = new AuroraWebViewSession(client, "Android B");
        int first = a.id(), second = b.id();
        JSONObject navigation = new JSONObject().put("sessionId", first).put("kind", "navigation").put("url", "test:auth");
        check(new JSONObject(a.dispatchBridgeCall(navigation)).getBoolean("value"));
        navigation.put("url", "https://example.test/");
        check(!new JSONObject(a.dispatchBridgeCall(navigation)).getBoolean("value"));
        a.addJavascriptInterface(new TestBridge(), "testBridge");
        check(new JSONObject(Native.payload).getString("action").equals("addJavascriptInterface"));
        JSONObject bridgeCall = new JSONObject().put("sessionId", first).put("name", "testBridge")
                .put("method", "echo").put("args", new JSONArray().put("hello"));
        JSONObject bridgeResult = new JSONObject(a.dispatchJavascriptInterface(bridgeCall));
        check(bridgeResult.getBoolean("ok") && bridgeResult.getString("value").equals("hello"));
        bridgeCall.put("method", "hidden");
        check(!new JSONObject(a.dispatchJavascriptInterface(bridgeCall)).getBoolean("ok"));
        a.removeJavascriptInterface("testBridge");
        check(new JSONObject(Native.payload).getString("action").equals("removeJavascriptInterface")
                && !new JSONObject(a.dispatchJavascriptInterface(bridgeCall)).getBoolean("ok"));
        ArrayList<String> results = new ArrayList<>();
        String html = "<title>\"A&B\"\n</title>";
        a.loadHtml(html);
        check(Native.id == first && new JSONObject(Native.payload).getString("html").equals(html));
        JSONArray fields = new JSONArray().put(new JSONArray().put("q").put("a b"));
        check(a.postUrl("https://example.com/search", fields)
                && new JSONObject(Native.payload).getString("action").equals("postUrl")
                && new JSONObject(Native.payload).getJSONArray("fields").getJSONArray(0).getString(1).equals("a b"));
        a.onText("{\"type\":\"download\",\"url\":\"https://example.com/file\",\"contentLength\":123}");
        JSONObject webMessage = new JSONObject().put("kind", "webMessage").put("sessionId", first)
                .put("port", 7).put("token", "t").put("data", "hello");
        check(new JSONObject(a.dispatchBridgeCall(webMessage)).getBoolean("ok")
                && client.events.toString().equals("[download:https://example.com/file:123, message:7:t:hello]"));
        char[] oversized = new char[AuroraWebViewSession.MAX_COMMAND_BYTES + 1];
        java.util.Arrays.fill(oversized, 'x');
        check(!a.loadHtml(new String(oversized)) && a.id() == first && Native.id == first);
        a.setCookie("https://example.com/", "sid=abc; HttpOnly; Secure", value -> results.add("cookie:" + value));
        a.loadUrl("https://example.com/account");
        check(results.toString().equals("[cookie:true]")
                && new JSONObject(Native.payload).getString("action").equals("loadUrl")
                && new JSONObject(Native.payload).getString("url").equals("https://example.com/account"));
        Native.cookieSuccess = false;
        a.setCookie("https://example.com/", "sid=expired; Max-Age=0", value -> results.add("expired:" + value));
        a.loadUrl("https://example.com/after-expiry");
        check(results.toString().equals("[cookie:true, expired:false]")
                && new JSONObject(Native.payload).getString("url").equals("https://example.com/after-expiry"));
        Native.cookieSuccess = true;
        a.setCookie("https://example.com/", "anonymous=value", null);
        a.loadUrl("https://example.com/without-callback");
        check(new JSONObject(Native.payload).getString("url").equals("https://example.com/without-callback"));
        MotionEvent fingers = MotionEvent.meglerObtain(1, 2, MotionEvent.ACTION_POINTER_DOWN | (1 << 8), 2,
                new int[]{5, 9}, new float[]{20, 40}, new float[]{15, 50});
        fingers.offsetLocation(-10, -5);
        check(a.onTouchEvent(fingers));
        JSONObject touch = new JSONObject(Native.payload);
        JSONArray points = touch.getJSONArray("points");
        check(touch.getString("phase").equals("press") && points.length() == 1
                && points.getJSONObject(0).getInt("id") == 9 && points.getJSONObject(0).getInt("x") == 30);
        fingers.setAction(MotionEvent.ACTION_MOVE);
        check(a.onTouchEvent(fingers));
        points = new JSONObject(Native.payload).getJSONArray("points");
        check(points.length() == 2 && points.getJSONObject(0).getInt("id") == 5
                && points.getJSONObject(0).getInt("y") == 10);
        fingers.setAction(MotionEvent.ACTION_CANCEL);
        check(a.onTouchEvent(fingers) && new JSONObject(Native.payload).getJSONArray("points").length() == 0);
        a.evaluateJavaScript("document.title", v -> results.add("A:" + v));
        int x = new JSONObject(Native.payload).getInt("callbackId");
        b.evaluateJavaScript("document.title", v -> results.add("B:" + v));
        int y = new JSONObject(Native.payload).getInt("callbackId");
        a.evaluateJavaScript("2", v -> results.add("pending:" + v));
        a.evaluateJavaScript("3", v -> results.add("out-of-order:" + v));
        int z = new JSONObject(Native.payload).getInt("callbackId");
        reply(second, y, "two");
        reply(first, z, "three");
        reply(first, x, "one");
        reply(first, x, "duplicate");
        UiActions.deliverText(first, "{\"type\":\"loadFinished\",\"url\":\"about:blank\",\"back\":true,\"forward\":false,\"statusCode\":200}");
        UiActions.deliverText(first, "{\"type\":\"progress\",\"progress\":0.25}");
        check("about:blank".equals(a.url()) && a.canGoBack() && !a.canGoForward() && b.url() == null);
        UiActions.deliver(first, UiActions.FAILED, 0);
        check(Native.id == first && Native.operation == UiActions.WEBVIEW_CLOSE && a.id() == 0);
        reply(first, x, "closed");
        check(results.toString().equals("[cookie:true, expired:false, B:\"two\", out-of-order:\"three\", A:\"one\", pending:null]")
                && client.hostLosses == 1);
        b.evaluateJavaScript("failed", v -> results.add("error:" + v));
        UiActions.deliverText(second, new JSONObject().put("type", "javascriptError")
                .put("callbackId", new JSONObject(Native.payload).getInt("callbackId")).toString());
        check("error:null".equals(results.get(results.size() - 1)));
        b.setCookie("https://example.com/", "sid=closed", value -> results.add("cookie-closed:" + value));
        Native.accept = false;
        check(!b.evaluateJavaScript("not accepted", v -> results.add("rejected:" + v))
                && b.id() == 0 && results.get(results.size() - 1).equals("rejected:null")
                && client.hostLosses == 2);
        Native.accept = true;
        b.close();
        AuroraWebViewProfile.awaitCookies();
        check(results.contains("cookie-closed:true"), results.toString());
        System.out.println("Aurora WebView session: callbacks, history and teardown OK");
    }
}
