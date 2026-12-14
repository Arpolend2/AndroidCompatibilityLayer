package megler;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Rect;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.FrameLayout;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONObject;

/** Compose popups (DropdownMenu, overflow and long-press menus) shown as Aurora's popup menu. */
public final class ComposeMenuTest {
    private static final int ROOT = AccessibilityNodeProvider.HOST_VIEW_ID;
    private static final Rect BOUNDS = new Rect(0, 0, 200, 120);

    private static final class TestResources extends Resources {
        final Configuration configuration = new Configuration();
        final DisplayMetrics metrics = new DisplayMetrics();
        final Resources.Bag themeBag = new Resources.Bag();

        TestResources() throws Exception {
            super((ClassLoader) null);
            configuration.uiMode = Configuration.UI_MODE_TYPE_NORMAL | Configuration.UI_MODE_NIGHT_NO;
            configuration.orientation = Configuration.ORIENTATION_LANDSCAPE;
            metrics.density = 1f;
            for (Method method : Resources.Bag.class.getDeclaredMethods()) {
                if (!method.getName().equals("put")) continue;
                method.setAccessible(true);
                if (method.getParameterCount() == 5)
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8,
                            0xff000000, null, 0);
                else
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8,
                            0xff000000, null, 0, 0x01030001);
                return;
            }
            throw new AssertionError("style bag put method not found");
        }

        @Override public Bag meglerBag(int id) { return themeBag; }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
    }

    private static final class TestContext extends ContextWrapper {
        final TestResources resources;
        final Resources.Theme theme;

        TestContext() throws Exception {
            super(null);
            resources = new TestResources();
            theme = resources.newTheme();
            theme.applyStyle(0x01030001, true);
        }

        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
        @Override public String getPackageName() { return "test.package"; }
        @Override public Context getApplicationContext() { return this; }
        @Override public android.content.ContentResolver getContentResolver() { return null; }
        @Override public Object getSystemService(String name) { return null; }
    }

    private static final class Semantics extends AccessibilityNodeProvider {
        final View host;
        final Map<Integer, AccessibilityNodeInfo> nodes = new HashMap<>();
        int clicked = -1;
        int clicks;
        int scrollNodeId = -1;
        String[][] scrollPages;
        int scrollPage;
        int scrollCalls;
        boolean rejectScroll;
        Runnable onClick;

        Semantics(View host) { this.host = host; }

        AccessibilityNodeInfo node(int id, String type, String text) {
            AccessibilityNodeInfo info = new AccessibilityNodeInfo();
            info.setSource(host, id);
            info.setClassName(type);
            info.setText(text);
            info.setVisibleToUser(true);
            info.setEnabled(true);
            info.setBoundsInScreen(BOUNDS);
            nodes.put(id, info);
            return info;
        }

        void child(int parent, int child) { nodes.get(parent).addChild(host, child); }

        void clickable(int id) {
            AccessibilityNodeInfo info = nodes.get(id);
            info.setClickable(true);
            info.addAction(AccessibilityNodeInfo.ACTION_CLICK);
        }

        void configureScrollPages(int nodeId, String[][] pages) {
            scrollNodeId = nodeId;
            scrollPages = pages;
            scrollPage = 0;
        }

        private void buildScrollPage() {
            nodes.clear();
            AccessibilityNodeInfo root = node(ROOT, "android.view.View", null);
            root.addChild(host, scrollNodeId);
            AccessibilityNodeInfo scroll = node(scrollNodeId, "android.view.View", null);
            scroll.setScrollable(true);
            if (scrollPage > 0) scroll.addAction(AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD);
            if (scrollPage < scrollPages.length - 1) scroll.addAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
            for (int i = 0; i < scrollPages[scrollPage].length; i++) {
                int id = 1000 + scrollPage * 100 + i;
                AccessibilityNodeInfo row = node(id, "android.view.View", scrollPages[scrollPage][i]);
                clickable(id);
                scroll.addChild(host, id);
            }
        }

        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
            if (scrollPages != null) buildScrollPage();
            return nodes.get(id);
        }

        @Override public boolean performAction(int id, int action, android.os.Bundle args) {
            if (scrollPages != null && id == scrollNodeId) {
                if (rejectScroll) return false;
                if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD && scrollPage < scrollPages.length - 1) {
                    scrollPage++;
                    scrollCalls++;
                    return true;
                }
                if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD && scrollPage > 0) {
                    scrollPage--;
                    scrollCalls++;
                    return true;
                }
                return false;
            }
            if (action != AccessibilityNodeInfo.ACTION_CLICK || !nodes.containsKey(id)) return false;
            clicked = id;
            clicks++;
            if (onClick != null) onClick.run();
            return true;
        }
    }

    /* A Compose popup's window (PopupLayout): Back and a touch outside dismiss it, as onDismissRequest removes it. */
    private static final class Popup extends FrameLayout {
        final View host;
        final Semantics semantics;
        final List<String> keys = new ArrayList<>();
        final List<Boolean> hides = new ArrayList<>();
        boolean handlesBack = true, handlesOutside, removeOnDismiss = true, stopped, removed;
        int outside;
        ComposeMenu menu;

        Popup(Context context) {
            super(context);
            host = new View(context);
            semantics = new Semantics(host);
            host.setAccessibilityDelegate(new View.AccessibilityDelegate() {
                @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View view) {
                    return semantics;
                }
            });
            addView(host);
            semantics.node(ROOT, "android.view.View", null);
        }

        ComposeMenu watch() {
            return watch(popupParams());
        }

        ComposeMenu watch(WindowManager.LayoutParams lp) {
            check(ComposeMenu.candidate(lp), "a wrap-content panel is a menu candidate");
            menu = new ComposeMenu(this, lp, hides::add, () -> stopped);
            return menu;
        }

        boolean hidden() { return !hides.isEmpty() && hides.get(hides.size() - 1); }

        void frame() { frame(100); }

        void frame50ms() { frame(50); }

        private void frame(long elapsed) {
            try {
                if (menu != null) {
                    Field last = ComposeMenu.class.getDeclaredField("lastUpdateMs");
                    last.setAccessible(true);
                    last.setLong(menu, android.os.SystemClock.uptimeMillis() - elapsed);
                }
                getViewTreeObserver().dispatchOnPreDraw();
            } catch (ReflectiveOperationException failure) {
                throw new AssertionError(failure);
            }
        }

        void preDraw() {
            frame();
            frame();
        }

        void remove() {
            removed = true;
            if (menu != null) menu.close();
        }

        @Override public boolean dispatchKeyEvent(KeyEvent e) {
            if (e.getKeyCode() != KeyEvent.KEYCODE_BACK || !handlesBack) return false;
            keys.add(e.getAction() == KeyEvent.ACTION_DOWN ? "down" : "up");
            if (e.getAction() == KeyEvent.ACTION_UP && removeOnDismiss) remove();
            return true;
        }

        @Override public boolean dispatchTouchEvent(MotionEvent e) {
            if (e.getActionMasked() != MotionEvent.ACTION_OUTSIDE) return super.dispatchTouchEvent(e);
            outside++;
            if (handlesOutside && removeOnDismiss) remove();
            return handlesOutside;
        }
    }

    private static WindowManager.LayoutParams popupParams() {
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams();
        lp.type = WindowManager.LayoutParams.TYPE_APPLICATION_PANEL;
        lp.width = ViewGroup.LayoutParams.WRAP_CONTENT;
        lp.height = ViewGroup.LayoutParams.WRAP_CONTENT;
        lp.flags = 0;
        return lp;
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static JSONObject model() throws Exception { return new JSONObject(Native.uiPayload); }

    private static void text(Semantics tree, int parent, int id, String text) {
        tree.node(id, "android.widget.TextView", text);
        tree.child(parent, id);
    }

    /* A DropdownMenuItem: a clickable row with its text below it. */
    private static AccessibilityNodeInfo row(Semantics tree, int parent, int id, String label) {
        AccessibilityNodeInfo row = tree.node(id, "android.view.View", null);
        tree.clickable(id);
        tree.child(parent, id);
        text(tree, id, id + 100, label);
        return row;
    }

    private static Semantics addSemanticsHost(Popup popup) {
        View host = new View(popup.getContext());
        Semantics semantics = new Semantics(host);
        host.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View view) {
                return semantics;
            }
        });
        popup.addView(host);
        semantics.node(ROOT, "android.view.View", null);
        return semantics;
    }

    private static void touch(int action, float x, float y) {
        MotionEvent e = MotionEvent.obtain(0, 0, action, x, y, 0);
        HeldTouch.update(e);
        e.recycle();
    }

    private static void runReopen(ComposeMenu menu) throws Exception {
        Field field = ComposeMenu.class.getDeclaredField("reopen");
        field.setAccessible(true);
        ((Runnable) field.get(menu)).run();
    }

    private static void runOpenSettle(ComposeMenu menu) throws Exception {
        Field field = ComposeMenu.class.getDeclaredField("settleOpen");
        field.setAccessible(true);
        ((Runnable) field.get(menu)).run();
    }

    private static void testLongPressMenu(Context context) throws Exception {
        touch(MotionEvent.ACTION_DOWN, 300, 150);
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Copy");
        AccessibilityNodeInfo paste = popup.semantics.node(2, "android.view.View", null);
        paste.setClickable(true);
        paste.setEnabled(false);
        popup.semantics.child(ROOT, 2);
        text(popup.semantics, 2, 102, "Paste");
        popup.watch();
        touch(MotionEvent.ACTION_UP, 300, 150);
        check(HeldTouch.takeRecent(500) == null, "the long press that opened the menu opens no other at its release");
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden(), "Compose menu opens natively and its window hides");
        JSONObject model = model();
        check("menu".equals(model.getString("kind")) && !model.getBoolean("nested")
                && "".equals(model.getString("title")), "Compose rows become a plain Aurora popup menu");
        JSONArray items = model.getJSONArray("items");
        check(items.length() == 2 && "Copy".equals(items.getJSONObject(0).getString("title"))
                && items.getJSONObject(0).getBoolean("enabled")
                && !items.getJSONObject(1).getBoolean("enabled"), "row labels and disabled rows are kept");
        JSONObject anchor = model.getJSONObject("anchor");
        check(anchor.getInt("x") == 300 && anchor.getInt("y") == 150 && anchor.getInt("width") == 1
                && anchor.getInt("height") == 1 && anchor.getInt("screenWidth") == 800,
                "the menu is anchored at the long-press point");
        int request = Native.uiId;

        UiActions.deliver(request, UiActions.SELECT, 65536 + 1);
        check(popup.semantics.clicks == 0, "a disabled row cannot be chosen");
        UiActions.deliver(request, UiActions.SELECT, 65536);
        check(popup.semantics.clicked == 1 && Native.uiOperation == UiActions.OPEN,
                "choosing a row clicks it through its semantics; the app closes the menu");

        popup.semantics.nodes.get(101).setText("Copy link");
        popup.preDraw();
        check(Native.uiOperation == UiActions.UPDATE && model().getInt("revision") == 2
                && "Copy link".equals(model().getJSONArray("items").getJSONObject(0).getString("title")),
                "recomposition updates the native menu");
        int clicks = popup.semantics.clicks;
        UiActions.deliver(request, UiActions.SELECT, 65536);
        check(popup.semantics.clicks == clicks, "a choice from an outdated revision is ignored");

        UiActions.deliver(request, UiActions.BACK, -1);
        check(popup.keys.size() == 2 && "down".equals(popup.keys.get(0)) && "up".equals(popup.keys.get(1))
                && popup.removed && Native.uiOperation == UiActions.CLOSE,
                "Back and a tap outside reach the Compose popup as Back, which dismisses it");
    }

    private static void testOverflowAtRelease(Context context) throws Exception {
        touch(MotionEvent.ACTION_DOWN, 700, 20);
        touch(MotionEvent.ACTION_UP, 705, 25);
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Settings");
        popup.watch();
        popup.preDraw();
        JSONObject anchor = model().getJSONObject("anchor");
        check(anchor.getInt("x") == 705 && anchor.getInt("y") == 25 && anchor.getInt("width") == 1,
                "an overflow menu opened by a tap is anchored where the tap was released");
        popup.remove();
        check(Native.uiOperation == UiActions.CLOSE, "removing the popup window closes the native menu");

        Popup later = new Popup(context);
        row(later.semantics, ROOT, 1, "Help");
        later.layout(120, 80, 320, 200);
        later.watch();
        later.preDraw();
        anchor = model().getJSONObject("anchor");
        check(anchor.getInt("x") == 120 && anchor.getInt("y") == 80 && anchor.getInt("width") == 1,
                "without a touch the menu opens at the popup's corner");
        later.remove();
    }

    private static void testChoices(Context context) throws Exception {
        Popup popup = new Popup(context);
        Semantics tree = popup.semantics;
        text(tree, ROOT, 1, "Text size");
        AccessibilityNodeInfo small = tree.node(2, "android.view.View", null);
        small.setCheckable(true);
        small.setChecked(true);
        tree.child(ROOT, 2);
        text(tree, 2, 102, "Small");
        AccessibilityNodeInfo large = row(tree, ROOT, 3, "Large");
        large.setCheckable(true);
        large.setChecked(false);
        row(tree, ROOT, 4, "Bold");
        AccessibilityNodeInfo box = tree.node(5, "android.widget.CheckBox", null);
        box.setCheckable(true);
        box.setChecked(true);
        tree.clickable(5);
        tree.child(4, 5);
        popup.watch();
        popup.preDraw();
        JSONObject model = model();
        JSONArray items = model.getJSONArray("items");
        check("Text size".equals(model.getString("title")) && items.length() == 3,
                "text above the rows is the menu's title");
        JSONObject first = items.getJSONObject(0), second = items.getJSONObject(1), third = items.getJSONObject(2);
        check(first.getBoolean("checkable") && first.getBoolean("checked") && first.getBoolean("radio")
                && first.getBoolean("enabled"), "a selected selectable row is a checked radio item");
        check(second.getBoolean("checkable") && !second.getBoolean("checked") && second.getBoolean("radio"),
                "its siblings are radio items too");
        check(third.getBoolean("checkable") && third.getBoolean("checked") && !third.getBoolean("radio"),
                "a row with a checkbox is a checkable item");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536);
        check(tree.clicked == 2, "the selected row can still be chosen, as on Android");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536 + 2);
        check(tree.clicked == 4, "a checkbox row is chosen through the row");
        popup.remove();
    }

    private static void testPaneAndContainers(Context context) throws Exception {
        Popup popup = new Popup(context);
        Semantics tree = popup.semantics;
        AccessibilityNodeInfo scrim = tree.node(1, "android.view.View", null);
        scrim.setContentDescription("Dismiss surface");
        tree.clickable(1);
        tree.child(ROOT, 1);
        AccessibilityNodeInfo pane = tree.node(2, "android.view.View", null);
        pane.setPaneTitle("Actions");
        pane.setVisibleToUser(false);
        pane.addAction(AccessibilityNodeInfo.ACTION_DISMISS);
        tree.child(ROOT, 2);
        tree.node(3, "android.view.View", null);
        tree.clickable(3);
        tree.child(2, 3);
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == 0 && !popup.hidden(),
                "a visible modal scrim is not a one-item menu while its pane is entering");
        pane.setVisibleToUser(true);
        row(tree, 3, 10, "First");
        row(tree, 3, 20, "Second");
        popup.preDraw();
        JSONArray items = model().getJSONArray("items");
        check(Native.uiOperation == UiActions.OPEN && popup.hidden() && items.length() == 2
                && "First".equals(items.getJSONObject(0).getString("title"))
                && "Second".equals(items.getJSONObject(1).getString("title")),
                "pane actions are read through a clickable container without including its scrim");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65537);
        check(tree.clicked == 20, "selection invokes the actual nested action, not the container or scrim");
        popup.remove();
    }

    private static void testVisibleChildrenOfInvisibleContainer(Context context) throws Exception {
        Popup popup = new Popup(context);
        popup.semantics.nodes.get(ROOT).setVisibleToUser(false);
        row(popup.semantics, ROOT, 1, "Visible");
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden()
                && model().getJSONArray("items").length() == 1,
                "a structural node's visibility does not override its visible accessibility children");
        popup.remove();
    }

    private static void testPaneAcrossHosts(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Dismiss surface");
        Semantics content = addSemanticsHost(popup);
        content.nodes.get(ROOT).setPaneTitle("Actions");
        row(content, ROOT, 1, "Real action");
        popup.watch();
        popup.preDraw();
        JSONArray items = model().getJSONArray("items");
        check(items.length() == 1 && "Real action".equals(items.getJSONObject(0).getString("title")),
                "a modal pane excludes scrims belonging to a different semantics host");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536);
        check(content.clicked == 1 && popup.semantics.clicks == 0,
                "the selected pane retains its own provider and node ID");
        popup.remove();
    }

    private static void testLateSemantics(Context context) throws Exception {
        Popup quick = new Popup(context);
        quick.watch();
        quick.getViewTreeObserver().dispatchOnPreDraw();
        row(quick.semantics, ROOT, 1, "Next frame action");
        quick.getViewTreeObserver().dispatchOnPreDraw();
        check(quick.hidden(), "rows composed in the very next frame hide Android's popup before it draws, unthrottled");
        quick.remove();

        Popup popup = new Popup(context);
        popup.watch();
        Native.uiOperation = 0;
        for (int i = 0; i < 40; i++) popup.frame();
        row(popup.semantics, ROOT, 1, "Late action");
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden(),
                "a slow Compose enter transition does not permanently disable menu recognition");
        popup.remove();
    }

    private static void testNonFocusableDropdown(Context context) throws Exception {
        Popup dropdown = new Popup(context);
        row(dropdown.semantics, ROOT, 1, "Sort by");
        WindowManager.LayoutParams lp = popupParams();
        lp.flags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
        dropdown.watch(lp);
        Native.uiOperation = 0;
        dropdown.preDraw();
        check(Native.uiOperation == UiActions.OPEN && dropdown.hidden(),
                "a non-focusable Compose dropdown opens as an Aurora popup");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536);
        check(dropdown.semantics.clicked == 1, "a non-focusable dropdown item remains actionable");
        dropdown.remove();

        Popup tooltip = new Popup(context);
        text(tooltip.semantics, ROOT, 1, "Shows the menu");
        tooltip.watch(lp);
        Native.uiOperation = 0;
        tooltip.preDraw();
        check(Native.uiOperation == 0 && !tooltip.hidden(),
                "a non-menu non-focusable popup remains an Android window");
        tooltip.remove();
    }

    private static Popup fallback(Context context, String what, java.util.function.Consumer<Semantics> content)
            throws Exception {
        Popup popup = new Popup(context);
        content.accept(popup.semantics);
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == 0 && !popup.hidden(), what + " stays Android's popup");
        int clicks = popup.semantics.clicks;
        popup.preDraw();
        check(Native.uiOperation == 0 && popup.semantics.clicks == clicks, what + " is no longer watched");
        popup.remove();
        return popup;
    }

    private static void testFilteredRows(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "One");
        text(popup.semantics, ROOT, 2, "Footer");
        popup.semantics.nodes.get(ROOT).setScrollable(true);
        row(popup.semantics, ROOT, 3, "Unsupported row");
        AccessibilityNodeInfo button = popup.semantics.node(4, "android.widget.Button", "More");
        popup.semantics.clickable(4);
        popup.semantics.child(3, 4);
        AccessibilityNodeInfo editor = popup.semantics.node(5, "android.widget.EditText", "query");
        editor.setEditable(true);
        popup.semantics.child(ROOT, 5);
        row(popup.semantics, ROOT, 6, "Search");
        View customSibling = new View(context);
        customSibling.setClickable(true);
        popup.addView(customSibling);
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == 0 && !popup.hidden(),
                "unsupported rows and editor keep the whole popup on Android");
        popup.remove();

        Popup onlyUnsupported = new Popup(context);
        AccessibilityNodeInfo range = onlyUnsupported.semantics.node(1, "android.widget.SeekBar", "Volume");
        range.setClickable(true);
        range.addAction(AccessibilityNodeInfo.ACTION_CLICK);
        onlyUnsupported.semantics.child(ROOT, 1);
        onlyUnsupported.watch();
        Native.uiOperation = 0;
        onlyUnsupported.preDraw();
        check(Native.uiOperation == 0 && !onlyUnsupported.hidden(),
                "a menu with no representable actions never hides Android behind an empty native popup");
        onlyUnsupported.remove();
    }

    private static void testMultipleHosts(Context context) throws Exception {
        Popup popup = new Popup(context);
        Semantics second = addSemanticsHost(popup);
        row(popup.semantics, ROOT, 1, "First host");
        row(second, ROOT, 1, "Second host");
        popup.watch();
        popup.preDraw();
        JSONArray items = model().getJSONArray("items");
        check(items.length() == 2 && "First host".equals(items.getJSONObject(0).getString("title"))
                && "Second host".equals(items.getJSONObject(1).getString("title")),
                "supported rows from multiple semantics hosts are combined");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536 + 1);
        check(second.clicked == 1, "each row dispatches through its own semantics provider");
        popup.remove();
    }

    private static void testSelectionAfterModelBecomesUnsafe(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "First");
        row(popup.semantics, ROOT, 2, "Second");
        popup.watch();
        popup.preDraw();
        int request = Native.uiId;
        AccessibilityNodeInfo editor = popup.semantics.node(3, "android.widget.EditText", "query");
        editor.setEditable(true);
        popup.semantics.child(ROOT, 3);
        UiActions.deliver(request, UiActions.SELECT, 65536);
        check(popup.semantics.clicks == 0 && !popup.hidden() && Native.uiOperation == UiActions.CLOSE,
                "selection after unsupported content appears restores Android without invoking a stale item");
        popup.remove();

        Popup incomplete = new Popup(context);
        row(incomplete.semantics, ROOT, 1, "First");
        row(incomplete.semantics, ROOT, 2, "Second");
        incomplete.watch();
        incomplete.preDraw();
        request = Native.uiId;
        incomplete.semantics.nodes.remove(102);
        UiActions.deliver(request, UiActions.SELECT, 65536);
        check(incomplete.semantics.clicks == 0 && !incomplete.hidden() && Native.uiOperation == UiActions.CLOSE,
                "selection from an incomplete semantics tree restores Android without invoking an item");
        incomplete.remove();
    }

    private static void testScrollablePages(Context context) throws Exception {
        Popup popup = new Popup(context);
        popup.semantics.configureScrollPages(50, new String[][] {{"First page"}, {"Second page"}});
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();

        int request = Native.uiId;
        JSONObject firstPage = model();
        JSONArray items = firstPage.getJSONArray("items");
        check(Native.uiOperation == UiActions.OPEN && items.length() == 2
                && "First page".equals(items.getJSONObject(0).getString("title"))
                && items.getJSONObject(1).getInt("scrollDirection") == 1,
                "a scrollable Compose menu shows its visible rows and a next-page arrow");

        UiActions.deliver(request, UiActions.SELECT, 65536 + 1);
        check(popup.semantics.scrollPage == 1 && popup.semantics.scrollCalls == 1,
                "the next-page arrow scrolls the source Compose menu");
        popup.preDraw();
        JSONObject secondPage = model();
        items = secondPage.getJSONArray("items");
        check(Native.uiOperation == UiActions.UPDATE && secondPage.getInt("revision") == 2
                && items.length() == 2 && items.getJSONObject(0).getInt("scrollDirection") == -1
                && "Second page".equals(items.getJSONObject(1).getString("title")),
                "the Aurora menu refreshes visible rows and adds a previous-page arrow");

        UiActions.deliver(request, UiActions.SELECT, 2 * 65536);
        check(popup.semantics.scrollPage == 0 && popup.semantics.scrollCalls == 2,
                "the previous-page arrow scrolls the source menu backward");
        popup.preDraw();
        UiActions.deliver(request, UiActions.SELECT, 3 * 65536);
        check(popup.semantics.clicked == 1000,
                "after paging, selection uses the current visible node ID");
        popup.remove();

        Popup refused = new Popup(context);
        refused.semantics.configureScrollPages(50, new String[][] {{"Visible"}, {"Hidden"}});
        refused.semantics.rejectScroll = true;
        refused.watch();
        refused.preDraw();
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536 + 1);
        check(!refused.hidden() && Native.uiOperation == UiActions.CLOSE,
                "a refused accessibility scroll restores the working Android popup");
        refused.remove();
    }

    private static void testBoundedMenus(Context context) throws Exception {
        Popup many = new Popup(context);
        for (int i = 0; i < 257; i++) row(many.semantics, ROOT, i * 1000 + 1, "Action " + i);
        many.watch();
        Native.uiOperation = 0;
        many.preDraw();
        check(Native.uiOperation == 0 && !many.hidden(),
                "menus above the item limit stay Android rather than losing actions");
        many.remove();

        Popup large = new Popup(context);
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < 1000; i++) text.append('x');
        for (int i = 0; i < 90; i++) row(large.semantics, ROOT, i * 1000 + 1, text.toString());
        large.watch();
        Native.uiOperation = 0;
        large.preDraw();
        check(Native.uiOperation == 0 && !large.hidden(),
                "oversized menu payloads stay Android rather than losing actions");
        large.remove();

        Popup oversized = new Popup(context);
        for (int i = 0; i < 7; i++) text.append(text.toString());
        row(oversized.semantics, ROOT, 1, text.toString());
        oversized.watch();
        Native.uiOperation = 0;
        oversized.preDraw();
        check(Native.uiOperation == 0 && !oversized.hidden(),
                "discarding every oversized action never opens an empty native menu");
        oversized.remove();
    }

    private static void testFallbacks(Context context) throws Exception {
        fallback(context, "a tooltip", tree -> text(tree, ROOT, 1, "Shows the menu"));

        Popup plain = new Popup(context);
        plain.removeView(plain.host);
        View item = new View(context);
        item.setClickable(true);
        plain.addView(item);
        plain.watch();
        Native.uiOperation = 0;
        plain.preDraw();
        check(Native.uiOperation == 0 && plain.hides.isEmpty(), "an Android popup without Compose is left alone");

        WindowManager.LayoutParams lp = popupParams();
        lp.flags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE;
        check(ComposeMenu.candidate(lp), "a non-focusable dropdown is checked for menu semantics");
        lp.flags = WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        check(!ComposeMenu.candidate(lp), "a non-touchable popup is not a menu candidate");
        lp = popupParams();
        lp.width = ViewGroup.LayoutParams.MATCH_PARENT;
        check(ComposeMenu.candidate(lp), "a full-width Compose popup is still a menu candidate");
        lp = popupParams();
        lp.type = WindowManager.LayoutParams.TYPE_APPLICATION;
        check(!ComposeMenu.candidate(lp), "a dialog's window is not a popup menu");
    }

    private static void testPendingAndExit(Context context) throws Exception {
        Popup popup = new Popup(context);
        popup.watch();
        Native.uiOperation = 0;
        popup.preDraw();
        check(Native.uiOperation == 0 && popup.hides.isEmpty(), "an empty composition is waited for");
        AccessibilityNodeInfo item = row(popup.semantics, ROOT, 1, "Share");
        item.setVisibleToUser(false);
        popup.preDraw();
        check(Native.uiOperation == 0 && popup.hidden(),
                "an actionable row is hidden from Android even while transparent during its enter animation");
        item.setVisibleToUser(true);
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden(), "the menu opens once its rows show");
        item.setVisibleToUser(false);
        popup.preDraw();
        check(Native.uiOperation == UiActions.CLOSE && popup.hidden(),
                "a transparent but still actionable row closes the native menu without exposing Android's popup");
        item.setVisibleToUser(true);
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden(), "rows that show again open it again");
        popup.remove();
    }

    private static void testInitialModelStabilization(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "First");
        popup.watch();
        Native.uiOperation = 0;

        popup.frame();
        check(Native.uiOperation == 0 && popup.hidden(),
                "the Android popup is hidden as soon as the first actionable menu snapshot is seen");
        row(popup.semantics, ROOT, 2, "Second");
        popup.frame();
        check(Native.uiOperation == 0 && popup.hidden(),
                "a changed initial snapshot stays hidden while the native model settles");
        popup.frame();
        JSONArray items = model().getJSONArray("items");
        check(Native.uiOperation == UiActions.OPEN && popup.hidden() && items.length() == 2,
                "the stable menu opens with the complete current semantics");
        popup.remove();
    }

    private static void testInitialModelSettlesWithoutRedraw(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Stable");
        popup.watch();
        Native.uiOperation = 0;

        popup.frame();
        check(Native.uiOperation == 0 && popup.hidden(),
                "Android's popup is hidden before the delayed native menu opens");
        runOpenSettle(popup.menu);
        check(Native.uiOperation == UiActions.OPEN && popup.hidden()
                && "Stable".equals(model().getJSONArray("items").getJSONObject(0).getString("title")),
                "the delayed semantics sample opens the menu without another draw");
        popup.remove();
    }

    private static void testNativeMenuPollingAndActionRefresh(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Before");
        popup.watch();
        popup.preDraw();
        check(Native.uiOperation == UiActions.OPEN && popup.hidden(), "the native menu is open before polling");

        popup.semantics.onClick = () -> popup.semantics.nodes.get(101).setText("After");
        popup.frame50ms();
        check(Native.uiOperation == UiActions.OPEN,
                "the hidden native menu does not republish its model at the old 20-Hz interval");
        UiActions.deliver(Native.uiId, UiActions.SELECT, 65536);
        popup.frame();
        check(Native.uiOperation == UiActions.UPDATE
                && "After".equals(model().getJSONArray("items").getJSONObject(0).getString("title")),
                "a native selection forces the changed model into the same next frame");
        popup.remove();
    }

    private static void testChangingInitialModelHasBoundedWait(Context context) throws Exception {
        Popup popup = new Popup(context);
        row(popup.semantics, ROOT, 1, "Initial");
        popup.watch();
        Native.uiOperation = 0;

        int frames = 0;
        while (frames < 8 && Native.uiOperation == 0) {
            popup.semantics.nodes.get(101).setText("Changing " + frames);
            popup.frame();
            check(popup.hidden(), "a changing native menu model never exposes the Android popup");
            frames++;
        }
        JSONArray items = model().getJSONArray("items");
        check(Native.uiOperation == UiActions.OPEN && frames <= 6 && popup.hidden()
                && "Changing 5".equals(items.getJSONObject(0).getString("title")),
                "changing semantics cannot block opening forever and the latest snapshot is used");
        popup.remove();
    }

    private static void testDismissAndFailure(Context context) throws Exception {
        Popup outside = new Popup(context);
        row(outside.semantics, ROOT, 1, "One");
        outside.handlesBack = false;
        outside.handlesOutside = true;
        outside.removeOnDismiss = false;
        ComposeMenu menu = outside.watch();
        outside.preDraw();
        UiActions.deliver(Native.uiId, UiActions.DISMISS, 0);
        check(outside.outside == 1 && Native.uiOperation == UiActions.CLOSE && outside.hidden(),
                "a popup that ignores Back is dismissed by a touch outside it");
        outside.preDraw();
        check(Native.uiOperation == UiActions.CLOSE, "the menu is not opened again while the popup is dismissed");
        runReopen(menu);
        runOpenSettle(menu);
        check(Native.uiOperation == UiActions.OPEN && outside.hidden(),
                "a popup its app keeps after the dismissal is shown again as the native menu");
        outside.remove();

        Popup stubborn = new Popup(context);
        row(stubborn.semantics, ROOT, 1, "One");
        stubborn.handlesBack = false;
        stubborn.watch();
        stubborn.preDraw();
        UiActions.deliver(Native.uiId, UiActions.BACK, -1);
        check(!stubborn.hidden() && Native.uiOperation == UiActions.CLOSE,
                "a popup that handles neither Back nor a touch outside is shown as Android's");
        stubborn.remove();

        Popup failed = new Popup(context);
        row(failed.semantics, ROOT, 1, "One");
        failed.watch();
        failed.preDraw();
        check(failed.hidden(), "the menu opened");
        UiActions.deliver(Native.uiId, UiActions.FAILED, 0);
        check(!failed.hidden(), "a native menu that failed leaves Android's popup on the screen");
        failed.remove();

        Popup refused = new Popup(context);
        row(refused.semantics, ROOT, 1, "One");
        refused.watch();
        Native.acceptUiRequest = false;
        refused.preDraw();
        Native.acceptUiRequest = true;
        check(!refused.hidden() && !refused.hides.isEmpty(),
                "a native menu that cannot open restores Android's popup after suppressing its transition");
        refused.remove();

        Popup paused = new Popup(context);
        row(paused.semantics, ROOT, 1, "One");
        paused.watch();
        paused.stopped = true;
        Native.uiOperation = 0;
        paused.preDraw();
        check(Native.uiOperation == 0, "nothing opens while the activity is stopped");
        paused.stopped = false;
        paused.preDraw();
        check(Native.uiOperation == UiActions.OPEN && paused.hidden(), "the menu opens when the activity is back");
        paused.remove();
    }

    private static void testHeldTouch() {
        touch(MotionEvent.ACTION_DOWN, 10, 20);
        touch(MotionEvent.ACTION_UP, 12, 22);
        android.graphics.Point point = HeldTouch.takeRecent(500);
        check(point != null && point.x == 12 && point.y == 22, "a recent release is offered once");
        check(HeldTouch.takeRecent(500) == null, "and only once");
        touch(MotionEvent.ACTION_DOWN, 10, 20);
        touch(MotionEvent.ACTION_CANCEL, 10, 20);
        check(HeldTouch.takeRecent(500) == null, "a cancelled touch is no point for a menu");
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Native.acceptUiRequest = true;
        Context context = new TestContext();
        testHeldTouch();
        testLongPressMenu(context);
        testOverflowAtRelease(context);
        testChoices(context);
        testNonFocusableDropdown(context);
        testPaneAndContainers(context);
        testVisibleChildrenOfInvisibleContainer(context);
        testPaneAcrossHosts(context);
        testLateSemantics(context);
        testFilteredRows(context);
        testSelectionAfterModelBecomesUnsafe(context);
        testScrollablePages(context);
        testMultipleHosts(context);
        testBoundedMenus(context);
        testFallbacks(context);
        testPendingAndExit(context);
        testInitialModelStabilization(context);
        testInitialModelSettlesWithoutRedraw(context);
        testNativeMenuPollingAndActionRefresh(context);
        testChangingInitialModelHasBoundedWait(context);
        testDismissAndFailure(context);
        System.out.println("ComposeMenu tests passed");
    }
}
