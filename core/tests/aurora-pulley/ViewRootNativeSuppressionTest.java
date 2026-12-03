package megler;

import android.content.ContextWrapper;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;
import android.view.WindowManager;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;

public final class ViewRootNativeSuppressionTest {
    private static final class CountingView extends View {
        int draws;
        int listUpdates;
        CountingView() { super(new ContextWrapper(null)); }
        @Override public void draw(Canvas canvas) { draws++; }
        @Override public void meglerUpdateLists() { listUpdates++; }
    }

    private static final class CountingCanvas extends Canvas {
        int rectangles;
        @Override public void drawRect(float left, float top, float right, float bottom, Paint paint) {
            rectangles++;
        }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        CountingView view = new CountingView();
        Constructor<ViewRoot> constructor = ViewRoot.class.getDeclaredConstructor(
                View.class, WindowManager.LayoutParams.class);
        constructor.setAccessible(true);
        WindowManager.LayoutParams params = new WindowManager.LayoutParams();
        ViewRoot root = constructor.newInstance(view, params);
        Field layoutParams = ViewRoot.class.getDeclaredField("mLp");
        layoutParams.setAccessible(true);
        params = (WindowManager.LayoutParams) layoutParams.get(root);
        ArrayList<ViewRoot> roots = new ArrayList<>();
        roots.add(root);
        Method draw = ViewRoot.class.getDeclaredMethod(
                "drawWindows", Canvas.class, ArrayList.class, int.class, int.class);
        draw.setAccessible(true);
        Method update = ViewRoot.class.getDeclaredMethod("updateWindowLists");
        update.setAccessible(true);
        Field nativeMenu = ViewRoot.class.getDeclaredField("mNativeMenu");
        nativeMenu.setAccessible(true);
        CountingCanvas canvas = new CountingCanvas();

        draw.invoke(null, canvas, roots, 800, 480);
        update.invoke(root);
        check(view.draws == 1 && view.listUpdates == 1, "original window initially draws");

        view.setAlpha(0f);
        draw.invoke(null, canvas, roots, 800, 480);
        update.invoke(root);
        check(view.draws == 1 && view.listUpdates == 1, "transparent native dialog does not draw or record");

        params.flags |= WindowManager.LayoutParams.FLAG_DIM_BEHIND;
        params.dimAmount = 0.5f;
        check((Boolean) draw.invoke(null, canvas, roots, 800, 480) && canvas.rectangles == 1,
                "a transparent root does not suppress independently requested window dimming");
        params.flags &= ~WindowManager.LayoutParams.FLAG_DIM_BEHIND;

        view.setAlpha(1f);
        nativeMenu.setBoolean(root, true);
        draw.invoke(null, canvas, roots, 800, 480);
        update.invoke(root);
        check(view.draws == 1 && view.listUpdates == 1, "native menu does not draw or record");

        nativeMenu.setBoolean(root, false);
        draw.invoke(null, canvas, roots, 800, 480);
        update.invoke(root);
        check(view.draws == 2 && view.listUpdates == 2, "Android fallback draws and records again");
        System.out.println("ViewRootNativeSuppressionTest passed");
    }
}
