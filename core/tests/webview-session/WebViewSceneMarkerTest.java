package android.graphics;

import megler.Gfx;
import megler.Native;

public final class WebViewSceneMarkerTest {
    public static void main(String[] args) {
        Native.nativeUi = false;
        RecordingCanvas canvas = new RecordingCanvas(null, 1, 800, 480);
        try {
            if (!canvas.drawAuroraNativeControl(Gfx.CONTROL_WEBVIEW, 0, 0, 800, 480, 0, 2, 1, 0))
                throw new AssertionError("Android-only mode dropped the WebView GPU scene marker");
            if (canvas.drawAuroraNativeControl(Gfx.CONTROL_CHECKBOX, 0, 0, 24, 24, 0, 2, 0, 0))
                throw new AssertionError("Android-only mode enabled native widget markers");
            canvas.meglerSoftware(true);
            if (canvas.drawAuroraNativeControl(Gfx.CONTROL_WEBVIEW, 0, 0, 800, 480, 0, 2, 1, 0))
                throw new AssertionError("Software canvas accepted the WebView GPU scene marker");
        } finally {
            canvas.meglerRelease();
        }
    }
}
