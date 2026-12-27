#!/usr/bin/env python3
"""Exercise the GLSurfaceView frame snapshot without a device or EGL."""

import pathlib
import subprocess
import tempfile


ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "core/framework-overlay/android/opengl/GLSurfaceView.java"

STUBS = {
    "android/content/Context.java": "package android.content; public class Context {}",
    "android/util/AttributeSet.java": "package android.util; public interface AttributeSet {}",
    "android/util/Log.java": (
        "package android.util; public class Log {"
        " public static int w(String tag, String message) { return 0; } }"
    ),
    "android/view/SurfaceHolder.java": (
        "package android.view; public interface SurfaceHolder {"
        " interface Callback2 {} void addCallback(Callback2 callback); }"
    ),
    "android/view/SurfaceView.java": """
        package android.view;
        public class SurfaceView {
            public SurfaceView(android.content.Context c, android.util.AttributeSet a) {}
            public SurfaceHolder getHolder() { return callback -> {}; }
            public boolean isAttachedToWindow() { return false; }
            protected void onAttachedToWindow() {}
            protected void onDetachedFromWindow() {}
            protected void meglerScreenSequenceChanged(long sequence) {}
        }
    """,
    "megler/Native.java": """
        package megler;
        public class Native {
            public static void requestRender() {}
            public static void startGL(Object view, Object renderer, int version) {}
        }
    """,
    "javax/microedition/khronos/opengles/GL.java": (
        "package javax.microedition.khronos.opengles; public interface GL {}"
    ),
    "javax/microedition/khronos/opengles/GL10.java": (
        "package javax.microedition.khronos.opengles; public interface GL10 extends GL {}"
    ),
    "android/opengl/MeglerGL10.java": (
        "package android.opengl; public class MeglerGL10"
        " implements javax.microedition.khronos.opengles.GL10 {}"
    ),
    "javax/microedition/khronos/egl/EGLConfig.java": (
        "package javax.microedition.khronos.egl; public class EGLConfig {}"
    ),
    "javax/microedition/khronos/egl/EGLDisplay.java": (
        "package javax.microedition.khronos.egl; public class EGLDisplay {}"
    ),
    "javax/microedition/khronos/egl/EGLSurface.java": (
        "package javax.microedition.khronos.egl; public class EGLSurface {}"
    ),
    "javax/microedition/khronos/egl/EGLContext.java": """
        package javax.microedition.khronos.egl;
        public class EGLContext {
            public static Object getEGL() { return null; }
            public static int meglerRequestedVersion() { return 2; }
        }
    """,
    "javax/microedition/khronos/egl/EGL10.java": """
        package javax.microedition.khronos.egl;
        public interface EGL10 {
            Object EGL_DEFAULT_DISPLAY = new Object();
            EGLContext EGL_NO_CONTEXT = new EGLContext();
            int EGL_RED_SIZE = 0, EGL_GREEN_SIZE = 1, EGL_BLUE_SIZE = 2,
                EGL_ALPHA_SIZE = 3, EGL_DEPTH_SIZE = 4, EGL_STENCIL_SIZE = 5, EGL_NONE = 6;
            EGLDisplay eglGetDisplay(Object display);
            boolean eglChooseConfig(EGLDisplay d, int[] attributes, EGLConfig[] configs, int size, int[] count);
            boolean eglGetConfigAttrib(EGLDisplay d, EGLConfig config, int attribute, int[] value);
        }
    """,
    "android/opengl/SurfaceSequenceTest.java": """
        package android.opengl;
        import java.util.concurrent.CountDownLatch;
        import java.util.concurrent.atomic.AtomicReference;

        public class SurfaceSequenceTest {
            static class View extends GLSurfaceView {
                View() { super(null); }
                void sequence(long value) { meglerScreenSequenceChanged(value); }
            }
            static void check(boolean value, String message) {
                if (!value) throw new AssertionError(message);
            }
            static void frame(View view, long sequence, int width, int height, boolean draw) {
                long frame = view.meglerFrame();
                check(((frame >>> 32) & 0xffff) == width, "width");
                check(((frame >>> 16) & 0xffff) == height, "height");
                check(((frame & 1) != 0) == draw, "draw decision");
                check(view.meglerFrameSequence() == sequence, "frame sequence");
            }
            public static void main(String[] args) throws Exception {
                View view = new View();
                view.setRenderMode(GLSurfaceView.RENDERMODE_WHEN_DIRTY);
                view.surfaceChanged(null, 0, 100, 200);
                view.sequence(1);
                frame(view, 1, 100, 200, true);
                frame(view, 1, 100, 200, false);

                CountDownLatch captured = new CountDownLatch(1);
                CountDownLatch rotated = new CountDownLatch(1);
                AtomicReference<Throwable> failure = new AtomicReference<>();
                Thread gl = new Thread(() -> {
                    try {
                        frame(view, 1, 100, 200, false);
                        captured.countDown();
                        rotated.await();
                        check(view.meglerFrameSequence() == 1, "old frame was relabelled");
                        frame(view, 2, 100, 200, true);
                    } catch (Throwable e) { failure.set(e); captured.countDown(); }
                });
                gl.start();
                captured.await();
                view.sequence(2); // 180 degrees: dimensions did not change.
                rotated.countDown();
                gl.join();
                if (failure.get() != null) throw new AssertionError(failure.get());

                view.surfaceChanged(null, 0, 200, 100);
                view.sequence(3);
                frame(view, 3, 200, 100, true);
                view.onPause();
                check((view.meglerFrame() & 8) != 0, "paused");
                view.onResume();
                frame(view, 3, 200, 100, true);
                view.surfaceDestroyed(null);
                check((view.meglerFrame() & 4) != 0, "surface destroyed");
                view.surfaceChanged(null, 0, 200, 100);
                frame(view, 3, 200, 100, true);
                System.out.println("GLSurfaceView orientation sequence passed");
            }
        }
    """,
}


def main():
    with tempfile.TemporaryDirectory(prefix="acl-gl-sequence-") as directory:
        root = pathlib.Path(directory)
        sources = []
        for name, contents in STUBS.items():
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents, encoding="utf-8")
            sources.append(str(path))
        subprocess.run(["javac", "-d", str(root), *sources, str(SOURCE)], check=True)
        subprocess.run(["java", "-cp", str(root), "android.opengl.SurfaceSequenceTest"], check=True)


if __name__ == "__main__":
    main()
