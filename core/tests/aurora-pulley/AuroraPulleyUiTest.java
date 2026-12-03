package android.widget;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.KeyEvent;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import java.lang.reflect.Proxy;
import megler.DecorView;

public final class AuroraPulleyUiTest {
    private static final class TestResources extends Resources {
        final Configuration configuration = new Configuration();
        final DisplayMetrics metrics = new DisplayMetrics();
        TestResources() {
            super((ClassLoader) null);
            metrics.density = 1;
            metrics.scaledDensity = 1;
            configuration.uiMode = Configuration.UI_MODE_NIGHT_NO;
        }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        @Override public CharSequence getText(int id, CharSequence fallback) { return fallback; }
    }

    private static final class TestWindowManager implements WindowManager {
        int adds, updates;
        View popup;
        WindowManager.LayoutParams layout;
        public Display getDefaultDisplay() { return null; }
        public void addView(View view, ViewGroup.LayoutParams params) { adds++; popup = view; layout = (WindowManager.LayoutParams) params; view.setLayoutParams(params); }
        public void updateViewLayout(View view, ViewGroup.LayoutParams params) { updates++; layout = (WindowManager.LayoutParams) params; }
        public void removeView(View view) { popup = null; }
        public void removeViewImmediate(View view) { popup = null; }
    }

    private static final class TestContext extends ContextWrapper {
        final TestResources resources = new TestResources();
        final Resources.Theme theme = resources.newTheme();
        final TestWindowManager windows = new TestWindowManager();
        TestContext() { super(null); }
        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
        @Override public Object getSystemService(String name) { return Context.WINDOW_SERVICE.equals(name) ? windows : null; }
    }

    private static final class TouchView extends View {
        int cancel, up;
        TouchView(Context context) { super(context); setWillNotDraw(false); }
        @Override protected void onDraw(android.graphics.Canvas canvas) { canvas.drawColor(0xff123456); }
        @Override public boolean onTouchEvent(MotionEvent event) {
            if (event.getActionMasked() == MotionEvent.ACTION_CANCEL) cancel++;
            if (event.getActionMasked() == MotionEvent.ACTION_UP) up++;
            return true;
        }
    }

    private static final class RecordingCanvas extends android.graphics.Canvas {
        int circles, lines;
        @Override public void drawCircle(float x, float y, float radius, android.graphics.Paint paint) {
            circles++;
        }
        @Override public void drawLine(float x1, float y1, float x2, float y2, android.graphics.Paint paint) {
            lines++;
        }
    }

    private static final class ArrowCanvas extends android.graphics.Canvas {
        float startX, endX;
        int lines;
        @Override public void drawLine(float x1, float y1, float x2, float y2, android.graphics.Paint paint) {
            if (lines++ == 0) { startX = x1; endX = x2; }
        }
    }

    private static final class TestToolbar extends Toolbar {
        TestToolbar(Context context) { super(context); }
        @Override public boolean post(Runnable action) { action.run(); return true; }
        @Override public void getWindowVisibleDisplayFrame(android.graphics.Rect out) { out.set(0, 0, 800, 300); }
    }

    private static final class NativeBarToolbar extends Toolbar {
        boolean focused = true;
        View testRoot;
        NativeBarToolbar(Context context) { super(context); }
        @Override public boolean isAttachedToWindow() { return true; }
        @Override public boolean isShown() { return true; }
        @Override public boolean hasWindowFocus() { return focused; }
        @Override public View getRootView() { return testRoot == null ? this : testRoot; }
        @Override public boolean post(Runnable action) { action.run(); return true; }
        @Override public boolean postDelayed(Runnable action, long delay) { return true; }
    }

    private static final class FrameAnchor extends View {
        final android.graphics.Rect frame = new android.graphics.Rect();
        FrameAnchor(Context context) { super(context); }
        @Override public void getWindowVisibleDisplayFrame(android.graphics.Rect out) { out.set(frame); }
    }

    private static ListView findList(View view) {
        if (view instanceof ListView) return (ListView) view;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                ListView found = findList(group.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static MotionEvent event(int action, float x, float y) {
        return MotionEvent.obtain(0, 0, action, x, y, 0);
    }
    private static void layout(View view, int width, int height) {
        view.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        view.layout(0, 0, width, height);
    }
    private static void screenSize(int width, int height) throws Exception {
        Class.forName("megler.Native").getMethod("setScreenSize", int.class, int.class).invoke(null, width, height);
    }
    private static void drawWithoutLists(View view, android.graphics.Canvas canvas) throws Exception {
        java.lang.reflect.Field field = View.class.getDeclaredField("sMeglerLists");
        field.setAccessible(true);
        int previous = field.getInt(null);
        field.setInt(null, 0);
        try { view.draw(canvas); } finally { field.setInt(null, previous); }
    }
    private static void drawGesture(DecorView decor, RecordingCanvas canvas) throws Exception {
        drawWithoutLists(decor, canvas);
    }

    private static void nativeAppBarLifecycle() throws Exception {
        Class<?> nativeClass = Class.forName("megler.Native");
        nativeClass.getField("acceptUiRequests").setBoolean(null, true);
        java.lang.reflect.Method sync = Toolbar.class.getDeclaredMethod("meglerSyncNativeAppBar");
        sync.setAccessible(true);
        java.lang.reflect.Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        NativeBarToolbar bar = new NativeBarToolbar(new TestContext());
        bar.meglerApplyAuroraActionBarStyle();
        final int[] draws = {0};
        bar.setBackground(new android.graphics.drawable.ColorDrawable(0xff112233) {
            @Override public void draw(android.graphics.Canvas canvas) { draws[0]++; }
        });
        int[] selected = {0};
        bar.setOnMenuItemClickListener(item -> { selected[0]++; return true; });
        MenuItem action = bar.getMenu().add(0, 100, 0, "One");
        action.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        bar.meglerMenuChanged();
        layout(bar, 800, 56);
        sync.invoke(bar);
        int id = nativeClass.getField("lastUiId").getInt(null);
        check(nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_OPEN
                && !bar.meglerNativeAppBarReady(), "native bar waits for readiness");
        drawWithoutLists(bar, new android.graphics.Canvas());
        check(draws[0] == 1, "Android bar draws until native readiness");
        deliver.invoke(null, id, megler.UiActions.SELECT, -1);
        check(bar.meglerNativeAppBarReady(), "native bar accepts readiness");
        drawWithoutLists(bar, new android.graphics.Canvas());
        check(draws[0] == 1, "Android bar is not drawn after native readiness");
        java.lang.reflect.Field subtreeInvalid = View.class.getDeclaredField("mMeglerSubtreeInvalid");
        subtreeInvalid.setAccessible(true);
        subtreeInvalid.setBoolean(bar, true);
        bar.meglerUpdateLists();
        check(subtreeInvalid.getBoolean(bar), "native bar preserves pending subtree display-list updates");
        deliver.invoke(null, id, megler.UiActions.SELECT, 65536);
        java.lang.reflect.Field nativeButtonsField = Toolbar.class.getDeclaredField("mNativeAppBarButtons");
        nativeButtonsField.setAccessible(true);
        java.util.ArrayList<?> nativeButtons = (java.util.ArrayList<?>) nativeButtonsField.get(bar);
        View nativeButton = (View) nativeButtons.get(0);
        check(selected[0] == 1, "native action activates the Android item: "
                + nativeButton.getWidth() + "x" + nativeButton.getHeight()
                + " clickable=" + nativeButton.isClickable() + " enabled=" + nativeButton.isEnabled());
        bar.meglerMenuChanged();
        layout(bar, 800, 56);
        sync.invoke(bar);
        check(nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_UPDATE,
                "recreated action views update the native model even when text is unchanged");
        deliver.invoke(null, id, megler.UiActions.SELECT, 65536);
        check(selected[0] == 1, "old revision cannot activate a replaced action view");
        deliver.invoke(null, id, megler.UiActions.SELECT, 131072);
        check(selected[0] == 2, "updated action activates its current Android view");
        java.lang.reflect.Method deliverText = megler.UiActions.class.getDeclaredMethod("deliverText", int.class, String.class);
        deliverText.setAccessible(true);
        deliverText.invoke(null, id, "{\"value\":65536,\"x\":720,\"y\":220}");
        check(selected[0] == 2 && megler.HeldTouch.takeRecent(500) == null,
                "stale AppBar actions cannot publish a popup anchor");
        deliverText.invoke(null, id, "{\"value\":131072,\"x\":720,\"y\":220}");
        check(selected[0] == 3, "current native action accepts its release point");
        megler.MenuImpl overflow = new megler.MenuImpl(bar.getContext());
        overflow.add("Overflow");
        ListPopupWindow popup = PopupMenu.showMenu(bar.getContext(), nativeButton, overflow,
                android.view.Gravity.END, item -> true, null);
        org.json.JSONObject popupAnchor = new org.json.JSONObject(
                (String) nativeClass.getField("lastUiPayload").get(null)).getJSONObject("anchor");
        check(popupAnchor.getInt("x") == 720 && popupAnchor.getInt("y") == 220
                && popupAnchor.getInt("width") == 1 && popupAnchor.getInt("height") == 1,
                "native action popup is anchored at the finger, not the Android button");
        check(megler.HeldTouch.takeRecent(500) == null, "popup consumes the native release point");
        java.lang.reflect.Field overflowField = Toolbar.class.getDeclaredField("mOverflowPopup");
        overflowField.setAccessible(true);
        overflowField.set(bar, popup);
        check(bar.isOverflowMenuShowing() && PopupMenu.meglerIsNativeMenu(popup),
                "overflow opens through native menu");
        sync.invoke(bar);
        check(bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) != megler.UiActions.APPBAR_CLOSE,
                "native overflow keeps the native AppBar active");
        popup.dismiss();
        overflowField.set(bar, null);
        bar.focused = false;
        sync.invoke(bar);
        check(!bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_CLOSE,
                "focus loss closes native bar and restores Android fallback");
        drawWithoutLists(bar, new android.graphics.Canvas());
        check(draws[0] == 2, "Android drawing resumes after native fallback");
        bar.meglerUpdateLists();
        check(!subtreeInvalid.getBoolean(bar), "Android fallback resumes pending subtree display-list updates");
        bar.focused = true;
        sync.invoke(bar);
        id = nativeClass.getField("lastUiId").getInt(null);
        deliver.invoke(null, id, megler.UiActions.SELECT, -1);
        bar.setAnimation(new android.view.animation.AlphaAnimation(1f, 0f));
        sync.invoke(bar);
        check(!bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_CLOSE,
                "animated toolbar returns to Android drawing");
        bar.clearAnimation();
        sync.invoke(bar);
        id = nativeClass.getField("lastUiId").getInt(null);
        deliver.invoke(null, id, megler.UiActions.SELECT, -1);
        bar.setTranslationX(1f);
        sync.invoke(bar);
        check(!bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_CLOSE,
                "transformed toolbar returns to Android drawing");
        bar.setTranslationX(0f);
        sync.invoke(bar);
        id = nativeClass.getField("lastUiId").getInt(null);
        deliver.invoke(null, id, megler.UiActions.SELECT, -1);
        bar.addView(new View(bar.getContext()));
        sync.invoke(bar);
        check(!bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_CLOSE,
                "custom toolbar content stays on the Android fallback");
        int previousWidth = (Integer) nativeClass.getMethod("screenWidth").invoke(null);
        int previousHeight = (Integer) nativeClass.getMethod("screenHeight").invoke(null);
        for (int[] size : new int[][] {{800, 400}, {400, 800}}) {
            screenSize(size[0], size[1]);
            NativeBarToolbar mappedBar = new NativeBarToolbar(new TestContext());
            mappedBar.meglerApplyAuroraActionBarStyle();
            ImageButton mappedButton = new ImageButton(mappedBar.getContext());
            mappedButton.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
            mappedButton.setImageDrawable(megler.MappedIconFixture.search());
            mappedButton.setOnClickListener(v -> {});
            mappedBar.addView(mappedButton);
            layout(mappedBar, size[0], 56);
            sync.invoke(mappedBar);
            org.json.JSONObject model = new org.json.JSONObject(
                    (String) nativeClass.getField("lastUiPayload").get(null));
            org.json.JSONObject mapped = model.getJSONArray("items").getJSONObject(0);
            check(nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_OPEN
                    && "image://theme/icon-m-search".equals(mapped.getString("icon"))
                    && mapped.getBoolean("iconMirrored") && mapped.getInt("iconAlpha") == 128,
                    "mapped platform action uses the Aurora theme icon directly: " + mapped);
            mappedBar.focused = false;
            sync.invoke(mappedBar);
        }
        screenSize(previousWidth, previousHeight);
        nativeClass.getField("acceptUiRequests").setBoolean(null, false);
    }

    private static void nativeAppOwnedToolbar() throws Exception {
        Class<?> nativeClass = Class.forName("megler.Native");
        nativeClass.getField("acceptUiRequests").setBoolean(null, true);
        java.lang.reflect.Method sync = Toolbar.class.getDeclaredMethod("meglerSyncNativeAppBar");
        sync.setAccessible(true);
        java.lang.reflect.Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        TestContext context = new TestContext();
        Window window = new Window(context);
        window.meglerSetActivityWindow(true);
        DecorView root = new DecorView(context, window);
        layout(root, 800, 300);
        NativeBarToolbar bar = new NativeBarToolbar(context);
        bar.testRoot = root;
        int[] clicks = {0, 0};
        Button custom = new Button(context);
        custom.setText("Custom");
        custom.setOnClickListener(view -> clicks[0]++);
        bar.addView(custom);
        Button menuAction = new Button(context);
        menuAction.setText("Menu action");
        menuAction.setOnClickListener(view -> clicks[1]++);
        MenuItem item = bar.getMenu().add(0, 200, 0, "Menu action");
        item.setActionView(menuAction);
        item.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        bar.meglerMenuChanged();
        layout(bar, 800, 56);
        sync.invoke(bar);
        check(nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_OPEN,
                "app-owned top toolbar opens an Aurora AppBar");
        int id = nativeClass.getField("lastUiId").getInt(null);
        deliver.invoke(null, id, megler.UiActions.SELECT, -1);
        deliver.invoke(null, id, megler.UiActions.SELECT, 65536);
        deliver.invoke(null, id, megler.UiActions.SELECT, 65537);
        check(clicks[0] == 1 && clicks[1] == 1, "direct and action-view buttons retain their actions");
        menuAction.setEnabled(false);
        deliver.invoke(null, id, megler.UiActions.SELECT, 65537);
        check(clicks[1] == 1, "disabled custom action cannot be invoked");
        bar.layout(0, 200, 800, 256);
        sync.invoke(bar);
        check(!bar.meglerNativeAppBarReady()
                && nativeClass.getField("lastUiOperation").getInt(null) == megler.UiActions.APPBAR_CLOSE,
                "a toolbar outside the top region stays Android");
        nativeClass.getField("acceptUiRequests").setBoolean(null, false);
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        TestContext context = new TestContext();
        Window window = new Window(context);
        window.meglerSetActivityWindow(true);
        DecorView decor = new DecorView(context, window);
        FrameLayout content = decor.makeContent(false, "");
        TouchView child = new TouchView(context);
        content.addView(child, new FrameLayout.LayoutParams(-1, -1));
        final int[] selected = { 0 };
        final int[] lifecycle = { 0, 0, 0 };
        window.setCallback((Window.Callback) Proxy.newProxyInstance(Window.Callback.class.getClassLoader(),
                new Class<?>[] { Window.Callback.class }, (proxy, method, values) -> {
                    switch (method.getName()) {
                    case "onCreatePanelMenu":
                        Menu menu = (Menu) values[1];
                        menu.add(0, 7, 0, "Command");
                        menu.addSubMenu(0, 8, 1, "Group").add(0, 9, 0, "Child");
                        return true;
                    case "onPreparePanel": lifecycle[0]++; return true;
                    case "onMenuOpened": lifecycle[1]++; return true;
                    case "onMenuItemSelected": selected[0] = ((MenuItem) values[1]).getItemId(); return true;
                    case "onPanelClosed": lifecycle[2]++; return null;
                    default: return method.getReturnType() == boolean.class ? false : null;
                    }
                }));
        layout(decor, 800, 300);
        check(decor.meglerOpenPulleyMenu(), "no-bar options open");
        check(context.windows.adds == 0 && decor.getChildCount() == 2, "menu is in the original window");
        check(decor.meglerClosePulleyMenu() && lifecycle[1] == 1 && lifecycle[2] == 1, "close callback");
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 300, 10));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 370, 30));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 370, 30));
        check(child.cancel == 0 && child.up == 1 && decor.getChildCount() == 1, "horizontal drag stays with child");
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 300, 10));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 300, 110));
        check(child.cancel == 1 && decor.getChildCount() == 2 && context.windows.adds == 0,
                "vertical drag cancels child and opens inside the same window");
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 300, 110));
        check(selected[0] == 7 && decor.getChildCount() == 1, "release invokes original menu item");
        check(lifecycle[1] == 2 && lifecycle[2] == 2, "gesture lifecycle closes once");
        decor.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        layout(decor, 300, 800);
        check(decor.meglerOpenPulleyMenu(), "portrait RTL menu opens");
        FrameLayout surface = (FrameLayout) decor.getChildAt(1);
        ScrollView scroll = (ScrollView) surface.getChildAt(0);
        LinearLayout rows = (LinearLayout) scroll.getChildAt(0);
        check(rows.getChildAt(0).getLayoutDirection() == View.LAYOUT_DIRECTION_RTL, "pulley rows follow RTL");
        rows.getChildAt(1).performClick();
        check(rows.getChildCount() == 2, "submenu has a back row and child");
        rows.getChildAt(1).performClick();
        check(selected[0] == 9 && decor.getChildCount() == 1, "submenu dispatches original child");
        check(decor.meglerOpenPulleyMenu(), "pulley reopens for back");
        check(decor.superDispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK))
                && decor.superDispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK))
                && decor.getChildCount() == 1, "back dismisses the in-window surface");
        layout(decor, 800, 300);
        Toolbar toolbar = new Toolbar(context);
        content.addView(toolbar, new FrameLayout.LayoutParams(800, 56));
        layout(decor, 800, 300);
        check(!decor.meglerOpenPulleyMenu(), "a dynamically added toolbar suppresses pulley");
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 300, 10));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 300, 110));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 300, 110));
        check(decor.getChildCount() == 1 && context.windows.adds == 0, "app-bar gesture cannot open pulley");
        content.removeView(toolbar);
        check(decor.meglerOpenPulleyMenu(), "pulley returns when toolbar is removed");
        check(decor.meglerClosePulleyMenu(), "pulley dismisses");
        selected[0] = 0;
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 300, 10));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 300, 110));
        decor.superDispatchTouchEvent(event(MotionEvent.ACTION_CANCEL, 300, 110));
        check(selected[0] == 0 && decor.getChildCount() == 1, "cancel dismisses without executing a command");

        TestContext barContext = new TestContext();
        TestToolbar bar = new TestToolbar(barContext);
        bar.meglerApplyAuroraActionBarStyle();
        bar.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        MenuItem action = bar.getMenu().add(0, 1, 0, "Action");
        action.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        MenuItem overflow = bar.getMenu().add(0, 2, 1, "Overflow");
        bar.getMenu().addSubMenu(0, 3, 2, "Group").add(0, 4, 0, "Child");
        layout(bar, 800, 56);
        final int[] barSelected = { 0 };
        final int[] barLifecycle = { 0, 0 };
        bar.setOnMenuItemClickListener(item -> { barSelected[0] = item.getItemId(); return true; });
        bar.meglerSetMenuLifecycle(() -> true, () -> barLifecycle[0]++, () -> barLifecycle[1]++);
        ViewGroup menuView = (ViewGroup) bar.getChildAt(0);
        check(menuView.getWidth() > 0 && menuView.getRight() < 150 && menuView.getChildCount() == 2,
                "RTL landscape bar contains action and overflow");
        menuView.getChildAt(0).performClick();
        check(barSelected[0] == 1, "direct action is dispatched");
        check(bar.showOverflowMenu() && bar.getVisibility() == View.VISIBLE && barContext.windows.adds == 1,
                "ordinary overflow leaves app bar visible");
        View regularAnchor = menuView.getChildAt(menuView.getChildCount() - 1);
        int[] regularPosition = new int[2];
        regularAnchor.getLocationOnScreen(regularPosition);
        check(barContext.windows.layout.y == regularPosition[1] + regularAnchor.getHeight(),
                "ordinary overflow remains anchored below its button");
        ListView list = findList(barContext.windows.popup);
        check(list != null && list.getAdapter().getCount() == 2, "overflow contains remaining commands");
        overflow.setEnabled(false);
        check(!list.getAdapter().isEnabled(0), "open overflow tracks disabled state");
        overflow.setVisible(false);
        check(list.getAdapter().getCount() == 1, "open overflow tracks visibility");
        overflow.setVisible(true).setEnabled(true);
        list.performItemClick(null, 1, 3);
        check(list.getAdapter().getCount() == 2, "submenu and back remain in same popup");
        list.performItemClick(null, 1, 4);
        check(barSelected[0] == 4 && !bar.isOverflowMenuShowing() && barLifecycle[0] == 1 && barLifecycle[1] == 1,
                "submenu command and lifecycle dispatch once");
        bar.onTouchEvent(event(MotionEvent.ACTION_DOWN, 10, 10));
        bar.onTouchEvent(event(MotionEvent.ACTION_MOVE, 10, 110));
        bar.onTouchEvent(event(MotionEvent.ACTION_UP, 10, 110));
        check(!bar.isOverflowMenuShowing() && bar.getVisibility() == View.VISIBLE, "app-bar pull does not open pulley");

        TestContext gestureContext = new TestContext();
        Window gestureWindow = new Window(gestureContext);
        gestureWindow.meglerSetActivityWindow(true);
        DecorView gestureDecor = new DecorView(gestureContext, gestureWindow);
        FrameLayout gestureContent = gestureDecor.makeContent(true, "");
        TouchView gestureChild = new TouchView(gestureContext);
        gestureContent.addView(gestureChild, new FrameLayout.LayoutParams(-1, -1));
        Toolbar platformBar = (Toolbar) gestureDecor.actionBarView();
        MenuItem firstAction = platformBar.getMenu().add(0, 21, 0, "One");
        MenuItem secondAction = platformBar.getMenu().add(0, 22, 1, "Two");
        firstAction.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        secondAction.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        platformBar.meglerMenuChanged();
        final int[] gestureSelected = { 0 };
        platformBar.setOnMenuItemClickListener(item -> { gestureSelected[0] = item.getItemId(); return true; });
        layout(gestureDecor, 800, 300);
        ViewGroup gestureItems = (ViewGroup) platformBar.getChildAt(0);
        View firstButton = gestureItems.getChildAt(0), secondButton = gestureItems.getChildAt(1);
        int[] firstPosition = new int[2], secondPosition = new int[2];
        firstButton.getLocationInWindow(firstPosition);
        secondButton.getLocationInWindow(secondPosition);
        float firstX = firstPosition[0] + firstButton.getWidth() / 2f;
        float secondX = secondPosition[0] + secondButton.getWidth() / 2f;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        check(gestureChild.cancel == 1 && firstButton.isPressed(), "left edge vertical pull selects nearest action");
        RecordingCanvas canvas = new RecordingCanvas();
        drawGesture(gestureDecor, canvas);
        check(canvas.circles == 0 && canvas.lines == 0, "gesture does not draw an artificial cancel indicator");
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, secondX, 150));
        check(!firstButton.isPressed() && secondButton.isPressed(), "horizontal slide changes focus");
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, secondX, 150));
        check(gestureSelected[0] == 22 && !secondButton.isPressed() && gestureContext.windows.adds == 0,
                "release executes action without a popup window");
        canvas = new RecordingCanvas();
        drawGesture(gestureDecor, canvas);
        check(canvas.circles == 0 && canvas.lines == 0, "indicator disappears on release");
        gestureSelected[0] = 0;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 797, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 797, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, firstX, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, firstX, 150));
        check(gestureSelected[0] == 21, "right edge selects first action");
        gestureSelected[0] = 0;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 100));
        canvas = new RecordingCanvas();
        drawGesture(gestureDecor, canvas);
        check(canvas.circles == 0 && canvas.lines == 0, "returning to origin does not draw an artificial indicator");
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 3, 100));
        check(gestureSelected[0] == 0 && !firstButton.isPressed(), "returning to origin cancels");
        int cancels = gestureChild.cancel;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 80, 110));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 80, 110));
        check(gestureChild.cancel == cancels && gestureSelected[0] == 0, "horizontal edge drag belongs to app");
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_CANCEL, 3, 150));
        check(gestureSelected[0] == 0 && !firstButton.isPressed(), "cancel clears highlight and action");
        canvas = new RecordingCanvas();
        drawGesture(gestureDecor, canvas);
        check(canvas.circles == 0 && canvas.lines == 0, "indicator disappears on cancellation");
        firstButton.setEnabled(false);
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, firstX, 150));
        check(gestureSelected[0] == 22, "disabled actions are skipped");
        firstButton.setEnabled(true);
        gestureSelected[0] = 0;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(MotionEvent.meglerObtain(0, 0,
                MotionEvent.ACTION_POINTER_DOWN | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT), 2,
                new int[] { 0, 1 }, new float[] { 3, 30 }, new float[] { 150, 150 }));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, firstX, 150));
        check(gestureSelected[0] == 0 && !firstButton.isPressed(), "second finger cancels the gesture");
        platformBar.setVisibility(View.GONE);
        cancels = gestureChild.cancel;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, 3, 150));
        check(gestureChild.cancel == cancels && gestureSelected[0] == 0, "hidden app bar does not intercept");
        platformBar.setVisibility(View.VISIBLE);
        screenSize(300, 800);
        gestureDecor.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        platformBar.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        layout(gestureDecor, 300, 800);
        firstButton.getLocationInWindow(firstPosition);
        firstX = firstPosition[0] + firstButton.getWidth() / 2f;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 297, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 297, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, firstX, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, firstX, 150));
        check(gestureSelected[0] == 21, "portrait RTL selection uses physical positions");
        platformBar.getMenu().add(0, 23, 2, "More");
        platformBar.meglerMenuChanged();
        layout(gestureDecor, 300, 800);
        gestureItems = (ViewGroup) platformBar.getChildAt(0);
        View overflowButton = gestureItems.getChildAt(gestureItems.getChildCount() - 1);
        int[] overflowPosition = new int[2];
        overflowButton.getLocationInWindow(overflowPosition);
        float overflowX = overflowPosition[0] + overflowButton.getWidth() / 2f;
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_DOWN, 3, 100));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, 3, 150));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_MOVE, overflowX, 510));
        gestureDecor.superDispatchTouchEvent(event(MotionEvent.ACTION_UP, overflowX, 510));
        check(platformBar.isOverflowMenuShowing() && platformBar.getVisibility() == View.VISIBLE,
                "release on overflow opens normal app-bar menu");
        WindowManager.LayoutParams bottom = gestureContext.windows.layout;
        check(bottom.y + bottom.height == 502 && bottom.x >= 8 && bottom.x + bottom.width <= 292
                && overflowX >= bottom.x && overflowX <= bottom.x + bottom.width,
                "portrait overflow opens near the release position within the screen");
        platformBar.hideOverflowMenu();

        TestContext safeContext = new TestContext();
        FrameLayout root = new FrameLayout(safeContext);
        FrameAnchor anchor = new FrameAnchor(safeContext);
        anchor.frame.set(11, 23, 783, 271);
        root.addView(anchor, new FrameLayout.LayoutParams(48, 48));
        layout(root, 800, 300);
        int[] insets = megler.ViewRoot.screenInsetsMegler();
        int[] oldInsets = insets.clone();
        insets[0] = 11; insets[1] = 23; insets[2] = 17; insets[3] = 29;
        megler.MenuImpl safeMenu = new megler.MenuImpl(safeContext);
        android.graphics.drawable.Drawable menuIcon = new android.graphics.drawable.ColorDrawable(0xffffffff);
        safeMenu.add(0, 31, 0, "One").setIcon(menuIcon);
        megler.MenuImpl sub = (megler.MenuImpl) safeMenu.addSubMenu(1, 32, 1, "Group");
        sub.add(0, 33, 0, "Child");
        sub.add(0, 34, 1, "Another child");
        final int[] safeSelected = { 0 }, closed = { 0 };
        ListPopupWindow safePopup = PopupMenu.showMenu(safeContext, anchor, safeMenu, android.view.Gravity.END,
                item -> { safeSelected[0] = item.getItemId(); return true; }, () -> closed[0]++, new android.graphics.Point(200, 200));
        android.graphics.drawable.GradientDrawable menuBackground =
                (android.graphics.drawable.GradientDrawable) safeContext.windows.popup.getBackground();
        check(menuBackground.getColors()[0] == 0xffccdfef && menuBackground.getCornerRadius() == 8,
                "menu popup uses the rounded Aurora accent surface");
        ListAdapter menuAdapter = safePopup.getListView().getAdapter();
        LinearLayout firstRow = (LinearLayout) menuAdapter.getView(0, null, root);
        LinearLayout rowContent = (LinearLayout) firstRow.getChildAt(0);
        FrameLayout iconSlot = (FrameLayout) rowContent.getChildAt(0);
        ImageView menuIconView = (ImageView) iconSlot.getChildAt(0);
        check(menuIconView.getDrawable() != null
                && "One".contentEquals(((TextView) rowContent.getChildAt(1)).getText()),
                "menu row shows the application's icon and title");
        check(menuIconView.getDrawable() != menuIcon && menuIconView.getImageTintList().getDefaultColor() == 0xff000000,
                "menu icon is independently tinted to contrast with the light surface");
        LinearLayout groupedRow = (LinearLayout) menuAdapter.getView(1, null, root);
        check(groupedRow.getChildCount() == 2 && groupedRow.getChildAt(0).getBackground() != null,
                "different menu groups have a divider without an extra adapter row");
        LinearLayout submenuContent = (LinearLayout) groupedRow.getChildAt(1);
        ImageView submenuArrow = (ImageView) submenuContent.getChildAt(submenuContent.getChildCount() - 1);
        submenuArrow.getDrawable().setBounds(0, 0, 24, 24);
        ArrowCanvas arrowCanvas = new ArrowCanvas();
        submenuArrow.getDrawable().draw(arrowCanvas);
        check(arrowCanvas.lines == 2 && arrowCanvas.startX < arrowCanvas.endX,
                "LTR submenu has a right-pointing indicator");
        anchor.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        groupedRow = (LinearLayout) menuAdapter.getView(1, null, root);
        submenuContent = (LinearLayout) groupedRow.getChildAt(1);
        submenuArrow = (ImageView) submenuContent.getChildAt(submenuContent.getChildCount() - 1);
        submenuArrow.getDrawable().setBounds(0, 0, 24, 24);
        arrowCanvas = new ArrowCanvas();
        submenuArrow.getDrawable().draw(arrowCanvas);
        check(arrowCanvas.lines == 2 && arrowCanvas.startX > arrowCanvas.endX,
                "RTL submenu has a left-pointing indicator");
        anchor.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);
        WindowManager.LayoutParams safe = safeContext.windows.layout;
        check(safe.x + insets[0] >= 11 && safe.x + insets[0] + safe.width <= 783
                && safe.y + insets[1] >= 31 && safe.y + insets[1] + safe.height <= 263
                && safe.x + insets[0] + safe.width / 2 == 200
                && safe.y + insets[1] + safe.height == 192,
                "landscape popup stays near the finger and respects insets");
        anchor.frame.set(11, 23, 283, 771);
        layout(root, 300, 800);
        check(safeContext.windows.updates > 0 && safe.x + insets[0] >= 11
                && safe.x + insets[0] + safe.width <= 283 && safe.y + insets[1] >= 31
                && safe.y + insets[1] + safe.height <= 763,
                "resizing the window repositions the open menu in portrait");
        ListView safeList = safePopup.getListView();
        safeList.performItemClick(null, 1, 32);
        check(safeList.getAdapter().getCount() == 3 && safe.y + insets[1] >= 31
                && safe.y + insets[1] + safe.height <= 763,
                "submenu resizes within the visible frame");
        safeList.performItemClick(null, 2, 34);
        check(safeSelected[0] == 34 && closed[0] == 1 && !safePopup.isShowing(),
                "bottom submenu executes and closes once");
        int updates = safeContext.windows.updates;
        layout(root, 800, 300);
        check(safeContext.windows.updates == updates, "dismiss removes the layout listener");
        safePopup = PopupMenu.showMenu(safeContext, anchor, safeMenu, android.view.Gravity.END,
                item -> { safeSelected[0] = item.getItemId(); return true; }, () -> closed[0]++, new android.graphics.Point(200, 200));
        safeContext.windows.popup.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK));
        safeContext.windows.popup.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK));
        check(!safePopup.isShowing() && closed[0] == 2, "back dismisses bottom menu once");
        anchor.frame.set(11, 23, 783, 271);
        layout(root, 800, 300);
        safePopup = PopupMenu.showMenu(safeContext, anchor, safeMenu, android.view.Gravity.END,
                item -> { safeSelected[0] = item.getItemId(); return true; }, () -> closed[0]++, new android.graphics.Point(780, 30));
        safe = safeContext.windows.layout;
        check(safe.x + insets[0] + safe.width == 775 && safe.y + insets[1] == 38,
                "popup clamps to the right inset and opens below a finger near the top");
        safePopup.dismiss();
        anchor.frame.set(11, 23, 283, 771);
        layout(root, 300, 800);
        megler.MenuImpl longMenu = new megler.MenuImpl(safeContext);
        longMenu.add("A long menu title that needs more room than the portrait screen");
        ListPopupWindow longPopup = PopupMenu.showMenu(safeContext, anchor, longMenu, android.view.Gravity.END,
                item -> true, null);
        check(safeContext.windows.layout.width == 272 && safeContext.windows.layout.x + insets[0] == 11,
                "ordinary menu measures the label and fits a narrow visible screen");
        longPopup.dismiss();
        System.arraycopy(oldInsets, 0, insets, 0, insets.length);

        TestContext paddingContext = new TestContext();
        FrameAnchor paddingAnchor = new FrameAnchor(paddingContext);
        paddingAnchor.frame.set(0, 0, 300, 300);
        ListPopupWindow paddingPopup = new ListPopupWindow(paddingContext);
        paddingPopup.meglerSetGesturePosition(150, 200);
        paddingPopup.setAnchorView(paddingAnchor);
        paddingPopup.setOnDismissListener(null);
        paddingPopup.setBackgroundDrawable(new android.graphics.drawable.ColorDrawable() {
            @Override public boolean getPadding(android.graphics.Rect out) {
                out.set(0, 7, 0, 7);
                return true;
            }
        });
        paddingPopup.setAdapter(new BaseAdapter() {
            public int getCount() { return 2; }
            public Object getItem(int position) { return position; }
            public long getItemId(int position) { return position; }
            public View getView(int position, View recycled, ViewGroup parent) {
                View row = new View(paddingContext);
                row.setLayoutParams(new AbsListView.LayoutParams(100, 40));
                return row;
            }
        });
        paddingPopup.show();
        check(paddingContext.windows.layout.height == 110,
                "bottom popup includes row, list and background heights on first show");
        paddingPopup.getListView().measure(View.MeasureSpec.makeMeasureSpec(196, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(96, View.MeasureSpec.EXACTLY));
        paddingPopup.show();
        check(paddingContext.windows.layout.height == 110,
                "bottom popup counts list padding once after measurement");
        paddingAnchor.frame.set(0, 0, 300, 100);
        paddingPopup.show();
        check(paddingContext.windows.layout.height == 84, "bottom popup height fits the visible frame");
        paddingPopup.dismiss();
        nativeAppBarLifecycle();
        nativeAppOwnedToolbar();
        System.out.println("AuroraPulleyUiTest passed");
    }
}
