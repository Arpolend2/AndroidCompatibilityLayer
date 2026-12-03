package megler;

import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Rect;
import android.util.DisplayMetrics;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.FrameLayout;
import androidx.compose.ui.platform.AndroidComposeView;
import androidx.compose.ui.platform.AndroidComposeView.LayoutNode;
import org.json.JSONObject;

public final class NativeComposeAppBarTest {
    private static final class TestResources extends Resources {
        final Configuration configuration = new Configuration();
        final DisplayMetrics metrics = new DisplayMetrics();
        TestResources() {
            super((ClassLoader) null);
            metrics.density = metrics.scaledDensity = 1;
            configuration.uiMode = Configuration.UI_MODE_NIGHT_NO;
        }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        @Override public CharSequence getText(int id, CharSequence fallback) { return fallback; }
    }
    private static final class TestContext extends ContextWrapper {
        final TestResources resources = new TestResources();
        final Resources.Theme theme = resources.newTheme();
        TestContext() { super(null); }
        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
    }
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static ViewRoot root(DecorView decor, int width, int height) throws Exception {
        java.lang.reflect.Constructor<ViewRoot> constructor = ViewRoot.class.getDeclaredConstructor(
                View.class, WindowManager.LayoutParams.class);
        constructor.setAccessible(true);
        ViewRoot root = constructor.newInstance(decor, new WindowManager.LayoutParams());
        for (String name : new String[] {"mW", "mH"}) {
            java.lang.reflect.Field field = ViewRoot.class.getDeclaredField(name);
            field.setAccessible(true);
            field.setInt(root, name.equals("mW") ? width : height);
        }
        return root;
    }
    private static void preDraw(DecorView decor) throws InterruptedException {
        Thread.sleep(270);
        decor.getViewTreeObserver().dispatchOnPreDraw();
    }
    private static void exercise(int width, int height) throws Exception {
        TestContext context = new TestContext();
        Window window = new Window(context);
        window.meglerSetActivityWindow(true);
        DecorView decor = new DecorView(context, window);
        FrameLayout content = decor.makeContent(false, "");
        AndroidComposeView compose = new AndroidComposeView(context, width, height);
        content.addView(compose, new FrameLayout.LayoutParams(width, height));
        LayoutNode bar = new LayoutNode(2, null, 0, 0, width, 56);
        LayoutNode nav = new LayoutNode(3, "navigationIcon", 0, 0, 48, 56);
        LayoutNode title = new LayoutNode(4, "title", 48, 0, width - 96, 56);
        LayoutNode actions = new LayoutNode(5, "actionIcons", width - 48, 0, 48, 56);
        bar.children.add(nav);
        bar.children.add(title);
        bar.children.add(actions);
        compose.root.children.add(bar);
        bar.coordinates.parent = compose.root.coordinates;
        AccessibilityNodeInfo back = compose.provider.add(3, "Back", new Rect(0, 4, 48, 52), true);
        compose.provider.add(4, "Screen", new Rect(48, 4, width - 48, 52), false);
        AccessibilityNodeInfo more = compose.provider.add(5, "More", new Rect(width - 48, 4, width, 52), true);
        compose.provider.addToRoot(3);
        compose.provider.addToRoot(4);
        compose.provider.addToRoot(5);
        Native.setScreenSize(width, height);
        ViewRoot root = root(decor, width, height);
        decor.meglerAttach(root);
        decor.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        decor.layout(0, 0, width, height);
        Native.acceptUiRequests = true;
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "Material 3 structure opens AppBar");
        int id = Native.lastUiId;
        JSONObject data = new JSONObject(Native.lastUiPayload);
        check("Screen".equals(data.getString("title")) && data.getJSONArray("items").length() == 2
                && "Back".equals(data.getJSONArray("items").getJSONObject(0).getString("text"))
                && "".equals(data.getJSONArray("items").getJSONObject(0).getString("icon"))
                && "".equals(data.getJSONArray("items").getJSONObject(1).getString("icon")),
                "Compose accessibility labels do not invent icon mappings");
        UiActions.deliver(id, UiActions.SELECT, -1);
        UiActions.deliver(id, UiActions.SELECT, 65536);
        check(compose.provider.clicked == 3, "native action invokes Compose semantics");
        more.setEnabled(false);
        preDraw(decor);
        data = new JSONObject(Native.lastUiPayload);
        int revision = data.getInt("revision");
        check(Native.lastUiOperation == UiActions.APPBAR_UPDATE
                && !data.getJSONArray("items").getJSONObject(1).getBoolean("enabled"), "disabled state is synchronized");
        compose.provider.clicked = -1;
        UiActions.deliver(id, UiActions.SELECT, 65536);
        UiActions.deliver(id, UiActions.SELECT, revision * 65536 + 1);
        check(compose.provider.clicked == -1, "stale and disabled actions ignored");
        back.setContentDescription("Navigate back");
        UiActions.deliver(id, UiActions.SELECT, revision * 65536);
        check(compose.provider.clicked == -1 && Native.lastUiOperation == UiActions.APPBAR_UPDATE,
                "changed semantics invalidate pending callbacks");
        more.setCheckable(true);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "stateful action falls back");
        more.setCheckable(false);
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "simple bar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        bar.coordinates.scale = 2;
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "transformed bar falls back");
        bar.coordinates.scale = 1;
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "untransformed bar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        bar.coordinates.clipped = true;
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "clipped bar falls back");
        bar.coordinates.clipped = false;
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "unclipped bar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        bar.children.add(new LayoutNode(6, "custom", 0, 0, 10, 10));
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "different layout is not recognized");
        bar.children.remove(3);
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "bar reopens after layout restored");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        compose.provider.add(9, "Overlay", new Rect(0, 0, 40, 40), true);
        compose.provider.addToRoot(9);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "overlapping Compose content falls back");
        compose.provider.removeFromRoot(9);
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "bar reopens after overlay closes");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        LayoutNode duplicate = new LayoutNode(10, null, 0, 0, width, 56);
        duplicate.children.add(nav);
        duplicate.children.add(title);
        duplicate.children.add(actions);
        compose.root.children.add(duplicate);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "ambiguous bars fall back");
        compose.root.children.remove(duplicate);
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "single bar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        more.setContentDescription("");
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "unlabelled action falls back");
        more.setContentDescription("More");
        Thread.sleep(800);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "labelled bar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        java.lang.reflect.Field focus = ViewRoot.class.getDeclaredField("mHasFocus");
        focus.setAccessible(true);
        focus.setBoolean(root, false);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "focus loss closes bar");
        focus.setBoolean(root, true);
        preDraw(decor);
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        if (width > height) {
            revision = new JSONObject(Native.lastUiPayload).getInt("revision");
            compose.provider.accept = false;
            UiActions.deliver(id, UiActions.SELECT, revision * 65536);
            check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "rejected accessibility action falls back");
        }
        decor.meglerDetach();
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "detach closes native bar");
        Native.acceptUiRequests = false;
    }
    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        exercise(400, 800);
        exercise(800, 300);
        System.out.println("NativeComposeAppBarTest passed");
    }
}
