package megler;

import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.webkit.ValueCallback;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import org.json.JSONException;
import org.json.JSONObject;

/** Ordered profile operations, including calls made before the first WebView exists. */
public final class AuroraWebViewProfile {
    private static final ExecutorService worker = Executors.newSingleThreadExecutor(task -> {
        Thread thread = new Thread(task, "AuroraWebViewProfile");
        thread.setDaemon(true);
        return thread;
    });

    private AuroraWebViewProfile() {}

    public static JSONObject command(String action) {
        try {
            return new JSONObject().put("action", action);
        } catch (JSONException failure) {
            throw new IllegalArgumentException("Invalid WebView profile action", failure);
        }
    }

    private static JSONObject execute(JSONObject request) {
        String reply = Native.webViewProfileRequest(request.toString());
        try {
            JSONObject result = reply == null ? null : new JSONObject(reply);
            if (result == null || !result.getBoolean("ok"))
                throw new IllegalStateException("Native WebView profile operation failed");
            return result;
        } catch (JSONException failure) {
            throw new IllegalStateException("Invalid native WebView profile response", failure);
        }
    }

    private static <T> T await(Future<T> future) {
        try {
            return future.get();
        } catch (InterruptedException failure) {
            Thread.currentThread().interrupt();
            throw new IllegalStateException("Interrupted WebView profile operation", failure);
        } catch (ExecutionException failure) {
            throw new IllegalStateException("WebView profile operation failed", failure.getCause());
        }
    }

    public static JSONObject request(JSONObject request) {
        return await(worker.submit(() -> execute(request)));
    }

    public static JSONObject requestCookie(JSONObject request) {
        try {
            return request(request);
        } catch (IllegalStateException failure) {
            Log.w("AuroraWebView", "Native cookie operation failed", failure);
            return null;
        }
    }

    public static void awaitCookies() {
        // Completion does not depend on the Android UI queue, so synchronous getters and navigation cannot deadlock it.
        await(worker.submit(() -> null));
    }

    public static void change(JSONObject request, ValueCallback<Boolean> callback) {
        Looper looper = Looper.myLooper();
        if (callback != null && looper == null)
            throw new IllegalStateException("Cookie callback requires a Looper on the calling thread");
        Handler handler = callback == null ? null : new Handler(looper);
        worker.execute(() -> {
            boolean success;
            try {
                success = execute(request).getBoolean("value");
            } catch (IllegalStateException | JSONException failure) {
                Log.w("AuroraWebView", "Native cookie operation failed");
                success = false;
            }
            final boolean result = success;
            Log.i("AuroraWebView", result ? "Native cookie operation completed" : "Native cookie operation returned false");
            if (handler != null && !handler.post(() -> callback.onReceiveValue(result)))
                Log.w("AuroraWebView", "Cookie callback Looper has stopped");
        });
    }

    public static void setCookie(String url, String value, ValueCallback<Boolean> callback) {
        if (url == null || value == null) throw new IllegalArgumentException("Cookie URL and value are required");
        try {
            change(command("setCookie").put("url", url).put("value", value), callback);
        } catch (JSONException failure) {
            throw new IllegalArgumentException("Invalid cookie request", failure);
        }
    }
}
