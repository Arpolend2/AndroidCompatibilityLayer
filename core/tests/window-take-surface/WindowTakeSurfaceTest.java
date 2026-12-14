import android.content.Context;
import android.content.ContextWrapper;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.ViewGroup;
import android.view.Window;
import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class WindowTakeSurfaceTest {
    private static class Receiver implements SurfaceHolder.Callback2 {
        final List<String> events = new ArrayList<>();
        public void surfaceCreated(SurfaceHolder holder) { events.add("created"); }
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            events.add("changed:" + format + ":" + width + "x" + height);
        }
        public void surfaceDestroyed(SurfaceHolder holder) { events.add("destroyed"); }
        public void surfaceRedrawNeeded(SurfaceHolder holder) { events.add("redraw"); }
    }
    private static void require(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static void releaseDuringCallback(String phase) throws Exception {
        Context context = new ContextWrapper(null);
        Window window = new Window(context);
        megler.DecorView decor = new megler.DecorView(context, window);
        Field field = Window.class.getDeclaredField("mDecor");
        field.setAccessible(true);
        field.set(window, decor);
        Receiver receiver = new Receiver() {
            public void surfaceCreated(SurfaceHolder holder) {
                super.surfaceCreated(holder);
                if (phase.equals("created")) window.takeSurface(null);
            }
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                super.surfaceChanged(holder, format, width, height);
                if (phase.equals("changed")) window.takeSurface(null);
            }
            public void surfaceRedrawNeeded(SurfaceHolder holder) {
                super.surfaceRedrawNeeded(holder);
                if (phase.equals("redraw")) window.takeSurface(null);
            }
        };
        window.takeSurface(receiver);
        SurfaceView view = SurfaceView.last;
        view.created();
        view.changed(800, 480);
        ((SurfaceHolder.Callback2) view.callback).surfaceRedrawNeeded(view.getHolder());
        view.destroyed();
        List<String> expected = new ArrayList<>();
        expected.add("created");
        if (!phase.equals("created")) expected.add("changed:0:800x480");
        if (phase.equals("redraw")) expected.add("redraw");
        expected.add("destroyed");
        require(receiver.events.equals(expected), "reentrant release during " + phase + ": " + receiver.events);
        require(window.meglerTakenSurfaceView() == null, "surface retained after " + phase);
    }
    public static void main(String[] args) throws Exception {
        Context context = new ContextWrapper(null);
        Window window = new Window(context);
        megler.DecorView decor = new megler.DecorView(context, window);
        Field field = Window.class.getDeclaredField("mDecor");
        field.setAccessible(true);
        field.set(window, decor);
        Receiver first = new Receiver(), second = new Receiver();
        window.setFormat(3);
        window.takeSurface(first);
        SurfaceView view = SurfaceView.last;
        require(window.meglerTakenSurfaceView() == view && view.getParent() == decor && view.format == 3, "surface not placed");
        require(view.getLayoutParams().width == ViewGroup.LayoutParams.MATCH_PARENT &&
            view.getLayoutParams().height == ViewGroup.LayoutParams.MATCH_PARENT, "surface must fill either orientation");
        view.created();
        view.changed(800, 480);
        ((SurfaceHolder.Callback2) view.callback).surfaceRedrawNeeded(view.getHolder());
        require(first.events.equals(Arrays.asList("created", "changed:3:800x480", "redraw")), "initial callbacks");
        window.setFormat(4);
        view.changed(480, 800);
        require(first.events.get(3).equals("changed:4:480x800"), "resize or format");
        window.takeSurface(second);
        require(first.events.get(4).equals("destroyed") &&
            second.events.equals(Arrays.asList("created", "changed:4:480x800", "redraw")), "callback replacement");
        window.takeSurface(null);
        require(second.events.get(3).equals("destroyed") && window.meglerTakenSurfaceView() == null &&
            view.getParent() == null, "surface was not released");
        view.destroyed();
        require(second.events.size() == 4, "duplicate destruction");

        Receiver third = new Receiver();
        Receiver reentrant = new Receiver() {
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                super.surfaceDestroyed(holder);
                window.takeSurface(third);
            }
        };
        Receiver superseded = new Receiver();
        window.takeSurface(reentrant);
        SurfaceView next = SurfaceView.last;
        next.created();
        next.changed(800, 480);
        ((SurfaceHolder.Callback2) next.callback).surfaceRedrawNeeded(next.getHolder());
        window.takeSurface(superseded);
        require(superseded.events.isEmpty() && third.events.equals(Arrays.asList("created", "changed:4:800x480", "redraw")),
            "reentrant callback replacement");
        view.destroyed();
        require(third.events.size() == 3, "stale surface delivered destruction");
        window.takeSurface(null);
        require(third.events.size() == 4 && third.events.get(3).equals("destroyed"), "reentrant owner not released");
        releaseDuringCallback("created");
        releaseDuringCallback("changed");
        releaseDuringCallback("redraw");
    }
}
