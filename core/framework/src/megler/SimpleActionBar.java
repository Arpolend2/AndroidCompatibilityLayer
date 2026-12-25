package megler;

import android.app.ActionBar;
import android.app.Activity;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.app.FragmentTransaction;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.ArrayList;

/**
 * The platform action bar a plain Activity gets from its theme: a title bar (megler.DecorView's), its menu shown as actions when
 * there is room. Or the action bar of a Toolbar of the app's own, which Activity.setActionBar makes it (Android's
 * ToolbarActionBar): the activity's title on the toolbar as its display options say, its navigation button the up indicator.
 */
public final class SimpleActionBar extends ActionBar {
    private final Activity mActivity;
    private final DecorView mDecor;
    private final android.widget.Toolbar mToolbar;
    private CharSequence mTitle, mSubtitle;
    private int mOptions = DISPLAY_SHOW_TITLE | DISPLAY_SHOW_HOME;
    private View mCustom;
    private boolean mShowing = true;
    private final ArrayList<OnMenuVisibilityListener> mMenuListeners = new ArrayList<>();
    private Drawable mNavIcon, mDefaultNavIcon;
    private boolean mTitleSet;
    public SimpleActionBar(Activity a, DecorView d) {
        this(a, d, null);
    }
    public SimpleActionBar(Activity a, DecorView d, android.widget.Toolbar toolbar) {
        mActivity = a; mDecor = toolbar == null ? d : null;
        mToolbar = toolbar;
        mTitle = toolbar == null ? a.getTitle() : toolbar.getTitle();
        if (toolbar != null) {
            mTitleSet = mTitle != null;
            mNavIcon = toolbar.getNavigationIcon();
            int[] attrs = { android.R.attr.homeAsUpIndicator };
            android.content.res.TypedArray style = toolbar.getContext().obtainStyledAttributes(null, attrs, android.R.attr.actionBarStyle, 0);
            try { mDefaultNavIcon = style.getDrawable(0); } finally { style.recycle(); }
            if (mNavIcon != null) mOptions |= DISPLAY_HOME_AS_UP;
            toolbar.setNavigationOnClickListener(v -> mActivity.onMenuItemSelected(android.view.Window.FEATURE_OPTIONS_PANEL, new megler.MenuImpl(mActivity).add(0, android.R.id.home, 0, "")));
            if (!mTitleSet) setWindowTitle(a.getTitle());
        }
        android.widget.Toolbar tb = bar();
        if (tb != null) {
            tb.setLayoutDirection(a.getResources().getConfiguration().getLayoutDirection());
            tb.meglerApplyAuroraActionBarStyle();
            tb.meglerSetMenuLifecycle(
                () -> mActivity.onPreparePanel(android.view.Window.FEATURE_OPTIONS_PANEL, null, tb.getMenu())
                        && tb.getMenu().hasVisibleItems()
                        && mActivity.onMenuOpened(android.view.Window.FEATURE_OPTIONS_PANEL, tb.getMenu()),
                () -> dispatchMenuVisibilityChanged(true),
                () -> {
                    mActivity.onPanelClosed(android.view.Window.FEATURE_OPTIONS_PANEL, tb.getMenu());
                    dispatchMenuVisibilityChanged(false);
                });
        }
        // the options menu, made once the activity's onCreate is done (as the platform makes its panel menu)
        (toolbar != null ? toolbar : d).post(this::invalidateOptionsMenu);
    }
    private android.widget.Toolbar bar() { View v = mToolbar != null ? mToolbar : mDecor.actionBarView(); return v instanceof android.widget.Toolbar ? (android.widget.Toolbar) v : null; }
    /** The activity's title (Activity.onTitleChanged): the toolbar's, unless the app gave it one of its own. */
    @Override public void setWindowTitle(CharSequence t) {
        if (mToolbar == null || mTitleSet) return;
        mTitle = t;
        updateTitle();
    }
    private void updateTitle() {
        boolean show = (mOptions & DISPLAY_SHOW_TITLE) != 0;
        mToolbar.setTitle(show ? mTitle : null);
        mToolbar.setSubtitle(show ? mSubtitle : null);
    }
    /** The activity's options menu on the bar: actions where there is room, the rest in the overflow; picks go to onMenuItemSelected. */
    @Override public boolean invalidateOptionsMenu() {
        android.widget.Toolbar tb = bar();
        if (tb == null) return false;
        android.view.Menu m = tb.getMenu();
        m.clear();
        boolean show = mActivity.onCreatePanelMenu(android.view.Window.FEATURE_OPTIONS_PANEL, m) && mActivity.onPreparePanel(android.view.Window.FEATURE_OPTIONS_PANEL, null, m);
        if (!show) m.clear();
        tb.setOnMenuItemClickListener(item -> mActivity.onMenuItemSelected(android.view.Window.FEATURE_OPTIONS_PANEL, item));
        tb.meglerMenuChanged();
        return true;
    }
    private Drawable mUpIndicator;
    private void updateHome() {
        android.widget.Toolbar tb = bar();
        if (tb == null) return;
        if (mToolbar != null) {
            Drawable up = mUpIndicator != null ? mUpIndicator : mNavIcon != null ? mNavIcon : mDefaultNavIcon;
            tb.setNavigationIcon((mOptions & DISPLAY_HOME_AS_UP) == 0 ? null : up != null ? up : new UpArrow(tb.getTitleTextColorMegler(), tb));
            return;
        }
        if ((mOptions & DISPLAY_HOME_AS_UP) != 0) {
            tb.setNavigationIcon(mUpIndicator != null ? mUpIndicator : new UpArrow(tb.getTitleTextColorMegler(), tb));
            tb.setNavigationContentDescription(tb.getResources().getText(megler.IR.string.action_bar_up_description, "Navigate up"));
            tb.setNavigationOnClickListener(v -> mActivity.onMenuItemSelected(android.view.Window.FEATURE_OPTIONS_PANEL, new megler.MenuImpl(mActivity).add(0, android.R.id.home, 0, "")));
        } else tb.setNavigationIcon((Drawable) null);
    }
    @Override public void setHomeAsUpIndicator(Drawable d) { mUpIndicator = d; updateHome(); }
    @Override public void setHomeAsUpIndicator(int r) { mUpIndicator = r != 0 ? mActivity.getDrawable(r) : null; updateHome(); }
    /** The platform's up arrow, drawn: a shaft and a head pointing left, in the title's color. */
    private static final class UpArrow extends Drawable {
        private final android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
        private final View mView;
        UpArrow(int color, View view) { mView = view; p.setColor(color); p.setStyle(android.graphics.Paint.Style.STROKE); p.setStrokeWidth(2 * Native.density()); p.setStrokeCap(android.graphics.Paint.Cap.ROUND); }
        @Override public void draw(android.graphics.Canvas c) {
            android.graphics.Rect b = getBounds(); float d = Native.density(), cx = b.exactCenterX(), cy = b.exactCenterY(), r = 8 * d;
            float direction = mView.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL ? 1 : -1;
            c.drawLine(cx - r, cy, cx + r, cy, p);
            c.drawLine(cx + direction * r, cy, cx + direction * (r - 6 * d), cy - 6 * d, p);
            c.drawLine(cx + direction * r, cy, cx + direction * (r - 6 * d), cy + 6 * d, p);
        }
        @Override public int getIntrinsicWidth() { return (int) (24 * Native.density()); }
        @Override public int getIntrinsicHeight() { return (int) (24 * Native.density()); }
        @Override public void setAlpha(int a) { p.setAlpha(a); }
        @Override public void setColorFilter(android.graphics.ColorFilter f) { p.setColorFilter(f); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }
    public void setCustomView(View v) { mCustom = v; } public void setCustomView(View v, LayoutParams p) { mCustom = v; } public void setCustomView(int r) { mCustom = android.view.LayoutInflater.from(mActivity).inflate(r, null); }
    public void setIcon(int r) {} public void setIcon(Drawable d) {} public void setLogo(int r) {} public void setLogo(Drawable d) {}
    public void setDisplayOptions(int o) { setDisplayOptions(o, -1); }
    public void setDisplayOptions(int o, int mask) {
        int was = mOptions;
        mOptions = (mOptions & ~mask) | (o & mask);
        updateHome();
        if (mToolbar != null && ((was ^ mOptions) & DISPLAY_SHOW_TITLE) != 0) updateTitle();
    }
    public void setDisplayUseLogoEnabled(boolean e) {} public void setDisplayShowHomeEnabled(boolean e) {} public void setDisplayHomeAsUpEnabled(boolean e) { setDisplayOptions(e ? DISPLAY_HOME_AS_UP : 0, DISPLAY_HOME_AS_UP); }
    public void setDisplayShowTitleEnabled(boolean e) {
        if (mToolbar != null) setDisplayOptions(e ? DISPLAY_SHOW_TITLE : 0, DISPLAY_SHOW_TITLE);
        else if (bar() != null) bar().setTitle(e ? mTitle : "");
    }
    public void setDisplayShowCustomEnabled(boolean e) {}
    public void setBackgroundDrawable(Drawable d) { View v = bar(); if (v != null) v.setBackground(d); }
    public View getCustomView() { return mCustom; }
    public CharSequence getTitle() { return mTitle; } public CharSequence getSubtitle() { return mSubtitle; }
    public void setTitle(CharSequence t) {
        mTitle = t;
        if (mToolbar != null) { mTitleSet = true; updateTitle(); }
        else if (bar() != null) bar().setTitle(t);
    }
    public void setTitle(int r) { setTitle(mActivity.getText(r)); }
    public void setSubtitle(CharSequence s) {
        mSubtitle = s;
        android.widget.Toolbar tb = bar();
        if (tb != null && (mToolbar == null || (mOptions & DISPLAY_SHOW_TITLE) != 0)) tb.setSubtitle(s);
    }
    public void setSubtitle(int r) { setSubtitle(mActivity.getText(r)); }
    public int getDisplayOptions() { return mOptions; }
    public int getHeight() { View v = bar(); return v == null ? 0 : v.getHeight(); }
    public void show() { mShowing = true; if (bar() != null) bar().setVisibility(View.VISIBLE); } public void hide() { if (bar() != null) { bar().hideOverflowMenu(); bar().setVisibility(View.GONE); } mShowing = false; }
    public boolean isShowing() { return mShowing; }
    @Override public void onConfigurationChanged(android.content.res.Configuration config) {
        android.widget.Toolbar tb = bar();
        if (tb != null) tb.setLayoutDirection(config.getLayoutDirection());
    }
    @Override public boolean openOptionsMenu() { return bar() != null && bar().showOverflowMenu(); }
    @Override public boolean closeOptionsMenu() { return bar() != null && bar().hideOverflowMenu(); }
    public void addOnMenuVisibilityListener(OnMenuVisibilityListener l) { if (l != null && !mMenuListeners.contains(l)) mMenuListeners.add(l); }
    public void removeOnMenuVisibilityListener(OnMenuVisibilityListener l) { mMenuListeners.remove(l); }
    @Override public void dispatchMenuVisibilityChanged(boolean visible) {
        for (OnMenuVisibilityListener listener : new ArrayList<>(mMenuListeners)) listener.onMenuVisibilityChanged(visible);
    }
    public android.content.Context getThemedContext() { return mToolbar != null ? mToolbar.getContext() : mActivity; }

    /* ---- navigation tabs (NAVIGATION_MODE_TABS): a row under the bar; selecting one runs the app's TabListener with a transaction
       on the activity's fragments, committed after, as the platform's does */
    private int mNavMode = NAVIGATION_MODE_STANDARD;
    private final ArrayList<TabImpl> mTabs = new ArrayList<>();
    private TabImpl mSelected;
    private LinearLayout mStrip;
    @Override public void setNavigationMode(int m) { mNavMode = m; updateStrip(); }
    @Override public int getNavigationMode() { return mNavMode; }
    @Override public Tab newTab() { return new TabImpl(); }
    @Override public void addTab(Tab t) { addTab(t, mTabs.size(), mTabs.isEmpty()); }
    @Override public void addTab(Tab t, boolean s) { addTab(t, mTabs.size(), s); }
    @Override public void addTab(Tab t, int p) { addTab(t, p, mTabs.isEmpty()); }
    @Override public void addTab(Tab t, int p, boolean s) {
        TabImpl ti = (TabImpl) t;
        mTabs.add(p, ti);
        updateStrip();
        if (s) selectTab(ti);
    }
    @Override public void removeTab(Tab t) { mTabs.remove(t); if (mSelected == t) mSelected = null; updateStrip(); }
    @Override public void removeTabAt(int p) { removeTab(mTabs.get(p)); }
    @Override public void removeAllTabs() { mTabs.clear(); mSelected = null; updateStrip(); }
    @Override public Tab getSelectedTab() { return mSelected; }
    @Override public Tab getTabAt(int i) { return mTabs.get(i); }
    @Override public int getTabCount() { return mTabs.size(); }
    @Override public int getSelectedNavigationIndex() { return mNavMode == NAVIGATION_MODE_TABS && mSelected != null ? mTabs.indexOf(mSelected) : -1; }
    @Override public int getNavigationItemCount() { return mNavMode == NAVIGATION_MODE_TABS ? mTabs.size() : 0; }
    @Override public void setSelectedNavigationItem(int p) { if (mNavMode == NAVIGATION_MODE_TABS && p >= 0 && p < mTabs.size()) selectTab(mTabs.get(p)); }
    @Override public void selectTab(Tab t) {
        TabImpl ti = (TabImpl) t;
        FragmentTransaction ft = mActivity.getFragmentManager().beginTransaction();
        if (mSelected == ti) { if (ti.listener != null) ti.listener.onTabReselected(ti, ft); }
        else {
            if (mSelected != null && mSelected.listener != null) mSelected.listener.onTabUnselected(mSelected, ft);
            mSelected = ti;
            if (ti != null && ti.listener != null) ti.listener.onTabSelected(ti, ft);
        }
        ft.commit();
        updateStrip();
    }
    private void updateStrip() {
        if (mDecor == null) return;                            /* (a toolbar of the app's own has no tabs, as on Android) */
        if (mNavMode != NAVIGATION_MODE_TABS || mTabs.isEmpty()) { mDecor.setTabStrip(null); return; }
        if (mStrip == null) {
            mStrip = new LinearLayout(mActivity);
            mStrip.setOrientation(LinearLayout.HORIZONTAL);
            View bar = mDecor.actionBarView();
            if (bar != null && bar.getBackground() != null) mStrip.setBackground(bar.getBackground().getConstantState() != null ? bar.getBackground().getConstantState().newDrawable() : null);
            else mStrip.setBackgroundColor(0xFF212121);
        }
        mStrip.removeAllViews();
        for (TabImpl t : mTabs) {
            View v = t.custom;
            if (v == null) {
                TextView tv = new TextView(mActivity);
                tv.setText(t.text != null ? t.text.toString().toUpperCase(java.util.Locale.getDefault()) : "");
                tv.setGravity(android.view.Gravity.CENTER);
                tv.setTextColor(t == mSelected ? 0xFFFFFFFF : 0xB3FFFFFF);
                tv.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 14);
                v = tv;
            }
            final TabImpl tab = t;
            v.setOnClickListener(x -> selectTab(tab));
            if (v.getParent() instanceof android.view.ViewGroup) ((android.view.ViewGroup) v.getParent()).removeView(v);
            mStrip.addView(v, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f));
        }
        mDecor.setTabStrip(mStrip);
    }
    private final class TabImpl extends Tab {
        CharSequence text, desc; Drawable icon; View custom; Object tag; TabListener listener;
        public int getPosition() { return mTabs.indexOf(this); }
        public Drawable getIcon() { return icon; }
        public CharSequence getText() { return text; }
        public Tab setIcon(Drawable d) { icon = d; return this; }
        public Tab setIcon(int r) { icon = mActivity.getDrawable(r); return this; }
        public Tab setText(CharSequence t) { text = t; if (mStrip != null) updateStrip(); return this; }
        public Tab setText(int r) { return setText(mActivity.getText(r)); }
        public Tab setCustomView(View v) { custom = v; return this; }
        public Tab setCustomView(int r) { custom = android.view.LayoutInflater.from(mActivity).inflate(r, null); return this; }
        public View getCustomView() { return custom; }
        public Tab setTag(Object t) { tag = t; return this; }
        public Object getTag() { return tag; }
        public Tab setTabListener(TabListener l) { listener = l; return this; }
        public void select() { selectTab(this); }
        public Tab setContentDescription(int r) { desc = mActivity.getText(r); return this; }
        public Tab setContentDescription(CharSequence c) { desc = c; return this; }
        public CharSequence getContentDescription() { return desc; }
    }
}
