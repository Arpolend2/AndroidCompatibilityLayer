"""Exercise Camera preview frame failure recovery without a device.

Usage: python3 core/tests/camera_preview_host_test.py <repo-root> <scratch-dir>
"""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/hardware/Camera.java").read_text(encoding="utf-8")
start = source.index("        private void deliver()")
end = source.index("\n    private class EventHandler", start)
method = source[start:end].rsplit("\n    }", 1)[0].replace("megler.CameraNative", "CameraNative")
prefix = r"""
import java.util.ArrayList;
public class CameraPreviewHarness {
    static final String TAG = "Camera";
    static final int CAMERA_MSG_PREVIEW_FRAME = 1;
    final Object mLock = new Object();
    int mCameraId;
    boolean mFrameInFlight, mWithBuffer;
    final ArrayList<byte[]> mCallbackBuffers = new ArrayList<>();
    interface PreviewCallback {}
    PreviewCallback mPreviewCallback = new PreviewCallback() {};
    Handler mEventHandler = new Handler();
    Preview mPreview = new Preview();
    static class Log { static void w(String tag, String message) {} static void e(String tag, String message) {} }
    static class CameraNative {
        static boolean fail;
        static int frameSize(long h) { return (2 << 16) | 2; }
        static int frameBytes(int w, int h, int format) { return w * h; }
        static int copyFrame(long h, byte[] data, int format) { return fail ? -1 : 0; }
    }
    static class Handler {
        boolean reject;
        int sent;
        Object obtainMessage(int type, byte[] data) { return new Object(); }
        boolean sendMessage(Object message) { if (reject) return false; sent++; return true; }
    }
    class Preview {
        long h;
        int format;
"""
suffix = r"""
    }
    static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        CameraPreviewHarness camera = new CameraPreviewHarness();
        CameraNative.fail = true;
        camera.mPreview.deliver();
        check(!camera.mFrameInFlight, "copy failure left callback blocked");
        CameraNative.fail = false;
        camera.mEventHandler.reject = true;
        camera.mPreview.deliver();
        check(!camera.mFrameInFlight, "handler rejection left callback blocked");
        camera.mEventHandler.reject = false;
        camera.mPreview.deliver();
        check(camera.mFrameInFlight && camera.mEventHandler.sent == 1, "next frame not delivered");
        camera.mFrameInFlight = false;
        camera.mEventHandler = null;
        camera.mPreview.deliver();
        check(!camera.mFrameInFlight, "missing handler left callback blocked");
        camera.mEventHandler = new Handler();
        camera.mWithBuffer = true;
        byte[] buffer = new byte[4];
        camera.mCallbackBuffers.add(buffer);
        CameraNative.fail = true;
        camera.mPreview.deliver();
        check(camera.mCallbackBuffers.size() == 1 && camera.mCallbackBuffers.get(0) == buffer,
              "copy failure lost caller buffer");
        CameraNative.fail = false;
        camera.mEventHandler.reject = true;
        camera.mPreview.deliver();
        check(camera.mCallbackBuffers.size() == 1 && camera.mCallbackBuffers.get(0) == buffer,
              "handler rejection lost caller buffer");
        camera.mEventHandler.reject = false;
        camera.mPreview.deliver();
        check(camera.mCallbackBuffers.isEmpty() && camera.mEventHandler.sent == 1,
              "caller buffer not delivered after retry");
        System.out.println("CameraPreviewHarness: PASS");
    }
}
"""
java = out / "CameraPreviewHarness.java"
java.write_text(prefix + method + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(java)], check=True)
subprocess.run(["java", "-cp", str(out), "CameraPreviewHarness"], check=True)
