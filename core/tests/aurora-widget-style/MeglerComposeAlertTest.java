package android.app;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Rect;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Display;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.lang.reflect.Method;
import java.util.HashMap;
import java.util.Map;
import megler.Native;
import megler.UiActions;
import org.json.JSONArray;
import org.json.JSONObject;

/** Compose semantic dialogs and menu-like row windows bridged to native Aurora surfaces. */
public final class MeglerComposeAlertTest {
    private static final Rect BOUNDS = new Rect(0, 0, 800, 400);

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
        final TestWindowManager windows = new TestWindowManager();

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
        @Override public Object getSystemService(String name) {
            return Context.WINDOW_SERVICE.equals(name) ? windows : null;
        }
    }

    private static final class TestWindowManager implements WindowManager {
        @Override public Display getDefaultDisplay() { return null; }
        @Override public void addView(View view, ViewGroup.LayoutParams params) { view.setLayoutParams(params); }
        @Override public void updateViewLayout(View view, ViewGroup.LayoutParams params) {}
        @Override public void removeView(View view) {}
        @Override public void removeViewImmediate(View view) {}
    }

    private static final class Semantics extends AccessibilityNodeProvider {
        final View host;
        final Map<Integer, AccessibilityNodeInfo> nodes = new HashMap<>();
        int clicked = -1;
        int clicks;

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

        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) { return nodes.get(id); }

        @Override public boolean performAction(int id, int action, android.os.Bundle args) {
            if (action != AccessibilityNodeInfo.ACTION_CLICK || !nodes.containsKey(id)) return false;
            clicked = id;
            clicks++;
            return true;
        }
    }

    private static final class ComposeDialog extends Dialog {
        final FrameLayout content = new FrameLayout(getContext());
        final View host = new View(getContext());
        final Semantics semantics = new Semantics(host);
        int backs;

        ComposeDialog(Context context) {
            super(context);
            host.setAccessibilityDelegate(new View.AccessibilityDelegate() {
                @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View view) {
                    return semantics;
                }
            });
            content.addView(host);
            setContentView(content);
        }

        @Override public void onBackPressed() {
            backs++;
            dismiss();
        }

        void preDraw() { getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw(); }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void touch(int action, float x, float y) {
        MotionEvent event = MotionEvent.obtain(0, 0, action, x, y, 0);
        megler.HeldTouch.update(event);
        event.recycle();
    }

    private static void deliver(int id, int action, int value) throws Exception {
        Method method = UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        method.setAccessible(true);
        method.invoke(null, id, action, value);
    }

    private static JSONObject model() throws Exception { return new JSONObject(Native.uiPayload); }

    private static void addText(Semantics tree, int parent, int id, String text, boolean heading) {
        AccessibilityNodeInfo info = tree.node(id, "android.widget.TextView", text);
        info.setHeading(heading);
        tree.child(parent, id);
    }

    private static void addButton(Semantics tree, int parent, int id, String text, boolean enabled) {
        AccessibilityNodeInfo button = tree.node(id, "android.widget.Button", null);
        button.setEnabled(enabled);
        tree.clickable(id);
        tree.child(parent, id);
        addText(tree, id, id + 100, text, false);
    }

    private static ComposeDialog basic(Context context) {
        ComposeDialog dialog = new ComposeDialog(context);
        dialog.semantics.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addText(dialog.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 1, "Confirm action", false);
        addText(dialog.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 2, "Proceed now?", false);
        addButton(dialog.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 3, "Cancel", true);
        addButton(dialog.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 5, "Continue", true);
        return dialog;
    }

    private static void testButtonsAndBack(Context context) throws Exception {
        ComposeDialog dialog = basic(context);
        dialog.getWindow().setFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND,
                WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == UiActions.OPEN, "Compose dialog opens natively");
        View sourceWindow = dialog.mDecor;
        int flags = dialog.getWindow().getAttributes().flags;
        check(sourceWindow.getAlpha() == 0f
                && (flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) != 0
                && (flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) == 0,
                "the Android dialog surface is hidden while its Aurora dialog is active");
        JSONObject model = model();
        check("Confirm action".equals(model.getString("title")), "first plain text supplies title");
        check("Proceed now?".equals(model.getString("message")), "dialog text stays in the message");
        JSONArray buttons = model.getJSONArray("buttons");
        check(buttons.length() == 2, "both semantic buttons are retained");
        check("Cancel".equals(buttons.getJSONObject(0).getString("text")), "button label comes from its child");
        int request = Native.uiId;
        dialog.semantics.nodes.get(105).setText("Proceed");
        dialog.preDraw();
        check(Native.uiOperation == UiActions.UPDATE
                && "Proceed".equals(model().getJSONArray("buttons").getJSONObject(1).getString("text")),
                "Compose recomposition updates the native model");
        deliver(request, UiActions.SELECT, 1);
        check(dialog.semantics.clicked == 5, "native button selects the matching Compose semantics action");
        deliver(request, UiActions.BACK, 0);
        flags = dialog.getWindow().getAttributes().flags;
        check(dialog.backs == 1 && !dialog.isShowing() && sourceWindow.getAlpha() == 1f
                && (flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0
                && (flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) != 0,
                "Back is delivered to Compose and restores the original window");
    }

    private static void testChoicesAndScrim(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        AccessibilityNodeInfo scrim = tree.node(20, "android.view.View", null);
        scrim.setBoundsInScreen(BOUNDS);
        tree.clickable(20);
        tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, 20);
        AccessibilityNodeInfo radio = tree.node(21, "android.widget.RadioButton", null);
        radio.setCheckable(true);
        radio.setChecked(true);
        tree.clickable(21);
        tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, 21);
        addText(tree, 21, 22, "One", false);
        dialog.show();
        JSONObject model = model();
        JSONArray choices = model.getJSONArray("choices");
        check(choices.length() == 1 && model.getInt("choiceMode") == 1,
                "radio semantics become a single-choice row");
        check(choices.getJSONObject(0).getBoolean("checked"), "radio checked state is copied");
        int request = Native.uiId;
        deliver(request, UiActions.SELECT, model.getInt("choiceRevision") * 65536 + 3);
        check(tree.clicked == 21, "native choice invokes its semantics action");
        dialog.dismiss();
    }

    private static void testRowChoice(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int rowId = 30 + i * 2;
            AccessibilityNodeInfo row = tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, "Option " + i, false);
        }
        dialog.getWindow().setFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND,
                WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        JSONObject model = model();
        check("menu".equals(model.getString("kind")) && model.getJSONArray("items").length() == 2,
                "plain clickable Compose rows open as a native popup menu");
        View sourceWindow = dialog.mDecor;
        int flags = dialog.getWindow().getAttributes().flags;
        check(sourceWindow.getAlpha() == 0f
                && (flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) != 0
                && (flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) == 0,
                "the Android dialog stays composed but is hidden and cannot intercept the native menu");
        JSONObject anchor = model.getJSONObject("anchor");
        check(anchor.getInt("x") == 760 && anchor.getInt("y") == 20
                && anchor.getInt("width") == 1 && anchor.getInt("height") == 1,
                "native Compose row menu is anchored at the opening touch");
        int request = Native.uiId;
        deliver(request, UiActions.SELECT, model.getInt("revision") * 65536 + 1);
        flags = dialog.getWindow().getAttributes().flags;
        check(tree.clicked == 32 && !dialog.isShowing() && sourceWindow.getAlpha() == 1f
                && (flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0
                && (flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) != 0,
                "native menu selection dispatches the row action, restores its window, and dismisses the dialog");
    }

    private static void testVerticalButtonRowsBecomeMenu(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 3; i++) {
            int buttonId = 100 + i;
            addButton(tree, AccessibilityNodeProvider.HOST_VIEW_ID, buttonId, "Menu item " + i, true);
            tree.nodes.get(buttonId).setBoundsInScreen(new Rect(600, 20 + i * 50, 780, 60 + i * 50));
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        JSONObject model = model();
        check("menu".equals(model.getString("kind")) && model.getJSONArray("items").length() == 3,
                "vertically stacked Compose button rows are recognized as a menu");
        int request = Native.uiId;
        deliver(request, UiActions.SELECT, model.getInt("revision") * 65536 + 2);
        check(tree.clicked == 102 && !dialog.isShowing(),
                "the native menu dispatches a Compose button-row action");
    }

    private static void testAmbiguousSingleActionStaysAndroid(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addButton(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 100, "Action", true);
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing() && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "a single ambiguous action remains on the Android surface");
        check(tree.performAction(100, AccessibilityNodeInfo.ACTION_CLICK, null) && tree.clicked == 100,
                "the Android action remains available");
        dialog.dismiss();
    }

    private static void testMenuBecomingSingleActionRestoresAndroid(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int button = 120 + i;
            addButton(tree, AccessibilityNodeProvider.HOST_VIEW_ID, button, "Action " + i, true);
            tree.nodes.get(button).setBoundsInScreen(new Rect(600, 20 + i * 50, 780, 60 + i * 50));
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        check("menu".equals(model().getString("kind")) && dialog.mDecor.getAlpha() == 0f,
                "two representable actions open natively");
        int request = Native.uiId;
        tree.nodes.get(121).setVisibleToUser(false);
        deliver(request, UiActions.SELECT, 65536);
        check(tree.clicks == 0 && Native.uiOperation == UiActions.CLOSE && dialog.isShowing()
                && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "a menu reduced to one ambiguous action restores Android instead of selecting");
        dialog.dismiss();
    }

    private static void testMenuBackRestoresWindow(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int rowId = 130 + i * 2;
            AccessibilityNodeInfo row = tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, "Back option " + i, false);
        }
        dialog.getWindow().setFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND,
                WindowManager.LayoutParams.FLAG_DIM_BEHIND);
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        check("menu".equals(model().getString("kind")), "the Back regression opens a native row menu");
        View sourceWindow = dialog.mDecor;
        deliver(Native.uiId, UiActions.BACK, 0);
        int flags = dialog.getWindow().getAttributes().flags;
        check(!dialog.isShowing() && sourceWindow.getAlpha() == 1f
                && (flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0
                && (flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) != 0,
                "Back dismisses the native menu and restores the original Android window flags and alpha");
    }

    private static void testAmbiguousTitledRowsBecomeMenu(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addText(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 70, "Choose an option", true);
        for (int i = 0; i < 2; i++) {
            int rowId = 80 + i * 2;
            AccessibilityNodeInfo row = tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, "Option " + i, false);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        JSONObject model = model();
        check(Native.uiOperation == UiActions.OPEN && "menu".equals(model.getString("kind"))
                && "Choose an option".equals(model.getString("title"))
                && model.getJSONArray("items").length() == 2,
                "ambiguous titled action rows open as a native popup menu");
        int request = Native.uiId;
        deliver(request, UiActions.SELECT, model.getInt("revision") * 65536 + 1);
        check(tree.clicked == 82 && !dialog.isShowing(),
                "selection from an ambiguous native menu invokes the matching Compose row");
    }

    private static void testAmbiguousChoicesAndButtonsBecomeMenu(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addText(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 93, "Choose", true);
        addText(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 94, "Available options", false);
        for (int i = 0; i < 2; i++) {
            int rowId = 100 + i * 2;
            AccessibilityNodeInfo row = tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, "Option " + i, false);
        }
        addButton(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 110, "Cancel", true);
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();

        JSONObject model = model();
        JSONArray items = model.getJSONArray("items");
        check("menu".equals(model.getString("kind"))
                && "Choose\nAvailable options".equals(model.getString("title"))
                && items.length() == 3 && "Cancel".equals(items.getJSONObject(2).getString("title")),
                "ambiguous lists retain their heading, message, choices, and dialog actions in the native menu");
        deliver(Native.uiId, UiActions.SELECT, model.getInt("revision") * 65536 + 2);
        check(tree.clicked == 110 && !dialog.isShowing(),
                "dialog action buttons remain selectable when the action list becomes a menu");
    }

    private static void testUnsupportedMenuRowsAreFiltered(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addText(tree, AccessibilityNodeProvider.HOST_VIEW_ID, 115, "Actions", true);
        for (int i = 0; i < 2; i++) {
            int rowId = 120 + i * 2;
            tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, i == 0 ? "Keep" : "Unsupported", false);
        }
        AccessibilityNodeInfo nested = tree.node(124, "android.widget.Button", "More");
        tree.clickable(124);
        tree.child(122, 124);
        AccessibilityNodeInfo editor = tree.node(126, "android.widget.EditText", "query");
        editor.setEditable(true);
        tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, 126);
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing() && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "unsupported rows and editor keep the whole menu on Android");
        dialog.dismiss();
    }

    private static void testEmptyFilteredMenuStaysAndroid(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int row = 200 + i * 3;
            tree.node(row, "android.view.View", null);
            tree.clickable(row);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, row);
            addText(tree, row, row + 1, "Action " + i, false);
            tree.node(row + 2, "android.widget.Button", "Nested");
            tree.clickable(row + 2);
            tree.child(row, row + 2);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing() && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags
                    & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "a menu with no supported actions stays visible and touchable on Android");
        dialog.dismiss();
    }

    private static void testMenuBecomingEmptyRestoresAndroid(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int row = 220 + i * 3;
            tree.node(row, "android.view.View", null);
            tree.clickable(row);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, row);
            addText(tree, row, row + 1, "Action " + i, false);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        check("menu".equals(model().getString("kind"))
                && model().getJSONArray("items").length() == 2
                && dialog.mDecor.getAlpha() == 0f, "supported rows open a native menu");
        tree.node(222, "android.widget.Button", "Nested");
        tree.clickable(222);
        tree.child(220, 222);
        dialog.preDraw();
        check(Native.uiOperation == UiActions.CLOSE && dialog.isShowing()
                && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags
                    & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "an unsupported action closes the native menu and restores Android");
        dialog.dismiss();
    }

    private static void testOversizedMenuDoesNotBecomeEmpty(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int row = 240 + i * 2;
            tree.node(row, "android.view.View", null);
            tree.clickable(row);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, row);
            addText(tree, row, row + 1, new String(new char[70000]).replace('\0', 'x'), false);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing() && dialog.mDecor.getAlpha() == 1f,
                "truncating every oversized action does not open an empty native menu");
        dialog.dismiss();

        ComposeDialog escaped = new ComposeDialog(context);
        Semantics escapedTree = escaped.semantics;
        escapedTree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int row = 260 + i * 2;
            escapedTree.node(row, "android.view.View", null);
            escapedTree.clickable(row);
            escapedTree.child(AccessibilityNodeProvider.HOST_VIEW_ID, row);
            addText(escapedTree, row, row + 1, new String(new char[8000]).replace('\0', '"'), false);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        escaped.show();
        check(Native.uiOperation == 0 && escaped.isShowing() && escaped.mDecor.getAlpha() == 1f,
                "an oversized escaped bridge envelope keeps the complete Android menu");
        escaped.dismiss();
    }

    private static void testSelectionAfterModelBecomesUnsafe(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int row = 300 + i * 2;
            tree.node(row, "android.view.View", null);
            tree.clickable(row);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, row);
            addText(tree, row, row + 1, "Action " + i, false);
        }
        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        dialog.show();
        int request = Native.uiId;
        View extra = new View(context);
        extra.setClickable(true);
        dialog.content.addView(extra);
        deliver(request, UiActions.SELECT, 65536);
        check(tree.clicks == 0 && Native.uiOperation == UiActions.CLOSE && dialog.isShowing()
                && dialog.mDecor.getAlpha() == 1f
                && (dialog.getWindow().getAttributes().flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0,
                "selection after extra content appears restores Android without invoking a stale item");
        dialog.dismiss();
    }

    private static void testAdditionalComposeHostsAreFiltered(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics primary = dialog.semantics;
        primary.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int rowId = 140 + i * 2;
            primary.node(rowId, "android.view.View", null);
            primary.clickable(rowId);
            primary.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(primary, rowId, rowId + 1, "Primary " + i, false);
        }

        View otherHost = new View(context);
        Semantics other = new Semantics(otherHost);
        otherHost.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View view) {
                return other;
            }
        });
        dialog.content.addView(otherHost);
        other.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        other.node(150, "android.view.View", "Unsupported host item");
        other.clickable(150);
        other.child(AccessibilityNodeProvider.HOST_VIEW_ID, 150);

        touch(MotionEvent.ACTION_DOWN, 760, 20);
        touch(MotionEvent.ACTION_UP, 760, 20);
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing() && dialog.mDecor.getAlpha() == 1f,
                "multiple semantics hosts stay Android instead of hiding unrepresented actions");
        dialog.dismiss();
    }

    private static void testMenuWithoutAnchorStaysAndroid(Context context) throws Exception {
        touch(MotionEvent.ACTION_CANCEL, 0, 0);
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        for (int i = 0; i < 2; i++) {
            int rowId = 90 + i * 2;
            AccessibilityNodeInfo row = tree.node(rowId, "android.view.View", null);
            tree.clickable(rowId);
            tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, rowId);
            addText(tree, rowId, rowId + 1, "Option " + i, false);
        }
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing(),
                "a menu without a touch anchor stays Android instead of opening a full-page native dialog");
        dialog.dismiss();
    }

    private static void testPendingAndFallback(Context context) throws Exception {
        ComposeDialog pending = new ComposeDialog(context);
        pending.semantics.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        Native.uiOperation = 0;
        pending.show();
        check(Native.uiOperation == 0, "empty Compose semantics waits for composition");
        addText(pending.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 40, "Ready", true);
        addText(pending.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 42, "Content loaded", false);
        addButton(pending.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 41, "OK", true);
        pending.preDraw();
        check(Native.uiOperation == UiActions.OPEN, "pending dialog opens when semantics arrive");
        pending.dismiss();

        ComposeDialog editor = new ComposeDialog(context);
        editor.semantics.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        AccessibilityNodeInfo edit = editor.semantics.node(50, "android.widget.EditText", "secret");
        edit.setEditable(true);
        editor.semantics.child(AccessibilityNodeProvider.HOST_VIEW_ID, 50);
        addButton(editor.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 51, "OK", true);
        Native.uiOperation = 0;
        editor.show();
        check(Native.uiOperation == 0 && editor.isShowing(), "editable Compose content remains Android");
        editor.dismiss();

        ComposeDialog disabled = new ComposeDialog(context);
        disabled.semantics.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        addText(disabled.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 55, "Disabled action", true);
        addText(disabled.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 57, "Not currently available", false);
        addButton(disabled.semantics, AccessibilityNodeProvider.HOST_VIEW_ID, 56, "Unavailable", false);
        Native.uiOperation = 0;
        disabled.show();
        JSONObject disabledModel = model();
        check(!disabledModel.getJSONArray("buttons").getJSONObject(0).getBoolean("enabled"),
                "disabled Compose button remains disabled");
        int disabledRequest = Native.uiId;
        deliver(disabledRequest, UiActions.SELECT, 0);
        check(disabled.semantics.clicks == 0, "disabled Compose button cannot be activated");
        disabled.dismiss();

        Dialog androidDialog = new Dialog(context);
        FrameLayout ordinary = new FrameLayout(context);
        ordinary.addView(new TextView(context));
        androidDialog.setContentView(ordinary);
        Native.uiOperation = 0;
        androidDialog.show();
        check(Native.uiOperation == 0, "ordinary Android dialog without a semantics host is untouched");
        androidDialog.dismiss();
    }

    private static void testCheckboxRow(Context context) throws Exception {
        ComposeDialog dialog = new ComposeDialog(context);
        Semantics tree = dialog.semantics;
        tree.node(AccessibilityNodeProvider.HOST_VIEW_ID, "android.view.View", null);
        AccessibilityNodeInfo row = tree.node(60, "android.view.View", null);
        tree.clickable(60);
        tree.child(AccessibilityNodeProvider.HOST_VIEW_ID, 60);
        addText(tree, 60, 61, "Remember", false);
        AccessibilityNodeInfo check = tree.node(62, "android.widget.CheckBox", null);
        check.setCheckable(true);
        check.setChecked(true);
        tree.clickable(62);
        tree.child(60, 62);
        dialog.show();
        JSONObject model = model();
        JSONArray choices = model.getJSONArray("choices");
        check(model.getInt("choiceMode") == 2 && choices.length() == 1
                && choices.getJSONObject(0).getBoolean("checked"),
                "clickable row carries its nested checkbox state");
        int request = Native.uiId;
        deliver(request, UiActions.SELECT, model.getInt("choiceRevision") * 65536 + 3);
        check(tree.clicked == 60, "checkbox row uses its parent click action");
        dialog.dismiss();
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Native.acceptUiRequest = true;
        Context context = new TestContext();
        testButtonsAndBack(context);
        testChoicesAndScrim(context);
        testRowChoice(context);
        testVerticalButtonRowsBecomeMenu(context);
        testAmbiguousSingleActionStaysAndroid(context);
        testMenuBecomingSingleActionRestoresAndroid(context);
        testMenuBackRestoresWindow(context);
        testAmbiguousTitledRowsBecomeMenu(context);
        testAmbiguousChoicesAndButtonsBecomeMenu(context);
        testUnsupportedMenuRowsAreFiltered(context);
        testSelectionAfterModelBecomesUnsafe(context);
        testEmptyFilteredMenuStaysAndroid(context);
        testMenuBecomingEmptyRestoresAndroid(context);
        testOversizedMenuDoesNotBecomeEmpty(context);
        testAdditionalComposeHostsAreFiltered(context);
        testMenuWithoutAnchorStaysAndroid(context);
        testPendingAndFallback(context);
        testCheckboxRow(context);
        System.out.println("MeglerComposeAlert tests passed");
    }
}
