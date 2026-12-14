package android.opengl;

import java.io.StringWriter;
import java.lang.reflect.Proxy;
import java.util.concurrent.atomic.AtomicReference;
import javax.microedition.khronos.egl.EGL10;
import javax.microedition.khronos.opengles.GL10;
import javax.microedition.khronos.opengles.GL11;
import javax.microedition.khronos.opengles.GL11Ext;

public final class GLDebugHelperTest {
    public static void main(String[] args) throws InterruptedException {
        int[] error = { GL10.GL_NO_ERROR };
        int[] calls = { 0 };
        GL11 gl = (GL11) Proxy.newProxyInstance(GLDebugHelperTest.class.getClassLoader(),
                new Class<?>[] { GL11.class, GL11Ext.class }, (p, m, a) -> {
                    switch (m.getName()) {
                    case "glGetError":
                        int result = error[0];
                        error[0] = GL10.GL_NO_ERROR;
                        return result;
                    case "glGetString": calls[0]++; return "existing driver";
                    default: throw new AssertionError(m.getName());
                    }
                });
        if (GLDebugHelper.wrap(gl, 0, null) != gl) throw new AssertionError("disabled checks changed the driver");
        StringWriter log = new StringWriter();
        GL11 debug = (GL11) GLDebugHelper.wrap(gl, GLDebugHelper.CONFIG_CHECK_GL_ERROR |
                GLDebugHelper.CONFIG_CHECK_THREAD | GLDebugHelper.CONFIG_LOG_ARGUMENT_NAMES, log);
        if (!(debug instanceof GL11Ext) || !"existing driver".equals(debug.glGetString(GL10.GL_VERSION)) ||
            !log.toString().contains("glGetString(arg0="))
            throw new AssertionError("wrapper lost a driver interface, result or requested log");

        error[0] = GL10.GL_INVALID_ENUM;
        try {
            debug.glGetString(GL10.GL_VERSION);
            throw new AssertionError("GL error was not reported");
        } catch (GLException expected) {
            if (expected.getError() != GL10.GL_INVALID_ENUM) throw expected;
        }
        error[0] = GL10.GL_INVALID_VALUE;
        if (debug.glGetError() != GL10.GL_INVALID_VALUE)
            throw new AssertionError("wrapper consumed an explicit glGetError");

        AtomicReference<Throwable> failure = new AtomicReference<>();
        Thread other = new Thread(() -> {
            try { debug.glGetString(GL10.GL_VERSION); }
            catch (RuntimeException e) { failure.set(e); }
        });
        other.start();
        other.join();
        if (!(failure.get() instanceof GLException) ||
            ((GLException) failure.get()).getError() != GLDebugHelper.ERROR_WRONG_THREAD || calls[0] != 2)
            throw new AssertionError("wrong-thread call reached the driver", failure.get());

        EGL10 egl = (EGL10) Proxy.newProxyInstance(GLDebugHelperTest.class.getClassLoader(),
                new Class<?>[] { EGL10.class }, (p, m, a) -> {
                    if ("eglGetError".equals(m.getName())) return 0x3008;
                    if ("eglQueryString".equals(m.getName())) return "EGL driver";
                    throw new AssertionError(m.getName());
                });
        StringWriter eglLog = new StringWriter();
        EGL10 debugEgl = (EGL10) GLDebugHelper.wrap(egl, GLDebugHelper.CONFIG_CHECK_GL_ERROR, eglLog);
        try {
            debugEgl.eglQueryString(null, 0);
            throw new AssertionError("EGL error was not reported");
        } catch (GLException expected) {
            if (expected.getError() != 0x3008 || !eglLog.toString().contains("eglError: 0x3008")) throw expected;
        }
    }
}
