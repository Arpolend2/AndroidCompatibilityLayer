// Overlay of core/framework/src/android/view/View.java (tools/build-framework.sh).
// It differs in what an invalidation tells the window, and in a child the window's partial drawing does not reach.
//  - invalidate(), invalidate(Rect), invalidate(l, t, r, b), invalidateDrawable and invalidateParent pass a rectangle up to
//    the window (meglerDirty): this view's box, the rectangle asked for (in content coordinates, as Android's), the box with
//    the drawable's bounds, or this view's box as its parent draws it. On the way up the rectangle goes through each view's
//    transform, its position and its parent's scrolling, and is clipped where a parent clips its children; a rectangle that
//    is clipped away, or a view that is not visible (Android's skipInvalidate), asks for nothing. A view with an Animation on
//    the way asks for the whole window, since its transformation is known only while it is drawn. But a view that draws
//    through a list of its own and is invalidated whole -- invalidate(), a rectangle round all of it, invalidateDrawable --
//    asks for no rectangle: what changed in it is left to the frame walk (meglerDefer, megler.Gfx.damage), as Android's
//    renderer finds it node by node.
//  - drawFromParent skips a child whose box lies outside the canvas's clip while the window draws only part of itself.
//  - drawFromParent has the screen's canvas (megler.ViewRoot.ScreenCanvas) say the child's size while the child draws: on
//    Android a view draws into a display list of its own size (its RenderNode's RecordingCanvas, hardware acceleration
//    being on for every app written for Android 4 or later), so an onDraw or a dispatchDraw that reads canvas.getWidth()
//    and getHeight() is given the view's. Here every view draws into the one canvas of the screen, and was given the
//    screen's size: VK mp3 mod's QR scanner frame, which rounds its corners with a rounded rectangle of the canvas's size
//    and draws a marker at each corner in a layer of that size turned about its middle, rounded the screen's corners and
//    drew its markers off the screen, and made a layer of the whole screen in every frame of the camera.
//  - setScrollContainer is kept and isScrollContainer says it (the original said false whatever was set). ViewRoot asks it
//    when a window's softInputMode leaves to the system whether the keyboard resizes or pans it, as Android's window
//    manager does: a window with a scroll container is resized.
//  - meglerWillNotDraw, which the original does not have: setWillNotDraw's flag, set without calling it, for ViewGroup's
//    constructor (overlaid; see there).
//  - setRenderEffect is kept, and drawFromParent draws a view whose effect blurs into a layer that is put onto what is under
//    it blurred (Canvas.meglerSaveLayerBlur, the shell's save_layer_blur), at the view's alpha. The original did nothing with
//    it, and Instagram's sign-up screen, pastel patches blurred into one another, was hard-edged bands.
//  - makeOptionalFitsSystemWindows is kept (ViewGroup's passes it to the children), and a view so marked that fits system
//    windows applies no insets while its window is laid out under the bars: SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or
//    _LAYOUT_HIDE_NAVIGATION, or the decor not fitting (Window.meglerDecorFits), as Android's default content insets applier
//    decides (ViewRootImpl's sDefaultContentInsetsApplier). AppCompat marks its own content root so (FitWindowsLinearLayout,
//    fitsSystemWindows in its layout). The original did nothing with it, and that root kept Instagram's content off both
//    bars while Instagram, laid out under them, kept off them too: an empty band at the top and at the bottom of its feed.
//  - setRevealClip is kept, and drawFromParent clips the view to its circle, as Android's RenderNode does for a circular
//    reveal (ViewAnimationUtils, overlaid). The original did nothing with it.
//  - A view clipped to its outline and drawn through a list of its own is clipped by its own node, as Android's RenderNode
//    clips it, the outline worked out as the view's list is recorded (meglerNodeOutline); drawFromParent clipped the parent's
//    list to it, worked out before the view was drawn: a background set after the layout had no bounds yet, and WhatsApp's
//    card with its "Accept and continue" button in it was never drawn.
//  - android:transitionName is read from the layout and the style, as Android's View reads it (the table of the attributes
//    a view reads, megler.S.View, has not got it: sViewAttrs). The original knew only what setTransitionName was given, and
//    a fragment transaction given a shared element named in its layout threw "Unique transitionNames are required for all
//    sharedElements": Citymapper ended so as a place's page opened (0.1.0.690).
//
// Why. The original's invalidate asked the window to be drawn again whole, and the window cleared the screen and drew every
// view, so a blinking cursor cost a whole screen. ViewRoot (overlaid) now keeps each window's dirty rectangle and draws only
// that, as Android's software rendering does (ViewRootImpl's mDirty, invalidateChildInParent). On the phone Apktool M drew
// the whole screen in every frame because an AnimationDrawable in its closed drawer, off the screen, invalidated: on Android
// that rectangle is clipped away on its way up and nothing is drawn.
//
// And setPadding and setPaddingRelative each set the padding themselves (meglerSetPadding, as Android's internalSetPadding),
// where setPaddingRelative called setPadding: a view of an app's own that overrides setPadding to call setPaddingRelative
// called itself until the stack ran out (Avito's text field, com.avito.android.lib.design.input.Input, as its layout was
// inflated).
//
// And dispatchDetachedFromWindow leaves the view's View.animate() animation running, as Android's does; the original
// cancelled it, which told its listener the animation's end inside whatever took the view out of the window. RecyclerView's
// layout removes a stale child it has taken from its scrap (removeDetachedView) and then unscraps it (androidx's
// Recycler.tryGetViewHolderForPositionByDeadline); the item animator's listener, told the end in between, had recycled the
// child already (RecyclerView's removeAnimatingView: no longer a child, so unscrapped), and the unscrap met null. Spotify's
// Now Playing carousel, whose covers its item animator fades out through View.animate(), ended so at a track change
// (0.1.0.678).
//
// And setBackgroundDrawable, setForeground and the constructor (a layout's background) make the view the drawable's callback
// last, after its state, visibility and tint are set, as Android's do ("Set callback last, since the view may still be
// initializing"): what those do to the drawable -- a state list choosing its child, a gradient changing its colour, each of
// which invalidates itself -- reaches no view. The original made the view the callback first, and the view's
// invalidateDrawable was called from inside setBackground.
// Facebook builds its tab bar's tabs on a worker thread (a view of its own whose invalidateDrawable asserts the main thread,
// a state list for its background), and the assertion ended the app as its main tabs came up: "This operation must be run
// on UI thread." (0.1.0.681).
//
// And a view hears whether it is shown (onVisibilityAggregated) as Android's does: true as it is attached to the window
// shown, false as it is detached from it, and the subtree of a view whose visibility changes in a window told through
// dispatchVisibilityAggregated (ViewGroup: its visible children); the view's background and foreground drawables made
// visible or not by it, and ImageView's drawable (ImageView's own). It was never called: a drawable never heard that its
// view left the window. Messenger's network drawables (Facebook's AsyncDrawable) wait for setVisible(false) to let their
// pictures go and said, once collected, "wasn't hidden before it was GC'd. Please call setVisible(false, ___ ) in
// View.onDetachedFromWindow()"; Litho's LithoView takes its visibility hint from it.
// isShown is Android's too: a view without a parent is shown only as its window's root. RecyclerView takes its rows out of
// itself for each layout (detachViewFromParent), puts back those it keeps (attachViewToParent, which tells them they are shown
// again: see the overlay's ViewGroup) and removes the others (removeDetachedView). Taken out so, a row was still "shown" here,
// so it heard that it was not as it left the window, where Android tells it nothing; Litho's LithoView, told so, stops
// mounting and keeps what it has mounted (unbound) at its detach, where on Android it unmounts it. Messenger's chat list
// (0.1.0.687) lost its pictures once views heard onVisibilityAggregated.
//
// And drawFromParent asks the view's animation as Android's applyLegacyAnimation does, with the scale (getTransformation's
// three arguments, which an animation of an app's own may be written for), and takes what its listener did meanwhile: a set
// tells its listener inside that call (AnimationSet). A listener that ended the view's transition there -- androidx's
// fragments and react-native-screens end a leaving view's so, ViewGroup.endViewTransition -- has taken the view from its
// parent and from the window: it is not drawn into that parent's list any more, and no list of its own is recorded for it.
// (An animation such a listener starts on the view at the set's end is cleared with the set, as Android's
// finishAnimatingView clears whatever the view has then.)
//
// And dispatchAttachedToWindow does nothing for a view attached to that window already, and detaches one attached to another
// first: each onAttachedToWindow is followed by an onDetachedFromWindow before the next, as views that set something up there
// and tear it down at their detach expect (react-native-screens' TabsContainer throws at a second setup; see the overlay's
// ViewGroup, issue #22). Everything else is the original's, unchanged.
package android.view;

import android.animation.StateListAnimator;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Resources;
import android.content.res.TypedArray;
import android.graphics.*;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Parcelable;
import android.util.AttributeSet;
import android.util.SparseArray;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.Animation;
import android.view.animation.Transformation;
import java.util.ArrayList;

/**
 * A view, as Android has it: measured, laid out and drawn by its window's root (megler.ViewRoot), which draws the whole tree into one
 * bitmap with a Canvas each frame something changed. Transforms, alpha and clipping are applied by the parent as it draws its children.
 */
public class View implements Drawable.Callback, KeyEvent.Callback {
    public static final int VISIBLE = 0, INVISIBLE = 4, GONE = 8, NO_ID = -1, FOCUSABLE = 1, NOT_FOCUSABLE = 0, FOCUSABLE_AUTO = 16;
    public static final int SYSTEM_UI_FLAG_VISIBLE = 0, SYSTEM_UI_FLAG_LOW_PROFILE = 1, SYSTEM_UI_FLAG_HIDE_NAVIGATION = 2, SYSTEM_UI_FLAG_FULLSCREEN = 4,
        SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR = 16, SYSTEM_UI_FLAG_LAYOUT_STABLE = 256, SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION = 512,
        SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN = 1024, SYSTEM_UI_FLAG_IMMERSIVE = 2048, SYSTEM_UI_FLAG_IMMERSIVE_STICKY = 4096,
        SYSTEM_UI_FLAG_LIGHT_STATUS_BAR = 8192, STATUS_BAR_HIDDEN = 1, STATUS_BAR_VISIBLE = 0, SYSTEM_UI_LAYOUT_FLAGS = 1536;
    public static final int LAYER_TYPE_NONE = 0, LAYER_TYPE_SOFTWARE = 1, LAYER_TYPE_HARDWARE = 2, HAPTIC_FEEDBACK_ENABLED = 1;
    public static final int MEASURED_SIZE_MASK = 0x00ffffff, MEASURED_STATE_MASK = 0xff000000, MEASURED_HEIGHT_STATE_SHIFT = 16, MEASURED_STATE_TOO_SMALL = 0x01000000;
    public static final int LAYOUT_DIRECTION_LTR = 0, LAYOUT_DIRECTION_RTL = 1, LAYOUT_DIRECTION_INHERIT = 2, LAYOUT_DIRECTION_LOCALE = 3;
    public static final int TEXT_ALIGNMENT_INHERIT = 0, TEXT_ALIGNMENT_GRAVITY = 1, TEXT_ALIGNMENT_TEXT_START = 2, TEXT_ALIGNMENT_TEXT_END = 3,
        TEXT_ALIGNMENT_CENTER = 4, TEXT_ALIGNMENT_VIEW_START = 5, TEXT_ALIGNMENT_VIEW_END = 6;
    public static final int TEXT_DIRECTION_INHERIT = 0, TEXT_DIRECTION_FIRST_STRONG = 1, TEXT_DIRECTION_ANY_RTL = 2, TEXT_DIRECTION_LTR = 3, TEXT_DIRECTION_RTL = 4, TEXT_DIRECTION_LOCALE = 5;
    public static final int OVER_SCROLL_ALWAYS = 0, OVER_SCROLL_IF_CONTENT_SCROLLS = 1, OVER_SCROLL_NEVER = 2;
    public static final int SCROLLBARS_INSIDE_OVERLAY = 0, SCROLLBARS_INSIDE_INSET = 0x01000000, SCROLLBARS_OUTSIDE_OVERLAY = 0x02000000, SCROLLBARS_OUTSIDE_INSET = 0x03000000,
        SCROLLBAR_POSITION_DEFAULT = 0, SCROLLBAR_POSITION_LEFT = 1, SCROLLBAR_POSITION_RIGHT = 2, SCROLL_AXIS_NONE = 0, SCROLL_AXIS_HORIZONTAL = 1, SCROLL_AXIS_VERTICAL = 2,
        SCROLL_INDICATOR_TOP = 1, SCROLL_INDICATOR_BOTTOM = 2, SCROLL_INDICATOR_LEFT = 4, SCROLL_INDICATOR_RIGHT = 8, SCROLL_INDICATOR_START = 16, SCROLL_INDICATOR_END = 32;
    public static final int FOCUS_BACKWARD = 1, FOCUS_FORWARD = 2, FOCUS_LEFT = 17, FOCUS_UP = 33, FOCUS_RIGHT = 66, FOCUS_DOWN = 130,
        FOCUSABLES_ALL = 0, FOCUSABLES_TOUCH_MODE = 1;
    public static final int IMPORTANT_FOR_ACCESSIBILITY_AUTO = 0, IMPORTANT_FOR_ACCESSIBILITY_YES = 1, IMPORTANT_FOR_ACCESSIBILITY_NO = 2,
        IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS = 4, ACCESSIBILITY_LIVE_REGION_NONE = 0, ACCESSIBILITY_LIVE_REGION_POLITE = 1, ACCESSIBILITY_LIVE_REGION_ASSERTIVE = 2;
    public static final int IMPORTANT_FOR_AUTOFILL_AUTO = 0, IMPORTANT_FOR_AUTOFILL_YES = 1, IMPORTANT_FOR_AUTOFILL_NO = 2, IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS = 8,
        AUTOFILL_TYPE_NONE = 0, AUTOFILL_TYPE_TEXT = 1;
    public static final int DRAG_FLAG_GLOBAL = 256, SCREEN_STATE_OFF = 0, SCREEN_STATE_ON = 1, NO_ID_ = -1;
    public static final int DRAWING_CACHE_QUALITY_AUTO = 0, DRAWING_CACHE_QUALITY_LOW = 0x00080000, DRAWING_CACHE_QUALITY_HIGH = 0x00100000;
    public static final int[] EMPTY_STATE_SET = {}, ENABLED_STATE_SET = { android.R.attr.state_enabled }, PRESSED_STATE_SET = { android.R.attr.state_pressed },
        SELECTED_STATE_SET = { android.R.attr.state_selected }, FOCUSED_STATE_SET = { android.R.attr.state_focused }, WINDOW_FOCUSED_STATE_SET = { android.R.attr.state_window_focused },
        ENABLED_FOCUSED_STATE_SET = { android.R.attr.state_enabled, android.R.attr.state_focused }, PRESSED_ENABLED_STATE_SET = { android.R.attr.state_pressed, android.R.attr.state_enabled };
    public static final android.util.Property<View, Float> ALPHA = new FloatProp("alpha") { public void setValue(View v, float f) { v.setAlpha(f); } public Float get(View v) { return v.getAlpha(); } };
    public static final android.util.Property<View, Float> TRANSLATION_X = new FloatProp("translationX") { public void setValue(View v, float f) { v.setTranslationX(f); } public Float get(View v) { return v.getTranslationX(); } };
    public static final android.util.Property<View, Float> TRANSLATION_Y = new FloatProp("translationY") { public void setValue(View v, float f) { v.setTranslationY(f); } public Float get(View v) { return v.getTranslationY(); } };
    public static final android.util.Property<View, Float> TRANSLATION_Z = new FloatProp("translationZ") { public void setValue(View v, float f) { v.setTranslationZ(f); } public Float get(View v) { return v.getTranslationZ(); } };
    public static final android.util.Property<View, Float> X = new FloatProp("x") { public void setValue(View v, float f) { v.setX(f); } public Float get(View v) { return v.getX(); } };
    public static final android.util.Property<View, Float> Y = new FloatProp("y") { public void setValue(View v, float f) { v.setY(f); } public Float get(View v) { return v.getY(); } };
    public static final android.util.Property<View, Float> Z = new FloatProp("z") { public void setValue(View v, float f) { v.setZ(f); } public Float get(View v) { return v.getZ(); } };
    public static final android.util.Property<View, Float> ROTATION = new FloatProp("rotation") { public void setValue(View v, float f) { v.setRotation(f); } public Float get(View v) { return v.getRotation(); } };
    public static final android.util.Property<View, Float> ROTATION_X = new FloatProp("rotationX") { public void setValue(View v, float f) { v.setRotationX(f); } public Float get(View v) { return v.getRotationX(); } };
    public static final android.util.Property<View, Float> ROTATION_Y = new FloatProp("rotationY") { public void setValue(View v, float f) { v.setRotationY(f); } public Float get(View v) { return v.getRotationY(); } };
    public static final android.util.Property<View, Float> SCALE_X = new FloatProp("scaleX") { public void setValue(View v, float f) { v.setScaleX(f); } public Float get(View v) { return v.getScaleX(); } };
    public static final android.util.Property<View, Float> SCALE_Y = new FloatProp("scaleY") { public void setValue(View v, float f) { v.setScaleY(f); } public Float get(View v) { return v.getScaleY(); } };
    private static abstract class FloatProp extends android.util.FloatProperty<View> { FloatProp(String n) { super(n); } }

    public interface OnTouchListener { boolean onTouch(View v, MotionEvent e); }
    public interface OnKeyListener { boolean onKey(View v, int code, KeyEvent e); }
    public interface OnClickListener { void onClick(View v); }
    public interface OnLongClickListener { boolean onLongClick(View v);
        // ---- generated by tools/compat/fillmembers.py (OnLongClickListener): the platform's members this class does not write (signatures only)
        default boolean onLongClickUseDefaultHapticFeedback(android.view.View p0) { return false; }
        // ---- end of generated members (OnLongClickListener)
    }
    public interface OnContextClickListener { boolean onContextClick(View v); }
    public interface OnGenericMotionListener { boolean onGenericMotion(View v, MotionEvent e); }
    public interface OnHoverListener { boolean onHover(View v, MotionEvent e); }
    public interface OnFocusChangeListener { void onFocusChange(View v, boolean focus); }
    public interface OnSystemUiVisibilityChangeListener { void onSystemUiVisibilityChange(int v); }
    public interface OnLayoutChangeListener { void onLayoutChange(View v, int l, int t, int r, int b, int ol, int ot, int or, int ob); }
    public interface OnApplyWindowInsetsListener { WindowInsets onApplyWindowInsets(View v, WindowInsets i); }
    public interface OnAttachStateChangeListener { void onViewAttachedToWindow(View v); void onViewDetachedFromWindow(View v); }
    public interface OnCreateContextMenuListener { void onCreateContextMenu(ContextMenu m, View v, ContextMenu.ContextMenuInfo info); }
    public interface OnDragListener { boolean onDrag(View v, DragEvent e); }
    public interface OnScrollChangeListener { void onScrollChange(View v, int x, int y, int ox, int oy); }
    public interface OnCapturedPointerListener { boolean onCapturedPointer(View v, MotionEvent e); }
    public interface OnUnhandledKeyEventListener { boolean onUnhandledKeyEvent(View v, KeyEvent e); }
    public static class BaseSavedState extends android.view.AbsSavedState {
        public BaseSavedState(Parcelable superState) { super(superState); }
        public BaseSavedState(android.os.Parcel source) { super(source); }
        public BaseSavedState(android.os.Parcel source, ClassLoader loader) { super(source, loader); }
        public static final Parcelable.Creator<BaseSavedState> CREATOR = new Parcelable.ClassLoaderCreator<BaseSavedState>() {
            public BaseSavedState createFromParcel(android.os.Parcel in) { return new BaseSavedState(in); }
            public BaseSavedState createFromParcel(android.os.Parcel in, ClassLoader loader) { return new BaseSavedState(in, loader); }
            public BaseSavedState[] newArray(int n) { return new BaseSavedState[n]; }
        };
        // ---- generated by tools/compat/fillmembers.py (BaseSavedState): the platform's members this class does not write (signatures only)
        // ---- end of generated members (BaseSavedState)
    }
    public static class AccessibilityDelegate {
        public void sendAccessibilityEvent(View h, int t) {}
        public boolean performAccessibilityAction(View h, int a, Bundle args) { return false; }
        public void onInitializeAccessibilityNodeInfo(View h, AccessibilityNodeInfo i) { h.onInitializeAccessibilityNodeInfo(i); }
        public void onInitializeAccessibilityEvent(View h, android.view.accessibility.AccessibilityEvent e) {}
        public void onPopulateAccessibilityEvent(View h, android.view.accessibility.AccessibilityEvent e) {}
        public boolean dispatchPopulateAccessibilityEvent(View h, android.view.accessibility.AccessibilityEvent e) { return false; }
        public boolean onRequestSendAccessibilityEvent(ViewGroup h, View c, android.view.accessibility.AccessibilityEvent e) { return true; }
        public android.view.accessibility.AccessibilityNodeProvider getAccessibilityNodeProvider(View h) { return null; }
        public void sendAccessibilityEventUnchecked(View h, android.view.accessibility.AccessibilityEvent e) {}
        public void addExtraDataToAccessibilityNodeInfo(View h, AccessibilityNodeInfo i, String k, Bundle b) {}
        // ---- generated by tools/compat/fillmembers.py (AccessibilityDelegate): the platform's members this class does not write (signatures only)
        public android.view.accessibility.AccessibilityNodeInfo createAccessibilityNodeInfo(android.view.View p0) {
            return p0.createAccessibilityNodeInfoInternal();
        }
        // ---- end of generated members (AccessibilityDelegate)
    }
    public static class MeasureSpec {
        public static final int UNSPECIFIED = 0, EXACTLY = 0x40000000, AT_MOST = 0x80000000;
        private static final int MODE_MASK = 0xC0000000;
        public static int makeMeasureSpec(int size, int mode) { return (size & ~MODE_MASK) | (mode & MODE_MASK); }
        public static int makeSafeMeasureSpec(int size, int mode) { return mode == UNSPECIFIED ? 0 : makeMeasureSpec(size, mode); }
        public static int getMode(int spec) { return spec & MODE_MASK; }
        public static int getSize(int spec) { return spec & ~MODE_MASK; }
        public static String toString(int spec) { int m = getMode(spec); return "MeasureSpec: " + (m == EXACTLY ? "EXACTLY " : m == AT_MOST ? "AT_MOST " : "UNSPECIFIED ") + getSize(spec); }
    }

    // ---- private flags
    static final int PFLAG_FORCE_LAYOUT = 1, PFLAG_LAYOUT_REQUIRED = 2, PFLAG_DIRTY = 4, PFLAG_PRESSED = 8, PFLAG_SELECTED = 16, PFLAG_ACTIVATED = 32,
        PFLAG_FOCUSED = 64, PFLAG_HOVERED = 128, PFLAG_DRAWABLE_STATE_DIRTY = 256, PFLAG_WILL_NOT_DRAW = 512, PFLAG_HAS_PIVOT = 1024, PFLAG_PREPRESSED = 2048,
        PFLAG_CLIP_TO_OUTLINE = 4096, PFLAG_DUPLICATE_PARENT_STATE = 8192, PFLAG_SAVE_DISABLED = 16384;

    protected Context mContext;
    ViewGroup mParent;
    megler.ViewRoot mRoot;
    int mPrivateFlags = PFLAG_FORCE_LAYOUT | PFLAG_DRAWABLE_STATE_DIRTY;
    private int mID = NO_ID;
    private Object mTag;
    private SparseArray<Object> mKeyedTags;
    protected int mLeft, mTop, mRight, mBottom;
    protected int mScrollX, mScrollY;
    protected int mPaddingLeft, mPaddingTop, mPaddingRight, mPaddingBottom;
    private int mUserPaddingStart = Integer.MIN_VALUE, mUserPaddingEnd = Integer.MIN_VALUE;
    private int mMinWidth, mMinHeight;
    private int mMeasuredWidth, mMeasuredHeight, mOldWidthSpec = Integer.MIN_VALUE, mOldHeightSpec = Integer.MIN_VALUE;
    protected ViewGroup.LayoutParams mLayoutParams;
    private int mVisibility = VISIBLE;
    private boolean mEnabled = true, mClickable, mLongClickable, mContextClickable, mFocusable, mFocusableInTouchMode, mHapticEnabled = true, mSoundEnabled = true,
        mKeepScreenOn, mFitsSystemWindows, mHasPerformedLongPress, mInLayout, mIgnoreNextUp;
    private Drawable mBackground, mForeground;
    private boolean mMeglerPlatformBackground;
    private ColorStateList mBackgroundTint;
    private PorterDuff.Mode mBackgroundTintMode;
    private int mForegroundGravity = Gravity.FILL;
    private float mAlpha = 1, mTranslationX, mTranslationY, mTranslationZ, mElevation, mScaleX = 1, mScaleY = 1, mRotation, mRotationX, mRotationY, mPivotX, mPivotY;
    private Matrix mMatrix, mInverse;
    private boolean mMatrixDirty = true;
    private ViewOutlineProvider mOutlineProvider = ViewOutlineProvider.BACKGROUND;
    private CharSequence mContentDescription, mTooltip, mAccessibilityPaneTitle;
    private boolean mAccessibilityHeading;
    private static final java.util.concurrent.atomic.AtomicInteger sAccessibilityViewId = new java.util.concurrent.atomic.AtomicInteger(1);
    private static final java.util.concurrent.atomic.AtomicBoolean sAccessibilitySemanticsLogged = new java.util.concurrent.atomic.AtomicBoolean();
    private final int mAccessibilityViewId = sAccessibilityViewId.getAndIncrement();
    private int mSystemUiVisibility, mLayoutDirection = LAYOUT_DIRECTION_LTR, mTextAlignment = TEXT_ALIGNMENT_GRAVITY, mTextDirection, mOverScrollMode = OVER_SCROLL_IF_CONTENT_SCROLLS,
        mImportantForAccessibility, mScrollIndicators, mLabelFor = NO_ID, mNextFocusDown = NO_ID, mNextFocusUp = NO_ID, mNextFocusLeft = NO_ID, mNextFocusRight = NO_ID, mNextFocusForward = NO_ID;
    private boolean mVerticalScrollBar, mHorizontalScrollBar;
    int mWindowAttachCount;
    private Animation mAnimation;
    private final Transformation mAnimTx = new Transformation();
    private ViewPropertyAnimator mAnimator;
    private StateListAnimator mStateListAnimator;
    private int[] mDrawableState;
    private TouchDelegate mTouchDelegate;
    private float mNativeMenuClickX = Float.NaN, mNativeMenuClickY = Float.NaN;
    private float mNativeMenuDispatchX = Float.NaN, mNativeMenuDispatchY = Float.NaN;
    private boolean mNativeMenuClickPointPending, mNativeMenuDispatchingUp;
    private AccessibilityDelegate mAccessibilityDelegate;
    private ViewTreeObserver mFloatingObserver;
    private WindowInsets mLastInsets;
    private Rect mClipBounds;
    private float[] mRevealClip;                   /* setRevealClip's circle: its centre and radius, or null */
    private int mLayerType;
    private Paint mLayerPaint;
    private android.graphics.RenderEffect mRenderEffect;
    private String mTransitionName;
    private Object mAutofillHints;

    // ---- listeners
    private OnTouchListener mOnTouch;
    private OnKeyListener mOnKey;
    OnClickListener mOnClick;
    private OnLongClickListener mOnLongClick;
    private OnContextClickListener mOnContextClick;
    private OnGenericMotionListener mOnGeneric;
    private OnHoverListener mOnHover;
    private OnFocusChangeListener mOnFocusChange;
    private OnApplyWindowInsetsListener mOnApplyInsets;
    private OnScrollChangeListener mOnScrollChange;
    private OnSystemUiVisibilityChangeListener mOnSystemUi;
    private OnCreateContextMenuListener mOnContextMenu;
    private OnDragListener mOnDrag;
    private ArrayList<OnLayoutChangeListener> mOnLayoutChange;
    private ArrayList<OnAttachStateChangeListener> mOnAttach;
    private ArrayList<OnUnhandledKeyEventListener> mOnUnhandledKey;

    // ---- construction
    public View(Context c) {
        mContext = c;
        if (c == null) throw new NullPointerException("Context must not be null");
    }
    public View(Context c, AttributeSet attrs) { this(c, attrs, 0); }
    public View(Context c, AttributeSet attrs, int defStyleAttr) { this(c, attrs, defStyleAttr, 0); }
    public View(Context c, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        this(c);
        if (attrs == null && defStyleAttr == 0 && defStyleRes == 0) return;
        TypedArray a = c.obtainStyledAttributes(attrs, sViewAttrs, defStyleAttr, defStyleRes);
        try { readViewAttributes(a); } finally { a.recycle(); }
    }
    /* The attributes a view reads: megler.S.View, and after them android:transitionName, which that table has not. */
    private static final int[] sViewAttrs = java.util.Arrays.copyOf(megler.S.View, megler.S.View.length + 1);
    private static final int sTransitionNameAt = megler.S.View.length;
    static { sViewAttrs[sTransitionNameAt] = android.R.attr.transitionName; }
    private void readViewAttributes(TypedArray a) {
        int pad = -1, pl = -1, pt = -1, pr = -1, pb = -1, ph = -1, pv = -1, ps = Integer.MIN_VALUE, pe = Integer.MIN_VALUE;
        float tx = 0, ty = 0, tz = 0, rot = 0, rx = 0, ry = 0, sx = 1, sy = 1;
        for (int i = 0, n = a.getIndexCount(); i < n; i++) {
            int at = a.getIndex(i);
            if (at == sTransitionNameAt) { mTransitionName = a.getString(at); continue; }
            switch (at) {
            case megler.S.View_id: mID = a.getResourceId(at, NO_ID); break;
            case megler.S.View_tag: mTag = a.getText(at); break;
            case megler.S.View_background: mBackground = a.getDrawable(at); break;
            case megler.S.View_padding: pad = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingLeft: pl = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingTop: pt = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingRight: pr = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingBottom: pb = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingStart: ps = a.getDimensionPixelSize(at, Integer.MIN_VALUE); break;
            case megler.S.View_paddingEnd: pe = a.getDimensionPixelSize(at, Integer.MIN_VALUE); break;
            case megler.S.View_paddingHorizontal: ph = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_paddingVertical: pv = a.getDimensionPixelSize(at, -1); break;
            case megler.S.View_visibility: { int v = a.getInt(at, 0); mVisibility = v == 1 ? INVISIBLE : v == 2 ? GONE : VISIBLE; break; }
            case megler.S.View_alpha: mAlpha = a.getFloat(at, 1); break;
            case megler.S.View_clickable: mClickable = a.getBoolean(at, false); break;
            case megler.S.View_longClickable: mLongClickable = a.getBoolean(at, false); break;
            case megler.S.View_contextClickable: mContextClickable = a.getBoolean(at, false); break;
            case megler.S.View_focusable: { android.util.TypedValue v = a.peekValue(at); mFocusable = v != null && v.data != 0; break; }
            case megler.S.View_focusableInTouchMode: mFocusableInTouchMode = a.getBoolean(at, false); if (mFocusableInTouchMode) mFocusable = true; break;
            case megler.S.View_enabled: mEnabled = a.getBoolean(at, true); break;
            case megler.S.View_minWidth: mMinWidth = a.getDimensionPixelSize(at, 0); break;
            case megler.S.View_minHeight: mMinHeight = a.getDimensionPixelSize(at, 0); break;
            case megler.S.View_translationX: tx = a.getDimension(at, 0); break;
            case megler.S.View_translationY: ty = a.getDimension(at, 0); break;
            case megler.S.View_translationZ: tz = a.getDimension(at, 0); break;
            case megler.S.View_elevation: mElevation = a.getDimension(at, 0); break;
            case megler.S.View_rotation: rot = a.getFloat(at, 0); break;
            case megler.S.View_rotationX: rx = a.getFloat(at, 0); break;
            case megler.S.View_rotationY: ry = a.getFloat(at, 0); break;
            case megler.S.View_scaleX: sx = a.getFloat(at, 1); break;
            case megler.S.View_scaleY: sy = a.getFloat(at, 1); break;
            case megler.S.View_transformPivotX: setPivotX(a.getDimension(at, 0)); break;
            case megler.S.View_transformPivotY: setPivotY(a.getDimension(at, 0)); break;
            case megler.S.View_contentDescription: mContentDescription = a.getText(at); break;
            case megler.S.View_tooltipText: mTooltip = a.getText(at); break;
            case megler.S.View_foreground: mForeground = a.getDrawable(at); break;
            case megler.S.View_foregroundGravity: mForegroundGravity = a.getInt(at, Gravity.FILL); break;
            case megler.S.View_backgroundTint: mBackgroundTint = a.getColorStateList(at); break;
            case megler.S.View_backgroundTintMode: mBackgroundTintMode = parseTintMode(a.getInt(at, -1)); break;
            case megler.S.View_fitsSystemWindows: mFitsSystemWindows = a.getBoolean(at, false); break;
            case megler.S.View_clipToOutline: if (a.getBoolean(at, false)) mPrivateFlags |= PFLAG_CLIP_TO_OUTLINE; break;
            case megler.S.View_keepScreenOn: mKeepScreenOn = a.getBoolean(at, false); break;
            case megler.S.View_soundEffectsEnabled: mSoundEnabled = a.getBoolean(at, true); break;
            case megler.S.View_hapticFeedbackEnabled: mHapticEnabled = a.getBoolean(at, true); break;
            case megler.S.View_saveEnabled: if (!a.getBoolean(at, true)) mPrivateFlags |= PFLAG_SAVE_DISABLED; break;
            case megler.S.View_duplicateParentState: if (a.getBoolean(at, false)) mPrivateFlags |= PFLAG_DUPLICATE_PARENT_STATE; break;
            case megler.S.View_textAlignment: mTextAlignment = a.getInt(at, TEXT_ALIGNMENT_GRAVITY); break;
            case megler.S.View_textDirection: mTextDirection = a.getInt(at, 0); break;
            case megler.S.View_overScrollMode: mOverScrollMode = a.getInt(at, OVER_SCROLL_IF_CONTENT_SCROLLS); break;
            case megler.S.View_importantForAccessibility: mImportantForAccessibility = a.getInt(at, 0); break;
            case megler.S.View_scrollX: mScrollX = a.getDimensionPixelOffset(at, 0); break;
            case megler.S.View_scrollY: mScrollY = a.getDimensionPixelOffset(at, 0); break;
            case megler.S.View_scrollbars: { int s = a.getInt(at, 0); mHorizontalScrollBar = (s & 0x100) != 0; mVerticalScrollBar = (s & 0x200) != 0; break; }
            case megler.S.View_nextFocusDown: mNextFocusDown = a.getResourceId(at, NO_ID); break;
            case megler.S.View_nextFocusUp: mNextFocusUp = a.getResourceId(at, NO_ID); break;
            case megler.S.View_nextFocusLeft: mNextFocusLeft = a.getResourceId(at, NO_ID); break;
            case megler.S.View_nextFocusRight: mNextFocusRight = a.getResourceId(at, NO_ID); break;
            case megler.S.View_onClick: {
                final String handler = a.getString(at);
                if (handler != null) setOnClickListener(new DeclaredOnClickListener(this, handler));
                break;
            }
            case megler.S.View_outlineProvider: { int o = a.getInt(at, 0); mOutlineProvider = o == 1 ? null : o == 2 ? ViewOutlineProvider.BOUNDS : o == 3 ? ViewOutlineProvider.PADDED_BOUNDS : ViewOutlineProvider.BACKGROUND; break; }
            }
        }
        if (pad >= 0) { mPaddingLeft = mPaddingTop = mPaddingRight = mPaddingBottom = pad; }
        else {
            if (ph >= 0) { mPaddingLeft = mPaddingRight = ph; }
            if (pv >= 0) { mPaddingTop = mPaddingBottom = pv; }
            if (pl >= 0) mPaddingLeft = pl;
            if (pt >= 0) mPaddingTop = pt;
            if (pr >= 0) mPaddingRight = pr;
            if (pb >= 0) mPaddingBottom = pb;
            if (ps != Integer.MIN_VALUE) { mPaddingLeft = ps; mUserPaddingStart = ps; }
            if (pe != Integer.MIN_VALUE) { mPaddingRight = pe; mUserPaddingEnd = pe; }
        }
        if (mBackground != null) {
            Rect p = new Rect();
            if (mBackground.getPadding(p) && pad < 0) {
                if (pl < 0 && ph < 0 && ps == Integer.MIN_VALUE) mPaddingLeft = p.left;
                if (pt < 0 && pv < 0) mPaddingTop = p.top;
                if (pr < 0 && ph < 0 && pe == Integer.MIN_VALUE) mPaddingRight = p.right;
                if (pb < 0 && pv < 0) mPaddingBottom = p.bottom;
            }
            applyBackgroundTint();
            mBackground.setCallback(this);
        }
        if (mForeground != null) mForeground.setCallback(this);
        mTranslationX = tx; mTranslationY = ty; mTranslationZ = tz; mRotation = rot; mRotationX = rx; mRotationY = ry; mScaleX = sx; mScaleY = sy;
        mMatrixDirty = true;
    }
    static PorterDuff.Mode parseTintMode(int v) {
        switch (v) { case 3: return PorterDuff.Mode.SRC_OVER; case 5: return PorterDuff.Mode.SRC_IN; case 9: return PorterDuff.Mode.SRC_ATOP;
        case 14: return PorterDuff.Mode.MULTIPLY; case 15: return PorterDuff.Mode.SCREEN; case 16: return PorterDuff.Mode.ADD; default: return null; }
    }
    private static final class DeclaredOnClickListener implements OnClickListener {
        private final View mHost; private final String mName; private java.lang.reflect.Method mMethod; private Context mCtx;
        DeclaredOnClickListener(View host, String name) { mHost = host; mName = name; }
        public void onClick(View v) {
            if (mMethod == null) {
                for (Context c = mHost.getContext(); c != null; c = c instanceof android.content.ContextWrapper ? ((android.content.ContextWrapper) c).getBaseContext() : null) {
                    try { mMethod = c.getClass().getMethod(mName, View.class); mCtx = c; break; } catch (NoSuchMethodException e) {}
                    if (!(c instanceof android.content.ContextWrapper) || ((android.content.ContextWrapper) c).getBaseContext() == c) break;
                }
                if (mMethod == null) throw new IllegalStateException("Could not find method " + mName + "(View) in a parent or ancestor Context for android:onClick attribute");
            }
            try { mMethod.invoke(mCtx, v); } catch (Exception e) { throw new IllegalStateException("Could not execute method for android:onClick", e); }
        }
    }

    // ---- identity and tags
    public Context getContext() { return mContext; }
    public Resources getResources() { return mContext.getResources(); }
    public int getId() { return mID; }
    public void setId(int id) { mID = id; }
    public static int generateViewId() { return megler.ViewRoot.nextViewId(); }
    public Object getTag() { return mTag; }
    public void setTag(Object t) { mTag = t; }
    public Object getTag(int key) { return mKeyedTags == null ? null : mKeyedTags.get(key); }
    /** trace-views (megler.DecorView): the classes of the view's tags, " tags=" and each, or nothing; a fragment's view carries its fragment. */
    public String meglerTagsText() {
        StringBuilder b = new StringBuilder();
        if (mTag != null) b.append(' ').append(mTag.getClass().getName());
        for (int i = 0; mKeyedTags != null && i < mKeyedTags.size(); i++) {
            Object t = mKeyedTags.valueAt(i);
            b.append(' ').append(Integer.toHexString(mKeyedTags.keyAt(i))).append('=').append(t != null ? t.getClass().getName() : "null");
        }
        return b.length() == 0 ? "" : " tags=" + b.toString().trim();
    }
    public void setTag(int key, Object t) { if (mKeyedTags == null) mKeyedTags = new SparseArray<>(); mKeyedTags.put(key, t); }
    public final <T extends View> T findViewById(int id) { return id == NO_ID ? null : findViewTraversal(id); }
    public final <T extends View> T requireViewById(int id) { T v = findViewById(id); if (v == null) throw new IllegalArgumentException("ID does not reference a View inside this View"); return v; }
    @SuppressWarnings("unchecked") protected <T extends View> T findViewTraversal(int id) { return id == mID ? (T) this : null; }
    public final <T extends View> T findViewWithTag(Object tag) { return tag == null ? null : findViewWithTagTraversal(tag); }
    @SuppressWarnings("unchecked") protected <T extends View> T findViewWithTagTraversal(Object tag) { return tag.equals(mTag) ? (T) this : null; }
    public void findViewsWithText(ArrayList<View> out, CharSequence text, int flags) {
        if ((flags & 2) != 0 && mContentDescription != null && text != null && mContentDescription.toString().toLowerCase().contains(text.toString().toLowerCase())) out.add(this);
    }
    public String getTransitionName() { return mTransitionName; }
    public void setTransitionName(String n) { mTransitionName = n; }
    @Override public String toString() {
        StringBuilder b = new StringBuilder(getClass().getName()).append('{').append(Integer.toHexString(System.identityHashCode(this)));
        b.append(mVisibility == VISIBLE ? " V" : mVisibility == INVISIBLE ? " I" : " G").append(' ').append(mLeft).append(',').append(mTop).append('-').append(mRight).append(',').append(mBottom);
        if (mID != NO_ID) b.append(" #").append(Integer.toHexString(mID));
        return b.append('}').toString();
    }

    // ---- hierarchy
    /* the window is the parent only of its own root view (a removed view that still remembers the window has none) */
    public final ViewParent getParent() { return mParent != null ? mParent : mRoot != null && mRoot.getView() == this ? mRoot : null; }
    public View getRootView() { View v = this; while (v.mParent != null) v = v.mParent; return v; }
    public boolean isAttachedToWindow() { return mRoot != null; }
    public boolean isLaidOut() { return mRoot != null && (mPrivateFlags & PFLAG_FORCE_LAYOUT) == 0; }
    public android.os.IBinder getWindowToken() { return mRoot == null ? null : mRoot.token(); }
    public android.os.IBinder getApplicationWindowToken() { return getWindowToken(); }
    public Display getDisplay() { return mRoot == null ? null : ((WindowManager) mContext.getSystemService(Context.WINDOW_SERVICE)).getDefaultDisplay(); }
    /* Megler: the window's, while the view is attached to one (megler.ViewRoot.windowId); null otherwise, as on Android. */
    public WindowId getWindowId() { return mRoot == null ? null : mRoot.windowId(); }
    public ViewTreeObserver getViewTreeObserver() {
        if (mRoot != null) return mRoot.observer();
        if (mFloatingObserver == null) mFloatingObserver = new ViewTreeObserver();
        return mFloatingObserver;
    }
    public Handler getHandler() { return mRoot != null ? mRoot.handler() : null; }
    private Handler anyHandler() { Handler h = getHandler(); return h != null ? h : megler.ViewRoot.mainHandler(); }
    public boolean post(Runnable r) { return anyHandler().post(r); }
    public boolean postDelayed(Runnable r, long ms) { return anyHandler().postDelayed(r, ms); }
    public void postOnAnimation(Runnable r) { Choreographer.getMainThreadInstance().postCallback(Choreographer.CALLBACK_ANIMATION, r, null); }
    public void postOnAnimationDelayed(Runnable r, long ms) { Choreographer.getMainThreadInstance().postCallbackDelayed(Choreographer.CALLBACK_ANIMATION, r, null, ms); }
    public boolean removeCallbacks(Runnable r) {
        if (r != null) { anyHandler().removeCallbacks(r); Choreographer.getMainThreadInstance().removeCallbacks(Choreographer.CALLBACK_ANIMATION, r, null); }
        return true;
    }

    /** For megler.ViewRoot: the tree is in a window now / no longer. */
    public final void meglerAttach(megler.ViewRoot root) { dispatchAttachedToWindow(root, VISIBLE); }
    public final void meglerDetach() { dispatchDetachedFromWindow(); }
    void dispatchAttachedToWindow(megler.ViewRoot root, int visibility) {
        /* Attached already: not again (its onAttachedToWindow and listeners would hear a second attach without a detach between);
           attached to another window: detached from that one first. (ViewGroup goes on to its children, each of which says so
           for itself.) */
        if (mRoot == root) return;
        if (mRoot != null) dispatchDetachedFromWindow();
        mRoot = root;
        if (mLayoutParams != null) mLayoutParams.resolveLayoutDirection(getLayoutDirection());
        mWindowAttachCount++;
        mPrivateFlags |= PFLAG_DRAWABLE_STATE_DIRTY;
        if (mFloatingObserver != null) { root.observer().merge(mFloatingObserver); mFloatingObserver = null; }
        onAttachedToWindow();
        if (mOnAttach != null) for (OnAttachStateChangeListener l : new ArrayList<>(mOnAttach)) l.onViewAttachedToWindow(this);
        onWindowVisibilityChanged(VISIBLE);
        // (Each view of the subtree hears it at its own attach, as on Android.)
        if (isShown()) onVisibilityAggregated(true);
        if (mPrivateFlags != 0 && (mPrivateFlags & PFLAG_DRAWABLE_STATE_DIRTY) != 0) refreshDrawableState();
        if (mKeepScreenOn) root.keepScreenOn(true);
        if (mOverlay != null) mOverlay.meglerAttached(root);
    }
    void dispatchDetachedFromWindow() {
        if (mRoot == null) return;                  /* never attached (or already detached): listeners must not hear a second detach */
        // Megler: its display list let go; recorded again if it is drawn again
        if (mMeglerNode != null) mMeglerNode.discardDisplayList();
        mMeglerListValid = false;
        if (mOverlay != null) mOverlay.meglerDetached();
        // (Its View.animate() animation runs on, as on Android: see the top of this file.)
        onWindowVisibilityChanged(GONE);
        if (isShown()) onVisibilityAggregated(false);
        onDetachedFromWindow();
        if (mOnAttach != null) for (OnAttachStateChangeListener l : new ArrayList<>(mOnAttach)) l.onViewDetachedFromWindow(this);
        if (mRoot != null && mRoot.focused() == this) mRoot.setFocused(null);
        mRoot = null;
    }
    protected void onAttachedToWindow() {}
    protected void onDetachedFromWindow() {}
    protected void onWindowVisibilityChanged(int v) {}
    public int getWindowVisibility() { return mRoot != null ? VISIBLE : GONE; }
    private boolean mRevealOnFocusHint = true;
    public final void setRevealOnFocusHint(boolean h) { mRevealOnFocusHint = h; }
    public final boolean getRevealOnFocusHint() { return mRevealOnFocusHint; }
    public void onWindowFocusChanged(boolean f) { refreshDrawableState(); }
    public void dispatchWindowFocusChanged(boolean f) { onWindowFocusChanged(f); }
    public boolean hasWindowFocus() { return mRoot != null && mRoot.hasWindowFocus(); }
    /* Whether the view is shown, said as it changes: its background's and foreground's drawables made visible or not, as Android's. */
    public void onVisibilityAggregated(boolean v) {
        if (mBackground != null && v != mBackground.isVisible()) mBackground.setVisible(v, false);
        if (mForeground != null && v != mForeground.isVisible()) mForeground.setVisible(v, false);
    }
    /* Android's: a view told whether it is shown now, when it is visible itself or told it is not; ViewGroup tells its visible children. */
    boolean dispatchVisibilityAggregated(boolean isVisible) {
        final boolean thisVisible = getVisibility() == VISIBLE;
        if (thisVisible || !isVisible) onVisibilityAggregated(isVisible);
        return thisVisible && isVisible;
    }
    protected void onVisibilityChanged(View changed, int v) {}
    public void dispatchVisibilityChanged(View changed, int v) { onVisibilityChanged(changed, v); }
    public void dispatchWindowVisibilityChanged(int v) { onWindowVisibilityChanged(v); }
    public void addOnAttachStateChangeListener(OnAttachStateChangeListener l) { if (mOnAttach == null) mOnAttach = new ArrayList<>(); mOnAttach.add(l); }
    public void removeOnAttachStateChangeListener(OnAttachStateChangeListener l) { if (mOnAttach != null) mOnAttach.remove(l); }
    public int getWindowAttachCount() { return mWindowAttachCount; }
    public void onFinishInflate() {}
    protected void onFinishInflateMegler() { onFinishInflate(); }

    // ---- visibility and state
    public int getVisibility() { return mVisibility; }
    public void setVisibility(int v) {
        if (mVisibility == v) return;
        int old = mVisibility;
        mVisibility = v;
        if (v == GONE || old == GONE) requestLayout();
        invalidateParent();
        if (mParent != null) mParent.onChildVisibilityChanged(this, old, v);
        dispatchVisibilityChanged(this, v);
        // In a window, where the parent is shown (or as the window's root): the subtree hears whether it is shown now (as
        // Android's setFlags). Not a view out of its parent for a while (RecyclerView's scrap): it hears it once it is back.
        if (mRoot != null && (mParent != null ? mParent.isShown() : mRoot.getView() == this)) dispatchVisibilityAggregated(v == VISIBLE);
        if (v != VISIBLE && hasFocus()) clearFocus();
    }
    /* Android's: visible up to the window's root. A view without a parent is shown only as the root of its window: one taken
       out of its parent for a while (detachViewFromParent) is not, though it is still attached. */
    public boolean isShown() {
        View v = this;
        while (v != null) { if (v.mVisibility != VISIBLE) return false; if (v.mParent == null) return v.mRoot != null && v.mRoot.getView() == v; v = v.mParent; }
        return false;
    }
    public boolean isEnabled() { return mEnabled; }
    public void setEnabled(boolean e) { if (mEnabled != e) { mEnabled = e; refreshDrawableState(); invalidate(true); if (!e) cancelPendingInputEvents(); } }
    public boolean isClickable() { return mClickable; }
    public void setClickable(boolean c) { if (mClickable != c) { mClickable = c; invalidate(); } }
    public boolean isLongClickable() { return mLongClickable; }
    public void setLongClickable(boolean c) { if (mLongClickable != c) { mLongClickable = c; invalidate(); } }
    public boolean meglerSceneHasDirectInput() { return mClickable || mLongClickable || mOnTouch != null; }
    public boolean isContextClickable() { return mContextClickable; }
    public void setContextClickable(boolean c) { mContextClickable = c; }
    public boolean isPressed() { return (mPrivateFlags & PFLAG_PRESSED) != 0; }
    public void setPressed(boolean p) {
        boolean changed = p != isPressed();
        if (p) mPrivateFlags |= PFLAG_PRESSED; else mPrivateFlags &= ~PFLAG_PRESSED;
        if (changed) {
            refreshDrawableState();
            dispatchSetPressed(p);
            if (megler.NativeSceneSemantics.panelRipple(this, mBackground) ||
                    (this instanceof android.widget.ImageView && megler.NativeSceneSemantics.insidePanel(this)))
                invalidate();
        }
    }
    protected void dispatchSetPressed(boolean p) {}
    public boolean isSelected() { return (mPrivateFlags & PFLAG_SELECTED) != 0; }
    public void setSelected(boolean s) {
        if (s == isSelected()) return;
        if (s) mPrivateFlags |= PFLAG_SELECTED; else mPrivateFlags &= ~PFLAG_SELECTED;
        invalidate(true); refreshDrawableState(); dispatchSetSelected(s);
    }
    protected void dispatchSetSelected(boolean s) {}
    public boolean isActivated() { return (mPrivateFlags & PFLAG_ACTIVATED) != 0; }
    public void setActivated(boolean a) {
        if (a == isActivated()) return;
        if (a) mPrivateFlags |= PFLAG_ACTIVATED; else mPrivateFlags &= ~PFLAG_ACTIVATED;
        invalidate(true); refreshDrawableState(); dispatchSetActivated(a);
    }
    protected void dispatchSetActivated(boolean a) {}
    public boolean isHovered() { return (mPrivateFlags & PFLAG_HOVERED) != 0; }
    public void setHovered(boolean h) { if (h != isHovered()) { if (h) mPrivateFlags |= PFLAG_HOVERED; else mPrivateFlags &= ~PFLAG_HOVERED; refreshDrawableState(); onHoverChanged(h); } }
    public void onHoverChanged(boolean h) {}
    public boolean isDuplicateParentStateEnabled() { return (mPrivateFlags & PFLAG_DUPLICATE_PARENT_STATE) != 0; }
    public void setDuplicateParentStateEnabled(boolean e) { if (e) mPrivateFlags |= PFLAG_DUPLICATE_PARENT_STATE; else mPrivateFlags &= ~PFLAG_DUPLICATE_PARENT_STATE; }
    public boolean isInEditMode() { return false; }
    /*
     * Hardware accelerated as Android's views are, attached to a window: each draws through a display list of its own, which
     * the core plays on the graphics processor (the shell's Direct2D), with the properties of the RenderNodes in it as they
     * are then. Compose then keeps each graphics layer as a RenderNode of its own, whose alpha, translation and scale change
     * without its content being drawn again; it drew every layer's content into its view's list each time otherwise, its
     * layers' properties with it. A view without a list (a WebView, a SurfaceView, a TextureView), and every view with the
     * flag no-view-lists, is not.
     */
    public boolean isHardwareAccelerated() { return mRoot != null && (meglerListable() || meglerWebOnGpu()) && meglerListsOn(); }
    public boolean isInTouchMode() { return true; }
    public boolean isSaveEnabled() { return (mPrivateFlags & PFLAG_SAVE_DISABLED) == 0; }
    public void setSaveEnabled(boolean e) { if (e) mPrivateFlags &= ~PFLAG_SAVE_DISABLED; else mPrivateFlags |= PFLAG_SAVE_DISABLED; }
    public void setSaveFromParentEnabled(boolean e) {}
    public boolean isSaveFromParentEnabled() { return true; }
    public boolean isOpaque() { return mBackground != null && mBackground.getOpacity() == PixelFormat.OPAQUE && mAlpha >= 1; }
    public boolean isDirty() { return (mPrivateFlags & PFLAG_DIRTY) != 0; }
    public boolean isLayoutRequested() { return (mPrivateFlags & PFLAG_FORCE_LAYOUT) != 0; }
    public boolean isInLayout() { return mRoot != null && mRoot.isInLayout(); }
    public boolean isTemporarilyDetached() { return false; }
    public boolean isAttachedToWindowMegler() { return mRoot != null; }
    public boolean isLayoutDirectionResolved() { return true; }
    public boolean isPaddingRelative() { return mUserPaddingStart != Integer.MIN_VALUE || mUserPaddingEnd != Integer.MIN_VALUE; }
    public boolean isVerticalScrollBarEnabled() { return mVerticalScrollBar; }
    public void setVerticalScrollBarEnabled(boolean e) { mVerticalScrollBar = e; }
    public boolean isHorizontalScrollBarEnabled() { return mHorizontalScrollBar; }
    public void setHorizontalScrollBarEnabled(boolean e) { mHorizontalScrollBar = e; }
    public void setScrollBarStyle(int s) {}
    public int getScrollBarStyle() { return SCROLLBARS_INSIDE_OVERLAY; }
    public void setScrollbarFadingEnabled(boolean e) {}
    public void setScrollBarSize(int s) {}
    public void setVerticalScrollbarPosition(int p) {}
    public void setScrollIndicators(int i) { mScrollIndicators = i; }
    public void setScrollIndicators(int i, int mask) { mScrollIndicators = (mScrollIndicators & ~mask) | (i & mask); }
    public int getScrollIndicators() { return mScrollIndicators; }
    public void setVerticalFadingEdgeEnabled(boolean e) {}
    public void setHorizontalFadingEdgeEnabled(boolean e) {}
    public void setFadingEdgeLength(int l) {}
    public boolean isVerticalFadingEdgeEnabled() { return false; }
    public boolean isHorizontalFadingEdgeEnabled() { return false; }
    public int getVerticalFadingEdgeLength() { return 0; }
    /** The colour a view says it is drawn solid in, for its fading edges: none (0), as Android's View answers unless overridden. */
    public int getSolidColor() { return 0; }
    public int getHorizontalFadingEdgeLength() { return 0; }
    protected float getTopFadingEdgeStrength() { return 0; }
    protected float getBottomFadingEdgeStrength() { return 0; }
    public int getOverScrollMode() { return mOverScrollMode; }
    public void setOverScrollMode(int m) { mOverScrollMode = m; }
    public void setNestedScrollingEnabled(boolean e) {}
    public boolean isNestedScrollingEnabled() { return false; }
    public boolean startNestedScroll(int axes) { return false; }
    public void stopNestedScroll() {}
    public boolean hasNestedScrollingParent() { return false; }
    public boolean dispatchNestedScroll(int dxc, int dyc, int dxu, int dyu, int[] off) { return false; }
    public boolean dispatchNestedPreScroll(int dx, int dy, int[] consumed, int[] off) { return false; }
    public boolean dispatchNestedFling(float vx, float vy, boolean consumed) { return false; }
    public boolean dispatchNestedPreFling(float vx, float vy) { return false; }
    public int getLayerType() { return mLayerType; }
    // (The layer, its paint, the clip bounds and the outline's clip are put on by drawFromParent: in the parent's list.)
    public void setLayerType(int t, Paint p) { mLayerType = t; mLayerPaint = p; invalidate(true); invalidateParent(); }
    public void setLayerPaint(Paint p) { mLayerPaint = p; invalidate(true); invalidateParent(); }
    public void buildLayer() {}
    public void setDrawingCacheEnabled(boolean e) {}
    public boolean isDrawingCacheEnabled() { return false; }
    public void buildDrawingCache() {}
    public void buildDrawingCache(boolean a) {}
    public void destroyDrawingCache() {}
    public void setDrawingCacheQuality(int q) {}
    public void setDrawingCacheBackgroundColor(int c) {}
    public Bitmap getDrawingCache() { return getDrawingCache(false); }
    public Bitmap getDrawingCache(boolean a) {
        if (getWidth() <= 0 || getHeight() <= 0) return null;
        Bitmap b = Bitmap.createBitmap(getWidth(), getHeight(), Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(b); draw(c); c.meglerRelease();
        return b;
    }
    public void setWillNotDraw(boolean w) { if (w) mPrivateFlags |= PFLAG_WILL_NOT_DRAW; else mPrivateFlags &= ~PFLAG_WILL_NOT_DRAW; }
    /** Megler: the flag set as a ViewGroup's constructor sets it, directly: not through setWillNotDraw, which a subclass may override. */
    final void meglerWillNotDraw(boolean w) { if (w) mPrivateFlags |= PFLAG_WILL_NOT_DRAW; else mPrivateFlags &= ~PFLAG_WILL_NOT_DRAW; }
    public boolean willNotDraw() { return (mPrivateFlags & PFLAG_WILL_NOT_DRAW) != 0; }
    public void setWillNotCacheDrawing(boolean w) {}
    public boolean willNotCacheDrawing() { return true; }
    public void setKeepScreenOn(boolean b) { mKeepScreenOn = b; if (mRoot != null) mRoot.keepScreenOn(b); }
    public boolean getKeepScreenOn() { return mKeepScreenOn; }
    public void setFitsSystemWindows(boolean f) { mFitsSystemWindows = f; }
    public boolean getFitsSystemWindows() { return mFitsSystemWindows; }
    public boolean fitsSystemWindows() { return mFitsSystemWindows; }
    public void setSoundEffectsEnabled(boolean e) { mSoundEnabled = e; }
    public boolean isSoundEffectsEnabled() { return mSoundEnabled; }
    public void playSoundEffect(int s) {}
    public void setHapticFeedbackEnabled(boolean e) { mHapticEnabled = e; }
    public boolean isHapticFeedbackEnabled() { return mHapticEnabled; }
    public boolean performHapticFeedback(int c) { return performHapticFeedback(c, 0); }
    public boolean performHapticFeedback(int c, int flags) { if (!mHapticEnabled && (flags & 1) == 0) return false; megler.Native.vibrate(c == HapticFeedbackConstants.LONG_PRESS ? 30 : 10); return true; }
    public void setContentDescription(CharSequence c) { mContentDescription = c; }
    public CharSequence getContentDescription() { return mContentDescription; }
    public void setTooltipText(CharSequence t) { mTooltip = t; }
    public CharSequence getTooltipText() { return mTooltip; }
    public void setStateDescription(CharSequence s) {}
    public void setAccessibilityDelegate(AccessibilityDelegate d) { mAccessibilityDelegate = d; }
    public AccessibilityDelegate getAccessibilityDelegate() { return mAccessibilityDelegate; }
    public void setImportantForAccessibility(int m) { mImportantForAccessibility = m; }
    public int getImportantForAccessibility() { return mImportantForAccessibility; }
    public boolean isImportantForAccessibility() { return mImportantForAccessibility != IMPORTANT_FOR_ACCESSIBILITY_NO; }
    public void setAccessibilityLiveRegion(int m) {}
    public int getAccessibilityLiveRegion() { return 0; }
    private static void meglerLogAccessibilitySemantics() {
        if (sAccessibilitySemanticsLogged.compareAndSet(false, true))
            android.util.Log.i("AuroraStyle", "Native scene semantics: View metadata available");
    }
    public void setAccessibilityHeading(boolean h) {
        if (mAccessibilityHeading != h) { mAccessibilityHeading = h; invalidate(); }
        if (h) meglerLogAccessibilitySemantics();
    }
    public void setScreenReaderFocusable(boolean f) {}
    public void setAccessibilityPaneTitle(CharSequence t) { mAccessibilityPaneTitle = t; if (t != null && t.length() > 0) meglerLogAccessibilitySemantics(); }
    public void setAccessibilityTraversalBefore(int id) {}
    public void setAccessibilityTraversalAfter(int id) {}
    public void setLabelFor(int id) { mLabelFor = id; }
    public int getLabelFor() { return mLabelFor; }
    public void sendAccessibilityEvent(int t) {}
    public void sendAccessibilityEventUnchecked(android.view.accessibility.AccessibilityEvent e) {}
    public void announceForAccessibility(CharSequence t) {}
    public AccessibilityNodeInfo createAccessibilityNodeInfo() {
        return mAccessibilityDelegate != null ? mAccessibilityDelegate.createAccessibilityNodeInfo(this)
                                             : createAccessibilityNodeInfoInternal();
    }
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo i) {
        i.setClassName(getAccessibilityClassName());
        i.setContentDescription(getContentDescription());
        i.setHeading(isAccessibilityHeading());
        i.setPaneTitle(getAccessibilityPaneTitle());
        i.setEnabled(isEnabled());
        i.setClickable(isClickable());
        i.setLongClickable(isLongClickable());
        i.setFocusable(isFocusable());
        i.setFocused(isFocused());
    }
    public void onInitializeAccessibilityEvent(android.view.accessibility.AccessibilityEvent e) {}
    public void onPopulateAccessibilityEvent(android.view.accessibility.AccessibilityEvent e) {}
    public boolean dispatchPopulateAccessibilityEvent(android.view.accessibility.AccessibilityEvent e) { return false; }
    public boolean performAccessibilityAction(int a, Bundle args) { return a == AccessibilityNodeInfo.ACTION_CLICK && performClick(); }
    public android.view.accessibility.AccessibilityNodeProvider getAccessibilityNodeProvider() {
        android.view.accessibility.AccessibilityNodeProvider provider =
                mAccessibilityDelegate != null ? mAccessibilityDelegate.getAccessibilityNodeProvider(this) : null;
        if (provider != null) meglerLogAccessibilitySemantics();
        return provider;
    }
    public CharSequence getAccessibilityClassName() { return getClass().getName(); }
    public boolean isAccessibilityFocused() { return false; }
    public void setImportantForAutofill(int m) {}
    public int getImportantForAutofill() { return 0; }
    public void setAutofillHints(String... h) { mAutofillHints = h; }
    public int getAutofillType() { return AUTOFILL_TYPE_NONE; }
    public void setImportantForContentCapture(int m) {}
    public void setLayoutDirection(int d) { if (mLayoutDirection != d) { mLayoutDirection = d; requestLayout(); } }
    public int getLayoutDirection() { return mLayoutDirection == LAYOUT_DIRECTION_RTL ? LAYOUT_DIRECTION_RTL : LAYOUT_DIRECTION_LTR; }
    public int getRawLayoutDirection() { return mLayoutDirection; }
    public void onRtlPropertiesChanged(int d) {}
    public boolean canResolveLayoutDirection() { return true; }
    public void setTextAlignment(int a) { mTextAlignment = a; }
    public int getTextAlignment() { return mTextAlignment; }
    public void setTextDirection(int d) { mTextDirection = d; }
    public int getTextDirection() { return mTextDirection; }
    public boolean canResolveTextDirection() { return true; }
    public boolean canResolveTextAlignment() { return true; }

    // ---- drawable state
    public final int[] getDrawableState() {
        if (mDrawableState != null && (mPrivateFlags & PFLAG_DRAWABLE_STATE_DIRTY) == 0) return mDrawableState;
        mDrawableState = onCreateDrawableState(0);
        mPrivateFlags &= ~PFLAG_DRAWABLE_STATE_DIRTY;
        return mDrawableState;
    }
    protected int[] onCreateDrawableState(int extraSpace) {
        if ((mPrivateFlags & PFLAG_DUPLICATE_PARENT_STATE) != 0 && mParent != null) return mParent.onCreateDrawableState(extraSpace);
        int[] s = new int[8 + extraSpace];
        int n = 0;
        if (mEnabled) s[n++] = android.R.attr.state_enabled;
        if (isFocused()) s[n++] = android.R.attr.state_focused;
        if (isPressed()) s[n++] = android.R.attr.state_pressed;
        if (isSelected()) s[n++] = android.R.attr.state_selected;
        if (isActivated()) s[n++] = android.R.attr.state_activated;
        if (hasWindowFocus() || mRoot == null) s[n++] = android.R.attr.state_window_focused;
        if (isHovered()) s[n++] = android.R.attr.state_hovered;
        return s;
    }
    protected static int[] mergeDrawableStates(int[] base, int[] add) {
        int i = base.length - 1;
        while (i >= 0 && base[i] == 0) i--;
        System.arraycopy(add, 0, base, i + 1, add.length);
        return base;
    }
    public void refreshDrawableState() {
        mPrivateFlags |= PFLAG_DRAWABLE_STATE_DIRTY;
        drawableStateChanged();
        if (mParent != null) mParent.childDrawableStateChanged(this);
    }
    protected void drawableStateChanged() {
        int[] s = getDrawableState();
        boolean changed = false;
        if (mBackground != null && mBackground.isStateful()) changed |= mBackground.setState(s);
        if (mForeground != null && mForeground.isStateful()) changed |= mForeground.setState(s);
        if (changed || mMeglerPlatformBackground) invalidate();
    }
    public void drawableHotspotChanged(float x, float y) { if (mBackground != null) mBackground.setHotspot(x, y); if (mForeground != null) mForeground.setHotspot(x, y); }
    public void dispatchDrawableHotspotChanged(float x, float y) {}
    public void jumpDrawablesToCurrentState() { if (mBackground != null) mBackground.jumpToCurrentState(); if (mForeground != null) mForeground.jumpToCurrentState(); }
    protected boolean verifyDrawable(Drawable who) { return who == mBackground || who == mForeground || (mOverlay != null && mOverlay.meglerHas(who)); }
    public void invalidateDrawable(Drawable d) {
        if (!verifyDrawable(d)) return;
        mPrivateFlags |= PFLAG_DIRTY;
        meglerInvalidateRefreshMarker();
        // Megler: what changed left to the frame walk (meglerDefer), or the view's box with the drawable's own bounds where they reach out of it
        if (meglerDefer()) return;
        Rect b = d.getDirtyBounds();
        if (b == null) meglerDirty(0, 0, getWidth(), getHeight(), true);
        else meglerDirty(Math.min(0, b.left), Math.min(0, b.top), Math.max(getWidth(), b.right), Math.max(getHeight(), b.bottom), true);
    }
    public void scheduleDrawable(Drawable who, Runnable what, long when) { if (verifyDrawable(who) && what != null) anyHandler().postAtTime(what, when); }
    public void unscheduleDrawable(Drawable who, Runnable what) { if (verifyDrawable(who) && what != null) anyHandler().removeCallbacks(what); }
    public void unscheduleDrawable(Drawable who) {}
    public StateListAnimator getStateListAnimator() { return mStateListAnimator; }
    public void setStateListAnimator(StateListAnimator a) { mStateListAnimator = a; }

    // ---- background and foreground
    protected final void meglerInitPlatformBackground(AttributeSet attrs, int styleAttr, int styleRes) {
        TypedArray a = mContext.obtainStyledAttributes(attrs, new int[] {
                android.R.attr.background, android.R.attr.backgroundTint, android.R.attr.backgroundTintMode
        }, styleAttr, styleRes);
        try {
            mMeglerPlatformBackground = mBackground != null && a.meglerIsPlatformDefault(0)
                    && !a.hasValue(1) && !a.hasValue(2);
        } finally { a.recycle(); }
    }
    protected final boolean meglerCanDrawPlatformBackground(Drawable background) {
        return mMeglerPlatformBackground && background == mBackground
                && background.getAlpha() == 255 && background.getColorFilter() == null
                && background.meglerTintList() == null;
    }
    private void meglerStopPlatformBackground() {
        if (mMeglerPlatformBackground) { mMeglerPlatformBackground = false; invalidate(); }
    }
    public Drawable getBackground() { meglerStopPlatformBackground(); return mBackground; }
    public Drawable meglerSceneBackground() { return mBackground; }
    public void setBackground(Drawable d) { setBackgroundDrawable(d); }
    @Deprecated public void setBackgroundDrawable(Drawable d) {
        meglerStopPlatformBackground();
        if (d == mBackground) return;
        if (mBackground != null) { mBackground.setCallback(null); }
        mBackground = d;
        if (d != null) {
            Rect p = new Rect();
            if (d.getPadding(p)) setPadding(p.left, p.top, p.right, p.bottom);
            // Megler: the view becomes the drawable's callback last, as on Android (see the note at the top)
            if (d.isStateful()) d.setState(getDrawableState());
            d.setVisible(mVisibility == VISIBLE, false);
            applyBackgroundTint();
            mBackground.setCallback(this);
        }
        if (this instanceof ViewGroup && megler.NativeSceneSemantics.insidePanel(this)) {
            ViewGroup group = (ViewGroup) this;
            for (int i = 0; i < group.getChildCount(); ++i)
                group.getChildAt(i).meglerSceneParentChanged();
        }
        requestLayout();
        invalidate(true);
    }
    public void setBackgroundColor(int c) {
        meglerStopPlatformBackground();
        if (mBackground instanceof android.graphics.drawable.ColorDrawable) { ((android.graphics.drawable.ColorDrawable) mBackground.mutate()).setColor(c); invalidate(true); }
        else setBackground(new android.graphics.drawable.ColorDrawable(c));
    }
    public void setBackgroundResource(int id) { setBackground(id == 0 ? null : mContext.getDrawable(id)); }
    public void setBackgroundTintList(ColorStateList t) { meglerStopPlatformBackground(); mBackgroundTint = t; applyBackgroundTint(); }
    public ColorStateList getBackgroundTintList() { return mBackgroundTint; }
    public void setBackgroundTintMode(PorterDuff.Mode m) { meglerStopPlatformBackground(); mBackgroundTintMode = m; applyBackgroundTint(); }
    public PorterDuff.Mode getBackgroundTintMode() { return mBackgroundTintMode; }
    public void setBackgroundTintBlendMode(BlendMode m) { meglerStopPlatformBackground(); }
    private void applyBackgroundTint() {
        if (mBackground != null && (mBackgroundTint != null || mBackgroundTintMode != null)) {
            mBackground = mBackground.mutate();
            if (mBackgroundTint != null) mBackground.setTintList(mBackgroundTint);
            if (mBackgroundTintMode != null) mBackground.setTintMode(mBackgroundTintMode);
            if (mBackground.isStateful()) mBackground.setState(getDrawableState());
            invalidate(true);
        }
    }
    public Drawable getForeground() { return mForeground; }
    public void setForeground(Drawable d) {
        if (mForeground != null) mForeground.setCallback(null);
        mForeground = d;
        if (d != null) { if (d.isStateful()) d.setState(getDrawableState()); d.setCallback(this); }
        invalidate();
    }
    public int getForegroundGravity() { return mForegroundGravity; }
    public void setForegroundGravity(int g) { mForegroundGravity = g; invalidate(true); }
    public void setForegroundTintList(ColorStateList t) { if (mForeground != null) mForeground.setTintList(t); }

    // ---- padding
    public void setPadding(int l, int t, int r, int b) {
        mUserPaddingStart = mUserPaddingEnd = Integer.MIN_VALUE;
        meglerSetPadding(l, t, r, b);
    }
    public void setPaddingRelative(int s, int t, int e, int b) { meglerSetPadding(s, t, e, b); mUserPaddingStart = s; mUserPaddingEnd = e; }
    /** The padding as it is to be, neither of the overridable setters called (Android's internalSetPadding). */
    private void meglerSetPadding(int l, int t, int r, int b) {
        if (mPaddingLeft != l || mPaddingTop != t || mPaddingRight != r || mPaddingBottom != b) {
            mPaddingLeft = l; mPaddingTop = t; mPaddingRight = r; mPaddingBottom = b;
            requestLayout(); invalidate(true);
        }
    }
    public int getPaddingLeft() { return mPaddingLeft; }
    public int getPaddingTop() { return mPaddingTop; }
    public int getPaddingRight() { return mPaddingRight; }
    public int getPaddingBottom() { return mPaddingBottom; }
    public int getPaddingStart() { return mPaddingLeft; }
    public int getPaddingEnd() { return mPaddingRight; }
    public boolean hasOverlappingRendering() { return true; }
    public void forceHasOverlappingRendering(boolean b) {}

    // ---- geometry
    public final int getWidth() { return mRight - mLeft; }
    public final int getHeight() { return mBottom - mTop; }
    public final int getLeft() { return mLeft; }
    public final int getTop() { return mTop; }
    public final int getRight() { return mRight; }
    public final int getBottom() { return mBottom; }
    public final void setLeft(int l) { if (l != mLeft) { int ow = getWidth(); invalidateParent(); mLeft = l; sizeChange(getWidth(), getHeight(), ow, getHeight()); } }
    public final void setTop(int t) { if (t != mTop) { int oh = getHeight(); invalidateParent(); mTop = t; sizeChange(getWidth(), getHeight(), getWidth(), oh); } }
    public final void setRight(int r) { if (r != mRight) { int ow = getWidth(); invalidateParent(); mRight = r; sizeChange(getWidth(), getHeight(), ow, getHeight()); } }
    public final void setBottom(int b) { if (b != mBottom) { int oh = getHeight(); invalidateParent(); mBottom = b; sizeChange(getWidth(), getHeight(), getWidth(), oh); } }
    public void setLeftTopRightBottom(int l, int t, int r, int b) { setFrame(l, t, r, b); }
    private void sizeChange(int w, int h, int ow, int oh) { mMatrixDirty = true; onSizeChanged(w, h, ow, oh); if (mBackground != null) mBackground.setBounds(0, 0, w, h); invalidate(true); }
    public float getX() { return mLeft + mTranslationX; }
    public float getY() { return mTop + mTranslationY; }
    public float getZ() { return mElevation + mTranslationZ; }
    public void setX(float x) { setTranslationX(x - mLeft); }
    public void setY(float y) { setTranslationY(y - mTop); }
    public void setZ(float z) { setTranslationZ(z - mElevation); }
    public void offsetLeftAndRight(int o) { if (o != 0) { mLeft += o; mRight += o; invalidateParent(); } }
    public void offsetTopAndBottom(int o) { if (o != 0) { mTop += o; mBottom += o; invalidateParent(); } }
    public void getHitRect(Rect out) {
        if (hasIdentityMatrix()) out.set(mLeft, mTop, mRight, mBottom);
        else { RectF r = new RectF(0, 0, getWidth(), getHeight()); getMatrix().mapRect(r); r.offset(mLeft, mTop); out.set((int) Math.floor(r.left), (int) Math.floor(r.top), (int) Math.ceil(r.right), (int) Math.ceil(r.bottom)); }
    }
    public void getDrawingRect(Rect out) { out.set(mScrollX, mScrollY, mScrollX + getWidth(), mScrollY + getHeight()); }
    public final boolean getLocalVisibleRect(Rect r) { Point o = new Point(); if (getGlobalVisibleRect(r, o)) { r.offset(-o.x, -o.y); return true; } return false; }
    public final boolean getGlobalVisibleRect(Rect r) { return getGlobalVisibleRect(r, null); }
    /*
     * Megler: where no view on the way up is transformed, one walk: each ancestor's place in the window is this view's less
     * the offsets below it. The original walked up again from every ancestor, a walk for each, and through a transformed
     * view it still does (meglerGlobalVisibleRectWalks). Spotify asks for every view it shows, to log what is seen, all the
     * time: once its main thread spent 34 s on input and messages and drew one frame, a fifth of it the collector's
     * (package 663); getLocationInWindow likewise makes nothing now where nothing is transformed.
     */
    public boolean getGlobalVisibleRect(Rect r, Point globalOffset) {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return false;
        int x = 0, y = 0;
        for (View v = this; v != null; v = v.mParent) {
            if (!v.hasIdentityMatrix()) return meglerGlobalVisibleRectWalks(r, globalOffset);
            x += v.mLeft;
            y += v.mTop;
            if (v.mParent != null) {
                x -= v.mParent.mScrollX;
                y -= v.mParent.mScrollY;
            }
        }
        r.set(x, y, x + w, y + h);
        if (globalOffset != null) globalOffset.set(x - mScrollX, y - mScrollY);
        for (View v = this; v.mParent != null; v = v.mParent) {
            View p = v.mParent;
            x -= v.mLeft - p.mScrollX;
            y -= v.mTop - p.mScrollY;
            if (!r.intersect(x, y, x + p.getWidth(), y + p.getHeight())) return false;
        }
        return mRoot == null || r.intersect(0, 0, mRoot.width(), mRoot.height());
    }
    /*
     * Through a transformed view, one walk too, as Android's ViewGroup.getChildVisibleRect makes it: the rectangle in each
     * parent's coordinates -- through the view's transformation, its place in the parent -- cut to the parent. Before, every
     * ancestor's place in the window was walked for again (getLocationInWindow), two arrays made at each, and the
     * rectangle kept the view's own size through a scale. ReVanced Extended asks for every view of YouTube's watch page,
     * whose panel is moved, before every frame (its dislike counts): up to a third of the main thread's samples were these
     * walks on a user's Lumia (0.1.0.734).
     */
    private boolean meglerGlobalVisibleRectWalks(Rect r, Point globalOffset) {
        RectF f = new RectF(0, 0, getWidth(), getHeight());
        float ox = -mScrollX, oy = -mScrollY;
        float[] at = null;
        View v = this;
        for (; v.mParent != null; v = v.mParent) {
            View p = v.mParent;
            if (!v.hasIdentityMatrix()) {
                Matrix m = v.getMatrix();
                m.mapRect(f);
                if (globalOffset != null) {
                    if (at == null) at = new float[2];
                    at[0] = ox;
                    at[1] = oy;
                    m.mapPoints(at);
                    ox = at[0];
                    oy = at[1];
                }
            }
            float dx = v.mLeft - p.mScrollX, dy = v.mTop - p.mScrollY;
            f.offset(dx, dy);
            ox += dx;
            oy += dy;
            if (!f.intersect(0, 0, p.getWidth(), p.getHeight())) return false;
        }
        // (the window's own view at its place, as the walk without transformations takes it)
        f.offset(v.mLeft, v.mTop);
        r.set((int) Math.floor(f.left), (int) Math.floor(f.top), (int) Math.ceil(f.right), (int) Math.ceil(f.bottom));
        if (globalOffset != null) globalOffset.set(Math.round(ox + v.mLeft), Math.round(oy + v.mTop));
        return mRoot == null || r.intersect(0, 0, mRoot.width(), mRoot.height());
    }
    public void getLocationOnScreen(int[] out) { getLocationInWindow(out); if (mRoot != null) { out[0] += mRoot.windowX(); out[1] += mRoot.windowY(); } }
    public void getLocationInWindow(int[] out) {
        float x = 0, y = 0;
        float[] p = null;
        for (View v = this; v != null; v = v.mParent) {
            if (!v.hasIdentityMatrix()) {
                if (p == null) p = new float[2];
                p[0] = x;
                p[1] = y;
                v.getMatrix().mapPoints(p);
                x = p[0];
                y = p[1];
            }
            x += v.mLeft;
            y += v.mTop;
            if (v.mParent != null) {
                x -= v.mParent.mScrollX;
                y -= v.mParent.mScrollY;
            }
        }
        out[0] = Math.round(x);
        out[1] = Math.round(y);
    }
    public void getLocationInSurface(int[] out) { getLocationInWindow(out); }
    public void getWindowVisibleDisplayFrame(Rect r) { if (mRoot != null) mRoot.visibleDisplayFrame(r); else r.set(0, 0, megler.Native.screenWidth(), megler.Native.screenHeight()); }
    public void getWindowDisplayFrame(Rect r) { getWindowVisibleDisplayFrame(r); }
    public void setClipBounds(Rect r) { mClipBounds = r == null ? null : new Rect(r); invalidate(true); invalidateParent(); }
    public Rect getClipBounds() { return mClipBounds == null ? null : new Rect(mClipBounds); }
    public boolean getClipBounds(Rect out) { if (mClipBounds == null) return false; out.set(mClipBounds); return true; }
    public void setClipToOutline(boolean c) { if (c) mPrivateFlags |= PFLAG_CLIP_TO_OUTLINE; else mPrivateFlags &= ~PFLAG_CLIP_TO_OUTLINE; invalidate(true); invalidateParent(); }
    public final boolean getClipToOutline() { return (mPrivateFlags & PFLAG_CLIP_TO_OUTLINE) != 0; }
    public void setOutlineProvider(ViewOutlineProvider p) { mOutlineProvider = p; invalidateOutline(); }
    public ViewOutlineProvider getOutlineProvider() { return mOutlineProvider; }
    public void invalidateOutline() { invalidate(true); invalidateParent(); }
    public void setOutlineAmbientShadowColor(int c) {}
    public void setOutlineSpotShadowColor(int c) {}
    public float getElevation() { return mElevation; }
    public void setElevation(float e) { if (e != mElevation) { mElevation = e; invalidateParent(); } }
    public void setSystemGestureExclusionRects(java.util.List<Rect> r) {}
    public void setTouchDelegate(TouchDelegate d) { mTouchDelegate = d; }
    public TouchDelegate getTouchDelegate() { return mTouchDelegate; }

    // ---- transforms
    public float getAlpha() { return mAlpha; }
    public void setAlpha(float a) { if (a != mAlpha) { mAlpha = a; invalidateParent(); } }
    public void setTransitionAlpha(float a) { setAlpha(a); }
    public float getTransitionAlpha() { return 1; }
    public float getTranslationX() { return mTranslationX; }
    public void setTranslationX(float t) { if (t != mTranslationX) { invalidateParent(); mTranslationX = t; mMatrixDirty = true; invalidateParent(); } }
    public float getTranslationY() { return mTranslationY; }
    public void setTranslationY(float t) { if (t != mTranslationY) { invalidateParent(); mTranslationY = t; mMatrixDirty = true; invalidateParent(); } }
    public float getTranslationZ() { return mTranslationZ; }
    public void setTranslationZ(float t) { mTranslationZ = t; invalidateParent(); }
    public float getScaleX() { return mScaleX; }
    public void setScaleX(float s) { if (s != mScaleX) { mScaleX = s; mMatrixDirty = true; invalidateParent(); } }
    public float getScaleY() { return mScaleY; }
    public void setScaleY(float s) { if (s != mScaleY) { mScaleY = s; mMatrixDirty = true; invalidateParent(); } }
    public float getRotation() { return mRotation; }
    public void setRotation(float r) { if (r != mRotation) { mRotation = r; mMatrixDirty = true; invalidateParent(); } }
    public float getRotationX() { return mRotationX; }
    public void setRotationX(float r) { if (r != mRotationX) { mRotationX = r; mMatrixDirty = true; invalidateParent(); } }
    public float getRotationY() { return mRotationY; }
    public void setRotationY(float r) { if (r != mRotationY) { mRotationY = r; mMatrixDirty = true; invalidateParent(); } }
    public float getPivotX() { return (mPrivateFlags & PFLAG_HAS_PIVOT) != 0 ? mPivotX : getWidth() / 2f; }
    public float getPivotY() { return (mPrivateFlags & PFLAG_HAS_PIVOT) != 0 ? mPivotY : getHeight() / 2f; }
    public void setPivotX(float p) { if ((mPrivateFlags & PFLAG_HAS_PIVOT) == 0) mPivotY = getHeight() / 2f; mPrivateFlags |= PFLAG_HAS_PIVOT; mPivotX = p; mMatrixDirty = true; invalidateParent(); }
    public void setPivotY(float p) { if ((mPrivateFlags & PFLAG_HAS_PIVOT) == 0) mPivotX = getWidth() / 2f; mPrivateFlags |= PFLAG_HAS_PIVOT; mPivotY = p; mMatrixDirty = true; invalidateParent(); }
    public boolean isPivotSet() { return (mPrivateFlags & PFLAG_HAS_PIVOT) != 0; }
    public void resetPivot() { mPrivateFlags &= ~PFLAG_HAS_PIVOT; mMatrixDirty = true; invalidateParent(); }
    public void setCameraDistance(float d) {}
    public float getCameraDistance() { return 1280; }
    public void setAnimationMatrix(Matrix m) {}
    public Matrix getAnimationMatrix() { return null; }
    public boolean hasIdentityMatrix() {
        return mTranslationX == 0 && mTranslationY == 0 && mScaleX == 1 && mScaleY == 1 && mRotation == 0 && mRotationX == 0 && mRotationY == 0;
    }
    public Matrix getMatrix() {
        if (mMatrix == null) { mMatrix = new Matrix(); mMatrixDirty = true; }
        if (mMatrixDirty) {
            Matrix m = mMatrix;
            m.reset();
            float px = getPivotX(), py = getPivotY();
            // rotations about X and Y show as a scale (no perspective here)
            float sx = mScaleX * (float) Math.cos(Math.toRadians(mRotationY)), sy = mScaleY * (float) Math.cos(Math.toRadians(mRotationX));
            m.setTranslate(mTranslationX, mTranslationY);
            m.preRotate(mRotation, px, py);
            m.preScale(sx, sy, px, py);
            mMatrixDirty = false;
            if (mInverse == null) mInverse = new Matrix();
            m.invert(mInverse);
        }
        return mMatrix;
    }
    /* The inverse of the view's matrix, from getMatrix() as the view gives it: a view that gives its own (Telegram's) left
       the one kept here unmade, and a touch on a transformed child ended the app in a NullPointerException (package 545). */
    final Matrix inverseMatrix() {
        Matrix m = getMatrix();
        if (m == mMatrix && mInverse != null) return mInverse;
        Matrix inverse = new Matrix();
        m.invert(inverse);
        return inverse;
    }
    public ViewPropertyAnimator animate() { if (mAnimator == null) mAnimator = new ViewPropertyAnimator(this); return mAnimator; }
    public void startAnimation(Animation a) { a.setStartTime(Animation.START_ON_FIRST_FRAME); setAnimation(a); invalidateParent(); }
    public void setAnimation(Animation a) { mAnimation = a; if (a != null) { a.reset(); } }
    public Animation getAnimation() { return mAnimation; }
    public void clearAnimation() { if (mAnimation != null) { mAnimation.cancel(); mAnimation = null; invalidateParent(); } }
    protected void onAnimationStart() {}
    protected void onAnimationEnd() {}
    public boolean hasTransientState() { return false; }
    public void setHasTransientState(boolean t) {}

    // ---- measure and layout
    public final int getMeasuredWidth() { return mMeasuredWidth & MEASURED_SIZE_MASK; }
    public final int getMeasuredWidthAndState() { return mMeasuredWidth; }
    public final int getMeasuredHeight() { return mMeasuredHeight & MEASURED_SIZE_MASK; }
    public final int getMeasuredHeightAndState() { return mMeasuredHeight; }
    public final int getMeasuredState() { return (mMeasuredWidth & MEASURED_STATE_MASK) | ((mMeasuredHeight >> MEASURED_HEIGHT_STATE_SHIFT) & (MEASURED_STATE_MASK >> MEASURED_HEIGHT_STATE_SHIFT)); }
    protected final void setMeasuredDimension(int w, int h) { mMeasuredWidth = w; mMeasuredHeight = h; }
    public int getMinimumWidth() { return mMinWidth; }
    public int getMinimumHeight() { return mMinHeight; }
    public void setMinimumWidth(int w) { mMinWidth = w; requestLayout(); }
    public void setMinimumHeight(int h) { mMinHeight = h; requestLayout(); }
    protected int getSuggestedMinimumWidth() { return mBackground == null ? mMinWidth : Math.max(mMinWidth, mBackground.getMinimumWidth()); }
    protected int getSuggestedMinimumHeight() { return mBackground == null ? mMinHeight : Math.max(mMinHeight, mBackground.getMinimumHeight()); }
    public static int getDefaultSize(int size, int spec) {
        int mode = MeasureSpec.getMode(spec), s = MeasureSpec.getSize(spec);
        return mode == MeasureSpec.UNSPECIFIED ? size : s;
    }
    public static int resolveSize(int size, int spec) { return resolveSizeAndState(size, spec, 0) & MEASURED_SIZE_MASK; }
    public static int resolveSizeAndState(int size, int spec, int childState) {
        int mode = MeasureSpec.getMode(spec), s = MeasureSpec.getSize(spec), r;
        if (mode == MeasureSpec.AT_MOST) r = s < size ? s | MEASURED_STATE_TOO_SMALL : size;
        else if (mode == MeasureSpec.EXACTLY) r = s;
        else r = size;
        return r | (childState & MEASURED_STATE_MASK);
    }
    public static int combineMeasuredStates(int a, int b) { return a | b; }
    protected void onMeasure(int ws, int hs) { setMeasuredDimension(getDefaultSize(getSuggestedMinimumWidth(), ws), getDefaultSize(getSuggestedMinimumHeight(), hs)); }
    public final void measure(int ws, int hs) {
        boolean force = (mPrivateFlags & PFLAG_FORCE_LAYOUT) != 0;
        boolean changed = ws != mOldWidthSpec || hs != mOldHeightSpec;
        if (force || changed) {
            // layout params resolve start/end against the direction, as Android does before measuring (ConstraintLayout's need it)
            if (mLayoutParams != null) mLayoutParams.resolveLayoutDirection(getLayoutDirection());
            onMeasure(ws, hs);
            mPrivateFlags |= PFLAG_LAYOUT_REQUIRED;
        }
        mOldWidthSpec = ws; mOldHeightSpec = hs;
    }
    public void layout(int l, int t, int r, int b) {
        int ol = mLeft, ot = mTop, or = mRight, ob = mBottom;
        boolean changed = setFrame(l, t, r, b);
        if (changed || (mPrivateFlags & PFLAG_LAYOUT_REQUIRED) != 0) {
            onLayout(changed, l, t, r, b);
            mPrivateFlags &= ~PFLAG_LAYOUT_REQUIRED;
            if (mOnLayoutChange != null) for (OnLayoutChangeListener li : new ArrayList<>(mOnLayoutChange)) li.onLayoutChange(this, l, t, r, b, ol, ot, or, ob);
        }
        mPrivateFlags &= ~PFLAG_FORCE_LAYOUT;
    }
    protected boolean setFrame(int l, int t, int r, int b) {
        if (mLeft == l && mRight == r && mTop == t && mBottom == b) return false;
        int ow = mRight - mLeft, oh = mBottom - mTop, nw = r - l, nh = b - t;
        invalidateParent();
        mLeft = l; mTop = t; mRight = r; mBottom = b;
        if (ow != nw || oh != nh) sizeChange(nw, nh, ow, oh);
        else mMatrixDirty = true;
        invalidateParent();
        return true;
    }
    protected void onLayout(boolean changed, int l, int t, int r, int b) {}
    protected void onSizeChanged(int w, int h, int ow, int oh) {}
    /*
     * The view whose requestLayout is going up its parents now (Android's AttachInfo.mViewRequestingLayout): only that view is
     * told to its window when it asks while the window is being laid out (megler.ViewRoot.requestLayoutDuringLayout). Its
     * parents, being laid out, have their own request set, so the request stopped at them and was gone when their layout
     * ended -- the view left asking for good, every later request of it and of its children stopping at it: YouTube's
     * watch page kept its panel's views at 0x0 under the player (0.1.0.708).
     */
    private static View sRequestingLayout;
    /** The view whose requestLayout is going up now, for megler.ViewRoot to name what keeps a window laid out. */
    public static View meglerRequestingLayout() { return sRequestingLayout; }
    public void requestLayout() {
        boolean first = sRequestingLayout == null;
        if (first) {
            megler.ViewRoot r = mRoot;
            if (r != null && r.isInLayout() && !r.requestLayoutDuringLayout(this)) return;
            sRequestingLayout = this;
        }
        try {
            mPrivateFlags |= PFLAG_FORCE_LAYOUT;
            mOldWidthSpec = Integer.MIN_VALUE;
            if (mParent != null && !mParent.isLayoutRequested()) mParent.requestLayout();
            else if (mParent == null && mRoot != null) mRoot.requestLayout();
        } finally {
            if (first) sRequestingLayout = null;
        }
    }
    /** For megler.ViewRoot's second layout pass: whether this view still asks for layout. */
    public final boolean meglerLayoutForced() { return (mPrivateFlags & PFLAG_FORCE_LAYOUT) != 0; }
    /** ... its request and its parents' taken back (those that still ask), so that asking again goes up to the window. */
    public final void meglerUnforceLayoutUp() {
        for (View v = this; v != null && (v.mPrivateFlags & PFLAG_FORCE_LAYOUT) != 0; v = v.mParent instanceof View ? (View) v.mParent : null)
            v.mPrivateFlags &= ~PFLAG_FORCE_LAYOUT;
    }
    public void forceLayout() { mPrivateFlags |= PFLAG_FORCE_LAYOUT; mOldWidthSpec = Integer.MIN_VALUE; }
    public void addOnLayoutChangeListener(OnLayoutChangeListener l) { if (mOnLayoutChange == null) mOnLayoutChange = new ArrayList<>(); mOnLayoutChange.add(l); }
    public void removeOnLayoutChangeListener(OnLayoutChangeListener l) { if (mOnLayoutChange != null) mOnLayoutChange.remove(l); }
    public ViewGroup.LayoutParams getLayoutParams() { return mLayoutParams; }
    public void setLayoutParams(ViewGroup.LayoutParams p) {
        if (p == null) throw new NullPointerException("Layout parameters cannot be null");
        mLayoutParams = p;
        if (mRoot != null) p.resolveLayoutDirection(getLayoutDirection());
        if (mParent != null) mParent.onSetLayoutParams(this, p);
        requestLayout();
    }
    public int getBaseline() { return -1; }
    public void onConfigurationChanged(android.content.res.Configuration c) {}
    public void dispatchConfigurationChanged(android.content.res.Configuration c) { onConfigurationChanged(c); }

    // ---- insets
    public WindowInsets onApplyWindowInsets(WindowInsets i) {
        if (mFitsSystemWindows && !meglerOptionalFitsNot()) {
            setPadding(i.getSystemWindowInsetLeft(), i.getSystemWindowInsetTop(), i.getSystemWindowInsetRight(), i.getSystemWindowInsetBottom());
            return i.consumeSystemWindowInsets();
        }
        return i;
    }
    public WindowInsets dispatchApplyWindowInsets(WindowInsets i) {
        mLastInsets = i;
        return mOnApplyInsets != null ? mOnApplyInsets.onApplyWindowInsets(this, i) : onApplyWindowInsets(i);
    }
    public void setOnApplyWindowInsetsListener(OnApplyWindowInsetsListener l) { mOnApplyInsets = l; }
    public WindowInsets getRootWindowInsets() { return mRoot != null ? mRoot.insets() : null; }
    public WindowInsets computeSystemWindowInsets(WindowInsets in, Rect outLocal) { outLocal.set(in.getSystemWindowInsetLeft(), in.getSystemWindowInsetTop(), in.getSystemWindowInsetRight(), in.getSystemWindowInsetBottom()); return in.consumeSystemWindowInsets(); }
    public void requestApplyInsets() { if (mRoot != null) mRoot.requestApplyInsets(); }
    @Deprecated public void requestFitSystemWindows() { requestApplyInsets(); }
    protected boolean fitSystemWindows(Rect insets) { return false; }
    /*
     * The view's callback of inset animations (the keyboard's coming and going, megler.ViewRoot), and its part of their
     * dispatch, as Android's: the callback's own answer, which a ViewGroup then hands its children unless the callback's
     * dispatch mode stops it there. The original kept no callback, and answered every dispatch with null.
     */
    private WindowInsetsAnimation.Callback mInsetsAnimationCallback;
    public void setWindowInsetsAnimationCallback(WindowInsetsAnimation.Callback cb) { mInsetsAnimationCallback = cb; }
    /** Megler: the callback set, for ViewGroup's dispatch. */
    public final WindowInsetsAnimation.Callback meglerInsetsAnimationCallback() { return mInsetsAnimationCallback; }
    public boolean hasWindowInsetsAnimationCallback() { return mInsetsAnimationCallback != null; }
    public void dispatchWindowInsetsAnimationPrepare(WindowInsetsAnimation animation) {
        if (mInsetsAnimationCallback != null) mInsetsAnimationCallback.onPrepare(animation);
    }
    public WindowInsetsAnimation.Bounds dispatchWindowInsetsAnimationStart(WindowInsetsAnimation animation, WindowInsetsAnimation.Bounds bounds) {
        if (mInsetsAnimationCallback == null) return bounds;
        WindowInsetsAnimation.Bounds b = mInsetsAnimationCallback.onStart(animation, bounds);
        return b != null ? b : bounds;
    }
    public WindowInsets dispatchWindowInsetsAnimationProgress(WindowInsets insets, java.util.List<WindowInsetsAnimation> running) {
        if (mInsetsAnimationCallback == null) return insets;
        WindowInsets i = mInsetsAnimationCallback.onProgress(insets, running);
        return i != null ? i : insets;
    }
    public void dispatchWindowInsetsAnimationEnd(WindowInsetsAnimation animation) {
        if (mInsetsAnimationCallback != null) mInsetsAnimationCallback.onEnd(animation);
    }
    public WindowInsetsController getWindowInsetsController() {
        if (mRoot != null) return mRoot.insetsController();
        // not attached yet (an activity's onCreate): its parents', up to the window's decor, which has one from the start
        ViewParent p = getParent();
        return p instanceof View ? ((View) p).getWindowInsetsController() : null;
    }
    public void setSystemUiVisibility(int v) { mSystemUiVisibility = v; if (mRoot != null) mRoot.systemUiChanged(v); }
    public int getSystemUiVisibility() { return mSystemUiVisibility; }
    public int getWindowSystemUiVisibility() { return mRoot != null ? mRoot.systemUi() : mSystemUiVisibility; }
    public void setOnSystemUiVisibilityChangeListener(OnSystemUiVisibilityChangeListener l) { mOnSystemUi = l; }
    public void dispatchSystemUiVisibilityChanged(int v) { if (mOnSystemUi != null) mOnSystemUi.onSystemUiVisibilityChange(v); }
    public void onWindowSystemUiVisibilityChanged(int v) {}

    // ---- drawing
    /* As Android's invalidateInternal: the rectangle forms do not call the overridable invalidate(), which subclasses often
       override to invalidate their drawables (whose invalidateSelf comes back through invalidateDrawable) */
    private void invalidateMegler() {
        mPrivateFlags |= PFLAG_DIRTY;
        meglerInvalidateRefreshMarker();
        if (!meglerDefer()) meglerDirty(0, 0, getWidth(), getHeight(), true);
    }
    public void invalidate() { invalidateMegler(); }
    /*
     * Android's hidden invalidate(boolean), which is what the framework itself calls where a view's state changes under it --
     * a group as a child is added or removed, a view enabled, selected, padded, clipped, given a background or a size -- and
     * so what this framework calls there too: not the public invalidate(), which an app's view may have a method of its own
     * for. Telegram's UndoView has one that invalidates two of its fields, which its constructor sets after its first
     * addView: here addView called it, and the Profile screen ended there (NullPointerException in UndoView.invalidate).
     */
    public void invalidate(boolean invalidateCache) { invalidateMegler(); }
    public void invalidate(Rect dirty) {
        if (dirty == null) invalidateMegler();
        else meglerInvalidate(dirty.left, dirty.top, dirty.right, dirty.bottom);
    }
    public void invalidate(int l, int t, int r, int b) { meglerInvalidate(l, t, r, b); }
    /** Megler: a rectangle of the view's content invalidated; one round all of the view's box as invalidate(). */
    private void meglerInvalidate(int l, int t, int r, int b) {
        mPrivateFlags |= PFLAG_DIRTY;
        meglerInvalidateRefreshMarker();
        l -= mScrollX;
        t -= mScrollY;
        r -= mScrollX;
        b -= mScrollY;
        if (l <= 0 && t <= 0 && r >= getWidth() && b >= getHeight() && meglerDefer()) return;
        meglerDirty(l, t, r, b, true);
    }
    private void meglerInvalidateRefreshMarker() {
        ViewGroup parent = mParent;
        if (parent == null || parent.mMeglerRefreshIndicator != this) return;
        Drawable drawable = ((android.widget.ImageView) this).getDrawable();
        boolean running = drawable instanceof android.graphics.drawable.Animatable
                && ((android.graphics.drawable.Animatable) drawable).isRunning();
        if (drawable != parent.mMeglerRefreshDrawable || running != parent.mMeglerRefreshRunning)
            parent.invalidate(true);
    }
    /*
     * Megler: the view's whole box invalidated, where it draws through a list of its own that was recorded before: what of it
     * changed is left to the frame walk (megler.Gfx.damage), which, once the list is recorded again, compares it with the one
     * the last frame drew call by call, and the nodes it draws with theirs, and has only what changed drawn again -- not the
     * whole box. Compose's view (AndroidComposeView) invalidates itself whole for a change of any of its layers, and Spotify
     * drew a third of the screen again in every frame for its progress bar (package 662); a view that invalidates itself
     * whole to move a caret or a highlight did as much. False, and the box asked for as before, for a view with no list yet,
     * one that is not visible (which asks for nothing), and everywhere with the flag no-node-damage.
     */
    private boolean meglerDefer() {
        android.graphics.RenderNode n = mMeglerNode;
        if (n == null || mRoot == null || !n.hasDisplayList() || (mVisibility != VISIBLE && mAnimation == null) || !megler.ViewRoot.meglerNodeDamage())
            return false;
        meglerListInvalid();
        n.meglerDefer();
        megler.ViewRoot.scheduleFrame();
        return true;
    }
    /** This view's box as its parent draws it: what changes when it moves, is transformed, shows or hides. */
    void invalidateParent() { meglerDirty(0, 0, getWidth(), getHeight(), false); }
    /*
     * Megler: and the parent that looks at it is told, as Android's hardware-accelerated invalidation goes up through
     * ViewParent.onDescendantInvalidated: the nearest ViewGroup above whose class has one of its own -- Compose's
     * AndroidViewHolder, which records again the Compose layer that draws its views (layoutNode.invalidateLayer); Compose's
     * AndroidViewsHandler, which stops there. One that calls super goes on up from itself (ViewGroup.onDescendantInvalidated),
     * as Android's does; what that invalidates of the view's own is quiet (meglerInvalidateQuietly: its lists and its place
     * on the screen, its parents not told again). Without it a view in an AndroidView was drawn once, as Compose recorded its
     * layer, and never again: RUTUBE's player, a SurfaceView in one, got its film's frames and stayed black.
     *
     * Whether a group's class has one is looked up as the group is made, once a class (ViewGroup.mMeglerToldOfDescendants),
     * not as a view is invalidated: an app with no such group anywhere -- most -- pays one static read an invalidation
     * (ViewGroup.sMeglerAnyToldOfDescendants), and one with them a field read for each parent above.
     */
    private static boolean sQuiet;
    /** invalidate() without telling the parents (ViewGroup.onDescendantInvalidated tells them itself). */
    final void meglerInvalidateQuietly() {
        boolean was = sQuiet;
        sQuiet = true;
        try { invalidateMegler(); } finally { sQuiet = was; }
    }
    private static final java.util.concurrent.ConcurrentHashMap<Class<?>, Boolean> sOwnsDescendantInvalidated = new java.util.concurrent.ConcurrentHashMap<>();
    static boolean ownsDescendantInvalidated(Class<?> c) {
        Boolean own = sOwnsDescendantInvalidated.get(c);
        if (own == null) {
            own = false;
            for (Class<?> k = c; k != null && k != ViewGroup.class && k != View.class; k = k.getSuperclass()) {
                try {
                    k.getDeclaredMethod("onDescendantInvalidated", View.class, View.class);
                    own = true;
                    break;
                } catch (NoSuchMethodException | RuntimeException | LinkageError e) {
                    // (not this class's: its superclass is looked at)
                }
            }
            sOwnsDescendantInvalidated.put(c, own);
        }
        return own;
    }
    /** The nearest parent above `from` with an onDescendantInvalidated of its own told that `target` changed. */
    static void meglerTellParents(View from, View target) {
        if (!ViewGroup.sMeglerAnyToldOfDescendants) return;
        View child = from;
        for (ViewGroup p = from.mParent; p != null; child = p, p = p.mParent) {
            if (!p.mMeglerToldOfDescendants) continue;
            if (Looper.myLooper() == Looper.getMainLooper()) p.onDescendantInvalidated(child, target);
            return;
        }
    }
    /**
     * Megler: a rectangle of this view's box (its own coordinates, its scrolling not applied) is to be drawn again, as far as
     * it can be seen: through each transform, position and parent's scrolling up to the window, clipped where a parent clips
     * its children. `self`: as this view's own invalidation, which a view that is not visible does not make.
     */
    final void meglerDirty(float l, float t, float r, float b, boolean self) {
        // Megler: the list that draws what changed is to be recorded again -- this view's own, or its parent's for its place
        if (self) meglerListInvalid();
        else if (mParent != null) mParent.meglerListInvalid();
        if (!sQuiet && (!self || mVisibility == VISIBLE || mAnimation != null)) meglerTellParents(this, this);
        meglerDamage(l, t, r, b, self);
    }
    /** Megler: that rectangle of the view's box drawn again on the screen, every list as it is (meglerDirty without the lists). */
    final void meglerDamage(float l, float t, float r, float b, boolean self) {
        megler.ViewRoot root = mRoot;
        if (root == null) return;
        if (self && mVisibility != VISIBLE && mAnimation == null) return;
        RectF box = new RectF(l, t, r, b);
        View v = this;
        for (;;) {
            if (v.mAnimation != null) { root.invalidate(this); return; }
            ViewGroup p = v.mParent;
            if (p != null && p.getClipChildren() && !box.intersect(0, 0, v.getWidth(), v.getHeight())) return;
            if (!v.hasIdentityMatrix()) v.getMatrix().mapRect(box);
            box.offset(v.mLeft, v.mTop);
            if (p == null) break;
            v = p;
            if (v.mVisibility != VISIBLE && v.mAnimation == null) return;
            box.offset(-v.mScrollX, -v.mScrollY);
        }
        if (v.mRoot == root) root.meglerDirty(box, this);
    }
    /*
     * Megler: the view's own invalidation, or a rectangle's of it, from any thread: done on the main thread, as Android's
     * posts it there. It was the whole window's (ViewRoot.invalidateFromAnyThread), so a view that animated itself with
     * postInvalidateOnAnimation -- a progress indicator, a counter, a custom view's animator -- had the whole screen drawn
     * again in every frame: Yandex Maps redrew 100% of the screen ten times a second (package 527).
     */
    public void postInvalidate() {
        if (mRoot == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) invalidate();
        else megler.ViewRoot.mainHandler().post(this::invalidate);
    }
    public void postInvalidate(int l, int t, int r, int b) {
        if (mRoot == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) invalidate(l, t, r, b);
        else megler.ViewRoot.mainHandler().post(() -> invalidate(l, t, r, b));
    }
    public void postInvalidateDelayed(long ms) { postDelayed(this::invalidate, ms); }
    public void postInvalidateOnAnimation() { postInvalidate(); }
    public void postInvalidateOnAnimation(int l, int t, int r, int b) { postInvalidate(l, t, r, b); }
    public void invalidateDrawableMegler() { invalidate(); }
    void meglerDrawSurface(Canvas c) {}
    protected void onDraw(Canvas c) {}
    protected void dispatchDraw(Canvas c) {}
    public void onDrawForeground(Canvas c) {
        if (mForeground != null) {
            Rect b = new Rect(0, 0, getWidth(), getHeight()), out = new Rect();
            if (mForegroundGravity == Gravity.FILL) out.set(b);
            else Gravity.apply(mForegroundGravity, mForeground.getIntrinsicWidth(), mForeground.getIntrinsicHeight(), b, out);
            mForeground.setBounds(out);
            c.save(); c.translate(mScrollX, mScrollY);
            mForeground.draw(c);
            c.restore();
        }
    }
    /** Background, content, children, foreground; the canvas is already in this view's coordinates. */
    public void draw(Canvas c) {
        if (megler.NativeTextOverlay.hidesText(this)) {
            mPrivateFlags &= ~PFLAG_DIRTY;
            return;
        }
        Rect nativeTextClip = megler.NativeComposeTextOverlay.clipRectFor(this);
        int save = nativeTextClip == null ? -1 : c.save();
        if (nativeTextClip != null) c.clipOutRect(nativeTextClip);
        try {
            mPrivateFlags &= ~PFLAG_DIRTY;
            if (!megler.ComposeSemanticControls.draw(this, c)) meglerDrawContent(c);
        } finally {
            if (save >= 0) c.restoreToCount(save);
        }
    }
    /** Megler: draw()'s body, for megler.ComposeSemanticControls to record once and play around its native controls. */
    public final void meglerDrawContent(Canvas c) {
        drawBackground(c);
        meglerDrawSurface(c);
        if ((mPrivateFlags & PFLAG_WILL_NOT_DRAW) == 0 || !(this instanceof ViewGroup)) onDraw(c);
        dispatchDraw(c);
        onDrawForeground(c);
        if (mOverlay != null && !mOverlay.isEmpty()) mOverlay.meglerDraw(c);
    }
    private void drawBackground(Canvas c) {
        Drawable bg = mBackground;
        if (bg == null) return;
        bg.setBounds(0, 0, getWidth(), getHeight());
        if (mScrollX != 0 || mScrollY != 0) c.translate(mScrollX, mScrollY);
        /* An app profile's widget (megler.AppUiProfile): its background is the widget's picture, replaced, not drawn. */
        if (megler.AppUiProfile.drawBackground(this, c)) {
            if (mScrollX != 0 || mScrollY != 0) c.translate(-mScrollX, -mScrollY);
            return;
        }
        boolean panel = megler.NativeSceneSemantics.panelRole(this) != 0 && getWidth() > 0 && getHeight() > 0 &&
                c.beginAuroraNativeFallback(megler.Gfx.CONTROL_PANEL, 0, 0, getWidth(), getHeight(),
                        0, 0, megler.Gfx.CONTROL_ENABLED, 0);
        boolean ripple = megler.NativeSceneSemantics.panelRipple(this, bg) && getWidth() > 0 && getHeight() > 0 &&
                c.drawAuroraNativeControl(megler.Gfx.SEMANTIC_BEGIN, 0, 0, getWidth(), getHeight(),
                        0, 0, megler.Gfx.SEMANTIC_PANEL_RIPPLE, mAccessibilityViewId);
        int iconRole = bg.getCurrent() instanceof android.graphics.drawable.VectorDrawable
                ? megler.NativeSceneSemantics.panelIconRole(this, bg) : 0;
        boolean icon = iconRole != 0 && getWidth() > 0 && getHeight() > 0 &&
                c.drawAuroraNativeControl(megler.Gfx.SEMANTIC_BEGIN, 0, 0, getWidth(), getHeight(),
                        0, 0, iconRole, mAccessibilityViewId);
        try {
            if (!meglerDrawBackground(c, bg)) bg.draw(c);
            if (ripple) c.drawAuroraNativeControl(megler.Gfx.CONTROL_PANEL_HIGHLIGHT, 0, 0,
                    getWidth(), getHeight(), 0, 0, (isEnabled() ? megler.Gfx.CONTROL_ENABLED : 0) |
                    (isPressed() ? megler.Gfx.CONTROL_ACTIVE : 0), 0);
        } finally {
            if (icon) c.drawAuroraNativeControl(megler.Gfx.SEMANTIC_END, 0, 0, getWidth(), getHeight(),
                    0, 0, iconRole, mAccessibilityViewId);
            if (ripple) c.drawAuroraNativeControl(megler.Gfx.SEMANTIC_END, 0, 0, getWidth(), getHeight(),
                    0, 0, megler.Gfx.SEMANTIC_PANEL_RIPPLE, mAccessibilityViewId);
            if (panel) c.endAuroraNativeFallback();
        }
        if (mScrollX != 0 || mScrollY != 0) c.translate(-mScrollX, -mScrollY);
    }
    protected boolean meglerDrawBackground(Canvas c, Drawable background) { return false; }
    /*
     * trace-views (megler.ViewRoot's window pictures): each view as its parent draws it, indented by its depth -- where, its
     * transform, alpha, the canvas's clip then, its layer, and why it was not drawn. TikTok Lite's feed and its consent dialog
     * drew nothing below some view of their own on a Lumia 650, the views all there (package 623).
     */
    public static volatile boolean sMeglerTraceDraw;
    private void meglerTraceDraw(Canvas c, ViewGroup parent, float alpha, String why) {
        if (!megler.Native.diagnosticCaptureEnabled()) return;
        Rect clip = new Rect();
        boolean any = c.getClipBounds(clip);
        StringBuilder b = new StringBuilder();
        for (ViewParent p = getParent(); p instanceof View; p = ((View) p).getParent()) b.append(' ');
        b.append(getClass().getName()).append(' ').append(mLeft).append(',').append(mTop).append(' ').append(getWidth()).append('x').append(getHeight());
        if (!hasIdentityMatrix()) b.append(" matrix ").append(getMatrix().toShortString());
        b.append(" alpha ").append(alpha).append(" clip ").append(any ? clip.toShortString() : "EMPTY");
        if (mLayerType != LAYER_TYPE_NONE) b.append(" layer ").append(mLayerType);
        if (getClipToOutline()) b.append(" clipped to its outline");
        if (mClipBounds != null) b.append(" clipBounds ").append(mClipBounds.toShortString());
        // Its background and foreground, with the colour where a drawable has one (a colour that came out wrong is seen so).
        if (mBackground != null) b.append(" bg ").append(meglerDescribe(mBackground));
        if (mForeground != null) b.append(" fg ").append(meglerDescribe(mForeground));
        if (meglerListable() && meglerListsOn()) b.append(" (its list)");
        if (why != null) b.append(": ").append(why);
        android.util.Log.d("ViewDraw", b.toString());
    }
    /* A drawable for trace-views: its class, its colour where it is a colour or a shape of one, its alpha. */
    public static String meglerDescribeDrawable(android.graphics.drawable.Drawable d) { return meglerDescribe(d); }
    static String meglerDescribe(android.graphics.drawable.Drawable d) {
        StringBuilder b = new StringBuilder(d.getClass().getName());
        try {
            if (d instanceof android.graphics.drawable.ColorDrawable) b.append(" #").append(Integer.toHexString(((android.graphics.drawable.ColorDrawable) d).getColor()));
            else if (d instanceof android.graphics.drawable.GradientDrawable) {
                android.content.res.ColorStateList c = ((android.graphics.drawable.GradientDrawable) d).getColor();
                if (c != null) b.append(" #").append(Integer.toHexString(c.getDefaultColor()));
            }
            if (d.getAlpha() != 255) b.append(" alpha ").append(d.getAlpha());
        } catch (RuntimeException e) {
            b.append(" (").append(e.getClass().getSimpleName()).append(')');
        }
        return b.toString();
    }
    /** As a parent draws a child: its position, transform, alpha and clip, then draw(). */
    void drawFromParent(Canvas c, ViewGroup parent) {
        if (megler.NativeCompatAppBar.suppressesDrawing(this)) return;
        boolean animating = false;
        if (mAnimation != null) {
            Animation a = mAnimation;
            if (!a.isInitialized()) {
                a.initialize(getWidth(), getHeight(), parent.getWidth(), parent.getHeight());
                // its listener told through the view's handler, as Android's applyLegacyAnimation has it (Animation.fireStart)
                android.os.Handler h = getHandler();
                if (h != null) a.setListenerHandler(h);
                onAnimationStart();
            }
            mAnimTx.clear();
            ViewGroup mine = mParent;
            animating = a.getTransformation(android.view.animation.AnimationUtils.currentAnimationTimeMillis(), mAnimTx, 1f);
            if (animating) invalidateParent();
            else if (!a.getFillAfter()) { mAnimation = null; onAnimationEnd(); }
            // Megler: a set's listener, told inside that, took the view from its parent (see the top of this file)
            if (mParent != mine) return;
        }
        if (mVisibility != VISIBLE && !animating) return;
        int save = c.save();
        c.translate(mLeft, mTop);
        if (!hasIdentityMatrix()) c.concat(getMatrix());
        float alpha = mAlpha;
        if (mAnimation != null) { if (!mAnimTx.getMatrix().isIdentity()) c.concat(mAnimTx.getMatrix()); alpha *= mAnimTx.getAlpha(); }
        if (alpha <= 0.002f) {
            if (sMeglerTraceDraw) meglerTraceDraw(c, parent, alpha, "not drawn: its alpha is " + alpha);
            c.restoreToCount(save);
            return;
        }
        int w = getWidth(), h = getHeight();
        if (parent.getClipChildren()) c.clipRect(0, 0, w, h);
        // Megler: while the window draws only part of itself, a child wholly outside that part is not drawn
        if (megler.ViewRoot.meglerDrawingPart() && parent.getClipChildren() && c.quickReject(0, 0, w, h)) { c.restoreToCount(save); return; }
        if (mClipBounds != null) c.clipRect(mClipBounds);
        if (mRevealClip != null) { Path p = new Path(); p.addCircle(mRevealClip[0], mRevealClip[1], mRevealClip[2], Path.Direction.CW); c.clipPath(p); }
        // Megler: a view drawn through a list of its own is clipped to its outline by its node (meglerNodeOutline). One with no
        // list, or blurred, is clipped here, its background's bounds made its size first, as its draw makes them.
        boolean listed = w > 0 && h > 0 && meglerListable() && meglerListsOn();
        if (getClipToOutline() && mOutlineProvider != null && (!listed || meglerBlurred())) {
            if (mBackground != null) mBackground.setBounds(0, 0, w, h);
            Outline o = new Outline();
            mOutlineProvider.getOutline(this, o);
            if (o.mRect != null) {
                if (o.mRadius > 0) { Path p = new Path(); p.addRoundRect(new RectF(o.mRect), o.mRadius, o.mRadius, Path.Direction.CW); c.clipPath(p); }
                else c.clipRect(o.mRect);
            } else if (o.mPath != null) c.clipPath(o.mPath);
        }
        if (sMeglerTraceDraw) meglerTraceDraw(c, parent, alpha, null);
        /* a view with a layer (software or hardware) draws into one of its own, as Android's: its blending (a DST_IN mask, a CLEAR)
           then stays inside it instead of reaching what is under it in the window */
        /* a view with a blur RenderEffect draws into a layer that is put onto what is under it blurred (the shell's save_layer_blur) */
        if (meglerBlurred()) {
            int a = Math.round(alpha * 255);
            if (mLayerPaint != null) a = a * mLayerPaint.getAlpha() / 255;
            c.meglerSaveLayerBlur(0, 0, w, h, a, mRenderEffect.meglerBlurX(), mRenderEffect.meglerBlurY(), mRenderEffect.meglerClamp());
        } else if (alpha < 0.998f || mLayerType != LAYER_TYPE_NONE) {
            int a = Math.round(alpha * 255);
            if (mLayerPaint != null) a = a * mLayerPaint.getAlpha() / 255;
            c.saveLayerAlpha(0, 0, w, h, a);
        }
        if (listed) {
            meglerDrawList(c, w, h);
            c.restoreToCount(save);
            return;
        }
        c.translate(-mScrollX, -mScrollY);
        megler.ViewRoot.ScreenCanvas screen = c instanceof megler.ViewRoot.ScreenCanvas ? (megler.ViewRoot.ScreenCanvas) c : null;
        long was = screen != null ? screen.meglerViewSize(w, h) : 0;
        // A view without a list of its own drawing into its parent's, or into the window's frame as a child of the window's
        // root (megler.ViewRoot.ScreenCanvas): that canvas is not hardware accelerated for it, except for a native WebView.
        boolean noList = !meglerListable() && !meglerWebOnGpu();
        android.graphics.RecordingCanvas soft = noList && c instanceof android.graphics.RecordingCanvas ? (android.graphics.RecordingCanvas) c : null;
        boolean wasSoft = soft != null && soft.meglerSoftware(true);
        boolean wasScreenSoft = noList && screen != null && screen.meglerSoftware(true);
        try {
            if (!megler.NativeTextOverlay.hidesText(this)) draw(c);
        } finally {
            if (screen != null) screen.meglerViewSizeBack(was);
            if (soft != null) soft.meglerSoftware(wasSoft);
            if (noList && screen != null) screen.meglerSoftware(wasScreenSoft);
        }
        c.restoreToCount(save);
    }

    /*
     * Megler: display lists, as Android's views have (each its RenderNode, hardware acceleration being on for every app
     * written for Android 4 or later). A view's draw() -- its background, onDraw, its children, its foreground -- is recorded
     * into a list of its own, of its own size, and the list is drawn where the view is drawn (drawFromParent) until something
     * makes it invalid; a parent's list draws each child's list by reference, so a child drawn again leaves its parent's list
     * as it is. Before a frame is drawn every invalid list under a valid one is recorded again where it stands
     * (meglerUpdateLists, as Android's updateDisplayListIfDirty). The original drew every view again whenever any part of
     * the screen over it was drawn: Yandex Maps' sheet of cards and its controls had their Java drawing run again in nearly
     * every frame as the map under them moved (package 537). Where the list goes invalid:
     *  - the view's own invalidation (invalidate, invalidateDrawable, a scroll): its list;
     *  - a change of where its parent draws it -- moved, transformed, shown or hidden, made translucent (invalidateParent),
     *    a child added or removed (ViewGroup, overlaid): the parent's list;
     *  - a view without a list of its own (a SurfaceView, a TextureView, a WebView, whose pictures come from elsewhere) makes
     *    the list it was recorded into invalid instead;
     *  - a new size: recorded again at it. Detached from the window: the list let go.
     * The flag no-view-lists draws every view again as before.
     */
    private android.graphics.RenderNode mMeglerNode;
    private boolean mMeglerListValid;
    private int mMeglerRecordedSemanticRole;
    /** A list below this view is invalid: the way down to it, for meglerUpdateLists. */
    boolean mMeglerSubtreeInvalid;
    private static int sMeglerLists = -1;

    static boolean meglerListsOn() {
        if (sMeglerLists < 0) sMeglerLists = megler.Native.flag("no-view-lists") ? 0 : 1;
        return sMeglerLists > 0;
    }
    /** Megler: whether views draw through lists of their own, for megler.ViewRoot. */
    public static boolean meglerViewLists() { return meglerListsOn(); }

    /** Whether this view draws through a list of its own: not a surface's, a texture's or a WebView's. */
    boolean meglerListable() {
        return !(this instanceof SurfaceView) && !(this instanceof TextureView) && !(this instanceof android.webkit.WebView);
    }

    /** Native WebViews record a scene item. */
    final boolean meglerWebOnGpu() {
        return this instanceof android.webkit.WebView &&
                ((android.webkit.WebView) this).meglerUsesAuroraScene();
    }

    /** The list of the nearest view at or above this one that keeps one made invalid, and the way down to it noted. */
    final void meglerListInvalid() {
        View v = this;
        while (v != null && !v.meglerListable()) v = v.mParent;
        if (v == null) return;
        v.mMeglerListValid = false;
        for (View p = v.mParent; p != null && !p.mMeglerSubtreeInvalid; p = p.mParent) p.mMeglerSubtreeInvalid = true;
    }

    final void meglerSceneParentChanged() {
        if (mMeglerNode != null && (this instanceof android.widget.ImageView ||
                mBackground instanceof android.graphics.drawable.RippleDrawable ||
                megler.NativeSceneSemantics.sceneRole(this) != mMeglerRecordedSemanticRole))
            meglerListInvalid();
        if (this instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) this;
            for (int i = 0; i < group.getChildCount(); ++i)
                group.getChildAt(i).meglerSceneParentChanged();
        }
    }

    private void meglerDrawList(Canvas c, int w, int h) {
        android.graphics.RenderNode n = mMeglerNode;
        if (n == null) {
            n = new android.graphics.RenderNode(getClass().getName());
            n.setClipToBounds(false);
            n.meglerSetView();
            mMeglerNode = n;
        }
        if (!mMeglerListValid || !n.hasDisplayList() || n.getWidth() != w || n.getHeight() != h) meglerRecord(n, w, h);
        c.drawRenderNode(n);
    }

    private void meglerRecord(android.graphics.RenderNode n, int w, int h) {
        n.setPosition(0, 0, w, h);
        // (Valid before it is recorded: an invalidation while it is, an animation's, makes it invalid again.)
        mMeglerListValid = true;
        Canvas rc = n.meglerBeginViewRecording(w, h);
        int save = rc.save();
        int semanticRole = megler.NativeSceneSemantics.sceneRole(this);
        mMeglerRecordedSemanticRole = semanticRole;
        boolean semantic = semanticRole != 0 && w > 0 && h > 0 && rc.drawAuroraNativeControl(
                megler.Gfx.SEMANTIC_BEGIN, 0, 0, w, h, 0, 0, semanticRole, mAccessibilityViewId);
        try {
            rc.translate(-mScrollX, -mScrollY);
            if (!megler.NativeTextOverlay.hidesText(this)) draw(rc);
        } catch (RuntimeException e) {
            // A view whose drawing throws keeps in its list what it drew before, and the lists of the views around it go on
            // with the views after it, as Android's would not (it ends the app). Out of this view, the exception cut every
            // list above it short, and they stayed so: Telegram's chat list cell throws in its onDraw, and the chat went
            // black where the lists after it should have drawn (package 545).
            sMeglerThrew++;
            if (sMeglerThrew <= 5 || sMeglerThrew % 100 == 0)
                android.util.Log.e("MeglerViews", "drawing " + getClass().getName() + " into its display list threw (" + sMeglerThrew + " times)", e);
        } finally {
            if (semantic) rc.drawAuroraNativeControl(
                    megler.Gfx.SEMANTIC_END, 0, 0, w, h, 0, 0, semanticRole, mAccessibilityViewId);
            rc.restoreToCount(save);
            n.endRecording();
        }
        meglerNodeOutline(n);
    }
    private static int sMeglerThrew;

    /*
     * Megler: a view clipped to its outline (setClipToOutline: androidx's CardView clips itself to its rounded background so)
     * is clipped by its own node, as Android's RenderNode clips it (setOutline, setClipToOutline): the outline worked out here,
     * as the view's list has been recorded -- its background's bounds are its size now (drawBackground), as Android rebuilds
     * the outline after setBackgroundBounds -- and again each time the list is recorded again, which whatever makes Android
     * rebuild it brings about: a new size, a new background, the background invalidating itself, invalidateOutline,
     * setOutlineProvider, setClipToOutline. The parent's list draws the node by reference and holds no outline of its own.
     *
     * It was a clip that drawFromParent put in the parent's list, worked out before the view's own list was recorded, and
     * kept for as long as the parent's list was kept. WhatsApp's first screen (com.whatsapp.registration.app.EULA) gives the
     * card that holds its "Accept and continue" button a plain colour once the screen is laid out, before its first frame,
     * from its ScrollView's global layout listener (CardView.setCardElevation(8), View.setBackgroundColor): a ColorDrawable
     * whose bounds were empty when the parent recorded the card. Its outline was a rectangle of nothing, and neither the card
     * nor its button was ever drawn, scrolled to or not (0.1.0.685, a Lumia 650).
     *
     * A blurred view is clipped by its parent still (drawFromParent): Android clips the blurred picture to the outline, not
     * what is blurred. The Outline is one for all (the main thread's), as Android's AttachInfo has one.
     */
    private static final Outline sMeglerOutline = new Outline();
    private void meglerNodeOutline(android.graphics.RenderNode n) {
        if (!getClipToOutline() || mOutlineProvider == null || meglerBlurred()) {
            n.meglerViewOutline(null);
            return;
        }
        Outline o = sMeglerOutline;
        o.setEmpty();
        o.setAlpha(1f);
        mOutlineProvider.getOutline(this, o);
        n.meglerViewOutline(o);
    }

    /** Whether the view is drawn blurred, through a layer of the shell's (drawFromParent): its RenderEffect's blur. */
    private boolean meglerBlurred() { return mRenderEffect != null && mRenderEffect.meglerBlurs(); }

    /** Megler: before a frame, every invalid list of this view's subtree under a valid one recorded again where it stands. */
    public void meglerUpdateLists() {
        if (megler.NativeCompatAppBar.suppressesDrawing(this)) return;
        android.graphics.RenderNode n = mMeglerNode;
        if (n != null && !mMeglerListValid && n.hasDisplayList() && mVisibility == VISIBLE) {
            int w = getWidth(), h = getHeight();
            if (w > 0 && h > 0) meglerRecord(n, w, h);
        }
        if (mMeglerSubtreeInvalid) {
            mMeglerSubtreeInvalid = false;
            if (this instanceof ViewGroup) {
                ViewGroup g = (ViewGroup) this;
                for (int i = 0; i < g.getChildCount(); i++) {
                    View ch = g.getChildAt(i);
                    if (ch != null) ch.meglerUpdateLists();
                }
            }
        }
    }

    // ---- scrolling
    public final int getScrollX() { return mScrollX; }
    public final int getScrollY() { return mScrollY; }
    public void setScrollX(int x) { scrollTo(x, mScrollY); }
    public void setScrollY(int y) { scrollTo(mScrollX, y); }
    public void scrollTo(int x, int y) {
        if (mScrollX != x || mScrollY != y) {
            int ox = mScrollX, oy = mScrollY;
            mScrollX = x; mScrollY = y;
            onScrollChanged(x, y, ox, oy);
            invalidate();
        }
    }
    public void scrollBy(int x, int y) { scrollTo(mScrollX + x, mScrollY + y); }
    protected void onScrollChanged(int l, int t, int ol, int ot) {
        if (mOnScrollChange != null) mOnScrollChange.onScrollChange(this, l, t, ol, ot);
        if (mRoot != null) mRoot.observer().dispatchOnScrollChanged();
    }
    public void setOnScrollChangeListener(OnScrollChangeListener l) { mOnScrollChange = l; }
    public void computeScroll() {}
    public boolean canScrollHorizontally(int dir) { int off = computeHorizontalScrollOffset(), range = computeHorizontalScrollRange() - computeHorizontalScrollExtent(); if (range == 0) return false; return dir < 0 ? off > 0 : off < range - 1; }
    public boolean canScrollVertically(int dir) { int off = computeVerticalScrollOffset(), range = computeVerticalScrollRange() - computeVerticalScrollExtent(); if (range == 0) return false; return dir < 0 ? off > 0 : off < range - 1; }
    protected int computeHorizontalScrollRange() { return getWidth(); }
    protected int computeHorizontalScrollOffset() { return mScrollX; }
    protected int computeHorizontalScrollExtent() { return getWidth(); }
    protected int computeVerticalScrollRange() { return getHeight(); }
    protected int computeVerticalScrollOffset() { return mScrollY; }
    protected int computeVerticalScrollExtent() { return getHeight(); }
    protected boolean awakenScrollBars() { return false; }
    protected boolean awakenScrollBars(int d) { return false; }
    protected boolean overScrollBy(int dx, int dy, int sx, int sy, int rx, int ry, int mx, int my, boolean touch) {
        int nx = sx + dx, ny = sy + dy;
        boolean cx = false, cy = false;
        if (nx > rx + mx) { nx = rx + mx; cx = true; } else if (nx < -mx) { nx = -mx; cx = true; }
        if (ny > ry + my) { ny = ry + my; cy = true; } else if (ny < -my) { ny = -my; cy = true; }
        onOverScrolled(nx, ny, cx, cy);
        return cx || cy;
    }
    protected void onOverScrolled(int x, int y, boolean cx, boolean cy) {}
    private boolean mMeglerScrollContainer;
    public boolean isScrollContainer() { return mMeglerScrollContainer; }
    public void setScrollContainer(boolean c) { mMeglerScrollContainer = c; }
    public boolean requestRectangleOnScreen(Rect r) { return requestRectangleOnScreen(r, false); }
    public boolean requestRectangleOnScreen(Rect r, boolean immediate) {
        View child = this; ViewGroup parent = mParent; Rect pos = new Rect(r);
        boolean scrolled = false;
        while (parent != null) {
            scrolled |= parent.requestChildRectangleOnScreen(child, pos, immediate);
            pos.offset(child.mLeft - child.mScrollX, child.mTop - child.mScrollY);
            child = parent; parent = parent.mParent;
        }
        return scrolled;
    }

    // ---- focus
    public boolean isFocusable() { return mFocusable; }
    public int getFocusable() { return mFocusable ? FOCUSABLE : NOT_FOCUSABLE; }
    public void setFocusable(boolean f) { mFocusable = f; if (!f) mFocusableInTouchMode = false; }
    public void setFocusable(int f) { setFocusable(f != NOT_FOCUSABLE); }
    public boolean isFocusableInTouchMode() { return mFocusableInTouchMode; }
    public void setFocusableInTouchMode(boolean f) { mFocusableInTouchMode = f; if (f) mFocusable = true; }
    public void setFocusedByDefault(boolean f) {}
    public void setDefaultFocusHighlightEnabled(boolean b) {}
    public boolean isFocused() { return (mPrivateFlags & PFLAG_FOCUSED) != 0; }
    public boolean hasFocus() { return isFocused(); }
    public boolean gatherTransparentRegion(android.graphics.Region r) { return true; }
    public final void saveAttributeDataForStyleable(android.content.Context c, int[] styleable, android.util.AttributeSet attrs, android.content.res.TypedArray t, int defStyleAttr, int defStyleRes) {}
    public int[] getAttributeResolutionStack(int attribute) { return new int[0]; }
    public java.util.Map<Integer, Integer> getAttributeSourceResourceMap() { return new java.util.HashMap<>(); }
    public int getExplicitStyle() { return 0; }
    public boolean hasExplicitFocusable() { return hasFocusable(); }
    public boolean hasFocusable() { return mVisibility == VISIBLE && mEnabled && mFocusable; }
    public View findFocus() { return isFocused() ? this : null; }
    public final boolean requestFocus() { return requestFocus(FOCUS_DOWN); }
    public final boolean requestFocus(int dir) { return requestFocus(dir, null); }
    public boolean requestFocus(int dir, Rect prev) { return requestFocusNoSearch(dir, prev); }
    boolean requestFocusNoSearch(int dir, Rect prev) {
        if (!mFocusable || mVisibility != VISIBLE || !mEnabled) return false;
        if (!mFocusableInTouchMode && isInTouchMode()) return false;
        for (ViewGroup p = mParent; p != null; p = p.mParent) if (p.getDescendantFocusability() == ViewGroup.FOCUS_BLOCK_DESCENDANTS) return false;
        handleFocusGainInternal(dir, prev);
        return true;
    }
    public final boolean requestFocusFromTouch() { return requestFocus(); }
    void handleFocusGainInternal(int dir, Rect prev) {
        if (isFocused()) return;
        View old = mRoot != null ? mRoot.focused() : null;
        if (old != null && old != this) old.unFocus(this);
        mPrivateFlags |= PFLAG_FOCUSED;
        if (mParent != null) mParent.requestChildFocus(this, this);
        if (mRoot != null) mRoot.setFocused(this);
        onFocusChanged(true, dir, prev);
        refreshDrawableState();
    }
    void unFocus(View newFocus) {
        if (!isFocused()) return;
        mPrivateFlags &= ~PFLAG_FOCUSED;
        onFocusChanged(false, 0, null);
        refreshDrawableState();
    }
    public void clearFocus() {
        if (!isFocused()) return;
        unFocus(null);
        if (mParent != null) mParent.clearChildFocus(this);
        if (mRoot != null && mRoot.focused() == this) mRoot.setFocused(null);
    }
    protected void onFocusChanged(boolean gain, int dir, Rect prev) {
        if (mOnFocusChange != null) mOnFocusChange.onFocusChange(this, gain);
        if (mRoot != null) mRoot.observer().dispatchOnGlobalFocusChange(gain ? null : this, gain ? this : null);
        if (!gain && isPressed()) setPressed(false);
    }
    public void setOnFocusChangeListener(OnFocusChangeListener l) { mOnFocusChange = l; }
    public OnFocusChangeListener getOnFocusChangeListener() { return mOnFocusChange; }
    public View focusSearch(int dir) { return mParent != null ? mParent.focusSearch(this, dir) : null; }
    public void addFocusables(ArrayList<View> views, int dir) { addFocusables(views, dir, FOCUSABLES_TOUCH_MODE); }
    public void addFocusables(ArrayList<View> views, int dir, int mode) { if (mFocusable && mVisibility == VISIBLE && mEnabled && (mode != FOCUSABLES_TOUCH_MODE || mFocusableInTouchMode)) views.add(this); }
    public ArrayList<View> getFocusables(int dir) { ArrayList<View> r = new ArrayList<>(); addFocusables(r, dir); return r; }
    public void addTouchables(ArrayList<View> views) { if ((mClickable || mLongClickable) && mVisibility == VISIBLE && mEnabled) views.add(this); }
    public ArrayList<View> getTouchables() { ArrayList<View> r = new ArrayList<>(); addTouchables(r); return r; }
    public void setNextFocusDownId(int id) { mNextFocusDown = id; } public int getNextFocusDownId() { return mNextFocusDown; }
    public void setNextFocusUpId(int id) { mNextFocusUp = id; } public int getNextFocusUpId() { return mNextFocusUp; }
    public void setNextFocusLeftId(int id) { mNextFocusLeft = id; } public int getNextFocusLeftId() { return mNextFocusLeft; }
    public void setNextFocusRightId(int id) { mNextFocusRight = id; } public int getNextFocusRightId() { return mNextFocusRight; }
    public void setNextFocusForwardId(int id) { mNextFocusForward = id; } public int getNextFocusForwardId() { return mNextFocusForward; }
    public boolean restoreDefaultFocus() { return requestFocus(); }
    public void setKeyboardNavigationCluster(boolean c) {}
    public boolean onCheckIsTextEditor() { return false; }
    public android.view.inputmethod.InputConnection onCreateInputConnection(android.view.inputmethod.EditorInfo o) { return null; }
    public boolean checkInputConnectionProxy(View v) { return false; }
    public void cancelPendingInputEvents() { removeCallbacks(mPendingLongPress); mPrivateFlags &= ~PFLAG_PREPRESSED; }
    public void setPointerIcon(PointerIcon p) {}
    public PointerIcon getPointerIcon() { return null; }
    public PointerIcon onResolvePointerIcon(MotionEvent e, int i) { return null; }
    public void releasePointerCapture() {}
    public void requestPointerCapture() {}
    public boolean hasPointerCapture() { return false; }
    public void setAllowClickWhenDisabled(boolean b) {}

    // ---- input
    public void setOnTouchListener(OnTouchListener l) { if (mOnTouch != l) { mOnTouch = l; invalidate(); } }
    public void setOnKeyListener(OnKeyListener l) { mOnKey = l; }
    public void setOnClickListener(OnClickListener l) { if (!mClickable) setClickable(true); mOnClick = l; }
    public boolean hasOnClickListeners() { return mOnClick != null; }
    public boolean meglerHasCustomInputListeners() {
        return mOnTouch != null || mOnKey != null || mOnClick != null || mOnLongClick != null
                || mOnContextClick != null || mOnGeneric != null || mOnHover != null || mOnContextMenu != null;
    }
    public void setOnLongClickListener(OnLongClickListener l) { if (!mLongClickable) setLongClickable(true); mOnLongClick = l; }
    public boolean hasOnLongClickListeners() { return mOnLongClick != null; }
    public void setOnContextClickListener(OnContextClickListener l) { if (!mContextClickable) mContextClickable = true; mOnContextClick = l; }
    public void setOnGenericMotionListener(OnGenericMotionListener l) { mOnGeneric = l; }
    public void setOnHoverListener(OnHoverListener l) { mOnHover = l; }
    public void setOnCapturedPointerListener(OnCapturedPointerListener l) {}
    public void setOnCreateContextMenuListener(OnCreateContextMenuListener l) { if (!mLongClickable) setLongClickable(true); mOnContextMenu = l; }
    public void createContextMenu(ContextMenu m) {
        ContextMenu.ContextMenuInfo info = getContextMenuInfo();
        megler.MenuImpl menu = (megler.MenuImpl) m;
        menu.meglerSetCurrentMenuInfo(info);
        try {
            onCreateContextMenu(m);
            if (mOnContextMenu != null) mOnContextMenu.onCreateContextMenu(m, this, info);
        } finally {
            menu.meglerSetCurrentMenuInfo(null);
        }
        ViewParent parent = getParent();
        if (parent != null) parent.createContextMenu(m);
    }
    protected ContextMenu.ContextMenuInfo getContextMenuInfo() { return null; }
    public boolean showContextMenu() { ViewParent parent = getParent(); return parent != null && parent.showContextMenuForChild(this); }
    public boolean showContextMenu(float x, float y) { ViewParent parent = getParent(); return parent != null && parent.showContextMenuForChild(this, x, y); }
    public void setOnDragListener(OnDragListener l) { mOnDrag = l; }
    public boolean startDrag(android.content.ClipData d, DragShadowBuilder s, Object local, int flags) { return false; }
    public final boolean startDragAndDrop(android.content.ClipData d, DragShadowBuilder s, Object local, int flags) { return false; }
    public boolean onDragEvent(DragEvent e) { return false; }
    public boolean dispatchDragEvent(DragEvent e) { return mOnDrag != null && mOnDrag.onDrag(this, e) || onDragEvent(e); }
    public static class DragShadowBuilder {
        private final View mView;
        public DragShadowBuilder(View v) { mView = v; }
        public DragShadowBuilder() { mView = null; }
        public final View getView() { return mView; }
        public void onProvideShadowMetrics(Point size, Point touch) {}
        public void onDrawShadow(Canvas c) {}
    }
    public void addOnUnhandledKeyEventListener(OnUnhandledKeyEventListener l) { if (mOnUnhandledKey == null) mOnUnhandledKey = new ArrayList<>(); mOnUnhandledKey.add(l); }
    public void removeOnUnhandledKeyEventListener(OnUnhandledKeyEventListener l) { if (mOnUnhandledKey != null) mOnUnhandledKey.remove(l); }

    public boolean performClick() {
        if (mOnClick != null) { playSoundEffect(SoundEffectConstants.CLICK); mOnClick.onClick(this); return true; }
        return false;
    }
    public boolean callOnClick() { if (mOnClick != null) { mOnClick.onClick(this); return true; } return false; }
    /* Where the long click being performed was pressed, as Android keeps it: performLongClick(x, y) goes through an override
       of performLongClick() and the context menu opens at that point; NaN when the long click has no point. */
    private float mLongClickX = Float.NaN, mLongClickY = Float.NaN;
    public boolean performLongClick() {
        boolean handled = false;
        if (mOnLongClick != null) handled = mOnLongClick.onLongClick(this);
        if (!handled) handled = Float.isNaN(mLongClickX) || Float.isNaN(mLongClickY) ? showContextMenu() : showContextMenu(mLongClickX, mLongClickY);
        if (handled) performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        return handled;
    }
    public boolean performLongClick(float x, float y) {
        mLongClickX = x;
        mLongClickY = y;
        try { return performLongClick(); }
        finally { mLongClickX = Float.NaN; mLongClickY = Float.NaN; }
    }
    public boolean performContextClick() { return mOnContextClick != null && mOnContextClick.onContextClick(this); }
    public boolean performContextClick(float x, float y) { return performContextClick(); }

    public boolean dispatchTouchEvent(MotionEvent e) {
        if (!onFilterTouchEventForSecurity(e)) return false;
        float previousX = mNativeMenuDispatchX, previousY = mNativeMenuDispatchY;
        boolean previousUp = mNativeMenuDispatchingUp;
        mNativeMenuDispatchingUp = e.getActionMasked() == MotionEvent.ACTION_UP;
        mNativeMenuDispatchX = e.getX();
        mNativeMenuDispatchY = e.getY();
        try {
            if (mOnTouch != null && mEnabled && mOnTouch.onTouch(this, e)) return true;
            return onTouchEvent(e);
        } finally {
            mNativeMenuDispatchX = previousX;
            mNativeMenuDispatchY = previousY;
            mNativeMenuDispatchingUp = previousUp;
        }
    }
    /** The screen point of the current or just-released tap, for a menu opened by its click callback. */
    public android.graphics.Point meglerNativeMenuTouchPoint() {
        float x, y;
        if (mNativeMenuClickPointPending) {
            x = mNativeMenuClickX;
            y = mNativeMenuClickY;
        } else if (mNativeMenuDispatchingUp) {
            x = mNativeMenuDispatchX;
            y = mNativeMenuDispatchY;
        } else {
            return null;
        }
        float[] point = {x, y};
        android.graphics.Matrix transform = new android.graphics.Matrix();
        transformMatrixToGlobal(transform);
        transform.mapPoints(point);
        if (mRoot != null) {
            point[0] += mRoot.windowX();
            point[1] += mRoot.windowY();
        }
        return new android.graphics.Point(Math.round(point[0]), Math.round(point[1]));
    }
    public boolean onFilterTouchEventForSecurity(MotionEvent e) { return true; }
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_WHEEL_SCROLL = new java.util.concurrent.atomic.AtomicBoolean();
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (meglerIsHover(e) && dispatchHoverEvent(e)) return true;
        boolean handled = dispatchGenericToSelf(e);
        if (handled && e.getActionMasked() == MotionEvent.ACTION_SCROLL
                && e.isFromSource(InputDevice.SOURCE_CLASS_POINTER) && REPORTED_WHEEL_SCROLL.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL input: a guest view consumed wheel scrolling");
        return handled;
    }
    private boolean dispatchGenericToSelf(MotionEvent e) {
        boolean handled = (mOnGeneric != null && mEnabled && mOnGeneric.onGenericMotion(this, e)) || onGenericMotionEvent(e);
        int button = e.getActionButton();
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_BUTTON_RELEASE && button != 0 && button == mContextPressButton) {
            mContextPressButton = 0;
            setPressed(false);
        }
        if (handled || !mEnabled || !mContextClickable || mContextPressButton != 0 || mHasPerformedLongPress ||
                action != MotionEvent.ACTION_BUTTON_PRESS ||
                !((button == MotionEvent.BUTTON_SECONDARY && e.isFromSource(InputDevice.SOURCE_MOUSE)) ||
                  (button == MotionEvent.BUTTON_STYLUS_PRIMARY && e.isFromSource(InputDevice.SOURCE_STYLUS))) ||
                !performContextClick(e.getX(), e.getY())) return handled;
        mContextPressButton = button;
        suppressClickForContextPress();
        setPressed(true);
        return true;
    }
    private int mContextPressButton;
    private boolean mSuppressContextUp;
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_CONTEXT_PRESS = new java.util.concurrent.atomic.AtomicBoolean();
    private void suppressClickForContextPress() {
        mSuppressContextUp = true;
        removeCallbacks(mPendingLongPress);
        if (REPORTED_CONTEXT_PRESS.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL input: handled a guest context press");
    }

    protected boolean performButtonActionOnTouchDown(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_MOUSE) || (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) == 0)
            return false;
        showContextMenu(e.getX(), e.getY());
        suppressClickForContextPress();
        return true;
    }
    static boolean meglerIsHover(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_CLASS_POINTER)) return false;
        int action = e.getActionMasked();
        return action == MotionEvent.ACTION_HOVER_ENTER || action == MotionEvent.ACTION_HOVER_MOVE ||
                action == MotionEvent.ACTION_HOVER_EXIT;
    }
    public boolean dispatchHoverEvent(MotionEvent e) {
        return (mOnHover != null && mEnabled && mOnHover.onHover(this, e)) || onHoverEvent(e);
    }
    public boolean onHoverEvent(MotionEvent e) {
        boolean hoverable = mEnabled && (mClickable || mLongClickable || mContextClickable || mTooltip != null);
        if (!hoverable && !isHovered()) return false;
        if (e.getActionMasked() == MotionEvent.ACTION_HOVER_EXIT) setHovered(false);
        else if (hoverable && e.getActionMasked() == MotionEvent.ACTION_HOVER_ENTER) setHovered(true);
        dispatchGenericToSelf(e);
        return true;
    }
    public boolean onGenericMotionEvent(MotionEvent e) { return false; }
    public boolean dispatchCapturedPointerEvent(MotionEvent e) { return false; }
    public boolean dispatchTrackballEvent(MotionEvent e) { return onTrackballEvent(e); }
    public boolean onTrackballEvent(MotionEvent e) { return false; }

    private final Runnable mPendingLongPress = new Runnable() {
        public void run() {
            if (isPressed() && mParent != null) {
                if (performLongClick(mLongPressX, mLongPressY)) mHasPerformedLongPress = true;
            }
        }
    };
    private float mLongPressX, mLongPressY;
    private final Runnable mUnsetPressed = () -> setPressed(false);
    public boolean onTouchEvent(MotionEvent e) {
        float x = e.getX(), y = e.getY();
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            mContextPressButton = 0;
            mSuppressContextUp = false;
        } else if (mSuppressContextUp && (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL)) {
            mContextPressButton = 0;
            mSuppressContextUp = false;
            setPressed(false);
            return true;
        }
        boolean clickable = mClickable || mLongClickable || mContextClickable;
        if (!mEnabled) {
            if (action == MotionEvent.ACTION_UP && isPressed()) setPressed(false);
            return clickable;
        }
        if (mTouchDelegate != null && mTouchDelegate.onTouchEvent(e)) return true;
        if (!clickable) return false;
        int slop = ViewConfiguration.get(mContext).getScaledTouchSlop();
        switch (action) {
        case MotionEvent.ACTION_DOWN:
            mNativeMenuClickPointPending = false;
            mHasPerformedLongPress = false;
            if (performButtonActionOnTouchDown(e)) {
                setPressed(false);
                break;
            }
            setPressed(true);
            drawableHotspotChanged(x, y);
            mLongPressX = x;
            mLongPressY = y;
            if (mLongClickable) { removeCallbacks(mPendingLongPress); postDelayed(mPendingLongPress, ViewConfiguration.getLongPressTimeout()); }
            break;
        case MotionEvent.ACTION_MOVE:
            drawableHotspotChanged(x, y);
            if (x < -slop || y < -slop || x >= getWidth() + slop || y >= getHeight() + slop) {
                removeCallbacks(mPendingLongPress);
                if (isPressed()) setPressed(false);
            }
            break;
        case MotionEvent.ACTION_UP:
            if (isPressed()) {
                if (!mHasPerformedLongPress) {
                    removeCallbacks(mPendingLongPress);
                    if (!isFocused() && mFocusable && mFocusableInTouchMode) requestFocus();
                    mNativeMenuClickX = x;
                    mNativeMenuClickY = y;
                    mNativeMenuClickPointPending = true;
                    if (!post(this::performClickInternal)) mNativeMenuClickPointPending = false;
                }
                postDelayed(mUnsetPressed, ViewConfiguration.getPressedStateDuration());
            }
            break;
        case MotionEvent.ACTION_CANCEL:
            mNativeMenuClickPointPending = false;
            setPressed(false);
            removeCallbacks(mPendingLongPress);
            mHasPerformedLongPress = false;
            break;
        }
        return true;
    }
    private void performClickInternal() {
        try { performClick(); }
        finally {
            mNativeMenuClickPointPending = false;
            mNativeMenuClickX = mNativeMenuClickY = Float.NaN;
        }
    }

    public boolean dispatchKeyEvent(KeyEvent e) {
        if (mOnKey != null && mEnabled && mOnKey.onKey(this, e.getKeyCode(), e)) return true;
        return e.dispatch(this, null, this);
    }
    public boolean dispatchKeyEventPreIme(KeyEvent e) { return onKeyPreIme(e.getKeyCode(), e); }
    public boolean dispatchKeyShortcutEvent(KeyEvent e) { return onKeyShortcut(e.getKeyCode(), e); }
    public boolean dispatchUnhandledMove(View focused, int dir) { return false; }
    public boolean onKeyDown(int code, KeyEvent e) {
        if (KeyEvent.isConfirmKey(code) && mEnabled && (mClickable || mLongClickable)) { setPressed(true); return true; }
        return false;
    }
    public boolean onKeyUp(int code, KeyEvent e) {
        if (KeyEvent.isConfirmKey(code) && mEnabled && isPressed()) { setPressed(false); return performClick(); }
        return false;
    }
    public boolean onKeyLongPress(int code, KeyEvent e) { return false; }
    public boolean onKeyMultiple(int code, int n, KeyEvent e) { return false; }
    public boolean onKeyPreIme(int code, KeyEvent e) { return false; }
    public boolean onKeyShortcut(int code, KeyEvent e) { return false; }
    public KeyEvent.DispatcherState getKeyDispatcherState() { return mRoot != null ? mRoot.keyDispatcherState() : null; }

    // ---- saved state
    public void saveHierarchyState(SparseArray<Parcelable> c) { dispatchSaveInstanceState(c); }
    protected void dispatchSaveInstanceState(SparseArray<Parcelable> c) {
        if (mID != NO_ID && isSaveEnabled()) { Parcelable s = onSaveInstanceState(); if (s != null) c.put(mID, s); }
    }
    public void restoreHierarchyState(SparseArray<Parcelable> c) { dispatchRestoreInstanceState(c); }
    protected void dispatchRestoreInstanceState(SparseArray<Parcelable> c) {
        if (mID != NO_ID) { Parcelable s = c.get(mID); if (s != null) onRestoreInstanceState(s); }
    }
    protected Parcelable onSaveInstanceState() { return AbsSavedState.EMPTY_STATE; }
    protected void onRestoreInstanceState(Parcelable s) {}
    protected void dispatchFreezeSelfOnly(SparseArray<Parcelable> c) { dispatchSaveInstanceState(c); }
    protected void dispatchThawSelfOnly(SparseArray<Parcelable> c) { dispatchRestoreInstanceState(c); }

    // ---- odds
    public void bringToFront() { if (mParent != null) mParent.bringChildToFront(this); }
    public void setTranslationXMegler(float x) { setTranslationX(x); }
    public void onStartTemporaryDetach() {}
    public void onFinishTemporaryDetach() {}
    public void dispatchStartTemporaryDetach() {}
    public void dispatchFinishTemporaryDetach() {}
    public boolean isShowingLayoutBounds() { return false; }
    private android.view.autofill.AutofillId mAutofillId;
    public void setAutofillId(android.view.autofill.AutofillId id) { mAutofillId = id; }
    private static int sNextAutofillId = 1073741823;
    public android.view.autofill.AutofillId getAutofillId() {
        if (mAutofillId == null) synchronized (View.class) { mAutofillId = new android.view.autofill.AutofillId(sNextAutofillId++); }
        return mAutofillId;
    }
    public void autofill(android.view.autofill.AutofillValue v) {}
    public void autofill(android.util.SparseArray<android.view.autofill.AutofillValue> values) {}
    public void setTooltip(CharSequence t) { mTooltip = t; }
    public void setFocusedInCluster() {}
    public void setNextClusterForwardId(int id) {}
    public void setVerticalScrollbarThumbDrawable(Drawable d) {}
    public void setHorizontalScrollbarThumbDrawable(Drawable d) {}
    public void setScrollCaptureHint(int h) {}
    public void setPreferKeepClear(boolean b) {}
    public void setHandwritingDelegatorCallback(Runnable r) {}
    public void setAutoHandwritingEnabled(boolean b) {}
    public void setKeyboardNavigationClusterMegler(boolean b) {}
    public boolean dispatchNestedPrePerformAccessibilityAction(int a, Bundle b) { return false; }
    public boolean onTouchEventMegler(MotionEvent e) { return onTouchEvent(e); }
    public void transformMatrixToGlobal(Matrix m) {
        if (mParent != null) { mParent.transformMatrixToGlobal(m); m.preTranslate(-mParent.mScrollX, -mParent.mScrollY); }
        m.preTranslate(mLeft, mTop);
        if (!hasIdentityMatrix()) m.preConcat(getMatrix());
    }
    public void transformMatrixToLocal(Matrix m) {
        if (mParent != null) { mParent.transformMatrixToLocal(m); m.postTranslate(mParent.mScrollX, mParent.mScrollY); }
        m.postTranslate(-mLeft, -mTop);
        if (!hasIdentityMatrix()) m.postConcat(inverseMatrix());
    }
    public Bitmap meglerSnapshot() { return getDrawingCache(); }
    public boolean isAggregatedVisible() { return isShown(); }
    public void onCancelPendingInputEvents() {}
    public void setOnReceiveContentListener(String[] mime, OnReceiveContentListener l) {}
    public ContentInfo performReceiveContent(ContentInfo c) { return c; }
    public ContentInfo onReceiveContent(ContentInfo c) { return c; }
    public void requestUnbufferedDispatch(MotionEvent e) {}
    public void requestUnbufferedDispatch(int sources) {}
    public void setSystemUiVisibilityMegler(int v) { setSystemUiVisibility(v); }
    public void setForceDarkAllowed(boolean b) {}
    public void setVisibilityMegler(int v) { setVisibility(v); }
    public static View inflate(Context c, int resource, ViewGroup root) { return LayoutInflater.from(c).inflate(resource, root); }
    // ---- the overlay: drawables (and a ViewGroup's, views) drawn over the view
    ViewOverlay mOverlay;
    public ViewOverlay getOverlay() {
        if (mOverlay == null) { mOverlay = new ViewOverlay(getContext(), this); if (mRoot != null) mOverlay.meglerAttached(mRoot); }
        return mOverlay;
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    private java.util.HashMap<String, Object> meglerFill; /* made at the first set (megler.Fill) */
    public static final int ACCESSIBILITY_CURSOR_POSITION_UNDEFINED = -1;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_AUTO = 0;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_NO = 2;
    public static final int ACCESSIBILITY_DATA_SENSITIVE_YES = 1;
    public static final int AUTOFILL_FLAG_INCLUDE_NOT_IMPORTANT_VIEWS = 1;
    public static final java.lang.String AUTOFILL_HINT_CREDENTIAL_MANAGER = "credential";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_DATE = "creditCardExpirationDate";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_DAY = "creditCardExpirationDay";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_MONTH = "creditCardExpirationMonth";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_EXPIRATION_YEAR = "creditCardExpirationYear";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_NUMBER = "creditCardNumber";
    public static final java.lang.String AUTOFILL_HINT_CREDIT_CARD_SECURITY_CODE = "creditCardSecurityCode";
    public static final java.lang.String AUTOFILL_HINT_EMAIL_ADDRESS = "emailAddress";
    public static final java.lang.String AUTOFILL_HINT_NAME = "name";
    public static final java.lang.String AUTOFILL_HINT_PASSWORD = "password";
    public static final java.lang.String AUTOFILL_HINT_PASSWORD_AUTO = "passwordAuto";
    public static final java.lang.String AUTOFILL_HINT_PHONE = "phone";
    public static final java.lang.String AUTOFILL_HINT_POSTAL_ADDRESS = "postalAddress";
    public static final java.lang.String AUTOFILL_HINT_POSTAL_CODE = "postalCode";
    public static final java.lang.String AUTOFILL_HINT_USERNAME = "username";
    public static final int AUTOFILL_TYPE_DATE = 4;
    public static final int AUTOFILL_TYPE_LIST = 3;
    public static final int AUTOFILL_TYPE_TOGGLE = 2;
    public static final int CONTENT_SENSITIVITY_AUTO = 0;
    public static final int CONTENT_SENSITIVITY_NOT_SENSITIVE = 2;
    public static final int CONTENT_SENSITIVITY_SENSITIVE = 1;
    public static boolean DEBUG_DRAW;
    public static final int DRAG_FLAG_ACCESSIBILITY_ACTION = 1024;
    public static final int DRAG_FLAG_GLOBAL_PERSISTABLE_URI_PERMISSION = 64;
    public static final int DRAG_FLAG_GLOBAL_PREFIX_URI_PERMISSION = 128;
    public static final int DRAG_FLAG_GLOBAL_SAME_APPLICATION = 4096;
    public static final int DRAG_FLAG_GLOBAL_URI_READ = 1;
    public static final int DRAG_FLAG_GLOBAL_URI_WRITE = 2;
    public static final int DRAG_FLAG_HIDE_CALLING_TASK_ON_DRAG_START = 16384;
    public static final int DRAG_FLAG_OPAQUE = 512;
    public static final int DRAG_FLAG_REQUEST_SURFACE_FOR_RETURN_ANIMATION = 2048;
    public static final int DRAG_FLAG_START_INTENT_SENDER_ON_UNHANDLED_DRAG = 8192;
    protected static int[] ENABLED_FOCUSED_SELECTED_STATE_SET;
    protected static int[] ENABLED_FOCUSED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] ENABLED_FOCUSED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] ENABLED_SELECTED_STATE_SET;
    protected static int[] ENABLED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] ENABLED_WINDOW_FOCUSED_STATE_SET;
    public static final int FIND_VIEWS_WITH_ACCESSIBILITY_NODE_PROVIDERS = 4;
    public static final int FIND_VIEWS_WITH_CONTENT_DESCRIPTION = 2;
    public static final int FIND_VIEWS_WITH_TEXT = 1;
    protected static int[] FOCUSED_SELECTED_STATE_SET;
    protected static int[] FOCUSED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] FOCUSED_WINDOW_FOCUSED_STATE_SET;
    public static final int FRAME_RATE_CATEGORY_REASON_BOOST = 134217728;
    public static final int FRAME_RATE_CATEGORY_REASON_CONFLICTED = 167772160;
    public static final int FRAME_RATE_CATEGORY_REASON_INTERMITTENT = 33554432;
    public static final int FRAME_RATE_CATEGORY_REASON_INVALID = 83886080;
    public static final int FRAME_RATE_CATEGORY_REASON_LARGE = 50331648;
    public static final int FRAME_RATE_CATEGORY_REASON_REQUESTED = 67108864;
    public static final int FRAME_RATE_CATEGORY_REASON_SMALL = 16777216;
    public static final int FRAME_RATE_CATEGORY_REASON_TOUCH = 150994944;
    public static final int FRAME_RATE_CATEGORY_REASON_UNKNOWN = 0;
    public static final int FRAME_RATE_CATEGORY_REASON_VELOCITY = 100663296;
    public static final int IMPORTANT_FOR_AUTOFILL_YES_EXCLUDE_DESCENDANTS = 4;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_AUTO = 0;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_NO = 2;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_NO_EXCLUDE_DESCENDANTS = 8;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_YES = 1;
    public static final int IMPORTANT_FOR_CONTENT_CAPTURE_YES_EXCLUDE_DESCENDANTS = 4;
    public static final int KEEP_SCREEN_ON = 67108864;
    public static final int LAST_APP_AUTOFILL_ID = 1073741823;
    public static final int LAYOUT_DIRECTION_UNDEFINED = -1;
    public static final int POINTER_CAPTURE_MODE_ABSOLUTE = 1;
    public static final int POINTER_CAPTURE_MODE_RELATIVE = 2;
    public static final int POINTER_CAPTURE_MODE_UNCAPTURED = 0;
    protected static int[] PRESSED_ENABLED_FOCUSED_SELECTED_STATE_SET;
    protected static int[] PRESSED_ENABLED_FOCUSED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_ENABLED_FOCUSED_STATE_SET;
    protected static int[] PRESSED_ENABLED_FOCUSED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_ENABLED_SELECTED_STATE_SET;
    protected static int[] PRESSED_ENABLED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_ENABLED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_FOCUSED_SELECTED_STATE_SET;
    protected static int[] PRESSED_FOCUSED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_FOCUSED_STATE_SET;
    protected static int[] PRESSED_FOCUSED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_SELECTED_STATE_SET;
    protected static int[] PRESSED_SELECTED_WINDOW_FOCUSED_STATE_SET;
    protected static int[] PRESSED_WINDOW_FOCUSED_STATE_SET;
    public static final int PUBLIC_STATUS_BAR_VISIBILITY_MASK = 16375;
    public static final int RECTANGLE_ON_SCREEN_REQUEST_SOURCE_INPUT_FOCUS = 3;
    public static final int RECTANGLE_ON_SCREEN_REQUEST_SOURCE_SCROLL_ONLY = 1;
    public static final int RECTANGLE_ON_SCREEN_REQUEST_SOURCE_TEXT_CURSOR = 2;
    public static final int RECTANGLE_ON_SCREEN_REQUEST_SOURCE_UNDEFINED = 0;
    public static final float REQUESTED_FRAME_RATE_CATEGORY_DEFAULT = Float.NaN;
    public static final float REQUESTED_FRAME_RATE_CATEGORY_HIGH = -4.0f;
    public static final float REQUESTED_FRAME_RATE_CATEGORY_LOW = -2.0f;
    public static final float REQUESTED_FRAME_RATE_CATEGORY_NORMAL = -3.0f;
    public static final float REQUESTED_FRAME_RATE_CATEGORY_NO_PREFERENCE = -1.0f;
    public static final int SCROLL_CAPTURE_HINT_AUTO = 0;
    public static final int SCROLL_CAPTURE_HINT_EXCLUDE = 1;
    public static final int SCROLL_CAPTURE_HINT_EXCLUDE_DESCENDANTS = 4;
    public static final int SCROLL_CAPTURE_HINT_INCLUDE = 2;
    protected static int[] SELECTED_WINDOW_FOCUSED_STATE_SET;
    public static final int SOUND_EFFECTS_ENABLED = 134217728;
    public static final int STATUS_BAR_DISABLE_BACK = 4194304;
    public static final int STATUS_BAR_DISABLE_CLOCK = 8388608;
    public static final int STATUS_BAR_DISABLE_EXPAND = 65536;
    public static final int STATUS_BAR_DISABLE_HOME = 2097152;
    public static final int STATUS_BAR_DISABLE_NOTIFICATION_ALERTS = 262144;
    public static final int STATUS_BAR_DISABLE_NOTIFICATION_ICONS = 131072;
    public static final int STATUS_BAR_DISABLE_NOTIFICATION_TICKER = 524288;
    public static final int STATUS_BAR_DISABLE_ONGOING_CALL_CHIP = 67108864;
    public static final int STATUS_BAR_DISABLE_RECENT = 16777216;
    public static final int STATUS_BAR_DISABLE_SEARCH = 33554432;
    public static final int STATUS_BAR_DISABLE_SYSTEM_INFO = 1048576;
    public static final int SYSTEM_UI_CLEARABLE_FLAGS = 7;
    public static final int TEXT_DIRECTION_FIRST_STRONG_LTR = 6;
    public static final int TEXT_DIRECTION_FIRST_STRONG_RTL = 7;
    protected static final java.lang.String VIEW_LOG_TAG = "View";
    protected static final int VIEW_STRUCTURE_FOR_ASSIST = 0;
    protected static final int VIEW_STRUCTURE_FOR_AUTOFILL = 1;
    protected static final int VIEW_STRUCTURE_FOR_CONTENT_CAPTURE = 2;
    protected static boolean sBrokenWindowBackground;
    public static boolean sDebugViewAttributes;
    public static java.lang.String sDebugViewAttributesApplicationPackage;
    protected static boolean sPreserveMarginParamsInLayoutParamConversion;
    protected static boolean sToolkitSetFrameRateReadOnlyFlagValue;
    public java.lang.String[] mAttributes;
    public boolean mCachingFailed;
    protected android.view.animation.Animation mCurrentAnimation;
    protected int mUserPaddingBottom;
    protected int mUserPaddingLeft;
    protected int mUserPaddingRight;
    protected static java.lang.String debugIndent(int p0) { return null; }
    public static boolean isDefaultFocusHighlightEnabled() { return false; }
    public static boolean isLayoutModeOptical(java.lang.Object p0) { return false; }
    public static void setTraceLayoutSteps(boolean p0) {}
    public static void setTracedRequestLayoutClassClass(java.lang.String p0) {}
    public void addChildrenForAccessibility(java.util.ArrayList p0) {}
    public void addExtraDataToAccessibilityNodeInfo(android.view.accessibility.AccessibilityNodeInfo p0, java.lang.String p1, android.os.Bundle p2) {}
    public void addFrameMetricsListener(android.view.Window p0, android.view.Window.OnFrameMetricsAvailableListener p1, android.os.Handler p2) {}
    public void addKeyboardNavigationClusters(java.util.Collection p0, int p1) {}
    public void applyDrawableToTransparentRegion(android.graphics.drawable.Drawable p0, android.graphics.Region p1) {}
    protected boolean awakenScrollBars(int p0, boolean p1) { return false; }
    public boolean canHaveDisplayList() { return false; }
    public boolean canNotifyAutofillEnterExitEvent() { return false; }
    protected boolean canReceivePointerEvents() { return false; }
    public void cancelDragAndDrop() {}
    public void captureTransitioningViews(java.util.List p0) {}
    public void clearAccessibilityFocus() {}
    public void clearFocusInternal(android.view.View p0, boolean p1, boolean p2) {}
    public void clearPendingCredentialRequest() {}
    public void clearTranslationState() {}
    public void clearViewTranslationCallback() {}
    public void clearViewTranslationResponse() {}
    protected boolean computeFitSystemWindows(android.graphics.Rect p0, android.graphics.Rect p1) { return false; }
    protected void computeOpaqueFlags() {}
    public android.view.accessibility.AccessibilityNodeInfo createAccessibilityNodeInfoInternal() {
        AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(this);
        if (mAccessibilityDelegate != null) mAccessibilityDelegate.onInitializeAccessibilityNodeInfo(this, info);
        else onInitializeAccessibilityNodeInfo(info);
        return info;
    }
    public android.view.ScrollCaptureCallback createScrollCaptureCallbackInternal(android.graphics.Rect p0, android.graphics.Point p1) { return null; }
    public android.graphics.Bitmap createSnapshot(android.view.ViewDebug.CanvasProvider p0, boolean p1) { return null; }
    protected void damageInParent() {}
    public void debug() {}
    protected void debug(int p0) {}
    public boolean dispatchActivityResult(java.lang.String p0, int p1, int p2, android.content.Intent p3) { return false; }
    public void dispatchCreateViewTranslationRequest(java.util.Map p0, int[] p1, android.view.translation.TranslationCapability p2, java.util.List p3) {}
    public void dispatchDisplayHint(int p0) {}
    protected boolean dispatchGenericFocusedEvent(android.view.MotionEvent p0) { return false; }
    protected boolean dispatchGenericPointerEvent(android.view.MotionEvent p0) { return false; }
    protected void dispatchGetDisplayList() {}
    public void dispatchInitialProvideContentCaptureStructure() {}
    public void dispatchPointerCaptureChanged(boolean p0) {}
    public boolean dispatchPointerEvent(android.view.MotionEvent p0) { return false; }
    public void dispatchProvideAutofillStructure(android.view.ViewStructure p0, int p1) {}
    public void dispatchProvideStructure(android.view.ViewStructure p0) {}
    public void dispatchScrollCaptureSearch(android.graphics.Rect p0, android.graphics.Point p1, java.util.function.Consumer p2) {}
    public void dispatchWindowSystemUiVisiblityChanged(int p0) {}
    protected boolean drawsWithRenderNode(android.graphics.Canvas p0) { return false; }
    public void encode(android.view.ViewHierarchyEncoder p0) {}
    protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
    public void fakeFocusAfterAttachingToWindow() {}
    public void findAutofillableViewsByTraversal(java.util.List p0) {}
    public void findNamedViews(java.util.Map p0) {}
    public android.window.OnBackInvokedDispatcher findOnBackInvokedDispatcher() { return null; }
    public android.view.View findViewByAccessibilityIdTraversal(int p0) { return this; }
    public android.view.View findViewByAutofillIdTraversal(int p0) { return this; }
    public android.view.View findViewByPredicate(java.util.function.Predicate p0) { return this; }
    public android.view.View findViewByPredicateInsideOut(android.view.View p0, java.util.function.Predicate p1) { return this; }
    protected android.view.View findViewByPredicateTraversal(java.util.function.Predicate p0, android.view.View p1) { return this; }
    public void finishMovingTask() {}
    public void generateDisplayHash(java.lang.String p0, android.graphics.Rect p1, java.util.concurrent.Executor p2, android.view.displayhash.DisplayHashResultCallback p3) {}
    public java.lang.CharSequence getAccessibilityPaneTitle() {
        return mAccessibilityPaneTitle;
    }
    public int getAccessibilitySelectionEnd() { return 0; }
    public int getAccessibilitySelectionStart() { return 0; }
    public int getAccessibilityTraversalAfter() { return 0; }
    public int getAccessibilityTraversalBefore() { return 0; }
    public int getAccessibilityViewId() {
        return mAccessibilityViewId;
    }
    public int getAccessibilityWindowId() { return 0; }
    public java.lang.String getAllowedHandwritingDelegatePackageName() { return null; }
    public java.lang.String getAllowedHandwritingDelegatorPackageName() { return null; }
    public java.lang.String[] getAutofillHints() { return null; }
    public android.view.autofill.AutofillValue getAutofillValue() { return null; }
    public int getAutofillViewId() { return 0; }
    public android.graphics.BlendMode getBackgroundTintBlendMode() { return null; }
    protected int getBottomPaddingOffset() { return 0; }
    public void getBoundsInWindow(android.graphics.Rect p0, boolean p1) {}
    public void getBoundsOnScreen(android.graphics.Rect p0) {}
    public void getBoundsOnScreen(android.graphics.Rect p0, boolean p1) {}
    public void getBoundsOnScreen(android.graphics.RectF p0, boolean p1) {}
    public android.view.contentcapture.ContentCaptureSession getContentCaptureSession() { return (android.view.contentcapture.ContentCaptureSession) megler.Fill.get(meglerFill, "ContentCaptureSession"); }
    public int getContentSensitivity() { return (megler.Fill.get(meglerFill, "ContentSensitivity") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "ContentSensitivity") : 0); }
    public boolean getDefaultFocusHighlightEnabled() { return false; }
    public int getDrawingCacheBackgroundColor() { return 0; }
    public int getDrawingCacheQuality() { return 0; }
    protected int getFadeHeight(boolean p0) { return 0; }
    protected int getFadeTop(boolean p0) { return 0; }
    public int getFadingEdge() { return 0; }
    public int getFadingEdgeLength() { return 0; }
    public boolean getFilterTouchesWhenObscured() { return (megler.Fill.get(meglerFill, "FilterTouchesWhenObscured") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "FilterTouchesWhenObscured") : false); }
    public void getFocusedRect(android.graphics.Rect p0) {}
    public android.graphics.BlendMode getForegroundTintBlendMode() { return (android.graphics.BlendMode) megler.Fill.get(meglerFill, "ForegroundTintBlendMode"); }
    public android.content.res.ColorStateList getForegroundTintList() { return null; }
    public android.graphics.PorterDuff.Mode getForegroundTintMode() { return (android.graphics.PorterDuff.Mode) megler.Fill.get(meglerFill, "ForegroundTintMode"); }
    public float getFrameContentVelocity() { return (megler.Fill.get(meglerFill, "FrameContentVelocity") instanceof Float ? (Float) megler.Fill.get(meglerFill, "FrameContentVelocity") : 0f); }
    public android.graphics.Rect getHandwritingArea() { return (android.graphics.Rect) megler.Fill.get(meglerFill, "HandwritingArea"); }
    public float getHandwritingBoundsOffsetBottom() { return 0f; }
    public float getHandwritingBoundsOffsetLeft() { return 0f; }
    public float getHandwritingBoundsOffsetRight() { return 0f; }
    public float getHandwritingBoundsOffsetTop() { return 0f; }
    public int getHandwritingDelegateFlags() { return (megler.Fill.get(meglerFill, "HandwritingDelegateFlags") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "HandwritingDelegateFlags") : 0); }
    public java.lang.Runnable getHandwritingDelegatorCallback() { return null; }
    public boolean getHasOverlappingRendering() { return false; }
    protected float getHorizontalScrollFactor() { return ViewConfiguration.get(getContext()).getScaledHorizontalScrollFactor(); }
    protected int getHorizontalScrollbarHeight() { return 0; }
    public android.graphics.drawable.Drawable getHorizontalScrollbarThumbDrawable() { return null; }
    public android.graphics.drawable.Drawable getHorizontalScrollbarTrackDrawable() { return (android.graphics.drawable.Drawable) megler.Fill.get(meglerFill, "HorizontalScrollbarTrackDrawable"); }
    public void getHotspotBounds(android.graphics.Rect p0) {}
    public int getImportantForContentCapture() { return 0; }
    public android.graphics.Matrix getInverseMatrix() { return null; }
    public java.lang.CharSequence getIterableTextForAccessibility() { return null; }
    protected float getLeftFadingEdgeStrength() { return 0f; }
    protected int getLeftPaddingOffset() { return 0; }
    public int[] getLocationOnScreen() { return null; }
    protected int getLongPressTimeoutMillis() { return 0; }
    public int getNextClusterForwardId() { return 0; }
    protected boolean getNotifiedContentCaptureAppeared() { return false; }
    public android.view.View.OnLongClickListener getOnLongClickListener() { return null; }
    public android.graphics.Insets getOpticalInsets() { return (android.graphics.Insets) megler.Fill.get(meglerFill, "OpticalInsets"); }
    public int getOutlineAmbientShadowColor() { return 0; }
    public int getOutlineSpotShadowColor() { return 0; }
    public android.os.OutcomeReceiver getPendingCredentialCallback() { return null; }
    public android.credentials.GetCredentialRequest getPendingCredentialRequest() { return (android.credentials.GetCredentialRequest) megler.Fill.get(meglerFill, "PendingCredentialRequest"); }
    public java.util.List getPreferKeepClearRects() { return (megler.Fill.get(meglerFill, "PreferKeepClearRects") != null ? (java.util.List) megler.Fill.get(meglerFill, "PreferKeepClearRects") : new java.util.ArrayList()); }
    public int getRawTextAlignment() { return 0; }
    public int getRawTextDirection() { return 0; }
    public java.lang.String[] getReceiveContentMimeTypes() { return null; }
    public float getRequestedFrameRate() { return (megler.Fill.get(meglerFill, "RequestedFrameRate") instanceof Float ? (Float) megler.Fill.get(meglerFill, "RequestedFrameRate") : 0f); }
    protected float getRightFadingEdgeStrength() { return 0f; }
    protected int getRightPaddingOffset() { return 0; }
    public android.view.AttachedSurfaceControl getRootSurfaceControl() { return null; }
    public int getScrollBarDefaultDelayBeforeFade() { return (megler.Fill.get(meglerFill, "ScrollBarDefaultDelayBeforeFade") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "ScrollBarDefaultDelayBeforeFade") : 0); }
    public int getScrollBarFadeDuration() { return (megler.Fill.get(meglerFill, "ScrollBarFadeDuration") instanceof Integer ? (Integer) megler.Fill.get(meglerFill, "ScrollBarFadeDuration") : 0); }
    public int getScrollBarSize() { return 0; }
    public int getScrollCaptureHint() { return 0; }
    public int getSourceLayoutResId() { return 0; }
    public java.lang.CharSequence getStateDescription() { return null; }
    public java.lang.CharSequence getSupplementalDescription() { return (java.lang.CharSequence) megler.Fill.get(meglerFill, "SupplementalDescription"); }
    public java.util.List getSystemGestureExclusionRects() { return new java.util.ArrayList(); }
    public java.lang.CharSequence getTooltip() { return null; }
    public android.view.View getTooltipView() { return this; }
    protected int getTopPaddingOffset() { return 0; }
    public long getUniqueDrawingId() { return 0L; }
    public java.util.List getUnrestrictedPreferKeepClearRects() { return (megler.Fill.get(meglerFill, "UnrestrictedPreferKeepClearRects") != null ? (java.util.List) megler.Fill.get(meglerFill, "UnrestrictedPreferKeepClearRects") : new java.util.ArrayList()); }
    protected float getVerticalScrollFactor() { return ViewConfiguration.get(getContext()).getScaledVerticalScrollFactor(); }
    public int getVerticalScrollbarPosition() { return 0; }
    public android.graphics.drawable.Drawable getVerticalScrollbarThumbDrawable() { return null; }
    public android.graphics.drawable.Drawable getVerticalScrollbarTrackDrawable() { return (android.graphics.drawable.Drawable) megler.Fill.get(meglerFill, "VerticalScrollbarTrackDrawable"); }
    public android.view.translation.ViewTranslationCallback getViewTranslationCallback() { return (android.view.translation.ViewTranslationCallback) megler.Fill.get(meglerFill, "ViewTranslationCallback"); }
    public android.view.translation.ViewTranslationResponse getViewTranslationResponse() { return null; }
    protected android.view.IWindow getWindow() { return null; }
    protected boolean handleScrollBarDragging(android.view.MotionEvent p0) { return false; }
    protected boolean hasContentOnApplyWindowInsetsListener() { return false; }
    protected boolean hasHoveredChild() { return false; }
    public boolean hasImeFocus() { return false; }
    protected boolean hasOpaqueScrollbars() { return false; }
    public boolean hasShadow() { return false; }
    public boolean hasTranslationTransientState() { return false; }
    public boolean hideAutofillHighlight() { return false; }
    public boolean includeForAccessibility() { return false; }
    public boolean includeForAccessibility(boolean p0) { return false; }
    protected void initializeFadingEdge(android.content.res.TypedArray p0) {}
    protected void initializeFadingEdgeInternal(android.content.res.TypedArray p0) {}
    protected void initializeScrollbars(android.content.res.TypedArray p0) {}
    protected void initializeScrollbarsInternal(android.content.res.TypedArray p0) {}
    protected void internalSetPadding(int p0, int p1, int p2, int p3) {}
    protected void invalidateParentCaches() {}
    protected void invalidateParentIfNeeded() {}
    protected void invalidateParentIfNeededAndWasQuickRejected() {}
    public boolean isAccessibilityDataSensitive() { return (megler.Fill.get(meglerFill, "AccessibilityDataSensitive") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "AccessibilityDataSensitive") : false); }
    public boolean isAccessibilityHeading() {
        return mAccessibilityHeading;
    }
    public boolean isAccessibilitySelectionExtendable() { return false; }
    public boolean isActionableForAccessibility() { return false; }
    public boolean isAssistBlocked() { return (megler.Fill.get(meglerFill, "AssistBlocked") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "AssistBlocked") : false); }
    public boolean isAutoHandwritingEnabled() { return false; }
    public boolean isAutofilled() { return (megler.Fill.get(meglerFill, "Autofilled") instanceof Boolean ? (Boolean) megler.Fill.get(meglerFill, "Autofilled") : false); }
    public boolean isContentSensitive() { return false; }
    public boolean isCredential() { return false; }
    public boolean isDefaultFocusHighlightNeeded(android.graphics.drawable.Drawable p0, android.graphics.drawable.Drawable p1) { return false; }
    public boolean isFocusedByDefault() { return false; }
    public boolean isForceDarkAllowed() { return false; }
    public boolean isForegroundInsidePadding() { return false; }
    public boolean isFrameworkOptionalFitsSystemWindows() { return false; }
    public boolean isHandwritingDelegate() { return false; }
    public boolean isImportantForAutofill() { return false; }
    public boolean isImportantForContentCapture() { return false; }
    public boolean isInScrollingContainer() { return false; }
    public boolean isKeyboardNavigationCluster() { return false; }
    public boolean isLayoutDirectionInherited() { return false; }
    public boolean isLayoutRtl() { return false; }
    protected boolean isPaddingOffsetRequired() { return false; }
    public boolean isPreferKeepClear() { return false; }
    public boolean isRootNamespace() { return false; }
    public boolean isScreenReaderFocusable() { return false; }
    public boolean isScrollbarFadingEnabled() { return false; }
    public boolean isStylusHandwritingAvailable() { return false; }
    public boolean isTextAlignmentInherited() { return false; }
    public boolean isTextDirectionInherited() { return false; }
    protected boolean isVerticalScrollBarHidden() { return false; }
    public boolean isVisibleToUser() { return false; }
    protected boolean isVisibleToUser(android.graphics.Rect p0) { return false; }
    public boolean isVisibleToUserForAutofill(int p0) { return false; }
    public android.view.View keyboardNavigationClusterSearch(android.view.View p0, int p1) { return this; }
    public void makeFrameworkOptionalFitsSystemWindows() {}
    /* makeOptionalFitsSystemWindows (see the top of the file): fits system windows only while the window is not laid out under the bars. */
    private boolean mOptionalFits;
    public void makeOptionalFitsSystemWindows() { mOptionalFits = true; }
    boolean meglerOptionalFitsNot() {
        if (!mOptionalFits) return false;
        View r = getRootView();
        int sys = getWindowSystemUiVisibility() | r.getSystemUiVisibility();
        if ((sys & (SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION)) != 0) return true;
        return r instanceof megler.DecorView && !((megler.DecorView) r).getWindowMegler().meglerDecorFits();
    }
    public void mapRectFromViewToScreenCoords(android.graphics.RectF p0, boolean p1) {}
    public void mapRectFromViewToWindowCoords(android.graphics.RectF p0, boolean p1) {}
    public void notifyEnterOrExitForAutoFillIfNeeded(boolean p0) {}
    public void notifySubtreeAccessibilityStateChangedIfNeeded() {}
    public void notifyViewAccessibilityStateChangedIfNeeded(int p0) {}
    public void onActivityResult(int p0, int p1, android.content.Intent p2) {}
    public boolean onCapturedPointerEvent(android.view.MotionEvent p0) { return false; }
    public void onCloseSystemDialogs(java.lang.String p0) {}
    protected void onCreateContextMenu(android.view.ContextMenu p0) {}
    public void onCreateViewTranslationRequest(int[] p0, java.util.function.Consumer p1) {}
    public void onCreateVirtualViewTranslationRequests(long[] p0, int[] p1, java.util.function.Consumer p2) {}
    protected void onDisplayHint(int p0) {}
    protected void onDrawHorizontalScrollBar(android.graphics.Canvas p0, android.graphics.drawable.Drawable p1, int p2, int p3, int p4, int p5) {}
    protected void onDrawScrollBars(android.graphics.Canvas p0) {}
    protected void onDrawVerticalScrollBar(android.graphics.Canvas p0, android.graphics.drawable.Drawable p1, int p2, int p3, int p4, int p5) {}
    protected void onFocusLost() {}
    public void onGetCredentialException(java.lang.String p0, java.lang.String p1) {}
    public void onGetCredentialResponse(android.credentials.GetCredentialResponse p0) {}
    public void onInputConnectionClosedInternal() {}
    public void onInputConnectionOpenedInternal(android.view.inputmethod.InputConnection p0, android.view.inputmethod.EditorInfo p1, android.os.Handler p2) {}
    public void onMovedToDisplay(int p0, android.content.res.Configuration p1) {}
    public void onPointerCaptureChange(boolean p0) {}
    public void onPopulateAccessibilityEventInternal(android.view.accessibility.AccessibilityEvent p0) {}
    public void onProvideAutofillStructure(android.view.ViewStructure p0, int p1) {}
    public void onProvideAutofillVirtualStructure(android.view.ViewStructure p0, int p1) {}
    public void onProvideContentCaptureStructure(android.view.ViewStructure p0, int p1) {}
    public void onProvideStructure(android.view.ViewStructure p0) {}
    protected void onProvideStructure(android.view.ViewStructure p0, int p1, int p2) {}
    public void onProvideVirtualStructure(android.view.ViewStructure p0) {}
    public void onResolveDrawables(int p0) {}
    public void onScreenStateChanged(int p0) {}
    public void onScrollCaptureSearch(android.graphics.Rect p0, android.graphics.Point p1, java.util.function.Consumer p2) {}
    protected boolean onSetAlpha(int p0) { return false; }
    public void onSystemBarAppearanceChanged(int p0) {}
    public void onViewTranslationResponse(android.view.translation.ViewTranslationResponse p0) {}
    public void onVirtualViewTranslationResponses(android.util.LongSparseArray p0) {}
    public void outputDirtyFlags(java.lang.String p0, boolean p1, int p2) {}
    public void performHapticFeedbackForInputDevice(int p0, int p1, int p2, int p3) {}
    protected boolean pointInHoveredChild(android.view.MotionEvent p0) { return false; }
    public boolean pointInView(float p0, float p1, float p2) { return false; }
    public void postInvalidateDelayed(long p0, int p1, int p2, int p3, int p4) {}
    public void prepareForExtendedAccessibilitySelection() {}
    public boolean probablyHasInput() { return false; }
    protected void recomputePadding() {}
    public void removeFrameMetricsListener(android.view.Window.OnFrameMetricsAvailableListener p0) {}
    public boolean requestAccessibilityFocus() { return false; }
    public void requestKeyboardShortcuts(java.util.List p0, int p1) {}
    public void requestPointerCapture(int p0) {}
    public boolean requestRectangleOnScreen(android.graphics.Rect p0, boolean p1, int p2) { return false; }
    public void resetPaddingToInitialValues() {}
    protected void resetResolvedDrawables() {}
    public void resetResolvedLayoutDirection() {}
    public void resetResolvedPadding() {}
    public void resetResolvedTextAlignment() {}
    public void resetResolvedTextDirection() {}
    public void resetRtlProperties() {}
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
    public void sendAccessibilityEventUncheckedInternal(android.view.accessibility.AccessibilityEvent p0) {}
    public void setAccessibilityDataSensitive(int p0) { meglerFill = megler.Fill.put(meglerFill, "AccessibilityDataSensitive", Integer.valueOf(p0)); }
    public void setAccessibilitySelection(int p0, int p1) {}
    public void setAllowedHandwritingDelegatePackage(java.lang.String p0) {}
    public void setAllowedHandwritingDelegatorPackage(java.lang.String p0) {}
    public void setAssistBlocked(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "AssistBlocked", Boolean.valueOf(p0)); }
    public void setAutofilled(boolean p0, boolean p1) {}
    public void setBackdropRenderEffect(android.graphics.RenderEffect p0) {}
    public void setContentCaptureSession(android.view.contentcapture.ContentCaptureSession p0) { meglerFill = megler.Fill.put(meglerFill, "ContentCaptureSession", p0); }
    public void setContentSensitivity(int p0) { meglerFill = megler.Fill.put(meglerFill, "ContentSensitivity", Integer.valueOf(p0)); }
    protected void setDetached(boolean p0) {}
    public void setDisabledSystemUiVisibility(int p0) {}
    public void setFilterTouchesWhenObscured(boolean p0) { meglerFill = megler.Fill.put(meglerFill, "FilterTouchesWhenObscured", Boolean.valueOf(p0)); }
    public void setForegroundTintBlendMode(android.graphics.BlendMode p0) { meglerFill = megler.Fill.put(meglerFill, "ForegroundTintBlendMode", p0); }
    public void setForegroundTintMode(android.graphics.PorterDuff.Mode p0) { meglerFill = megler.Fill.put(meglerFill, "ForegroundTintMode", p0); }
    public void setFrameContentVelocity(float p0) { meglerFill = megler.Fill.put(meglerFill, "FrameContentVelocity", Float.valueOf(p0)); }
    public void setHandwritingArea(android.graphics.Rect p0) { meglerFill = megler.Fill.put(meglerFill, "HandwritingArea", p0); }
    public void setHandwritingBoundsOffsets(float p0, float p1, float p2, float p3) {}
    public void setHandwritingDelegateFlags(int p0) { meglerFill = megler.Fill.put(meglerFill, "HandwritingDelegateFlags", Integer.valueOf(p0)); }
    public void setHasTranslationTransientState(boolean p0) {}
    public void setHorizontalScrollbarTrackDrawable(android.graphics.drawable.Drawable p0) { meglerFill = megler.Fill.put(meglerFill, "HorizontalScrollbarTrackDrawable", p0); }
    public void setIsCredential(boolean p0) {}
    public void setIsHandwritingDelegate(boolean p0) {}
    public void setIsRootNamespace(boolean p0) {}
    public void setNotifyAutofillManagerOnClick(boolean p0) {}
    public void setOpticalInsets(android.graphics.Insets p0) { meglerFill = megler.Fill.put(meglerFill, "OpticalInsets", p0); }
    public void setPendingCredentialRequest(android.credentials.GetCredentialRequest p0, android.os.OutcomeReceiver p1) {}
    public void setPreferKeepClearRects(java.util.List p0) { meglerFill = megler.Fill.put(meglerFill, "PreferKeepClearRects", p0); }
    /** The view drawn through its effect: a blur is drawn (drawFromParent), its other kinds are not (android.graphics.RenderEffect, overlaid). */
    public void setRenderEffect(android.graphics.RenderEffect effect) {
        if (effect == mRenderEffect) return;
        mRenderEffect = effect;
        invalidateParent();
        invalidate(true);
    }
    public void setRequestedFrameRate(float p0) { meglerFill = megler.Fill.put(meglerFill, "RequestedFrameRate", Float.valueOf(p0)); }
    /** A circle the view is drawn clipped to (drawFromParent), as Android's RevealAnimator sets one (ViewAnimationUtils, overlaid). */
    public void setRevealClip(boolean clip, float x, float y, float radius) {
        if (!clip && mRevealClip == null) return;
        mRevealClip = clip ? new float[] { x, y, Math.max(0, radius) } : null;
        invalidate(true);
        invalidateParent();
    }
    public void setScrollBarDefaultDelayBeforeFade(int p0) { meglerFill = megler.Fill.put(meglerFill, "ScrollBarDefaultDelayBeforeFade", Integer.valueOf(p0)); }
    public void setScrollBarFadeDuration(int p0) { meglerFill = megler.Fill.put(meglerFill, "ScrollBarFadeDuration", Integer.valueOf(p0)); }
    public void setScrollCaptureCallback(android.view.ScrollCaptureCallback p0) {}
    public void setShowingLayoutBounds(boolean p0) {}
    public void setSupplementalDescription(java.lang.CharSequence p0) { meglerFill = megler.Fill.put(meglerFill, "SupplementalDescription", p0); }
    public void setTagInternal(int p0, java.lang.Object p1) {}
    public void setTransitionVisibility(int p0) {}
    public void setUnrestrictedPreferKeepClearRects(java.util.List p0) { meglerFill = megler.Fill.put(meglerFill, "UnrestrictedPreferKeepClearRects", p0); }
    public void setUsageHint(int p0) {}
    public void setVerticalScrollbarTrackDrawable(android.graphics.drawable.Drawable p0) { meglerFill = megler.Fill.put(meglerFill, "VerticalScrollbarTrackDrawable", p0); }
    public void setViewTranslationCallback(android.view.translation.ViewTranslationCallback p0) { meglerFill = megler.Fill.put(meglerFill, "ViewTranslationCallback", p0); }
    public boolean shouldTrackHandwritingArea() { return false; }
    public android.view.ActionMode startActionMode(android.view.ActionMode.Callback p0) { return null; }
    public android.view.ActionMode startActionMode(android.view.ActionMode.Callback p0, int p1) { return null; }
    public void startActivityForResult(android.content.Intent p0, int p1) {}
    public boolean startMovingTask(float p0, float p1) { return false; }
    public boolean toGlobalMotionEvent(android.view.MotionEvent p0) { return false; }
    public boolean toLocalMotionEvent(android.view.MotionEvent p0) { return false; }
    public void transformFromViewToWindowSpace(int[] p0) {}
    public void transformMatrixRootToLocal(android.graphics.Matrix p0) {}
    public android.graphics.RenderNode updateDisplayListIfDirty() { return null; }
    public void updateDragShadow(android.view.View.DragShadowBuilder p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class InspectionCompanion implements android.view.inspector.InspectionCompanion {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InspectionCompanion() {}
        public void mapProperties(android.view.inspector.PropertyMapper p0) {}
        public void readProperties(android.view.View p0, android.view.inspector.PropertyReader p1) {}
        public void readProperties(java.lang.Object p0, android.view.inspector.PropertyReader p1) {}
    }
    public static final class NoPreloadHolder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public NoPreloadHolder() {}
        public static int[][] parseFrameRateMapping(java.lang.String p0) { return null; }
    }
    // ---- end of generated nested classes
}
