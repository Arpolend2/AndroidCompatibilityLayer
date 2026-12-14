package android.widget;

import android.app.Activity;
import android.content.Context;
import android.view.ContextMenu;
import android.view.InputDevice;
import android.view.Menu;
import android.view.MenuItem;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import java.lang.reflect.Method;
import java.util.ArrayList;

public final class ContextMenuTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void checkContextPress(Context context) {
        int[] counts = new int[3];
        View view = new View(context) {
            @Override public boolean showContextMenu(float x, float y) {
                check(x == 7 && y == 9, "context menu lost its pointer coordinates");
                ++counts[0];
                return true;
            }
            @Override public boolean post(Runnable action) { action.run(); return true; }
        };
        view.setOnClickListener(v -> ++counts[1]);
        view.setOnContextClickListener(v -> { ++counts[2]; return true; });
        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_DOWN, MotionEvent.BUTTON_SECONDARY, 0));
        MotionEvent press = mouse(MotionEvent.ACTION_BUTTON_PRESS, MotionEvent.BUTTON_SECONDARY, MotionEvent.BUTTON_SECONDARY);
        check(view.dispatchGenericMotionEvent(press) && view.isPressed(), "context listener did not handle right press");
        view.dispatchGenericMotionEvent(press);
        view.dispatchGenericMotionEvent(mouse(MotionEvent.ACTION_BUTTON_RELEASE, 0, MotionEvent.BUTTON_SECONDARY));
        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_UP, 0, 0));
        check(counts[0] == 1 && counts[1] == 0 && counts[2] == 1 && !view.isPressed(),
                "right press opened the wrong number of menus or leaked a normal click");

        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_DOWN, MotionEvent.BUTTON_SECONDARY, 0));
        view.dispatchGenericMotionEvent(press);
        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_CANCEL, 0, 0));
        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_DOWN, MotionEvent.BUTTON_PRIMARY, 0));
        view.dispatchTouchEvent(mouse(MotionEvent.ACTION_UP, 0, 0));
        check(counts[1] == 1 && counts[2] == 2, "cancel left context state in the next primary gesture");

        MotionEvent stylusPress = mouse(MotionEvent.ACTION_BUTTON_PRESS, MotionEvent.BUTTON_STYLUS_PRIMARY,
                MotionEvent.BUTTON_STYLUS_PRIMARY, InputDevice.SOURCE_STYLUS);
        check(view.dispatchGenericMotionEvent(stylusPress), "stylus primary button did not make a context click");
        view.dispatchGenericMotionEvent(mouse(MotionEvent.ACTION_BUTTON_RELEASE, 0,
                MotionEvent.BUTTON_STYLUS_PRIMARY, InputDevice.SOURCE_STYLUS));
        check(counts[2] == 3 && !view.isPressed(), "stylus context press was not released");

        view.setOnGenericMotionListener((v, e) -> true);
        view.dispatchGenericMotionEvent(press);
        check(counts[2] == 3, "context handler ran before the app's generic-motion listener");
    }

    private static MotionEvent mouse(int action, int held, int changed) {
        return mouse(action, held, changed, InputDevice.SOURCE_MOUSE);
    }

    private static MotionEvent mouse(int action, int held, int changed, int source) {
        MotionEvent.PointerProperties p = new MotionEvent.PointerProperties();
        p.toolType = source == InputDevice.SOURCE_STYLUS ? MotionEvent.TOOL_TYPE_STYLUS : MotionEvent.TOOL_TYPE_MOUSE;
        MotionEvent.PointerCoords c = new MotionEvent.PointerCoords();
        c.x = 7;
        c.y = 9;
        MotionEvent event = MotionEvent.obtain(1, 2, action, 1, new MotionEvent.PointerProperties[]{p},
                new MotionEvent.PointerCoords[]{c}, 0, held, 1, 1, 0, 0, source, 0);
        event.setActionButton(changed);
        return event;
    }

    private static final class TestActivity extends Activity {
        final Context base;
        final ArrayList<String> events = new ArrayList<>();
        ContextMenu.ContextMenuInfo info;
        MenuItem item;
        ContextMenu menu;
        TestActivity(Context base) { this.base = base; }
        @Override public android.content.res.Resources getResources() { return base.getResources(); }
        @Override public android.content.res.Resources.Theme getTheme() { return base.getTheme(); }
        @Override public Object getSystemService(String name) { return base.getSystemService(name); }
        @Override public void onCreateContextMenu(ContextMenu menu, View view, ContextMenu.ContextMenuInfo info) {
            events.add("activity-create");
            this.info = info;
            this.menu = menu;
            menu.setHeaderTitle("Context");
            item = menu.add("Action");
        }
        @Override public boolean onContextItemSelected(MenuItem item) {
            events.add("activity-select");
            check(item == this.item, "selected original item");
            return true;
        }
        @Override public void onContextMenuClosed(Menu menu) { events.add("activity-close"); }
    }

    private static final class Root extends FrameLayout {
        final megler.ContextMenuController controller;
        Root(Context context, Window.Callback callback) {
            super(context);
            controller = new megler.ContextMenuController(context, callback);
        }
        @Override public boolean showContextMenuForChild(View view) { return controller.show(view); }
        @Override public boolean showContextMenuForChild(View view, float x, float y) { return controller.show(view); }
    }

    private static final class CustomInfo implements ContextMenu.ContextMenuInfo {}

    private static final class CustomView extends View {
        final CustomInfo info = new CustomInfo();
        final ArrayList<String> events;
        MenuItem ownItem;
        CustomView(Context context, ArrayList<String> events) { super(context); this.events = events; }
        @Override protected ContextMenu.ContextMenuInfo getContextMenuInfo() { return info; }
        @Override protected void onCreateContextMenu(ContextMenu menu) {
            events.add("view-create");
            ownItem = menu.add("View action");
        }
    }

    private static final class TestList extends ListView {
        TestList(Context context) { super(context); }
        void addRow(View row) {
            addViewInLayout(row, -1, new AbsListView.LayoutParams(100, 40), true);
            row.layout(0, 0, 100, 40);
        }
    }

    private static final class CustomGroup extends FrameLayout {
        final CustomInfo info = new CustomInfo();
        CustomGroup(Context context) { super(context); }
        @Override protected ContextMenu.ContextMenuInfo getContextMenuInfo() { return info; }
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Method getContext = AuroraSurfaceStyleTest.class.getDeclaredMethod("context");
        getContext.setAccessible(true);
        Context context = (Context) getContext.invoke(null);
        checkContextPress(context);
        TestActivity activity = new TestActivity(context);
        Root root = new Root(context, activity);
        FrameLayout parent = new FrameLayout(context);
        root.addView(parent);
        CustomView child = new CustomView(context, activity.events);
        parent.addView(child);
        final MenuItem[] parentItem = {null};
        parent.setOnCreateContextMenuListener((menu, view, info) -> {
            activity.events.add("parent-create");
            check(info == null, "parent has its own context information");
            parentItem[0] = menu.add("Parent action");
        });
        activity.registerForContextMenu(child);
        megler.Native.acceptUiRequest = true;
        check(child.performLongClick(), "long click opens native context menu");
        check(activity.events.toString().equals("[view-create, activity-create, parent-create]"),
                "creation propagates from view to parents");
        check(activity.info == child.info && child.ownItem.getMenuInfo() == child.info
                && activity.item.getMenuInfo() == child.info && parentItem[0].getMenuInfo() == null,
                "context information is captured per originating view");
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN && "Context".equals(model.getString("title")),
                "native menu opens with header");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        activity.item.setTitle("Changed");
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE && model.getInt("revision") == 2,
                "menu mutation sends a revision");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 1);
        check(!activity.events.contains("activity-select"), "stale selection ignored");
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16) | 1);
        check(activity.events.toString().endsWith("activity-select, activity-close]")
                && megler.Native.uiOperation == megler.UiActions.CLOSE, "selection precedes close exactly once");
        root.controller.close();
        check(activity.events.size() == 5, "repeat close does not notify twice");

        activity.events.clear();
        check(child.performLongClick(), "context menu opens before icon update");
        id = megler.Native.uiId;
        android.graphics.Bitmap image = android.graphics.Bitmap.createBitmap(16, 16, android.graphics.Bitmap.Config.ARGB_8888);
        activity.item.setIcon(new android.graphics.drawable.BitmapDrawable(image));
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE && model.getInt("revision") == 2
                && model.getJSONArray("items").getJSONObject(1).has("icon"),
                "bitmap icon update keeps context menu open");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 1);
        check(!activity.events.contains("activity-select"), "pre-icon selection remains stale");
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16) | 1);
        check(activity.events.toString().endsWith("activity-select, activity-close]")
                && megler.Native.uiOperation == megler.UiActions.CLOSE, "icon item still selects and closes");
        image.recycle();

        TestList list = new TestList(context);
        root.addView(list);
        list.setAdapter(new BaseAdapter() {
            public int getCount() { return 1; }
            public Object getItem(int position) { return "Row"; }
            public long getItemId(int position) { return 42; }
            public View getView(int position, View recycled, ViewGroup parent) { return new View(context); }
        });
        View row = new View(context);
        list.addRow(row);
        check(list.pointToPosition(10, 10) == 0 && list.pointToRowId(10, 10) == 42
                && list.pointToPosition(110, 10) == AdapterView.INVALID_POSITION,
                "list resolves context-menu coordinates");
        activity.registerForContextMenu(list);
        activity.events.clear();
        check(list.performLongPress(row, 0, 42), "list long press opens menu");
        check(activity.info instanceof AdapterView.AdapterContextMenuInfo, "list supplies AdapterContextMenuInfo");
        AdapterView.AdapterContextMenuInfo listInfo = (AdapterView.AdapterContextMenuInfo) activity.info;
        check(listInfo.targetView == row && listInfo.position == 0 && listInfo.id == 42
                && activity.item.getMenuInfo() == listInfo, "item receives row, position and id");
        activity.item.setOnMenuItemClickListener(item -> { activity.events.add("item-select"); return true; });
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(activity.events.toString().equals("[activity-create, item-select, activity-close]"),
                "item listener handles selection before activity and close");

        activity.events.clear();
        check(row.showContextMenu(), "row propagates context request through list");
        listInfo = (AdapterView.AdapterContextMenuInfo) activity.info;
        check(listInfo.targetView == row && listInfo.position == 0 && listInfo.id == 42,
                "child request resolves its list row");
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.BACK, -1);
        check(activity.events.toString().equals("[activity-create, activity-close]"),
                "back closes without selecting");
        activity.events.clear();
        check(row.performLongClick(5, 5), "coordinate long click reaches list context menu");
        listInfo = (AdapterView.AdapterContextMenuInfo) activity.info;
        check(listInfo.targetView == row && listInfo.position == 0 && listInfo.id == 42,
                "coordinate long click retains row information");
        root.controller.close();

        activity.events.clear();
        list.setOnItemLongClickListener((parentView, view, position, itemId) -> {
            activity.events.add("item-long-click");
            return true;
        });
        check(row.showContextMenu(), "consumed item long click is handled");
        check(activity.events.toString().equals("[item-long-click]"),
                "consumed item long click does not create a menu");
        list.setOnItemLongClickListener(null);
        activity.events.clear();
        check(row.showContextMenu(), "menu can be reopened");
        id = megler.Native.uiId;
        activity.menu.close();
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(activity.events.toString().equals("[activity-create, activity-close]")
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "programmatic close prevents later actions");

        Window window = new Window(context);
        window.setCallback(activity);
        megler.DecorView decor = new megler.DecorView(context, window);
        java.lang.reflect.Field windowDecor = Window.class.getDeclaredField("mDecor");
        windowDecor.setAccessible(true);
        windowDecor.set(window, decor);
        java.lang.reflect.Field activityWindow = Activity.class.getDeclaredField("mWindow");
        activityWindow.setAccessible(true);
        activityWindow.set(activity, window);
        View decorChild = new View(context);
        decor.addView(decorChild);
        activity.registerForContextMenu(decorChild);
        activity.events.clear();
        check(decorChild.performLongClick(), "window decor opens context menu");
        activity.closeContextMenu();
        check(activity.events.toString().equals("[activity-create, activity-close]"),
                "window decor closes context menu");

        final ArrayList<String> dialogEvents = new ArrayList<>();
        android.app.Dialog dialog = new android.app.Dialog(context) {
            @Override public void onCreateContextMenu(ContextMenu menu, View view, ContextMenu.ContextMenuInfo info) {
                dialogEvents.add("create");
                menu.add("Dialog action");
            }

            @Override public boolean onContextItemSelected(MenuItem item) {
                dialogEvents.add("select");
                return true;
            }
            @Override public void onContextMenuClosed(Menu menu) { dialogEvents.add("close"); }
        };
        Root dialogRoot = new Root(context, dialog);
        View dialogChild = new View(context);
        dialogRoot.addView(dialogChild);
        dialog.registerForContextMenu(dialogChild);
        check(dialogChild.showContextMenu(), "dialog opens context menu");
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(dialogEvents.toString().equals("[create, select, close]"), "dialog receives selection and close");

        CustomGroup recyclerLike = new CustomGroup(context);
        View recyclerChild = new View(context);
        root.addView(recyclerLike);
        recyclerLike.addView(recyclerChild);
        activity.registerForContextMenu(recyclerLike);
        activity.events.clear();
        check(recyclerChild.performLongClick(), "descendant long click reaches custom parent");
        check(activity.info == recyclerLike.info && activity.item.getMenuInfo() == recyclerLike.info,
                "custom ViewGroup getContextMenuInfo reaches its listener and item");
        root.controller.close();

        View submenuView = new View(context);
        root.addView(submenuView);
        final android.view.SubMenu[] submenu = {null};
        submenuView.setOnCreateContextMenuListener((menu, view, info) -> {
            submenu[0] = menu.addSubMenu("More");
            submenu[0].getItem().setOnMenuItemClickListener(item -> {
                activity.events.add("submenu-parent-select");
                return true;
            });
            activity.item = submenu[0].add("Nested");
        });
        activity.events.clear();
        check(submenuView.performLongClick(), "submenu menu opens");
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(activity.events.toString().equals("[submenu-parent-select]")
                && model.getBoolean("nested") && "More".equals(model.getString("title")),
                "submenu parent action runs and nested page opens");
        deliver.invoke(null, id, megler.UiActions.SELECT, 2 << 16);
        check(activity.events.toString().equals("[submenu-parent-select, activity-select, activity-close]"),
                "submenu item reaches activity before close");
        activity.events.clear();
        check(submenuView.performLongClick(), "submenu can reopen");
        submenu[0].close();
        check(activity.events.toString().equals("[activity-close]"), "submenu close closes its root menu");

        View ownedChild = new View(activity);
        root.addView(ownedChild);
        activity.registerForContextMenu(ownedChild);
        activity.events.clear();
        check(ownedChild.performLongClick(), "owned menu opens");
        id = megler.Native.uiId;
        megler.UiActions.ownerStopped(activity);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(activity.events.toString().equals("[activity-create, activity-close]")
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "owner stop closes the menu and suppresses stale actions");
        activity.events.clear();
        check(ownedChild.performLongClick(), "menu opens before host failure");
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.FAILED, 0);
        check(activity.events.toString().equals("[activity-create, activity-close]"),
                "host failure closes the menu once");
        activity.events.clear();
        check(ownedChild.performLongClick(), "menu opens before update failure");
        id = megler.Native.uiId;
        megler.Native.acceptUiRequest = false;
        activity.item.setTitle("Unavailable");
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(activity.events.toString().equals("[activity-create, activity-close]"),
                "rejected update closes menu without selecting stale content");
        megler.Native.acceptUiRequest = true;

        java.lang.reflect.Constructor<?> testContextConstructor =
                Class.forName("android.app.AlertDialogSurfaceTest$TestContext")
                        .getDeclaredConstructor(int.class, int.class, float.class);
        testContextConstructor.setAccessible(true);
        Context fallbackContext = (Context) testContextConstructor.newInstance(
                android.content.res.Configuration.UI_MODE_NIGHT_NO, 0xff000000, 1f);
        Root fallbackRoot = new Root(fallbackContext, activity);
        View fallbackChild = new View(fallbackContext);
        fallbackRoot.addView(fallbackChild);
        activity.registerForContextMenu(fallbackChild);
        megler.Native.acceptUiRequest = false;
        activity.events.clear();
        check(fallbackChild.performLongClick(), "Android popup opens when native UI is unavailable");
        java.lang.reflect.Field popupField = megler.ContextMenuController.class.getDeclaredField("popup");
        popupField.setAccessible(true);
        ListPopupWindow popup = (ListPopupWindow) popupField.get(fallbackRoot.controller);
        check(popup != null && popup.performItemClick(0), "Android fallback dispatches selection");
        check(activity.events.toString().equals("[activity-create, activity-select, activity-close]"),
                "fallback preserves context callbacks");
        megler.Native.acceptUiRequest = true;
        int[] fallbackClick = {0};
        PopupMenu failedIcon = new PopupMenu(fallbackContext, fallbackChild);
        failedIcon.getMenu().add("Action").setIcon(new android.graphics.drawable.Drawable() {
            public void draw(android.graphics.Canvas canvas) { throw new IllegalStateException("test drawing failure"); }
        });
        failedIcon.setOnMenuItemClickListener(item -> { fallbackClick[0]++; return true; });
        failedIcon.show();
        java.lang.reflect.Field internalPopup = PopupMenu.class.getDeclaredField("mPopup");
        internalPopup.setAccessible(true);
        ListPopupWindow androidPopup = (ListPopupWindow) internalPopup.get(failedIcon);
        check(androidPopup != null && androidPopup.getClass() == ListPopupWindow.class
                && androidPopup.performItemClick(0) && fallbackClick[0] == 1,
                "rendering failure falls back to Android without losing the action");
        System.out.println("ContextMenuTest passed");
    }
}
