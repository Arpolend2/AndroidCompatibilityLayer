// Overlay of core/framework/src/android/widget/Toolbar.java: keeps Aurora app-bar behavior
// alongside the upstream navigation, themed title color and touch fixes.
package android.widget;

import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.util.TypedValue;
import android.view.*;
import java.util.ArrayList;

/**
 * An app bar: navigation button, logo, title and subtitle, the app's own children, then the menu's action items and an overflow
 * button whose popup lists the rest.
 */
public class Toolbar extends ViewGroup {
    public interface OnMenuItemClickListener { boolean onMenuItemClick(MenuItem item); }
    public static class LayoutParams extends android.app.ActionBar.LayoutParams {
        public LayoutParams(Context c, AttributeSet a) { super(c, a); }
        public LayoutParams(int w, int h) { super(w, h); gravity = Gravity.CENTER_VERTICAL | Gravity.START; }
        public LayoutParams(int w, int h, int g) { super(w, h); gravity = g; }
        public LayoutParams(int g) { this(WRAP_CONTENT, MATCH_PARENT, g); }
        public LayoutParams(LayoutParams s) { super(s); }
        public LayoutParams(android.app.ActionBar.LayoutParams s) { super(s); }
        public LayoutParams(ViewGroup.MarginLayoutParams s) { super(s); }
        public LayoutParams(ViewGroup.LayoutParams s) { super(s); }
    }
    private ImageButton mNavButton;
    private ImageView mLogoView;
    private TextView mTitleTextView, mSubtitleTextView;
    private CharSequence mTitleText, mSubtitleText;
    private int mTitleTextColor = 0, mSubtitleTextColor = 0, mTitleAppearance, mSubtitleAppearance, mContentInsetStart, mContentInsetEnd, mTitleMargin;
    private boolean mTitleColorSet, mSubtitleColorSet, mAuroraBarStyle;
    private final LinearLayout mMenuView;
    private ImageButton mOverflow;
    private megler.MenuImpl mMenu;
    private OnMenuItemClickListener mOnMenuItemClickListener;
    private Drawable mOverflowIcon;
    private int mPopupTheme;
    private ListPopupWindow mOverflowPopup;
    private megler.MenuImpl mOverflowMenu;
    private final ArrayList<MenuItem> mOverflowItems = new ArrayList<>();
    private java.util.function.BooleanSupplier mPrepareMenu;
    private Runnable mMenuOpened, mMenuClosed;
    private boolean mMenuUpdatePosted;
    private View mGestureAction;
    private int mNativeAppBarRequest, mNativeAppBarRevision;
    private boolean mNativeAppBarReady, mNativeAppBarOwnerStopped;
    private long mNativeAppBarRetryAt;
    private String mNativeAppBarModel;
    private final ArrayList<View> mNativeAppBarButtons = new ArrayList<>();
    private final java.util.IdentityHashMap<View, megler.NativeUiIcon.Cache> mNativeAppBarIcons = new java.util.IdentityHashMap<>();
    private final ViewTreeObserver.OnPreDrawListener mNativeAppBarPreDraw = () -> {
        meglerSyncNativeAppBar();
        return true;
    };
    private final ArrayList<View> mTemp = new ArrayList<>();
    private final float mD;
    public Toolbar(Context c) { this(c, null); }
    public Toolbar(Context c, AttributeSet a) { this(c, a, android.R.attr.toolbarStyle); }
    public Toolbar(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public Toolbar(Context c, AttributeSet attrs, int s, int r) {
        super(c, attrs, s, r);
        mD = c.getResources().getDisplayMetrics().density;
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.Toolbar, s, r);
        mTitleAppearance = a.getResourceId(megler.S.Toolbar_titleTextAppearance, 0);
        mSubtitleAppearance = a.getResourceId(megler.S.Toolbar_subtitleTextAppearance, 0);
        mContentInsetStart = a.getDimensionPixelOffset(megler.S.Toolbar_contentInsetStart, (int) (16 * mD));
        mContentInsetEnd = a.getDimensionPixelOffset(megler.S.Toolbar_contentInsetEnd, 0);
        mTitleMargin = a.getDimensionPixelOffset(megler.S.Toolbar_titleMargin, 0);
        mPopupTheme = a.getResourceId(megler.S.Toolbar_popupTheme, 0);
        CharSequence title = a.getText(megler.S.Toolbar_title);
        CharSequence subtitle = a.getText(megler.S.Toolbar_subtitle);
        if (a.hasValue(megler.S.Toolbar_titleTextColor)) { mTitleTextColor = a.getColor(megler.S.Toolbar_titleTextColor, 0xFFFFFFFF); mTitleColorSet = true; }
        if (a.hasValue(megler.S.Toolbar_subtitleTextColor)) { mSubtitleTextColor = a.getColor(megler.S.Toolbar_subtitleTextColor, 0xFFFFFFFF); mSubtitleColorSet = true; }
        Drawable nav = null, logo = null;
        try { nav = a.getDrawable(megler.S.Toolbar_navigationIcon); } catch (RuntimeException e) {}
        try { logo = a.getDrawable(megler.S.Toolbar_logo); } catch (RuntimeException e) {}
        CharSequence navDesc = a.getText(megler.S.Toolbar_navigationContentDescription);
        a.recycle();
        mMenuView = new LinearLayout(c);
        mMenuView.setOrientation(LinearLayout.HORIZONTAL);
        mMenuView.setGravity(Gravity.CENTER_VERTICAL);
        addSystemView(mMenuView);
        if (title != null && title.length() > 0) setTitle(title);
        if (subtitle != null && subtitle.length() > 0) setSubtitle(subtitle);
        if (nav != null) setNavigationIcon(nav);
        if (navDesc != null) setNavigationContentDescription(navDesc);
        if (logo != null) setLogo(logo);
        if (getMinimumHeight() == 0) setMinimumHeight(actionBarSize());
    }
    private int actionBarSize() { TypedValue v = new TypedValue(); return getContext().getTheme().resolveAttribute(android.R.attr.actionBarSize, v, true) ? TypedValue.complexToDimensionPixelSize(v.data, getResources().getDisplayMetrics()) : (int) (56 * mD); }
    private void addSystemView(View v) { LayoutParams lp = new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT); lp.gravity = Gravity.CENTER_VERTICAL; v.setTag(megler.IR.id.action_bar, "system"); addView(v, lp); }
    private boolean isSystem(View v) { return "system".equals(v.getTag(megler.IR.id.action_bar)); }
    private int foreground() {
        TypedValue v = new TypedValue();
        if (getContext().getTheme().resolveAttribute(android.R.attr.textColorPrimary, v, true)) {
            if (v.type >= TypedValue.TYPE_FIRST_COLOR_INT && v.type <= TypedValue.TYPE_LAST_COLOR_INT) return v.data;
            if (v.resourceId != 0) { try { return getResources().loadColorStateList(v, v.resourceId, getContext().getTheme()).getDefaultColor(); } catch (Exception e) {} }
        }
        Drawable bg = getBackground();
        if (bg instanceof android.graphics.drawable.ColorDrawable) return android.graphics.Color.luminance(((android.graphics.drawable.ColorDrawable) bg).getColor()) > 0.5f ? 0xDE000000 : 0xFFFFFFFF;
        return 0xDE000000;
    }
    public void setPopupTheme(int r) { mPopupTheme = r; } public int getPopupTheme() { return mPopupTheme; }
    public void setTitleMargin(int s, int t, int e, int b) { mTitleMargin = s; requestLayout(); }
    public int getTitleMarginStart() { return mTitleMargin; } public void setTitleMarginStart(int m) { mTitleMargin = m; requestLayout(); }
    public int getTitleMarginTop() { return 0; } public void setTitleMarginTop(int m) {} public int getTitleMarginEnd() { return mTitleMargin; } public void setTitleMarginEnd(int m) {} public int getTitleMarginBottom() { return 0; } public void setTitleMarginBottom(int m) {}
    public void setLogo(int r) { setLogo(getContext().getDrawable(r)); }
    public void setLogo(Drawable d) {
        if (d != null) { if (mLogoView == null) { mLogoView = new ImageView(getContext()); mLogoView.setScaleType(ImageView.ScaleType.CENTER_INSIDE); addSystemView(mLogoView); } mLogoView.setImageDrawable(d); mLogoView.setVisibility(VISIBLE); }
        else if (mLogoView != null) mLogoView.setVisibility(GONE);
    }
    public Drawable getLogo() { return mLogoView != null ? mLogoView.getDrawable() : null; }
    public void setLogoDescription(int r) {} public void setLogoDescription(CharSequence d) {} public CharSequence getLogoDescription() { return null; }
    public CharSequence getTitle() { return mTitleText; }
    public View meglerTitleView() { return mTitleTextView; }
    public void setTitle(int r) { setTitle(getContext().getText(r)); }
    public void setTitle(CharSequence t) {
        if (t != null && t.length() > 0) {
            if (mTitleTextView == null) {
                mTitleTextView = new TextView(getContext());
                mTitleTextView.setSingleLine(); mTitleTextView.setEllipsize(android.text.TextUtils.TruncateAt.END);
                if (mTitleAppearance != 0) mTitleTextView.setTextAppearance(mTitleAppearance);
                else { mTitleTextView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20); mTitleTextView.setTypeface(android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL)); }
                mTitleTextView.setTextColor(mTitleColorSet ? mTitleTextColor : foreground());
                addSystemView(mTitleTextView);
            }
            mTitleTextView.setVisibility(VISIBLE);
        } else if (mTitleTextView != null) mTitleTextView.setVisibility(GONE);
        if (mTitleTextView != null) mTitleTextView.setText(t);
        mTitleText = t;
    }
    public CharSequence getSubtitle() { return mSubtitleText; }
    public void setSubtitle(int r) { setSubtitle(getContext().getText(r)); }
    public void setSubtitle(CharSequence t) {
        if (t != null && t.length() > 0) {
            if (mSubtitleTextView == null) {
                mSubtitleTextView = new TextView(getContext());
                mSubtitleTextView.setSingleLine(); mSubtitleTextView.setEllipsize(android.text.TextUtils.TruncateAt.END);
                if (mSubtitleAppearance != 0) mSubtitleTextView.setTextAppearance(mSubtitleAppearance); else mSubtitleTextView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
                int fg = foreground();
                mSubtitleTextView.setTextColor(mSubtitleColorSet ? mSubtitleTextColor : (fg & 0x00FFFFFF) | 0xB3000000);
                addSystemView(mSubtitleTextView);
            }
            mSubtitleTextView.setVisibility(VISIBLE);
        } else if (mSubtitleTextView != null) mSubtitleTextView.setVisibility(GONE);
        if (mSubtitleTextView != null) mSubtitleTextView.setText(t);
        mSubtitleText = t;
    }
    public void setTitleTextAppearance(Context c, int r) { mTitleAppearance = r; if (mTitleTextView != null) mTitleTextView.setTextAppearance(r); }
    public void setSubtitleTextAppearance(Context c, int r) { mSubtitleAppearance = r; if (mSubtitleTextView != null) mSubtitleTextView.setTextAppearance(r); }
    public void setTitleTextColor(int c) { mTitleTextColor = c; mTitleColorSet = true; if (mTitleTextView != null) mTitleTextView.setTextColor(c); }
    /** Megler: the title's color, for icons drawn to match it (the decor action bar's up arrow). */
    public int getTitleTextColorMegler() { return mTitleColorSet ? mTitleTextColor : foreground(); }
    /** Mark the platform-owned action bar for native routing without overriding its app theme. */
    public void meglerApplyAuroraActionBarStyle() {
        mAuroraBarStyle = true;
    }
    public void setTitleTextColor(ColorStateList c) { setTitleTextColor(c.getDefaultColor()); }
    public void setSubtitleTextColor(int c) { mSubtitleTextColor = c; mSubtitleColorSet = true; if (mSubtitleTextView != null) mSubtitleTextView.setTextColor(c); }
    public void setSubtitleTextColor(ColorStateList c) { setSubtitleTextColor(c.getDefaultColor()); }
    public CharSequence getNavigationContentDescription() { return mNavButton != null ? mNavButton.getContentDescription() : null; }
    public void setNavigationContentDescription(int r) { setNavigationContentDescription(r != 0 ? getContext().getText(r) : null); }
    public void setNavigationContentDescription(CharSequence d) { ensureNavButton(); mNavButton.setContentDescription(d); }
    public void setNavigationIcon(int r) { setNavigationIcon(getContext().getDrawable(r)); }
    public void setNavigationIcon(Drawable d) {
        if (d != null) { ensureNavButton(); mNavButton.setVisibility(VISIBLE); }
        else if (mNavButton != null) mNavButton.setVisibility(GONE);
        if (mNavButton != null) mNavButton.setImageDrawable(d);
    }
    public Drawable getNavigationIcon() { return mNavButton != null ? mNavButton.getDrawable() : null; }
    public void setNavigationOnClickListener(OnClickListener l) { ensureNavButton(); mNavButton.setOnClickListener(l); }
    public View getNavigationViewMegler() { return mNavButton; }
    public View getNavigationView() { return mNavButton; }
    private ImageButton iconButton() {
        ImageButton b = new ImageButton(getContext(), null, 0);
        b.setScaleType(ImageView.ScaleType.CENTER);
        TypedValue v = new TypedValue();
        b.setBackground(null);
        try { if (getContext().getTheme().resolveAttribute(android.R.attr.selectableItemBackgroundBorderless, v, true) && v.resourceId != 0) b.setBackground(getContext().getDrawable(v.resourceId)); } catch (RuntimeException e) {}
        b.setMinimumWidth((int) (48 * mD)); b.setMinimumHeight((int) (48 * mD));
        b.setColorFilter(foreground(), android.graphics.PorterDuff.Mode.SRC_IN);
        return b;
    }
    private void ensureNavButton() { if (mNavButton == null) { mNavButton = iconButton(); mNavButton.clearColorFilter(); mNavButton.setVisibility(GONE); addSystemView(mNavButton); } }
    public Menu getMenu() {
        if (mMenu == null) {
            mMenu = new megler.MenuImpl(getContext());
            mMenu.meglerSetChangedListener(() -> {
                if (mMenuUpdatePosted) return;
                mMenuUpdatePosted = true;
                post(() -> {
                    mMenuUpdatePosted = false;
                    meglerMenuChanged();
                });
            });
        }
        return mMenu;
    }
    public void setOverflowIcon(Drawable d) { mOverflowIcon = d; if (mOverflow != null) mOverflow.setImageDrawable(d); }
    public Drawable getOverflowIcon() { return mOverflowIcon; }
    public void inflateMenu(int r) { new MenuInflater(getContext()).inflate(r, getMenu()); meglerMenuChanged(); }
    public void setOnMenuItemClickListener(OnMenuItemClickListener l) { mOnMenuItemClickListener = l; }
    public boolean showOverflowMenu() { return showOverflow(); }
    public boolean isOverflowMenuShowing() { return mOverflowPopup != null && mOverflowPopup.isShowing(); }
    public boolean hideOverflowMenu() { if (!isOverflowMenuShowing()) return false; mOverflowPopup.dismiss(); return true; }
    public void dismissPopupMenus() { hideOverflowMenu(); }
    public boolean hasExpandedActionView() { return false; }
    public void collapseActionView() {}
    public void setContentInsetsRelative(int s, int e) { mContentInsetStart = s; mContentInsetEnd = e; requestLayout(); }
    public int getContentInsetStart() { return mContentInsetStart; } public int getContentInsetEnd() { return mContentInsetEnd; }
    public void setContentInsetsAbsolute(int l, int r) { setContentInsetsRelative(l, r); }
    public int getContentInsetLeft() { return mContentInsetStart; } public int getContentInsetRight() { return mContentInsetEnd; }
    public int getContentInsetStartWithNavigation() { return mContentInsetStart; } public void setContentInsetStartWithNavigation(int i) {}
    public int getContentInsetEndWithActions() { return mContentInsetEnd; } public void setContentInsetEndWithActions(int i) {}
    public int getCurrentContentInsetStart() { return mContentInsetStart; } public int getCurrentContentInsetEnd() { return mContentInsetEnd; }
    public int getCurrentContentInsetLeft() { return mContentInsetStart; } public int getCurrentContentInsetRight() { return mContentInsetEnd; }
    public void meglerSetMenuLifecycle(java.util.function.BooleanSupplier prepare, Runnable opened, Runnable closed) {
        mPrepareMenu = prepare;
        mMenuOpened = opened;
        mMenuClosed = closed;
    }
    private boolean onItem(MenuItem it) {
        if (mOnMenuItemClickListener != null && mOnMenuItemClickListener.onMenuItemClick(it)) return true;
        return false;
    }
    /** Megler: the menu's items changed; rebuild the action buttons and the overflow. */
    public void meglerMenuChanged() {
        meglerClearGestureAction();
        ImageButton overflow = mOverflow;
        mMenuView.removeAllViews();
        mOverflow = null;
        if (mMenu == null) return;
        mOverflowItems.clear();
        int width = getWidth() > 0 ? getWidth() : megler.Native.screenWidth();
        int actions = 0, maxActions = Math.max(0, (int) ((width / mD - 160) / 96));
        for (int i = 0; i < mMenu.size(); i++) {
            final MenuItem it = mMenu.getItem(i);
            if (!it.isVisible()) continue;
            int show = ((megler.MenuImpl.Item) it).meglerShowAs();
            boolean always = (show & MenuItem.SHOW_AS_ACTION_ALWAYS) != 0, ifRoom = (show & MenuItem.SHOW_AS_ACTION_IF_ROOM) != 0;
            if ((always || (ifRoom && actions < maxActions)) && (it.getActionView() != null || it.getIcon() != null || it.getTitle() != null)) {
                actions++;
                View v;
                if (it.getActionView() != null) { v = it.getActionView(); if (v.getParent() instanceof ViewGroup) ((ViewGroup) v.getParent()).removeView(v); }
                else if (it.getIcon() != null && (show & MenuItem.SHOW_AS_ACTION_WITH_TEXT) == 0) {
                    ImageButton b = iconButton();
                    Drawable icon = it.getIcon();
                    if (icon.getConstantState() != null) icon = icon.getConstantState().newDrawable();
                    b.setImageDrawable(icon);
                    b.clearColorFilter();
                    if (it.getIconTintList() != null) b.setImageTintList(it.getIconTintList());
                    if (it.getIconTintMode() != null) b.setImageTintMode(it.getIconTintMode());
                    b.setContentDescription(it.getTitle());
                    v = b;
                }
                else { Button b = new Button(getContext(), null, 0); b.setText(it.getTitle()); b.setBackground(null); b.setTextColor(foreground()); b.setAllCaps(true); b.setPadding((int) (12 * mD), 0, (int) (12 * mD), 0); b.setMinHeight((int) (48 * mD)); b.setMinimumHeight((int) (48 * mD)); b.setGravity(Gravity.CENTER); v = b; }
                v.setEnabled(it.isEnabled());
                if (it.getActionView() == null) v.setOnClickListener(x -> {
                    if (it.hasSubMenu()) PopupMenu.showMenu(getContext(), v, (megler.MenuImpl) it.getSubMenu(), Gravity.END, this::onItem, null);
                    else if (!onItem(it)) ((megler.MenuImpl.Item) it).meglerInvoke();
                });
                mMenuView.addView(v, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            } else mOverflowItems.add(it);
        }
        if (mOverflowMenu != null) {
            mOverflowMenu.meglerReplaceViewItems(mOverflowItems);
        }
        if (!mOverflowItems.isEmpty()) {
            mOverflow = overflow != null ? overflow : iconButton();
            mOverflow.setImageDrawable(mOverflowIcon != null ? mOverflowIcon : new OverflowDrawable(foreground(), mD));
            mOverflow.clearColorFilter();
            mOverflow.setContentDescription(getResources().getText(megler.IR.string.action_menu_overflow_description, "More options"));
            mOverflow.setOnClickListener(v -> showOverflow());
            mMenuView.addView(mOverflow);
        }
        if (isOverflowMenuShowing()) {
            if (mOverflowItems.isEmpty()) hideOverflowMenu();
            else if (mOverflowPopup.getListView() != null && mOverflowPopup.getListView().getAdapter() instanceof BaseAdapter)
                ((BaseAdapter) mOverflowPopup.getListView().getAdapter()).notifyDataSetChanged();
        }
        requestLayout();
    }
    private boolean showOverflow() { return showOverflow(null); }
    private boolean showOverflow(android.graphics.Point gesturePosition) {
        if (mMenu == null || isOverflowMenuShowing()) return false;
        if (mPrepareMenu != null && !mPrepareMenu.getAsBoolean()) return false;
        meglerMenuChanged();
        if (mOverflowItems.isEmpty()) return false;
        mOverflowMenu = megler.MenuImpl.viewOf(getContext(), mOverflowItems);
        Context popupContext = mPopupTheme != 0 ? new ContextThemeWrapper(getContext(), mPopupTheme) : getContext();
        mOverflowPopup = PopupMenu.showMenu(popupContext, mOverflow != null ? mOverflow : this,
                mOverflowMenu, Gravity.END, this::onItem, mMenuClosed, gesturePosition);
        boolean shown = isOverflowMenuShowing();
        if (shown && mMenuOpened != null) mMenuOpened.run();
        return shown;
    }
    private boolean gestureActionEligible(View v) {
        return v != null && v.getVisibility() == VISIBLE && v.isEnabled() && v.isClickable()
                && v.getWidth() > 0 && v.getHeight() > 0;
    }
    public boolean meglerNativeAppBarReady() { return mNativeAppBarReady; }

    private boolean meglerSupportedCustomAction(View view) {
        String name = view.getClass().getName();
        return ("android.widget.Button".equals(name) || "android.widget.ImageButton".equals(name)
                || "androidx.appcompat.widget.AppCompatButton".equals(name)
                || "androidx.appcompat.widget.AppCompatImageButton".equals(name)
                || "android.support.v7.widget.AppCompatButton".equals(name)
                || "android.support.v7.widget.AppCompatImageButton".equals(name))
                && view.isClickable();
    }

    private boolean meglerCanUseNativeAppBar() {
        if (mNativeAppBarOwnerStopped || !isAttachedToWindow() || !isShown() || !hasWindowFocus()
                || getWidth() <= 0 || getHeight() <= 0
                || (isOverflowMenuShowing() && !PopupMenu.meglerIsNativeMenu(mOverflowPopup))) return false;
        for (View current = this; current != null;) {
            if (current.getAlpha() != 1f || !current.hasIdentityMatrix()
                    || current.getAnimation() != null) return false;
            android.view.ViewParent parent = current.getParent();
            current = parent instanceof View ? (View) parent : null;
        }
        android.graphics.Rect visible = new android.graphics.Rect();
        if (!getGlobalVisibleRect(visible) || visible.width() != getWidth() || visible.height() != getHeight()
                || megler.Native.screenWidth() <= 0 || megler.Native.screenHeight() <= 0) return false;
        if (!mAuroraBarStyle) {
            View root = getRootView();
            if (!(root instanceof megler.DecorView)) return false;
            Window window = ((megler.DecorView) root).getWindowMegler();
            int[] location = new int[2];
            getLocationInWindow(location);
            if (!window.meglerIsActivityWindow() || window.isFloating() || window.isDestroyed()
                    || location[1] < 0 || location[1] > 150 * mD
                    || getHeight() > 150 * mD || getWidth() < root.getWidth() / 2) return false;
        }
        for (int i = 0; i < getChildCount(); i++)
            if (!isSystem(getChildAt(i)) && getChildAt(i).getVisibility() == VISIBLE
                    && !meglerSupportedCustomAction(getChildAt(i))) return false;
        if (mMenu != null) {
            for (int i = 0; i < mMenu.size(); i++) {
                View custom = mMenu.getItem(i).getActionView();
                if (custom != null && custom.getParent() == mMenuView && custom.getVisibility() == VISIBLE
                        && !meglerSupportedCustomAction(custom))
                    return false;
            }
        }
        return true;
    }

    private void meglerCloseNativeAppBar() {
        int request = mNativeAppBarRequest;
        mNativeAppBarRequest = 0;
        mNativeAppBarReady = false;
        mNativeAppBarModel = null;
        mNativeAppBarButtons.clear();
        for (megler.NativeUiIcon.Cache cache : mNativeAppBarIcons.values()) cache.clear();
        mNativeAppBarIcons.clear();
        if (request != 0) {
            megler.UiActions.close(request);
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native closed");
            megler.NativeCompatAppBar.invalidateDrawing(this);
        }
    }

    private void meglerRetryNativeAppBar(long delay) {
        mNativeAppBarRetryAt = android.os.SystemClock.uptimeMillis() + delay;
        postDelayed(this::meglerSyncNativeAppBar, delay);
    }

    private void meglerNativeAppBarOwnerStopped() {
        mNativeAppBarOwnerStopped = true;
        meglerCloseNativeAppBar();
    }

    private void meglerNativeAppBarAction(int action, int value) {
        if (mNativeAppBarRequest == 0) return;
        if (action == megler.UiActions.SELECT && value == -1) {
            if (!meglerCanUseNativeAppBar()) { meglerCloseNativeAppBar(); return; }
            mNativeAppBarReady = true;
            meglerClearGestureAction();
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native ready, Android drawing suppressed");
            megler.NativeCompatAppBar.invalidateDrawing(this);
            return;
        }
        if (action != megler.UiActions.SELECT) {
            android.util.Log.w("AuroraStyle", "ACL aurora-appbar: native failed, Android fallback");
            meglerCloseNativeAppBar();
            meglerRetryNativeAppBar(5000);
            return;
        }
        int revision = value >>> 16, index = value & 0xffff;
        if (!mNativeAppBarReady || revision != mNativeAppBarRevision
                || index >= mNativeAppBarButtons.size() || !meglerCanUseNativeAppBar()) return;
        View target = mNativeAppBarButtons.get(index);
        if ((target == mNavButton || target.getParent() == mMenuView
                || (target.getParent() == this && !isSystem(target) && meglerSupportedCustomAction(target)))
                && target.getVisibility() == VISIBLE
                && target.isEnabled() && target.isClickable()) {
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native action");
            megler.UiActions.noteAppBarTouch();
            target.performClick();
        }
    }

    private void meglerSyncNativeAppBar() {
        if (!meglerCanUseNativeAppBar()) {
            if (mNativeAppBarRequest != 0 || !mNativeAppBarIcons.isEmpty()) meglerCloseNativeAppBar();
            return;
        }
        if (mNativeAppBarRequest == 0 && android.os.SystemClock.uptimeMillis() < mNativeAppBarRetryAt) return;
        ArrayList<View> buttons = new ArrayList<>();
        if (mNavButton != null && mNavButton.getVisibility() == VISIBLE) buttons.add(mNavButton);
        for (int i = 0; i < getChildCount(); i++) {
            View child = getChildAt(i);
            if (!isSystem(child) && child.getVisibility() == VISIBLE) buttons.add(child);
        }
        for (int i = 0; i < mMenuView.getChildCount(); i++) {
            View child = mMenuView.getChildAt(i);
            if (child.getVisibility() == VISIBLE) buttons.add(child);
        }
        if (buttons.isEmpty() || buttons.size() > 64) {
            if (mNativeAppBarRequest != 0 || !mNativeAppBarIcons.isEmpty()) meglerCloseNativeAppBar();
            return;
        }
        try {
            org.json.JSONArray items = new org.json.JSONArray();
            boolean mappedIcon = false;
            for (View button : buttons) {
                String icon = "";
                CharSequence label = button instanceof TextView ? ((TextView) button).getText() : null;
                String text = label == null ? "" : label.toString();
                boolean mirrored = false;
                int alpha = 255;
                if (button instanceof ImageView) {
                    Drawable drawable = ((ImageView) button).getDrawable();
                    if (drawable != null) {
                        icon = megler.NativeUiIcon.appBarThemeSource(drawable);
                        if (icon != null) {
                            mappedIcon = true;
                            mirrored = drawable.isAutoMirrored() && drawable.getLayoutDirection() == LAYOUT_DIRECTION_RTL;
                            alpha = drawable.getAlpha();
                        } else {
                            megler.NativeUiIcon.Cache cache = mNativeAppBarIcons.get(button);
                            if (cache == null) {
                                cache = new megler.NativeUiIcon.Cache();
                                mNativeAppBarIcons.put(button, cache);
                            }
                            icon = cache.encode(drawable, Math.min(128, Math.max(1, (int) (48 * mD))));
                        }
                        if (icon == null) {
                            android.util.Log.w("AuroraStyle", "ACL aurora-appbar: icon unavailable, Android fallback");
                            meglerCloseNativeAppBar();
                            meglerRetryNativeAppBar(5000);
                            return;
                        }
                    }
                } else if (!(button instanceof TextView)) {
                    meglerCloseNativeAppBar();
                    return;
                }
                CharSequence description = button.getContentDescription();
                items.put(new org.json.JSONObject().put("text", text).put("icon", icon)
                        .put("iconMirrored", mirrored).put("iconAlpha", alpha)
                        .put("description", description == null ? "" : description.toString())
                        .put("enabled", button.isEnabled() && button.isClickable()));
            }
            String logo = "";
            if (mLogoView != null && mLogoView.getVisibility() == VISIBLE && mLogoView.getDrawable() != null) {
                megler.NativeUiIcon.Cache cache = mNativeAppBarIcons.get(mLogoView);
                if (cache == null) {
                    cache = new megler.NativeUiIcon.Cache();
                    mNativeAppBarIcons.put(mLogoView, cache);
                }
                logo = cache.encode(mLogoView.getDrawable(), Math.min(128, Math.max(1, (int) (48 * mD))));
                if (logo == null) {
                    android.util.Log.w("AuroraStyle", "ACL aurora-appbar: icon unavailable, Android fallback");
                    meglerCloseNativeAppBar();
                    meglerRetryNativeAppBar(5000);
                    return;
                }
            }
            for (View old : new ArrayList<>(mNativeAppBarIcons.keySet())) {
                if (!buttons.contains(old) && (old != mLogoView || logo.isEmpty())) mNativeAppBarIcons.remove(old).clear();
            }
            int[] location = new int[2];
            getLocationOnScreen(location);
            org.json.JSONObject anchor = new org.json.JSONObject()
                    .put("x", location[0]).put("y", location[1])
                    .put("width", getWidth()).put("height", getHeight())
                    .put("screenWidth", megler.Native.screenWidth()).put("screenHeight", megler.Native.screenHeight());
            org.json.JSONObject data = new org.json.JSONObject().put("anchor", anchor)
                    .put("title", mTitleText == null ? "" : mTitleText.toString())
                    .put("subtitle", mSubtitleText == null ? "" : mSubtitleText.toString())
                    .put("logo", logo).put("items", items);
            String model = data.toString();
            if (model.length() > 262144) {
                android.util.Log.w("AuroraStyle", "ACL aurora-appbar: native model too large, Android fallback");
                meglerCloseNativeAppBar();
                meglerRetryNativeAppBar(5000);
                return;
            }
            if (model.equals(mNativeAppBarModel) && buttons.equals(mNativeAppBarButtons)) return;
            int revision = mNativeAppBarRevision == 32767 ? 1 : mNativeAppBarRevision + 1;
            data.put("revision", revision);
            if (mNativeAppBarRequest == 0) {
                int request = megler.UiActions.openAppBar(data.toString(), this::meglerNativeAppBarAction,
                        megler.UiActions.ownerOf(getContext()), this::meglerNativeAppBarOwnerStopped);
                if (request == 0) {
                    meglerCloseNativeAppBar();
                    meglerRetryNativeAppBar(2000);
                    return;
                }
                mNativeAppBarRequest = request;
                postDelayed(() -> {
                    if (mNativeAppBarRequest == request && !mNativeAppBarReady) {
                        android.util.Log.w("AuroraStyle", "ACL aurora-appbar: native timed out, Android fallback");
                        meglerCloseNativeAppBar();
                        meglerRetryNativeAppBar(5000);
                    }
                }, 2000);
            } else if (!megler.UiActions.updateAppBar(mNativeAppBarRequest, data.toString())) {
                android.util.Log.w("AuroraStyle", "ACL aurora-appbar: native update failed, Android fallback");
                meglerCloseNativeAppBar();
                meglerRetryNativeAppBar(5000);
                return;
            }
            mNativeAppBarRevision = revision;
            mNativeAppBarModel = model;
            mNativeAppBarButtons.clear();
            mNativeAppBarButtons.addAll(buttons);
            if (mappedIcon) android.util.Log.i("AuroraStyle", "ACL aurora-appbar: mapped theme icon");
        } catch (org.json.JSONException failure) {
            android.util.Log.w("AuroraStyle", "ACL aurora-appbar: invalid native model, Android fallback", failure);
            meglerCloseNativeAppBar();
        }
    }
    public boolean meglerHasGestureActions() {
        if (isOverflowMenuShowing()) return false;
        if (gestureActionEligible(mNavButton)) return true;
        for (int i = 0; i < mMenuView.getChildCount(); i++)
            if (gestureActionEligible(mMenuView.getChildAt(i))) return true;
        return false;
    }
    public void meglerSelectGestureAction(float windowX) {
        View closest = null;
        float distance = Float.MAX_VALUE;
        if (!Float.isNaN(windowX)) {
            int[] location = new int[2];
            if (gestureActionEligible(mNavButton)) {
                mNavButton.getLocationInWindow(location);
                distance = Math.abs(windowX - (location[0] + mNavButton.getWidth() / 2f));
                closest = mNavButton;
            }
            for (int i = 0; i < mMenuView.getChildCount(); i++) {
                View child = mMenuView.getChildAt(i);
                if (!gestureActionEligible(child)) continue;
                child.getLocationInWindow(location);
                float d = Math.abs(windowX - (location[0] + child.getWidth() / 2f));
                if (d < distance) { distance = d; closest = child; }
            }
        }
        if (mGestureAction == closest) return;
        meglerClearGestureAction();
        mGestureAction = closest;
        if (closest != null) closest.setPressed(true);
        invalidate();
    }
    public void meglerClearGestureAction() {
        if (mGestureAction != null) {
            mGestureAction.setPressed(false);
            mGestureAction = null;
            invalidate();
        }
    }
    public boolean meglerActivateGestureAction(float x, float y) {
        View selected = mGestureAction;
        boolean eligible = gestureActionEligible(selected)
                && (selected == mNavButton || selected.getParent() == mMenuView);
        meglerClearGestureAction();
        if (!eligible) return false;
        if (selected == mOverflow) return showOverflow(new android.graphics.Point(Math.round(x), Math.round(y)));
        return selected.performClick();
    }
    @Override public void draw(Canvas canvas) {
        if (!mNativeAppBarReady) super.draw(canvas);
    }

    @Override protected void dispatchDraw(Canvas canvas) {
        super.dispatchDraw(canvas);
        View selected = mGestureAction;
        if (!gestureActionEligible(selected)) return;
        int[] pos = new int[2], bar = new int[2];
        selected.getLocationInWindow(pos);
        getLocationInWindow(bar);
        Paint highlight = new Paint(Paint.ANTI_ALIAS_FLAG);
        highlight.setColor(0x440063b1);
        canvas.drawRect(pos[0] - bar[0], pos[1] - bar[1],
                pos[0] - bar[0] + selected.getWidth(), pos[1] - bar[1] + selected.getHeight(), highlight);
    }
    /** Three dots. */
    static final class OverflowDrawable extends Drawable {
        private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG); private final float d;
        OverflowDrawable(int color, float d) { p.setColor(color); this.d = d; }
        @Override public void draw(Canvas c) { android.graphics.Rect b = getBounds(); float cx = b.exactCenterX(), cy = b.exactCenterY(); for (int i = -1; i <= 1; i++) c.drawCircle(cx, cy + i * 6 * d, 2 * d, p); }
        @Override public int getIntrinsicWidth() { return (int) (24 * d); } @Override public int getIntrinsicHeight() { return (int) (24 * d); }
        @Override public void setAlpha(int a) { p.setAlpha(a); } @Override public void setColorFilter(android.graphics.ColorFilter f) { p.setColorFilter(f); } @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }
    // ---- layout: [nav][logo][title/subtitle][app children...] ... [menu]
    @Override protected void onMeasure(int ws, int hs) {
        int width = 0, height = 0, state = 0;
        int avail = MeasureSpec.getSize(ws);
        int childHs = getChildMeasureSpec(hs, getPaddingTop() + getPaddingBottom(), ViewGroup.LayoutParams.WRAP_CONTENT);
        for (int i = 0; i < getChildCount(); i++) {
            View c = getChildAt(i);
            if (c.getVisibility() == GONE) continue;
            if (isSystem(c)) c.measure(MeasureSpec.makeMeasureSpec(avail, MeasureSpec.AT_MOST), childHs);
            else measureChildWithMargins(c, ws, 0, hs, 0);
            height = Math.max(height, c.getMeasuredHeight() + (c.getLayoutParams() instanceof MarginLayoutParams ? ((MarginLayoutParams) c.getLayoutParams()).topMargin + ((MarginLayoutParams) c.getLayoutParams()).bottomMargin : 0));
            state = combineMeasuredStates(state, c.getMeasuredState());
        }
        int titleH = (mTitleTextView != null && mTitleTextView.getVisibility() != GONE ? mTitleTextView.getMeasuredHeight() : 0) + (mSubtitleTextView != null && mSubtitleTextView.getVisibility() != GONE ? mSubtitleTextView.getMeasuredHeight() : 0);
        height = Math.max(Math.max(height, titleH) + getPaddingTop() + getPaddingBottom(), getSuggestedMinimumHeight());
        width = MeasureSpec.getMode(ws) == MeasureSpec.UNSPECIFIED ? avail : avail;
        setMeasuredDimension(resolveSizeAndState(width, ws, state), resolveSizeAndState(height, hs, state << MEASURED_HEIGHT_STATE_SHIFT));
    }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int w = r - l, h = b - t, pt = getPaddingTop(), pb = getPaddingBottom();
        int left = getPaddingLeft(), right = w - getPaddingRight();
        if (mNavButton != null && mNavButton.getVisibility() != GONE) { left = placeV(mNavButton, left + (int) (4 * mD), h, pt, pb) ; }
        int menuW = mMenuView.getMeasuredWidth();
        if (mMenuView.getChildCount() > 0) { int x = right - menuW - (int) (4 * mD); placeAt(mMenuView, x, h, pt, pb); right = x; }
        else mMenuView.layout(right, 0, right, 0);
        left = Math.max(left, getPaddingLeft() + mContentInsetStart);
        if (mNavButton != null && mNavButton.getVisibility() != GONE) left = Math.max(left, mNavButton.getRight() + (int) (16 * mD));
        if (mLogoView != null && mLogoView.getVisibility() != GONE) left = placeV(mLogoView, left, h, pt, pb) + (int) (8 * mD);
        left += mTitleMargin;
        boolean hasTitle = mTitleTextView != null && mTitleTextView.getVisibility() != GONE, hasSub = mSubtitleTextView != null && mSubtitleTextView.getVisibility() != GONE;
        if (hasTitle || hasSub) {
            int th = (hasTitle ? mTitleTextView.getMeasuredHeight() : 0) + (hasSub ? mSubtitleTextView.getMeasuredHeight() : 0);
            int y = pt + (h - pt - pb - th) / 2, tw = 0;
            if (hasTitle) { int mw = Math.min(mTitleTextView.getMeasuredWidth(), Math.max(0, right - left)); if (mw != mTitleTextView.getMeasuredWidth()) mTitleTextView.measure(MeasureSpec.makeMeasureSpec(mw, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(mTitleTextView.getMeasuredHeight(), MeasureSpec.EXACTLY)); mTitleTextView.layout(left, y, left + mw, y + mTitleTextView.getMeasuredHeight()); y += mTitleTextView.getMeasuredHeight(); tw = mw; }
            if (hasSub) { int mw = Math.min(mSubtitleTextView.getMeasuredWidth(), Math.max(0, right - left)); if (mw != mSubtitleTextView.getMeasuredWidth()) mSubtitleTextView.measure(MeasureSpec.makeMeasureSpec(mw, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(mSubtitleTextView.getMeasuredHeight(), MeasureSpec.EXACTLY)); mSubtitleTextView.layout(left, y, left + mw, y + mSubtitleTextView.getMeasuredHeight()); tw = Math.max(tw, mw); }
            left += tw + (int) (16 * mD);
        }
        // the app's own children: by their gravity in the space that is left
        for (int i = 0; i < getChildCount(); i++) {
            View c = getChildAt(i);
            if (c.getVisibility() == GONE || isSystem(c)) continue;
            LayoutParams lp = c.getLayoutParams() instanceof LayoutParams ? (LayoutParams) c.getLayoutParams() : null;
            int cw = c.getMeasuredWidth(), ch = c.getMeasuredHeight();
            int g = lp != null ? lp.gravity : Gravity.NO_GRAVITY;
            int hg = Gravity.getAbsoluteGravity(g, LAYOUT_DIRECTION_LTR) & Gravity.HORIZONTAL_GRAVITY_MASK, vg = g & Gravity.VERTICAL_GRAVITY_MASK;
            if (getLayoutDirection() == LAYOUT_DIRECTION_RTL && (g & Gravity.RELATIVE_LAYOUT_DIRECTION) == 0) {
                if (hg == Gravity.LEFT) hg = Gravity.RIGHT;
                else if (hg == Gravity.RIGHT) hg = Gravity.LEFT;
            }
            int ml = lp != null ? lp.leftMargin : 0, mr = lp != null ? lp.rightMargin : 0, mt = lp != null ? lp.topMargin : 0, mb = lp != null ? lp.bottomMargin : 0;
            int x;
            if (hg == Gravity.CENTER_HORIZONTAL) x = Math.max(left, (w - cw) / 2);
            else if (hg == Gravity.RIGHT) { x = right - mr - cw; right = x - ml; }
            else { x = left + ml; left = x + cw + mr; }
            int y = vg == Gravity.TOP ? pt + mt : vg == Gravity.BOTTOM ? h - pb - mb - ch : pt + (h - pt - pb - ch) / 2;
            c.layout(x, y, x + Math.min(cw, Math.max(0, w - x)), y + ch);
        }
        if (getLayoutDirection() == LAYOUT_DIRECTION_RTL) {
            for (int i = 0; i < getChildCount(); i++) {
                View c = getChildAt(i);
                if (c.getVisibility() == GONE) continue;
                int oldLeft = c.getLeft(), oldRight = c.getRight();
                c.layout(w - oldRight, c.getTop(), w - oldLeft, c.getBottom());
            }
        }
    }
    private int placeV(View v, int x, int h, int pt, int pb) { int cw = v.getMeasuredWidth(), ch = v.getMeasuredHeight(), y = pt + (h - pt - pb - ch) / 2; v.layout(x, y, x + cw, y + ch); return x + cw; }
    private void placeAt(View v, int x, int h, int pt, int pb) { placeV(v, x, h, pt, pb); }
    @Override protected boolean checkLayoutParams(ViewGroup.LayoutParams p) { return p instanceof LayoutParams; }
    @Override protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w != oldw && mMenu != null) post(this::meglerMenuChanged);
    }
    @Override public LayoutParams generateLayoutParams(AttributeSet a) { return new LayoutParams(getContext(), a); }
    @Override protected LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) { if (p instanceof LayoutParams) return new LayoutParams((LayoutParams) p); if (p instanceof MarginLayoutParams) return new LayoutParams((MarginLayoutParams) p); return new LayoutParams(p); }
    @Override protected LayoutParams generateDefaultLayoutParams() { return new LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT); }
    private boolean mEatingTouch;
    @Override public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) mEatingTouch = false;
        if (!mEatingTouch) {
            boolean handled = super.onTouchEvent(e);
            if (action == MotionEvent.ACTION_DOWN && !handled) mEatingTouch = true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) mEatingTouch = false;
        return true;
    }
    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        getViewTreeObserver().addOnPreDrawListener(mNativeAppBarPreDraw);
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) {
            mNativeAppBarOwnerStopped = false;
            post(this::meglerSyncNativeAppBar);
        } else meglerCloseNativeAppBar();
    }
    @Override protected void onVisibilityChanged(View changed, int visibility) {
        super.onVisibilityChanged(changed, visibility);
        if (visibility != VISIBLE) meglerCloseNativeAppBar();
        else if (isAttachedToWindow()) post(this::meglerSyncNativeAppBar);
    }
    @Override protected void onDetachedFromWindow() {
        getViewTreeObserver().removeOnPreDrawListener(mNativeAppBarPreDraw);
        meglerCloseNativeAppBar();
        hideOverflowMenu();
        super.onDetachedFromWindow();
    }
    @Override public CharSequence getAccessibilityClassName() { return Toolbar.class.getName(); }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public boolean canShowOverflowMenu() { return false; }
    public java.lang.CharSequence getCollapseContentDescription() { return (java.lang.CharSequence) megler.Fill.get(meglerFill, "CollapseContentDescription"); }
    public android.graphics.drawable.Drawable getCollapseIcon() { return (android.graphics.drawable.Drawable) megler.Fill.get(meglerFill, "CollapseIcon"); }
    public boolean isOverflowMenuShowPending() { return false; }
    public boolean isTitleTruncated() { return false; }
    public void setCollapseContentDescription(int p0) { meglerFill = megler.Fill.put(meglerFill, "CollapseContentDescription", Integer.valueOf(p0)); }
    public void setCollapseContentDescription(java.lang.CharSequence p0) { meglerFill = megler.Fill.put(meglerFill, "CollapseContentDescription", p0); }
    public void setCollapseIcon(int p0) { meglerFill = megler.Fill.put(meglerFill, "CollapseIcon", Integer.valueOf(p0)); }
    public void setCollapseIcon(android.graphics.drawable.Drawable p0) { meglerFill = megler.Fill.put(meglerFill, "CollapseIcon", p0); }
    public void setCollapsible(boolean p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.widget.Toolbar p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
