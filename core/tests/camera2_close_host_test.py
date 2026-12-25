"""Exercise Camera2 close called from its own frame thread."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/hardware/camera2/impl/MeglerCameraDevice.java").read_text(
    encoding="utf-8"
)
start = source.index("    @Override public void close()")
end = source.index("\n    // ---------------------------------------------------------------- the stream", start)
method = source[start:end].replace("@Override public", "public").replace("megler.CameraNative", "CameraNative")
start = source.index("    private boolean stream(")
end = source.index("\n    private void run()", start)
stream = source[start:end].replace("megler.CameraNative", "CameraNative")
prefix = r"""
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.Executor;

public class Camera2CloseHarness {
    static final String TAG = "Camera2";
    final Object mLock = new Object();
    final String mId = "test";
    boolean mClosed, mTorch;
    long mHandle = 1;
    Session mSession;
    Thread mThread;
    Preview mPreview;
    Size mStreaming;
    final Size[] mSizes = { new Size(4, 4) };
    final Executor mExecutor = Runnable::run;
    final Callback mCallback = new Callback();
    static final class Session { void closeQuietly() {} }
    static final class CaptureRequest {
        static final Object CONTROL_AE_TARGET_FPS_RANGE = new Object();
        Object get(Object key) { return null; }
    }
    static final class Range {
        Object getUpper() { return null; }
    }
    static final class Size {
        final int width, height;
        Size(int width, int height) { this.width = width; this.height = height; }
        int getWidth() { return width; }
        int getHeight() { return height; }
    }
    Size wantedSize(Session session) { return mSizes[0]; }
    void run() {}
    static final class Preview extends Thread {
        final CountDownLatch started = new CountDownLatch(1), exit = new CountDownLatch(1);
        volatile boolean stopRequested;
        public void run() {
            started.countDown();
            try { exit.await(); } catch (InterruptedException e) { throw new AssertionError(e); }
        }
        void finish() {
            requestStop();
            try { join(2000); } catch (InterruptedException e) { throw new AssertionError(e); }
        }
        void requestStop() { stopRequested = true; }
    }
    static final class Callback {
        final CountDownLatch closed = new CountDownLatch(1);
        void onClosed(Camera2CloseHarness camera) { closed.countDown(); }
    }
    static final class Log {
        static void i(String tag, String message) {}
        static void w(String tag, String message) {}
    }
    static final class CameraNative {
        static volatile boolean closed;
        static CountDownLatch starting, allowStart;
        static void torch(long h, boolean enabled) {}
        static void stop(long h) {}
        static void close(long h) { closed = true; }
        static boolean start(long h, int width, int height, int fps) {
            if (starting != null) {
                starting.countDown();
                try { allowStart.await(); } catch (InterruptedException e) { throw new AssertionError(e); }
            }
            if (closed) throw new AssertionError("start used closed camera");
            return true;
        }
    }
"""
suffix = r"""
    public static void main(String[] args) throws Exception {
        Camera2CloseHarness camera = new Camera2CloseHarness();
        CountDownLatch returned = new CountDownLatch(1), exit = new CountDownLatch(1);
        camera.mThread = new Thread(() -> {
            camera.close();
            returned.countDown();
            try { exit.await(); } catch (InterruptedException e) { throw new AssertionError(e); }
        });
        camera.mThread.start();
        if (!returned.await(5, TimeUnit.SECONDS)) throw new AssertionError("close blocked its worker");
        boolean closedTooEarly = CameraNative.closed;
        exit.countDown();
        if (!camera.mCallback.closed.await(5, TimeUnit.SECONDS)) throw new AssertionError("no close callback");
        if (closedTooEarly) throw new AssertionError("native camera closed while its worker was running");
        if (!CameraNative.closed) throw new AssertionError("native camera not closed");
        CameraNative.closed = false;
        Camera2CloseHarness previewCamera = new Camera2CloseHarness();
        Preview preview = new Preview();
        previewCamera.mPreview = preview;
        preview.start();
        if (!preview.started.await(5, TimeUnit.SECONDS)) throw new AssertionError("preview did not start");
        previewCamera.close();
        closedTooEarly = CameraNative.closed;
        if (!preview.stopRequested) throw new AssertionError("preview stop not requested");
        preview.exit.countDown();
        if (!previewCamera.mCallback.closed.await(5, TimeUnit.SECONDS)) throw new AssertionError("no preview close callback");
        if (closedTooEarly) throw new AssertionError("native camera closed while preview was running");
        if (!CameraNative.closed) throw new AssertionError("preview camera not closed");
        CameraNative.closed = false;
        CameraNative.starting = new CountDownLatch(1);
        CameraNative.allowStart = new CountDownLatch(1);
        Camera2CloseHarness startingCamera = new Camera2CloseHarness();
        Thread starter = new Thread(() -> startingCamera.stream(new Session(), new CaptureRequest()));
        starter.start();
        if (!CameraNative.starting.await(5, TimeUnit.SECONDS)) throw new AssertionError("stream did not start");
        Thread closer = new Thread(startingCamera::close);
        closer.start();
        boolean closedDuringStart = startingCamera.mCallback.closed.await(250, TimeUnit.MILLISECONDS);
        CameraNative.allowStart.countDown();
        starter.join(5000);
        closer.join(5000);
        if (!startingCamera.mCallback.closed.await(5, TimeUnit.SECONDS)) throw new AssertionError("start race not closed");
        if (closedDuringStart) throw new AssertionError("native camera closed while start was running");
        if (starter.isAlive() || closer.isAlive()) throw new AssertionError("start or close blocked");
        System.out.println("Camera2CloseHarness: PASS");
    }
}
"""
java = out / "Camera2CloseHarness.java"
java.write_text(prefix + method + stream + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(java)], check=True)
subprocess.run(["java", "-cp", str(out), "Camera2CloseHarness"], check=True)
