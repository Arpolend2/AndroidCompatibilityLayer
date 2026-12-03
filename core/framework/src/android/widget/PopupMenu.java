package android.widget;

import android.content.Context;
import android.view.*;
import java.util.ArrayList;

/** A menu dropped under an anchor, with submenus in the same list popup. */
public class PopupMenu {
    public interface OnMenuItemClickListener { boolean onMenuItemClick(MenuItem item); }
    public interface OnDismissListener { void onDismiss(PopupMenu menu); }
    private final Context mContext;
    private final megler.MenuImpl mMenu;
    private final View mAnchor;
    private int mGravity;
    private ListPopupWindow mPopup;
    private OnMenuItemClickListener mMenuItemClickListener;
    private OnDismissListener mOnDismissListener;
    private boolean mForceShowIcon;
    public PopupMenu(Context c, View anchor) { this(c, anchor, Gravity.NO_GRAVITY); }
    public PopupMenu(Context c, View anchor, int gravity) { this(c, anchor, gravity, android.R.attr.popupMenuStyle, 0); }
    public PopupMenu(Context c, View anchor, int gravity, int popupStyleAttr, int popupStyleRes) { mContext = c; mAnchor = anchor; mGravity = gravity; mMenu = new megler.MenuImpl(c); }
    public void setGravity(int g) { mGravity = g; }
    public int getGravity() { return mGravity; }
    public View.OnTouchListener getDragToOpenListener() { return null; }
    public Menu getMenu() { return mMenu; }
    public MenuInflater getMenuInflater() { return new MenuInflater(mContext); }
    public void inflate(int menuRes) { getMenuInflater().inflate(menuRes, mMenu); }
    public void setForceShowIcon(boolean f) { mForceShowIcon = f; }
    public void show() { mPopup = showMenu(mContext, mAnchor, mMenu, mGravity, item -> mMenuItemClickListener != null && mMenuItemClickListener.onMenuItemClick(item), () -> { if (mOnDismissListener != null) mOnDismissListener.onDismiss(this); }, null, mForceShowIcon, true, false, null); }
    public void dismiss() { if (mPopup != null) mPopup.dismiss(); }
    public void setOnMenuItemClickListener(OnMenuItemClickListener l) { mMenuItemClickListener = l; }
    public void setOnDismissListener(OnDismissListener l) { mOnDismissListener = l; }
    /** Megler: a menu's visible items in a list popup under the anchor; a pick goes to onClick (then the item's own listener / intent). */
    public static ListPopupWindow showMenu(Context c, View anchor, megler.MenuImpl menu, int gravity, java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss) {
        return showMenu(c, anchor, menu, gravity, onClick, onDismiss, null);
    }
    static boolean meglerIsNativeMenu(ListPopupWindow popup) {
        return popup instanceof NativeMenu && popup.isShowing();
    }
    static ListPopupWindow showMenu(Context c, View anchor, megler.MenuImpl menu, int gravity, java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss, android.graphics.Point gesturePosition) {
        android.graphics.Point finger = gesturePosition == null || anchor == null ? null
                : screenPoint(anchor.getRootView(), gesturePosition.x, gesturePosition.y);
        if (finger == null && anchor != null) finger = anchor.meglerNativeMenuTouchPoint();
        if (finger != null && gesturePosition != null)
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native gesture menu requested");
        return showMenu(c, anchor, menu, gravity, onClick, onDismiss, gesturePosition, false, true, false, finger);
    }
    public static ListPopupWindow meglerShowContextMenu(Context c, View anchor, megler.MenuImpl menu,
            java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss) {
        return meglerShowContextMenu(c, anchor, menu, onClick, onDismiss, Float.NaN, Float.NaN);
    }
    /** x, y: the point of anchor the menu was asked for at (a long press), in anchor's coordinates; NaN for none. */
    public static ListPopupWindow meglerShowContextMenu(Context c, View anchor, megler.MenuImpl menu,
            java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss, float x, float y) {
        return showMenu(c, anchor, menu, Gravity.NO_GRAVITY, onClick, onDismiss, null, false, true, true,
                screenPoint(anchor, x, y));
    }
    /* A point of view's (in its coordinates) on the screen, or null for no point. */
    private static android.graphics.Point screenPoint(View view, float x, float y) {
        if (view == null || Float.isNaN(x) || Float.isNaN(y) || Float.isInfinite(x) || Float.isInfinite(y)) return null;
        int[] location = new int[2];
        view.getLocationOnScreen(location);
        return new android.graphics.Point(Math.round(location[0] + x), Math.round(location[1] + y));
    }

    static ListPopupWindow meglerShowAdapterMenu(Context context, View anchor, ListView list,
            Runnable onDismiss) {
        ListAdapter adapter = list != null ? list.getAdapter() : null;
        if (context == null || anchor == null || adapter == null || adapter.getCount() == 0) return null;

        megler.MenuImpl menu = new megler.MenuImpl(context);
        java.util.IdentityHashMap<MenuItem, NativeSource> sources = new java.util.IdentityHashMap<>();
        if (!copyAdapterItems(adapter, menu, sources)) return null;
        for (NativeSource source : sources.values())
            if (!canDispatchNativeSource(source, list, adapter)) return null;

        final NativeMenu[] handle = new NativeMenu[1];
        final boolean[] observing = { false };
        final android.database.DataSetObserver observer = new android.database.DataSetObserver() {
            @Override public void onChanged() {
                if (handle[0] == null || !handle[0].isShowing()) return;
                menu.clear();
                sources.clear();
                if (!copyAdapterItems(adapter, menu, sources)) {
                    handle[0].dismiss();
                    return;
                }
                for (NativeSource source : sources.values()) {
                    if (!canDispatchNativeSource(source, list, adapter)) {
                        handle[0].dismiss();
                        return;
                    }
                }
                handle[0].refreshRoot();
            }
            @Override public void onInvalidated() {
                if (handle[0] != null) handle[0].dismiss();
            }
        };
        Runnable dismissed = () -> {
            if (observing[0]) {
                adapter.unregisterDataSetObserver(observer);
                observing[0] = false;
            }
            if (onDismiss != null) onDismiss.run();
        };
        NativeMenu nativeMenu = new NativeMenu(context, anchor, menu, item -> {
            NativeSource source = sources.get(item);
            return source != null && dispatchNativeSource(source, list, adapter);
        }, dismissed, false, true, item -> {
            NativeSource source = sources.get(item);
            return source != null && !(source.item instanceof megler.MenuImpl.Item);
        });
        nativeMenu.point = anchor.meglerNativeMenuTouchPoint();
        handle[0] = nativeMenu;
        if (!nativeMenu.open()) return null;
        adapter.registerDataSetObserver(observer);
        observing[0] = true;
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native adapter menu requested");
        return nativeMenu;
    }

    private static final class NativeSource {
        final MenuItem item;
        final int adapterPosition;
        NativeSource(MenuItem item, int adapterPosition) {
            this.item = item;
            this.adapterPosition = adapterPosition;
        }
    }

    private static boolean copyAdapterItems(ListAdapter adapter, megler.MenuImpl target,
            java.util.IdentityHashMap<MenuItem, NativeSource> sources) {
        int count = adapter.getCount();
        if (count < 0 || count > 0xffff) return false;
        if (count > 0) {
            Object first = adapter.getItem(0);
            if (first instanceof MenuItem) {
                CharSequence header = menuHeader(ownerMenu((MenuItem) first));
                if (header != null) target.setHeaderTitle(header);
            }
        }
        for (int position = 0; position < count; position++) {
            Object value = adapter.getItem(position);
            if (!(value instanceof MenuItem)) return false;
            MenuItem item = (MenuItem) value;
            if (item.isVisible() && !copyMenuItem(item, target, sources, position, 0)) return false;
        }
        return adapter.getCount() == count;
    }

    private static boolean copySubMenu(Menu source, megler.MenuImpl target,
            java.util.IdentityHashMap<MenuItem, NativeSource> sources, int depth) {
        if (depth > 32 || source.size() > 0xffff) return false;
        CharSequence header = menuHeader(source);
        if (header != null) target.setHeaderTitle(header);
        for (int i = 0; i < source.size(); i++) {
            MenuItem item = source.getItem(i);
            if (item.isVisible() && !copyMenuItem(item, target, sources, -1, depth)) return false;
        }
        return true;
    }

    private static CharSequence menuHeader(Menu menu) {
        if (menu == null) return null;
        if (menu instanceof megler.MenuImpl) return ((megler.MenuImpl) menu).meglerHeaderTitle();
        for (Class<?> type = menu.getClass(); type != null; type = type.getSuperclass()) {
            for (java.lang.reflect.Method method : type.getDeclaredMethods()) {
                if (!"getHeaderTitle".equals(method.getName()) || method.getParameterTypes().length != 0
                        || !CharSequence.class.isAssignableFrom(method.getReturnType())) continue;
                try {
                    method.setAccessible(true);
                    return (CharSequence) method.invoke(menu);
                } catch (ReflectiveOperationException | SecurityException e) {
                    android.util.Log.w("AuroraStyle", "Native menu could not read header title", e);
                    return null;
                }
            }
        }
        return null;
    }

    private static boolean copyMenuItem(MenuItem source, megler.MenuImpl target,
            java.util.IdentityHashMap<MenuItem, NativeSource> sources, int adapterPosition, int depth) {
        if (depth > 32 || source.getActionView() != null || source.getActionProvider() != null) return false;
        MenuItem item;
        if (source.hasSubMenu()) {
            SubMenu sourceSubMenu = source.getSubMenu();
            if (sourceSubMenu == null) return false;
            SubMenu subMenu = target.addSubMenu(source.getGroupId(), source.getItemId(),
                    target.size(), source.getTitle());
            item = subMenu.getItem();
            if (!copySubMenu(sourceSubMenu, (megler.MenuImpl) subMenu, sources, depth + 1)) return false;
        } else {
            item = target.add(source.getGroupId(), source.getItemId(), target.size(), source.getTitle());
        }
        if (isExclusiveCheckable(source))
            ((megler.MenuImpl.Item) item).meglerSetExclusiveCheckable(true);
        item.setEnabled(source.isEnabled());
        item.setVisible(source.isVisible());
        item.setCheckable(source.isCheckable());
        item.setChecked(source.isChecked());
        item.setIcon(source.getIcon());
        item.setIconTintList(source.getIconTintList());
        item.setIconTintMode(source.getIconTintMode());
        item.setContentDescription(source.getContentDescription());
        sources.put(item, new NativeSource(source, adapterPosition));
        return true;
    }

    private static boolean isExclusiveCheckable(MenuItem item) {
        if (item instanceof megler.MenuImpl.Item)
            return ((megler.MenuImpl.Item) item).meglerIsExclusiveCheckable();
        for (Class<?> type = item.getClass(); type != null; type = type.getSuperclass()) {
            for (java.lang.reflect.Field field : type.getDeclaredFields()) {
                if (field.getType() != boolean.class || !field.getName().toLowerCase().contains("exclusive")) continue;
                try {
                    field.setAccessible(true);
                    return field.getBoolean(item);
                } catch (ReflectiveOperationException | SecurityException e) {
                    android.util.Log.w("AuroraStyle", "Native menu could not read exclusive checked state", e);
                    return false;
                }
            }
        }
        return false;
    }

    private static boolean canDispatchNativeSource(NativeSource source, ListView list, ListAdapter adapter) {
        if (source.adapterPosition >= 0 && list.getOnItemClickListener() != null) return true;
        if (source.item instanceof megler.MenuImpl.Item) return true;
        Menu owner = ownerMenu(source.item);
        return owner != null && performItemAction(owner, source.item, false);
    }

    private static boolean dispatchNativeSource(NativeSource source, ListView list, ListAdapter adapter) {
        if (source.adapterPosition >= 0 && list.getOnItemClickListener() != null) {
            int position = source.adapterPosition;
            if (position < adapter.getCount())
                return list.performItemClick(null, position, adapter.getItemId(position));
        }
        if (source.item instanceof megler.MenuImpl.Item) {
            ((megler.MenuImpl.Item) source.item).meglerInvoke();
            return true;
        }
        Menu owner = ownerMenu(source.item);
        return owner != null && performItemAction(owner, source.item, true);
    }

    private static Menu ownerMenu(MenuItem item) {
        if (java.lang.reflect.Proxy.isProxyClass(item.getClass())) {
            Menu owner = menuField(java.lang.reflect.Proxy.getInvocationHandler(item));
            if (owner != null) return owner;
        }
        return menuField(item);
    }

    private static Menu menuField(Object object) {
        for (Class<?> type = object.getClass(); type != null; type = type.getSuperclass()) {
            for (java.lang.reflect.Field field : type.getDeclaredFields()) {
                if (!Menu.class.isAssignableFrom(field.getType())) continue;
                try {
                    field.setAccessible(true);
                    Object value = field.get(object);
                    if (value instanceof Menu) return (Menu) value;
                } catch (ReflectiveOperationException | SecurityException e) {
                    android.util.Log.w("AuroraStyle", "Native menu could not resolve item owner", e);
                    return null;
                }
            }
        }
        return null;
    }

    private static boolean performItemAction(Menu owner, MenuItem item, boolean invoke) {
        for (Class<?> type = owner.getClass(); type != null; type = type.getSuperclass()) {
            for (java.lang.reflect.Method method : type.getDeclaredMethods()) {
                Class<?>[] parameters = method.getParameterTypes();
                if (!"performItemAction".equals(method.getName()) || parameters.length != 3
                        || !parameters[0].isAssignableFrom(MenuItem.class)
                        || parameters[1].isPrimitive() || parameters[2] != int.class
                        || method.getReturnType() != boolean.class) continue;
                try {
                    method.setAccessible(true);
                    if (!invoke) return true;
                    method.invoke(owner, item, null, 0);
                    return true;
                } catch (ReflectiveOperationException | SecurityException e) {
                    android.util.Log.e("AuroraStyle", "Native menu item action could not be dispatched", e);
                    return false;
                }
            }
        }
        return false;
    }

    private static ListPopupWindow showMenu(Context c, View anchor, megler.MenuImpl menu, int gravity, java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss, android.graphics.Point gesturePosition, boolean forceIcons, boolean nativePopup, boolean contextMenu, android.graphics.Point nativePoint) {
        if (!menu.hasVisibleItems()) return null;
        if (nativePopup) {
            NativeMenu nativeMenu = new NativeMenu(c, anchor, menu, onClick, onDismiss,
                    contextMenu, false, null);
            nativeMenu.point = nativePoint != null ? nativePoint
                    : anchor != null ? anchor.meglerNativeMenuTouchPoint() : null;
            if (nativeMenu.open()) return nativeMenu;
        }
        final ListPopupWindow p = new ListPopupWindow(c);
        p.meglerSetMenuSurface();
        if (gesturePosition != null) p.meglerSetGesturePosition(gesturePosition.x, gesturePosition.y);
        final ArrayList<megler.MenuImpl> path = new ArrayList<>();
        path.add(menu);
        final BaseAdapter adapter = new BaseAdapter() {
            private megler.MenuImpl current() {
                for (int depth = 1; depth < path.size(); depth++) {
                    MenuItem parent = path.get(depth).getItem();
                    boolean found = false;
                    megler.MenuImpl previous = path.get(depth - 1);
                    for (int i = 0; i < previous.size(); i++)
                        if (previous.getItem(i) == parent && parent.isVisible()) found = true;
                    if (!found) { while (path.size() > depth) path.remove(path.size() - 1); break; }
                }
                return path.get(path.size() - 1);
            }
            public int getCount() {
                megler.MenuImpl current = current();
                int count = path.size() > 1 ? 1 : 0;
                for (int i = 0; i < current.size(); i++) if (current.getItem(i).isVisible()) count++;
                return count;
            }
            public Object getItem(int position) {
                megler.MenuImpl current = current();
                if (path.size() > 1) { if (position == 0) return null; position--; }
                for (int i = 0; i < current.size(); i++) {
                    MenuItem item = current.getItem(i);
                    if (item.isVisible() && position-- == 0) return item;
                }
                return null;
            }
            public long getItemId(int i) { MenuItem item = (MenuItem) getItem(i); return item != null ? item.getItemId() : -1; }
            @Override public boolean isEnabled(int i) { MenuItem item = (MenuItem) getItem(i); return item == null || item.isEnabled(); }
            public View getView(int i, View cv, ViewGroup parent) {
                MenuItem it = (MenuItem) getItem(i);
                MenuItem previous = i > 0 ? (MenuItem) getItem(i - 1) : null;
                CharSequence title = it != null ? it.getTitle() : path.get(path.size() - 1).getItem().getTitle();
                return menuRow(c, anchor.getLayoutDirection(), it, title, it == null,
                        forceIcons || hasIcons(current()), previous != null && it != null
                        && previous.getGroupId() != it.getGroupId());
            }
        };
        p.setAdapter(adapter);
        p.setListSelector(AuroraSurfaceStyle.menuSelector(c));
        p.setAnchorView(anchor);
        p.setDropDownGravity(gravity);
        p.setModal(true);
        p.setWidth(ListPopupWindow.WRAP_CONTENT);
        p.setOnItemClickListener((parent, view, pos, id) -> {
            MenuItem it = (MenuItem) adapter.getItem(pos);
            if (it == null && path.size() > 1) { path.remove(path.size() - 1); adapter.notifyDataSetChanged(); return; }
            if (it == null || !it.isVisible() || !it.isEnabled()) return;
            if (it.hasSubMenu()) {
                if (contextMenu) ((megler.MenuImpl.Item) it).meglerInvokeContext(onClick);
                if (!p.isShowing() || !it.isVisible() || !it.isEnabled() || !it.hasSubMenu()) return;
                path.add((megler.MenuImpl) it.getSubMenu());
                adapter.notifyDataSetChanged();
                return;
            }
            if (contextMenu) {
                try { ((megler.MenuImpl.Item) it).meglerInvokeContext(onClick); }
                finally { p.dismiss(); }
            } else {
                p.dismiss();
                if (!onClick.test(it)) ((megler.MenuImpl.Item) it).meglerInvoke();
            }
        });
        p.setOnDismissListener(() -> { if (onDismiss != null) onDismiss.run(); });
        p.show();
        return p;
    }

    static String meglerAnchoredModel(String model, View anchor) { return meglerAnchoredModel(model, anchor, null); }

    /** point: where on the screen the menu was asked for (a long press, a gesture's release): a 1x1 anchor there instead of the view. */
    static String meglerAnchoredModel(String model, View anchor, android.graphics.Point point) {
        if (model == null) return model;
        if (point == null && (anchor == null || anchor.getWidth() <= 0 || anchor.getHeight() <= 0)) return model;
        int screenWidth = megler.Native.screenWidth(), screenHeight = megler.Native.screenHeight();
        if (screenWidth <= 0 || screenHeight <= 0) return model;
        try {
            org.json.JSONObject rect = new org.json.JSONObject();
            if (point != null) {
                rect.put("x", Math.max(0, Math.min(point.x, screenWidth - 1)));
                rect.put("y", Math.max(0, Math.min(point.y, screenHeight - 1)));
                rect.put("width", 1);
                rect.put("height", 1);
            } else {
                int[] location = new int[2];
                anchor.getLocationOnScreen(location);
                rect.put("x", location[0]);
                rect.put("y", location[1]);
                rect.put("width", anchor.getWidth());
                rect.put("height", anchor.getHeight());
            }
            rect.put("screenWidth", screenWidth);
            rect.put("screenHeight", screenHeight);
            String anchored = new org.json.JSONObject(model).put("anchor", rect).toString();
            String envelope = new org.json.JSONObject().put("payload", anchored).toString();
            if (envelope.getBytes(java.nio.charset.StandardCharsets.UTF_8).length > 60 * 1024) return model;
            android.util.Log.i("AuroraStyle", point != null ? "ACL aurora-style: native menu anchored at touch point"
                    : "ACL aurora-style: native menu anchored");
            return anchored;
        } catch (org.json.JSONException e) {
            return model;
        }
    }

    private static final class NativeMenu extends ListPopupWindow {
        private final ArrayList<megler.MenuImpl> path = new ArrayList<>();
        private final java.util.function.Predicate<MenuItem> onClick;
        private final Runnable onDismiss;
        private final View anchor;
        private final boolean contextMenu;
        private final boolean dispatchBeforeDismiss;
        private final java.util.function.Predicate<MenuItem> dispatchSubmenu;
        private final View.OnAttachStateChangeListener anchorListener = new View.OnAttachStateChangeListener() {
            public void onViewAttachedToWindow(View view) {}
            public void onViewDetachedFromWindow(View view) { dismiss(); }
        };
        private int request;
        private int revision = 1;
        /* Where on the screen the menu was asked for (meglerAnchoredModel), or null for the anchor as a whole. */
        android.graphics.Point point;
        private boolean selecting;
        private String displayedModel;
        private ArrayList<MenuItem> displayedItems;
        private static final int MAX_ICON_EDGE = 48;
        private static final int MAX_ICON_BYTES = 32 * 1024;
        private static final int MAX_ENVELOPE_BYTES = 60 * 1024;

        NativeMenu(Context context, View anchor, megler.MenuImpl menu,
                   java.util.function.Predicate<MenuItem> onClick, Runnable onDismiss, boolean contextMenu,
                   boolean dispatchBeforeDismiss, java.util.function.Predicate<MenuItem> dispatchSubmenu) {
            super(context);
            this.anchor = anchor;
            path.add(menu);
            this.onClick = onClick;
            this.onDismiss = onDismiss;
            this.contextMenu = contextMenu;
            this.dispatchBeforeDismiss = dispatchBeforeDismiss;
            this.dispatchSubmenu = dispatchSubmenu;
        }

        void refreshRoot() {
            if (request == 0) return;
            while (path.size() > 1) path.remove(path.size() - 1);
            update();
        }

        boolean open() {
            displayedItems = items();
            if (displayedItems.size() > 0xffff) return false;
            displayedModel = model(displayedItems, revision);
            if (displayedModel == null) return false;
            if (point == null) point = megler.HeldTouch.take(anchor);
            request = megler.UiActions.open(meglerAnchoredModel(displayedModel, anchor, point), this::action,
                    megler.UiActions.ownerOf(anchor.getContext()), this::dismiss);
            if (request != 0) {
                anchor.addOnAttachStateChangeListener(anchorListener);
                android.util.Log.i("AuroraStyle", "ACL aurora-style: native menu requested");
                logIcons(displayedModel);
                if (contextMenu) {
                    path.get(0).meglerSetChangedListener(this::menuChanged);
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: native context menu requested");
                }
            }
            return request != 0;
        }

        private ArrayList<MenuItem> items() {
            ArrayList<MenuItem> result = new ArrayList<>();
            megler.MenuImpl current = path.get(path.size() - 1);
            for (int i = 0; i < current.size(); i++) {
                MenuItem item = current.getItem(i);
                if (item.isVisible()) result.add(item);
            }
            return result;
        }

        private String model(ArrayList<MenuItem> items, int revision) {
            try {
                org.json.JSONObject model = new org.json.JSONObject();
                model.put("kind", "menu");
                model.put("nested", path.size() > 1);
                model.put("revision", revision);
                CharSequence title = path.get(path.size() - 1).meglerHeaderTitle();
                if (title == null && path.size() > 1) title = path.get(path.size() - 1).getItem().getTitle();
                model.put("title", title == null ? "" : title.toString());
                org.json.JSONArray rows = new org.json.JSONArray();
                for (MenuItem item : items) {
                    org.json.JSONObject row = new org.json.JSONObject();
                    row.put("title", item.getTitle() == null ? "" : item.getTitle().toString());
                    row.put("enabled", item.isEnabled());
                    row.put("checkable", item.isCheckable());
                    row.put("checked", item.isChecked());
                    row.put("radio", item instanceof megler.MenuImpl.Item
                            && ((megler.MenuImpl.Item) item).meglerIsExclusiveCheckable());
                    row.put("submenu", item.hasSubMenu());
                    rows.put(row);
                }
                model.put("items", rows);
                int iconBytes = 0;
                boolean imageBudgetLogged = false, messageBudgetLogged = false;
                java.util.IdentityHashMap<android.graphics.drawable.Drawable, String> encodedIcons = new java.util.IdentityHashMap<>();
                for (int i = 0; i < items.size(); i++) {
                    android.graphics.drawable.Drawable drawable = items.get(i).getIcon();
                    if (drawable == null) continue;
                    String encoded;
                    if (encodedIcons.containsKey(drawable)) encoded = encodedIcons.get(drawable);
                    else {
                        encoded = megler.NativeUiIcon.encode(drawable, MAX_ICON_EDGE);
                        encodedIcons.put(drawable, encoded);
                    }
                    if (encoded == null) return null;
                    if (iconBytes + encoded.length() > MAX_ICON_BYTES) {
                        if (!imageBudgetLogged) android.util.Log.w("AuroraStyle", "Native menu icons omitted: image budget exceeded");
                        imageBudgetLogged = true;
                        continue;
                    }
                    org.json.JSONObject row = rows.getJSONObject(i);
                    row.put("icon", encoded);
                    String envelope = new org.json.JSONObject().put("payload", model.toString()).toString();
                    if (envelope.getBytes(java.nio.charset.StandardCharsets.UTF_8).length > MAX_ENVELOPE_BYTES) {
                        row.remove("icon");
                        if (!messageBudgetLogged) android.util.Log.w("AuroraStyle", "Native menu icons omitted: message budget exceeded");
                        messageBudgetLogged = true;
                    } else {
                        iconBytes += encoded.length();
                    }
                }
                return model.toString();
            } catch (org.json.JSONException e) {
                throw new IllegalStateException("Cannot serialize native menu", e);
            }
        }

        private static void logIcons(String model) {
            if (model.contains("\"icon\":"))
                android.util.Log.i("AuroraStyle", "ACL aurora-style: native menu icons requested");
        }

        private void action(int action, int value) {
            if (request == 0) return;
            if (action == megler.UiActions.BACK && value < -1
                    && -value - 1 == revision && path.size() > 1) {
                path.remove(path.size() - 1);
                update();
            } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS
                    || action == megler.UiActions.FAILED) {
                dismiss();
            } else if (action == megler.UiActions.SELECT) {
                if ((value >>> 16) != revision) return;
                int index = value & 0xffff;
                if (index >= displayedItems.size()) return;
                ArrayList<MenuItem> current = items();
                if (!validPath() || !displayedModel.equals(model(current, revision))) {
                    if (!validPath()) while (path.size() > 1) path.remove(path.size() - 1);
                    update();
                    return;
                }
                MenuItem item = displayedItems.get(index);
                if (!current.contains(item)) return;
                if (!item.isVisible() || !item.isEnabled()) return;
                if (item.hasSubMenu()) {
                    if (dispatchSubmenu != null && dispatchSubmenu.test(item)) {
                        onClick.test(item);
                        if (request != 0) dismiss();
                        return;
                    }
                    if (contextMenu) {
                        selecting = true;
                        try { ((megler.MenuImpl.Item) item).meglerInvokeContext(onClick); }
                        finally { selecting = false; }
                        if (request == 0) return;
                        if (!validPath() || !items().contains(item) || !item.isVisible()
                                || !item.isEnabled() || !item.hasSubMenu()) {
                            if (!validPath()) while (path.size() > 1) path.remove(path.size() - 1);
                            update();
                            return;
                        }
                    }
                    path.add((megler.MenuImpl) item.getSubMenu());
                    update();
                } else {
                    if (contextMenu) {
                        selecting = true;
                        try { ((megler.MenuImpl.Item) item).meglerInvokeContext(onClick); }
                        finally { dismiss(); }
                    } else {
                        if (dispatchBeforeDismiss) {
                            onClick.test(item);
                            if (request != 0) dismiss();
                        } else {
                            dismiss();
                            if (!onClick.test(item)) ((megler.MenuImpl.Item) item).meglerInvoke();
                        }
                    }
                }
            }
        }

        private void menuChanged() {
            if (request == 0 || selecting) return;
            if (!validPath()) while (path.size() > 1) path.remove(path.size() - 1);
            update();
        }

        private boolean validPath() {
            for (int depth = 1; depth < path.size(); depth++) {
                MenuItem parent = path.get(depth).getItem();
                megler.MenuImpl previous = path.get(depth - 1);
                boolean found = false;
                for (int i = 0; i < previous.size(); i++)
                    if (previous.getItem(i) == parent && parent.isVisible() && parent.isEnabled())
                        found = true;
                if (!found) return false;
            }
            return true;
        }

        private void update() {
            ArrayList<MenuItem> updatedItems = items();
            if (revision == 0x7fff || updatedItems.size() > 0xffff) {
                android.util.Log.w("AuroraStyle", "Native menu model exceeds protocol limits");
                dismiss();
                return;
            }
            int updatedRevision = revision + 1;
            String updatedModel = model(updatedItems, updatedRevision);
            if (updatedModel == null) {
                android.util.Log.w("AuroraStyle", "Native menu update failed while rendering an icon");
                dismiss();
                return;
            }
            if (!megler.UiActions.update(request, updatedModel)) {
                android.util.Log.w("AuroraStyle", "Native menu update was not accepted");
                dismiss();
            } else {
                revision = updatedRevision;
                displayedItems = updatedItems;
                displayedModel = updatedModel;
                logIcons(updatedModel);
            }
        }

        @Override public boolean isShowing() { return request != 0; }
        @Override public void show() {}
        @Override public void dismiss() {
            int id = request;
            if (id == 0) return;
            request = 0;
            if (contextMenu) path.get(0).meglerSetChangedListener(null);
            anchor.removeOnAttachStateChangeListener(anchorListener);
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native menu close requested");
            if (contextMenu) android.util.Log.i("AuroraStyle", "ACL aurora-style: native context menu close requested");
            if (onDismiss != null) onDismiss.run();
        }
    }

    static boolean hasIcons(megler.MenuImpl menu) {
        for (int i = 0; i < menu.size(); i++)
            if (menu.getItem(i).isVisible() && menu.getItem(i).getIcon() != null) return true;
        return false;
    }

    static LinearLayout menuRow(Context c, int direction, MenuItem item, CharSequence title,
                                boolean back, boolean icons, boolean divider) {
        float d = c.getResources().getDisplayMetrics().density;
        boolean enabled = item == null || item.isEnabled();
        int color = AuroraSurfaceStyle.menuTextColor(c);
        LinearLayout row = new LinearLayout(c);
        row.setOrientation(LinearLayout.VERTICAL);
        row.setLayoutDirection(direction);
        row.setEnabled(enabled);
        if (item != null && item.getContentDescription() != null)
            row.setContentDescription(item.getContentDescription());
        if (back) row.setContentDescription(c.getResources().getText(megler.IR.string.action_bar_up_description, "Navigate up"));
        if (divider) {
            View line = new View(c);
            line.setBackgroundColor(0x1a000000 | (color & 0x00ffffff));
            row.addView(line, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, (int) d)));
        }
        LinearLayout content = new LinearLayout(c);
        content.setOrientation(LinearLayout.HORIZONTAL);
        content.setLayoutDirection(direction);
        content.setGravity(Gravity.CENTER_VERTICAL);
        content.setMinimumHeight((int) (52 * d));
        content.setPadding((int) (16 * d), (int) (6 * d), (int) (16 * d), (int) (6 * d));
        if (!enabled) content.setAlpha(0.38f);
        if (icons || back) {
            FrameLayout slot = new FrameLayout(c);
            if (back || (item != null && item.getIcon() != null)) {
                ImageView icon = new ImageView(c);
                icon.setScaleType(ImageView.ScaleType.FIT_CENTER);
                android.graphics.drawable.Drawable drawable = back
                        ? new MenuArrow(color, direction != View.LAYOUT_DIRECTION_RTL, d) : item.getIcon();
                if (!back && drawable.getConstantState() != null)
                    drawable = drawable.getConstantState().newDrawable();
                icon.setImageDrawable(drawable);
                if (!back) {
                    android.content.res.ColorStateList tint = item.getIconTintList();
                    if (tint != null) icon.setImageTintList(tint);
                    android.graphics.PorterDuff.Mode tintMode = item.getIconTintMode();
                    if (tintMode != null) icon.setImageTintMode(tintMode);
                }
                slot.addView(icon, new FrameLayout.LayoutParams((int) (24 * d), (int) (24 * d), Gravity.CENTER_VERTICAL | Gravity.START));
            }
            content.addView(slot, new LinearLayout.LayoutParams((int) (40 * d), (int) (32 * d)));
        }
        TextView text = new TextView(c);
        text.setLayoutDirection(direction);
        text.setText(title);
        text.setTextColor(color);
        text.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 20);
        text.setSingleLine(true);
        text.setEllipsize(android.text.TextUtils.TruncateAt.END);
        text.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        text.setEnabled(enabled);
        content.addView(text, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        if (item != null && item.isCheckable()) {
            CheckBox check = new CheckBox(c);
            check.setChecked(item.isChecked());
            check.setEnabled(enabled);
            check.setClickable(false);
            check.setFocusable(false);
            content.addView(check);
        }
        if (item != null && item.hasSubMenu()) {
            ImageView arrow = new ImageView(c);
            arrow.setImageDrawable(new MenuArrow(color, direction == View.LAYOUT_DIRECTION_RTL, d));
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams((int) (24 * d), (int) (24 * d));
            params.setMarginStart((int) (12 * d));
            content.addView(arrow, params);
        }
        row.addView(content, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return row;
    }

    private static final class MenuArrow extends android.graphics.drawable.Drawable {
        private final android.graphics.Paint paint = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
        private final boolean left;
        private final float density;
        MenuArrow(int color, boolean left, float density) {
            paint.setColor(color);
            paint.setStyle(android.graphics.Paint.Style.STROKE);
            paint.setStrokeWidth(1.2f * density);
            this.left = left;
            this.density = density;
        }
        @Override public void draw(android.graphics.Canvas canvas) {
            android.graphics.Rect b = getBounds();
            float x = b.exactCenterX(), y = b.exactCenterY(), r = Math.min(b.width(), b.height()) * 0.4f;
            canvas.drawCircle(x, y, r, paint);
            float arm = r * 0.4f, sign = left ? -1 : 1;
            canvas.drawLine(x - sign * arm / 2, y - arm, x + sign * arm / 2, y, paint);
            canvas.drawLine(x + sign * arm / 2, y, x - sign * arm / 2, y + arm, paint);
        }
        @Override public int getIntrinsicWidth() { return (int) (24 * density); }
        @Override public int getIntrinsicHeight() { return (int) (24 * density); }
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(android.graphics.ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public android.widget.ListView getMenuListView() { return null; }
    // ---- end of generated members
}
