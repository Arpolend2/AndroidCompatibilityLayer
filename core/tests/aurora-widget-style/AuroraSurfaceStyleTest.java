package android.widget;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.Drawable;
import android.content.res.ColorStateList;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;

public final class AuroraSurfaceStyleTest {
    private static final class NativeHighlightCanvas extends Canvas {
        int calls, kind, flags, color;
        int rectangles;
        boolean highlightAfterContent;
        float left, top, width, height;
        @Override public boolean drawAuroraNativeControl(int controlKind, float x, float y, float w, float h,
                float value, float secondary, int controlFlags, int controlColor) {
            calls++;
            highlightAfterContent = rectangles > 0;
            kind = controlKind;
            left = x;
            top = y;
            width = w;
            height = h;
            flags = controlFlags;
            color = controlColor;
            return true;
        }
        @Override public void drawRect(float l, float t, float r, float b, android.graphics.Paint paint) {
            rectangles++;
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void flushMainQueue() throws Exception {
        boolean[] flushed = {false};
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> flushed[0] = true);
        Method next = android.os.MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        while (!flushed[0]) {
            android.os.Message message = (android.os.Message) next.invoke(android.os.Looper.myQueue(), false);
            if (message != null) message.getTarget().dispatchMessage(message);
        }
    }

    private static Context context() throws Exception {
        Class<?> resourcesClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeResources");
        Constructor<?> resourcesConstructor = resourcesClass.getDeclaredConstructor();
        resourcesConstructor.setAccessible(true);
        Object resources = resourcesConstructor.newInstance();
        Field configurationField = resourcesClass.getDeclaredField("configuration");
        configurationField.setAccessible(true);
        ((Configuration) configurationField.get(resources)).uiMode = Configuration.UI_MODE_NIGHT_NO;
        Class<?> contextClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeContext");
        Constructor<?> contextConstructor = contextClass.getDeclaredConstructor(resourcesClass);
        contextConstructor.setAccessible(true);
        Context context = (Context) contextConstructor.newInstance(resources);
        setThemeValue(context, android.R.attr.textColorPrimary,
                android.util.TypedValue.TYPE_INT_COLOR_ARGB8, 0xff234567);
        setThemeValue(context, android.R.attr.selectableItemBackground,
                android.util.TypedValue.TYPE_REFERENCE, 0x01080016);
        context.getTheme().applyStyle(0x01030011, true);
        return context;
    }

    @SuppressWarnings("unchecked")
    private static void setThemeValue(Context context, int attribute, int type, int data) throws Exception {
        Field bagsField = context.getResources().getClass().getDeclaredField("bags");
        bagsField.setAccessible(true);
        java.util.HashMap<Integer, android.content.res.Resources.Bag> bags =
                (java.util.HashMap<Integer, android.content.res.Resources.Bag>) bagsField.get(context.getResources());
        android.content.res.Resources.Bag theme = bags.get(0x01030011);
        for (Method method : android.content.res.Resources.Bag.class.getDeclaredMethods()) {
            if (!method.getName().equals("put")) continue;
            method.setAccessible(true);
            if (method.getParameterCount() == 5)
                method.invoke(theme, attribute, type, data, null, 0);
            else
                method.invoke(theme, attribute, type, data, null, 0, 0x01030011);
            return;
        }
        throw new AssertionError("style bag put method not found");
    }

    private static void nativePopupMenu(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        int[] clicked = {0}, dismissed = {0};
        PopupMenu popup = new PopupMenu(context, new View(context));
        popup.getMenu().add("Disabled").setEnabled(false);
        android.view.SubMenu sub = popup.getMenu().addSubMenu("More");
        android.view.MenuItem child = sub.add("Child").setCheckable(true).setChecked(true);
        popup.setOnMenuItemClickListener(item -> { clicked[0]++; return true; });
        popup.setOnDismissListener(menu -> dismissed[0]++);
        popup.show();
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && !model.getJSONArray("items").getJSONObject(0).getBoolean("enabled")
                && !model.has("anchor"),
                "native popup opens with disabled item and no anchor for an unmeasured view");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(clicked[0] == 0 && dismissed[0] == 0, "disabled item has no action");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 1);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE && model.getBoolean("nested")
                && model.getJSONArray("items").getJSONObject(0).getBoolean("checked"),
                "submenu and checked state delivered");
        deliver.invoke(null, id, megler.UiActions.BACK, -3);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(!model.getBoolean("nested"), "back returns to parent menu");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 1);
        check(clicked[0] == 0 && !new org.json.JSONObject(megler.Native.uiPayload).getBoolean("nested"),
                "stale selection cannot enter submenu");
        deliver.invoke(null, id, megler.UiActions.SELECT, (3 << 16) | 1);
        child.setTitle("Changed");
        deliver.invoke(null, id, megler.UiActions.SELECT, 4 << 16);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(clicked[0] == 0 && model.getInt("revision") == 5
                && "Changed".equals(model.getJSONArray("items").getJSONObject(0).getString("title")),
                "changed menu is refreshed instead of invoking a stale item");
        deliver.invoke(null, id, megler.UiActions.SELECT, 5 << 16);
        check(clicked[0] == 1 && dismissed[0] == 1 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "submenu choice invokes and dismisses once");
        popup.dismiss();
        check(dismissed[0] == 1, "repeated dismiss is ignored");
        PopupMenu exited = new PopupMenu(context, new View(context));
        exited.getMenu().addSubMenu("More").add("Child");
        exited.setOnDismissListener(menu -> dismissed[0]++);
        exited.show();
        int exitedId = megler.Native.uiId;
        deliver.invoke(null, exitedId, megler.UiActions.SELECT, 1 << 16);
        deliver.invoke(null, exitedId, megler.UiActions.BACK, -2);
        check(dismissed[0] == 2 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "stale back dismisses when submenu update is pending");
        megler.Native.acceptUiRequest = false;
    }

    private static void nativeToolbarOverflow(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        megler.MenuImpl menu = new megler.MenuImpl(context);
        menu.add("Settings");
        int[] clicked = {0}, dismissed = {0};
        View anchor = new View(context);
        anchor.layout(100, 50, 220, 110);
        ListPopupWindow popup = PopupMenu.showMenu(context, anchor, menu,
                Gravity.NO_GRAVITY, item -> { clicked[0]++; return true; }, () -> dismissed[0]++);
        int id = megler.Native.uiId;
        check(popup != null && popup.getClass() != ListPopupWindow.class
                && megler.Native.uiOperation == megler.UiActions.OPEN
                && new org.json.JSONObject(megler.Native.uiPayload).getJSONArray("items").length() == 1,
                "Toolbar overflow static showMenu path requests a native menu");
        org.json.JSONObject anchorRect = new org.json.JSONObject(megler.Native.uiPayload).optJSONObject("anchor");
        check(anchorRect != null && anchorRect.getInt("width") == 120 && anchorRect.getInt("height") == 60
                && anchorRect.getInt("screenWidth") == 800 && anchorRect.getInt("screenHeight") == 400,
                "native menu carries its Android anchor for the Aurora popup");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(clicked[0] == 1 && dismissed[0] == 1
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "native Toolbar overflow preserves selection and dismiss callbacks");
        megler.Native.acceptUiRequest = false;
    }

    private static void nativeGestureMenusAtTouch(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        View anchor = new View(context);
        anchor.layout(100, 50, 220, 110);
        megler.MenuImpl menu = new megler.MenuImpl(context);
        menu.add("At gesture point");
        ListPopupWindow popup = PopupMenu.showMenu(context, anchor, menu, Gravity.NO_GRAVITY,
                item -> true, null, new android.graphics.Point(30, 15));
        org.json.JSONObject anchorRect = new org.json.JSONObject(megler.Native.uiPayload).optJSONObject("anchor");
        check(popup != null && megler.Native.uiOperation == megler.UiActions.OPEN
                && anchorRect != null && anchorRect.getInt("x") == 130 && anchorRect.getInt("y") == 65
                && anchorRect.getInt("width") == 1 && anchorRect.getInt("height") == 1,
                "Toolbar gesture menu opens natively at its touch point");
        popup.dismiss();

        popup = PopupMenu.meglerShowContextMenu(context, anchor, menu, item -> true, null, 20, 10);
        anchorRect = new org.json.JSONObject(megler.Native.uiPayload).optJSONObject("anchor");
        check(popup != null && megler.Native.uiOperation == megler.UiActions.OPEN
                && anchorRect != null && anchorRect.getInt("x") == 120 && anchorRect.getInt("y") == 60
                && anchorRect.getInt("width") == 1 && anchorRect.getInt("height") == 1,
                "context menu opens natively at its long-press point");
        popup.dismiss();
        megler.Native.acceptUiRequest = false;
    }

    private static void nativePopupAtTouch(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        View anchor = new View(context);
        anchor.layout(100, 50, 220, 110);
        PopupMenu popup = new PopupMenu(context, anchor);
        popup.getMenu().add("At touch");
        anchor.setOnClickListener(view -> popup.show());
        anchor.dispatchTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 15, 20, 0));
        anchor.dispatchTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_UP, 35, 30, 0));
        flushMainQueue();
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        org.json.JSONObject anchorRect = model.optJSONObject("anchor");
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && anchorRect != null && anchorRect.getInt("x") == 135 && anchorRect.getInt("y") == 80
                && anchorRect.getInt("width") == 1 && anchorRect.getInt("height") == 1,
                "PopupMenu opens natively at the tap release point");
        popup.dismiss();
        megler.Native.acceptUiRequest = false;
    }

    private static void nativeAdapterMenuAtTouch(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        megler.MenuImpl source = new megler.MenuImpl(context);
        source.add("AppCompat action");
        BaseAdapter adapter = new BaseAdapter() {
            public int getCount() { return source.size(); }
            public Object getItem(int position) { return source.getItem(position); }
            public long getItemId(int position) { return source.getItem(position).getItemId(); }
            public View getView(int position, View convertView, ViewGroup parent) { return new View(context); }
        };
        ListView list = new ListView(context);
        list.setAdapter(adapter);
        PopupWindow popup = new PopupWindow(list, ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, true);
        View anchor = new View(context);
        anchor.layout(200, 100, 240, 140);
        anchor.setOnClickListener(view -> popup.showAsDropDown(anchor));
        anchor.dispatchTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 5, 6, 0));
        anchor.dispatchTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_UP, 12, 19, 0));
        flushMainQueue();
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        org.json.JSONObject anchorRect = model.optJSONObject("anchor");
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && anchorRect != null && anchorRect.getInt("x") == 212 && anchorRect.getInt("y") == 119
                && anchorRect.getInt("width") == 1 && anchorRect.getInt("height") == 1,
                "AppCompat MenuItem popup opens natively at the tap release point");
        popup.dismiss();
        megler.Native.acceptUiRequest = false;
    }

    private static void nativeAdapterMenu(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        megler.MenuImpl source = new megler.MenuImpl(context);
        source.add(0, 100, 0, "Disabled").setEnabled(false);
        android.view.MenuItem first = source.add(7, 101, 1, "First");
        android.view.MenuItem second = source.add(7, 102, 2, "Second");
        source.setGroupCheckable(7, true, true);
        first.setChecked(true);
        android.view.SubMenu submenu = source.addSubMenu(0, 104, 3, "More");
        int[] nestedClicked = {0};
        submenu.add("Nested action").setOnMenuItemClickListener(item -> {
            nestedClicked[0]++;
            return true;
        });

        android.widget.BaseAdapter adapter = new android.widget.BaseAdapter() {
            public int getCount() { return source.size(); }
            public Object getItem(int position) { return source.getItem(position); }
            public long getItemId(int position) { return source.getItem(position).getItemId(); }
            public View getView(int position, View convertView, android.view.ViewGroup parent) {
                return new View(context);
            }
        };
        android.widget.ListView list = new android.widget.ListView(context);
        list.setAdapter(adapter);
        int[] clicked = {0}, dismissed = {0};
        list.setOnItemClickListener((parent, view, position, itemId) -> {
            clicked[0]++;
            if (position == 2) {
                second.setChecked(true);
                adapter.notifyDataSetChanged();
            }
        });
        PopupWindow popup = new PopupWindow(list, ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, true);
        popup.setOnDismissListener(() -> dismissed[0]++);
        popup.showAsDropDown(new View(context));
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        org.json.JSONArray items = model.getJSONArray("items");
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && items.length() == 4 && !items.getJSONObject(0).getBoolean("enabled")
                && items.getJSONObject(1).getBoolean("radio")
                && items.getJSONObject(1).getBoolean("checked")
                && !items.getJSONObject(2).getBoolean("checked")
                && items.getJSONObject(3).getBoolean("submenu"),
                "MenuItem-backed popup adapter is native with enabled, radio, and submenu state");

        first.setTitle("Renamed");
        adapter.notifyDataSetChanged();
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE
                && model.getInt("revision") == 2
                && "Renamed".equals(model.getJSONArray("items").getJSONObject(1).getString("title")),
                "native adapter menu refreshes when its source model changes");

        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16));
        check(clicked[0] == 0 && popup.isShowing(), "disabled adapter menu item does not dispatch");
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16) | 2);
        check(clicked[0] == 1 && !first.isChecked() && second.isChecked()
                && dismissed[0] == 1 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "native adapter selection preserves action callback, radio state, and dismissal");

        popup.showAsDropDown(new View(context));
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE
                && model.getBoolean("nested")
                && "Nested action".equals(model.getJSONArray("items").getJSONObject(0).getString("title")),
                "native adapter menu opens nested AppCompat-style submenu");
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16));
        check(nestedClicked[0] == 1 && dismissed[0] == 2
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "nested adapter menu dispatches the original MenuItem action");
        megler.Native.acceptUiRequest = false;
    }

    private static void appCompatPopupMenu(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        class AppCompatMenuFixture extends megler.MenuImpl {
            android.view.MenuItem actedOn;
            AppCompatMenuFixture() { super(context); setHeaderTitle("AIDA64 menu"); }
            public boolean performItemAction(android.view.MenuItem item, Object presenter, int flags) {
                actedOn = item;
                return true;
            }
        }
        AppCompatMenuFixture owner = new AppCompatMenuFixture();
        class FixtureItemHandler implements InvocationHandler {
            final android.view.Menu ownerMenu;
            FixtureItemHandler(android.view.Menu ownerMenu) { this.ownerMenu = ownerMenu; }
            public Object invoke(Object proxy, Method method, Object[] args) {
                String name = method.getName();
                if ("getTitle".equals(name)) return "AIDA64-equivalent action";
                if ("getItemId".equals(name)) return 501;
                if ("getGroupId".equals(name) || "getOrder".equals(name)) return 0;
                if ("isVisible".equals(name) || "isEnabled".equals(name)) return true;
                if ("isCheckable".equals(name) || "isChecked".equals(name) || "hasSubMenu".equals(name)) return false;
                if ("toString".equals(name)) return "AppCompatMenuItemFixture";
                if ("hashCode".equals(name)) return System.identityHashCode(proxy);
                if ("equals".equals(name)) return proxy == args[0];
                return null;
            }
        }
        InvocationHandler itemHandler = new FixtureItemHandler(owner);
        android.view.MenuItem appCompatItem = (android.view.MenuItem) Proxy.newProxyInstance(
                android.view.MenuItem.class.getClassLoader(),
                new Class<?>[] {android.view.MenuItem.class}, itemHandler);
        android.widget.BaseAdapter adapter = new android.widget.BaseAdapter() {
            public int getCount() { return 1; }
            public Object getItem(int position) { return appCompatItem; }
            public long getItemId(int position) { return appCompatItem.getItemId(); }
            public View getView(int position, View convertView, ViewGroup parent) { return new View(context); }
        };
        android.widget.ListView list = new android.widget.ListView(context);
        list.setAdapter(adapter);
        PopupWindow popup = new PopupWindow(list, ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, true);
        int[] dismissed = {0};
        popup.setOnDismissListener(() -> dismissed[0]++);
        popup.showAsDropDown(new View(context));
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "AIDA64 menu".equals(model.getString("title"))
                && "AIDA64-equivalent action".equals(model.getJSONArray("items").getJSONObject(0).getString("title")),
                "AppCompat-style MenuItem adapter preserves header and requests a native menu");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(owner.actedOn == appCompatItem && dismissed[0] == 1
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "AppCompat-style selection reaches its original MenuBuilder action");

        android.view.MenuItem interactive = owner.add("Interactive row")
                .setActionView(new View(context));
        android.widget.BaseAdapter interactiveAdapter = new android.widget.BaseAdapter() {
            public int getCount() { return 1; }
            public Object getItem(int position) { return interactive; }
            public long getItemId(int position) { return interactive.getItemId(); }
            public View getView(int position, View convertView, ViewGroup parent) { return new View(context); }
        };
        list.setAdapter(interactiveAdapter);
        int nativeIdBeforeInteractive = megler.Native.uiId;
        check(PopupMenu.meglerShowAdapterMenu(context, new View(context), list, null) == null
                && megler.Native.uiId == nativeIdBeforeInteractive,
                "interactive action-view rows are rejected by the native menu bridge");
        megler.Native.acceptUiRequest = false;
    }

    private static void nativePopupMenuIcons(Context context) throws Exception {
        megler.Native.acceptUiRequest = true;
        int[] clicked = {0};
        PopupMenu popup = new PopupMenu(context, new View(context));
        android.graphics.Bitmap bitmap = android.graphics.Bitmap.createBitmap(96, 48, android.graphics.Bitmap.Config.ARGB_8888);
        android.graphics.drawable.BitmapDrawable icon = new android.graphics.drawable.BitmapDrawable(bitmap);
        icon.setAlpha(128);
        popup.getMenu().add("Image").setIcon(icon);
        popup.setForceShowIcon(true);
        popup.setOnMenuItemClickListener(selected -> { clicked[0]++; return true; });
        popup.show();
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        org.json.JSONObject row = model.getJSONArray("items").getJSONObject(0);
        check(row.getString("icon").startsWith("data:image/png;base64,"),
                "bitmap icon is serialized");
        Class<?> gfx = Class.forName("megler.Gfx");
        check(gfx.getField("compressedWidth").getInt(null) == 48
                && gfx.getField("compressedHeight").getInt(null) == 24 && !bitmap.isRecycled(),
                "large source is scaled without recycling the original");
        check((gfx.getField("drawnColor").getInt(null) >>> 24) == 128,
                "bitmap alpha is applied during rendering");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        icon.setAlpha(255);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(clicked[0] == 0 && model.getInt("revision") == 2
                && (gfx.getField("drawnColor").getInt(null) >>> 24) == 255,
                "changed icon refreshes instead of accepting stale selection");
        bitmap.eraseColor(0xff000000);
        deliver.invoke(null, id, megler.UiActions.SELECT, 2 << 16);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(clicked[0] == 0 && model.getInt("revision") == 3,
                "changed bitmap pixels refresh the displayed revision");
        deliver.invoke(null, id, megler.UiActions.SELECT, 3 << 16);
        check(clicked[0] == 1 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "native icon preserves item action and close");

        gfx.getField("failBitmapCompression").setBoolean(null, true);
        check(megler.NativeUiIcon.encode(icon, 48) == null, "failed icon encoding is reported to the caller");
        gfx.getField("failBitmapCompression").setBoolean(null, false);

        PopupMenu many = new PopupMenu(context, new View(context));
        for (int i = 0; i < 500; i++) many.getMenu().add("Item").setIcon(icon);
        many.show();
        model = new org.json.JSONObject(megler.Native.uiPayload);
        org.json.JSONArray rows = model.getJSONArray("items");
        int icons = 0;
        for (int i = 0; i < rows.length(); i++) if (rows.getJSONObject(i).has("icon")) icons++;
        check(megler.Native.uiOperation == megler.UiActions.OPEN && icons > 0 && icons < rows.length()
                && new org.json.JSONObject().put("payload", megler.Native.uiPayload).toString()
                   .getBytes(java.nio.charset.StandardCharsets.UTF_8).length <= 60 * 1024,
                "icon budget bounds the control message without dropping actions");
        many.dismiss();
        bitmap.recycle();
        megler.Native.acceptUiRequest = false;
    }

    private static void nativeVectorMenuIcon(Context context) throws Exception {
        android.graphics.drawable.VectorDrawable vector = new android.graphics.drawable.VectorDrawable();
        for (String name : new String[] {"mW", "mH"}) {
            Field field = vector.getClass().getDeclaredField(name);
            field.setAccessible(true);
            field.setInt(vector, 24);
        }
        for (String name : new String[] {"mVw", "mVh"}) {
            Field field = vector.getClass().getDeclaredField(name);
            field.setAccessible(true);
            field.setFloat(vector, 24);
        }
        Class<?> pathClass = Class.forName("android.graphics.drawable.VectorDrawable$PathNode");
        Constructor<?> pathCtor = pathClass.getDeclaredConstructor();
        pathCtor.setAccessible(true);
        Object path = pathCtor.newInstance();
        Field shape = pathClass.getDeclaredField("path");
        shape.setAccessible(true);
        android.graphics.Path geometry = new android.graphics.Path();
        geometry.addRect(0, 0, 24, 24, android.graphics.Path.Direction.CW);
        shape.set(path, geometry);
        Field fill = pathClass.getDeclaredField("fill");
        fill.setAccessible(true);
        fill.set(path, ColorStateList.valueOf(0xffffffff));
        Field root = vector.getClass().getDeclaredField("mRoot");
        root.setAccessible(true);
        Object group = root.get(vector);
        Field kids = group.getClass().getDeclaredField("kids");
        kids.setAccessible(true);
        @SuppressWarnings("unchecked")
        java.util.ArrayList<Object> paths = (java.util.ArrayList<Object>) kids.get(group);
        paths.add(path);
        vector.setBounds(3, 5, 23, 25);
        vector.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                new int[] {0xff123456, 0xff654321}));
        vector.setState(new int[] {1});
        megler.Native.acceptUiRequest = true;
        PopupMenu popup = new PopupMenu(context, new View(context));
        popup.getMenu().add("Vector").setIcon(vector);
        popup.show();
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        Class<?> gfx = Class.forName("megler.Gfx");
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && model.getJSONArray("items").getJSONObject(0).has("icon")
                && gfx.getField("drawnPaths").getInt(null) > 0
                && gfx.getField("drawnTint").getInt(null) == 0xff123456,
                "vector is drawn using its current state and tint");
        check(vector.getBounds().equals(new Rect(3, 5, 23, 25))
                && java.util.Arrays.equals(vector.getState(), new int[] {1}),
                "vector bounds and state are preserved");
        popup.dismiss();
        megler.Native.acceptUiRequest = false;
    }

    public static void main(String[] args) throws Exception {
        megler.Native.deviceNightMode = true;
        megler.Native.activeThemeBackground = 0xff182430;
        Context context = context();
        Drawable originalBackground = new ColorDrawable(0xff876543);
        check(AuroraSurfaceStyle.popup(context, originalBackground) == originalBackground
                && AuroraSurfaceStyle.menu(context, originalBackground) == originalBackground,
                "Android popup and menu keep their app-provided background");
        check(AuroraSurfaceStyle.menuTextColor(context) == 0xff234567,
                "Android menu text keeps its app theme color");
        Field selectorField = context.getResources().getClass().getDeclaredField("selector");
        selectorField.setAccessible(true);
        check(AuroraSurfaceStyle.menuSelector(context) == selectorField.get(context.getResources()),
                "Android menu selection uses the app theme drawable");
        Toolbar toolbar = new Toolbar(context);
        Drawable toolbarBackground = new ColorDrawable(0xff876543);
        toolbar.setBackground(toolbarBackground);
        toolbar.meglerApplyAuroraActionBarStyle();
        toolbar.setTitle("Action bar");
        check(toolbar.getBackground() == toolbarBackground
                && toolbar.getTitleTextColorMegler() == 0xff234567
                && ((TextView) toolbar.meglerTitleView()).getCurrentTextColor() == 0xff234567,
                "Android action bar keeps its app background and title color");
        Field auroraBarStyleField = Toolbar.class.getDeclaredField("mAuroraBarStyle");
        auroraBarStyleField.setAccessible(true);
        check(auroraBarStyleField.getBoolean(toolbar),
                "Android action bar retains native Aurora routing");

        megler.MenuImpl iconMenu = new megler.MenuImpl(context);
        MenuItem tintedItem = iconMenu.add("Tinted icon").setIcon(new ColorDrawable(0xff112233))
                .setIconTintList(ColorStateList.valueOf(0xff445566))
                .setIconTintMode(android.graphics.PorterDuff.Mode.MULTIPLY);
        LinearLayout tintedRow = PopupMenu.menuRow(context, View.LAYOUT_DIRECTION_LTR,
                tintedItem, "Tinted icon", false, true, false);
        FrameLayout iconSlot = (FrameLayout) ((LinearLayout) tintedRow.getChildAt(0)).getChildAt(0);
        ImageView renderedIcon = (ImageView) iconSlot.getChildAt(0);
        check(renderedIcon.getImageTintList().getDefaultColor() == 0xff445566
                && renderedIcon.getImageTintMode() == android.graphics.PorterDuff.Mode.MULTIPLY,
                "Android menu applies the app's explicit icon tint and mode");
        MenuItem untintedItem = iconMenu.add("Untinted icon").setIcon(new ColorDrawable(0xff112233));
        LinearLayout untintedRow = PopupMenu.menuRow(context, View.LAYOUT_DIRECTION_LTR,
                untintedItem, "Untinted icon", false, true, false);
        iconSlot = (FrameLayout) ((LinearLayout) untintedRow.getChildAt(0)).getChildAt(0);
        renderedIcon = (ImageView) iconSlot.getChildAt(0);
        check(renderedIcon.getImageTintList() == null,
                "Android menu leaves an untinted app icon's colors unchanged");

        android.os.Looper.prepareMainLooper();
        MenuItem toolbarIcon = toolbar.getMenu().add("Tinted action")
                .setIcon(new ColorDrawable(0xff112233));
        toolbarIcon.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
        toolbarIcon.setIconTintList(ColorStateList.valueOf(0xff445566));
        toolbarIcon.setIconTintMode(android.graphics.PorterDuff.Mode.MULTIPLY);
        flushMainQueue();
        Field menuViewField = Toolbar.class.getDeclaredField("mMenuView");
        menuViewField.setAccessible(true);
        LinearLayout toolbarMenu = (LinearLayout) menuViewField.get(toolbar);
        ImageButton toolbarAction = (ImageButton) toolbarMenu.getChildAt(0);
        check(toolbarAction.getImageTintList().getDefaultColor() == 0xff445566
                && toolbarAction.getImageTintMode() == android.graphics.PorterDuff.Mode.MULTIPLY
                && toolbarAction.getColorFilter() == null,
                "Android action bar preserves app icon tint without applying its text color");

        nativePopupMenu(context);
        nativeToolbarOverflow(context);
        nativeGestureMenusAtTouch(context);
        nativePopupAtTouch(context);
        nativeAdapterMenuAtTouch(context);
        nativeAdapterMenu(context);
        appCompatPopupMenu(context);
        nativePopupMenuIcons(context);
        nativeVectorMenuIcon(context);
        TabWidget tabs = new TabWidget(context);
        View tab = new View(context);
        GradientDrawable opaqueTab = new GradientDrawable();
        opaqueTab.setColor(0xff123456);
        tab.setBackground(opaqueTab);
        tabs.addView(tab, new LinearLayout.LayoutParams(0,
                android.view.ViewGroup.LayoutParams.MATCH_PARENT, 1));
        tabs.setCurrentTab(0);
        tabs.measure(View.MeasureSpec.makeMeasureSpec(100, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(48, View.MeasureSpec.EXACTLY));
        tabs.layout(0, 0, 100, 48);
        Method dispatchDraw = TabWidget.class.getDeclaredMethod("dispatchDraw", Canvas.class);
        dispatchDraw.setAccessible(true);
        NativeHighlightCanvas tabCanvas = new NativeHighlightCanvas();
        dispatchDraw.invoke(tabs, tabCanvas);
        check(tabCanvas.calls == 1 && tabCanvas.kind == megler.Gfx.CONTROL_BACKGROUND
                && tabCanvas.left == tab.getLeft() && tabCanvas.top == tab.getTop()
                && tabCanvas.width == tab.getWidth() && tabCanvas.height == tab.getHeight()
                && tabCanvas.color == AuroraControlStyle.accent(context) && tabCanvas.highlightAfterContent,
                "selected tab highlight follows opaque content and matches its bounds");
        GradientDrawable original = new GradientDrawable();
        original.setPadding(3, 5, 7, 9);
        PopupWindow popup = new PopupWindow(new View(context), 100, 80);
        popup.setBackgroundDrawable(original);
        Method preparePopup = PopupWindow.class.getDeclaredMethod("preparePopup");
        preparePopup.setAccessible(true);
        preparePopup.invoke(popup);
        Field decorField = PopupWindow.class.getDeclaredField("mDecorView");
        decorField.setAccessible(true);
        View decor = (View) decorField.get(popup);
        check(popup.getBackground() == original, "app can still retrieve its popup background");
        check(decor.getBackground() == original, "popup decor keeps the app-provided background");
        check(decor.getPaddingLeft() == 3 && decor.getPaddingTop() == 5
                && decor.getPaddingRight() == 7 && decor.getPaddingBottom() == 9,
                "popup decor preserves layout padding");

        System.out.println("AuroraSurfaceStyleTest passed");
    }
}
