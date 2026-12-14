package android.view;

import android.content.Context;
import java.lang.reflect.Proxy;

public class SurfaceView extends View {
    public static SurfaceView last;
    public SurfaceHolder.Callback callback;
    public int format;
    private final SurfaceHolder holder;

    public SurfaceView(Context context) {
        super(context);
        last = this;
        holder = (SurfaceHolder) Proxy.newProxyInstance(SurfaceHolder.class.getClassLoader(),
            new Class<?>[] { SurfaceHolder.class }, (proxy, method, args) -> {
                if (method.getName().equals("addCallback")) callback = (SurfaceHolder.Callback) args[0];
                if (method.getName().equals("setFormat")) format = (Integer) args[0];
                if (method.getReturnType() == boolean.class) return false;
                if (method.getReturnType() == int.class) return 0;
                return null;
            });
    }

    public SurfaceHolder getHolder() { return holder; }
    public void created() { callback.surfaceCreated(holder); }
    public void changed(int width, int height) { callback.surfaceChanged(holder, format, width, height); }
    public void destroyed() { callback.surfaceDestroyed(holder); }
}
