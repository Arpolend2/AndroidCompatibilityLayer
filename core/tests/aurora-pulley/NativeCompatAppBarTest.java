package megler;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.util.DisplayMetrics;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.Switch;
import android.widget.TextView;
import androidx.appcompat.view.menu.ActionMenuItemView;
import androidx.appcompat.widget.ActionMenuView;
import androidx.appcompat.widget.Toolbar;
import org.json.JSONObject;

public final class NativeCompatAppBarTest {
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
    private static void layout(View view, int width, int height) {
        view.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        view.layout(0, 0, width, height);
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
    private static void preDraw(DecorView decor) { decor.getViewTreeObserver().dispatchOnPreDraw(); }
    private static void drawWithoutLists(View view) throws Exception {
        java.lang.reflect.Field lists = View.class.getDeclaredField("sMeglerLists");
        lists.setAccessible(true);
        int previous = lists.getInt(null);
        lists.setInt(null, 0);
        try { view.draw(new android.graphics.Canvas()); } finally { lists.setInt(null, previous); }
    }
    private static void retryPreDraw(DecorView decor) throws InterruptedException {
        Thread.sleep(270);
        preDraw(decor);
    }
    private static void exercise(boolean legacy, int width, int height) throws Exception {
        TestContext context = new TestContext();
        Window window = new Window(context);
        window.meglerSetActivityWindow(true);
        DecorView decor = new DecorView(context, window);
        FrameLayout content = decor.makeContent(false, "");
        Toolbar toolbar = legacy ? new android.support.v7.widget.Toolbar(context) : new Toolbar(context);
        toolbar.setTitle("Screen");
        Button direct = new Button(context);
        direct.setText("Open");
        int[] clicks = {0, 0};
        direct.setOnClickListener(v -> clicks[0]++);
        toolbar.addView(direct);
        MenuItem item = new MenuImpl(context).add("More");
        ActionMenuView menu = legacy ? new android.support.v7.widget.ActionMenuView(context)
                : new ActionMenuView(context);
        ActionMenuItemView menuButton = legacy
                ? new android.support.v7.view.menu.ActionMenuItemView(context, item)
                : new ActionMenuItemView(context, item);
        menuButton.setOnClickListener(v -> clicks[1]++);
        menu.addView(menuButton);
        toolbar.addView(menu);
        if (legacy) {
            ((ViewGroup) content.getParent()).addView(toolbar, 0,
                    new LinearLayout.LayoutParams(width, 56));
        } else {
            content.addView(toolbar, new FrameLayout.LayoutParams(width, 56));
        }
        Native.setScreenSize(width, height);
        ViewRoot root = root(decor, width, height);
        decor.meglerAttach(root);
        layout(decor, width, height);
        Native.acceptUiRequests = true;
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "eligible compat toolbar opens");
        int id = Native.lastUiId;
        JSONObject data = new JSONObject(Native.lastUiPayload);
        check("Screen".equals(data.getString("title")) && data.getJSONArray("items").length() == 2,
                "model includes title and both actions");
        View drawingParent = (View) toolbar.getParent();
        drawWithoutLists(drawingParent);
        check(toolbar.drawCount == 1, "Android toolbar draws while native host is not ready");
        UiActions.deliver(id, UiActions.SELECT, -1);
        drawWithoutLists(drawingParent);
        check(toolbar.drawCount == 1, "ready native AppBar suppresses Android toolbar drawing");
        UiActions.deliver(id, UiActions.SELECT, 65536);
        UiActions.deliver(id, UiActions.SELECT, 65537);
        check(clicks[0] == 1 && clicks[1] == 1, "native actions activate Android views");
        menuButton.setEnabled(false);
        preDraw(decor);
        data = new JSONObject(Native.lastUiPayload);
        int revision = data.getInt("revision");
        check(Native.lastUiOperation == UiActions.APPBAR_UPDATE
                && !data.getJSONArray("items").getJSONObject(1).getBoolean("enabled"),
                "disabled item updates the native model");
        UiActions.deliver(id, UiActions.SELECT, 65536);
        UiActions.deliver(id, UiActions.SELECT, revision * 65536 + 1);
        check(clicks[0] == 1 && clicks[1] == 1, "stale and disabled actions are ignored");
        direct.setText("Changed");
        UiActions.deliver(id, UiActions.SELECT, revision * 65536);
        check(clicks[0] == 1 && Native.lastUiOperation == UiActions.APPBAR_UPDATE,
                "change before callback invalidates the displayed revision");
        item.setCheckable(true);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "checkable action uses Android fallback");
        drawWithoutLists(drawingParent);
        check(toolbar.drawCount == 2, "Android toolbar drawing resumes on fallback");
        item.setCheckable(false);
        menuButton.setEnabled(true);
        retryPreDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "bar reopens after unsupported item is removed");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        Switch unsupported = new Switch(context);
        toolbar.addView(unsupported);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "custom interactive content keeps fallback");
        toolbar.removeView(unsupported);
        retryPreDraw(decor);
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        toolbar.setAlpha(0.5f);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "translucent toolbar keeps fallback");
        toolbar.setAlpha(1f);
        retryPreDraw(decor);
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        Toolbar second = new Toolbar(context);
        ViewGroup parent = (ViewGroup) toolbar.getParent();
        if (parent instanceof LinearLayout) {
            parent.addView(second, 0, new LinearLayout.LayoutParams(width, 56));
        } else {
            parent.addView(second, new FrameLayout.LayoutParams(width, 56));
        }
        layout(decor, width, height);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "ambiguous toolbars keep fallback");
        parent.removeView(second);
        retryPreDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "unambiguous toolbar reopens");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        if (!legacy) {
            View cover = new View(context);
            parent.addView(cover, new FrameLayout.LayoutParams(width, 56));
            layout(decor, width, height);
            preDraw(decor);
            check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "overlapping view keeps fallback");
            parent.removeView(cover);
            retryPreDraw(decor);
            check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "bar reopens after overlap is removed");
            id = Native.lastUiId;
            UiActions.deliver(id, UiActions.SELECT, -1);
        }
        ImageButton icon = new ImageButton(context);
        icon.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        icon.setImageDrawable(MappedIconFixture.search());
        icon.setOnClickListener(v -> {});
        toolbar.addView(icon);
        layout(decor, width, height);
        preDraw(decor);
        data = new JSONObject(Native.lastUiPayload);
        JSONObject mapped = data.getJSONArray("items").getJSONObject(data.getJSONArray("items").length() - 1);
        check("image://theme/icon-m-search".equals(mapped.getString("icon"))
                && mapped.getBoolean("iconMirrored") && mapped.getInt("iconAlpha") == 128,
                "mapped drawable uses its Aurora theme icon and preserves mirroring and alpha: " + mapped);
        toolbar.removeView(icon);
        layout(decor, width, height);
        preDraw(decor);
        icon = new ImageButton(context);
        icon.setImageDrawable(new android.graphics.drawable.ColorDrawable(0xff112233));
        icon.setOnClickListener(v -> {});
        toolbar.addView(icon);
        layout(decor, width, height);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "unrenderable icon keeps fallback");
        toolbar.removeView(icon);
        Thread.sleep(2100);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "bar retries after icon failure");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        java.lang.reflect.Field focus = ViewRoot.class.getDeclaredField("mHasFocus");
        focus.setAccessible(true);
        focus.setBoolean(root, false);
        preDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "focus loss closes native bar");
        focus.setBoolean(root, true);
        retryPreDraw(decor);
        check(Native.lastUiOperation == UiActions.APPBAR_OPEN, "focus regain reopens native bar");
        id = Native.lastUiId;
        UiActions.deliver(id, UiActions.SELECT, -1);
        decor.meglerDetach();
        check(Native.lastUiOperation == UiActions.APPBAR_CLOSE, "detach closes native bar");
        UiActions.deliver(id, UiActions.SELECT, 65536);
        check(clicks[0] == 1 && clicks[1] == 1, "detached bar rejects stale callbacks");
        Native.acceptUiRequests = false;
    }
    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        exercise(false, 800, 300);
        exercise(true, 400, 800);
        System.out.println("NativeCompatAppBarTest passed");
    }
}
