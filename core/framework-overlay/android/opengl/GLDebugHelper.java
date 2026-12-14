package android.opengl;

import android.util.Log;
import java.io.IOException;
import java.io.Writer;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Proxy;
import java.util.LinkedHashSet;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import javax.microedition.khronos.egl.EGL;
import javax.microedition.khronos.egl.EGL10;
import javax.microedition.khronos.opengles.GL;
import javax.microedition.khronos.opengles.GL10;

public class GLDebugHelper {
    public static final int CONFIG_CHECK_GL_ERROR = 1;
    public static final int CONFIG_CHECK_THREAD = 2;
    public static final int CONFIG_LOG_ARGUMENT_NAMES = 4;
    public static final int ERROR_WRONG_THREAD = 0x7000;
    private static final AtomicBoolean sLoggedWrapper = new AtomicBoolean();

    public static GL wrap(GL gl, int configFlags, Writer log) {
        if (gl == null || (log == null && (configFlags & (CONFIG_CHECK_GL_ERROR | CONFIG_CHECK_THREAD)) == 0))
            return gl;
        return (GL) wrapTarget(gl, configFlags, log, false);
    }

    public static EGL wrap(EGL egl, int configFlags, Writer log) {
        if (egl == null || log == null) return egl;
        return (EGL) wrapTarget(egl, configFlags, log, true);
    }

    private static Object wrapTarget(Object target, int flags, Writer log, boolean egl) {
        Set<Class<?>> interfaces = new LinkedHashSet<>();
        for (Class<?> type = target.getClass(); type != null; type = type.getSuperclass())
            collectInterfaces(type, interfaces);
        ClassLoader loader = target.getClass().getClassLoader();
        if (loader == null) loader = GLDebugHelper.class.getClassLoader();
        Object proxy = Proxy.newProxyInstance(loader, interfaces.toArray(new Class<?>[0]), new DebugCall(target, flags, log, egl));
        if (sLoggedWrapper.compareAndSet(false, true))
            Log.i("Megler", "ACL GL debug: wrapped the existing GL/EGL driver");
        return proxy;
    }

    private static void collectInterfaces(Class<?> type, Set<Class<?>> result) {
        for (Class<?> iface : type.getInterfaces()) {
            if (!Modifier.isPublic(iface.getModifiers()) || result.add(iface))
                collectInterfaces(iface, result);
        }
    }

    private static final class DebugCall implements InvocationHandler {
        private final Object target;
        private final int flags;
        private final Writer log;
        private final boolean egl;
        private Thread owner;
        private boolean logFailed;

        DebugCall(Object target, int flags, Writer log, boolean egl) {
            this.target = target;
            this.flags = flags;
            this.log = log;
            this.egl = egl;
        }

        private synchronized void checkThread() {
            Thread current = Thread.currentThread();
            if (owner == null) owner = current;
            if (owner != current) throw new GLException(ERROR_WRONG_THREAD, "OpenGL call from the wrong thread");
        }

        @Override public Object invoke(Object proxy, Method method, Object[] args) throws Throwable {
            String name = method.getName();
            if (method.getDeclaringClass() == Object.class) {
                if ("equals".equals(name)) return proxy == args[0];
                if ("hashCode".equals(name)) return System.identityHashCode(proxy);
                if ("toString".equals(name)) return "GLDebugHelper(" + target + ")";
            }
            if (!egl && (flags & CONFIG_CHECK_THREAD) != 0) checkThread();
            Object result;
            try {
                result = method.invoke(target, args);
            } catch (InvocationTargetException e) {
                throw e.getCause();
            }
            if (log != null) trace(name, args, result, method.getReturnType() != void.class);
            boolean checkError = (flags & CONFIG_CHECK_GL_ERROR) != 0;
            if (egl && target instanceof EGL10 && !"eglGetError".equals(name)) {
                int error = ((EGL10) target).eglGetError();
                if (error != EGL10.EGL_SUCCESS) {
                    write("eglError: 0x" + Integer.toHexString(error));
                    if (checkError) throw new GLException(error);
                }
            } else if (!egl && checkError && target instanceof GL10 && !"glGetError".equals(name)) {
                int error = ((GL10) target).glGetError();
                if (error != GL10.GL_NO_ERROR) throw new GLException(error);
            }
            return result;
        }

        private void trace(String name, Object[] args, Object result, boolean returnsValue) {
            StringBuilder line = new StringBuilder(name).append('(');
            if (args != null) {
                for (int i = 0; i < args.length; i++) {
                    if (i > 0) line.append(", ");
                    if ((flags & CONFIG_LOG_ARGUMENT_NAMES) != 0) line.append("arg").append(i).append('=');
                    line.append(args[i]);
                }
            }
            line.append(')');
            if (returnsValue) line.append(" -> ").append(result);
            write(line.toString());
        }

        private void write(String line) {
            synchronized (log) {
                if (logFailed) return;
                try {
                    log.write(line + '\n');
                    log.flush();
                } catch (IOException e) {
                    logFailed = true;
                    Log.w("Megler", "GL debug writer failed", e);
                }
            }
        }
    }
}
