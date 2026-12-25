"""Exercise the merged Camera2 JPEG request path on host."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/hardware/camera2/impl/MeglerCameraDevice.java").read_text(
    encoding="utf-8"
)
start = source.index("    private boolean jpeg(")
end = source.index("\n    /**", start)
method = source[start:end].replace("megler.CameraNative", "CameraNative")
prefix = r"""
import java.io.OutputStream;

public class Camera2JpegHarness {
    static final String TAG = "Camera2";
    final String mId = "test";
    final Size[] mSizes = { new Size(640, 480) };
    static final class Size {
        int width, height;
        Size(int w, int h) { width = w; height = h; }
        int getWidth() { return width; }
        int getHeight() { return height; }
    }
    static final class Log {
        static void w(String tag, String message) {}
        static void e(String tag, String message) {}
    }
    static final class CaptureRequest {
        static final Object JPEG_ORIENTATION = new Object(), JPEG_QUALITY = new Object();
        int rotation;
        byte quality;
        Object get(Object key) {
            if (key == JPEG_ORIENTATION) return Integer.valueOf(rotation);
            return Byte.valueOf(quality);
        }
    }
    static final class CameraNative {
        static boolean accept = true;
        static int rotation;
        static boolean render(long h, Bitmap bitmap, int rot, boolean mirror) {
            rotation = rot;
            return accept;
        }
    }
    static final class ImageReader {
        int width = 640, height = 480, count;
        boolean accept = true;
        long lastTimestamp;
        int getWidth() { return width; }
        int getHeight() { return height; }
        boolean meglerQueueJpeg(byte[] data, long timestamp) {
            if (!accept) return false;
            if (data.length == 0) throw new AssertionError("empty JPEG");
            count++;
            lastTimestamp = timestamp;
            return true;
        }
    }
    static final class Bitmap {
        static final class Config { static final Config ARGB_8888 = new Config(); }
        static final class CompressFormat { static final CompressFormat JPEG = new CompressFormat(); }
        static boolean compressSuccess = true;
        static int quality, scaledWidth, scaledHeight, recycled;
        static Bitmap createBitmap(int width, int height, Config config) { return new Bitmap(); }
        static Bitmap createScaledBitmap(Bitmap bitmap, int width, int height, boolean filter) {
            scaledWidth = width;
            scaledHeight = height;
            return new Bitmap();
        }
        boolean compress(CompressFormat format, int value, OutputStream out) {
            quality = value;
            try { out.write(42); } catch (java.io.IOException e) { throw new AssertionError(e); }
            return compressSuccess;
        }
        void recycle() { recycled++; }
    }
"""
suffix = r"""
    static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        Camera2JpegHarness camera = new Camera2JpegHarness();
        ImageReader reader = new ImageReader();
        CaptureRequest request = new CaptureRequest();
        request.rotation = 90;
        request.quality = (byte) 200;
        check(camera.jpeg(1, reader, 640, 480, 123, request), "JPEG request failed");
        check(CameraNative.rotation == 90 && Bitmap.scaledWidth == 480 && Bitmap.scaledHeight == 640,
              "orientation or output size");
        check(Bitmap.quality == 100 && Bitmap.recycled == 2 && reader.lastTimestamp == 123,
              "quality, cleanup or timestamp");
        CameraNative.accept = false;
        check(!camera.jpeg(1, reader, 640, 480, 124, request), "failed capture accepted");
        check(Bitmap.recycled == 3 && reader.count == 1, "failed capture cleanup");
        CameraNative.accept = true;
        Bitmap.compressSuccess = false;
        check(!camera.jpeg(1, reader, 640, 480, 125, request), "failed compression accepted");
        check(Bitmap.recycled == 5 && reader.count == 1, "failed compression cleanup");
        Bitmap.compressSuccess = true;
        reader.accept = false;
        check(!camera.jpeg(1, reader, 640, 480, 126, request), "reader rejection accepted");
        check(Bitmap.recycled == 7 && reader.count == 1, "rejected JPEG cleanup");
        reader.width = 3;
        check(!camera.jpeg(1, reader, 640, 480, 127, request), "unsupported size accepted");
        check(Bitmap.recycled == 7, "unsupported size allocated bitmap");
        System.out.println("Camera2JpegHarness: PASS");
    }
}
"""
java = out / "Camera2JpegHarness.java"
java.write_text(prefix + method + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(java)], check=True)
subprocess.run(["java", "-cp", str(out), "Camera2JpegHarness"], check=True)
