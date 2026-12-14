package android.view;

import android.graphics.Canvas;
import android.graphics.Rect;
import java.lang.reflect.Proxy;

public class SurfaceView {
    final Surface surface = new Surface();
    boolean valid = true;
    int posts;

    public SurfaceView() {
        surface.meglerView = this;
        surface.mProducer = new Surface.Producer() {
            public Canvas lock(Rect dirty) { return null; }
            public void post(Canvas canvas) { posts++; }
            public boolean valid() { return valid; }
        };
    }

    public SurfaceHolder getHolder() {
        return (SurfaceHolder) Proxy.newProxyInstance(SurfaceHolder.class.getClassLoader(),
                new Class<?>[] { SurfaceHolder.class },
                (proxy, method, args) -> {
                    if (method.getName().equals("getSurface")) return surface;
                    throw new UnsupportedOperationException(method.getName());
                });
    }
}
