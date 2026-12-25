package megler.test.gl;

import android.app.Activity;
import android.opengl.GLES20;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.util.Log;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public final class Main extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        GLSurfaceView surface = new GLSurfaceView(this);
        surface.setEGLContextClientVersion(2);
        surface.setRenderer(new GLSurfaceView.Renderer() {
            private boolean drew;

            @Override public void onSurfaceCreated(GL10 gl, EGLConfig config) {}

            @Override public void onSurfaceChanged(GL10 gl, int width, int height) {
                GLES20.glViewport(0, 0, width, height);
            }

            @Override public void onDrawFrame(GL10 gl) {
                GLES20.glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
                GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
                if (!drew && GLES20.glGetError() == GLES20.GL_NO_ERROR) {
                    drew = true;
                    Log.i("MeglerSharedSurface", "ARM64_SHARED_SURFACE_DRAWN");
                }
            }
        });
        setContentView(surface);
    }
}
