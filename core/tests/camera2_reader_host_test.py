"""Exercise Camera2 ImageReader buffer ownership on host."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/hardware/camera2/impl/MeglerCameraDevice.java").read_text(
    encoding="utf-8"
)
start = source.index("    private boolean give(")
end = source.index("\n    /**", start)
method = source[start:end].replace("megler.CameraNative", "CameraNative")
prefix = r"""
import java.nio.ByteBuffer;

public class Camera2ReaderHarness {
    static final String TAG = "Camera2";
    final String mId = "test";
    boolean mSaidSize;
    final Stats mStats = new Stats();
    static final class Stats { long images, imageNs; }
    static final class Log { static void w(String tag, String message) {} }
    static final class ImageFormat {
        static final int JPEG = 256, YUV_420_888 = 35, NV21 = 17;
    }
    static final class CameraNative {
        static int result;
        static int copyFrameTo(long h, ByteBuffer buffer, int format) {
            if (result == 2) throw new IllegalStateException("copy failed");
            return result == 1 ? -1 : 0;
        }
    }
    static final class CaptureRequest {}
    static final class Surface { ImageReader meglerImageReader; }
    static final class ImageReader {
        int outstanding, queued;
        int getImageFormat() { return ImageFormat.YUV_420_888; }
        int getWidth() { return 4; }
        int getHeight() { return 4; }
        ByteBuffer meglerDequeue() {
            if (outstanding != 0) return null;
            outstanding++;
            return ByteBuffer.allocateDirect(24);
        }
        void meglerCancel(ByteBuffer data) { outstanding--; }
        void meglerQueue(ByteBuffer data, long timestamp) { outstanding--; queued++; }
    }
    static boolean takesYuv(ImageReader reader) { return reader.getImageFormat() == ImageFormat.YUV_420_888; }
    boolean jpeg(long h, ImageReader reader, int w, int hgt, long timestamp, CaptureRequest request) {
        throw new AssertionError("unexpected JPEG");
    }
"""
suffix = r"""
    static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        Camera2ReaderHarness camera = new Camera2ReaderHarness();
        Surface target = new Surface();
        target.meglerImageReader = new ImageReader();
        CameraNative.result = 1;
        check(!camera.give(1, target, 4, 4, 1, null), "copy failure was accepted");
        check(target.meglerImageReader.outstanding == 0, "failed copy leaked buffer");
        CameraNative.result = 2;
        try {
            camera.give(1, target, 4, 4, 2, null);
            throw new AssertionError("copy exception not propagated");
        } catch (IllegalStateException expected) {}
        check(target.meglerImageReader.outstanding == 0, "copy exception leaked buffer");
        CameraNative.result = 0;
        check(camera.give(1, target, 4, 4, 3, null), "next frame was not delivered");
        check(target.meglerImageReader.outstanding == 0 && target.meglerImageReader.queued == 1,
              "successful frame not queued");
        System.out.println("Camera2ReaderHarness: PASS");
    }
}
"""
java = out / "Camera2ReaderHarness.java"
java.write_text(prefix + method + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(java)], check=True)
subprocess.run(["java", "-cp", str(out), "Camera2ReaderHarness"], check=True)
