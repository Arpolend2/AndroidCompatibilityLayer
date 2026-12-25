"""Check Camera2 startup metadata without a real camera or Android runtime."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
framework = root / "core/framework"
overlay = root / "core/framework-overlay"

with tempfile.TemporaryDirectory() as work:
    out = Path(work)
    subprocess.run([sys.executable, str(root / "tools/framework-sources.py"),
                    str(framework), str(overlay), work], check=True)
    native = out / "CameraNative.java"
    native.write_text("""package megler;
public final class CameraNative {
    public static boolean allowOpen;
    public static int opened, closed;
    public static Thread caller;
    public static boolean info(int index, int[] out) {
        out[0] = index;
        out[1] = index == 0 ? 90 : 270;
        return true;
    }
    public static int count() { return 2; }
    public static long open(int index) {
        if (!allowOpen) throw new AssertionError("metadata opened camera " + index);
        if (index == 0 && Thread.currentThread() == caller) {
            throw new AssertionError("CameraManager.openCamera probed the rear camera on the caller");
        }
        opened++;
        return index + 1;
    }
    public static int[] caps(long h) {
        return h == 1 ? new int[] {1, 0, 0, 1, 1920, 1080, 30, 30}
                      : new int[] {0, 0, 0, 1, 1280, 720, 30, 30};
    }
    public static void stop(long h) {}
    public static void close(long h) { closed++; }
}
""", encoding="utf-8")
    log = out / "Log.java"
    log.write_text("""package android.util;
public final class Log {
    public static int i(String tag, String message) { return 0; }
    public static int e(String tag, String message) { return 0; }
}
""", encoding="utf-8")
    harness = out / "CameraMetadataCheck.java"
    harness.write_text("""import android.graphics.ImageFormat;
import android.graphics.Rect;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CameraMetadata;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.util.Size;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.TimeUnit;
import megler.CameraNative;

public final class CameraMetadataCheck {
    static void check(boolean ok, String why) { if (!ok) throw new AssertionError(why); }
    static Size firstSize(CameraCharacteristics c) {
        StreamConfigurationMap map = (StreamConfigurationMap) c.get(
                CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
        return map.getOutputSizes(ImageFormat.YUV_420_888)[0];
    }
    public static void main(String[] args) throws Exception {
        CameraManager manager = new CameraManager(null);
        CameraCharacteristics rear = manager.getCameraCharacteristics("0");
        CameraCharacteristics front = manager.getCameraCharacteristics("1");
        for (CameraCharacteristics c : new CameraCharacteristics[] {rear, front}) {
            check(c.get(CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL).equals(
                    CameraMetadata.INFO_SUPPORTED_HARDWARE_LEVEL_LEGACY), "hardware level changed");
            check(c.getKeys().contains(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP),
                    "the stream map key must be visible before opening the camera");
        }
        check(front.get(CameraCharacteristics.LENS_FACING).equals(CameraMetadata.LENS_FACING_FRONT),
                "front facing changed");
        check(front.get(CameraCharacteristics.SENSOR_ORIENTATION).equals(270), "orientation changed");

        CameraNative.allowOpen = true;
        CameraNative.caller = Thread.currentThread();
        CompletableFuture<CameraDevice> opened = new CompletableFuture<>();
        CompletableFuture<Void> closed = new CompletableFuture<>();
        manager.openCamera("0", Runnable::run, new CameraDevice.StateCallback() {
            @Override public void onOpened(CameraDevice d) { opened.complete(d); }
            @Override public void onClosed(CameraDevice d) { closed.complete(null); }
            @Override public void onDisconnected(CameraDevice d) {
                opened.completeExceptionally(new AssertionError("camera disconnected"));
            }
            @Override public void onError(CameraDevice d, int error) {
                opened.completeExceptionally(new AssertionError("camera error " + error));
            }
        });
        CameraDevice device = opened.get(5, TimeUnit.SECONDS);
        check(new Rect(0, 0, 1920, 1080).equals(device.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                .get(CaptureRequest.SCALER_CROP_REGION)), "open callback must get real camera sizes");
        device.close();
        closed.get(5, TimeUnit.SECONDS);
        check(firstSize(rear).equals(new Size(1920, 1080)), "ignored real open capabilities");
        check(CameraNative.opened == 1, "real open must not require a separate probe");

        check(firstSize(front).equals(new Size(1280, 720)), "invalid probed size");
        manager.getCameraCharacteristics("1").get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES);
        check(CameraNative.opened == 2 && CameraNative.closed == 2, "probe must be reused and closed");
    }
}
""", encoding="utf-8")
    sources = out / "classes"
    sourcepath = [out / "members", overlay, framework / "gen-src", framework / "src", framework / "stubs"]
    subprocess.run(["javac", "--release", "8", "-nowarn", "-d", str(sources),
                    "-sourcepath", os.pathsep.join(map(str, sourcepath)),
                    str(overlay / "android/hardware/camera2/CameraManager.java")], check=True)
    test_classes = out / "test-classes"
    subprocess.run(["javac", "--release", "8", "-cp", str(sources), "-d", str(test_classes),
                    str(native), str(log), str(harness)], check=True)
    subprocess.run(["java", "-cp", os.pathsep.join(map(str, (test_classes, sources))),
                    "CameraMetadataCheck"], check=True, timeout=15)
