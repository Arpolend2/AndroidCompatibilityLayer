package android.widget;

import android.content.Context;
import android.graphics.Rect;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.function.Predicate;
import megler.MenuImpl;

/** A top-aligned menu inside the owning decor, keeping a drag in the original window. */
public final class AuroraPulleyMenu {
    private final ViewGroup mHost;
    private final MenuImpl mRoot;
    private final Predicate<MenuItem> mClick;
    private final Runnable mClosed;
    private final int mLeft, mTop, mRight, mBottom;
    private final ArrayList<MenuImpl> mPath = new ArrayList<>();
    private FrameLayout mOverlay;
    private LinearLayout mRows;
    private int mPullIndex = -1;

    public AuroraPulleyMenu(ViewGroup host, MenuImpl menu, Predicate<MenuItem> click, Runnable closed,
                            int left, int top, int right, int bottom) {
        mHost = host;
        mRoot = menu;
        mClick = click;
        mClosed = closed;
        mLeft = left; mTop = top; mRight = right; mBottom = bottom;
    }

    public boolean show() {
        if (isShowing() || !hasCommands(mRoot)) return false;
        Context c = mHost.getContext();
        float density = c.getResources().getDisplayMetrics().density;
        int height = menuHeight(Math.max(1, mHost.getHeight() - mTop - mBottom), density, visibleCount(mRoot));
        mRows = new LinearLayout(c);
        mRows.setOrientation(LinearLayout.VERTICAL);
        ScrollView scroll = new ScrollView(c);
        scroll.setFillViewport(false);
        scroll.addView(mRows, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        scroll.setBackground(AuroraSurfaceStyle.popup(c, ListPopupWindow.defaultBackground(c)));
        mOverlay = new FrameLayout(c);
        mOverlay.setBackgroundColor(0x44000000);
        mOverlay.setOnClickListener(v -> dismiss());
        FrameLayout.LayoutParams panel = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, height, Gravity.TOP);
        panel.setMargins(mLeft, mTop, mRight, 0);
        mOverlay.addView(scroll, panel);
        mPath.add(mRoot);
        refresh();
        mHost.addView(mOverlay, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        android.util.Log.i("AuroraStyle", "ACL aurora-menu: opened");
        return true;
    }

    public boolean isShowing() { return mOverlay != null && mOverlay.getParent() == mHost; }
    public void dismiss() {
        if (!isShowing()) return;
        FrameLayout overlay = mOverlay;
        mOverlay = null;
        mHost.removeView(overlay);
        mPath.clear();
        mRows = null;
        mPullIndex = -1;
        android.util.Log.i("AuroraStyle", "ACL aurora-menu: closed");
        if (mClosed != null) mClosed.run();
    }

    public void updatePull(float distance) {
        if (mRows == null) return;
        float density = mHost.getResources().getDisplayMetrics().density;
        int index = distance >= 92 * density ? (int) ((distance - 92 * density) / (52 * density)) : -1;
        if (index >= mRows.getChildCount()) index = mRows.getChildCount() - 1;
        if (index == mPullIndex) return;
        if (mPullIndex >= 0 && mPullIndex < mRows.getChildCount()) mRows.getChildAt(mPullIndex).setBackground(null);
        mPullIndex = index;
        if (index >= 0) {
            View selected = mRows.getChildAt(index);
            selected.setBackgroundColor(0x330063b1);
            if (selected.getHeight() > 0) selected.requestRectangleOnScreen(
                    new Rect(0, 0, selected.getWidth(), selected.getHeight()), true);
        }
    }

    public void finishPull(boolean canceled) {
        if (mRows == null) return;
        View selected = mPullIndex >= 0 && mPullIndex < mRows.getChildCount() ? mRows.getChildAt(mPullIndex) : null;
        if (selected != null) selected.setBackground(null);
        mPullIndex = -1;
        if (canceled) dismiss();
        else if (selected != null && selected.isEnabled()) selected.performClick();
    }

    private static boolean hasCommands(MenuImpl menu) {
        for (int i = 0; i < menu.size(); i++) {
            MenuItem item = menu.getItem(i);
            if (item.isVisible()) return true;
        }
        return false;
    }

    private static int visibleCount(MenuImpl menu) {
        int count = 0;
        for (int i = 0; i < menu.size(); i++) if (menu.getItem(i).isVisible()) count++;
        return count;
    }

    static int menuHeight(int available, float density, int count) {
        int limit = Math.max(1, Math.min(available * 2 / 3, (int) (400 * density)));
        return Math.max(1, Math.min(limit, (int) ((count + 1) * 52 * density)));
    }

    public void refresh() {
        if (mRows == null || mPath.isEmpty()) return;
        mPullIndex = -1;
        for (int depth = 1; depth < mPath.size(); depth++) {
            MenuImpl previous = mPath.get(depth - 1);
            MenuItem parent = mPath.get(depth).getItem();
            boolean present = false;
            for (int i = 0; i < previous.size(); i++) if (previous.getItem(i) == parent && parent.isVisible()) present = true;
            if (!present) {
                while (mPath.size() > depth) mPath.remove(mPath.size() - 1);
                break;
            }
        }
        Context c = mHost.getContext();
        float d = c.getResources().getDisplayMetrics().density;
        mRows.removeAllViews();
        if (mPath.size() > 1) {
            MenuItem parent = mPath.get(mPath.size() - 1).getItem();
            CharSequence title = parent != null ? parent.getTitle() : "";
            String arrow = mHost.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL ? "\u203a " : "\u2039 ";
            TextView back = label(c, arrow + title, d);
            back.setLayoutDirection(mHost.getLayoutDirection());
            back.setContentDescription(c.getResources().getText(megler.IR.string.action_bar_up_description, "Navigate up"));
            back.setOnClickListener(v -> { mPath.remove(mPath.size() - 1); refresh(); });
            mRows.addView(back);
        }
        MenuImpl menu = mPath.get(mPath.size() - 1);
        for (int i = 0; i < menu.size(); i++) {
            final MenuItem item = menu.getItem(i);
            if (!item.isVisible()) continue;
            LinearLayout row = new LinearLayout(c);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setLayoutDirection(mHost.getLayoutDirection());
            row.setMinimumHeight((int) (52 * d));
            row.setPadding((int) (20 * d), 0, (int) (20 * d), 0);
            row.setEnabled(item.isEnabled());
            CharSequence description = item.getContentDescription();
            if (description != null) row.setContentDescription(description);
            TextView title = label(c, item.getTitle(), d);
            title.setLayoutDirection(mHost.getLayoutDirection());
            title.setEnabled(item.isEnabled());
            if (!item.isEnabled()) title.setAlpha(0.38f);
            CheckBox check = null;
            if (item.isCheckable()) {
                check = new CheckBox(c);
                check.setChecked(item.isChecked());
                check.setEnabled(item.isEnabled());
                check.setClickable(false);
                check.setFocusable(false);
            }
            if (check != null && mHost.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) row.addView(check);
            row.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            if (check != null && mHost.getLayoutDirection() != View.LAYOUT_DIRECTION_RTL) row.addView(check);
            row.setOnClickListener(v -> {
                if (!item.isVisible() || !item.isEnabled()) return;
                if (item.hasSubMenu()) {
                    mPath.add((MenuImpl) item.getSubMenu());
                    refresh();
                } else {
                    dismiss();
                    if (!mClick.test(item)) ((MenuImpl.Item) item).meglerInvoke();
                    android.util.Log.i("AuroraStyle", "ACL aurora-menu: command selected");
                }
            });
            mRows.addView(row, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        }
    }

    private static TextView label(Context c, CharSequence text, float density) {
        TextView view = new TextView(c);
        view.setText(text);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        boolean dark = (c.getResources().getConfiguration().uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK)
                == android.content.res.Configuration.UI_MODE_NIGHT_YES;
        view.setTextColor(dark ? 0xffffffff : 0xff101521);
        view.setMinimumHeight((int) (52 * density));
        view.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        return view;
    }
}
