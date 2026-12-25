import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.util.DisplayMetrics;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.AbsListView;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ListView;
import android.widget.ScrollView;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import megler.AppRunner;
import megler.ViewRoot;

public final class WheelWidgetsTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static Context context() {
        return new ContextWrapper(null) {
            private final Resources resources = new Resources((ClassLoader) null) {
                private final DisplayMetrics metrics = new DisplayMetrics();
                private final Configuration configuration = new Configuration();
                @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
                @Override public Configuration getConfiguration() { return configuration; }
            };
            private final Resources.Theme theme = resources.newTheme();
            @Override public Resources getResources() { return resources; }
            @Override public Resources.Theme getTheme() { return theme; }
            @Override public Context getApplicationContext() { return this; }
            @Override public String getPackageName() { return "fixture.input"; }
            @Override public Object getSystemService(String service) { return null; }
        };
    }

    private static MotionEvent scroll(float horizontal, float vertical, int metas, int source) {
        MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        p.toolType = MotionEvent.TOOL_TYPE_MOUSE;
        MotionEvent.PointerCoords c = new MotionEvent.PointerCoords();
        c.x = 20;
        c.y = 20;
        c.setAxisValue(MotionEvent.AXIS_HSCROLL, horizontal);
        c.setAxisValue(MotionEvent.AXIS_VSCROLL, vertical);
        return MotionEvent.obtain(10, 10, MotionEvent.ACTION_SCROLL, 1,
                new MotionEvent.PointerProperties[] { p }, new MotionEvent.PointerCoords[] { c },
                metas, 0, 1f, 1f, 1, 0, source, 0);
    }

    private static void layout(View view, int width, int height) {
        view.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        view.layout(0, 0, width, height);
    }

    private static View fixedSize(Context ctx, int width, int height) {
        return new View(ctx) {
            @Override protected void onMeasure(int ws, int hs) { setMeasuredDimension(width, height); }
        };
    }

    private static void widgets(Context ctx, int width, int height) {
        ScrollView vertical = new ScrollView(ctx);
        vertical.addView(fixedSize(ctx, width, height + 200));
        layout(vertical, width, height);
        check(vertical.dispatchGenericMotionEvent(scroll(0, -0.5f, 0, InputDevice.SOURCE_MOUSE))
                && vertical.getScrollY() == 32, "fractional vertical wheel stopped reaching the child");
        check(vertical.dispatchGenericMotionEvent(scroll(0, -20f, 0, InputDevice.SOURCE_MOUSE))
                && vertical.getScrollY() == 200
                && !vertical.dispatchGenericMotionEvent(scroll(0, -1, 0, InputDevice.SOURCE_MOUSE)),
                "vertical wheel did not release at the edge");
        check(!vertical.dispatchGenericMotionEvent(scroll(0, 1, 0, InputDevice.SOURCE_JOYSTICK))
                && vertical.getScrollY() == 200, "joystick axis was treated as a wheel");
        vertical.setEnabled(false);
        check(!vertical.dispatchGenericMotionEvent(scroll(0, 1, 0, InputDevice.SOURCE_MOUSE)),
                "disabled scroller accepted a wheel event");

        HorizontalScrollView horizontal = new HorizontalScrollView(ctx);
        horizontal.addView(fixedSize(ctx, width + 200, height));
        layout(horizontal, width, height);
        check(horizontal.dispatchGenericMotionEvent(scroll(1, 0, 0, InputDevice.SOURCE_MOUSE))
                && horizontal.getScrollX() == 64, "horizontal axis was lost");
        check(horizontal.dispatchGenericMotionEvent(scroll(0, 0.5f, KeyEvent.META_SHIFT_ON, InputDevice.SOURCE_MOUSE))
                && horizontal.getScrollX() == 32, "Shift did not redirect the vertical axis");
        check(!horizontal.dispatchGenericMotionEvent(scroll(0, -1, 0, InputDevice.SOURCE_MOUSE))
                && horizontal.getScrollX() == 32, "ordinary vertical wheel consumed by horizontal scroller");

        ListView list = new ListView(ctx);
        list.setAdapter(new BaseAdapter() {
            @Override public int getCount() { return 100; }
            @Override public Object getItem(int i) { return i; }
            @Override public long getItemId(int i) { return i; }
            @Override public View getView(int i, View convert, ViewGroup parent) {
                View row = convert != null ? convert : new View(ctx);
                row.setLayoutParams(new AbsListView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 32));
                return row;
            }
        });
        layout(list, width, height);
        check(!list.dispatchGenericMotionEvent(scroll(0, 1, 0, InputDevice.SOURCE_MOUSE)),
                "list swallowed wheel scrolling at the start");
        check(list.dispatchGenericMotionEvent(scroll(0, -1, 0, InputDevice.SOURCE_MOUSE))
                && list.getFirstVisiblePosition() > 0, "list did not scroll/recycle rows on wheel input");
    }

    private static void addRoot(View view, int flags, int x, int w) throws Exception {
        WindowManager.LayoutParams params = new WindowManager.LayoutParams();
        params.flags = flags;
        Constructor<ViewRoot> constructor = ViewRoot.class.getDeclaredConstructor(View.class, WindowManager.LayoutParams.class);
        constructor.setAccessible(true);
        ViewRoot root = constructor.newInstance(view, params);
        for (String field : new String[] { "mX", "mW", "mH" }) {
            Field f = ViewRoot.class.getDeclaredField(field);
            f.setAccessible(true);
            f.setInt(root, field.equals("mX") ? x : field.equals("mW") ? w : 100);
        }
        ViewRoot.roots().add(root);
    }

    private static void routing(Context ctx) throws Exception {
        FrameLayout content = new FrameLayout(ctx);
        View underPointer = new View(ctx);
        View focused = new View(ctx);
        focused.setFocusableInTouchMode(true);
        FrameLayout.LayoutParams right = new FrameLayout.LayoutParams(80, 100);
        right.leftMargin = 80;
        content.addView(underPointer, new FrameLayout.LayoutParams(80, 100));
        content.addView(focused, right);
        layout(content, 160, 100);
        check(focused.requestFocus(), "fixture did not establish a focused descendant");
        int[] seen = { 0, 0 };
        underPointer.setOnGenericMotionListener((v, e) -> { seen[0]++; return true; });
        focused.setOnGenericMotionListener((v, e) -> { seen[1]++; return true; });
        View toast = new View(ctx);
        toast.setOnGenericMotionListener((v, e) -> { throw new AssertionError("toast captured generic motion"); });
        View popup = new View(ctx);
        popup.setOnGenericMotionListener((v, e) -> { throw new AssertionError("popup not under pointer captured motion"); });
        try {
            addRoot(content, 0, 0, 160);
            addRoot(popup, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, 90, 50);
            addRoot(toast, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE, 0, 100);
            check(ViewRoot.dispatchGeneric(scroll(0, -1, 0, InputDevice.SOURCE_MOUSE)) && seen[0] == 1 && seen[1] == 0,
                    "wheel did not reach the child under the pointer");
            check(ViewRoot.dispatchGeneric(scroll(0, -1, 0, InputDevice.SOURCE_JOYSTICK)) && seen[0] == 1 && seen[1] == 1,
                    "non-pointer event did not reach the focused child");
        } finally {
            ViewRoot.roots().clear();
        }
    }

    private static void packet(Context ctx) throws Exception {
        final int meta = KeyEvent.META_SHIFT_ON | KeyEvent.META_CTRL_ON;
        final long time = (3L << 32) + 71;
        View target = new View(ctx);
        MotionEvent[] delivered = new MotionEvent[1];
        target.setOnGenericMotionListener((v, event) -> { delivered[0] = event; return true; });
        ViewRoot.roots().clear();
        try {
            addRoot(target, 0, 100, 160);
            Method deliver = AppRunner.class.getDeclaredMethod("deliver", int[].class);
            deliver.setAccessible(true);
            deliver.invoke(null, new int[] {1, 15, meta, Float.floatToIntBits(120), Float.floatToIntBits(40),
                    (int) time, (int) (time >>> 32), Float.floatToIntBits(-0.5f), Float.floatToIntBits(0.125f)});
            MotionEvent event = delivered[0];
            check(event != null && event.getAction() == MotionEvent.ACTION_SCROLL &&
                    event.getSource() == InputDevice.SOURCE_MOUSE && event.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE &&
                    event.getX() == 20 && event.getRawX() == 120 && event.getY() == 40 &&
                    event.getAxisValue(MotionEvent.AXIS_VSCROLL) == -0.5f && event.getAxisValue(MotionEvent.AXIS_HSCROLL) == 0.125f &&
                    event.getMetaState() == meta && event.getEventTime() == time, "wheel packet lost metadata or its target");
        } finally {
            ViewRoot.roots().clear();
        }
    }

    private static void hover(Context ctx) throws Exception {
        Method deliver = AppRunner.class.getDeclaredMethod("deliver", int[].class);
        deliver.setAccessible(true);
        FrameLayout root = new FrameLayout(ctx);
        View left = new View(ctx);
        View right = new View(ctx);
        View popup = new View(ctx);
        FrameLayout.LayoutParams rightParams = new FrameLayout.LayoutParams(50, 100);
        rightParams.leftMargin = 50;
        left.setClickable(true);
        root.addView(left, new FrameLayout.LayoutParams(50, 100));
        root.addView(right, rightParams);
        layout(root, 100, 100);
        ArrayList<String> actions = new ArrayList<>();
        left.setOnGenericMotionListener((v, e) -> {
            if (e.getActionMasked() != MotionEvent.ACTION_SCROLL) actions.add("left:" + e.getActionMasked());
            return true;
        });
        right.setOnHoverListener((v, e) -> {
            actions.add("right:" + e.getActionMasked());
            if (e.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE)
                check(e.getX() == 5 && e.getRawX() == 95, "wrong local/raw coordinates for hovered child");
            return true;
        });
        popup.setOnHoverListener((v, e) -> {
            actions.add("popup:" + e.getActionMasked());
            check(e.getSource() == InputDevice.SOURCE_MOUSE && e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE &&
                    e.getMetaState() == KeyEvent.META_ALT_ON && e.getEventTime() == (4L << 32) + 71 &&
                    e.getPressure() == 0 && e.getButtonState() == 0, "hover became a touch or lost input metadata");
            return true;
        });
        try {
            addRoot(root, 0, 40, 100);
            addRoot(popup, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, 110, 30);
            View toast = new View(ctx);
            toast.setOnHoverListener((v, e) -> { throw new AssertionError("toast captured hover"); });
            addRoot(toast, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE, 40, 100);
            hoverPacket(deliver, 16, 45);
            check(left.isHovered(), "hover did not set the state of a clickable view");
            hoverPacket(deliver, 16, 95);
            check(!left.isHovered(), "hovered state stuck after crossing to a sibling");
            root.removeView(right);
            hoverPacket(deliver, 16, 125);
            hoverPacket(deliver, 17, 125);
            hoverPacket(deliver, 17, 125);
            check(actions.equals(Arrays.asList("left:9", "left:7", "right:9", "right:7", "left:10", "right:10",
                    "popup:9", "popup:7", "popup:10")), "hover enter/move/exit sequence: " + actions);
            actions.clear();
            hoverPacket(deliver, 16, 125);
            hoverPacket(deliver, 16, 45);
            hoverPacket(deliver, 17, 45);
            check(actions.equals(Arrays.asList("popup:9", "popup:7", "popup:10", "left:9", "left:7", "left:10")),
                    "previous window did not exit before the next window entered: " + actions);
        } finally {
            hoverPacket(deliver, 17, 45);
            ViewRoot.roots().clear();
        }
    }

    private static void hoverPacket(Method deliver, int phase, float x) throws Exception {
        deliver.invoke(null, new int[] {1, phase, KeyEvent.META_ALT_ON, Float.floatToIntBits(x),
                Float.floatToIntBits(20), 71, 4, 0, 0});
    }

    private static void hoverOrder(Context ctx) throws Exception {
        Method deliver = AppRunner.class.getDeclaredMethod("deliver", int[].class);
        deliver.setAccessible(true);
        FrameLayout root = new FrameLayout(ctx);
        View elevated = new View(ctx);
        View later = new View(ctx);
        elevated.setElevation(5);
        int[] seen = {0, 0};
        elevated.setOnHoverListener((v, e) -> { seen[0]++; return true; });
        later.setOnHoverListener((v, e) -> { seen[1]++; return true; });
        root.addView(elevated, new FrameLayout.LayoutParams(100, 100));
        root.addView(later, new FrameLayout.LayoutParams(100, 100));
        layout(root, 100, 100);
        try {
            addRoot(root, 0, 0, 100);
            hoverPacket(deliver, 16, 20);
            check(seen[0] > 0 && seen[1] == 0, "hover ignored child Z order");
        } finally {
            hoverPacket(deliver, 17, 20);
            ViewRoot.roots().clear();
        }
    }

    private static void keyboardMetadata(Context ctx) throws Exception {
        Method deliver = AppRunner.class.getDeclaredMethod("deliver", int[].class);
        deliver.setAccessible(true);
        View target = new View(ctx);
        int[] seen = { 0, 0, 0 };
        target.setOnGenericMotionListener((v, event) -> {
            if (event.getActionMasked() == MotionEvent.ACTION_SCROLL) {
                check(event.getMetaState() == KeyEvent.META_SHIFT_ON, "wheel lost keyboard meta state");
                seen[0]++;
            }
            return true;
        });
        target.setOnHoverListener((v, event) -> {
            if (event.getActionMasked() == MotionEvent.ACTION_HOVER_MOVE) {
                check(event.getMetaState() == KeyEvent.META_SHIFT_ON, "hover lost keyboard meta state");
                seen[1]++;
            }
            return true;
        });
        target.setOnTouchListener((v, event) -> {
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
                check(event.getMetaState() == KeyEvent.META_SHIFT_ON &&
                        event.getButtonState() == MotionEvent.BUTTON_PRIMARY, "mouse down lost keyboard or button state");
                seen[2]++;
            }
            return true;
        });
        layout(target, 100, 100);
        try {
            addRoot(target, 0, 0, 100);
            deliver.invoke(null, new int[] {1, 4, KeyEvent.KEYCODE_SHIFT_LEFT, 1, 0, 71, 0,
                    KeyEvent.META_SHIFT_ON, 0});
            deliver.invoke(null, new int[] {1, 15, -1, Float.floatToIntBits(20), Float.floatToIntBits(20),
                    72, 0, Float.floatToIntBits(-1), 0});
            deliver.invoke(null, new int[] {1, 16, -1, Float.floatToIntBits(20), Float.floatToIntBits(20),
                    73, 0, 0, 0});
            deliver.invoke(null, new int[] {1, 18, MotionEvent.BUTTON_PRIMARY, Float.floatToIntBits(20),
                    Float.floatToIntBits(20), 74, 0, 0, 0});
            check(seen[0] == 1 && seen[1] == 1 && seen[2] == 1, "mouse metadata events were not delivered");
        } finally {
            deliver.invoke(null, new int[] {1, 18, 0, Float.floatToIntBits(20), Float.floatToIntBits(20), 75, 0, 0, 0});
            deliver.invoke(null, new int[] {1, 17, -1, Float.floatToIntBits(20), Float.floatToIntBits(20), 76, 0, 0, 0});
            deliver.invoke(null, new int[] {1, 4, KeyEvent.KEYCODE_SHIFT_LEFT, 0, 0, 77, 0, 0, 0});
            ViewRoot.roots().clear();
        }
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Context context = context();
        widgets(context, 180, 400);
        widgets(context, 400, 180);
        routing(context);
        hoverOrder(context);
        packet(context);
        hover(context);
        keyboardMetadata(context);
    }
}
