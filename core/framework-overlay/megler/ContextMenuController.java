package megler;

import android.content.Context;
import android.view.View;
import android.view.Window;
import android.widget.ListPopupWindow;
import android.widget.PopupMenu;

/** Builds and dispatches a context menu for one window. */
public final class ContextMenuController {
    private final Context context;
    private final Window.Callback callback;
    private MenuImpl activeMenu;
    private ListPopupWindow popup;

    public ContextMenuController(Context context, Window.Callback callback) {
        this.context = context;
        this.callback = callback;
    }

    public boolean show(View original) { return show(original, Float.NaN, Float.NaN); }

    /** x, y: where in original the menu was asked for (a long press), or NaN for the view as a whole. */
    public boolean show(View original, float x, float y) {
        close();
        MenuImpl menu = new ContextMenuBuilder(context);
        original.createContextMenu(menu);
        if (!menu.hasVisibleItems()) return false;
        activeMenu = menu;
        menu.meglerSetCloseListener(() -> { if (activeMenu == menu) close(); });
        ListPopupWindow shown = PopupMenu.meglerShowContextMenu(context, original, menu,
                item -> callback != null && callback.onMenuItemSelected(Window.FEATURE_CONTEXT_MENU, item),
                () -> {
                    menu.meglerSetCloseListener(null);
                    if (activeMenu == menu) { activeMenu = null; popup = null; }
                    if (callback != null) callback.onPanelClosed(Window.FEATURE_CONTEXT_MENU, menu);
                }, x, y);
        if (activeMenu == menu) {
            popup = shown;
            if (shown == null || !shown.isShowing()) {
                activeMenu = null;
                popup = null;
                menu.meglerSetCloseListener(null);
                return false;
            }
        }
        return shown != null && shown.isShowing();
    }

    public void close() {
        if (popup != null) popup.dismiss();
    }

    private static final class ContextMenuBuilder extends MenuImpl {
        ContextMenuBuilder(Context context) { super(context); }
    }
}
