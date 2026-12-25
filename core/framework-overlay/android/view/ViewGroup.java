// Overlay of core/framework/src/android/view/ViewGroup.java (tools/build-framework.sh).
// It differs in one statement of the constructors' init(): the WILL_NOT_DRAW flag is set directly (View.meglerWillNotDraw,
// added by the overlay's View), as Android's ViewGroup sets it (setFlags(WILL_NOT_DRAW, DRAW_MASK)), where the original
// called setWillNotDraw(true).
//
// Why. setWillNotDraw is public and not final, and a subclass may override it; called from the constructor it runs the
// subclass's override before the subclass's own constructor has set anything up. Chromium's CompositorView (Brave 1.97)
// overrides it to pass the call on to its surfaces, which it makes in its constructor afterwards, and the browser's main
// activity ended at its layout's inflation with a NullPointerException there.
//
// And in makeOptionalFitsSystemWindows, which marks this group and its children, as Android's does (see the overlay's
// View); the original's did nothing.
//
// And in dispatchApplyWindowInsets, for an app made for Android 11 or later (Manifest.targetSdk 30 and up): each child is
// given the insets this group was left with, as Android 11's ViewGroup gives them, not what the child before it returned. An
// app made for an earlier Android has them as before, each child what the one before it returned, until one consumes them.
// Consumed insets end the dispatch now (WindowInsets, overlaid), and a child that consumed them no longer kept them from the
// children after it.
//
// And, with the flag trace-touch (a file of that name in the data folder's flags), a pointer going down says in the log, for
// each group it reaches, the point in the group, each child it is under and whether that child took it, or that none did:
// where a tap that does nothing stops.
//
// And dispatchVisibilityAggregated, Android's: a group whose visibility changes in a window tells its visible children
// whether they are shown (see the overlay's View). attachViewToParent tells them too, as Android's does since 7: RecyclerView
// takes its rows out of itself for a layout and puts those it keeps back so, and a row that was out when its list was shown
// again (told it was hidden before it went out, and nothing since) hears it is shown; Litho's LithoView, told it is not shown,
// stops mounting until it hears otherwise.
//
// And addViewInner gives a child its layout parameters through the child's own setLayoutParams, as Android's does (but for
// addViewInLayout(.., true), which sets the field, as Android's): the original set the field, so a view's override of
// setLayoutParams never ran as the view was added or inflated. Citymapper's BottomSheetContainerView (11.60) gives its
// CoordinatorLayout parameters their behavior there, and every screen that looks for the sheet above it ended the app with
// "Not inside a bottom sheet".
//
// And cleanupLayoutState takes a view's layout request back (its PFLAG_FORCE_LAYOUT), as Android's does: it did nothing.
// A group whose requestLayout does not go on to View's (Compose's AndroidViewsHandler, the parent of every view a Compose
// screen holds) calls it on itself there, so that the next request of a child reaches it again; with nothing done the
// group stayed "layout requested" from its making until its next layout, and a held view that asked for its layout
// meanwhile (a child's requestLayout stops at a parent that has one asked) was not measured again.
//
// And a child is attached to the window once, as on Android: one this group adds while its own onAttachedToWindow runs is
// attached after it, by dispatchAttachedToWindow's loop over the children, and not by addViewInner too (Android's
// FLAG_PREVENT_DISPATCH_ATTACHED_TO_WINDOW); and the loops of attaching and detaching go over the children as they are when
// they start, each child still this group's (see the overlay's View: a view attached already is not attached again). The
// original attached such a child twice, its onAttachedToWindow heard twice with no detach between: react-native-screens'
// ScreenStack commits its fragments in its onAttachedToWindow, which adds its screens to it then, and BBPlayer's tabs
// (TabsContainer) ended the mount of its React Native screen with "ColorSchemeCoordinator's setup method must not be called
// again without calling teardown() first" (issue #22).
//
// And the order a pointer finds the children in (touches, hovering, a mouse's other events): by Z where a child is raised
// (elevation, translationZ), children of one Z in their drawing order, getChildDrawingOrder's where the group has one -- as
// Android's buildTouchDispatchChildList and buildOrderedChildList, and as dispatchDraw already drew them. The original went
// by the children's index alone (and hovering and the mouse's events by it even where a drawing order was given): a child
// raised over a later sibling was drawn over it but its touches went to the sibling underneath.
//
// Everything else is the original's, unchanged.
package android.view;

import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.*;
import android.os.Bundle;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.util.SparseArray;
import android.view.animation.LayoutAnimationController;
import java.util.ArrayList;

public abstract class ViewGroup extends View implements ViewParent, ViewManager {
    public static final int FOCUS_BEFORE_DESCENDANTS = 0x20000, FOCUS_AFTER_DESCENDANTS = 0x40000, FOCUS_BLOCK_DESCENDANTS = 0x60000;
    public static final int PERSISTENT_NO_CACHE = 0, PERSISTENT_ANIMATION_CACHE = 1, PERSISTENT_SCROLLING_CACHE = 2, PERSISTENT_ALL_CACHES = 3,
        LAYOUT_MODE_CLIP_BOUNDS = 0, LAYOUT_MODE_OPTICAL_BOUNDS = 1;
    protected static final int CLIP_TO_PADDING_MASK = 0x22, FLAG_SUPPORT_STATIC_TRANSFORMATIONS = 0x800, FLAG_USE_CHILD_DRAWING_ORDER = 0x400;

    public interface OnHierarchyChangeListener { void onChildViewAdded(View parent, View child); void onChildViewRemoved(View parent, View child); }

    public static class LayoutParams {
        public static final int MATCH_PARENT = -1, FILL_PARENT = -1, WRAP_CONTENT = -2;
        public int width, height;
        public LayoutAnimationController.AnimationParameters layoutAnimationParameters;
        public LayoutParams(Context c, AttributeSet attrs) {
            TypedArray a = c.obtainStyledAttributes(attrs, megler.S.ViewGroup_Layout);
            setBaseAttributes(a, megler.S.ViewGroup_Layout_layout_width, megler.S.ViewGroup_Layout_layout_height);
            a.recycle();
        }
        public LayoutParams(int w, int h) { width = w; height = h; }
        public LayoutParams(LayoutParams o) { width = o.width; height = o.height; }
        LayoutParams() {}
        protected void setBaseAttributes(TypedArray a, int wi, int hi) { width = a.getLayoutDimension(wi, "layout_width"); height = a.getLayoutDimension(hi, "layout_height"); }
        public void resolveLayoutDirection(int d) {}
        protected static String sizeToString(int s) { return s == WRAP_CONTENT ? "wrap-content" : s == MATCH_PARENT ? "match-parent" : String.valueOf(s); }
        public String debug(String p) { return p + "ViewGroup.LayoutParams={ width=" + sizeToString(width) + ", height=" + sizeToString(height) + " }"; }
        // ---- generated by tools/compat/fillmembers.py (LayoutParams): the platform's members this class does not write (signatures only)
        public void onDebugDraw(android.view.View p0, android.graphics.Canvas p1, android.graphics.Paint p2) {}
        // ---- end of generated members (LayoutParams)
    }
    public static class MarginLayoutParams extends LayoutParams {
        public int leftMargin, topMargin, rightMargin, bottomMargin;
        private int mStart = Integer.MIN_VALUE, mEnd = Integer.MIN_VALUE;
        public MarginLayoutParams(Context c, AttributeSet attrs) {
            TypedArray a = c.obtainStyledAttributes(attrs, megler.S.ViewGroup_MarginLayout);
            setBaseAttributes(a, megler.S.ViewGroup_MarginLayout_layout_width, megler.S.ViewGroup_MarginLayout_layout_height);
            int m = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_margin, -1);
            if (m >= 0) leftMargin = topMargin = rightMargin = bottomMargin = m;
            else {
                int h = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginHorizontal, -1), v = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginVertical, -1);
                if (h >= 0) leftMargin = rightMargin = h;
                if (v >= 0) topMargin = bottomMargin = v;
                if (h < 0) { leftMargin = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginLeft, 0); rightMargin = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginRight, 0); }
                if (v < 0) { topMargin = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginTop, 0); bottomMargin = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginBottom, 0); }
                mStart = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginStart, Integer.MIN_VALUE);
                mEnd = a.getDimensionPixelSize(megler.S.ViewGroup_MarginLayout_layout_marginEnd, Integer.MIN_VALUE);
                if (mStart != Integer.MIN_VALUE) leftMargin = mStart;
                if (mEnd != Integer.MIN_VALUE) rightMargin = mEnd;
            }
            a.recycle();
        }
        public MarginLayoutParams(int w, int h) { super(w, h); }
        public MarginLayoutParams(MarginLayoutParams o) { super(o); leftMargin = o.leftMargin; topMargin = o.topMargin; rightMargin = o.rightMargin; bottomMargin = o.bottomMargin; mStart = o.mStart; mEnd = o.mEnd; }
        public MarginLayoutParams(LayoutParams o) { super(o); }
        public void setMargins(int l, int t, int r, int b) { leftMargin = l; topMargin = t; rightMargin = r; bottomMargin = b; mStart = mEnd = Integer.MIN_VALUE; }
        public void setMarginsRelative(int s, int t, int e, int b) { setMargins(s, t, e, b); mStart = s; mEnd = e; }
        public void setMarginStart(int s) { mStart = s; leftMargin = s; }
        public void setMarginEnd(int e) { mEnd = e; rightMargin = e; }
        public int getMarginStart() { return mStart != Integer.MIN_VALUE ? mStart : leftMargin; }
        public int getMarginEnd() { return mEnd != Integer.MIN_VALUE ? mEnd : rightMargin; }
        public boolean isMarginRelative() { return mStart != Integer.MIN_VALUE || mEnd != Integer.MIN_VALUE; }
        private int mLayoutDirection = View.LAYOUT_DIRECTION_LTR;
        public void setLayoutDirection(int d) { mLayoutDirection = d == View.LAYOUT_DIRECTION_RTL ? d : View.LAYOUT_DIRECTION_LTR; }
        public int getLayoutDirection() { return mLayoutDirection; }
        public boolean isLayoutRtl() { return mLayoutDirection == View.LAYOUT_DIRECTION_RTL; }
        /** Start and end margins to left and right, for the direction the view lays out in. */
        @Override public void resolveLayoutDirection(int d) {
            setLayoutDirection(d);
            boolean rtl = isLayoutRtl();
            if (mStart != Integer.MIN_VALUE) { if (rtl) rightMargin = mStart; else leftMargin = mStart; }
            if (mEnd != Integer.MIN_VALUE) { if (rtl) leftMargin = mEnd; else rightMargin = mEnd; }
        }
        // ---- generated by tools/compat/fillmembers.py (MarginLayoutParams): the platform's members this class does not write (signatures only)
        public static final int DEFAULT_MARGIN_RELATIVE = -2147483648;
        public void copyMarginsFrom(android.view.ViewGroup.MarginLayoutParams p0) {}
        public void onDebugDraw(android.view.View p0, android.graphics.Canvas p1, android.graphics.Paint p2) {}
        // ---- end of generated members (MarginLayoutParams)
    }

    private View[] mChildren = new View[12];
    private int mChildrenCount;
    private boolean mClipChildren = true, mClipToPadding = true, mDisallowIntercept, mAddStatesFromChildren, mMotionSplit = true, mChildrenDrawingOrder;
    private int mDescendantFocusability = FOCUS_BEFORE_DESCENDANTS;
    private View mFocused;
    private OnHierarchyChangeListener mOnHierarchy;
    private LayoutAnimationController mLayoutAnimation;
    private android.animation.LayoutTransition mTransition;
    /** Touch targets: the child each pointer went to. */
    private final View[] mTouchTarget = new View[16];
    private int mTouchTargetBits;   /* bit i: pointer id i has a target, or is this group's own */
    private boolean mInterceptedAll;

    public ViewGroup(Context c) { super(c); init(); }
    public ViewGroup(Context c, AttributeSet a) { this(c, a, 0); }
    public ViewGroup(Context c, AttributeSet a, int defStyleAttr) { this(c, a, defStyleAttr, 0); }
    public ViewGroup(Context c, AttributeSet a, int defStyleAttr, int defStyleRes) {
        super(c, a, defStyleAttr, defStyleRes);
        init();
        if (a == null && defStyleAttr == 0 && defStyleRes == 0) return;
        TypedArray t = c.obtainStyledAttributes(a, megler.S.ViewGroup, defStyleAttr, defStyleRes);
        mClipChildren = t.getBoolean(megler.S.ViewGroup_clipChildren, true);
        mClipToPadding = t.getBoolean(megler.S.ViewGroup_clipToPadding, true);
        int df = t.getInt(megler.S.ViewGroup_descendantFocusability, 0);
        mDescendantFocusability = df == 1 ? FOCUS_AFTER_DESCENDANTS : df == 2 ? FOCUS_BLOCK_DESCENDANTS : FOCUS_BEFORE_DESCENDANTS;
        mAddStatesFromChildren = t.getBoolean(megler.S.ViewGroup_addStatesFromChildren, false);
        mMotionSplit = t.getBoolean(megler.S.ViewGroup_splitMotionEvents, true);
        if (t.getBoolean(megler.S.ViewGroup_animateLayoutChanges, false)) mTransition = new android.animation.LayoutTransition();
        t.recycle();
    }
    /** Megler: this group's class has an onDescendantInvalidated of its own, which its descendants' invalidations call
     *  (View.meglerTellParents); and whether any group made so far has one. */
    boolean mMeglerToldOfDescendants;
    static boolean sMeglerAnyToldOfDescendants;
    /* (Android's ViewGroup sets the flag itself: setWillNotDraw is a subclass's to override, and its fields are not there yet.) */
    private void init() {
        meglerWillNotDraw(true);
        if (View.ownsDescendantInvalidated(getClass())) mMeglerToldOfDescendants = sMeglerAnyToldOfDescendants = true;
    }

    // ---- children
    public int getChildCount() { return mChildrenCount; }
    public View getChildAt(int i) { return i < 0 || i >= mChildrenCount ? null : mChildren[i]; }
    public int indexOfChild(View v) { for (int i = 0; i < mChildrenCount; i++) if (mChildren[i] == v) return i; return -1; }
    public void addView(View v) { addView(v, -1); }
    public void addView(View v, int index) {
        if (v == null) throw new IllegalArgumentException("Cannot add a null child view to a ViewGroup");
        LayoutParams p = v.getLayoutParams();
        if (p == null) { p = generateDefaultLayoutParams(); if (p == null) throw new IllegalArgumentException("generateDefaultLayoutParams() cannot return null"); }
        addView(v, index, p);
    }
    public void addView(View v, int w, int h) { LayoutParams p = generateDefaultLayoutParams(); p.width = w; p.height = h; addView(v, -1, p); }
    public void addView(View v, LayoutParams p) { addView(v, -1, p); }
    public void addView(View v, int index, LayoutParams p) {
        requestLayout();
        invalidate(true); // (not the overridable invalidate(): see View.invalidate(boolean))
        addViewInner(v, index, p, false);
    }
    protected boolean addViewInLayout(View v, int index, LayoutParams p) { return addViewInLayout(v, index, p, false); }
    protected boolean addViewInLayout(View v, int index, LayoutParams p, boolean preventRequestLayout) { addViewInner(v, index, p, preventRequestLayout); return true; }
    private void addViewInner(View child, int index, LayoutParams p, boolean preventRequestLayout) {
        if (child.mParent != null) throw new IllegalStateException("The specified child already has a parent. You must call removeView() on the child's parent first.");
        if (!checkLayoutParams(p)) p = generateLayoutParams(p);
        /* Android's: the child's own setLayoutParams, which a view may override (and which asks for its layout) */
        if (preventRequestLayout) child.mLayoutParams = p;
        else child.setLayoutParams(p);
        if (index < 0 || index > mChildrenCount) index = mChildrenCount;
        if (mChildrenCount == mChildren.length) mChildren = java.util.Arrays.copyOf(mChildren, mChildrenCount * 2 + 4);
        System.arraycopy(mChildren, index, mChildren, index + 1, mChildrenCount - index);
        mChildren[index] = child;
        mChildrenCount++;
        child.mParent = this;
        child.meglerSceneParentChanged();
        meglerListInvalid();
        if (child.hasFocus()) requestChildFocus(child, child.findFocus());
        /* (Not while this group's own onAttachedToWindow runs: dispatchAttachedToWindow attaches the child after it.) */
        if (mRoot != null && !mMeglerAttaching) {
            child.dispatchAttachedToWindow(mRoot, getVisibility());
            WindowInsets in = mRoot.insets();
            if (in != null) child.dispatchApplyWindowInsets(in);
        }
        onViewAdded(child);
        if (mOnHierarchy != null) mOnHierarchy.onChildViewAdded(this, child);
    }
    public void onViewAdded(View child) {}
    public void onViewRemoved(View child) {}
    protected void attachViewToParent(View child, int index, LayoutParams p) {
        child.mLayoutParams = p;
        if (index < 0) index = mChildrenCount;
        if (mChildrenCount == mChildren.length) mChildren = java.util.Arrays.copyOf(mChildren, mChildrenCount * 2 + 4);
        System.arraycopy(mChildren, index, mChildren, index + 1, mChildrenCount - index);
        mChildren[index] = child; mChildrenCount++;
        child.mParent = this;
        child.meglerSceneParentChanged();
        meglerListInvalid();
        /* a child detached from its parent stays attached to the window; one that never was joins it now, so the tree stays consistent */
        if (mRoot != null && !mMeglerAttaching && !child.isAttachedToWindow()) child.dispatchAttachedToWindow(mRoot, getVisibility());
        /* Android's (7 and later): this group and its visible children told whether they are shown -- a row RecyclerView puts
           back after a layout hears it is shown, whatever it missed while it was out (see the top of the file) */
        dispatchVisibilityAggregated(isAttachedToWindow() && getWindowVisibility() == VISIBLE && isShown());
    }
    protected void detachViewFromParent(View child) { int i = indexOfChild(child); if (i >= 0) detachViewFromParent(i); }
    protected void detachViewFromParent(int index) { View c = mChildren[index]; removeFromArray(index); if (c != null) c.mParent = null; }
    protected void detachAllViewsFromParent() { for (int i = mChildrenCount - 1; i >= 0; i--) detachViewFromParent(i); }
    protected void removeDetachedView(View child, boolean animate) { if (child.isAttachedToWindow()) child.dispatchDetachedFromWindow(); onViewRemoved(child); }
    private void removeFromArray(int index) {
        System.arraycopy(mChildren, index + 1, mChildren, index, mChildrenCount - index - 1);
        mChildren[--mChildrenCount] = null;
        meglerListInvalid();
    }
    public void removeView(View v) { int i = indexOfChild(v); if (i >= 0) { removeViewInternal(i); requestLayout(); invalidate(true); } }
    public void removeViewInLayout(View v) { int i = indexOfChild(v); if (i >= 0) removeViewInternal(i); }
    public void removeViewsInLayout(int start, int count) { for (int i = start + count - 1; i >= start; i--) removeViewInternal(i); }
    public void removeViewAt(int index) { removeViewInternal(index); requestLayout(); invalidate(true); }
    public void removeViews(int start, int count) { for (int i = start + count - 1; i >= start; i--) removeViewInternal(i); requestLayout(); invalidate(true); }
    public void removeAllViews() { removeAllViewsInLayout(); requestLayout(); invalidate(true); }
    public void removeAllViewsInLayout() { for (int i = mChildrenCount - 1; i >= 0; i--) removeViewInternal(i); }
    private void removeViewInternal(int index) {
        View v = mChildren[index];
        if (v == null) return;
        if (v == mFocused) { v.unFocus(null); clearChildFocus(v); }
        for (int i = 0; i < mTouchTarget.length; i++) if (mTouchTarget[i] == v) { mTouchTarget[i] = null; mTouchTargetBits &= ~(1 << i); }
        /* a child in a view transition (a fragment animating out) leaves the list but stays attached, parented and drawn until endViewTransition */
        boolean transitioning = mTransitioningViews != null && mTransitioningViews.contains(v);
        if (transitioning) { if (mDisappearingChildren == null) mDisappearingChildren = new java.util.ArrayList(); if (!mDisappearingChildren.contains(v)) mDisappearingChildren.add(v); }
        else if (v.isAttachedToWindow()) v.dispatchDetachedFromWindow();
        removeFromArray(index);
        if (!transitioning) v.mParent = null;
        if (mHoverChildren != null && mHoverChildren.remove(v))
            dispatchChildHover(v, mLastHover, MotionEvent.ACTION_HOVER_EXIT);
        onViewRemoved(v);
        if (mOnHierarchy != null) mOnHierarchy.onChildViewRemoved(this, v);
    }
    private java.util.ArrayList<View> mTransitioningViews;
    public void startViewTransition(View v) { if (v.mParent == this) { if (mTransitioningViews == null) mTransitioningViews = new java.util.ArrayList<>(); mTransitioningViews.add(v); } }
    public void endViewTransition(View v) {
        if (mTransitioningViews == null) return;
        mTransitioningViews.remove(v);
        if (mDisappearingChildren != null && mDisappearingChildren.remove(v)) {
            if (v.isAttachedToWindow()) v.dispatchDetachedFromWindow();
            if (v.mParent == this) v.mParent = null;
            invalidate();
        }
    }
    public void clearDisappearingChildren() {
        if (mDisappearingChildren == null) return;
        java.util.ArrayList<?> l = new java.util.ArrayList<>(mDisappearingChildren); mDisappearingChildren.clear();
        for (Object o : l) { View v = (View) o; if (v.isAttachedToWindow()) v.dispatchDetachedFromWindow(); if (v.mParent == this) v.mParent = null; }
        invalidate();
    }
    public void setOnHierarchyChangeListener(OnHierarchyChangeListener l) { mOnHierarchy = l; }
    public void updateViewLayout(View v, LayoutParams p) { if (!checkLayoutParams(p)) throw new IllegalArgumentException("Invalid LayoutParams supplied to " + this); v.setLayoutParams(p); }
    void onSetLayoutParams(View child, LayoutParams p) { requestLayout(); }
    protected boolean checkLayoutParams(LayoutParams p) { return p != null; }
    public LayoutParams generateLayoutParams(AttributeSet attrs) { return new LayoutParams(getContext(), attrs); }
    protected LayoutParams generateLayoutParams(LayoutParams p) { return p; }
    protected LayoutParams generateDefaultLayoutParams() { return new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT); }
    public void bringChildToFront(View child) { int i = indexOfChild(child); if (i >= 0) { removeFromArray(i); addInArray(child, mChildrenCount); requestLayout(); invalidate(); } }
    private void addInArray(View child, int index) { if (mChildrenCount == mChildren.length) mChildren = java.util.Arrays.copyOf(mChildren, mChildrenCount * 2 + 4); System.arraycopy(mChildren, index, mChildren, index + 1, mChildrenCount - index); mChildren[index] = child; mChildrenCount++; meglerListInvalid(); }
    public void setLayoutTransition(android.animation.LayoutTransition t) { mTransition = t; }
    public android.animation.LayoutTransition getLayoutTransition() { return mTransition; }
    public void setLayoutAnimation(LayoutAnimationController c) { mLayoutAnimation = c; }
    public LayoutAnimationController getLayoutAnimation() { return mLayoutAnimation; }
    public void scheduleLayoutAnimation() {}
    public void startLayoutAnimation() {}
    protected boolean canAnimate() { return mLayoutAnimation != null; }
    public void setLayoutAnimationListener(android.view.animation.Animation.AnimationListener l) {}
    public boolean isLayoutSuppressed() { return false; }
    public void suppressLayout(boolean s) {}
    public void setLayoutMode(int m) {}
    public int getLayoutMode() { return LAYOUT_MODE_CLIP_BOUNDS; }
    public void setPersistentDrawingCache(int c) {}
    public void setAlwaysDrawnWithCacheEnabled(boolean e) {}
    public void setAnimationCacheEnabled(boolean e) {}
    public void setChildrenDrawingCacheEnabled(boolean e) {}
    protected void setChildrenDrawingOrderEnabled(boolean e) { mChildrenDrawingOrder = e; }
    protected boolean isChildrenDrawingOrderEnabled() { return mChildrenDrawingOrder; }
    protected int getChildDrawingOrder(int count, int i) { return i; }
    public final int getChildDrawingOrder(int i) { return getChildDrawingOrder(mChildrenCount, i); }
    public void setMotionEventSplittingEnabled(boolean s) { mMotionSplit = s; }
    public boolean isMotionEventSplittingEnabled() { return mMotionSplit; }
    public void setTouchscreenBlocksFocus(boolean b) {}
    public boolean shouldDelayChildPressedState() { return true; }
    public void setTransitionGroup(boolean g) {}
    public boolean isTransitionGroup() { return false; }
    public void setStaticTransformationsEnabled(boolean e) {}
    protected boolean getChildStaticTransformation(View child, android.view.animation.Transformation t) { return false; }

    /*
     * Android's FLAG_PREVENT_DISPATCH_ATTACHED_TO_WINDOW: set while this group's own onAttachedToWindow (and its listeners)
     * run. A child added then is attached by the loop that follows, once, and not by addViewInner as well (see the top of
     * the file).
     */
    private boolean mMeglerAttaching;
    @Override void dispatchAttachedToWindow(megler.ViewRoot root, int visibility) {
        mMeglerAttaching = true;
        try {
            super.dispatchAttachedToWindow(root, visibility);
        } finally {
            mMeglerAttaching = false;
        }
        // (The children as they are now, those its onAttachedToWindow added among them; one a child's attaching took out of
        // this group meanwhile is not this group's to attach.)
        View[] children = java.util.Arrays.copyOf(mChildren, mChildrenCount);
        for (View c : children) if (c.mParent == this) c.dispatchAttachedToWindow(root, visibility);
    }
    /* Android's: the visible children told too (those not visible know already they are not shown). */
    @Override boolean dispatchVisibilityAggregated(boolean isVisible) {
        isVisible = super.dispatchVisibilityAggregated(isVisible);
        for (int i = 0; i < mChildrenCount; i++) if (mChildren[i].getVisibility() == VISIBLE) mChildren[i].dispatchVisibilityAggregated(isVisible);
        return isVisible;
    }
    @Override void dispatchDetachedFromWindow() {
        if (!isAttachedToWindow()) return;
        // (Each child once, as the group has them now: one whose onDetachedFromWindow takes a sibling out of the group left the
        // child after that sibling attached, its index taken, when they were counted as they went.)
        View[] children = java.util.Arrays.copyOf(mChildren, mChildrenCount);
        for (View c : children) if (c.mParent == this) c.dispatchDetachedFromWindow();
        clearDisappearingChildren();
        super.dispatchDetachedFromWindow();
    }
    @Override public void dispatchWindowFocusChanged(boolean f) { super.dispatchWindowFocusChanged(f); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowFocusChanged(f); }
    @Override public void dispatchWindowVisibilityChanged(int v) { super.dispatchWindowVisibilityChanged(v); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowVisibilityChanged(v); }
    @Override public void dispatchVisibilityChanged(View changed, int v) { super.dispatchVisibilityChanged(changed, v); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchVisibilityChanged(changed, v); }
    @Override public void dispatchConfigurationChanged(android.content.res.Configuration c) { super.dispatchConfigurationChanged(c); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchConfigurationChanged(c); }
    @Override public void dispatchSystemUiVisibilityChanged(int v) { super.dispatchSystemUiVisibilityChanged(v); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchSystemUiVisibilityChanged(v); }
    @Override public WindowInsets dispatchApplyWindowInsets(WindowInsets in) {
        WindowInsets r = super.dispatchApplyWindowInsets(in);
        if (r.isConsumed()) return r;
        if (megler.Manifest.targetSdk >= 30) {
            for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchApplyWindowInsets(r);
            return r;
        }
        for (int i = 0; i < mChildrenCount; i++) { r = mChildren[i].dispatchApplyWindowInsets(r); if (r.isConsumed()) break; }
        return r;
    }
    /*
     * Inset animations (the keyboard's, megler.ViewRoot) go down the tree as on Android: this view's callback first, then the
     * children, unless that callback's dispatch mode is DISPATCH_MODE_STOP. (The original's were stubs that stopped at once.)
     */
    private boolean insetsAnimationStops() {
        WindowInsetsAnimation.Callback cb = meglerInsetsAnimationCallback();
        return cb != null && cb.getDispatchMode() == WindowInsetsAnimation.Callback.DISPATCH_MODE_STOP;
    }
    @Override public boolean hasWindowInsetsAnimationCallback() {
        if (super.hasWindowInsetsAnimationCallback()) return true;
        if (insetsAnimationStops()) return false;
        for (int i = 0; i < mChildrenCount; i++) if (mChildren[i].hasWindowInsetsAnimationCallback()) return true;
        return false;
    }
    @Override public void dispatchWindowInsetsAnimationPrepare(WindowInsetsAnimation animation) {
        super.dispatchWindowInsetsAnimationPrepare(animation);
        if (insetsAnimationStops()) return;
        for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowInsetsAnimationPrepare(animation);
    }
    @Override public WindowInsetsAnimation.Bounds dispatchWindowInsetsAnimationStart(WindowInsetsAnimation animation, WindowInsetsAnimation.Bounds bounds) {
        bounds = super.dispatchWindowInsetsAnimationStart(animation, bounds);
        if (insetsAnimationStops()) return bounds;
        for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowInsetsAnimationStart(animation, bounds);
        return bounds;
    }
    @Override public WindowInsets dispatchWindowInsetsAnimationProgress(WindowInsets insets, java.util.List<WindowInsetsAnimation> running) {
        insets = super.dispatchWindowInsetsAnimationProgress(insets, running);
        if (insetsAnimationStops()) return insets;
        for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowInsetsAnimationProgress(insets, running);
        return insets;
    }
    @Override public void dispatchWindowInsetsAnimationEnd(WindowInsetsAnimation animation) {
        super.dispatchWindowInsetsAnimationEnd(animation);
        if (insetsAnimationStops()) return;
        for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchWindowInsetsAnimationEnd(animation);
    }
    void onChildVisibilityChanged(View child, int old, int now) {}
    @Override protected void dispatchSetPressed(boolean p) { for (int i = 0; i < mChildrenCount; i++) { View c = mChildren[i]; if (!p || (!c.isClickable() && !c.isLongClickable())) c.setPressed(p); } }
    @Override protected void dispatchSetSelected(boolean s) { for (int i = 0; i < mChildrenCount; i++) mChildren[i].setSelected(s); }
    @Override protected void dispatchSetActivated(boolean a) { for (int i = 0; i < mChildrenCount; i++) mChildren[i].setActivated(a); }
    @Override public void jumpDrawablesToCurrentState() { super.jumpDrawablesToCurrentState(); for (int i = 0; i < mChildrenCount; i++) mChildren[i].jumpDrawablesToCurrentState(); }
    @Override protected void drawableStateChanged() {
        super.drawableStateChanged();
        for (int i = 0; i < mChildrenCount; i++) { View c = mChildren[i]; if (c.isDuplicateParentStateEnabled()) c.refreshDrawableState(); }
    }
    @Override protected int[] onCreateDrawableState(int extra) {
        if (!mAddStatesFromChildren) return super.onCreateDrawableState(extra);
        int need = 0;
        for (int i = 0; i < mChildrenCount; i++) need += mChildren[i].getDrawableState().length;
        int[] s = super.onCreateDrawableState(extra + need);
        for (int i = 0; i < mChildrenCount; i++) mergeDrawableStates(s, mChildren[i].getDrawableState());
        return s;
    }
    public void childDrawableStateChanged(View child) { if (mAddStatesFromChildren) refreshDrawableState(); }
    public void setAddStatesFromChildren(boolean a) { mAddStatesFromChildren = a; refreshDrawableState(); }
    public boolean addStatesFromChildren() { return mAddStatesFromChildren; }

    @Override protected <T extends View> T findViewTraversal(int id) {
        T me = super.findViewTraversal(id);
        if (me != null) return me;
        for (int i = 0; i < mChildrenCount; i++) { T v = mChildren[i].findViewTraversal(id); if (v != null) return v; }
        return null;
    }
    @Override protected <T extends View> T findViewWithTagTraversal(Object tag) {
        T me = super.findViewWithTagTraversal(tag);
        if (me != null) return me;
        for (int i = 0; i < mChildrenCount; i++) { T v = mChildren[i].findViewWithTagTraversal(tag); if (v != null) return v; }
        return null;
    }
    @Override public void findViewsWithText(ArrayList<View> out, CharSequence t, int flags) { super.findViewsWithText(out, t, flags); for (int i = 0; i < mChildrenCount; i++) mChildren[i].findViewsWithText(out, t, flags); }
    @Override public void addTouchables(ArrayList<View> views) { super.addTouchables(views); for (int i = 0; i < mChildrenCount; i++) if (mChildren[i].getVisibility() == VISIBLE) mChildren[i].addTouchables(views); }

    // ---- measuring helpers
    protected void measureChildren(int ws, int hs) { for (int i = 0; i < mChildrenCount; i++) { View c = mChildren[i]; if (c.getVisibility() != GONE) measureChild(c, ws, hs); } }
    protected void measureChild(View c, int ws, int hs) {
        LayoutParams p = c.getLayoutParams();
        c.measure(getChildMeasureSpec(ws, mPaddingLeft + mPaddingRight, p.width), getChildMeasureSpec(hs, mPaddingTop + mPaddingBottom, p.height));
    }
    protected void measureChildWithMargins(View c, int ws, int wUsed, int hs, int hUsed) {
        MarginLayoutParams p = (MarginLayoutParams) c.getLayoutParams();
        c.measure(getChildMeasureSpec(ws, mPaddingLeft + mPaddingRight + p.leftMargin + p.rightMargin + wUsed, p.width),
                  getChildMeasureSpec(hs, mPaddingTop + mPaddingBottom + p.topMargin + p.bottomMargin + hUsed, p.height));
    }
    public static int getChildMeasureSpec(int spec, int padding, int childDimension) {
        int mode = MeasureSpec.getMode(spec), size = Math.max(0, MeasureSpec.getSize(spec) - padding), rs = 0, rm = 0;
        switch (mode) {
        case MeasureSpec.EXACTLY:
            if (childDimension >= 0) { rs = childDimension; rm = MeasureSpec.EXACTLY; }
            else if (childDimension == LayoutParams.MATCH_PARENT) { rs = size; rm = MeasureSpec.EXACTLY; }
            else if (childDimension == LayoutParams.WRAP_CONTENT) { rs = size; rm = MeasureSpec.AT_MOST; }
            break;
        case MeasureSpec.AT_MOST:
            if (childDimension >= 0) { rs = childDimension; rm = MeasureSpec.EXACTLY; }
            else if (childDimension == LayoutParams.MATCH_PARENT) { rs = size; rm = MeasureSpec.AT_MOST; }
            else if (childDimension == LayoutParams.WRAP_CONTENT) { rs = size; rm = MeasureSpec.AT_MOST; }
            break;
        default:
            if (childDimension >= 0) { rs = childDimension; rm = MeasureSpec.EXACTLY; }
            else { rs = 0; rm = MeasureSpec.UNSPECIFIED; }
        }
        return MeasureSpec.makeMeasureSpec(rs, rm);
    }
    @Override protected abstract void onLayout(boolean changed, int l, int t, int r, int b);
    @Override public void requestLayout() { super.requestLayout(); }
    public void requestTransparentRegion(View child) {}
    public void invalidateChild(View child, Rect r) { invalidate(true); }
    public ViewParent invalidateChildInParent(int[] loc, Rect r) { invalidate(true); return null; }
    public void recomputeViewAttributes(View child) {}
    public boolean getChildVisibleRect(View child, Rect r, Point offset) { return true; }
    public void focusableViewAvailable(View v) {}
    public boolean showContextMenuForChild(View original) { ViewParent parent = getParent(); return parent != null && parent.showContextMenuForChild(original); }
    public boolean showContextMenuForChild(View original, float x, float y) { ViewParent parent = getParent(); return parent != null && parent.showContextMenuForChild(original, x, y); }
    public ActionMode startActionModeForChild(View original, ActionMode.Callback cb) { return null; }
    public void requestDisallowInterceptTouchEvent(boolean d) { mDisallowIntercept = d; if (mParent != null) mParent.requestDisallowInterceptTouchEvent(d); }
    public boolean requestChildRectangleOnScreen(View child, Rect r, boolean immediate) { return false; }
    public boolean requestSendAccessibilityEvent(View child, android.view.accessibility.AccessibilityEvent e) { return false; }
    public void childHasTransientStateChanged(View child, boolean has) {}
    public ViewParent getParentForAccessibility() { return getParent(); }
    public void notifySubtreeAccessibilityStateChanged(View child, View source, int type) {}
    public boolean isTextDirectionResolved() { return true; }
    public boolean isTextAlignmentResolved() { return true; }
    public boolean onStartNestedScroll(View child, View target, int axes) { return false; }
    public void onNestedScrollAccepted(View child, View target, int axes) {}
    public void onStopNestedScroll(View target) {}
    public void onNestedScroll(View target, int dxc, int dyc, int dxu, int dyu) {}
    public void onNestedPreScroll(View target, int dx, int dy, int[] consumed) {}
    public boolean onNestedFling(View target, float vx, float vy, boolean consumed) { return false; }
    public boolean onNestedPreFling(View target, float vx, float vy) { return false; }
    public boolean onNestedPrePerformAccessibilityAction(View target, int action, Bundle args) { return false; }
    public int getNestedScrollAxes() { return 0; }
    public void requestFitSystemWindows() {}
    public boolean onRequestSendAccessibilityEvent(View child, android.view.accessibility.AccessibilityEvent e) { return true; }
    public CharSequence getAccessibilityClassName() { return ViewGroup.class.getName(); }
    public void setClipChildren(boolean c) { mClipChildren = c; invalidate(true); }
    /*
     * A descendant's drawing changed though it invalidated nothing: Compose's graphics layers change their properties -- an
     * alpha, a translation, a scale -- and tell the view's parent so (RenderNodeLayer.triggerRepaint). A layer drawn as a
     * RenderNode of its own (the view hardware accelerated) is drawn with its properties as they are; one Compose drew on a
     * canvas that is not (a bitmap's, or with the flag no-view-lists) has them in the view's list. The view's list is
     * recorded again either way: little for Compose, whose layers it draws by reference. The original's ViewParent did
     * nothing, and what Compose faded in, moved or scrolled stayed on the screen as it had been: Spotify's screens stayed
     * empty or drawn in part (packages 544 and 545, where only the place on the screen was drawn again).
     */
    @Override public void onDescendantInvalidated(View child, View target) {
        View v = target != null ? target : child;
        if (v == null) return;
        v.meglerInvalidateQuietly();
        // (And on up, as Android's: a parent above with one of its own -- Compose's AndroidViewHolder -- is told; View.meglerDirty.)
        View.meglerTellParents(this, v);
    }
    public boolean getClipChildren() { return mClipChildren; }
    public void setClipToPadding(boolean c) { mClipToPadding = c; invalidate(true); }
    public boolean getClipToPadding() { return mClipToPadding; }
    public int getDescendantFocusability() { return mDescendantFocusability; }
    public void setDescendantFocusability(int f) { mDescendantFocusability = f; }

    // ---- focus
    public void requestChildFocus(View child, View focused) {
        if (mDescendantFocusability == FOCUS_BLOCK_DESCENDANTS) return;
        if (mFocused != null && mFocused != child) mFocused.unFocus(focused);
        mFocused = child;
        if (mParent != null) mParent.requestChildFocus(this, focused);
    }
    public void clearChildFocus(View child) { mFocused = null; if (mParent != null) mParent.clearChildFocus(this); }
    public View getFocusedChild() { return mFocused; }
    @Override public boolean hasFocus() { return isFocused() || mFocused != null; }
    @Override public View findFocus() { if (isFocused()) return this; return mFocused != null ? mFocused.findFocus() : null; }
    @Override public boolean hasFocusable() { if (getVisibility() != VISIBLE) return false; if (isFocusable()) return true; for (int i = 0; i < mChildrenCount; i++) if (mChildren[i].hasFocusable()) return true; return false; }
    @Override void unFocus(View newFocus) { if (mFocused != null) { mFocused.unFocus(newFocus); mFocused = null; } super.unFocus(newFocus); }
    @Override public void clearFocus() { if (mFocused != null) { View f = mFocused; f.clearFocus(); } super.clearFocus(); }
    @Override public boolean requestFocus(int dir, Rect prev) {
        switch (mDescendantFocusability) {
        case FOCUS_BLOCK_DESCENDANTS: return super.requestFocus(dir, prev);
        case FOCUS_BEFORE_DESCENDANTS: return super.requestFocus(dir, prev) || onRequestFocusInDescendants(dir, prev);
        default: return onRequestFocusInDescendants(dir, prev) || super.requestFocus(dir, prev);
        }
    }
    protected boolean onRequestFocusInDescendants(int dir, Rect prev) {
        for (int i = 0; i < mChildrenCount; i++) { View c = mChildren[i]; if (c.getVisibility() == VISIBLE && c.requestFocus(dir, prev)) return true; }
        return false;
    }
    @Override public void addFocusables(ArrayList<View> views, int dir, int mode) {
        if (mDescendantFocusability != FOCUS_AFTER_DESCENDANTS) super.addFocusables(views, dir, mode);
        if (mDescendantFocusability != FOCUS_BLOCK_DESCENDANTS) for (int i = 0; i < mChildrenCount; i++) if (mChildren[i].getVisibility() == VISIBLE) mChildren[i].addFocusables(views, dir, mode);
        if (mDescendantFocusability == FOCUS_AFTER_DESCENDANTS) super.addFocusables(views, dir, mode);
    }
    public View focusSearch(View focused, int dir) {
        if (mParent != null) return mParent.focusSearch(focused, dir);
        ArrayList<View> all = new ArrayList<>(); addFocusables(all, dir);
        int i = all.indexOf(focused);
        if (all.isEmpty()) return null;
        if (dir == FOCUS_FORWARD || dir == FOCUS_DOWN || dir == FOCUS_RIGHT) return all.get(Math.min(all.size() - 1, i + 1));
        return all.get(Math.max(0, i - 1));
    }

    // The marker is recorded in this group's list, not the indicator's list.
    android.widget.ImageView mMeglerRefreshIndicator;
    android.graphics.drawable.Drawable mMeglerRefreshDrawable;
    boolean mMeglerRefreshRunning;
    private View[] mDrawChildren;
    private int[] mDrawOrder;
    private boolean mDrawSnapshotInUse;

    // ---- drawing
    @Override protected void dispatchDraw(Canvas c) {
        int save = c.save();
        if (mClipToPadding) c.clipRect(mScrollX + mPaddingLeft, mScrollY + mPaddingTop, mScrollX + getWidth() - mPaddingRight, mScrollY + getHeight() - mPaddingBottom);
        android.widget.ImageView refreshIndicator = megler.SwipeRefreshTarget.findIndicator(this);
        mMeglerRefreshIndicator = refreshIndicator;
        mMeglerRefreshDrawable = refreshIndicator != null ? refreshIndicator.getDrawable() : null;
        mMeglerRefreshRunning = mMeglerRefreshDrawable instanceof android.graphics.drawable.Animatable
                && ((android.graphics.drawable.Animatable) mMeglerRefreshDrawable).isRunning();
        if (refreshIndicator != null && getWidth() > 0 && getHeight() > 0) {
            int flags = (isEnabled() ? megler.Gfx.CONTROL_ENABLED : 0)
                    | (refreshIndicator.getVisibility() == VISIBLE ? megler.Gfx.CONTROL_CHECKED : 0)
                    | (mMeglerRefreshRunning ? megler.Gfx.CONTROL_ACTIVE : 0);
            c.drawAuroraNativeControl(megler.Gfx.CONTROL_REFRESH_TARGET, mScrollX, mScrollY,
                    getWidth(), getHeight(), 0, 0, flags, System.identityHashCode(this));
        }
        int n = mChildrenCount;
        boolean reusable = !mDrawSnapshotInUse;
        View[] kids;
        int[] idx;
        if (reusable) {
            if (mDrawChildren == null || mDrawChildren.length < mChildren.length) {
                mDrawChildren = new View[mChildren.length];
                mDrawOrder = new int[mChildren.length];
            }
            kids = mDrawChildren;
            idx = mDrawOrder;
            mDrawSnapshotInUse = true;
        } else {
            // A child can synchronously draw this group again; its outer snapshot must remain intact.
            kids = new View[mChildren.length];
            idx = new int[n];
        }
        System.arraycopy(mChildren, 0, kids, 0, n);
        try {
            boolean order = mChildrenDrawingOrder;
            // children with a higher Z draw later
            for (int i = 0; i < n; i++) idx[i] = order ? getChildDrawingOrder(n, i) : i;
            boolean anyZ = false;
            for (int i = 0; i < n; i++) if (kids[idx[i]] != null && kids[idx[i]].getZ() != 0) { anyZ = true; break; }
            if (anyZ) {
                // Stable insertion sort avoids boxing; child lists are usually already ordered by Z.
                for (int i = 1; i < n; i++) {
                    int child = idx[i], j = i - 1;
                    float z = kids[child].getZ();
                    while (j >= 0 && Float.compare(kids[idx[j]].getZ(), z) > 0) { idx[j + 1] = idx[j]; j--; }
                    idx[j + 1] = child;
                }
            }
            for (int i = 0; i < n; i++) {
                View child = kids[idx[i]];
                if (child == null) continue;
                if (child.getVisibility() == VISIBLE || child.getAnimation() != null) drawChild(c, child, getDrawingTime());
            }
            if (mDisappearingChildren != null && !mDisappearingChildren.isEmpty())
                for (Object o : mDisappearingChildren.toArray()) drawChild(c, (View) o, getDrawingTime());
        } finally {
            java.util.Arrays.fill(kids, 0, n, null);
            if (reusable) mDrawSnapshotInUse = false;
        }
        if (refreshIndicator != null && getWidth() > 0 && getHeight() > 0)
            c.drawAuroraNativeControl(megler.Gfx.CONTROL_REFRESH_TARGET_END, mScrollX, mScrollY,
                    getWidth(), getHeight(), 0, 0, 0, System.identityHashCode(this));
        c.restoreToCount(save);
        // Developer options' Show layout bounds (megler.PhoneSettings), as Android's ViewGroup.onDebugDraw draws them
        if (megler.PhoneSettings.debugLayout()) meglerDebugDraw(c, kids, n);
    }
    private static android.graphics.Paint sDebugBounds, sDebugCorners;
    /* Each child shown: its bounds in red, and its corners marked in blue, 8 dp long (Android's DEBUG_CORNERS_COLOR). */
    private void meglerDebugDraw(Canvas c, View[] kids, int n) {
        float dp = getResources().getDisplayMetrics().density;
        if (sDebugBounds == null) {
            android.graphics.Paint b = new android.graphics.Paint(), k = new android.graphics.Paint();
            b.setStyle(android.graphics.Paint.Style.STROKE);
            b.setColor(0xFFFF0000);
            k.setStyle(android.graphics.Paint.Style.FILL);
            k.setColor(0xFF3F7FFF);
            sDebugBounds = b;
            sDebugCorners = k;
        }
        sDebugBounds.setStrokeWidth(Math.max(1f, dp));
        float len = 8 * dp, w = Math.max(1f, 2 * dp);
        for (int i = 0; i < n; i++) {
            View v = kids[i];
            if (v == null || v.getVisibility() != VISIBLE) continue;
            float l = v.getLeft(), t = v.getTop(), r = v.getRight() - 1, b = v.getBottom() - 1;
            c.drawRect(l, t, r, b, sDebugBounds);
            float cl = Math.min(len, (r - l) / 2), ct = Math.min(len, (b - t) / 2);
            c.drawRect(l, t, l + cl, t + w, sDebugCorners); c.drawRect(l, t, l + w, t + ct, sDebugCorners);
            c.drawRect(r - cl, t, r, t + w, sDebugCorners); c.drawRect(r - w, t, r, t + ct, sDebugCorners);
            c.drawRect(l, b - w, l + cl, b, sDebugCorners); c.drawRect(l, b - ct, l + w, b, sDebugCorners);
            c.drawRect(r - cl, b - w, r, b, sDebugCorners); c.drawRect(r - w, b - ct, r, b, sDebugCorners);
        }
    }
    protected boolean drawChild(Canvas c, View child, long time) { child.drawFromParent(c, this); return false; }
    public long getDrawingTime() { return android.os.SystemClock.uptimeMillis(); }
    @Override public void draw(Canvas c) { computeScroll(); super.draw(c); }
    void computeScrollTree() { computeScroll(); for (int i = 0; i < mChildrenCount; i++) if (mChildren[i] instanceof ViewGroup) ((ViewGroup) mChildren[i]).computeScrollTree(); else mChildren[i].computeScroll(); }

    // ---- touch
    public boolean onInterceptTouchEvent(MotionEvent e) { return false; }
    public boolean onInterceptHoverEvent(MotionEvent e) { return false; }
    private java.util.ArrayList<View> mHoverChildren;
    private MotionEvent mLastHover;
    private boolean mHoveredSelf;
    private int mHoverDispatch;

    private boolean dispatchChildHover(View child, MotionEvent event, int action) {
        MotionEvent local = toChild(event, child);
        local.setAction(action);
        return child.dispatchGenericMotionEvent(local);
    }

    private boolean dispatchSelfHover(MotionEvent event, int action) {
        MotionEvent local = MotionEvent.obtain(event);
        local.setAction(action);
        return super.dispatchHoverEvent(local);
    }

    @Override public boolean dispatchHoverEvent(MotionEvent e) {
        final int action = e.getActionMasked();
        final int dispatch = ++mHoverDispatch;
        java.util.ArrayList<View> previous = mHoverChildren;
        mLastHover = action == MotionEvent.ACTION_HOVER_EXIT ? null : MotionEvent.obtain(e);
        mHoverChildren = null;
        boolean handled = false;
        if (action != MotionEvent.ACTION_HOVER_EXIT && !onInterceptHoverEvent(e)) {
            // A hover listener may add or remove a child during dispatch.
            View[] children = meglerTouchOrder();
            for (int i = children.length - 1; i >= 0 && !handled && dispatch == mHoverDispatch; i--) {
                View child = children[i];
                if (child == null || child.mParent != this ||
                        (child.getVisibility() != VISIBLE && child.getAnimation() == null) ||
                        !isTransformedTouchPointInView(e.getX(), e.getY(), child, null)) continue;
                boolean continuing = previous != null && previous.remove(child);
                if (mHoverChildren == null) mHoverChildren = new java.util.ArrayList<>();
                mHoverChildren.add(child);
                if (!continuing && action == MotionEvent.ACTION_HOVER_MOVE)
                    handled = dispatchChildHover(child, e, MotionEvent.ACTION_HOVER_ENTER);
                if (dispatch == mHoverDispatch && mHoverChildren != null && mHoverChildren.contains(child))
                    handled |= dispatchChildHover(child, e, action);
            }
        }
        if (previous != null) {
            for (View child : previous) {
                boolean exited = dispatchChildHover(child, e, MotionEvent.ACTION_HOVER_EXIT);
                if (action == MotionEvent.ACTION_HOVER_EXIT) handled |= exited;
            }
            if (dispatch != mHoverDispatch) return handled;
        }
        boolean hoverSelf = !handled && action != MotionEvent.ACTION_HOVER_EXIT;
        boolean wasSelf = mHoveredSelf;
        mHoveredSelf = hoverSelf;
        if (wasSelf && !hoverSelf) handled |= dispatchSelfHover(e, MotionEvent.ACTION_HOVER_EXIT);
        if (hoverSelf) {
            if (!wasSelf && action == MotionEvent.ACTION_HOVER_MOVE)
                handled = dispatchSelfHover(e, MotionEvent.ACTION_HOVER_ENTER);
            if (dispatch == mHoverDispatch) handled |= dispatchSelfHover(e, action);
        }
        return handled;
    }

    private static final float[] sPt = new float[2];
    /** Whether (x, y) in this group's coordinates falls in the child, and the point in the child's coordinates. */
    protected boolean isTransformedTouchPointInView(float x, float y, View child, PointF outLocal) {
        float[] p = { x + mScrollX - child.mLeft, y + mScrollY - child.mTop };
        if (!child.hasIdentityMatrix()) child.inverseMatrix().mapPoints(p);
        boolean in = p[0] >= 0 && p[1] >= 0 && p[0] < child.getWidth() && p[1] < child.getHeight();
        if (outLocal != null) outLocal.set(p[0], p[1]);
        return in;
    }
    private MotionEvent toChild(MotionEvent e, View child) {
        MotionEvent c = MotionEvent.obtain(e);
        c.offsetLocation(mScrollX - child.mLeft, mScrollY - child.mTop);
        if (!child.hasIdentityMatrix()) c.transform(child.inverseMatrix());
        return c;
    }
    /* The flag trace-touch, read once. */
    private static Boolean sTraceTouch;
    private static boolean traceTouch() {
        if (sTraceTouch == null) sTraceTouch = megler.Native.flag("trace-touch");
        return sTraceTouch;
    }
    private static String touchName(View v) {
        String n = v.getClass().getName();
        int id = v.getId();
        return n.substring(n.lastIndexOf('.') + 1) + (id != NO_ID ? "#" + Integer.toHexString(id) : "") + (v.isClickable() ? " clickable" : "")
            + (v.isEnabled() ? "" : " disabled");
    }
    /*
     * The children in the order a pointer looks at them, the last first: Android's buildTouchDispatchChildList
     * (buildOrderedChildList). With a child raised -- a Z of its own, its elevation and translationZ -- they are ordered by
     * Z, children of one Z in their drawing order (getChildDrawingOrder where the group has one); with none, the drawing
     * order alone. As dispatchDraw draws them: the child drawn over the others is the one a touch reaches first.
     */
    private View[] meglerTouchOrder() {
        final int n = mChildrenCount;
        final boolean custom = isChildrenDrawingOrderEnabled();
        View[] out = new View[n];
        boolean anyZ = false;
        for (int i = 0; i < n; i++) {
            out[i] = mChildren[custom ? getChildDrawingOrder(n, i) : i];
            if (out[i] != null && out[i].getZ() != 0) anyZ = true;
        }
        // (stable, as Android's insertion: the same Z keeps the drawing order)
        if (anyZ && n > 1) java.util.Arrays.sort(out, (a, b) -> Float.compare(a == null ? 0 : a.getZ(), b == null ? 0 : b.getZ()));
        return out;
    }
    private boolean dispatchToChild(MotionEvent e, View child, boolean cancel, int idBits) {
        MotionEvent t = idBits != -1 && mMotionSplit ? e.split(idBits) : MotionEvent.obtain(e);
        if (cancel) t.setAction(MotionEvent.ACTION_CANCEL);
        if (child == null) { boolean h = super.dispatchTouchEvent(t); return h; }
        t.offsetLocation(mScrollX - child.mLeft, mScrollY - child.mTop);
        if (!child.hasIdentityMatrix()) t.transform(child.inverseMatrix());
        return child.dispatchTouchEvent(t);
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        int am = e.getActionMasked();
        if (am == MotionEvent.ACTION_DOWN) { cancelAllTargets(e); mDisallowIntercept = false; mInterceptedAll = false; }
        if (mInterceptedAll) {
            boolean h = super.dispatchTouchEvent(e);
            if (am == MotionEvent.ACTION_UP || am == MotionEvent.ACTION_CANCEL) mInterceptedAll = false;
            return h;
        }
        boolean intercept = false;
        if (am == MotionEvent.ACTION_DOWN || mTouchTargetBits != 0) intercept = !mDisallowIntercept && onInterceptTouchEvent(e);
        else intercept = true;   /* nothing below took the stream: this group handles it */
        if (intercept) {
            cancelAllTargets(e);
            mInterceptedAll = true;
            boolean h = super.dispatchTouchEvent(e);
            if (am == MotionEvent.ACTION_UP || am == MotionEvent.ACTION_CANCEL) mInterceptedAll = false;
            return h;
        }
        boolean handled = false;
        if (am == MotionEvent.ACTION_DOWN || am == MotionEvent.ACTION_POINTER_DOWN) {
            int ai = e.getActionIndex(), id = e.getPointerId(ai);
            float x = e.getX(ai), y = e.getY(ai);
            View target = null;
            // a pointer down where a child already has pointers joins that child (split touches); otherwise the topmost child under it
            View[] order = meglerTouchOrder();
            for (int i = order.length - 1; i >= 0 && target == null; i--) {
                View c = order[i];
                if (c == null || (c.getVisibility() != VISIBLE && c.getAnimation() == null)) continue;
                if (!isTransformedTouchPointInView(x, y, c, null)) continue;
                int bits = bitsOf(c) | (1 << id);
                if (dispatchToChild(e, c, false, mMotionSplit ? bits : -1)) { target = c; }
                if (traceTouch()) android.util.Log.d("Touch", touchName(this) + " at " + (int) x + "," + (int) y + ": " + touchName(c) + " "
                    + c.getLeft() + "," + c.getTop() + " " + c.getWidth() + "x" + c.getHeight() + (target == c ? " took it" : " did not"));
            }
            if (target == null && traceTouch()) android.util.Log.d("Touch", touchName(this) + " at " + (int) x + "," + (int) y + ": no child took it");
            if (target != null) {
                if (id < 16) mTouchTarget[id] = target;
                mTouchTargetBits |= 1 << id;
                handled = true;
                // the other pointers already going to that child got this event too (the split event carried them)
                return true;
            }
            if (am == MotionEvent.ACTION_DOWN) {
                // nobody below: this group itself
                handled = super.dispatchTouchEvent(e);
                if (handled) mInterceptedAll = true;
                return handled;
            }
            // pointer down with no child for it: give it to the child that has the first pointer
            View first = null;
            for (int i = 0; i < 16; i++) if (mTouchTarget[i] != null) { first = mTouchTarget[i]; break; }
            if (first != null) { if (id < 16) mTouchTarget[id] = first; mTouchTargetBits |= 1 << id; return dispatchToChild(e, first, false, mMotionSplit ? bitsOf(first) : -1); }
            return false;
        }
        // moves, ups and cancels: to each child with pointers in the event
        ArrayList<View> done = new ArrayList<>();
        for (int i = 0; i < 16; i++) {
            View c = mTouchTarget[i];
            if (c == null || done.contains(c)) continue;
            done.add(c);
            int bits = bitsOf(c);
            if (mMotionSplit) {
                // only if one of its pointers is in this event
                boolean has = false;
                for (int p = 0; p < e.getPointerCount(); p++) if ((bits & (1 << e.getPointerId(p))) != 0) has = true;
                if (!has) continue;
            }
            handled |= dispatchToChild(e, c, am == MotionEvent.ACTION_CANCEL, mMotionSplit ? bits : -1);
        }
        if (am == MotionEvent.ACTION_UP || am == MotionEvent.ACTION_CANCEL) clearTargets();
        else if (am == MotionEvent.ACTION_POINTER_UP) { int id = e.getPointerId(e.getActionIndex()); if (id < 16) { mTouchTarget[id] = null; mTouchTargetBits &= ~(1 << id); } }
        return handled;
    }
    private int bitsOf(View c) { int b = 0; for (int i = 0; i < 16; i++) if (mTouchTarget[i] == c) b |= 1 << i; return b; }
    private void clearTargets() { java.util.Arrays.fill(mTouchTarget, null); mTouchTargetBits = 0; }
    private void cancelAllTargets(MotionEvent e) {
        ArrayList<View> done = new ArrayList<>();
        for (int i = 0; i < 16; i++) { View c = mTouchTarget[i]; if (c != null && !done.contains(c)) { done.add(c); dispatchToChild(e, c, true, -1); } }
        clearTargets();
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (isFocused()) return super.dispatchKeyEvent(e);
        if (mFocused != null && mFocused.dispatchKeyEvent(e)) return true;
        return super.dispatchKeyEvent(e);
    }
    @Override public boolean dispatchKeyEventPreIme(KeyEvent e) { return mFocused != null ? mFocused.dispatchKeyEventPreIme(e) : super.dispatchKeyEventPreIme(e); }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        // (Hovering: through dispatchHoverEvent, below, as View's dispatchGenericMotionEvent sends it.)
        if (meglerIsHover(e)) return super.dispatchGenericMotionEvent(e);
        // An event of no pointer -- a joystick's, a game controller's sticks -- goes to the focused view, as Android's
        // dispatchGenericFocusedEvent sends it: it went to whatever lay under (0, 0).
        if (!e.isFromSource(InputDevice.SOURCE_CLASS_POINTER)) {
            if (isFocused() || mFocused == null) return super.dispatchGenericMotionEvent(e);
            return mFocused.dispatchGenericMotionEvent(e) || super.dispatchGenericMotionEvent(e);
        }
        float x = e.getX(), y = e.getY();
        View[] order = meglerTouchOrder();
        for (int i = order.length - 1; i >= 0; i--) {
            View c = order[i];
            if (c == null || c.getVisibility() != VISIBLE || !isTransformedTouchPointInView(x, y, c, null)) continue;
            if (c.dispatchGenericMotionEvent(toChild(e, c))) return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }

    // ---- state
    @Override protected void dispatchSaveInstanceState(SparseArray<Parcelable> c) { super.dispatchSaveInstanceState(c); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchSaveInstanceState(c); }
    @Override protected void dispatchRestoreInstanceState(SparseArray<Parcelable> c) { super.dispatchRestoreInstanceState(c); for (int i = 0; i < mChildrenCount; i++) mChildren[i].dispatchRestoreInstanceState(c); }
    @Override protected void dispatchFreezeSelfOnly(SparseArray<Parcelable> c) { super.dispatchSaveInstanceState(c); }
    @Override protected void dispatchThawSelfOnly(SparseArray<Parcelable> c) { super.dispatchRestoreInstanceState(c); }
    public void offsetDescendantRectToMyCoords(View d, Rect r) { offsetRect(d, r, true); }
    public void offsetRectIntoDescendantCoords(View d, Rect r) { offsetRect(d, r, false); }
    private void offsetRect(View d, Rect r, boolean toMe) {
        View v = d;
        while (v != null && v != this) {
            int dx = v.mLeft - (v.mParent != null ? v.mParent.mScrollX : 0), dy = v.mTop - (v.mParent != null ? v.mParent.mScrollY : 0);
            if (toMe) r.offset(dx, dy); else r.offset(-dx, -dy);
            v = v.mParent;
        }
    }
    public void transformMatrixToGlobalMegler(Matrix m) { transformMatrixToGlobal(m); }
    @Override public boolean dispatchUnhandledMove(View f, int dir) { return mFocused != null && mFocused.dispatchUnhandledMove(f, dir); }
    public void setTouchscreenBlocksFocusMegler(boolean b) {}
    public static int getChildMeasureSpecMegler(int s, int p, int d) { return getChildMeasureSpec(s, p, d); }
    public void dispatchStartTemporaryDetachMegler() {}
    public boolean shouldDelayChildPressedStateMegler() { return shouldDelayChildPressedState(); }
    @Override public ViewGroupOverlay getOverlay() {
        if (mOverlay == null) { mOverlay = new ViewGroupOverlay(getContext(), this); if (mRoot != null) mOverlay.meglerAttached(mRoot); }
        return (ViewGroupOverlay) mOverlay;
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    protected static final int FLAG_DISALLOW_INTERCEPT = 524288;
    public static int LAYOUT_MODE_DEFAULT;
    protected java.util.ArrayList mDisappearingChildren;
    protected int mGroupFlags;
    protected android.view.ViewGroup.OnHierarchyChangeListener mOnHierarchyChangeListener;
    protected int mPersistentDrawingCache;
    public void addChildrenForAccessibility(java.util.ArrayList p0) {}
    public void addExtraDataToAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo p0, java.lang.String p1, android.os.Bundle p2) {}
    public void addKeyboardNavigationClusters(java.util.Collection p0, int p1) {}
    public void addTransientView(android.view.View p0, int p1) {}
    protected void attachLayoutAnimationParameters(android.view.View p0, android.view.ViewGroup.LayoutParams p1, int p2, int p3) {}
    public java.util.ArrayList buildTouchDispatchChildList() { return new java.util.ArrayList(); }
    public void captureTransitioningViews(java.util.List p0) {}
    protected void cleanupLayoutState(android.view.View child) {
        child.mPrivateFlags &= ~View.PFLAG_FORCE_LAYOUT;
    }
    public android.graphics.Bitmap createSnapshot(android.view.ViewDebug.CanvasProvider p0, boolean p1) { return null; }
    protected void debug(int p0) {}
    protected void destroyHardwareResources() {}
    public boolean dispatchActivityResult(java.lang.String p0, int p1, int p2, android.content.Intent p3) { return false; }
    public void dispatchCreateViewTranslationRequest(java.util.Map p0, int[] p1, android.view.translation.TranslationCapability p2, java.util.List p3) {}
    public void dispatchDisplayHint(int p0) {}
    protected boolean dispatchGenericFocusedEvent(android.view.MotionEvent p0) { return false; }
    protected boolean dispatchGenericPointerEvent(android.view.MotionEvent p0) { return false; }
    protected void dispatchGetDisplayList() {}
    public void dispatchPointerCaptureChanged(boolean p0) {}
    public void dispatchProvideAutofillStructure(android.view.ViewStructure p0, int p1) {}
    public void dispatchProvideContentCaptureStructure() {}
    public void dispatchProvideStructure(android.view.ViewStructure p0) {}
    public void dispatchScrollCaptureSearch(android.graphics.Rect p0, android.graphics.Point p1, java.util.function.Consumer p2) {}
    public void dispatchWindowSystemUiVisiblityChanged(int p0) {}
    protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
    public void findAutofillableViewsByTraversal(java.util.List p0) {}
    public void findNamedViews(java.util.Map p0) {}
    public android.window.OnBackInvokedDispatcher findOnBackInvokedDispatcherForChild(android.view.View p0, android.view.View p1) { return null; }
    public android.view.View findViewByAccessibilityIdTraversal(int p0) { return null; }
    public android.view.View findViewByAutofillIdTraversal(int p0) { return null; }
    protected android.view.View findViewByPredicateTraversal(java.util.function.Predicate p0, android.view.View p1) { return null; }
    public boolean getChildLocalHitRegion(android.view.View p0, android.graphics.Region p1, android.graphics.Matrix p2, boolean p3) { return false; }
    public boolean getChildVisibleRect(android.view.View p0, android.graphics.Rect p1, android.graphics.Point p2, boolean p3) { return false; }
    public android.view.animation.Animation.AnimationListener getLayoutAnimationListener() { return null; }
    public int getPersistentDrawingCache() { return 0; }
    public boolean getTouchscreenBlocksFocus() { return false; }
    public android.view.View getTransientView(int p0) { return null; }
    public int getTransientViewCount() { return 0; }
    public int getTransientViewIndex(int p0) { return 0; }
    protected boolean hasHoveredChild() { return false; }
    protected void internalSetPadding(int p0, int p1, int p2, int p3) {}
    public boolean isAlwaysDrawnWithCacheEnabled() { return false; }
    public boolean isAnimationCacheEnabled() { return false; }
    protected boolean isChildrenDrawnWithCacheEnabled() { return (megler.Fill.get(meglerFill, "ChildrenDrawnWithCacheEnabled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "ChildrenDrawnWithCacheEnabled") : false); }
    public boolean isShowingContextMenuWithCoords() { return false; }
    public void makeFrameworkOptionalFitsSystemWindows() {}
    @Override public void makeOptionalFitsSystemWindows() { super.makeOptionalFitsSystemWindows(); for (int i = 0; i < mChildrenCount; i++) mChildren[i].makeOptionalFitsSystemWindows(); }
    public void notifySubtreeAccessibilityStateChangedIfNeeded() {}
    protected void onDebugDraw(android.graphics.Canvas p0) {}
    protected void onDebugDrawMargins(android.graphics.Canvas p0, android.graphics.Paint p1) {}
    public void onDescendantUnbufferedRequested() {}
    public boolean onRequestSendAccessibilityEventInternal(android.view.View p0, android.view.accessibility.AccessibilityEvent p1) { return false; }
    protected boolean pointInHoveredChild(android.view.MotionEvent p0) { return false; }
    public void propagateRequestedFrameRate(float p0, boolean p1) {}
    public void removeTransientView(android.view.View p0) {}
    public void requestTransitionStart(android.animation.LayoutTransition p0) {}
    protected void resetResolvedDrawables() {}
    public void resetResolvedLayoutDirection() {}
    public void resetResolvedPadding() {}
    public void resetResolvedTextAlignment() {}
    public void resetResolvedTextDirection() {}
    public void resetSubtreeAutofillIds() {}
    protected void resolveDrawables() {}
    public boolean resolveLayoutDirection() { return false; }
    public void resolveLayoutParams() {}
    public void resolvePadding() {}
    public boolean resolveRtlPropertiesIfNeeded() { return false; }
    public boolean resolveTextAlignment() { return false; }
    public boolean resolveTextDirection() { return false; }
    public boolean restoreFocusInCluster(int p0) { return false; }
    public boolean restoreFocusNotInCluster() { return false; }
    protected void setChildrenDrawnWithCacheEnabled(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "ChildrenDrawnWithCacheEnabled", Boolean.valueOf(p0)); }
    public void setRequestedFrameRate(float p0) {}
    public void subtractObscuredTouchableRegion(android.graphics.Region p0, android.view.View p1) {}
    public void transformPointToViewLocal(float[] p0, android.view.View p1) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.view.ViewGroup p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    // ---- end of generated nested classes
}
