package megler.test.webview;

import android.app.Activity;
import android.content.pm.PackageInfo;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.webkit.ConsoleMessage;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;

/**
 * A WebView, which is Android's System WebView (Chromium) loaded from the Android root's WebView APK, as an app that logs in
 * through one uses it. An HTTP server of the app's own on 127.0.0.1 serves the pages. In order, each a line of the log:
 *  - provider: the WebView is made; its package and version;
 *  - load: a page from the server is loaded (onPageFinished), and its script has run (its title);
 *  - bridge: the page's script has called an object the app gave it with addJavascriptInterface;
 *  - draw: the WebView drawn into a bitmap of the app's has the page's colours where the page has them;
 *  - writings: which writing the page has a font for (a line that says, with no "ok": the fonts for all but Latin are the
 *    host's, and the test knows which it gave);
 *  - js: evaluateJavascript gives the script's value back;
 *  - cookies: a cookie the server set is in CookieManager, a cookie the app set there is sent with the server's cookie on
 *    the next request;
 *  - redirect: a navigation of the page's own is redirected by the server to a callback URL of a scheme of the app's, as an
 *    OAuth server sends a login back, and shouldOverrideUrlLoading is asked about it and takes it;
 *  - input: the page's text field is where the log says (input-at), the test taps it, the field has the focus, the test types
 *    with the keyboard, and the field has the text;
 *  - layers: a page of Chromium's layers that paint only part of themselves (LAYERS), whose boxes the log places (layers-at)
 *    and the test finds whole in the picture; the test's key F12 lets the app go on.
 *  - file-input: a page's <input type=file> in a WebView the app gives no chrome client, which the test taps (file-at): the
 *    phone's picker -- the test's stand-in, which picks a picture of its own -- and the page reads the file it was handed.
 *  - render-process: whether the renderer is in a process of its own; if so it is ended, the WebView is told so
 *    (onRenderProcessGone) and the app goes on, and a new WebView's page is drawn by a new renderer (renderer-again).
 * The test (core/tests/mg_java_tests.c, run_webview) reads the lines, taps, types, and looks at the picture.
 */
public class Main extends Activity {
    private static final String T = "WebViewTest";
    private final Handler main = new Handler(Looper.getMainLooper());
    private WebView web;
    private Server server;
    private String base;
    private int stage;
    private long started;

    /** What the page's script calls (addJavascriptInterface): on a thread of the WebView's own, as on Android. */
    final class Bridge {
        @JavascriptInterface
        public void report(String value) {
            Log.i(T, "bridge ok value=" + value + " main=" + (Looper.myLooper() == Looper.getMainLooper()));
        }
    }

    private String defaultAgent;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Log.i(T, "onCreate");
        try {
            server = new Server();
        } catch (Exception e) {
            Log.e(T, "server FAILED", e);
            return;
        }
        base = "http://127.0.0.1:" + server.port;
        started = SystemClock.uptimeMillis();
        // The default User-Agent asked before any WebView is made: answered without loading Chromium, and the same string
        // the WebView itself gives once it is loaded (checked at "user-agent" below).
        defaultAgent = android.webkit.WebSettings.getDefaultUserAgent(this);
        Log.i(T, "default user-agent " + defaultAgent + " ms=" + (SystemClock.uptimeMillis() - started));
        // A WebView made for its user agent alone and dropped, as Gameloft's games make one (GLUtils.Device): in a 32-bit
        // process its provider waits (megler.LazyWebView), and Chromium is not loaded for it; the agent is the default one.
        try {
            WebView agentOnly = new WebView(this);
            String agent = agentOnly.getSettings().getUserAgentString();
            Log.i(T, "agent-only " + (defaultAgent.equals(agent) ? "ok" : "FAILED " + agent) + " ms=" + (SystemClock.uptimeMillis() - started));
        } catch (Throwable t) {
            Log.e(T, "agent-only FAILED " + t, t);
        }
        try {
            web = new WebView(this);
        } catch (Throwable t) {
            Log.e(T, "provider FAILED " + t, t);
            return;
        }
        PackageInfo pi = WebView.getCurrentWebViewPackage();
        Log.i(T, "provider ok package=" + (pi != null ? pi.packageName + " " + pi.versionName : "none") + " ms=" + (SystemClock.uptimeMillis() - started));
        glue();
        web.getSettings().setJavaScriptEnabled(true);
        web.addJavascriptInterface(new Bridge(), "megler");
        web.setWebViewClient(new Client());
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onConsoleMessage(ConsoleMessage m) {
                Log.i(T, "console " + m.message());
                return true;
            }
        });
        setContentView(web);
        Log.i(T, "user-agent " + web.getSettings().getUserAgentString());
        Log.i(T, "user-agent-default " + (web.getSettings().getUserAgentString().equals(defaultAgent) ? "ok" : "FAILED " + defaultAgent));
        stage = 1;
        web.loadUrl(base + "/page");
    }

    /*
     * androidx.webkit's way to the WebView's support-library glue (WebViewGlueCommunicator): the glue's class by name through
     * WebView.getWebViewClassLoader(), the provider factory it makes, and that factory's features asked through the boundary
     * interface the app carries. Where it is not found, androidx.webkit has no feature of the WebView's: Yandex Maps' profile
     * screen ended in WebSettingsCompat.setAlgorithmicDarkeningAllowed with an UnsupportedOperationException.
     */
    private void glue() {
        try {
            Class<?> c = Class.forName("org.chromium.support_lib_glue.SupportLibReflectionUtil", false, WebView.getWebViewClassLoader());
            Object factory = c.getDeclaredMethod("createWebViewProviderFactory").invoke(null);
            java.lang.reflect.Method m = org.chromium.support_lib_boundary.WebViewProviderFactoryBoundaryInterface.class.getMethod("getSupportedFeatures");
            String[] features = (String[]) ((java.lang.reflect.InvocationHandler) factory).invoke(null, m, null);
            boolean dark = java.util.Arrays.asList(features).contains("ALGORITHMIC_DARKENING");
            Log.i(T, "glue " + (features.length > 0 && dark ? "ok" : "FAILED") + " features=" + features.length + " algorithmic-darkening=" + dark);
        } catch (Throwable t) {
            ClassLoader l = WebView.getWebViewClassLoader();
            String provider;
            try {
                provider = Class.forName("com.android.webview.chromium.WebViewChromiumFactoryProvider", false, l) + " of " + Class.forName("com.android.webview.chromium.WebViewChromiumFactoryProvider", false, l).getClassLoader();
            } catch (Throwable p) {
                provider = p.toString();
            }
            Log.e(T, "glue FAILED " + t + " loader=" + l + " provider=" + provider, t);
        }
    }

    private final class Client extends WebViewClient {
        @Override
        public void onPageStarted(WebView view, String url, Bitmap favicon) {
            Log.i(T, "page-started " + url);
        }

        @Override
        public void onPageFinished(WebView view, String url) {
            Log.i(T, "page-finished " + url + " title=" + view.getTitle() + " ms=" + (SystemClock.uptimeMillis() - started));
            if (stage == 1 && url.endsWith("/page")) {
                stage = 2;
                Log.i(T, "load ok title=" + view.getTitle());
                main.postDelayed(Main.this::draw, 1500);
            } else if (stage == 5 && url.endsWith("/check-cookie")) {
                stage = 6;
                checkCookiePage();
            } else if (stage == 7 && url.endsWith("/page")) {
                stage = 8;
                main.postDelayed(Main.this::input, 500);
            } else if (stage == 9 && url.endsWith("/layers")) {
                stage = 10;
                main.postDelayed(Main.this::layersAt, 800);
            }
        }

        @Override
        public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
            String url = request.getUrl().toString();
            Log.i(T, "should-override " + url + " redirect=" + request.isRedirect() + " main-frame=" + request.isForMainFrame());
            if (url.startsWith("meglertest://")) {
                if (stage == 6) {
                    Log.i(T, "redirect ok url=" + url + " code=" + request.getUrl().getQueryParameter("code") + " redirect=" + request.isRedirect());
                    stage = 7;
                    main.post(() -> web.loadUrl(base + "/page"));
                }
                return true;
            }
            return false;
        }

        @Override
        public boolean onRenderProcessGone(WebView view, android.webkit.RenderProcessGoneDetail detail) {
            Log.i(T, "render-process-gone " + (stage == 20 && !detail.didCrash() ? "ok" : "FAILED") + " stage=" + stage + " did-crash=" + detail.didCrash());
            if (stage == 20) {
                stage = 21;
                main.post(Main.this::again);
            }
            return true;
        }

        @Override
        public void onReceivedError(WebView view, android.webkit.WebResourceRequest request, android.webkit.WebResourceError error) {
            Log.w(T, "error " + request.getUrl() + " " + error.getErrorCode() + " " + error.getDescription());
        }
    }

    /** The WebView drawn into a bitmap of the app's own: the page's yellow bar at the top, its blue below. */
    private void draw() {
        int w = web.getWidth(), h = web.getHeight();
        if (w <= 0 || h <= 0) {
            Log.i(T, "draw FAILED size=" + w + "x" + h);
            js();
            return;
        }
        Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        long t0 = SystemClock.uptimeMillis();
        web.draw(new Canvas(b));
        long ms = SystemClock.uptimeMillis() - t0;
        int bar = b.getPixel(w / 2, Math.max(1, (int) (20 * getResources().getDisplayMetrics().density))) & 0xFFFFFF;
        int body = b.getPixel(w / 2, h - 10) & 0xFFFFFF;
        boolean ok = near(bar, 0xFFD200) && near(body, 0x1E78C8);
        Log.i(T, "draw " + (ok ? "ok" : "FAILED") + " size=" + w + "x" + h + " bar=" + hex(bar) + " body=" + hex(body) + " ms=" + ms);
        drawNode(w, h);
        canvas();
    }

    /**
     * A canvas of the page's, 300x150 (the size Chromium asks the platform's hardware buffers for), filled by its script and
     * read back with getImageData; and whether the page has WebGL, and if so a pixel it cleared and read back. The 2D canvas
     * is the step; WebGL is said (a phone's ANGLE has it, the tests' stand-in does not).
     */
    private void canvas() {
        web.evaluateJavascript("(function(){ var c = document.createElement('canvas'); c.width = 300; c.height = 150;"
                + " document.body.appendChild(c); var x = c.getContext('2d'); x.fillStyle = 'rgb(200,30,90)'; x.fillRect(0, 0, 300, 150);"
                + " var p = x.getImageData(150, 75, 1, 1).data; var g = document.createElement('canvas').getContext('webgl'), w = 'no';"
                + " if (g) { g.clearColor(0, 1, 0, 1); g.clear(g.COLOR_BUFFER_BIT); var q = new Uint8Array(4);"
                + " g.readPixels(0, 0, 1, 1, g.RGBA, g.UNSIGNED_BYTE, q); w = 'yes:' + q.join('.'); }"
                + " c.remove(); return p[0] + '.' + p[1] + '.' + p[2] + '.' + p[3] + ' webgl=' + w; })()", value -> {
            String v = value == null ? "" : value.replace("\"", "");
            boolean ok = v.startsWith("200.30.90.255 ");
            Log.i(T, "canvas " + (ok ? "ok" : "FAILED") + " rgba=" + v);
            writings();
        });
    }

    /**
     * Which writing the page has a font for. Two characters of each are drawn on a canvas, one after the other in the same
     * place, and the pictures compared: a character no font has is drawn as the first font's box for a missing glyph, the
     * same box for every such character, so two that differ (and are not nothing) are two glyphs of a font. Latin is the
     * root's own Roboto; the others are fonts of the host's where the host gave them (megler_run_config.host_fonts: the
     * root has none for them, and without them every one is a box, as issue #7 has it of Japanese and Chinese). The page
     * shows the same writing under its field (PAGE's #w).
     */
    private void writings() {
        web.evaluateJavascript("(function(){ var c = document.createElement('canvas'); c.width = 64; c.height = 48;"
                + " var x = c.getContext('2d'); function ink(s) { x.clearRect(0, 0, 64, 48); x.font = '32px sans-serif';"
                + " x.textBaseline = 'middle'; x.fillStyle = '#000'; x.fillText(s, 8, 24);"
                + " var d = x.getImageData(0, 0, 64, 48).data, h = 7, n = 0;"
                + " for (var i = 0; i < d.length; i++) { if (d[i]) n++; h = (h * 31 + d[i]) | 0; } return n ? n + ':' + h : ''; }"
                + " var out = []; [['latin', 'A', 'B'], ['han', '\\u4e2d', '\\u6587'], ['kana', '\\u3042', '\\u30a4'],"
                + " ['hangul', '\\ud55c', '\\uad6d'], ['arabic', '\\u0639', '\\u0628'], ['hebrew', '\\u05d0', '\\u05d1'],"
                + " ['thai', '\\u0e01', '\\u0e02'], ['devanagari', '\\u0905', '\\u0915'], ['emoji', '\\ud83d\\ude00', '\\ud83d\\ude80']]"
                + ".forEach(function(p) { var a = ink(p[1]), b = ink(p[2]); out.push(p[0] + '=' + (a && b && a != b ? 1 : 0)); });"
                + " c.remove(); return out.join(' '); })()", value -> {
            Log.i(T, "writings " + (value == null ? "" : value.replace("\"", "")));
            js();
        });
    }

    /**
     * The WebView drawn through a RenderNode, whose canvas says it is hardware-accelerated, as Compose draws an AndroidView:
     * the node drawn into a bitmap of the app's has the same bar and body.
     */
    private void drawNode(int w, int h) {
        android.graphics.RenderNode node = new android.graphics.RenderNode("webview");
        node.setPosition(0, 0, w, h);
        android.graphics.RecordingCanvas rc = node.beginRecording(w, h);
        boolean hardware = rc.isHardwareAccelerated();
        web.draw(rc);
        node.endRecording();
        Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        new Canvas(b).drawRenderNode(node);
        int bar = b.getPixel(w / 2, Math.max(1, (int) (20 * getResources().getDisplayMetrics().density))) & 0xFFFFFF;
        int body = b.getPixel(w / 2, h - 10) & 0xFFFFFF;
        boolean ok = hardware && near(bar, 0xFFD200) && near(body, 0x1E78C8);
        Log.i(T, "draw-node " + (ok ? "ok" : "FAILED") + " hardware=" + hardware + " bar=" + hex(bar) + " body=" + hex(body));
    }

    private void js() {
        stage = 3;
        web.evaluateJavascript("(function(){ return 6 * 7; })()", value -> {
            Log.i(T, "js " + ("42".equals(value) ? "ok" : "FAILED") + " value=" + value);
            cookies();
        });
    }

    private void cookies() {
        stage = 4;
        CookieManager cm = CookieManager.getInstance();
        String c = cm.getCookie(base);
        Log.i(T, "cookies-manager " + (c != null && c.contains("megler=1") ? "ok" : "FAILED") + " cookie=" + c);
        cm.setCookie(base, "app=2; path=/");
        cm.flush();
        stage = 5;
        web.loadUrl(base + "/check-cookie");
    }

    private void checkCookiePage() {
        web.evaluateJavascript("document.body.textContent", value -> {
            boolean ok = value != null && value.contains("megler=1") && value.contains("app=2");
            Log.i(T, "cookies " + (ok ? "ok" : "FAILED") + " sent=" + value);
            // A navigation of the page's own, which the server redirects to the app's callback, as a login's last step.
            web.evaluateJavascript("location.href = '/login'; 0", null);
        });
    }

    /** Where the text field is on the screen, for the test to tap; then the field's focus and its text are watched. */
    private void input() {
        web.evaluateJavascript("(function(){ var r = document.getElementById('f').getBoundingClientRect();"
                + " return [r.left + r.width / 2, r.top + r.height / 2, window.devicePixelRatio].join(','); })()", value -> {
            String[] f = value.replace("\"", "").split(",");
            int[] at = new int[2];
            web.getLocationOnScreen(at);
            float dpr = Float.parseFloat(f[2]);
            int x = at[0] + Math.round(Float.parseFloat(f[0]) * dpr), y = at[1] + Math.round(Float.parseFloat(f[1]) * dpr);
            Log.i(T, "input-at " + x + "," + y + " dpr=" + dpr);
            watchInput(0, false);
        });
    }

    private void watchInput(final int tries, final boolean focused) {
        web.evaluateJavascript("(function(){ var f = document.getElementById('f');"
                + " return (document.activeElement === f ? 'focus:' : 'blur:') + f.value; })()", value -> {
            String v = value == null ? "" : value.replace("\"", "");
            boolean now = v.startsWith("focus:");
            if (now && !focused) Log.i(T, "input-focused ok");
            String text = v.substring(v.indexOf(':') + 1);
            if (text.equals("hello")) {
                Log.i(T, "input ok value=" + text);
                layers();
                return;
            }
            if (tries > 200) {
                Log.i(T, "input FAILED focused=" + now + " value=" + text);
                Log.i(T, "done");
                return;
            }
            main.postDelayed(() -> watchInput(tries + 1, focused || now), 300);
        });
    }

    /**
     * Layers that paint only part of themselves (LAYERS): their boxes are where the page says, in the window's pixels
     * ("layers-at"), for the test to look at in the picture; then the app waits for the test's key (KEYCODE_F12) to go on.
     */
    private void layers() {
        stage = 9;
        web.loadUrl(base + "/layers");
    }

    private void layersAt() {
        web.evaluateJavascript("(function(){ var d = window.devicePixelRatio, out = [];"
                + " ['box', 'inner', 'full'].forEach(function(id) { var r = document.getElementById(id).getBoundingClientRect();"
                + " out.push(id + '=' + Math.round(r.left * d) + ',' + Math.round(r.top * d) + ',' + Math.round(r.width * d) + ',' + Math.round(r.height * d)); });"
                + " return out.join(' '); })()", value -> {
            int[] at = new int[2];
            web.getLocationOnScreen(at);
            Log.i(T, "layers-at " + at[0] + "," + at[1] + " " + (value == null ? "" : value.replace("\"", "")));
        });
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent e) {
        if (stage == 10 && e.getKeyCode() == android.view.KeyEvent.KEYCODE_F12) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP) {
                stage = 11;
                dismiss();
            }
            return true;
        }
        // (The mouse's steps: F10 the wheel over the list, F9 the page taller than its WebView.)
        if (mouseWeb != null && (e.getKeyCode() == android.view.KeyEvent.KEYCODE_F10 || e.getKeyCode() == android.view.KeyEvent.KEYCODE_F9)) {
            if (e.getAction() == android.view.KeyEvent.ACTION_UP) {
                if (e.getKeyCode() == android.view.KeyEvent.KEYCODE_F10) mouseWheel();
                else mouseScroll();
            }
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    /**
     * The rows the overlay's WebView last drew a hardware-accelerated canvas through: the bitmap's of a frame drawn in software,
     * or, drawn on the graphics processor, the part of it its draw functor drew (0 when Chromium asked for no draw, as for a
     * WebView out of the window); -1 if none.
     */
    private static int drawnRows(WebView v) {
        try {
            java.lang.reflect.Field f = WebView.class.getDeclaredField("mMeglerBitmap");
            f.setAccessible(true);
            Bitmap b = (Bitmap) f.get(v);
            if (b != null || !onGraphicsProcessor()) return b != null ? b.getHeight() : -1;
            java.lang.reflect.Field asked = WebView.class.getDeclaredField("mMeglerFunctorAsked");
            java.lang.reflect.Field failed = WebView.class.getDeclaredField("mMeglerFunctorFailed");
            java.lang.reflect.Field part = WebView.class.getDeclaredField("mMeglerVisible");
            asked.setAccessible(true);
            failed.setAccessible(true);
            part.setAccessible(true);
            if (!asked.getBoolean(v)) return 0;
            return failed.getBoolean(v) ? -1 : ((android.graphics.Rect) part.get(v)).height();
        } catch (Exception e) {
            Log.w(T, "dismiss: " + e);
            return -1;
        }
    }

    /** Whether pages are drawn on the graphics processor here (megler.WebFunctors.on: the platform's draw functor). */
    private static boolean onGraphicsProcessor() {
        try {
            return (Boolean) Class.forName("megler.WebFunctors").getMethod("on").invoke(null);
        } catch (Exception e) {
            return false;
        }
    }

    /**
     * A second WebView over the first, in the same layout, as an app shows a banner, and 20000 rows tall, as a WebView sized
     * to its page is: its page loaded, drawn through a RenderNode its size (as Compose draws it) three times -- through a
     * bitmap of what the window shows of it, not of its 20000 rows -- then taken out of the layout and destroyed, and drawn
     * once more after that, as a draw that was under way when the banner was dismissed. The app goes on.
     */
    private void dismiss() {
        final WebView banner = new WebView(this);
        final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
        // As tall as a page sized to its content: far taller than the window, which shows its top.
        root.addView(banner, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, 20000));
        banner.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                main.postDelayed(() -> {
                    int w = banner.getWidth(), h = banner.getHeight();
                    for (int i = 0; i < 3; i++) drawThroughNode(banner, w, h);
                    // What it was drawn through: the part the window shows, not the 20000 rows.
                    int drawn = drawnRows(banner);
                    root.removeView(banner);
                    // Out of the window, and so with nothing to say what is seen: at most a screen's worth.
                    drawThroughNode(banner, w, h);
                    int detached = drawnRows(banner);
                    banner.destroy();
                    drawThroughNode(banner, w, h);
                    // (Drawn on the graphics processor, one out of the window may be given no draw at all: 0 rows.)
                    boolean ok = h == 20000 && drawn > 0 && drawn <= root.getHeight() && detached >= (onGraphicsProcessor() ? 0 : 1)
                            && detached <= getResources().getDisplayMetrics().heightPixels;
                    Log.i(T, "dismiss " + (ok ? "ok" : "FAILED") + " size=" + w + "x" + h + " drawn=" + drawn + " detached=" + detached + " window=" + root.getHeight());
                    fileInput();
                }, 500);
            }
        });
        banner.loadUrl(base + "/page");
    }

    /** What the upload page's script says of the file its input was given: "<name> <type> <size> <bytes read>". */
    final class Upload {
        @JavascriptInterface
        public void picked(String what) {
            String[] f = what.split(" ");
            boolean ok = f.length == 4 && f[0].equals("photo.png") && f[1].equals("image/png") && f[2].equals(f[3]) && !f[2].equals("0");
            Log.i(T, "file-input " + (ok ? "ok" : "FAILED") + " " + what);
            main.post(Main.this::popup);
        }
    }

    /*
     * An in-app message as Spotify's client messaging platform shows one (9.x, p.my3 and p.eyr): a WebView over the window,
     * set in from its edges, its page handed over with loadData (base64, so a data: URL), and an object "Android" whose
     * methods are overloaded (documentReady() and documentReady(String)) and take a boolean (callV2). The page says where its
     * touchable parts are -- CSS pixels, which the app multiplies by its DisplayMetrics.density -- and a filter round the
     * WebView keeps every touch outside them from it (Spotify's p.rxr, a swipe-to-dismiss filter: getX and getY against
     * those rectangles). The page's button calls callV2 when it is clicked. The test taps the button's middle (popup-at). The
     * message's container is raised by its elevation over a flat sibling added after it, which takes touches: the tap is the
     * raised one's, as on Android, where a pointer finds the children by Z.
     */
    private volatile float[] mPopupRects = new float[0];

    final class Messaging {
        @JavascriptInterface
        public void documentReady() {
            Log.i(T, "popup document-ready without rectangles");
        }

        @JavascriptInterface
        public void documentReady(String json) {
            float density = getResources().getDisplayMetrics().density;
            String[] f = json.replaceAll("[^0-9.,-]", " ").trim().split("[ ,]+");
            float[] r = new float[f.length];
            for (int i = 0; i < f.length; i++) r[i] = Float.parseFloat(f[i]) * density;
            mPopupRects = r;
            Log.i(T, "popup document-ready " + json + " density=" + density + " main=" + (Looper.myLooper() == Looper.getMainLooper()));
            main.post(() -> {
                if (r.length < 4) return;
                int[] at = new int[2];
                popupWeb.getLocationOnScreen(at);
                // The page's CSS pixel is the app's density in the WebView's pixels, as on Android: Chromium's scale is the display's.
                popupWeb.evaluateJavascript("window.devicePixelRatio", dpr -> {
                    Log.i(T, "popup-scale " + (Math.abs(Float.parseFloat(dpr) - density) < 0.01f ? "ok" : "FAILED") + " dpr=" + dpr + " density=" + density);
                    Log.i(T, "popup-at " + Math.round(at[0] + r[0] + r[3] / 2) + "," + Math.round(at[1] + r[1] + r[2] / 2));
                });
            });
        }

        @JavascriptInterface
        public void callV2(String id, String metadata, boolean dismiss) {
            Log.i(T, "popup " + ("open".equals(id) && metadata.contains("wrapped") && dismiss ? "ok" : "FAILED") + " id=" + id + " metadata=" + metadata
                    + " dismiss=" + dismiss + " main=" + (Looper.myLooper() == Looper.getMainLooper()));
            main.post(Main.this::mouse);
        }
    }

    /*
     * A mouse over WebViews, as Android has one (issues #97, #98, #104): a WebView as tall as its page in a list that scrolls
     * (a ScrollView, as GitHub's README in its RecyclerView), its page a button whose pointer and mouse events the page tells
     * the app (Pointer) and a paragraph of text. The test clicks the button with the left button (mouse-at): the page has
     * pointerdown, mousedown, pointerup, mouseup and click of a mouse; it right-clicks the text (mouse-text-at): Chromium's
     * menu for a mouse's selection, a window of its own over the app's; it turns the wheel over the WebView (mouse-wheel-at);
     * then a WebView whose page is taller than it (mouse-scroll-at): the wheel scrolls the page.
     */
    private android.widget.ScrollView mouseList;
    private final java.util.ArrayList<android.view.View> mouseHidden = new java.util.ArrayList<>();
    private WebView mouseWeb;
    private final StringBuilder mouseEvents = new StringBuilder();
    private volatile boolean mouseClicked;

    /** The list's WebView: what of the mouse it was given and whether it took it, in the log (mouse-view). */
    final class MouseWeb extends WebView {
        MouseWeb() { super(Main.this); }
        MouseWeb(android.content.Context c) { super(c); }

        private void say(String how, android.view.MotionEvent e, boolean took) {
            Log.i(T, "mouse-view " + how + " " + android.view.MotionEvent.actionToString(e.getAction()) + " at " + Math.round(e.getX()) + "," + Math.round(e.getY())
                    + " buttons=" + e.getButtonState() + " button=" + e.getActionButton() + " tool=" + e.getToolType(0) + " took=" + took);
        }

        @Override
        public boolean onTouchEvent(android.view.MotionEvent e) {
            boolean took = super.onTouchEvent(e);
            say("touch", e, took);
            return took;
        }

        @Override
        public boolean onGenericMotionEvent(android.view.MotionEvent e) {
            boolean took = super.onGenericMotionEvent(e);
            say("generic", e, took);
            return took;
        }

        @Override
        public boolean onHoverEvent(android.view.MotionEvent e) {
            boolean took = super.onHoverEvent(e);
            if (e.getActionMasked() != android.view.MotionEvent.ACTION_HOVER_MOVE) say("hover", e, took);
            return took;
        }
    }

    final class Pointer {
        @JavascriptInterface
        public void event(String what) {
            Log.i(T, "mouse-page " + what);
            if (what.startsWith("page-")) return;
            synchronized (mouseEvents) {
                if (mouseEvents.length() > 0) mouseEvents.append(' ');
                mouseEvents.append(what);
            }
            if (what.startsWith("click:") && !mouseClicked) {
                mouseClicked = true;
                String all;
                synchronized (mouseEvents) { all = mouseEvents.toString(); }
                // A mouse's click, as Android's Chromium makes it of ACTION_BUTTON_PRESS and _RELEASE: each event once, a mouse's.
                boolean ok = all.equals("pointerdown:mouse:0 mousedown:0 pointerup:mouse:0 mouseup:0 click:0");
                Log.i(T, "mouse-click " + (ok ? "ok" : "FAILED") + " events=" + all);
                main.postDelayed(Main.this::mouseText, 300);
            }
        }
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        Log.i(T, "window-focus " + focus);
    }

    private void mouse() {
        final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
        // (The steps' views before are hidden while the mouse's steps run, and shown again for the renderer's step after them.)
        for (int i = 0; i < root.getChildCount(); i++) {
            android.view.View v = root.getChildAt(i);
            if (v.getVisibility() == android.view.View.VISIBLE) { mouseHidden.add(v); v.setVisibility(android.view.View.GONE); }
        }
        android.util.TypedValue tv = new android.util.TypedValue();
        boolean has = getTheme().resolveAttribute(android.R.attr.listPreferredItemHeight, tv, true);
        // Chromium's wheel moves a notch by the theme's listPreferredItemHeight (WindowAndroid's mouse wheel scroll factor).
        Log.i(T, "mouse-wheel-factor " + (has ? tv.getDimension(getResources().getDisplayMetrics()) : 0f));
        // (A WebView filling the window, as a Capacitor app's; its context a tablet's, 640 dp wide and more, as a PC's window
        // is: Chromium's menu for a mouse's selection is its drop-down there, min_screen_width_bucket 2.)
        android.view.ContextThemeWrapper wide = new android.view.ContextThemeWrapper(this, android.R.style.Theme_DeviceDefault_Light);
        android.content.res.Configuration c = new android.content.res.Configuration(getResources().getConfiguration());
        c.smallestScreenWidthDp = Math.max(c.smallestScreenWidthDp, 640);
        c.screenWidthDp = Math.max(c.screenWidthDp, 640);
        wide.applyOverrideConfiguration(c);
        mouseWeb = new MouseWeb(wide);
        mouseWeb.getSettings().setJavaScriptEnabled(true);
        mouseWeb.addJavascriptInterface(new Pointer(), "pointer");
        mouseWeb.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                main.postDelayed(() -> at(mouseWeb, "b", "mouse-at"), 800);
                // (No click in a minute: said, and the steps after it go on.)
                main.postDelayed(() -> {
                    if (mouseClicked) return;
                    String all;
                    synchronized (mouseEvents) { all = mouseEvents.toString(); }
                    Log.i(T, "mouse-click FAILED no click; events=" + all);
                    mouseText();
                }, 60000);
            }
        });
        root.addView(mouseWeb, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        mouseWeb.loadUrl(base + "/mouse");
    }

    /** Where the element `id` of the page of `view` is on the screen, its middle: logged as "<what> x,y". */
    private void at(final WebView view, final String id, final String what) { at(view, id, what, 0); }
    private void at(final WebView view, final String id, final String what, final int tries) {
        view.evaluateJavascript("(function(){ var e = document.getElementById('" + id + "'); if (!e) return 'none ' + location.href + ' '"
                + " + document.readyState + ' ' + (document.documentElement ? document.documentElement.outerHTML.length : -1) + ' ' + document.title;"
                + " var r = e.getBoundingClientRect();"
                + " return [r.left + r.width / 2, r.top + r.height / 2, window.devicePixelRatio].join(','); })()", value -> {
            String[] f = (value == null ? "" : value).replace("\"", "").split(",");
            // (The page's element not there yet -- the script ran before the document had it: asked again.)
            if (f.length < 3) {
                if (tries == 0 || tries == 20) Log.i(T, what + " not yet: " + value);
                // (Two runs in five had the page without its elements for good after its load: loaded again, and said.)
                if (tries == 20) {
                    Log.w(T, what + ": the page is loaded again");
                    view.reload();
                }
                if (tries < 100) main.postDelayed(() -> at(view, id, what, tries + 1), 300);
                else Log.i(T, what + " FAILED no #" + id + " in the page: " + value);
                return;
            }
            int[] on = new int[2];
            view.getLocationOnScreen(on);
            float dpr = Float.parseFloat(f[2]);
            Log.i(T, what + " " + (on[0] + Math.round(Float.parseFloat(f[0]) * dpr)) + "," + (on[1] + Math.round(Float.parseFloat(f[1]) * dpr)));
        });
    }

    /** The text for the test's right-click; then, once the test has turned the wheel over the list, where the list is. */
    private void mouseText() {
        // (Its words selected first, as a drag of the left button selects them: the right-click is on a selection, whose menu
        // Chromium shows for a mouse as its drop-down.)
        mouseWeb.evaluateJavascript("(function(){ var s = window.getSelection(); s.removeAllRanges(); var r = document.createRange();"
                + " r.selectNodeContents(document.getElementById('t')); s.addRange(r); return s.toString().length; })()",
                n -> at(mouseWeb, "t", "mouse-text-at"));
    }

    /** Called by the test's key F10 (after the right-click): a WebView as tall as its page in a list, for the wheel. */
    private void mouseWheel() {
        final android.view.ViewGroup root = (android.view.ViewGroup) mouseWeb.getParent();
        root.removeView(mouseWeb);
        mouseWeb.destroy();
        int tall = 3 * root.getHeight();
        mouseList = new android.widget.ScrollView(this);
        mouseList.setBackgroundColor(0xFF202020);
        android.widget.LinearLayout column = new android.widget.LinearLayout(this);
        column.setOrientation(android.widget.LinearLayout.VERTICAL);
        android.view.View head = new android.view.View(this);
        head.setBackgroundColor(0xFF3060A0);
        column.addView(head, new android.widget.LinearLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, 60));
        mouseWeb = new MouseWeb();
        mouseWeb.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                main.postDelayed(() -> {
                    int[] on = new int[2];
                    mouseWeb.getLocationOnScreen(on);
                    Log.i(T, "mouse-wheel-at " + (on[0] + mouseWeb.getWidth() / 2) + "," + Math.max(on[1] + 200, 200) + " list-y=" + mouseList.getScrollY());
                }, 800);
            }
        });
        column.addView(mouseWeb, new android.widget.LinearLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, tall));
        android.view.View foot = new android.view.View(this);
        foot.setBackgroundColor(0xFF30A060);
        column.addView(foot, new android.widget.LinearLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, root.getHeight()));
        mouseList.addView(column);
        root.addView(mouseList, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        mouseWeb.loadUrl(base + "/mouse");
    }

    /** Called by the test's key F9 (after the wheel): what the list did, and a WebView whose page is taller than it. */
    private void mouseScroll() {
        Log.i(T, "mouse-wheel-list y=" + mouseList.getScrollY() + " web-y=" + mouseWeb.getScrollY());
        final android.view.ViewGroup root = (android.view.ViewGroup) mouseList.getParent();
        root.removeView(mouseList);
        mouseWeb.destroy();
        final WebView page = new WebView(this);
        page.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                main.postDelayed(() -> {
                    int[] on = new int[2];
                    page.getLocationOnScreen(on);
                    Log.i(T, "mouse-scroll-at " + (on[0] + page.getWidth() / 2) + "," + (on[1] + page.getHeight() / 2) + " y=" + page.getScrollY());
                    watchScroll(page, 0);
                }, 800);
            }
        });
        root.addView(page, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        page.loadUrl(base + "/long");
    }

    private void watchScroll(final WebView page, final int tries) {
        if (page.getScrollY() > 0 || tries > 100) {
            Log.i(T, "mouse-scroll " + (page.getScrollY() > 0 ? "ok" : "FAILED") + " y=" + page.getScrollY());
            // (The mouse's views go, the steps' before come back, and the renderer's step follows.)
            ((android.view.ViewGroup) page.getParent()).removeView(page);
            page.destroy();
            for (android.view.View v : mouseHidden) v.setVisibility(android.view.View.VISIBLE);
            mouseHidden.clear();
            mouseWeb = null;
            main.post(Main.this::renderer);
            return;
        }
        main.postDelayed(() -> watchScroll(page, tries + 1), 300);
    }

    private WebView popupWeb;
    private android.view.View popupFilter, popupUnder;

    /** Spotify's touch filter: a touch outside the page's rectangles (the WebView's pixels) is the filter's, never the WebView's. */
    final class PopupFilter extends android.widget.FrameLayout {
        PopupFilter() { super(Main.this); }

        @Override
        public boolean dispatchTouchEvent(android.view.MotionEvent e) {
            float[] r = mPopupRects;
            boolean inside = false;
            for (int i = 0; i + 3 < r.length; i += 4)
                if (e.getX() > r[i] && e.getY() > r[i + 1] && e.getX() < r[i] + r[i + 3] && e.getY() < r[i + 1] + r[i + 2]) inside = true;
            if (e.getActionMasked() == android.view.MotionEvent.ACTION_DOWN)
                Log.i(T, "popup-touch " + Math.round(e.getX()) + "," + Math.round(e.getY()) + (inside ? " inside" : " outside") + " the page's rectangles");
            return inside ? super.dispatchTouchEvent(e) : true;
        }
    }

    private static final String POPUP = "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>popup</title>"
            + "<style>body{margin:0;background:#121212;color:#fff;font:16px sans-serif}"
            + "#cards{height:160px;margin:24px;background:linear-gradient(90deg,#1db954,#509bf5);animation:spin 2s linear infinite}"
            + "@keyframes spin{from{transform:translateX(0)}to{transform:translateX(40px)}}"
            + "#go{display:block;margin:40px auto;width:160px;height:48px;border:0;border-radius:24px;background:#fff;color:#000}</style></head>"
            + "<body><p>Who is your top artist?</p><div id=\"cards\"></div><button id=\"go\">Show me</button><script>"
            + "Android.documentReady();"
            + "document.getElementById('go').addEventListener('click', function() {"
            + " Android.callV2('open', JSON.stringify({uri: 'spotify:wrapped'}), true); });"
            + "window.addEventListener('load', function() { var r = document.getElementById('go').getBoundingClientRect();"
            + " Android.documentReady(JSON.stringify([{mXPos: r.left, mYPos: r.top, mHeight: r.height, mWidth: r.width}])); });"
            + "</script></body></html>";

    private void popup() {
        final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
        popupWeb = new WebView(this);
        popupWeb.setBackgroundColor(0);
        popupWeb.getSettings().setJavaScriptEnabled(true);
        popupWeb.addJavascriptInterface(new Messaging(), "Android");
        popupWeb.setWebViewClient(new WebViewClient());
        PopupFilter filter = new PopupFilter();
        filter.addView(popupWeb, new android.widget.FrameLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        int inset = Math.round(24 * getResources().getDisplayMetrics().density);
        android.widget.FrameLayout.LayoutParams lp = new android.widget.FrameLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT);
        lp.setMargins(inset, inset * 2, inset, inset * 2);
        root.addView(filter, lp);
        popupFilter = filter;
        // The message's container raised over the window (its elevation, as a card's), and a sibling added after it that takes
        // any touch, flat: drawn under the raised one, and so, as on Android, never touched where the raised one is
        // (ViewGroup's buildTouchDispatchChildList orders the children by Z).
        filter.setElevation(8 * getResources().getDisplayMetrics().density);
        android.view.View under = new android.view.View(this);
        under.setOnClickListener(v -> Log.i(T, "popup-under FAILED: the flat view under the raised message took the tap"));
        popupUnder = under;
        root.addView(under, new android.widget.FrameLayout.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        String data = android.util.Base64.encodeToString(POPUP.getBytes(StandardCharsets.UTF_8), android.util.Base64.NO_WRAP);
        popupWeb.loadData(data, "text/html; charset=utf-8", "base64");
    }

    private WebView form;

    /*
     * Where the renderer runs (WebView.getWebViewRenderProcess: null in a single process). In a process of its own -- a 64-bit
     * Megler, or the app's flag webview-multiprocess -- it is ended (WebViewRenderProcess.terminate), and the WebView the app
     * watches is told onRenderProcessGone, not crashed; the app destroys it, as Android asks, and a new WebView's page is
     * drawn by a new renderer. The form's WebView, whose client would not take the end, is let go first: an unhandled end
     * ends the app, as on Android.
     */
    private void renderer() {
        android.webkit.WebViewRenderProcess rp = web.getWebViewRenderProcess();
        Log.i(T, "render-process " + (rp != null ? "apart" : "none"));
        if (rp == null) {
            Log.i(T, "done");
            return;
        }
        if (form != null) {
            ((android.view.ViewGroup) form.getParent()).removeView(form);
            form.destroy();
            form = null;
        }
        // (And the popup's WebView, likewise, with what it brought over the window.)
        if (popupWeb != null) {
            final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
            root.removeView(popupFilter);
            root.removeView(popupUnder);
            popupWeb.destroy();
            popupWeb = null;
        }
        stage = 20;
        Log.i(T, "terminate " + rp.terminate());
    }

    /* After the renderer's end (onRenderProcessGone): a new WebView, whose page a new renderer draws. */
    private void again() {
        final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
        root.removeView(web);
        web.destroy();
        web = new WebView(this);
        web.getSettings().setJavaScriptEnabled(true);
        web.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                Log.i(T, "renderer-again " + (url.endsWith("/page") && view.getWebViewRenderProcess() != null ? "ok" : "FAILED") + " title=" + view.getTitle());
                Log.i(T, "done");
            }
        });
        root.addView(web, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        web.loadUrl(base + "/page");
    }

    /**
     * A page's <input type=file> in a WebView the app gives no chrome client, over the window, as an app shows a web form: its
     * middle said (file-at) for the test to tap. The platform opens the phone's picker for it (megler.Pickers' chrome client,
     * where Android's WebView with no client answers a file input with nothing), and the page reads the file Chromium was
     * handed -- its name, its type and its bytes, through the picked file's content: URI -- and tells the app (Upload).
     */
    private void fileInput() {
        form = new WebView(this);
        final android.view.ViewGroup root = (android.view.ViewGroup) web.getParent();
        form.getSettings().setJavaScriptEnabled(true);
        form.addJavascriptInterface(new Upload(), "upload");
        form.setWebViewClient(new WebViewClient() {
            boolean once;

            @Override
            public void onPageFinished(WebView view, String url) {
                if (once) return;
                once = true;
                main.postDelayed(() -> {
                    int[] at = new int[2];
                    form.getLocationOnScreen(at);
                    Log.i(T, "file-at " + (at[0] + form.getWidth() / 2) + "," + (at[1] + form.getHeight() / 2) + " chrome-client=" + form.getWebChromeClient());
                }, 800);
            }
        });
        root.addView(form, new android.view.ViewGroup.LayoutParams(android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
        form.loadUrl(base + "/upload");
    }

    private static void drawThroughNode(WebView view, int w, int h) {
        android.graphics.RenderNode node = new android.graphics.RenderNode("banner");
        node.setPosition(0, 0, Math.max(1, w), Math.max(1, h));
        android.graphics.RecordingCanvas rc = node.beginRecording(Math.max(1, w), Math.max(1, h));
        view.draw(rc);
        node.endRecording();
    }

    private static boolean near(int a, int b) {
        for (int s = 0; s < 24; s += 8) if (Math.abs(((a >> s) & 255) - ((b >> s) & 255)) > 8) return false;
        return true;
    }

    private static String hex(int rgb) { return String.format("#%06x", rgb & 0xFFFFFF); }

    @Override
    protected void onDestroy() {
        Log.i(T, "onDestroy");
        if (web != null) web.destroy();
        if (server != null) server.close();
        super.onDestroy();
    }

    /** The app's own HTTP server on 127.0.0.1: the pages, the cookie the WebView sends back, and the login's redirect. */
    final class Server implements Runnable {
        final ServerSocket socket;
        final int port;
        private volatile boolean closed;

        Server() throws Exception {
            socket = new ServerSocket(0, 16, InetAddress.getByName("127.0.0.1"));
            port = socket.getLocalPort();
            Thread t = new Thread(this, "page-server");
            t.setDaemon(true);
            t.start();
            Log.i(T, "server on " + port);
        }

        void close() {
            closed = true;
            try { socket.close(); } catch (Exception e) { }
        }

        public void run() {
            while (!closed) {
                final Socket s;
                try {
                    s = socket.accept();
                } catch (Exception e) {
                    if (!closed) Log.w(T, "accept: " + e);
                    return;
                }
                Thread t = new Thread(() -> serve(s), "page-request");
                t.setDaemon(true);
                t.start();
            }
        }

        private void serve(Socket s) {
            try {
                BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), StandardCharsets.ISO_8859_1));
                String line = in.readLine();
                if (line == null) { s.close(); return; }
                String cookie = "";
                String h;
                while ((h = in.readLine()) != null && !h.isEmpty()) {
                    if (h.regionMatches(true, 0, "Cookie:", 0, 7)) cookie = h.substring(7).trim();
                }
                String[] parts = line.split(" ");
                String path = parts.length > 1 ? parts[1] : "/";
                Log.i(T, "request " + parts[0] + " " + path + " cookie=" + cookie);
                OutputStream out = s.getOutputStream();
                if (path.equals("/page")) {
                    send(out, "200 OK", "text/html; charset=utf-8", PAGE, "Set-Cookie: megler=1; Path=/\r\n");
                } else if (path.equals("/check-cookie")) {
                    send(out, "200 OK", "text/html; charset=utf-8", "<!DOCTYPE html><html><body style=\"background:#1e78c8\">cookie=" + cookie + "</body></html>", "");
                } else if (path.equals("/upload")) {
                    send(out, "200 OK", "text/html; charset=utf-8", UPLOAD, "");
                } else if (path.equals("/mouse")) {
                    send(out, "200 OK", "text/html; charset=utf-8", MOUSE, "");
                } else if (path.equals("/long")) {
                    send(out, "200 OK", "text/html; charset=utf-8", LONG, "");
                } else if (path.equals("/layers")) {
                    send(out, "200 OK", "text/html; charset=utf-8", LAYERS, "");
                } else if (path.equals("/login")) {
                    send(out, "302 Found", "text/html", "<html><body>redirecting</body></html>", "Location: meglertest://callback?code=abc123\r\n");
                } else {
                    send(out, "404 Not Found", "text/plain", "not found", "");
                }
                s.close();
            } catch (Exception e) {
                Log.w(T, "serve: " + e);
            }
        }

        private void send(OutputStream out, String status, String type, String body, String extra) throws java.io.IOException {
            byte[] b = body.getBytes(StandardCharsets.UTF_8);
            String head = "HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + b.length + "\r\nCache-Control: no-store\r\n"
                    + extra + "Connection: close\r\n\r\n";
            out.write(head.getBytes(StandardCharsets.ISO_8859_1));
            out.write(b);
            out.flush();
        }
    }

    /**
     * Layers of Chromium's own (will-change) that paint only part of themselves, as a Material checkbox does (a 48-pixel input
     * that paints nothing round an 18-pixel box: #box), or a box in the middle of an empty layer (#inner), and one that paints
     * all of itself (#full). A page drawn in software (the platform's software table) drew each of the first two squeezed into
     * what it paints while Chromium's HitTestOpaqueness was on (megler.WebViewFlags).
     */
    private static final String LAYERS = "<!DOCTYPE html><html><head>"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>layers</title>"
            + "<style>html, body { margin: 0; background: #fff; }"
            + " #check { position: absolute; left: 40px; top: 40px; width: 48px; height: 48px; will-change: transform, opacity; }"
            + " #check input { position: absolute; left: 0; top: 0; width: 48px; height: 48px; margin: 0; opacity: 0; }"
            + " #box { position: absolute; left: 15px; top: 15px; width: 18px; height: 18px; background: #d01f7a; }"
            + " #plain { position: absolute; left: 40px; top: 120px; width: 160px; height: 100px; will-change: transform; }"
            + " #inner { position: absolute; left: 40px; top: 20px; width: 60px; height: 60px; background: #1f7ad0; }"
            + " #full { position: absolute; left: 240px; top: 120px; width: 100px; height: 100px; will-change: transform; background: #1fd07a; }</style>"
            + "</head><body><div id=\"check\"><input type=\"checkbox\"><div id=\"box\"></div></div>"
            + "<div id=\"plain\"><div id=\"inner\"></div></div><div id=\"full\"></div></body></html>";

    /**
     * A page no taller than its WebView (as a README sized to its content): a button that tells the app each pointer and mouse
     * event it has, with its pointer type and button (Pointer), and a paragraph of text.
     */
    private static final String MOUSE = "<!DOCTYPE html><html><head>"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>mouse</title>"
            + "<style>html, body { margin: 0; height: 100%; overflow: hidden; background: #fff; font: 20px sans-serif; }"
            + " #b { position: absolute; left: 20px; top: 20px; width: 160px; height: 48px; }"
            + " #t { position: absolute; left: 20px; top: 100px; width: 260px; margin: 0; }</style></head>"
            + "<body><button id=\"b\">Card</button><p id=\"t\">Select these words with the mouse</p><script>"
            + "var b = document.getElementById('b');"
            + "['pointerdown', 'pointerup'].forEach(function(n) { b.addEventListener(n, function(e) { pointer.event(n + ':' + e.pointerType + ':' + e.button); }); });"
            + "['mousedown', 'mouseup', 'click'].forEach(function(n) { b.addEventListener(n, function(e) { pointer.event(n + ':' + e.button); }); });"
            // (where the page has the pointer: the first move over it, and each press anywhere, with what is under it)
            + "var moved = false; document.addEventListener('mousemove', function(e) { if (!moved) { moved = true;"
            + " pointer.event('page-mousemove:' + e.clientX + ',' + e.clientY); } });"
            + "['pointerdown', 'mousedown', 'contextmenu'].forEach(function(n) { document.addEventListener(n, function(e) {"
            + " pointer.event('page-' + n + ':' + e.clientX + ',' + e.clientY + ':' + (e.target.id || e.target.tagName)); }, true); });"
            + "</script></body></html>";

    /** A page three times as tall as its WebView, for the wheel to scroll. */
    private static final String LONG = "<!DOCTYPE html><html><head>"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>long</title>"
            + "<style>html, body { margin: 0; background: linear-gradient(#ffd200, #1e78c8); height: 300vh; }</style></head>"
            + "<body></body></html>";

    /** A form of one file input, as big as the page; what it is given is read whole and told to the app (Upload). */
    private static final String UPLOAD = "<!DOCTYPE html><html><head>"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>upload</title>"
            + "<style>html, body { margin: 0; height: 100%; background: #fff; }"
            + " #up { position: absolute; left: 0; top: 0; width: 100%; height: 100%; }</style></head>"
            + "<body><input id=\"up\" type=\"file\" accept=\"image/*\"><script>"
            + "document.getElementById('up').onchange = function() { var f = this.files[0];"
            + " if (!f) { upload.picked('none'); return; } var r = new FileReader();"
            + " r.onload = function() { upload.picked(f.name + ' ' + f.type + ' ' + f.size + ' ' + r.result.byteLength); };"
            + " r.onerror = function() { upload.picked(f.name + ' unreadable ' + r.error); }; r.readAsArrayBuffer(f); };"
            + "</script></body></html>";

    /**
     * The page: a yellow bar along the top, blue below, a text field, and under it a line in the writing of Chinese,
     * Japanese, Korean, Arabic, Hebrew, Thai and Hindi and an emoji (#w: for the picture; writings() is the check); its
     * script names the page and tells the app.
     */
    private static final String PAGE = "<!DOCTYPE html><html><head>"
            + "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>start</title>"
            + "<style>html, body { margin: 0; height: 100%; background: #1e78c8; color: #fff; font: 20px sans-serif; }"
            + " #bar { position: absolute; left: 0; top: 0; width: 100%; height: 40px; background: #ffd200; }"
            + " #f { position: absolute; left: 20px; top: 120px; width: 200px; height: 40px; font-size: 20px; }"
            + " #w { position: absolute; left: 20px; top: 180px; font-size: 16px; white-space: nowrap; }</style></head>"
            + "<body><div id=\"bar\"></div><input id=\"f\" type=\"text\" value=\"\">"
            + "<div id=\"w\">&#x4e2d;&#x6587; &#x65e5;&#x672c;&#x8a9e; &#xd55c;&#xad6d;&#xc5b4; &#x639;&#x631;&#x628;&#x64a;"
            + " &#x5e2;&#x5d1;&#x5e8;&#x5d9;&#x5ea; &#xe44;&#xe17;&#xe22; &#x939;&#x93f;&#x928;&#x94d;&#x926;&#x940; &#x1f600;</div>"
            + "<script>document.title = 'loaded'; if (window.megler) megler.report(document.title);</script>"
            + "</body></html>";
}
