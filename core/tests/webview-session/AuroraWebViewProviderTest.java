package android.webkit;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.pm.ApplicationInfo;
import android.content.res.Resources;
import android.graphics.Canvas;
import android.net.Uri;
import android.os.Looper;
import android.view.MotionEvent;
import android.view.View.MeasureSpec;
import java.util.ArrayList;
import java.util.Collections;
import megler.AuroraWebViewSession;
import megler.Gfx;
import megler.Native;
import megler.UiActions;
import org.json.JSONObject;

public final class AuroraWebViewProviderTest {
    private static void check(boolean ok, String why) { if (!ok) throw new AssertionError(why); }
    private static void cookieCallbackThread(CookieManager cookies) throws Exception {
        java.util.concurrent.atomic.AtomicBoolean correct = new java.util.concurrent.atomic.AtomicBoolean();
        java.util.concurrent.atomic.AtomicReference<Looper> loop = new java.util.concurrent.atomic.AtomicReference<>();
        Thread owner = new Thread(() -> {
            Looper.prepare();
            loop.set(Looper.myLooper());
            Thread caller = Thread.currentThread();
            cookies.setCookie("https://example.test/", "async=value", result -> {
                correct.set(Boolean.TRUE.equals(result) && Thread.currentThread() == caller);
                Looper.myLooper().quit();
            });
            new android.os.Handler(Looper.myLooper()).postDelayed(() -> Looper.myLooper().quit(), 3000);
            Looper.loop();
        }, "cookie-caller");
        owner.start();
        owner.join(5000);
        if (owner.isAlive() && loop.get() != null) { loop.get().quit(); owner.join(1000); }
        check(!owner.isAlive() && correct.get(), "cookie callback did not return to caller Looper");
        java.util.concurrent.atomic.AtomicBoolean noLooper = new java.util.concurrent.atomic.AtomicBoolean();
        Thread plain = new Thread(() -> {
            cookies.setCookie("https://example.test/", "without-loop=value", null);
            try {
                cookies.setCookie("https://example.test/", "callback=value", result -> {});
            } catch (IllegalStateException expected) { noLooper.set(true); }
        }, "cookie-without-looper");
        plain.start();
        plain.join(5000);
        check(!plain.isAlive() && noLooper.get(), "cookie callback without Looper accepted");
        cookies.flush();
    }
    private static final class TestView extends WebView {
        TestView(Context context) { super(context, null, 0); }
        void drawPage(Canvas canvas) { super.onDraw(canvas); }
    }
    private static final class MarkerCanvas extends Canvas {
        int id, count;
        boolean gpu;
        @Override public boolean isHardwareAccelerated() { return gpu; }
        @Override public boolean drawAuroraNativeControl(int kind, float x, float y, float w, float h,
                                                         float value, float dpr, int flags, int color) {
            check(kind == Gfx.CONTROL_WEBVIEW && x == 0 && y == 0 && w == 800 && h == 480
                    && dpr == 2, "wrong marker or geometry");
            count++;
            id = flags;
            return true;
        }
    }
    public static void main(String[] args) throws Exception {
        Native.acceptUiRequest = true;
        Looper.prepareMainLooper();
        check(WebViewFactory.getProvider() instanceof AuroraWebViewFactoryProvider, "production factory still selects Chromium");
        CookieManager cookies = CookieManager.getInstance();
        check(cookies == CookieManager.getInstance() && Native.uiId == 0, "cookie singleton created a hidden browser");
        cookies.setCookie("https://example.test/", "sid=before-view; HttpOnly; Secure");
        cookies.flush();
        cookieCallbackThread(cookies);
        check(Native.uiId == 0, "cookie APIs require an open WebView");
        check("ru.auroraos.webview".equals(WebView.getCurrentWebViewPackage().packageName), "wrong provider metadata");
        Context context = new ContextWrapper(null) {
            final Resources res = new Resources((ClassLoader) null) {
                final android.util.DisplayMetrics metrics = new android.util.DisplayMetrics();
                @Override public android.util.DisplayMetrics getDisplayMetrics() { return metrics; }
            };
            public Resources getResources() { return res; }
            public ApplicationInfo getApplicationInfo() { return new ApplicationInfo(); }
            public Object getSystemService(String name) { return null; }
        };
        context.getResources().getDisplayMetrics().density = 2;
        AuroraWebViewFactoryProvider factory = new AuroraWebViewFactoryProvider();
        check(factory.getGeolocationPermissions() != null && factory.getWebStorage() != null
                && factory.getWebViewDatabase(context) != null && factory.getWebIconDatabase() != null
                && factory.getServiceWorkerController() != null && factory.getTracingController() != null,
                "factory singleton access");
        java.util.concurrent.atomic.AtomicBoolean certCallback = new java.util.concurrent.atomic.AtomicBoolean();
        factory.getStatics().clearClientCertPreferences(() -> certCallback.set(true));
        check(certCallback.get(), "client-certificate callback was not completed");
        WebViewDatabase database = factory.getWebViewDatabase(context);
        database.setHttpAuthUsernamePassword("example.test", "realm", "user", "pass");
        check(database.hasHttpAuthUsernamePassword()
                && "user".equals(database.getHttpAuthUsernamePassword("example.test", "realm")[0]),
                "HTTP-auth credentials did not share the provider store");
        TestView view = new TestView(context);
        AuroraWebViewSession session = ((AuroraWebViewSession.Owner) view.getWebViewProvider()).auroraWebViewSession();
        int id = session.id();
        check(view.meglerUsesAuroraScene() && Native.webViewOpenId == id,
                "constructor did not open a native session");
        check("pause".equals(new JSONObject(Native.uiPayload).getString("action")), "detached browser renders");
        view.getWebViewProvider().getViewDelegate().onAttachedToWindow();
        WebSettings settings = view.getSettings();
        String ua = "Mozilla/5.0 (Linux; Android " + android.os.Build.VERSION.RELEASE + "; " + android.os.Build.MODEL
                + " Build/" + android.os.Build.ID + "; wv) AppleWebKit/537.36 (KHTML, like Gecko) Version/4.0 Chrome/"
                + Native.webViewEngineVersion() + " Mobile Safari/537.36";
        check(ua.equals(new JSONObject(Native.webViewOpenPayload).getString("userAgent")) && ua.equals(settings.getUserAgentString()),
                "Android UA must be present at OPEN, before navigation or a profile callback");
        TestView second = new TestView(context);
        WebSettings other = second.getSettings();
        String custom = ua + " Example/1.0";
        settings.setUserAgentString(custom);
        check(Native.uiId == id && custom.equals(new JSONObject(Native.uiPayload).getString("value"))
                && custom.equals(settings.getUserAgentString()) && ua.equals(other.getUserAgentString()), "per-view UA");
        try {
            settings.setUserAgentString("bad\r\nX-Test: value");
            throw new AssertionError("invalid UA accepted");
        } catch (IllegalArgumentException expected) {}
        TestView rejectedView = new TestView(context);
        WebSettings rejectedSettings = rejectedView.getSettings();
        String rejectedDefaultUa = rejectedSettings.getUserAgentString();
        Native.acceptUiRequest = false;
        rejectedSettings.setUserAgentString(custom);
        check(((AuroraWebViewSession.Owner) rejectedView.getWebViewProvider()).auroraWebViewSession().id() == 0
                && rejectedDefaultUa.equals(rejectedSettings.getUserAgentString()),
                "rejected UA did not close the lost host or preserve the accessor");
        Native.acceptUiRequest = true;
        rejectedView.destroy();
        check(custom.equals(settings.getUserAgentString()), "unrelated WebView UA changed");
        for (String reset : new String[]{null, ""}) {
            settings.setUserAgentString(custom);
            settings.setUserAgentString(reset);
            check(ua.equals(new JSONObject(Native.uiPayload).getString("value"))
                    && ua.equals(settings.getUserAgentString()), "reset exposed the host UA");
        }
        settings.setJavaScriptEnabled(false);
        other.setJavaScriptEnabled(true);
        settings.setAcceptThirdPartyCookies(true);
        other.setAcceptThirdPartyCookies(false);
        check(!settings.getJavaScriptEnabled() && settings.getLoadsImagesAutomatically()
                && !settings.getAcceptThirdPartyCookies(), "unknown profile defaults");
        for (int flags : new int[]{3, 4}) {
            Native.profileFlags = flags;
            for (WebSettings reader : new WebSettings[]{settings, other})
                check(reader.getJavaScriptEnabled() == ((flags & 1) != 0)
                        && reader.getLoadsImagesAutomatically() == ((flags & 2) != 0)
                        && reader.getAcceptThirdPartyCookies() == ((flags & 4) != 0), "mutated/stale native profile");
        }
        settings.setBlockNetworkLoads(true);
        check(settings.getBlockNetworkLoads(), "settings getter did not return the saved value");
        view.loadUrl("https://example.test/first");
        check(Native.uiId == id && "loadUrl".equals(new JSONObject(Native.uiPayload).getString("action")), "ignored policy stopped load");
        view.postUrl("https://example.test/post", "q=one+two&tag=%E2%9C%93&empty=".getBytes("UTF-8"));
        JSONObject post = new JSONObject(Native.uiPayload);
        check("postUrl".equals(post.getString("action")) && post.getJSONArray("fields").length() == 3
                && "one two".equals(post.getJSONArray("fields").getJSONArray(0).getString(1))
                && "\u2713".equals(post.getJSONArray("fields").getJSONArray(1).getString(1)),
                "form POST was not parsed as UTF-8 urlencoded pairs");
        java.util.concurrent.atomic.AtomicReference<String> downloaded = new java.util.concurrent.atomic.AtomicReference<>();
        view.setDownloadListener((address, userAgent, disposition, mime, length) ->
                downloaded.set(address + ":" + mime + ":" + length));
        session.onText("{\"type\":\"download\",\"url\":\"https://example.test/file\",\"mimeType\":\"text/plain\",\"contentLength\":42}");
        check("https://example.test/file:text/plain:42".equals(downloaded.get()), "download listener callback");
        WebMessagePort[] channel = view.createWebMessageChannel();
        java.util.concurrent.atomic.AtomicReference<String> localMessage = new java.util.concurrent.atomic.AtomicReference<>();
        channel[0].setWebMessageCallback(new WebMessagePort.WebMessageCallback() {
            @Override public void onMessage(WebMessagePort port, WebMessage message) {
                localMessage.set(message.getData());
            }
        });
        channel[1].postMessage(new WebMessage("local"));
        check("local".equals(localMessage.get()), "local WebMessagePort delivery");
        view.postWebMessage(new WebMessage("to-page", new WebMessagePort[]{channel[1]}), Uri.parse("*"));
        JSONObject pageMessage = new JSONObject(Native.uiPayload);
        check("postWebMessage".equals(pageMessage.getString("action"))
                && pageMessage.getJSONArray("ports").length() == 1
                && "to-page".equals(pageMessage.getString("data")), "WebMessage transfer to page");
        channel[0].postMessage(new WebMessage("reply"));
        check("postWebMessagePort".equals(new JSONObject(Native.uiPayload).getString("action")),
                "WebMessagePort did not send to the page");
        view.clearCache(false);
        check("clearCache".equals(new JSONObject(Native.uiPayload).getString("action")), "cache clear command");
        view.onPause();
        check(view.isPaused() && "pause".equals(new JSONObject(Native.uiPayload).getString("action")),
                "onPause did not suspend rendering");
        view.onResume();
        check(!view.isPaused() && "resume".equals(new JSONObject(Native.uiPayload).getString("action")),
                "onResume did not resume rendering");
        second.destroy();
        check(ua.equals(other.getUserAgentString()) && !other.getJavaScriptEnabled(),
                "destroyed settings did not retain safe defaults");
        view.measure(MeasureSpec.makeMeasureSpec(800, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(480, MeasureSpec.EXACTLY));
        check(view.getMeasuredWidth() == 800 && view.getMeasuredHeight() == 480, "landscape measurement");
        view.layout(0, 0, 800, 480);
        MarkerCanvas canvas = new MarkerCanvas();
        view.drawPage(canvas);
        canvas.gpu = true;
        view.drawPage(canvas);
        check(canvas.count == 1 && canvas.id == id, "GPU-only draw with stable request ID");
        check(view.onTouchEvent(MotionEvent.obtain(1, 2, MotionEvent.ACTION_DOWN, 13, 27, 0))
                && new JSONObject(Native.uiPayload).getString("phase").equals("begin"), "Android touch forwarding");
        session.onText("{\"type\":\"editorState\",\"editable\":true,\"generation\":1,\"sequence\":0,"
                + "\"text\":\"abcd\",\"start\":2,\"end\":2,\"inputType\":1}");
        android.view.inputmethod.EditorInfo editor = new android.view.inputmethod.EditorInfo();
        android.view.inputmethod.InputConnection input = view.onCreateInputConnection(editor);
        check(view.onCheckIsTextEditor() && input != null && editor.initialSelStart == 2, "native editor metadata");
        check(input.setComposingText("xy", 1) && "abxycd".contentEquals(input.getExtractedText(null, 0).text),
                "local composing state");
        check("compose".equals(new JSONObject(Native.uiPayload).getString("operation")), "composition forwarding");
        check(input.commitText("Z", 1) && "abZcd".contentEquals(input.getExtractedText(null, 0).text), "commit composition");
        session.onText("{\"type\":\"editorState\",\"editable\":true,\"generation\":1,\"sequence\":0,"
                + "\"text\":\"abcd\",\"start\":2,\"end\":2,\"inputType\":1}");
        check("abZcd".contentEquals(input.getExtractedText(null, 0).text), "old snapshot overwrote queued input");
        check(megler.InputMethods.show(view) && !Native.keyboardShown
                && "keyboard".equals(new JSONObject(Native.uiPayload).getString("operation")), "second keyboard owner");
        session.onText("{\"type\":\"editorState\",\"editable\":true,\"generation\":2,\"sequence\":0,"
                + "\"text\":\"other\",\"start\":5,\"end\":5,\"inputType\":129}");
        check(!input.commitText("stale", 1), "old connection typed into a new editor");
        input = view.onCreateInputConnection(editor);
        check(editor.inputType == 129 && input != null, "password editor type");
        session.onText("{\"type\":\"inputError\",\"generation\":1}");
        check(view.onCreateInputConnection(editor) == input, "old editor error invalidated current connection");
        session.onText("{\"type\":\"inputError\",\"generation\":2}");
        check(view.onCreateInputConnection(editor) == null && !input.performEditorAction(6), "failed input stayed active");
        session.onText("{\"type\":\"editorState\",\"editable\":true,\"generation\":2,\"sequence\":5,"
                + "\"text\":\"other\",\"start\":5,\"end\":5,\"inputType\":129}");
        input = view.onCreateInputConnection(editor);
        check(input.commitText("!", 1) && new JSONObject(Native.uiPayload).getInt("sequence") == 6,
                "recovered connection reused an acknowledged sequence");
        check(input.performEditorAction(android.view.inputmethod.EditorInfo.IME_ACTION_NEXT)
                && new JSONObject(Native.uiPayload).getInt("code") == android.view.KeyEvent.KEYCODE_TAB
                && !new JSONObject(Native.uiPayload).getBoolean("down"), "next editor action did not release Tab");
        view.getWebViewProvider().getViewDelegate().onDetachedFromWindow();
        check(!input.commitText("late", 1) && !view.onCheckIsTextEditor()
                && "pause".equals(new JSONObject(Native.uiPayload).getString("action")), "detach kept editor active");
        view.onResume();
        check("pause".equals(new JSONObject(Native.uiPayload).getString("action")), "resume rendered detached browser");
        view.getWebViewProvider().getViewDelegate().onAttachedToWindow();
        ArrayList<String> finds = new ArrayList<>();
        view.setFindListener((ordinal, count, done) -> finds.add(ordinal + ":" + count + ":" + done));
        view.findAllAsync("example");
        check("find".equals(new JSONObject(Native.uiPayload).getString("action")), "find not forwarded");
        session.onText("{\"type\":\"findResult\",\"count\":3,\"ordinal\":1,\"complete\":true}");
        check(finds.toString().equals("[1:3:true]"), "find callback");
        view.clearMatches();
        check("clearMatches".equals(new JSONObject(Native.uiPayload).getString("action")), "find cleanup");
        ArrayList<String> events = new ArrayList<>();
        view.setWebViewClient(new WebViewClient() {
            @Override public void onPageStarted(WebView sender, String url, android.graphics.Bitmap icon) {
                check(sender == view && sender.getProgress() == 0, "start sender or state");
                events.add("start");
            }
            @Override public void onPageFinished(WebView sender, String url) { events.add("finish:" + sender.getUrl()); }
            @Override public void onReceivedError(WebView sender, WebResourceRequest req, WebResourceError error) {
                events.add("error:" + error.getErrorCode() + ":" + req.getUrl());
            }
            @Override public void onReceivedHttpError(WebView sender, WebResourceRequest req, WebResourceResponse error) {
                events.add("http:" + error.getStatusCode());
                if (error.getStatusCode() == 410) sender.destroy();
            }
        });
        view.setWebChromeClient(new WebChromeClient() {
            @Override public void onProgressChanged(WebView sender, int progress) { events.add("progress:" + sender.getProgress()); }
            @Override public void onReceivedTitle(WebView sender, String title) { events.add("title:" + sender.getTitle()); }
        });
        view.loadData("a%2Bb%23c", "text/html", null);
        check("data:text/html,a%2Bb%23c".equals(new JSONObject(Native.uiPayload).getString("url")), "opaque data URL");
        view.loadDataWithBaseURL(null, "<p>%41</p>", null, null, null);
        check("<p>%41</p>".equals(new JSONObject(Native.uiPayload).getString("html")), "plain HTML decoded unexpectedly");
        view.loadUrl("https://example.test/a");
        check("https://example.test/a".equals(new JSONObject(Native.uiPayload).getString("url")), "URL forwarding");
        view.loadUrl("https://example.test/b", Collections.singletonMap("X-Test", "header"));
        check("https://example.test/b".equals(new JSONObject(Native.uiPayload).getString("url")),
                "unsupported headers prevented navigation");
        session.onText("{\"type\":\"loadStart\",\"url\":\"https://example.test/a\"}");
        session.onText("{\"type\":\"progress\",\"progress\":0.55}");
        session.onText("{\"type\":\"titleChanged\",\"title\":\"A\"}");
        session.onText("{\"type\":\"loadError\",\"url\":\"file:///x\",\"code\":-301}");
        String finished = "{\"type\":\"loadFinished\",\"url\":\"https://example.test/a\",\"back\":true,\"forward\":false,\"statusCode\":";
        session.onText(finished + "404}");
        check(view.canGoBack() && !view.canGoForward(), "history state");
        view.goBack();
        check("back".equals(new JSONObject(Native.uiPayload).getString("action")), "back command");
        view.evaluateJavascript("2+2", v -> events.add("result:" + v));
        int token = new JSONObject(Native.uiPayload).getInt("callbackId");
        session.onText("{\"type\":\"javascriptResult\",\"callbackId\":" + token + ",\"result\":\"4\"}");
        view.evaluateJavascript("pending", v -> events.add("closed:" + v));
        session.onText(finished + "410}");
        session.onText(finished + "200}");
        view.drawPage(canvas);
        check(Native.uiOperation == UiActions.WEBVIEW_CLOSE && Native.uiId == id && canvas.count == 1, "close/late draw");
        check(events.toString().equals("[start, progress:55, title:A, error:-10:file:///x, http:404, " +
                "finish:https://example.test/a, result:4, http:410, closed:null]"), events.toString());
        TestView navigationView = new TestView(context);
        AuroraWebViewSession navigationSession = ((AuroraWebViewSession.Owner) navigationView.getWebViewProvider()).auroraWebViewSession();
        Thread uiThread = Thread.currentThread();
        java.util.concurrent.atomic.AtomicBoolean correctThread = new java.util.concurrent.atomic.AtomicBoolean();
        navigationView.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView sender, String url) {
                correctThread.set(Thread.currentThread() == uiThread && sender == navigationView && "test:auth".equals(url));
                cookies.flush();
                Looper.myLooper().quit();
                return true;
            }
        });
        Native.webViewCalls.add("71\n" + new JSONObject().put("kind", "navigation").put("sessionId", navigationSession.id())
                .put("url", "test:auth"));
        new android.os.Handler(Looper.myLooper()).postDelayed(() -> Looper.myLooper().quit(), 3000);
        Looper.loop();
        String navigationReply = Native.webViewReplies.poll(2, java.util.concurrent.TimeUnit.SECONDS);
        check(correctThread.get() && navigationReply != null && new JSONObject(navigationReply.substring(navigationReply.indexOf('\n') + 1))
                .getBoolean("value"), "navigation callback did not execute on the WebView Looper");
        navigationView.destroy();
        System.out.println("Android WebView -> Aurora provider: navigation, clients, touch, GPU marker and teardown OK");
    }
}
