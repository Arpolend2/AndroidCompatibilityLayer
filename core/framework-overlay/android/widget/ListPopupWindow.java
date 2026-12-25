// Overlay of core/framework/src/android/widget/ListPopupWindow.java (tools/build-framework.sh).
// It preserves the gesture-positioned AppBar menu and adjusts show(): the height of a popup that wraps its content is what its rows need and, around
// them, what the list and the popup's background keep clear.
//
// Why. Android's ListPopupWindow.buildDropDown returns "listContent + otherHeights", the second being the background's
// top and bottom padding and the list's own. The original asked the list for the height of its rows and made the window
// that high. The list in it then had less than its rows: the platform's popup background is a nine-patch with a shadow
// around the panel, 14 pixels above and below at 280 dpi, and this class gives its list 8 dp of padding at either end,
// which the list does not count before it has been measured once. QuickShortcutMaker's overflow menu, two rows of 84
// pixels, got a panel 140 high and showed a row and a half. And the theme's floating background, when it is a colour file,
// is read from the value the theme gives (Resources.loadColorStateList), not asked for by its number, for which a platform
// colour of Android 12's would be given in its stead. Everything else is the original's, unchanged.
package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.database.DataSetObserver;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;
import android.view.*;

/** A popup with a list of an adapter's items, dropped under an anchor (menus, spinners, auto-complete). */
public class ListPopupWindow {
    public static final int MATCH_PARENT = -1, WRAP_CONTENT = -2, POSITION_PROMPT_ABOVE = 0, POSITION_PROMPT_BELOW = 1, INPUT_METHOD_FROM_FOCUSABLE = 0, INPUT_METHOD_NEEDED = 1, INPUT_METHOD_NOT_NEEDED = 2;
    private final Context mContext;
    private ListAdapter mAdapter;
    private ListView mDropDownList;
    private int mDropDownHeight = WRAP_CONTENT, mDropDownWidth = WRAP_CONTENT, mDropDownHorizontalOffset, mDropDownVerticalOffset, mDropDownGravity = Gravity.NO_GRAVITY, mPromptPosition = POSITION_PROMPT_ABOVE;
    private boolean mModal;
    private View mDropDownAnchorView, mPromptView;
    private Drawable mDropDownListHighlight;
    private AdapterView.OnItemClickListener mItemClickListener;
    private AdapterView.OnItemSelectedListener mItemSelectedListener;
    private final PopupWindow mPopup;
    private DataSetObserver mObserver;
    private int mSelection = -1;
    private boolean mBottomAligned;
    private boolean mMenuSurface;
    private boolean mNativeChoice;
    private int mGestureX, mGestureY;
    private View mBottomRoot;
    private int mNativeRequest, mNativeRevision = 1;
    private String mNativeModel;
    private java.util.ArrayList<String> mNativeLabels;
    private PopupWindow.OnDismissListener mDismissListener;
    private final View.OnAttachStateChangeListener mNativeAnchorListener = new View.OnAttachStateChangeListener() {
        public void onViewAttachedToWindow(View view) {}
        public void onViewDetachedFromWindow(View view) { dismiss(); }
    };
    private final View.OnLayoutChangeListener mBottomLayout;
    public ListPopupWindow(Context c) { this(c, null, android.R.attr.listPopupWindowStyle, 0); }
    public ListPopupWindow(Context c, AttributeSet a) { this(c, a, android.R.attr.listPopupWindowStyle, 0); }
    public ListPopupWindow(Context c, AttributeSet a, int s) { this(c, a, s, 0); }
    public ListPopupWindow(Context c, AttributeSet attrs, int s, int r) {
        mContext = c;
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.ListPopupWindow, s, r);
        mDropDownHorizontalOffset = a.getDimensionPixelOffset(megler.S.ListPopupWindow_dropDownHorizontalOffset, 0);
        mDropDownVerticalOffset = a.getDimensionPixelOffset(megler.S.ListPopupWindow_dropDownVerticalOffset, 0);
        a.recycle();
        mPopup = new PopupWindow(c, attrs, s, r);
        mBottomLayout = (v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> { if (mPopup.isShowing()) show(); };
        mPopup.setInputMethodMode(PopupWindow.INPUT_METHOD_NEEDED);
        if (mPopup.getBackground() == null) mPopup.setBackgroundDrawable(defaultBackground(c));
        if (mPopup.getElevation() == 0) mPopup.setElevation(8 * c.getResources().getDisplayMetrics().density);
    }
    static Drawable defaultBackground(Context c) {
        android.graphics.drawable.GradientDrawable g = new android.graphics.drawable.GradientDrawable();
        android.util.TypedValue v = new android.util.TypedValue();
        int bg = 0xFFFFFFFF;
        if (c.getTheme().resolveAttribute(android.R.attr.colorBackgroundFloating, v, true) && v.type >= android.util.TypedValue.TYPE_FIRST_COLOR_INT && v.type <= android.util.TypedValue.TYPE_LAST_COLOR_INT) bg = v.data;
        else if (c.getTheme().resolveAttribute(android.R.attr.colorBackgroundFloating, v, true) && v.resourceId != 0) { try { bg = c.getResources().loadColorStateList(v, v.resourceId, c.getTheme()).getDefaultColor(); } catch (Exception e) {} }
        g.setColor(bg);
        g.setCornerRadius(4 * c.getResources().getDisplayMetrics().density);
        return g;
    }
    public void setAdapter(ListAdapter adapter) {
        if (mObserver == null) mObserver = new DataSetObserver() { @Override public void onChanged() { if (isShowing()) show(); } @Override public void onInvalidated() { dismiss(); } };
        else if (mAdapter != null) mAdapter.unregisterDataSetObserver(mObserver);
        mAdapter = adapter;
        if (adapter != null) adapter.registerDataSetObserver(mObserver);
        if (mDropDownList != null) mDropDownList.setAdapter(mAdapter);
    }
    public void setPromptPosition(int p) { mPromptPosition = p; }
    public int getPromptPosition() { return mPromptPosition; }
    public void setModal(boolean m) { mModal = m; mPopup.setFocusable(m); }
    public boolean isModal() { return mModal; }
    public void setForceIgnoreOutsideTouch(boolean f) {}
    public void setDropDownAlwaysVisible(boolean v) {}
    public boolean isDropDownAlwaysVisible() { return false; }
    public void setSoftInputMode(int m) { mPopup.setSoftInputMode(m); }
    public int getSoftInputMode() { return mPopup.getSoftInputMode(); }
    public void setListSelector(Drawable d) { mDropDownListHighlight = d; }
    public Drawable getBackground() { return mPopup.getBackground(); }
    public void setBackgroundDrawable(Drawable d) { mPopup.setBackgroundDrawable(d); }
    public void setAnimationStyle(int a) { mPopup.setAnimationStyle(a); }
    public int getAnimationStyle() { return mPopup.getAnimationStyle(); }
    public View getAnchorView() { return mDropDownAnchorView; }
    public void setAnchorView(View a) { mDropDownAnchorView = a; }
    public int getHorizontalOffset() { return mDropDownHorizontalOffset; }
    public void setHorizontalOffset(int o) { mDropDownHorizontalOffset = o; }
    public int getVerticalOffset() { return mDropDownVerticalOffset; }
    public void setVerticalOffset(int o) { mDropDownVerticalOffset = o; }
    public void setEpicenterBounds(Rect b) {}
    public void setDropDownGravity(int g) { mDropDownGravity = g; }
    public int getWidth() { return mDropDownWidth; }
    public void setWidth(int w) { mDropDownWidth = w; }
    public void setContentWidth(int w) { Drawable p = mPopup.getBackground(); if (p != null) { Rect r = new Rect(); p.getPadding(r); mDropDownWidth = r.left + r.right + w; } else mDropDownWidth = w; }
    public int getHeight() { return mDropDownHeight; }
    public void setHeight(int h) { mDropDownHeight = h; }
    public void setOnItemClickListener(AdapterView.OnItemClickListener l) { mItemClickListener = l; }
    public void setOnItemSelectedListener(AdapterView.OnItemSelectedListener l) { mItemSelectedListener = l; }
    public void setPromptView(View p) { mPromptView = p; }
    public void postShow() { new android.os.Handler(android.os.Looper.getMainLooper()).post(this::show); }
    void meglerSetMenuSurface() { mMenuSurface = true; mPopup.meglerSetMenuSurface(); }
    void meglerSetNativeChoice() { mNativeChoice = true; }
    void meglerSetGesturePosition(int x, int y) { mBottomAligned = true; mGestureX = x; mGestureY = y; }
    public void show() {
        if (mNativeRequest != 0 && updateNative()) return;
        if (openNative()) return;
        if (mDropDownList == null) {
            createDropDownList();
            View content = mDropDownList;
            if (mPromptView != null) {
                LinearLayout ll = new LinearLayout(mContext); ll.setOrientation(LinearLayout.VERTICAL);
                LinearLayout.LayoutParams hint = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.0f);
                if (mPromptPosition == POSITION_PROMPT_BELOW) { ll.addView(mDropDownList, hint); ll.addView(mPromptView); } else { ll.addView(mPromptView); ll.addView(mDropDownList, hint); }
                content = ll;
            }
            mPopup.setContentView(content);
        }
        if (mBottomAligned && mDropDownAnchorView != null) {
            showAtBottom();
            return;
        }
        int width = mDropDownWidth;
        if (width == WRAP_CONTENT && mDropDownAnchorView != null) width = Math.max(measureContentWidth(), mDropDownAnchorView.getWidth());
        else if (width == MATCH_PARENT && mDropDownAnchorView != null) width = mDropDownAnchorView.getWidth();
        if (mMenuSurface && mDropDownAnchorView != null && width > 0) {
            Rect frame = new Rect();
            mDropDownAnchorView.getWindowVisibleDisplayFrame(frame);
            if (frame.width() > 0) width = Math.min(width, frame.width());
        }
        int maxH = mDropDownAnchorView != null ? mPopup.getMaxAvailableHeight(mDropDownAnchorView, mDropDownVerticalOffset) : megler.Native.screenHeight() / 2;
        int height = mDropDownHeight;
        if (height == WRAP_CONTENT) {
            Rect around = new Rect();
            Drawable background = mPopup.getBackground();
            if (background != null) background.getPadding(around);
            int listPadding = mDropDownList.getPaddingTop() + mDropDownList.getPaddingBottom();
            /* Once it has been measured the list adds its padding to what it answers; before, it does not. Taken off either way, so that it is counted once. */
            int counted = mDropDownList.mListPadding.top + mDropDownList.mListPadding.bottom;
            /* maxH is what there is for the content, the background's padding already taken off (PopupWindow.getMaxAvailableHeight). */
            int rows = mDropDownList.measureHeightOfChildren(View.MeasureSpec.makeMeasureSpec(Math.max(width, 0), View.MeasureSpec.EXACTLY), 0, -1, Math.max(0, maxH - listPadding) + counted, -1) - counted;
            height = rows + listPadding + around.top + around.bottom;
        }
        if (mPopup.isShowing()) { mPopup.update(mDropDownAnchorView, mDropDownHorizontalOffset, mDropDownVerticalOffset, width, height); return; }
        mPopup.setWidth(width); mPopup.setHeight(height);
        mPopup.setOutsideTouchable(true);
        mPopup.setFocusable(mModal);
        if (mDropDownAnchorView != null) mPopup.showAsDropDown(mDropDownAnchorView, mDropDownHorizontalOffset, mDropDownVerticalOffset, mDropDownGravity);
        if (mSelection >= 0) mDropDownList.setSelection(mSelection);
    }

    private void createDropDownList() {
        mDropDownList = new ListView(mContext);
        if (mDropDownListHighlight != null) mDropDownList.setSelector(mDropDownListHighlight);
        mDropDownList.setAdapter(mAdapter);
        mDropDownList.setOnItemClickListener(mItemClickListener);
        mDropDownList.setFocusable(true); mDropDownList.setFocusableInTouchMode(true);
        mDropDownList.setDivider(null);
        int pad = (int) (8 * mContext.getResources().getDisplayMetrics().density);
        mDropDownList.setPadding(0, pad, 0, pad);
        mDropDownList.setClipToPadding(false);
    }

    private java.util.ArrayList<String> nativeLabels() {
        if (mAdapter == null || mPromptView != null || mBottomAligned
                || mAdapter.getCount() > 0xffff) return null;
        java.util.ArrayList<String> labels = new java.util.ArrayList<>();
        int count = mAdapter.getCount();
        FrameLayout parent = new FrameLayout(mContext);
        View convertView = null;
        int previousType = Integer.MIN_VALUE;
        for (int i = 0; i < count; i++) {
            int type = mAdapter.getItemViewType(i);
            if (type != previousType) convertView = null;
            View row = mAdapter.getView(i, convertView, parent);
            if (row == null || (row.getClass() != TextView.class && row.getClass() != CheckedTextView.class))
                return null;
            CharSequence text = ((TextView) row).getText();
            labels.add(text == null ? "" : text.toString());
            convertView = row;
            previousType = type;
        }
        return mAdapter.getCount() == count ? labels : null;
    }

    private String nativeModel(java.util.ArrayList<String> labels, int revision) {
        try {
            org.json.JSONObject model = new org.json.JSONObject();
            model.put("kind", "menu");
            model.put("nested", false);
            model.put("header", false);
            model.put("revision", revision);
            model.put("title", "");
            org.json.JSONArray items = new org.json.JSONArray();
            for (int i = 0; i < labels.size(); i++) {
                org.json.JSONObject item = new org.json.JSONObject();
                item.put("title", labels.get(i));
                item.put("enabled", mAdapter.isEnabled(i));
                item.put("checkable", mSelection >= 0);
                item.put("checked", i == mSelection);
                item.put("radio", mSelection >= 0);
                item.put("submenu", false);
                items.put(item);
            }
            model.put("items", items);
            String payload = model.toString();
            return payload.getBytes(java.nio.charset.StandardCharsets.UTF_8).length <= 60 * 1024
                    ? payload : null;
        } catch (org.json.JSONException e) {
            throw new IllegalStateException("Cannot serialize native list popup", e);
        }
    }

    private boolean openNative() {
        if (!mNativeChoice || mNativeRequest != 0 || mPopup.isShowing()
                || mDropDownAnchorView == null || mBottomAligned) return false;
        java.util.ArrayList<String> labels = nativeLabels();
        if (labels == null) return false;
        String model = nativeModel(labels, 1);
        if (model == null) return false;
        if (mDropDownList == null) createDropDownList();
        mNativeLabels = labels;
        mNativeModel = model;
        mNativeRevision = 1;
        mNativeRequest = megler.UiActions.open(PopupMenu.meglerAnchoredModel(model, mDropDownAnchorView),
                this::nativeAction,
                megler.UiActions.ownerOf(mDropDownAnchorView.getContext()), this::dismiss);
        if (mNativeRequest == 0) {
            mNativeLabels = null;
            mNativeModel = null;
            mDropDownList = null;
            return false;
        }
        mDropDownAnchorView.addOnAttachStateChangeListener(mNativeAnchorListener);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native list popup requested");
        return true;
    }

    private boolean updateNative() {
        if (mNativeRequest == 0) return false;
        java.util.ArrayList<String> labels = nativeLabels();
        if (labels == null) {
            dismissNative();
            return false;
        }
        String current = nativeModel(labels, mNativeRevision);
        if (current == null) {
            dismissNative();
            return false;
        }
        if (current.equals(mNativeModel)) return true;
        if (mNativeRevision == 0x7fff) {
            android.util.Log.w("AuroraStyle", "Native list popup model exceeds protocol limits");
            dismissNative();
            return false;
        }
        int revision = mNativeRevision + 1;
        String updated = nativeModel(labels, revision);
        if (updated == null || !megler.UiActions.update(mNativeRequest, updated)) {
            android.util.Log.w("AuroraStyle", "Native list popup update was not accepted");
            dismissNative();
            return false;
        }
        mNativeRevision = revision;
        mNativeLabels = labels;
        mNativeModel = updated;
        return true;
    }

    private void nativeAction(int action, int value) {
        if (mNativeRequest == 0) return;
        if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS
                || action == megler.UiActions.FAILED) {
            dismiss();
            return;
        }
        if (action != megler.UiActions.SELECT || (value >>> 16) != mNativeRevision) return;
        int position = value & 0xffff;
        java.util.ArrayList<String> current = nativeLabels();
        String currentModel = current == null ? null : nativeModel(current, mNativeRevision);
        if (currentModel == null || !currentModel.equals(mNativeModel)) {
            updateNative();
            return;
        }
        if (position < 0 || position >= current.size() || !mAdapter.isEnabled(position)) return;
        long itemId = mAdapter.getItemId(position);
        if (mItemClickListener != null)
            mItemClickListener.onItemClick(mDropDownList, null, position, itemId);
        if (mNativeRequest != 0 && mItemSelectedListener != null)
            mItemSelectedListener.onItemSelected(mDropDownList, null, position, itemId);
        if (mNativeRequest != 0) updateNative();
    }

    private void dismissNative() {
        int request = mNativeRequest;
        if (request == 0) return;
        mNativeRequest = 0;
        mNativeModel = null;
        mNativeLabels = null;
        if (mDropDownAnchorView != null)
            mDropDownAnchorView.removeOnAttachStateChangeListener(mNativeAnchorListener);
        megler.UiActions.close(request);
        mDropDownList = null;
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native list popup close requested");
        if (mDismissListener != null) mDismissListener.onDismiss();
    }

    private void showAtBottom() {
        Rect frame = new Rect();
        mDropDownAnchorView.getWindowVisibleDisplayFrame(frame);
        View root = mDropDownAnchorView.getRootView();
        if (root.getWidth() > 0 && root.getHeight() > 0) {
            int[] location = new int[2];
            root.getLocationOnScreen(location);
            frame.intersect(location[0], location[1], location[0] + root.getWidth(), location[1] + root.getHeight());
        }
        int margin = Math.max(0, (int) (8 * mContext.getResources().getDisplayMetrics().density));
        int horizontal = Math.min(margin, Math.max(0, (frame.width() - 1) / 2));
        int vertical = Math.min(margin, Math.max(0, (frame.height() - 1) / 2));
        int maxWidth = Math.max(1, frame.width() - 2 * horizontal);
        int maxHeight = Math.max(1, frame.height() - 2 * vertical);
        int width = Math.min(maxWidth, Math.max((int) (196 * mContext.getResources().getDisplayMetrics().density), measureContentWidth()));
        Rect around = new Rect();
        Drawable background = mPopup.getBackground();
        if (background != null) background.getPadding(around);
        int listPadding = mDropDownList.getPaddingTop() + mDropDownList.getPaddingBottom();
        int backgroundPadding = around.top + around.bottom;
        int counted = mDropDownList.mListPadding.top + mDropDownList.mListPadding.bottom;
        int rows = mDropDownList.measureHeightOfChildren(
                View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY), 0, -1,
                Math.max(0, maxHeight - listPadding - backgroundPadding) + counted, -1) - counted;
        int height = Math.min(maxHeight, rows + listPadding + backgroundPadding);
        height = Math.max(1, height);
        int[] insets = megler.ViewRoot.screenInsetsMegler();
        int[] rootPosition = new int[2];
        root.getLocationOnScreen(rootPosition);
        int fingerX = rootPosition[0] + mGestureX, fingerY = rootPosition[1] + mGestureY;
        int screenX = Math.max(frame.left + horizontal, Math.min(fingerX - width / 2, frame.right - horizontal - width));
        int screenY = fingerY - margin - height;
        if (screenY < frame.top + vertical) screenY = fingerY + margin;
        screenY = Math.max(frame.top + vertical, Math.min(screenY, frame.bottom - vertical - height));
        int x = screenX - insets[0];
        int y = screenY - insets[1];
        if (mPopup.isShowing()) {
            mPopup.update(x, y, width, height);
        } else {
            mPopup.setWidth(width);
            mPopup.setHeight(height);
            mPopup.setOutsideTouchable(true);
            mPopup.setFocusable(mModal);
            mBottomRoot = root;
            root.addOnLayoutChangeListener(mBottomLayout);
            mPopup.showAtLocation(mDropDownAnchorView, Gravity.LEFT | Gravity.TOP, x, y);
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: overflow bottom");
        }
        if (mSelection >= 0) mDropDownList.setSelection(mSelection);
    }
    private int measureContentWidth() {
        if (mAdapter == null) return 0;
        int maxWidth = 0; View itemView = null; int itemType = 0;
        final int widthMeasureSpec = View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED), heightMeasureSpec = View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED);
        FrameLayout parent = new FrameLayout(mContext);
        final int count = Math.min(mAdapter.getCount(), 15);
        for (int i = 0; i < count; i++) {
            final int positionType = mAdapter.getItemViewType(i);
            if (positionType != itemType) { itemType = positionType; itemView = null; }
            itemView = mAdapter.getView(i, itemView, parent);
            if (itemView.getLayoutParams() == null) itemView.setLayoutParams(new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            itemView.measure(widthMeasureSpec, heightMeasureSpec);
            maxWidth = Math.max(maxWidth, itemView.getMeasuredWidth());
        }
        Drawable bg = mPopup.getBackground();
        if (bg != null) { Rect r = new Rect(); bg.getPadding(r); maxWidth += r.left + r.right; }
        return maxWidth;
    }
    public void dismiss() {
        dismissNative();
        mPopup.dismiss();
        mPopup.setContentView(null);
        mDropDownList = null;
    }
    public void setOnDismissListener(PopupWindow.OnDismissListener l) {
        mDismissListener = l;
        if (!mBottomAligned) { mPopup.setOnDismissListener(l); return; }
        mPopup.setOnDismissListener(() -> {
            if (mBottomRoot != null) mBottomRoot.removeOnLayoutChangeListener(mBottomLayout);
            mBottomRoot = null;
            if (l != null) l.onDismiss();
        });
    }
    public void setInputMethodMode(int m) { mPopup.setInputMethodMode(m); }
    public int getInputMethodMode() { return mPopup.getInputMethodMode(); }
    public void setSelection(int p) {
        mSelection = p;
        if (mDropDownList != null) mDropDownList.setSelection(p);
        if (mNativeRequest != 0) updateNative();
    }
    public void clearListSelection() {}
    public boolean isInputMethodNotNeeded() { return mPopup.getInputMethodMode() == INPUT_METHOD_NOT_NEEDED; }
    public boolean performItemClick(int position) {
        if (!isShowing() || mItemClickListener == null || mAdapter == null
                || position < 0 || position >= mAdapter.getCount()) return false;
        View child = mDropDownList == null || mNativeRequest != 0 ? null
                : mDropDownList.getChildAt(position - mDropDownList.getFirstVisiblePosition());
        mItemClickListener.onItemClick(mDropDownList, child, position, mAdapter.getItemId(position));
        return true;
    }
    public Object getSelectedItem() {
        return !isShowing() || mAdapter == null ? null
                : mNativeRequest != 0 && mSelection >= 0 && mSelection < mAdapter.getCount()
                ? mAdapter.getItem(mSelection) : mDropDownList.getSelectedItem();
    }
    public int getSelectedItemPosition() {
        return !isShowing() ? ListView.INVALID_POSITION
                : mNativeRequest != 0 ? mSelection : mDropDownList.getSelectedItemPosition();
    }
    public long getSelectedItemId() {
        return !isShowing() || mAdapter == null ? ListView.INVALID_ROW_ID
                : mNativeRequest != 0 && mSelection >= 0 && mSelection < mAdapter.getCount()
                ? mAdapter.getItemId(mSelection) : mDropDownList.getSelectedItemId();
    }
    public View getSelectedView() { return isShowing() ? mDropDownList.getSelectedView() : null; }
    public ListView getListView() { return mDropDownList; }
    public boolean isShowing() { return mNativeRequest != 0 || mPopup.isShowing(); }
    public boolean onKeyDown(int k, KeyEvent e) { return false; }
    public boolean onKeyUp(int k, KeyEvent e) { if (isShowing() && k == KeyEvent.KEYCODE_BACK) { dismiss(); return true; } return false; }
    public boolean onKeyPreIme(int k, KeyEvent e) { return onKeyUp(k, e); }
    public View.OnTouchListener createDragToOpenListener(View src) { return null; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public void dismissImmediate() {}
    public android.graphics.Rect getEpicenterBounds() { return null; }
    public void setOverlapAnchor(boolean p0) {}
    public void setWindowLayoutType(int p0) {}
    // ---- end of generated members
}
