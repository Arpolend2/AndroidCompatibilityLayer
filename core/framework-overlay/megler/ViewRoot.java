// Overlay of core/framework/src/megler/ViewRoot.java (tools/build-framework.sh).
// It differs in three calls of megler.Native.frameMark in doFrame, which tell the Java driver where a frame's measure and
// layout begin, where its draw traversal begins, and where it ends with how much of the screen it drew (sRedrawn, a field
// drawAll sets).
//
// And in what a frame draws. Each window keeps the rectangle its views asked to have drawn again (mDirty: View.meglerDirty,
// in the overlay's View, passes each invalidation up as a rectangle, clipped as it goes), and drawAll draws only the union
// of those: the screen's canvas clipped to it and cleared there, every window drawn through that clip (View.drawFromParent
// skips children wholly outside it), and the rectangle told to the shell with the picture (Native.presentRect). A frame in
// which nothing visible changed draws nothing and presents nothing. The whole screen is drawn as before when a window was
// added, removed, moved or resized, when a window asked without a rectangle (ViewRoot.invalidate, invalidateFromAnyThread),
// and at the first frame. The original drew the whole screen in every frame: Android's software rendering draws the dirty
// region only (ViewRootImpl.mDirty), and so a blinking cursor cost a whole screen here. For the tests (Native.checkPartial),
// checkPart draws each partial frame again whole into a second bitmap and says what differs outside the part.
// Since package 663 the rectangles the views asked for are joined by what the frame walk finds the nodes changed
// (megler.Gfx.damage, after the windows are recorded and the nodes have the frame's properties): a view invalidated whole
// leaves that to the walk (View.meglerDefer), as Android's renderer finds its damage node by node, and the render thread
// clips the frame to the part, clears it there, and leaves out the nodes that draw nowhere in it. The flag no-node-damage
// draws the views' rectangles alone, as before.
//
// And in the frame the window's insets give (computeInsets; WindowInsets.getFrame, overlaid): the screen's size for an
// activity's window, a dialog's or popup's own size once laid out.
//
// And in the size the screen's canvas says (ScreenCanvas): the window's while its views draw, and each view's own while it
// draws (View.drawFromParent, overlaid), as Android's canvas of a view is a display list of the view's size; the original's
// canvas said the screen's everywhere.
//
// And in keyFocus(), which the original does not have: the focused view of the window keys go to, which the overlay's
// megler.InputMethods names in the log when typed text arrives.
//
// And it no longer tells android.webkit.WebView that windows came and went (meglerWindowsChanged, which the original's
// WebView over WKWebView used to place its host's view): a WebView is Android's here, Chromium, drawn as a view.
//
// And in what the keyboard does to a window, which is now Android's: the window's softInputMode decides (adjustMode).
//  - adjustResize: an activity's window gets the keyboard in its insets, so the decor keeps the content above it, as before;
//    a dialog is measured to fit the screen above the keyboard and placed in that by its gravity (centred, usually), and
//    its views get no keyboard inset, since none of it is under the keyboard.
//  - adjustPan: the window keeps its size and place and is moved up (mPan) only as far as brings the focused view's bottom
//    edge above the keyboard, and no further than its top edge to the top of the screen.
//  - adjustUnspecified: resize when the window has a scroll container (ScrollView, a list, a view set as one), pan when not.
//  - adjustNothing: nothing.
// The original laid every dialog out against the whole screen and placed it by gravity in the part above the keyboard, so
// a dialog taller than that part went off the top: on the phone Apktool M's search dialog had its field above the screen's
// top edge while the user typed into it. And it gave a dialog the part of it the keyboard covered as an inset, which a view
// that fits system windows turned into padding, making the dialog taller still. An activity was always resized.
// And the keyboard's coming and going runs as an inset animation of Type.ime() through the views' callbacks
// (setImeHeight, ImeAnimation; View.setWindowInsetsAnimationCallback), as Android 11's InsetsController runs it: React
// Native's keyboard controller moves what is above the keyboard only as such an animation tells it.
//
// And in the screen's changes (screenChanged: the shell resized or turned the app's surface, megler.Screen): every window is laid
// out again at the new size with its insets worked out again, its views hear the new configuration
// (View.dispatchConfigurationChanged, as ViewRootImpl.performConfigurationChange does it) when there is one, and the whole
// screen is drawn again, into a bitmap of the new size. And an activity's own window that is added while another activity
// is above it in the stack -- one made again for a configuration change under a translucent one -- goes under that one's
// windows, as Android keeps an activity's windows in their task's order (add).
//
// And in the phone's bars (updateBars, at every frame): which of them the top activity window wants hidden -- its
// FLAG_FULLSCREEN, its views' system UI visibility, what its WindowInsetsController hid -- is told to the shell
// (Native.systemBars), which hides the phone's status and navigation bars accordingly and says the insets that follow; the
// controller's hide and show of the bars are kept by the decor (megler.DecorView, overlaid). The original's controller did
// the keyboard alone, and the shell kept every app in full screen whatever it asked.
//
// And in which window a touch outside a window goes to (dispatchTouch): a window with FLAG_NOT_FOCUSABLE takes only the
// touches inside it, as on Android, where a window is modal only with neither FLAG_NOT_TOUCH_MODAL nor FLAG_NOT_FOCUSABLE.
// The original looked at FLAG_NOT_TOUCH_MODAL alone, and a popup of Compose that takes no focus (PopupProperties(focusable =
// false): the flag FLAG_NOT_FOCUSABLE and no other) took every touch on the screen: Reddit, with a 2x2 popup over its feed,
// answered nothing once the first post had loaded.
//
// And in WindowManager.updateViewLayout called from the window's own layout with the parameters the window has
// (setLayoutParams): it asks for no other layout. See the note there.
//
// Why. Where a frame's time goes -- in Java and in which part of the frame, in the shell's drawing, in handing the picture
// over -- is measured from the core's side (core/src/drivers/mg_java.c, "the frame meter", a line in the log every five
// seconds while the app draws), and only the frame itself knows where its phases begin. Nothing else changes: the calls
// are native and take no time to speak of. Everything else is the original's, unchanged.
package megler;

import android.graphics.*;
import android.os.Handler;
import android.os.Looper;
import android.view.*;
import java.util.ArrayList;

/**
 * A window's root, as ViewRootImpl: it lays out its view tree to the window's size, and with the other windows draws it into the
 * screen's one bitmap, which the render thread puts over the app's GL (megler.Gfx.present). Touches go to the topmost window that takes
 * them, keys to the topmost focusable one. Everything here runs on the main thread.
 */
public final class ViewRoot implements ViewParent {
    private static final ArrayList<ViewRoot> sRoots = new ArrayList<>();
    private static Bitmap sScreen;
    private static Canvas sCanvas;
    private static boolean sScheduled, sPresentedAny;
    private static android.app.Activity sFrameActivity;
    private static int sActivityFrameGeneration;
    private static long sFrameRevision;
    private static Handler sMain;
    private static int sNextViewId = 0x00100000;
    private static int[] sInsets = { 0, 0, 0, 0 };     /* left, top, right, bottom: the notch / status bar and home indicator areas */
    private static int sImeBottom;
    private static ViewRoot sTouchTarget;
    private static ViewRoot sHoverTarget;
    private static MotionEvent sLastHover;
    private static boolean sReportedHover;

    final View mView;
    WindowManager.LayoutParams mLp;
    private int mX, mY, mW, mH;
    /* Where the layout put the window, and how far the keyboard pans it up from there (adjustPan): mY is the one less the other. */
    private int mLaidY, mPan;
    /* What the keyboard does to the window (adjustMode), as found when its insets were last worked out. */
    private int mAdjust = WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE;
    private boolean mDumpTimer;
    private boolean mLayoutRequested = true, mFirst = true, mRemoved, mHasFocus = true, mInLayout, mInsetsDirty = true;
    /* A window of an activity's other than its own (a dialog, a popup) while that activity is stopped: hidden, as Android's
       window manager hides the windows of a token that is not visible (ownerStopped). */
    private boolean mOwnerStopped;
    /** What of this window is to be drawn again, in its own coordinates; or all of it. */
    private final Rect mDirty = new Rect();
    private boolean mDirtyAll = true;
    /** The whole screen is to be drawn at the next frame: a window came, went, moved or changed its size. */
    private static boolean sFullRedraw = true, sDrawingPart;
    /* Why the next frame draws the whole screen (fullRedraw): what the log's MeglerViews line names. */
    private static String sFullWhy;
    private static void fullRedraw(String why) { sFullRedraw = true; if (sFullWhy == null) sFullWhy = why; }
    private static int sMovesSaid;
    private String windowName() { return mView.getClass().getName() + (mLp.type >= 1000 ? " (window type " + mLp.type + ")" : ""); }
    private static final Rect sPart = new Rect(), sScratch = new Rect();
    private View mFocused;
    private final ViewTreeObserver mObserver = new ViewTreeObserver();
    private final android.os.IBinder mToken = new android.os.Binder();
    private WindowInsets mWindowInsets;
    private int mSystemUi;
    private final KeyEvent.DispatcherState mKeyState = new KeyEvent.DispatcherState();
    private WindowInsetsController mInsetsController;
    private ContextMenuController mContextMenu;
    /* A Compose popup shown as Aurora's popup menu (ComposeMenu): the window stays, laid out, but is neither drawn nor touched. */
    private ComposeMenu mComposeMenu;
    private boolean mNativeMenu;

    private ViewRoot(View v, WindowManager.LayoutParams lp) { mView = v; mLp = new WindowManager.LayoutParams(); mLp.copyFrom(lp); }

    public static Handler mainHandler() { if (sMain == null) sMain = new Handler(Looper.getMainLooper()); return sMain; }
    public static synchronized int nextViewId() { return sNextViewId++; }
    public static ViewRoot of(View v) { for (ViewRoot r : sRoots) if (r.mView == v) return r; return null; }
    static boolean sharedMicrogOwnsInputToken(android.os.IBinder token) {
        if (token == null || Looper.myLooper() != Looper.getMainLooper()) return false;
        long channel = SharedMicrogWorker.frameChannel();
        long generation = channel != 0 ? SharedMicrogWorker.frameGeneration(channel) : 0;
        if (generation == 0) return false;
        for (ViewRoot root : sRoots) {
            if (root.mToken == token && !root.mRemoved && !root.mOwnerStopped)
                return SharedMicrogWorker.frameOwnedBy(activityOf(root.mView.getContext()), channel, generation);
        }
        return false;
    }
    /*
     * Windows being removed, their views told they are detached: as ViewRootImpl.doDie, which marks its root removed and only
     * then dispatches the detach, the window still in WindowManagerGlobal's list, a view that removes its own window again
     * from onViewDetachedFromWindow is let be (WindowManagerImpl.removeView). Here the window had left the list, and the second
     * removeView threw "not attached to window manager": Reddit's popup did that, and its main thread ended.
     */
    private static final ArrayList<View> sRemoving = new ArrayList<>();
    public static boolean removing(View v) { return sRemoving.contains(v); }
    public static ArrayList<ViewRoot> roots() { return sRoots; }
    public View getView() { return mView; }

    /** A new window on top of the others. */
    public static ViewRoot add(View v, WindowManager.LayoutParams lp) {
        ViewRoot r = new ViewRoot(v, lp);
        // An activity's own window goes under the windows it already opened (a dialog shown from onCreate is added before the
        // activity's window, which comes after onResume): on Android a dialog stays above the activity it belongs to.
        // So does one under an activity above it in the stack (megler.AppRunner): one made again for a configuration change while
        // a translucent activity was on top of it.
        int at = sRoots.size();
        android.app.Activity owner = lp != null && lp.type == WindowManager.LayoutParams.TYPE_BASE_APPLICATION ? activityOf(v.getContext()) : null;
        if (owner != null) for (int i = 0; i < sRoots.size(); i++) {
            android.app.Activity o = activityOf(sRoots.get(i).mView.getContext());
            if (o == owner || (o != null && AppRunner.isAbove(o, owner))) { at = i; break; }
        }
        boolean under = at < sRoots.size();
        // A dialog of an activity that is stopped comes up hidden, and shows when the activity is on the screen again.
        android.app.Activity of = r.ofToken() ? activityOf(v.getContext()) : null;
        if (of != null && of.meglerWindowsHidden()) { r.mOwnerStopped = true; r.mHasFocus = false; }
        sRoots.add(at, r);
        if (under) for (int i = at + 1; i < sRoots.size(); i++) if (sRoots.get(i).focusable() && !sRoots.get(i).mOwnerStopped) { r.mHasFocus = false; break; }
        if (v.getLayoutParams() == null) v.setLayoutParams(r.mLp);
        fullRedraw("a window added: " + r.windowName());
        /*
         * A sub-window (a PopupWindow's, a drop-down's, a panel's: types 1000 to 1999) hears it is attached at its first
         * frame (performLayout), as ViewRootImpl dispatches it in its first traversal, after addView has returned: the app
         * that showed it gives its root what its views need first -- OneDrive gives its drop-down's root the
         * ViewTreeLifecycleOwner a ComposeView looks for there as it is attached, after showAsDropDown, and ended at every
         * start of its gallery while the popup was attached within the call ("ViewTreeLifecycleOwner not found from
         * android.widget.PopupWindow$PopupDecor"). The other windows are attached here, as before.
         */
        if (r.mLp != null && r.mLp.type >= WindowManager.LayoutParams.FIRST_SUB_WINDOW && r.mLp.type <= WindowManager.LayoutParams.LAST_SUB_WINDOW)
            r.mAttachPending = true;
        else
            r.attach();
        if (ComposeMenu.candidate(r.mLp))
            r.mComposeMenu = new ComposeMenu(v, r.mLp, r::nativeMenu, () -> r.mOwnerStopped || r.mRemoved);
        /*
         * The window that loses the focus to it is told so -- from a copy of the list: what it does then may add or remove a
         * window (what DAVA's DavaActivity does in onWindowFocusChanged changes the windows), and a walk of the list itself
         * ended in a ConcurrentModificationException out of Dialog.show (World of Tanks Blitz's consent banner, OneTrust's).
         */
        if (r.mHasFocus) for (ViewRoot o : new ArrayList<>(sRoots)) if (o != r && o.mHasFocus && r.focusable()) { o.mHasFocus = false; o.mView.dispatchWindowFocusChanged(false); o.mObserver.meglerWindowFocus(false); }
        scheduleFrame();
        return r;
    }
    private WindowInsets computeInsets() {
        mAdjust = adjustMode();
        return insetsWithIme(sImeBottom);
    }
    /* The window's insets with a keyboard of `ime` pixels (the one there, or one on its way: ImeAnimation's progress). */
    private WindowInsets insetsWithIme(int ime) {
        boolean full = mLp.type == WindowManager.LayoutParams.TYPE_BASE_APPLICATION || mLp.type == WindowManager.LayoutParams.TYPE_APPLICATION;
        boolean resize = mAdjust == WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE;
        /* A dialog lies above the keyboard when it is resized and is moved, not shrunk, when it is panned: no part of it is an inset. */
        WindowInsets i;
        if (floatingAppWindow()) i = WindowInsets.meglerOf(0, 0, 0, 0, 0, null);
        else if (full) i = WindowInsets.meglerOf(sInsets[0], sInsets[1], sInsets[2], sInsets[3], resize ? ime : 0, cutout());
        else i = WindowInsets.meglerOf(0, 0, 0, 0, Math.max(0, ime - (screenH() - mY - mH)), null);
        /* The frame they are relative to (WindowInsets.getFrame): the screen for an activity's window, which fills it; another
           window's own size once it has been laid out, the screen's before. */
        return full || mW <= 0 || mH <= 0 ? i.meglerFrame(screenW(), screenH()) : i.meglerFrame(mW, mH);
    }

    /** An application's window that does not fill the screen: a dialog (Android lays these out in the space the keyboard leaves). */
    private boolean floatingAppWindow() {
        return mLp.type > WindowManager.LayoutParams.TYPE_BASE_APPLICATION && mLp.type <= WindowManager.LayoutParams.LAST_APPLICATION_WINDOW
               && (mLp.width != ViewGroup.LayoutParams.MATCH_PARENT || mLp.height != ViewGroup.LayoutParams.MATCH_PARENT);
    }

    /**
     * What the keyboard does to this window, as Android's window manager decides it: the adjustment its softInputMode names,
     * and for one that names none, resize when a view of the window is a scroll container and pan when none is.
     */
    private int adjustMode() {
        int m = mLp.softInputMode & WindowManager.LayoutParams.SOFT_INPUT_MASK_ADJUST;
        if (m == WindowManager.LayoutParams.SOFT_INPUT_ADJUST_UNSPECIFIED)
            m = mFocused instanceof android.webkit.WebView || hasScrollContainer(mView)
                    ? WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE
                    : WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN;
        return m;
    }

    /* On Android a view with vertical scrollbars (ScrollView's and the lists' styles have them) or set so is a scroll container. */
    private static boolean hasScrollContainer(View v) {
        if (v.isScrollContainer() || v instanceof android.widget.ScrollView || v instanceof android.widget.AbsListView) return true;
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) if (hasScrollContainer(g.getChildAt(i))) return true;
        }
        return false;
    }

    /**
     * adjustPan: how far the window is moved up so that the focused view is above the keyboard -- as far as brings its bottom
     * edge to the keyboard's top, no further than brings its top edge to the screen's top -- or 0. Asked at every frame, since
     * the focus can move without a layout.
     */
    private void updatePan() {
        int pan = 0;
        if (sImeBottom > 0 && mAdjust == WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN && mHasFocus && mFocused != null && mFocused.isShown()) {
            int[] at = new int[2];
            mFocused.getLocationInWindow(at);
            int top = mLaidY + at[1], bottom = top + mFocused.getHeight(), visible = screenH() - sImeBottom;
            if (bottom > visible) pan = Math.max(0, Math.min(bottom - visible, top));
        }
        if (pan != mPan) {
            mPan = pan;
            mY = mLaidY - mPan;
            fullRedraw("a window panned for the keyboard: " + windowName());
        }
    }
    /* A sub-window added and not attached yet: it is at its first frame (add). */
    private boolean mAttachPending;
    private void attach() {
        mAttachPending = false;
        // as ViewRootImpl: the window's insets are known by the time its views hear they are attached (getRootWindowInsets)
        if (mWindowInsets == null) mWindowInsets = computeInsets();
        mView.meglerAttach(this);
        mObserver.meglerAttached(true);
    }
    private void nativeMenu(boolean hidden) {
        if (mNativeMenu == hidden || mRemoved) return;
        mNativeMenu = hidden;
        if (hidden && sHoverTarget == this) clearHover();
        fullRedraw((hidden ? "a popup shown as a native menu: " : "a popup shown again: ") + windowName());
        scheduleFrame();
    }
    public void remove() {
        if (mRemoved) return;
        mRemoved = true;
        if (mContextMenu != null) mContextMenu.close();
        if (mComposeMenu != null) mComposeMenu.close();
        fullRedraw("a window removed: " + windowName());
        boolean hadFocus = mHasFocus;
        sRoots.remove(this);
        PhoneSettings.windowsChanged();
        if (sTouchTarget == this) sTouchTarget = null;
        if (sHoverTarget == this) clearHover();
        // (one removed before its first frame was never attached, and is not detached)
        if (!mAttachPending) {
            sRemoving.add(mView);
            try {
                mView.meglerDetach();
                mObserver.meglerAttached(false);
            } finally {
                sRemoving.remove(mView);
            }
        }
        mAttachPending = false;
        if (hadFocus) {
            for (int i = sRoots.size() - 1; i >= 0; i--) {
                ViewRoot o = sRoots.get(i);
                if (o.focusable() && !o.mOwnerStopped) { if (!o.mHasFocus) { o.mHasFocus = true; o.mView.dispatchWindowFocusChanged(true); o.mObserver.meglerWindowFocus(true); } break; }
            }
        }
        scheduleFrame();
    }
    /*
     * WindowManager.updateViewLayout. The whole screen is drawn again only for what changes how the window looks apart from
     * where it is and its size, which the next layout compares (performLayout): Yandex Maps updated a window's parameters in
     * nearly every frame, each a whole screen drawn again (package 530).
     */
    private static boolean same(WindowManager.LayoutParams a, WindowManager.LayoutParams b) {
        return a.width == b.width && a.height == b.height && a.x == b.x && a.y == b.y && a.type == b.type && a.flags == b.flags
            && a.softInputMode == b.softInputMode && a.gravity == b.gravity && a.format == b.format && a.windowAnimations == b.windowAnimations
            && a.alpha == b.alpha && a.dimAmount == b.dimAmount && a.screenBrightness == b.screenBrightness
            && a.layoutInDisplayCutoutMode == b.layoutInDisplayCutoutMode && a.screenOrientation == b.screenOrientation
            && a.systemUiVisibility == b.systemUiVisibility && a.horizontalMargin == b.horizontalMargin && a.verticalMargin == b.verticalMargin
            && a.token == b.token && String.valueOf(a.getTitle()).equals(String.valueOf(b.getTitle()));
    }
    public void setLayoutParams(WindowManager.LayoutParams lp) {
        /* The parameters the window has, given again from its own layout: nothing to do. Android asks the view for a layout
           here too, but a view asked during its own layout is not laid out again for that (the request ends with the layout
           it was made in), while here such a request stays for the next frame (View.requestLayout) -- and a window whose root
           view gives the window manager its parameters in every onLayout, as a popup of Compose does (PopupLayout), was laid
           out again in every frame, which gave them again: frames without end and none of them drawn (Reddit). */
        if (mInLayout && same(mLp, lp)) return;
        if (mWatchAsks) asked("its window's parameters given" + (same(mLp, lp) ? " as they were" : ""));
        boolean looks = lp.type != mLp.type || lp.flags != mLp.flags || lp.format != mLp.format || lp.alpha != mLp.alpha || lp.dimAmount != mLp.dimAmount;
        if (((lp.flags ^ mLp.flags) & WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) != 0) PhoneSettings.windowsChanged();
        mLp.copyFrom(lp);
        mView.setLayoutParams(mLp);
        mLayoutRequested = true;
        if (looks) fullRedraw("a window's parameters changed: " + windowName());
        scheduleFrame();
    }

    /*
     * The windows an activity opened besides its own -- its dialogs and popups -- hidden while it is stopped and shown again
     * when it is on the screen (Activity.meglerStop, makeVisible), as Android hides a token's windows: they are not drawn and
     * take no touches, keys or focus, and stay attached. They were drawn all the while: WhatsApp's progress dialog of its
     * phone number screen showed through the screens after it.
     */
    public static void ownerStopped(android.app.Activity a, boolean stopped) {
        if (stopped) UiActions.ownerStopped(a);
        boolean any = false;
        for (ViewRoot r : sRoots) {
            if (r.mRemoved || r.mOwnerStopped == stopped || !r.ofToken() || activityOf(r.mView.getContext()) != a) continue;
            r.mOwnerStopped = stopped;
            r.mView.dispatchWindowVisibilityChanged(stopped ? View.GONE : View.VISIBLE);
            any = true;
        }
        if (!any) return;
        if (sTouchTarget != null && sTouchTarget.mOwnerStopped) sTouchTarget = null;
        if (sHoverTarget != null && sHoverTarget.mOwnerStopped) clearHover();
        refocus();
        fullRedraw("an activity's windows hidden or shown again");
        scheduleFrame();
    }

    /*
     * The windows of an activity that finished and has not stopped yet (AppRunner.finishNow), its own among them, hidden as
     * the one below comes back, as Android hides a finishing activity's windows then: not drawn, and given no touches, keys
     * or focus, and still attached until the activity stops.
     */
    public static void finishedHidden(android.app.Activity a) {
        UiActions.ownerStopped(a);
        boolean any = false;
        for (ViewRoot r : sRoots) {
            if (r.mRemoved || r.mOwnerStopped || r.mLp.type >= WindowManager.LayoutParams.FIRST_SYSTEM_WINDOW || activityOf(r.mView.getContext()) != a) continue;
            r.mOwnerStopped = true;
            r.mView.dispatchWindowVisibilityChanged(View.GONE);
            any = true;
        }
        if (!any) return;
        if (sTouchTarget != null && sTouchTarget.mOwnerStopped) sTouchTarget = null;
        if (sHoverTarget != null && sHoverTarget.mOwnerStopped) clearHover();
        refocus();
        fullRedraw("a finished activity's windows hidden");
        scheduleFrame();
    }

    /*
     * The windows an activity that has been destroyed still had besides its own, removed, as Android's
     * WindowManagerGlobal.closeAll removes them ("has leaked window"); how many. A dialog an activity left showing as it
     * finished stayed in the list of windows, drawn with whatever came after it: WhatsApp's progress dialog of its phone
     * number screen.
     */
    public static int closeAll(android.app.Activity a) {
        int n = 0;
        for (ViewRoot r : new ArrayList<>(sRoots)) {
            if (r.mRemoved || !r.ofToken() || activityOf(r.mView.getContext()) != a) continue;
            android.util.Log.w("Megler", "the activity " + a.getClass().getName() + " ended with a window of its still there (Android: it has leaked window "
                               + r.mView.getClass().getName() + "): removed");
            r.remove();
            n++;
        }
        return n;
    }

    static void removeSharedMicrogWindows(long channel, long generation) {
        for (ViewRoot root : new ArrayList<>(sRoots))
            if (SharedMicrogWorker.frameOwnedBy(activityOf(root.mView.getContext()), channel, generation))
                root.remove();
    }

    /* One of an activity's windows besides its own: a dialog (an application window) or a panel or popup (a sub-window), which
       go with the activity's token on Android -- not a system window such as a toast, which outlives the activity. */
    private boolean ofToken() { return mLp.type > WindowManager.LayoutParams.TYPE_BASE_APPLICATION && mLp.type < WindowManager.LayoutParams.FIRST_SYSTEM_WINDOW; }

    /* The window focus where Android's window manager puts it: the top window that can take it and is not hidden. */
    private static void refocus() {
        ViewRoot top = null;
        for (int i = sRoots.size() - 1; i >= 0 && top == null; i--) {
            ViewRoot r = sRoots.get(i);
            if (!r.mRemoved && !r.mOwnerStopped && r.focusable()) top = r;
        }
        /* (A copy of the list, as in add: a window told of its focus may add or remove one.) */
        for (ViewRoot r : new ArrayList<>(sRoots)) {
            boolean want = r == top;
            if (r.mHasFocus == want) continue;
            r.mHasFocus = want;
            r.mView.dispatchWindowFocusChanged(want);
            r.mObserver.meglerWindowFocus(want);
        }
    }
    public WindowManager.LayoutParams layoutParams() { return mLp; }
    private boolean focusable() { return (mLp.flags & WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE) == 0; }

    // ---- what views ask of their root
    public ViewTreeObserver observer() { return mObserver; }
    public Handler handler() { return mainHandler(); }
    public android.os.IBinder token() { return mToken; }
    /*
     * The window's WindowId (View.getWindowId): one for the window, so that two views of it have equal ones, as Android's
     * equal by the window's token. Null was what every view had, and Spotify's main layout, comparing its now-playing view's
     * with its own (getWindowId().equals), ended the app at its start (package 551).
     */
    private android.view.WindowId mWindowId;
    public android.view.WindowId windowId() {
        if (mWindowId == null) mWindowId = new android.view.WindowId(mToken);
        return mWindowId;
    }
    public View focused() { return mFocused; }
    public void setFocused(View v) {
        View old = mFocused;
        mFocused = v;
        if (old != v) InputMethods.focusChanged(old, v);
    }
    public boolean hasWindowFocus() { return mHasFocus; }
    public boolean isInLayout() { return mInLayout; }
    public int width() { return mW; }
    public int height() { return mH; }
    public int windowX() { return mX; }
    public int windowY() { return mY; }
    public KeyEvent.DispatcherState keyDispatcherState() { return mKeyState; }
    /* (a view's setKeepScreenOn: the screen's timeout looked at again, megler.PhoneSettings) */
    public void keepScreenOn(boolean on) { PhoneSettings.windowsChanged(); }
    /** Whether a window keeps the screen on: its FLAG_KEEP_SCREEN_ON, or a view of it shown with setKeepScreenOn, as Android's
     *  window manager finds it. */
    static boolean keepsScreenOn() {
        for (ViewRoot r : new java.util.ArrayList<>(sRoots)) {
            if (r.mRemoved || r.mOwnerStopped) continue;
            if ((r.mLp.flags & WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) != 0 || keepsOn(r.mView)) return true;
        }
        return false;
    }
    private static boolean keepsOn(View v) {
        if (v == null || v.getVisibility() != View.VISIBLE) return false;
        if (v.getKeepScreenOn()) return true;
        if (v instanceof android.view.ViewGroup) {
            android.view.ViewGroup g = (android.view.ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) if (keepsOn(g.getChildAt(i))) return true;
        }
        return false;
    }
    /** All of the window is to be drawn again. */
    public void invalidate() { mDirtyAll = true; noteDirtier("the window", Float.MAX_VALUE); scheduleFrame(); }
    /** The whole window, for a view of it (one with an animation running: View.meglerDirty). */
    public void invalidate(View cause) { mDirtyAll = true; noteDirtier(cause.getClass().getName(), Float.MAX_VALUE); scheduleFrame(); }
    public void invalidateFromAnyThread() { if (Looper.myLooper() == Looper.getMainLooper()) invalidate(); else mainHandler().post(this::invalidate); }
    /** A rectangle of the window, in its own coordinates (View.meglerDirty), is to be drawn again; nothing when none of it is in the window. */
    public void meglerDirty(RectF box, View cause) {
        if (!mDirtyAll) {
            int l = Math.max(0, (int) Math.floor(box.left)), t = Math.max(0, (int) Math.floor(box.top));
            int r = Math.min(mW, (int) Math.ceil(box.right)), b = Math.min(mH, (int) Math.ceil(box.bottom));
            if (l >= r || t >= b) return;
            mDirty.union(l, t, r, b);
            noteDirtier(cause, (float) (r - l) * (b - t));
        }
        scheduleFrame();
    }
    /*
     * Which views have most of the screen drawn again: in each frame that draws half the screen or more, the view (by its
     * class) that asked for the largest rectangle, counted, and the three counted most said every ten seconds
     * (I/MeglerViews). Yandex Maps redrew the whole screen in every frame, and nothing said for which view.
     */
    private static String sDirtier;
    private static View sDirtierView;
    private static float sDirtierArea;
    private static final java.util.HashMap<String, int[]> sDirtiers = new java.util.HashMap<>();
    private static long sDirtiersSaid;
    private static void noteDirtier(View cause, float area) {
        if (cause != null && area > sDirtierArea) { sDirtierView = cause; sDirtier = null; sDirtierArea = area; }
    }
    private static void noteDirtier(String cause, float area) {
        if (area > sDirtierArea) { sDirtier = cause; sDirtierView = null; sDirtierArea = area; }
    }
    private static void countDirtier(int redrawn, int screen) {
        String who = sDirtierView != null ? sDirtierView.getClass().getName() : sDirtier;
        sDirtier = null;
        sDirtierView = null;
        sDirtierArea = 0;
        if (who != null && redrawn * 2L >= screen) {
            int[] n = sDirtiers.get(who);
            if (n == null) sDirtiers.put(who, n = new int[1]);
            n[0]++;
        }
        long now = android.os.SystemClock.uptimeMillis();
        if (now - sDirtiersSaid < 10000 || sDirtiers.isEmpty()) return;
        sDirtiersSaid = now;
        StringBuilder b = new StringBuilder("frames that drew half the screen or more, in 10 s, by the view that asked for the most:");
        for (int k = 0; k < 3 && !sDirtiers.isEmpty(); k++) {
            String best = null;
            int most = 0;
            for (java.util.Map.Entry<String, int[]> e : sDirtiers.entrySet()) if (e.getValue()[0] > most) { most = e.getValue()[0]; best = e.getKey(); }
            b.append(k == 0 ? " " : ", ").append(best).append(' ').append(most);
            sDirtiers.remove(best);
        }
        sDirtiers.clear();
        android.util.Log.i("MeglerViews", b.toString());
    }
    /** Whether the frame being drawn draws only part of the screen (View.drawFromParent then skips what lies outside it). */
    public static boolean meglerDrawingPart() { return sDrawingPart; }
    /*
     * (Not while the second pass is made, below: its requests, made again to reach this window, are that pass's own, as Android's
     * ViewRootImpl.requestLayout leaves them while it handles layout requested during layout. Taken, they laid the window out
     * once more at the next frame, and its global layout listeners were told again, after every second pass.)
     */
    public void requestLayout() {
        if (mHandlingLayoutInLayoutRequest) return;
        if (mWatchAsks) asked("a view's requestLayout, first asked by " + View.meglerRequestingLayout());
        mLayoutRequested = true;
        scheduleFrame();
    }
    /*
     * A window laid out at each of its last LAID_RUN frames, which nothing on the screen may show (ReVanced Extended's watch page
     * was laid out 57 times a second with nothing drawn): what asks for its next layout is said in the log, with the calls that
     * asked, three times a run of the app at most.
     */
    private static final int LAID_RUN = 300;
    private static int sRunsSaid;
    private int mLaidRun;
    private boolean mWatchAsks;
    private void asked(String what) {
        mWatchAsks = false;
        sRunsSaid++;
        android.util.Log.w("MeglerViews", "a window laid out at each of its last " + mLaidRun + " frames, " + windowName() + ": asked again by " + what,
                           new Throwable("what asked"));
    }
    /*
     * Views that asked for layout while this window was being laid out, as Android's ViewRootImpl keeps them
     * (requestLayoutDuringLayout, mLayoutRequesters): after the pass, those still asking, attached and not under a GONE view
     * have their requests and their parents' taken back and made again, and the window is measured and laid out a second
     * time; what asks during that second pass asks again at the next frame. Without it the request stopped at a parent
     * being laid out and was lost with that parent's own, and the view kept asking for good (View.requestLayout).
     */
    private final ArrayList<View> mLayoutRequesters = new ArrayList<>();
    private boolean mHandlingLayoutInLayoutRequest;
    private static int sSecondPassesSaid;
    /** View.requestLayout, while this window is laid out: the view noted; false where it is to wait for the next frame. */
    public boolean requestLayoutDuringLayout(View v) {
        if (v.getParent() == null) return true;
        if (!mLayoutRequesters.contains(v)) mLayoutRequesters.add(v);
        return !mHandlingLayoutInLayoutRequest;
    }
    private ArrayList<View> validLayoutRequesters(boolean second) {
        ArrayList<View> valid = new ArrayList<>();
        for (View v : mLayoutRequesters) {
            if (v == null || !v.isAttachedToWindow() || v.getParent() == null || (!second && !v.meglerLayoutForced())) continue;
            boolean gone = false;
            for (View p = v; p != null; p = p.getParent() instanceof View ? (View) p.getParent() : null)
                if (p.getVisibility() == View.GONE) { gone = true; break; }
            if (!gone) valid.add(v);
        }
        if (!second) for (View v : mLayoutRequesters) if (v != null) v.meglerUnforceLayoutUp();
        mLayoutRequesters.clear();
        return valid;
    }
    private void layoutRequestedDuringLayout(int ws, int hs, int w, int h) {
        if (mLayoutRequesters.isEmpty()) return;
        ArrayList<View> valid = validLayoutRequesters(false);
        if (valid.isEmpty()) return;
        mHandlingLayoutInLayoutRequest = true;
        mInLayout = false;
        for (View v : valid) {
            if (sSecondPassesSaid < 10) { sSecondPassesSaid++; android.util.Log.i("MeglerViews", "requestLayout() called by " + v + " during layout: running second layout pass"); }
            v.requestLayout();
        }
        mView.measure(ws, hs);
        mInLayout = true;
        mView.layout(0, 0, w, h);
        mHandlingLayoutInLayoutRequest = false;
        final ArrayList<View> again = validLayoutRequesters(true);
        if (!again.isEmpty()) {
            // (Asked again during the second pass: asked once more at the next frame, as Android posts them to its run queue.)
            Choreographer.getMainThreadInstance().postCallback(Choreographer.CALLBACK_ANIMATION, () -> { for (View v : again) v.requestLayout(); }, null);
        }
    }
    public void requestApplyInsets() {
        if (mWatchAsks) asked("its insets asked for (system UI flags " + Integer.toHexString(mSystemUi) + ")");
        mInsetsDirty = true;
        mLayoutRequested = true;
        scheduleFrame();
    }
    public WindowInsets insets() { return mWindowInsets; }
    public int systemUi() { return mSystemUi; }
    /*
     * A view's setSystemUiVisibility. The flags the window has already, given again, change nothing, as on Android, where only
     * a change reaches the window: here each call made the insets new and the window laid out again, and YouTube's watch page,
     * whose full-screen controller gives its flags again as the window's insets come (ReVanced Extended, 0.1.0.734), was laid
     * out at every frame for as long as it was open -- 57 layouts a second, none of them drawing anything, on a user's Lumia.
     */
    public void systemUiChanged(int v) {
        if (v == mSystemUi) return;
        mSystemUi = v;
        requestApplyInsets();
    }
    public void visibleDisplayFrame(Rect r) { r.set(sInsets[0], sInsets[1], screenW() - sInsets[2], screenH() - Math.max(sInsets[3], sImeBottom)); }
    public WindowInsetsController insetsController() {
        if (mInsetsController == null) mInsetsController = new WindowInsetsController() {
            int appearance, behavior;
            public void show(int types) {
                if ((types & WindowInsets.Type.ime()) != 0 && mFocused != null) InputMethods.show(mFocused);
                if (mView instanceof DecorView) ((DecorView) mView).meglerHideBars(types, false);
            }
            public void hide(int types) {
                if ((types & WindowInsets.Type.ime()) != 0) InputMethods.hideFromWindow(mToken);
                if (mView instanceof DecorView) ((DecorView) mView).meglerHideBars(types, true);
            }
            public void setSystemBarsAppearance(int a, int mask) {
                appearance = (appearance & ~mask) | (a & mask);
                if (mView instanceof DecorView) ((DecorView) mView).meglerSetAppearance(a, mask);
            }
            public int getSystemBarsAppearance() { return appearance; }
            public void setSystemBarsBehavior(int b) { behavior = b; }
            public int getSystemBarsBehavior() { return behavior; }
        };
        return mInsetsController;
    }

    // ---- insets from the host
    /** The screen's insets in pixels (Megler's host tells them), and the keyboard's height. */
    public static void setInsets(int l, int t, int r, int b) {
        if (sInsets[0] == l && sInsets[1] == t && sInsets[2] == r && sInsets[3] == b) return;
        sInsets = new int[] { l, t, r, b };
        for (ViewRoot v : sRoots) v.requestApplyInsets();
    }
    public static void setImeHeight(int h) {
        if (h == sImeBottom) return;
        int from = sImeBottom;
        sImeBottom = h;
        for (ViewRoot v : new ArrayList<>(sRoots)) v.imeChanged(from, h);
    }
    /*
     * The keyboard's coming and going as an inset animation of WindowInsets.Type.ime(), through the views' callbacks
     * (View.setWindowInsetsAnimationCallback), as Android 11's InsetsController runs it for a window: onPrepare with the
     * insets as they were; the window's insets changed (onApplyWindowInsets, a layout); onStart, once those are the window's,
     * with the bounds -- none and the keyboard's height; onProgress at each frame of its 250 ms with the insets at that point;
     * onEnd. Nothing ran such an animation here, and React Native's keyboard controller (react-native-keyboard-controller,
     * which Discord's login and registration screens are built on) moves what is above the keyboard only as one tells it: its
     * fields and buttons stayed under the keyboard. A window with no such callback has its insets changed, as before. A new
     * change ends the one still running.
     */
    private static final long IME_ANIMATION_MS = 250;
    private static boolean sImeAnimationSaid;
    private ImeAnimation mImeAnimation;
    private void imeChanged(int from, int to) {
        if (mImeAnimation != null) mImeAnimation.end();
        if (!mRemoved && mView.hasWindowInsetsAnimationCallback()) {
            mImeAnimation = new ImeAnimation(from, to);
            mView.dispatchWindowInsetsAnimationPrepare(mImeAnimation.animation);
        }
        requestApplyInsets();
    }
    private final class ImeAnimation {
        final WindowInsetsAnimation animation = new WindowInsetsAnimation(WindowInsets.Type.ime(), new android.view.animation.DecelerateInterpolator(), IME_ANIMATION_MS);
        final java.util.List<WindowInsetsAnimation> running = java.util.Collections.singletonList(animation);
        final int from, to;
        boolean started, ended;
        long began;
        final Choreographer.FrameCallback step = t -> progress();
        ImeAnimation(int from, int to) { this.from = from; this.to = to; }
        /* (From the frame that gave the window its new insets, after its layout.) */
        void start() {
            if (started || ended) return;
            started = true;
            if (mRemoved) { end(); return; }
            if (!sImeAnimationSaid) {
                sImeAnimationSaid = true;
                android.util.Log.i("MeglerViews", "the keyboard " + (to > from ? "comes" : "goes") + " as an inset animation of " + IME_ANIMATION_MS
                                   + " ms to the views' callbacks (WindowInsetsAnimation), from " + windowName());
            }
            mView.dispatchWindowInsetsAnimationStart(animation, new WindowInsetsAnimation.Bounds(Insets.NONE, Insets.of(0, 0, 0, Math.max(from, to))));
            began = android.os.SystemClock.uptimeMillis();
            Choreographer.getMainThreadInstance().postFrameCallback(step);
        }
        void progress() {
            if (ended) return;
            if (mRemoved) { end(); return; }
            float f = Math.min(1f, (android.os.SystemClock.uptimeMillis() - began) / (float) IME_ANIMATION_MS);
            animation.setFraction(f);
            int ime = Math.round(from + (to - from) * animation.getInterpolatedFraction());
            mView.dispatchWindowInsetsAnimationProgress(insetsWithIme(ime), running);
            if (f < 1f) Choreographer.getMainThreadInstance().postFrameCallback(step);
            else end();
        }
        void end() {
            if (ended) return;
            ended = true;
            Choreographer.getMainThreadInstance().removeFrameCallback(step);
            if (mImeAnimation == this) mImeAnimation = null;
            if (started && !mRemoved) mView.dispatchWindowInsetsAnimationEnd(animation);
        }
    }
    /**
     * The screen was resized or turned (megler.Screen): every window is laid out again at the new size, its insets worked out
     * again and its panning for the keyboard forgotten, and the whole screen drawn again; the views of the windows that were
     * there before it (`before`: those of an activity made again for it are gone, its new ones made for it) are told of the
     * new configuration when there is one (`configChanged`).
     */
    public static void screenChanged(android.content.res.Configuration c, boolean configChanged, java.util.List<ViewRoot> before) {
        for (ViewRoot r : new ArrayList<>(sRoots)) {
            if (r.mRemoved) continue;
            if (configChanged && before.contains(r)) {
                try { r.mView.dispatchConfigurationChanged(new android.content.res.Configuration(c)); }
                catch (RuntimeException e) { android.util.Log.e("ViewRoot", "a view's onConfigurationChanged threw", e); throw e; }
            }
            r.mInsetsDirty = true;
            r.mLayoutRequested = true;
            r.mDirtyAll = true;
            r.mPan = 0;
        }
        fullRedraw("the screen was resized or turned");
        scheduleFrame();
    }
    public static int imeHeight() { return sImeBottom; }
    public static int[] screenInsetsMegler() { return sInsets; }
    public static WindowInsets screenInsets() { return WindowInsets.meglerOf(sInsets[0], sInsets[1], sInsets[2], sInsets[3], sImeBottom, cutout()); }
    /* The phone has no cutout: what covers the top of the screen is its status bar, an inset like any other. (The original's
       shell, iOS's, had a notch there, which reached an app as a cutout and outlived the decor's consuming the insets: an app
       that keeps its views off a cutout itself, as Instagram does, then kept off the status bar twice.) */
    public static DisplayCutout cutout() { return null; }
    static int screenW() { return Native.screenWidth(); }
    static int screenH() { return Native.screenHeight(); }

    // ---- the frame
    /* Frames asked for, counted, also those asked for while one is: AppRunner.back's way of telling that Back changed what the app shows. */
    private static int sFrameRequests;
    public static int frameRequests() { return sFrameRequests; }
    public static void scheduleFrame() {
        sFrameRequests++;
        if (sScheduled) return;
        sScheduled = true;
        sScheduledAt = System.nanoTime();
        watchFrames();
        Choreographer.getMainThreadInstance().postCallback(Choreographer.CALLBACK_TRAVERSAL, ViewRoot::doFrame, null);
    }
    /*
     * The frame watch: a frame asked for and not drawn 3 s later (the window not hidden) is said in the log, with what the main
     * thread's choreographer waits for and the windows' states, once a stall -- from the main thread itself when its looper
     * still runs (a probe posted to it), from the watch's thread when it does not answer in 2 s. YouTube's window froze for
     * good after a playback error on the HP Elite x3 (0.1.0.707-708), its main thread idle, taps and Back reaching it, and
     * no frame drawn; the log did not say where the frame went.
     */
    private static volatile long sScheduledAt;
    private static volatile boolean sStallSaid;
    private static int sStallsSaid;
    private static Thread sWatch;
    private static void watchFrames() {
        if (sWatch != null) return;
        sWatch = new Thread(() -> {
            for (;;) {
                try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
                long at = sScheduledAt;
                if (at == 0 || sStallSaid || sHostHidden || System.nanoTime() - at < 3_000_000_000L || sStallsSaid >= 20) continue;
                sStallSaid = true;
                sStallsSaid++;
                final long asked = at;
                final java.util.concurrent.CountDownLatch answered = new java.util.concurrent.CountDownLatch(1);
                Handler h = sMain != null ? sMain : new Handler(Looper.getMainLooper());
                h.postAtFrontOfQueue(() -> { sayStall(asked, "the main thread answers"); answered.countDown(); });
                boolean ok = false;
                try { ok = answered.await(2, java.util.concurrent.TimeUnit.SECONDS); } catch (InterruptedException e) { return; }
                if (!ok) sayStall(asked, "the main thread does not answer in 2 s; its queue: " + h.getLooper().getQueue().meglerPending(8));
            }
        }, "megler-frame-watch");
        sWatch.setDaemon(true);
        sWatch.start();
    }
    private static void sayStall(long asked, String how) {
        StringBuilder b = new StringBuilder();
        b.append("a frame asked for ").append((System.nanoTime() - asked) / 1_000_000L).append(" ms ago is not drawn (").append(how)
         .append("); scheduled ").append(sScheduled).append(", the window hidden ").append(sHostHidden).append("; choreographer: ")
         .append(Choreographer.getMainThreadInstance().meglerState());
        try {
            // (From the watch's thread the list may change meanwhile: what could be read is said.)
            for (ViewRoot r : new ArrayList<>(sRoots)) b.append("; ").append(r.mRemoved ? "(removed) " : "").append(r.windowState());
        } catch (RuntimeException e) {
            b.append("; the windows not read: ").append(e);
        }
        android.util.Log.w("MeglerFrames", b.toString());
    }
    /* The host's window is hidden whole (AppRunner.hostPause: minimized, the screen off): nothing is laid out or drawn until
       it comes back, as Android neither lays out nor draws a stopped app's windows; the whole screen is drawn again then. */
    private static boolean sHostHidden;
    private static long sSharedFrameChannel, sSharedFrameGeneration;
    private static boolean sSharedFrameRejected;
    public static void hostHidden(boolean hidden) {
        if (sHostHidden == hidden) return;
        sHostHidden = hidden;
        if (hidden) { clearHover(); return; }
        Brightness.reload();
        fullRedraw("the app's window is on the screen again");
        scheduleFrame();
    }
    private static void doFrame() {
        sScheduled = false;
        sScheduledAt = 0;
        sStallSaid = false;
        if (sHostHidden) return;      /* (what asked for the frame waits: hostHidden asks for one as the window comes back) */
        /*
         * The render thread still drawing the frame before: this one put off to the next vsync, the main thread left to its
         * messages, not waiting in handOver. A spinner animating at the screen's rate, each frame 20 ms of the render thread's
         * in software, kept the main thread waiting there 60% of the time, and Google's sign-in page in Play Store had its
         * WebView's messages (loadUrl among them) handled 50 s after the page was opened, its 60 s run out before it loaded
         * (the BlackBerry Leap). Not two frames running: one put off is drawn at the next vsync the render thread is free at.
         */
        if (sNoDefer == null) sNoDefer = Native.flag("no-frame-defer");
        if (!sNoDefer && sDeferred < 8 && Gfx.frameDrawing()) {
            sDeferred++;
            scheduleFrame();
            sFrameRequests--;
            return;
        }
        sDeferred = 0;
        Native.frameMark(1, 0);
        ArrayList<ViewRoot> roots = new ArrayList<>(sRoots);
        for (ViewRoot r : roots) if (!r.mRemoved) r.performLayout();
        updateBars(roots);
        updateBrightness(roots);
        for (ViewRoot r : roots) if (!r.mRemoved && r.mObserver.dispatchOnPreDraw()) { scheduleFrame(); }
        Native.frameMark(2, 0);
        drawAll(roots);
        for (ViewRoot r : roots) if (!r.mRemoved) r.mObserver.dispatchOnDraw();
        Native.frameMark(3, sRedrawn);
    }
    /**
     * The phone's bars the top activity window wants hidden, and whether its status bar is light, told to the shell when
     * that changes (Native.systemBars: 1 the status bar, 2 the navigation bar, 4 light): the window's FLAG_FULLSCREEN, the
     * system UI visibility its views set (SYSTEM_UI_FLAG_FULLSCREEN, _HIDE_NAVIGATION, _LIGHT_STATUS_BAR), and what its
     * WindowInsetsController hid and its appearance (kept by the decor). Android's status bar goes for the first and the
     * navigation bar for the second, and the window's insets follow; here the shell hides the phone's own bars and says the
     * insets that follow (Native.insets). Asked at every frame after layout: a flag set, a controller asked and a window
     * that comes or goes all bring one.
     */
    /*
     * The screen's brightness, told to the shell when it changes (Native.setBrightness): the screenBrightness of the topmost
     * window that sets one, as Android's window manager takes it, else the level Android's Settings set (megler.Brightness).
     */
    private static float sBrightness = -1f;
    private static void updateBrightness(ArrayList<ViewRoot> roots) {
        float window = -1f;
        for (int i = roots.size() - 1; i >= 0 && window < 0; i--) {
            ViewRoot r = roots.get(i);
            if (!r.mRemoved && r.mLp.screenBrightness >= 0) window = r.mLp.screenBrightness;
        }
        float want = Brightness.forFrame(window);
        if (want == sBrightness) return;
        sBrightness = want;
        Native.setBrightness(want);
    }
    private static int sBars = -1;
    private static void updateBars(ArrayList<ViewRoot> roots) {
        ViewRoot top = null;
        for (int i = roots.size() - 1; i >= 0 && top == null; i--) {
            ViewRoot r = roots.get(i);
            if (!r.mRemoved && r.mLp.type == WindowManager.LayoutParams.TYPE_BASE_APPLICATION && r.mView instanceof DecorView) top = r;
        }
        if (top == null) return;
        DecorView decor = (DecorView) top.mView;
        Window w = decor.getWindowMegler();
        int sys = top.mSystemUi, hidden = decor.meglerHiddenBars(), bars = 0;
        if ((w != null && w.meglerFullscreen()) || (sys & View.SYSTEM_UI_FLAG_FULLSCREEN) != 0 || (hidden & WindowInsets.Type.statusBars()) != 0) bars |= 1;
        if ((sys & View.SYSTEM_UI_FLAG_HIDE_NAVIGATION) != 0 || (hidden & WindowInsets.Type.navigationBars()) != 0) bars |= 2;
        if ((sys & View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR) != 0 || (decor.meglerAppearance() & WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS) != 0) bars |= 4;
        if (bars == sBars) return;
        sBars = bars;
        Native.systemBars(bars);
    }
    /*
     * trace-views: what a window is for the drawing -- its place among the windows, type, flags, dim, alpha, whether it is
     * hidden with its stopped owner, removed or not visible, and the background its decor draws (TikTok Lite's screen stayed
     * all black on a Lumia 650 with its feed's window, a translucent activity's window and a dialog laid out, package 621).
     */
    private String windowState() {
        StringBuilder b = new StringBuilder();
        b.append("window ").append(sRoots.indexOf(this)).append(" of ").append(sRoots.size()).append(' ').append(mW).append('x').append(mH)
         .append(" at ").append(mX).append(',').append(mY).append(" type ").append(mLp.type).append(" flags 0x").append(Integer.toHexString(mLp.flags))
         .append(" dim ").append(mLp.dimAmount).append(" alpha ").append(mLp.alpha).append(" format ").append(mLp.format);
        if (mOwnerStopped) b.append(" HIDDEN (owner stopped)");
        if (mView.getVisibility() != View.VISIBLE) b.append(" NOT VISIBLE");
        if (mView instanceof DecorView) {
            DecorView d = (DecorView) mView;
            android.graphics.drawable.Drawable bg = d.meglerWindowBackground();
            b.append(" background ").append(bg == null ? "none" : bg.getClass().getSimpleName()
                + (bg instanceof android.graphics.drawable.ColorDrawable ? " #" + Integer.toHexString(((android.graphics.drawable.ColorDrawable) bg).getColor()) : "")
                + " alpha " + bg.getAlpha() + (bg.getOpacity() == PixelFormat.OPAQUE ? " opaque" : ""));
            Window w = d.getWindowMegler();
            if (w != null) b.append(w.isFloating() ? " floating" : "").append(w.meglerIsTranslucent() ? " translucent" : "");
            android.app.Activity a = activityOf(mView.getContext());
            if (a != null) b.append(" of ").append(a.getClass().getName()).append(a.isResumedMegler() ? " (resumed)" : "").append(a.meglerWindowsHidden() ? " (windows hidden)" : "");
        }
        return b.toString();
    }
    private int mWindowShots;
    /* trace-views: the window's views drawn straight into a bitmap of its own, not through the screen's frame, as
       window-I-N.png in the app's files (I its place among the windows; its first 8). */
    private void windowShot() {
        if (!traceViews() || mW <= 0 || mH <= 0 || mWindowShots >= 8 || AppRunner.application() == null) return;
        java.io.File f = new java.io.File(AppRunner.application().getFilesDir(), "window-" + sRoots.indexOf(this) + "-" + (mWindowShots++) + ".png");
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
            Bitmap b = Bitmap.createBitmap(mW, mH, Bitmap.Config.ARGB_8888);
            Canvas c = new Canvas(b);
            // (Its first picture with every view said as its parent draws it: View.meglerTraceDraw.)
            View.sMeglerTraceDraw = mWindowShots == 1;
            try { if (!NativeTextOverlay.hidesText(mView)) mView.draw(c); }
            finally { View.sMeglerTraceDraw = false; }
            b.compress(Bitmap.CompressFormat.PNG, 100, out);
            b.recycle();
            android.util.Log.d("ViewDump", "window as its views draw it: " + f);
        } catch (Exception e) {
            android.util.Log.w("ViewDump", "window as its views draw it: " + e);
        }
    }
    private static int sShots;
    /* trace-views: the screen as the render thread last drew it, as screen-N.png in the app's files (its first 30, every 4 s). */
    private static void screenShot() {
        if (!traceViews() || sScreen == null || sScreen.meglerIsSceneOnly() || sShots >= 30 || AppRunner.application() == null) return;
        Gfx.frameWait();
        java.io.File f = new java.io.File(AppRunner.application().getFilesDir(), "screen-" + (sShots++) + ".png");
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
            sScreen.compress(Bitmap.CompressFormat.PNG, 100, out);
            android.util.Log.d("ViewDump", "screen as drawn: " + f + " (presented any " + sPresentedAny + ")");
        } catch (Exception e) {
            android.util.Log.w("ViewDump", "screen as drawn: " + e);
        }
    }
    /** Pixels of the screen the last drawAll drew: its dirty rectangle, or all of them when it drew the whole screen. */
    private static int sRedrawn;
    /* Frames put off in a row while the render thread drew the one before (doFrame): eight at most, then waited for. */
    private static int sDeferred;
    /* The flag no-frame-defer: the main thread waits for the render thread as before (megler-bb10 f95021f), to compare. */
    private static Boolean sNoDefer;
    private static Boolean sDump;
    /** Whether trace-views is on (a file of that name in the data folder's flags): megler.DecorView says its content's changes then. */
    private static boolean traceViewsRequested() {
        if (sDump == null) sDump = System.getenv("TL_VIEW_DUMP") != null || Native.flag("trace-views");
        return sDump;
    }
    static boolean traceViews() {
        return traceViewsRequested() && Native.diagnosticCaptureEnabled();
    }
    private long mLastDump;
    /** TL_VIEW_DUMP: the window's views, with their frames, to the log (every 3 s while it lays out). */
    private static void dump(View v, int depth) {
        if (!traceViews()) return;
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < depth; i++) b.append("  ");
        b.append(v.getClass().getName()).append(' ').append(v.getLeft()).append(',').append(v.getTop()).append(' ').append(v.getWidth()).append('x').append(v.getHeight());
        if (v.getVisibility() != View.VISIBLE) b.append(v.getVisibility() == View.GONE ? " GONE" : " INVISIBLE");
        if (v.getAlpha() != 1f) b.append(" a=").append(v.getAlpha());
        if (v.getLayerType() != View.LAYER_TYPE_NONE) b.append(" layer=").append(v.getLayerType());
        if (v.getId() != View.NO_ID) b.append(" #").append(Integer.toHexString(v.getId()));
        if (v.getPaddingLeft() != 0 || v.getPaddingTop() != 0 || v.getPaddingRight() != 0 || v.getPaddingBottom() != 0)
            b.append(" pad=").append(v.getPaddingLeft()).append(',').append(v.getPaddingTop()).append(',').append(v.getPaddingRight()).append(',').append(v.getPaddingBottom());
        if (v.getTranslationY() != 0f) b.append(" ty=").append(v.getTranslationY());
        if (v.getBackground() != null) b.append(" bg=").append(View.meglerDescribeDrawable(v.getBackground()));
        if (v.getForeground() != null) b.append(" fg=").append(View.meglerDescribeDrawable(v.getForeground()));
        if (v instanceof android.widget.TextView) {
            CharSequence tx = ((android.widget.TextView) v).getText();
            StringBuilder e = new StringBuilder();
            for (int i = 0; tx != null && i < tx.length(); i++) { char ch = tx.charAt(i); if (ch < 32 || ch > 126) e.append(String.format("\\u%04x", (int) ch)); else e.append(ch); }
            b.append(" \"").append(e).append('"');
            if (tx instanceof android.text.Spanned) for (Object sp : ((android.text.Spanned) tx).getSpans(0, tx.length(), Object.class)) {
                b.append(" span=").append(sp.getClass().getName());
                if (sp instanceof android.text.style.DynamicDrawableSpan) { android.graphics.drawable.Drawable dd = ((android.text.style.DynamicDrawableSpan) sp).getDrawable(); b.append('(').append(dd == null ? "null" : dd.getClass().getName() + " " + dd.getBounds() + " cf=" + dd.getColorFilter()).append(')'); }
            }
            android.text.TextPaint tp = ((android.widget.TextView) v).getPaint();
            b.append(" color=").append(Integer.toHexString(tp.getColor())).append(tp.getShader() != null ? " shader=" + tp.getShader().getClass().getSimpleName() : "")
             .append(tp.getXfermode() != null ? " xfer" : "").append(tp.getColorFilter() != null ? " cf" : "").append(tp.getMaskFilter() != null ? " mask" : "");
        }
        if (v instanceof android.widget.ImageView) {
            // its picture: the drawable, where it is drawn, how, and in what colour (Organic Maps' map buttons drew none)
            android.widget.ImageView iv = (android.widget.ImageView) v;
            android.graphics.drawable.Drawable d = iv.getDrawable();
            if (d == null) b.append(" img=none");
            else {
                b.append(" img=").append(d.getClass().getSimpleName()).append(' ').append(d.getIntrinsicWidth()).append('x').append(d.getIntrinsicHeight())
                 .append(" bounds=").append(d.getBounds().toShortString()).append(" scale=").append(iv.getScaleType()).append(" a=").append(d.getAlpha());
                if (!iv.getImageMatrix().isIdentity()) b.append(" m=").append(iv.getImageMatrix().toShortString());
                if (iv.getImageTintList() != null) b.append(" itint=").append(Integer.toHexString(iv.getImageTintList().getDefaultColor()));
                if (d.getColorFilter() != null) b.append(" cf=").append(d.getColorFilter().getClass().getSimpleName());
                if (d instanceof android.graphics.drawable.VectorDrawable) b.append(" [").append(((android.graphics.drawable.VectorDrawable) d).meglerDescribe()).append(']');
            }
        }
        android.graphics.drawable.Drawable bg = v.getBackground();
        if (bg instanceof android.graphics.drawable.InsetDrawable && ((android.graphics.drawable.InsetDrawable) bg).getDrawable() != null) {
            b.append(" bg=Inset(");
            bg = ((android.graphics.drawable.InsetDrawable) bg).getDrawable();
        }
        if (bg != null) {
            b.append(" bg=").append(bg.getClass().getSimpleName());
            if (bg instanceof android.graphics.drawable.ColorDrawable) b.append('#').append(Integer.toHexString(((android.graphics.drawable.ColorDrawable) bg).getColor()));
            if (bg instanceof android.graphics.drawable.GradientDrawable && ((android.graphics.drawable.GradientDrawable) bg).getColor() != null) b.append(((android.graphics.drawable.GradientDrawable) bg).getColor());
            b.append(" alpha=").append(bg.getAlpha());
            if (v.getBackgroundTintList() != null) b.append(" tint=").append(v.getBackgroundTintList());
        }
        android.view.ViewGroup.LayoutParams lp = v.getLayoutParams();
        if (lp != null) {
            b.append(" lp=").append(lp.getClass().getSimpleName()).append('(').append(lp.width).append(',').append(lp.height).append(')');
            // a ConstraintLayout's constraints: the fields the class has, looked up once each (a getField that misses
            // throws, and with trace-exceptions on that filled its budget of lines with nothing)
            for (java.lang.reflect.Field fl : lp.getClass().getFields()) {
                String f = fl.getName();
                if (!"topToTop".equals(f) && !"topToBottom".equals(f) && !"bottomToBottom".equals(f) && !"leftToLeft".equals(f) && !"startToStart".equals(f)
                    && !"endToEnd".equals(f) && !"rightToRight".equals(f) && !"horizontalBias".equals(f) && !"dimensionRatio".equals(f)) continue;
                try { Object o = fl.get(lp); if (o != null && !"-1".equals(String.valueOf(o)) && !"0.5".equals(String.valueOf(o))) b.append(' ').append(f).append('=').append(o); } catch (Exception e) {}
            }
        }
        android.util.Log.d("ViewDump", b.toString());
        if (v instanceof android.view.ViewGroup) { android.view.ViewGroup g = (android.view.ViewGroup) v; for (int i = 0; i < g.getChildCount(); i++) dump(g.getChildAt(i), depth + 1); }
    }
    private void performLayout() {
        // (a sub-window's first frame: attached now, before its first measure, as ViewRootImpl's first traversal does: add)
        if (mAttachPending) attach();
        int sw = screenW(), sh = screenH();
        if (mInsetsDirty || mFirst) {
            mInsetsDirty = false;
            mWindowInsets = computeInsets();
            mView.dispatchApplyWindowInsets(mWindowInsets);
            mLayoutRequested = true;
            /* The keyboard's animation starts once the window has its new insets and has been laid out with them: at this frame's end. */
            if (mImeAnimation != null && !mImeAnimation.started) {
                final ImeAnimation a = mImeAnimation;
                Choreographer.getMainThreadInstance().postCallback(Choreographer.CALLBACK_COMMIT, a::start, null);
            }
        }
        if (!mLayoutRequested && !mView.isLayoutRequested()) {
            mLaidRun = 0;
            mWatchAsks = false;
            updatePan();
            return;
        }
        if (++mLaidRun == LAID_RUN && sRunsSaid < 3) mWatchAsks = true;
        mLayoutRequested = false;
        mInLayout = true;
        try {
            int ws, hs;
            int lw = mLp.width, lh = mLp.height;
            int maxW = sw, maxH = sh;
            boolean resize = sImeBottom > 0 && mAdjust == WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE;
            /* A dialog resized for the keyboard is laid out in the space above it, as Android's window manager fits its frame there. */
            if (resize && floatingAppWindow()) maxH = Math.max(0, sh - sInsets[1] - Math.max(sInsets[3], sImeBottom));
            if (lw == ViewGroup.LayoutParams.MATCH_PARENT) ws = View.MeasureSpec.makeMeasureSpec(maxW, View.MeasureSpec.EXACTLY);
            else if (lw == ViewGroup.LayoutParams.WRAP_CONTENT) ws = View.MeasureSpec.makeMeasureSpec(maxW, View.MeasureSpec.AT_MOST);
            else ws = View.MeasureSpec.makeMeasureSpec(lw, View.MeasureSpec.EXACTLY);
            if (lh == ViewGroup.LayoutParams.MATCH_PARENT) hs = View.MeasureSpec.makeMeasureSpec(maxH, View.MeasureSpec.EXACTLY);
            else if (lh == ViewGroup.LayoutParams.WRAP_CONTENT) hs = View.MeasureSpec.makeMeasureSpec(maxH, View.MeasureSpec.AT_MOST);
            else hs = View.MeasureSpec.makeMeasureSpec(lh, View.MeasureSpec.EXACTLY);
            mView.measure(ws, hs);
            int w = mView.getMeasuredWidth(), h = mView.getMeasuredHeight();
            // where the window goes: gravity and offsets for windows that do not fill the screen (dialogs, popups, toasts)
            int g = mLp.gravity;
            Rect out = new Rect();
            if (g == 0 && (lw != ViewGroup.LayoutParams.MATCH_PARENT || lh != ViewGroup.LayoutParams.MATCH_PARENT)) g = Gravity.TOP | Gravity.LEFT;
            if (g == 0) out.set(0, 0, w, h);
            else {
                Rect area = new Rect(0, 0, sw, sh);
                /* (A dialog that is panned is placed as if there were no keyboard, and moved up afterwards: updatePan.) */
                int ime = floatingAppWindow() && !resize ? 0 : sImeBottom;
                if (mLp.type >= 1000 || (mLp.flags & WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS) == 0 && mLp.type != WindowManager.LayoutParams.TYPE_BASE_APPLICATION)
                    area.set(sInsets[0], sInsets[1], sw - sInsets[2], sh - Math.max(sInsets[3], ime));
                Gravity.apply(g, w, h, area, mLp.x, mLp.y, out);
                /*
                 * And kept on the screen, as Android's window manager keeps a window that may not leave it (WindowState's
                 * computeFrameLw, Gravity.applyDisplay): moved back inside, or cut to the screen where it is larger -- a popup
                 * shown at the screen's bottom right corner, say. PopupWindow's setClippingEnabled(false) is
                 * FLAG_LAYOUT_NO_LIMITS, which leaves it where it was put (a drop-down is put on the screen by PopupWindow).
                 * Sub-windows only (popups, panels): a dialog that fills the screen is measured at the screen's size and laid
                 * from the insets' top, and is left as it was.
                 */
                if ((mLp.flags & WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS) == 0
                    && mLp.type >= WindowManager.LayoutParams.FIRST_SUB_WINDOW && mLp.type <= WindowManager.LayoutParams.LAST_SUB_WINDOW) {
                    int ow = out.width(), oh = out.height();
                    Gravity.applyDisplay(g, area, out);
                    /* (Cut: laid out again at the size the screen leaves it, as Android's relayout gives the window its frame.) */
                    if (out.width() != ow || out.height() != oh) {
                        mView.measure(View.MeasureSpec.makeMeasureSpec(out.width(), View.MeasureSpec.EXACTLY),
                                      View.MeasureSpec.makeMeasureSpec(out.height(), View.MeasureSpec.EXACTLY));
                        w = out.width();
                        h = out.height();
                    }
                }
            }
            if (out.left != mX || out.top != mLaidY || w != mW || h != mH) {
                fullRedraw("a window moved or resized: " + windowName());
                if (sMovesSaid++ < 10)
                    android.util.Log.i("MeglerViews", "a window moved or resized: " + windowName() + " " + mW + "x" + mH + " at " + mX + "," + mLaidY + " to " + w
                                       + "x" + h + " at " + out.left + "," + out.top);
            }
            mX = out.left; mLaidY = out.top; mY = mLaidY - mPan; mW = w; mH = h;
            mView.layout(0, 0, w, h);
            layoutRequestedDuringLayout(ws, hs, w, h);
        } finally { mInLayout = false; mHandlingLayoutInLayoutRequest = false; }
        mObserver.dispatchOnGlobalLayout();
        updatePan();
        /* (On the phone, the flag trace-views: a file of that name in the data folder's flags.) */
        if (traceViewsRequested()) {
            long now = android.os.SystemClock.uptimeMillis();
            if (traceViews() && now - mLastDump > 3000) { mLastDump = now; dump(mView, 0); }
            if (!mDumpTimer) {                  /* and again every 4 s, laid out again or not: a window that never relayouts shows why */
                mDumpTimer = true;
                final Runnable[] again = new Runnable[1];
                again[0] = () -> {
                    if (mRemoved) return;
                    if (traceViews()) {
                        android.util.Log.d("ViewDump", "---- " + mView.getClass().getName() + " (timer; layout requested " + mView.isLayoutRequested() + "): " + windowState());
                        dump(mView, 0);
                        windowShot();
                        if (traceViews() && sRoots.indexOf(this) == 0) {
                            screenShot();
                            // Redraw to distinguish missed invalidations from incorrect drawing.
                            for (ViewRoot r : sRoots) r.mDirtyAll = true;
                            fullRedraw("trace-views: every window drawn again");
                            scheduleFrame();
                            mainHandler().postDelayed(ViewRoot::screenShot, 300);
                        }
                    }
                    mainHandler().postDelayed(again[0], 4000);
                };
                mainHandler().postDelayed(again[0], 4000);
            }
        }
        if (mFirst) {
            mFirst = false;
            if (mHasFocus) { mView.dispatchWindowFocusChanged(true); mObserver.meglerWindowFocus(true); }
            if (mView.findFocus() == null && mView instanceof ViewGroup) { /* the first focusable view takes focus when it asks; nothing forced */ }
        }
    }
    static boolean sharedMicrogOwnsInput(long channel, long generation) {
        boolean visible = false;
        for (ViewRoot r : sRoots) {
            if (r.mRemoved || r.mOwnerStopped || r.mView.getVisibility() != View.VISIBLE) continue;
            visible = true;
            if (!SharedMicrogWorker.frameOwnedBy(activityOf(r.mView.getContext()), channel, generation))
                return false;
        }
        View focus = InputMethods.focused();
        return visible && SharedMicrogWorker.frameOwnedBy(AppRunner.top(), channel, generation) &&
            (focus == null ||
            SharedMicrogWorker.frameOwnedBy(activityOf(focus.getContext()), channel, generation));
    }

    private static void drawAll(ArrayList<ViewRoot> roots) {
        if (SharedMicrogWorker.isActive()) {
            long channel = SharedMicrogWorker.frameChannel();
            long generation = channel != 0 ? SharedMicrogWorker.frameGeneration(channel) : 0;
            boolean visible = false, owned = channel != 0 && generation != 0;
            for (ViewRoot r : roots) {
                if (r.mRemoved || r.mOwnerStopped || r.mView.getVisibility() != View.VISIBLE) continue;
                visible = true;
                if (!SharedMicrogWorker.frameOwnedBy(activityOf(r.mView.getContext()), channel, generation))
                    owned = false;
            }
            if (!owned || !visible) {
                if (visible && channel != 0 && !sSharedFrameRejected) {
                    android.util.Log.w("ViewRoot", "Shared microG frame suppressed: window ownership is unavailable");
                    sSharedFrameRejected = true;
                }
                SharedMicrogWorker.suppressFrames();
                sSharedFrameChannel = sSharedFrameGeneration = 0;
                fullRedraw("shared microG frame ownership changed");
                return;
            }
            Gfx.frameWait();
            if (!SharedMicrogWorker.permitFrame(channel, generation)) {
                sSharedFrameChannel = sSharedFrameGeneration = 0;
                fullRedraw("shared microG frame ownership changed");
                return;
            }
            sSharedFrameRejected = false;
            if (sSharedFrameChannel != channel || sSharedFrameGeneration != generation) {
                fullRedraw("shared microG frame ownership changed");
                sSharedFrameChannel = channel;
                sSharedFrameGeneration = generation;
            }
        }
        int sw = screenW(), sh = screenH();
        boolean whole = sFullRedraw;
        if (sScreen == null || sScreen.getWidth() != sw || sScreen.getHeight() != sh) {
            // (Not while the render thread draws the frame before onto the old one.)
            Gfx.frameWait();
            if (sCanvas != null) sCanvas.meglerRelease();
            sScreen = Bitmap.meglerCreateScreenBacking(sw, sh);
            sCanvas = new Canvas(sScreen);
            whole = true;
        }
        // A scene frame is a complete ordered command stream, not a retained pixel surface.
        if (sScreen.meglerIsSceneOnly()) whole = true;
        if (sFrame == null) sFrame = new ScreenCanvas();
        // What the windows asked for, on the screen
        Rect part = sPart;
        part.setEmpty();
        for (ViewRoot r : roots) {
            if (r.mRemoved || r.mOwnerStopped) continue;
            if (r.mDirtyAll) whole = true;
            else if (!r.mDirty.isEmpty()) { sScratch.set(r.mDirty); sScratch.offset(r.mX, r.mY); part.union(sScratch); }
        }
        for (ViewRoot r : roots) { r.mDirty.setEmpty(); r.mDirtyAll = false; }
        // The views' display lists that went invalid under valid ones, recorded again before anything is drawn (View, overlaid).
        // A view whose drawing throws is left as far as it got, as when the window is drawn (drawWindows): Telegram's chat
        // list cell throws in its onDraw on every frame here, and the app ended on it once its lists were recorded before
        // the frame (package 544), where it had gone on before.
        for (ViewRoot r : roots) {
            r.updateWindowLists();
        }
        if (sFullRedraw) noteDirtier(sFullWhy != null ? sFullWhy : "windows added, removed, moved or resized", Float.MAX_VALUE);
        sFullWhy = null;
        sFullRedraw = false;
        // The frame is recorded (sFrame), and the render thread draws it onto the screen and shows it (Gfx.frame) while this
        // thread goes on: the views' lists are drawn there by reference, as Android's RenderThread draws them.
        if (!whole) {
            sRedrawn = 0;
            boolean nodes = meglerNodeDamage();
            if (!sPresentedAny || (!nodes && !part.intersect(0, 0, sw, sh))) {
                countDirtier(0, sw * sh);
                return;      /* nothing visible changed: the screen is as it was */
            }
            sFrame.meglerFrame(sw, sh);
            if (nodes) {
                // Every window recorded whole, by reference to its views' lists, and walked node by node once the nodes have
                // this frame's properties (Gfx.damage): what changed in them is drawn again with what the views asked for.
                drawWindows(sFrame, roots, sw, sh);
                handOver();
                if (Gfx.damage(sFrame.meglerNative(), sw, sh, sDamage, true)) part.union(sDamage[0], sDamage[1], sDamage[2], sDamage[3]);
            } else {
                // (As before the walk: drawn through the part, so that View.drawFromParent skips what lies outside it.)
                int save = sFrame.save();
                sFrame.clipRect(part);
                sDrawingPart = true;
                try { drawWindows(sFrame, roots, sw, sh); } finally { sDrawingPart = false; sFrame.restoreToCount(save); }
                handOver();
            }
            if (!part.intersect(0, 0, sw, sh)) {
                countDirtier(0, sw * sh);
                Gfx.dlFree(Gfx.cvEndRecord(sFrame.meglerNative()));      /* nothing visible changed after all: the frame is let go */
                return;
            }
            countDirtier(part.width() * part.height(), sw * sh);
            // (The render thread clips the frame to the part and clears it there before drawing it: Gfx.frame.)
            sRedrawn = part.width() * part.height();
            if (sCheck == 0) sCheck = Native.checkPartial() ? 1 : -1;
            if (sCheck > 0) android.util.Log.d("ViewRoot", "drawn in part " + part.left + "," + part.top + "-" + part.right + "," + part.bottom);
            activityFrame(true);
            Gfx.frame(sCanvas.meglerNative(), sScreen.meglerNative(), sFrame.meglerNative(), part.left, part.top, part.right, part.bottom);
            if (sCheck > 0) { Gfx.frameWait(); checkPart(roots, sw, sh, part); }
            return;
        }
        countDirtier(sw * sh, sw * sh);
        sFrame.meglerFrame(sw, sh);
        sFrame.drawColor(0, PorterDuff.Mode.CLEAR);
        // a window drawn counts even when it drew nothing (the screen must lose a closed dialog)
        boolean any = drawWindows(sFrame, roots, sw, sh);
        sRedrawn = any ? sw * sh : 0;
        // With no window drawn the screen is cleared all the same (drawn, not shown): a frame drawn in part later keeps the rest.
        handOver();
        boolean sceneOnly = sScreen.meglerIsSceneOnly();
        // (Where every node is, noted for the frames drawn in part after this one. A scene frame is always drawn whole and its
        // render pass does not cull by the walk's boxes, so the walk -- text bounds measured on this thread -- is skipped there:
        // Bandcamp spent 60-85 ms of a frame in it.)
        if (!sceneOnly && meglerNodeDamage()) Gfx.damage(sFrame.meglerNative(), sw, sh, sDamage, false);
        activityFrame(any);
        Gfx.frame(sCanvas.meglerNative(), sScreen.meglerNative(), sFrame.meglerNative(),
                  0, 0, any || sceneOnly ? 0 : -1, 0);
        if (!any && sPresentedAny && !sceneOnly) Gfx.present(0);
        sPresentedAny = any;
    }
    private static final class BackScene {
        final android.app.Activity activity;
        final long token;
        BackScene(android.app.Activity activity, long token) { this.activity = activity; this.token = token; }
    }
    private static final ArrayList<BackScene> sBackScenes = new ArrayList<>();
    private static long sBackSceneToken;
    private static long addBackScene(android.app.Activity activity) {
        long token = ++sBackSceneToken;
        if (token == 0) token = ++sBackSceneToken;
        sBackScenes.add(new BackScene(activity, token));
        return token;
    }
    private static void resetBackScenes(android.app.Activity activity) {
        sBackScenes.clear();
        if (activity != null) addBackScene(activity);
    }
    private static void activityFrame(boolean shown) {
        sFrameRevision++;
        android.app.Activity next = shown ? AppRunner.top() : null;
        if (next != sFrameActivity || sActivityFrameGeneration == 0) {
            // Finish the previous frame before changing its presentation generation.
            Gfx.frameWait();
            int transition = 0;
            int target = -1;
            if (next != null && sFrameActivity != null) {
                for (int i = sBackScenes.size() - 1; i >= 0; --i) {
                    if (sBackScenes.get(i).activity == next) { target = i; break; }
                }
                if (target >= 0 && target < sBackScenes.size() - 1) {
                    transition = target + 1 - sBackScenes.size();
                    while (sBackScenes.size() > target + 1) sBackScenes.remove(sBackScenes.size() - 1);
                } else if (target < 0 && AppRunner.isAbove(next, sFrameActivity)) {
                    transition = 1;
                    addBackScene(next);
                } else resetBackScenes(next);
            } else resetBackScenes(next);
            sActivityFrameGeneration = sActivityFrameGeneration == Integer.MAX_VALUE ? 1 : sActivityFrameGeneration + 1;
            Native.activityFrameStep(sActivityFrameGeneration, transition);
            sFrameActivity = next;
        }
        ComposeNavigation.beforeFrame(next);
    }
    public static final class FragmentFrame {
        private final android.app.Activity activity;
        private final int generation;
        private final long revision;
        private FragmentFrame(android.app.Activity owner) {
            activity = owner;
            generation = sActivityFrameGeneration;
            revision = sFrameRevision;
        }
    }
    public static FragmentFrame beforeFragmentNavigation(android.app.Activity activity) {
        if (activity == null || activity != sFrameActivity || activity != AppRunner.top() || !sPresentedAny) return null;
        Gfx.frameWait();
        return new FragmentFrame(activity);
    }
    public static long afterFragmentNavigation(android.app.Activity activity, FragmentFrame before, boolean forward) {
        if (activity == null || activity != sFrameActivity || activity != AppRunner.top()) return 0;
        Gfx.frameWait();
        // Only a committed view change with no intervening frame can name the still-presented old screen.
        boolean capture = forward && sPresentedAny && before != null && before.activity == activity &&
            before.generation == sActivityFrameGeneration && before.revision == sFrameRevision;
        long token = 0;
        int transition = 0;
        if (forward && !sBackScenes.isEmpty() &&
                sBackScenes.get(sBackScenes.size() - 1).activity == activity) {
            token = addBackScene(activity);
            transition = capture ? 1 : 2;
        } else resetBackScenes(activity);
        sActivityFrameGeneration = sActivityFrameGeneration == Integer.MAX_VALUE ? 1 : sActivityFrameGeneration + 1;
        Native.activityFrameStep(sActivityFrameGeneration, transition);
        return token;
    }
    public static void afterFragmentPop(android.app.Activity activity, long token) {
        if (activity == null || activity != sFrameActivity || activity != AppRunner.top()) return;
        Gfx.frameWait();
        int transition = 0;
        if (token != 0 && sBackScenes.size() > 1 &&
                sBackScenes.get(sBackScenes.size() - 1).token == token) {
            sBackScenes.remove(sBackScenes.size() - 1);
            transition = -1;
        } else resetBackScenes(activity);
        sActivityFrameGeneration = sActivityFrameGeneration == Integer.MAX_VALUE ? 1 : sActivityFrameGeneration + 1;
        Native.activityFrameStep(sActivityFrameGeneration, transition);
    }
    /* The canvas each frame is recorded on, for the render thread. */
    private static ScreenCanvas sFrame;
    private static final int[] sDamage = new int[4];
    private static int sNodeDamage = -1;
    /**
     * Whether the frame walk finds what the views' nodes changed (megler.Gfx.damage; View.meglerDefer): with the views' lists
     * (no-view-lists turns them off), unless the flag no-node-damage turns it off.
     */
    public static boolean meglerNodeDamage() {
        if (sNodeDamage < 0) sNodeDamage = View.meglerViewLists() && !Native.flag("no-node-damage") ? 1 : 0;
        return sNodeDamage > 0;
    }
    /* Scene frames retain their own nodes and bitmap generations. */
    private static void handOver() {
        if (sScreen == null || !sScreen.meglerIsSceneOnly()) Gfx.frameWait();
        android.graphics.RenderNode.meglerSyncAll();
    }
    /** For the tests (Native.checkPartial): 1 a frame drawn in part is checked against the same frame drawn whole, -1 not, 0 not asked yet. */
    private static int sCheck;
    private static Bitmap sWhole;
    private static Canvas sWholeCanvas;
    private static final int[] sBox = new int[8];
    /**
     * The screen drawn whole into a bitmap of its own and compared, outside the part, with the screen drawn in part: a difference
     * there is what the dirty region missed. (Inside the part both are drawn, and differ only where drawing depends on the time;
     * so does a focused text field's cursor, whose field is left out too.)
     */
    private static void checkPart(ArrayList<ViewRoot> roots, int sw, int sh, Rect part) {
        if (sWhole == null || sWhole.getWidth() != sw || sWhole.getHeight() != sh) {
            if (sWholeCanvas != null) sWholeCanvas.meglerRelease();
            sWhole = Bitmap.createBitmap(sw, sh, Bitmap.Config.ARGB_8888);
            sWholeCanvas = new ScreenCanvas(sWhole);
        }
        sWhole.eraseColor(0);
        drawWindows(sWholeCanvas, roots, sw, sh);
        sBox[0] = part.left; sBox[1] = part.top; sBox[2] = part.right; sBox[3] = part.bottom;
        sBox[4] = sBox[5] = sBox[6] = sBox[7] = 0;
        // A focused text field blinks its cursor by the clock, on a timer of its own: drawn again now it can be in the other phase
        for (ViewRoot r : roots) {
            View f = r.mRemoved ? null : r.mFocused;
            if (!(f instanceof android.widget.TextView) || !f.isShown()) continue;
            int[] at = new int[2];
            f.getLocationOnScreen(at);
            sBox[4] = at[0]; sBox[5] = at[1]; sBox[6] = at[0] + f.getWidth(); sBox[7] = at[1] + f.getHeight();
        }
        int n = Gfx.bmDiffer(sScreen.meglerNative(), sWhole.meglerNative(), sBox);
        if (n != 0) android.util.Log.w("ViewRoot", "a frame drawn in part missed " + n + " pixels, in " + sBox[0] + "," + sBox[1] + "-" + sBox[2] + "," + sBox[3]
                + " (the part drawn was " + part.toShortString() + ")");
    }
    /**
     * The screen's canvas. While a window's views draw on it, its width and height are the window's, and each view's own while
     * that view draws (View.drawFromParent): on Android a view draws into a display list of its own size, and an onDraw that
     * reads canvas.getWidth() means the view's width. Anything else of the canvas is the screen's, as before.
     *
     * The one that records the window's frames is hardware accelerated, as a window's canvas is on Android, while the views
     * draw through lists of their own: a window's root view draws on it, and so does a child of the root that has no list of
     * its own. A WebView whose page is drawn on the graphics processor is such a child where an app puts it straight into a
     * window of its own (King's popups: a WebView in the root of a panel window, PopupDialog$PopupDecorView), and it was
     * drawn in software there, where nothing else on the screen is. Chromium's software draw cannot take a page's view
     * transition (its own frame sink manager has no shared images: ProcessCompositorFrameTransitionDirective called
     * GetSharedImageInterface through a null provider), and Candy Crush Saga ended at its popup's first one. As
     * RecordingCanvas, it says it is not while a view without a list that is not drawn on the graphics processor (a
     * SurfaceView, a TextureView, a WebView drawn in software) draws into it (meglerSoftware). A screen canvas over a bitmap
     * (checkPart's) never is.
     */
    public static final class ScreenCanvas extends Canvas {
        private int mViewW = -1, mViewH = -1, mScreenW = -1, mScreenH = -1;
        private boolean mFrames, mSoftware;

        ScreenCanvas(Bitmap b) { super(b); }
        /* One that records the window's frames (drawAll), of the screen's size. */
        ScreenCanvas() { super(); }

        /** A frame of the screen's size recorded from now on (megler.Gfx.frame hands it over). */
        void meglerFrame(int w, int h) {
            meglerRecordFrame(w, h);
            mScreenW = w;
            mScreenH = h;
            mFrames = true;
        }

        @Override public boolean isHardwareAccelerated() { return mFrames && !mSoftware && View.meglerViewLists(); }

        /** Whether the canvas says it is not hardware accelerated from now on; what it said before (RecordingCanvas's). */
        public boolean meglerSoftware(boolean on) {
            boolean was = mSoftware;
            mSoftware = on;
            return was;
        }

        @Override public int getWidth() { return mViewW >= 0 ? mViewW : mScreenW >= 0 ? mScreenW : super.getWidth(); }
        @Override public int getHeight() { return mViewH >= 0 ? mViewH : mScreenH >= 0 ? mScreenH : super.getHeight(); }

        /** The size said from now on; what was said before, for meglerViewSizeBack. */
        public long meglerViewSize(int w, int h) {
            long was = ((long) mViewW << 32) | (mViewH & 0xFFFFFFFFL);
            mViewW = w;
            mViewH = h;
            return was;
        }

        public void meglerViewSizeBack(long was) {
            mViewW = (int) (was >> 32);
            mViewH = (int) was;
        }
    }

    private void updateWindowLists() {
        if (mRemoved || mOwnerStopped || mNativeMenu || mView.getAlpha() <= 0.002f) return;
        try {
            mView.meglerUpdateLists();
        } catch (RuntimeException e) {
            android.util.Log.e("ViewRoot", "recording the window's display lists threw", e);
        }
    }

    /** Every window, bottom first, into a canvas of the screen as it is clipped; whether any was drawn. */
    private static boolean drawWindows(Canvas c, ArrayList<ViewRoot> roots, int sw, int sh) {
        Paint dim = null;
        boolean drew = false;
        for (ViewRoot r : roots) {
            if (r.mRemoved || r.mOwnerStopped || r.mNativeMenu || r.mView.getVisibility() != View.VISIBLE) continue;
            if ((r.mLp.flags & WindowManager.LayoutParams.FLAG_DIM_BEHIND) != 0 && r.mLp.dimAmount > 0) {
                if (dim == null) dim = new Paint();
                dim.setColor(Color.argb(Math.round(Math.min(1, r.mLp.dimAmount) * 0.6f * 255), 0, 0, 0));
                c.drawRect(0, 0, sw, sh, dim);
                drew = true;
            }
            if (r.mView.getAlpha() <= 0.002f) continue;
            int save = c.save();
            c.translate(r.mX, r.mY);
            c.clipRect(0, 0, r.mW, r.mH);
            if (r.mLp.alpha < 1f) c.saveLayerAlpha(0, 0, r.mW, r.mH, Math.round(r.mLp.alpha * 255));
            drew = true;
            ScreenCanvas screen = c instanceof ScreenCanvas ? (ScreenCanvas) c : null;
            long was = screen != null ? screen.meglerViewSize(r.mW, r.mH) : 0;
            try {
                if (!NativeTextOverlay.hidesText(r.mView)) r.mView.draw(c);
            } catch (RuntimeException e) {
                android.util.Log.e("ViewRoot", "drawing the window threw", e);
            } finally {
                if (screen != null) screen.meglerViewSizeBack(was);
            }
            c.restoreToCount(save);
        }
        // Developer options' Show taps (megler.PhoneSettings): the fingers on the screen, over every window, as Android's
        // input manager draws them
        if (drew && PhoneSettings.showTouches()) drawTouches(c);
        // and Pointer location's paths and numbers, as Android's PointerLocationView draws them
        if (drew && PhoneSettings.pointerLocation()) drawPointerLocation(c, sw, sh);
        return drew;
    }
    private static Paint sTouchFill, sTouchRing;
    private static final float[] sTouches = new float[32];
    private static void drawTouches(Canvas c) {
        int n = AppRunner.touchesNow(sTouches);
        if (n == 0) return;
        float r = 18 * Native.density();
        if (sTouchFill == null) {
            sTouchFill = new Paint(Paint.ANTI_ALIAS_FLAG);
            sTouchFill.setColor(0x80FFFFFF);
            sTouchRing = new Paint(Paint.ANTI_ALIAS_FLAG);
            sTouchRing.setStyle(Paint.Style.STROKE);
            sTouchRing.setColor(0xA0606060);
        }
        sTouchRing.setStrokeWidth(Math.max(1f, Native.density()));
        for (int i = 0; i < n; i++) {
            c.drawCircle(sTouches[2 * i], sTouches[2 * i + 1], r, sTouchFill);
            c.drawCircle(sTouches[2 * i], sTouches[2 * i + 1], r, sTouchRing);
        }
    }
    /** The fingers moved, came or went while Show taps is on: the next frame drawn whole (they lie over every window). */
    static void touchesChanged() {
        fullRedraw("Show taps");
        scheduleFrame();
    }

    /*
     * Developer options' Pointer location: each finger's path since the gesture began (a new gesture, the first finger down
     * again, starts them anew), the lines across the screen through each finger that is down, and a bar of numbers at the
     * top -- fingers down of the most, the first finger's X and Y, its velocity in pixels a millisecond, its pressure and
     * size -- as Android's PointerLocationView shows them.
     */
    private static final Object TRACE = new Object();
    private static final int TRACE_FINGERS = 10, TRACE_POINTS = 4096;
    private static final int[] sTraceIds = new int[TRACE_FINGERS], sTraceLen = new int[TRACE_FINGERS];
    private static final float[][] sTrace = new float[TRACE_FINGERS][];
    private static final boolean[] sTraceDown = new boolean[TRACE_FINGERS];
    private static int sTraces, sTraceMost;
    private static float sTraceVx, sTraceVy;
    private static long sTraceTime;
    private static Paint sTracePath, sTraceTarget, sTraceBar, sTraceText;

    /** A finger came down (phase 0), moved (1), went up (2) or was cancelled (3) while Pointer location is on (AppRunner.touch). */
    static void pointerTrace(int phase, int id, float x, float y, long now) {
        synchronized (TRACE) {
            int i = -1, down = 0;
            for (int k = 0; k < sTraces; k++) {
                if (sTraceIds[k] == id) i = k;
                if (sTraceDown[k]) down++;
            }
            if (phase == 0) {
                if (down == 0) { sTraces = 0; sTraceMost = 0; i = -1; sTraceVx = sTraceVy = 0; }
                if (i < 0) {
                    if (sTraces == TRACE_FINGERS) return;
                    i = sTraces++;
                    sTraceIds[i] = id;
                    sTraceLen[i] = 0;
                    if (sTrace[i] == null) sTrace[i] = new float[256];
                }
                sTraceDown[i] = true;
                sTraceMost = Math.max(sTraceMost, down + 1);
            } else if (i < 0) {
                return;
            }
            int n = sTraceLen[i];
            if (i == 0 && n >= 2 && now > sTraceTime) {
                sTraceVx = (x - sTrace[0][n - 2]) / (now - sTraceTime);
                sTraceVy = (y - sTrace[0][n - 1]) / (now - sTraceTime);
            }
            if (i == 0) sTraceTime = now;
            if (n + 2 > sTrace[i].length && sTrace[i].length < 2 * TRACE_POINTS) sTrace[i] = java.util.Arrays.copyOf(sTrace[i], sTrace[i].length * 2);
            if (n + 2 <= sTrace[i].length) {
                sTrace[i][n] = x;
                sTrace[i][n + 1] = y;
                sTraceLen[i] = n + 2;
            }
            if (phase >= 2) sTraceDown[i] = false;
        }
        fullRedraw("Pointer location");
        scheduleFrame();
    }

    private static void drawPointerLocation(Canvas c, int sw, int sh) {
        float d = Native.density();
        if (sTracePath == null) {
            sTracePath = new Paint(Paint.ANTI_ALIAS_FLAG);
            sTracePath.setColor(0xFF0060FF);
            sTraceTarget = new Paint();
            sTraceTarget.setColor(0xFF0000C0);
            sTraceBar = new Paint();
            sTraceBar.setColor(0x80FFFFFF);
            sTraceText = new Paint(Paint.ANTI_ALIAS_FLAG);
            sTraceText.setColor(0xFF000000);
        }
        sTracePath.setStrokeWidth(Math.max(1f, d));
        sTraceText.setTextSize(10 * d);
        String[] cells;
        synchronized (TRACE) {
            int down = 0;
            for (int k = 0; k < sTraces; k++) {
                float[] t = sTrace[k];
                int n = sTraceLen[k];
                for (int j = 2; j + 1 < n; j += 2) c.drawLine(t[j - 2], t[j - 1], t[j], t[j + 1], sTracePath);
                if (sTraceDown[k] && n >= 2) {
                    down++;
                    c.drawLine(0, t[n - 1], sw, t[n - 1], sTraceTarget);
                    c.drawLine(t[n - 2], 0, t[n - 2], sh, sTraceTarget);
                }
            }
            boolean first = sTraces > 0 && sTraceLen[0] >= 2;
            float x = first ? sTrace[0][sTraceLen[0] - 2] : 0, y = first ? sTrace[0][sTraceLen[0] - 1] : 0;
            cells = new String[] { "P: " + down + " / " + sTraceMost, first ? "X: " + String.format(java.util.Locale.ROOT, "%.1f", x) : "X: ",
                first ? "Y: " + String.format(java.util.Locale.ROOT, "%.1f", y) : "Y: ", String.format(java.util.Locale.ROOT, "Xv: %.3f", sTraceVx),
                String.format(java.util.Locale.ROOT, "Yv: %.3f", sTraceVy), first ? "Prs: 1.00" : "Prs: ", first ? "Size: 0.00" : "Size: " };
        }
        Paint.FontMetrics m = sTraceText.getFontMetrics();
        float h = m.descent - m.ascent + 2 * d, w = sw / (float) cells.length;
        for (int k = 0; k < cells.length; k++) {
            c.drawRect(k * w, 0, (k + 1) * w - d, h, sTraceBar);
            c.drawText(cells[k], k * w + d, d - m.ascent, sTraceText);
        }
    }

    /** Every window drawn again whole and every view recorded again (Developer options changed how views are drawn). */
    static void redrawEverything(String why) {
        for (ViewRoot r : new ArrayList<>(sRoots)) if (!r.mRemoved) invalidateTree(r.mView);
        fullRedraw(why);
        scheduleFrame();
    }
    private static void invalidateTree(View v) {
        if (v == null) return;
        v.invalidate();
        if (v instanceof android.view.ViewGroup) {
            android.view.ViewGroup g = (android.view.ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) invalidateTree(g.getChildAt(i));
        }
    }

    // ---- input
    /** A touch in screen coordinates, to the window it is for. */
    public static boolean dispatchTouch(MotionEvent e) {
        int am = e.getActionMasked();
        if (am == MotionEvent.ACTION_DOWN) clearHover();
        HeldTouch.update(e);
        if (am == MotionEvent.ACTION_DOWN || sTouchTarget == null || sTouchTarget.mRemoved) {
            sTouchTarget = null;
            float x = e.getRawX(), y = e.getRawY();
            for (int i = sRoots.size() - 1; i >= 0; i--) {
                ViewRoot r = sRoots.get(i);
                if (r.mOwnerStopped || r.mNativeMenu || r.mView.getVisibility() != View.VISIBLE || (r.mLp.flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) != 0) continue;
                boolean inside = x >= r.mX && y >= r.mY && x < r.mX + r.mW && y < r.mY + r.mH;
                /* As Android's (WindowManager.LayoutParams.isModal): a window that takes no focus is not modal either, whatever
                   FLAG_NOT_TOUCH_MODAL says -- touches outside it go to the windows under it. */
                boolean modal = (r.mLp.flags & (WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL | WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)) == 0;
                if (inside || modal) {
                    if (!inside && (r.mLp.flags & WindowManager.LayoutParams.FLAG_WATCH_OUTSIDE_TOUCH) != 0) {
                        MotionEvent o = MotionEvent.obtain(e); o.setAction(MotionEvent.ACTION_OUTSIDE); o.offsetLocation(-r.mX, -r.mY);
                        r.mView.dispatchTouchEvent(o);
                    }
                    sTouchTarget = r;
                    break;
                }
                if ((r.mLp.flags & WindowManager.LayoutParams.FLAG_WATCH_OUTSIDE_TOUCH) != 0 && am == MotionEvent.ACTION_DOWN) {
                    MotionEvent o = MotionEvent.obtain(e); o.setAction(MotionEvent.ACTION_OUTSIDE); o.offsetLocation(-r.mX, -r.mY);
                    r.mView.dispatchTouchEvent(o);
                }
            }
            if (am != MotionEvent.ACTION_DOWN && sTouchTarget == null) return false;
        }
        ViewRoot r = sTouchTarget;
        if (r == null) return false;
        MotionEvent l = MotionEvent.obtain(e);
        l.offsetLocation(-r.mX, -r.mY);
        boolean h = r.mView.dispatchTouchEvent(l);
        if (touchLog() && am != MotionEvent.ACTION_MOVE)
            android.util.Log.d("Touch", MotionEvent.actionToString(am) + " " + l.getX() + "," + l.getY() + " -> window " + r.mView.getClass().getName() + " at " + r.mX + "," + r.mY + " " + r.mW + "x" + r.mH + ": " + (h ? "handled" : "not handled") + ", under it " + deepest(r.mView, l.getX(), l.getY()));
        if (am == MotionEvent.ACTION_UP || am == MotionEvent.ACTION_CANCEL) sTouchTarget = null;
        return h;
    }
    public static boolean dispatchKey(KeyEvent e) {
        for (int i = sRoots.size() - 1; i >= 0; i--) {
            ViewRoot r = sRoots.get(i);
            if (!r.focusable() || r.mOwnerStopped || r.mView.getVisibility() != View.VISIBLE) continue;
            if (r.mView.dispatchKeyEventPreIme(e)) return true;
            return r.mView.dispatchKeyEvent(e);
        }
        return false;
    }
    private boolean acceptsGeneric() {
        return !mRemoved && !mOwnerStopped && !mNativeMenu && mView.getVisibility() == View.VISIBLE;
    }

    private static ViewRoot pointerRoot(float x, float y, boolean hover) {
        for (int i = sRoots.size() - 1; i >= 0; i--) {
            ViewRoot r = sRoots.get(i);
            if (!r.acceptsGeneric() || (r.mLp.flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) != 0) continue;
            if (x >= r.mX && y >= r.mY && x < r.mX + r.mW && y < r.mY + r.mH) return r;
            boolean modal = (r.mLp.flags & (WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL | WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE)) == 0;
            if (modal) return hover ? null : r;
        }
        return null;
    }

    private boolean dispatchPointer(MotionEvent e, int action) {
        MotionEvent local = MotionEvent.obtain(e);
        local.offsetLocation(-mX, -mY);
        local.setAction(action);
        return mView.dispatchGenericMotionEvent(local);
    }

    private static boolean endHover(MotionEvent e) {
        ViewRoot previous = sHoverTarget;
        sHoverTarget = null;
        sLastHover = null;
        return previous != null && previous.dispatchPointer(e, MotionEvent.ACTION_HOVER_EXIT);
    }

    private static void clearHover() {
        if (sLastHover != null) endHover(sLastHover);
    }

    private static boolean dispatchHover(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_HOVER_EXIT) return endHover(e);
        if (sHostHidden) return false;
        ViewRoot next = pointerRoot(e.getRawX(), e.getRawY(), true);
        boolean handled = false;
        if (next != sHoverTarget) {
            endHover(e);
            // An exit listener may close or open a window.
            next = pointerRoot(e.getRawX(), e.getRawY(), true);
            if (next == null) return false;
            sHoverTarget = next;
            sLastHover = MotionEvent.obtain(e);
            handled = next.dispatchPointer(e, MotionEvent.ACTION_HOVER_ENTER);
        }
        if (next != null && sHoverTarget == next && action == MotionEvent.ACTION_HOVER_MOVE) {
            sLastHover = MotionEvent.obtain(e);
            handled |= next.dispatchPointer(e, action);
        }
        if (handled && !sReportedHover) {
            sReportedHover = true;
            android.util.Log.i("Megler", "ACL input: a guest view handled mouse hover");
        }
        return handled;
    }

    public static boolean dispatchGeneric(MotionEvent e) {
        int action = e.getActionMasked();
        if (e.isFromSource(android.view.InputDevice.SOURCE_CLASS_POINTER)) {
            if (action == MotionEvent.ACTION_HOVER_ENTER || action == MotionEvent.ACTION_HOVER_MOVE ||
                    action == MotionEvent.ACTION_HOVER_EXIT) return dispatchHover(e);
            ViewRoot r = pointerRoot(e.getRawX(), e.getRawY(), false);
            return r != null && r.dispatchPointer(e, action);
        }
        for (int i = sRoots.size() - 1; i >= 0; i--) {
            ViewRoot r = sRoots.get(i);
            if (r.acceptsGeneric() && r.focusable()) return r.mView.dispatchGenericMotionEvent(e);
        }
        return false;
    }
    static android.app.Activity activityOf(android.content.Context c) {
        while (c instanceof android.content.ContextWrapper) {
            if (c instanceof android.app.Activity) return (android.app.Activity) c;
            c = ((android.content.ContextWrapper) c).getBaseContext();
        }
        return null;
    }
    /* Each touch's window and where in it (not the moves): the tests' TL_TOUCH_LOG, or the flag trace-input, whose lines from the core
       say what the shell gave and what an app's native code took from its input queue (ndk/mg_ndk.c). */
    private static int sTouchLog = -1;
    private static boolean touchLog() {
        if (sTouchLog < 0) sTouchLog = System.getenv("TL_TOUCH_LOG") != null || Native.flag("trace-input") ? 1 : 0;
        return sTouchLog > 0;
    }
    private static String deepest(View v, float x, float y) {
        String path = v.getClass().getSimpleName();
        while (v instanceof android.view.ViewGroup) {
            android.view.ViewGroup g = (android.view.ViewGroup) v;
            View hit = null;
            for (int i = g.getChildCount() - 1; i >= 0; i--) {
                View c = g.getChildAt(i);
                if (c.getVisibility() != View.VISIBLE) continue;
                float cx = x + g.getScrollX() - c.getLeft(), cy = y + g.getScrollY() - c.getTop();
                if (cx >= 0 && cy >= 0 && cx < c.getWidth() && cy < c.getHeight()) { hit = c; x = cx; y = cy; break; }
            }
            if (hit == null) break;
            v = hit;
            path += " > " + v.getClass().getSimpleName() + (v.isClickable() ? "*" : "");
        }
        return path;
    }

    /** The window touches go to: the top one that takes them (a toast does not). */
    public static ViewRoot topTouchable() {
        for (int i = sRoots.size() - 1; i >= 0; i--) if ((sRoots.get(i).mLp.flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0 && !sRoots.get(i).mOwnerStopped) return sRoots.get(i);
        return null;
    }
    public static ViewRoot top() { return sRoots.isEmpty() ? null : sRoots.get(sRoots.size() - 1); }
    /** The focused view of the window keys go to (dispatchKey's), or null: what megler.InputMethods names in the log. */
    public static View keyFocus() {
        for (int i = sRoots.size() - 1; i >= 0; i--) {
            ViewRoot r = sRoots.get(i);
            if (r.focusable() && !r.mOwnerStopped && r.mView.getVisibility() == View.VISIBLE) return r.mFocused;
        }
        return null;
    }

    // ---- ViewParent (the root of a window has no parent view)
    public boolean isLayoutRequested() { return mLayoutRequested; }
    public void requestTransparentRegion(View child) {}
    public void invalidateChild(View child, Rect r) { scheduleFrame(); }
    public ViewParent invalidateChildInParent(int[] loc, Rect r) { scheduleFrame(); return null; }
    public ViewParent getParent() { return null; }
    public void requestChildFocus(View child, View focused) { setFocused(focused); }
    public void recomputeViewAttributes(View child) {}
    public void clearChildFocus(View child) { setFocused(null); }
    public boolean getChildVisibleRect(View child, Rect r, Point offset) { return r.intersect(0, 0, mW, mH); }
    public View focusSearch(View v, int dir) {
        ArrayList<View> all = new ArrayList<>();
        mView.addFocusables(all, dir);
        if (all.isEmpty()) return null;
        int i = all.indexOf(v);
        if (dir == View.FOCUS_FORWARD || dir == View.FOCUS_DOWN || dir == View.FOCUS_RIGHT) return i + 1 < all.size() ? all.get(i + 1) : null;
        return i > 0 ? all.get(i - 1) : null;
    }
    public void bringChildToFront(View child) {}
    public void focusableViewAvailable(View v) {}
    public boolean showContextMenuForChild(View original) {
        if (mContextMenu == null) mContextMenu = new ContextMenuController(mView.getContext(), UiActions.ownerOf(mView.getContext()));
        return mContextMenu.show(original);
    }
    public boolean showContextMenuForChild(View original, float x, float y) {
        if (mContextMenu == null) mContextMenu = new ContextMenuController(mView.getContext(), UiActions.ownerOf(mView.getContext()));
        return mContextMenu.show(original, x, y);
    }
    public void createContextMenu(ContextMenu menu) {}
    public ActionMode startActionModeForChild(View original, ActionMode.Callback cb) { return null; }
    public void childDrawableStateChanged(View child) {}
    public void requestDisallowInterceptTouchEvent(boolean d) {}
    public boolean requestChildRectangleOnScreen(View child, Rect r, boolean immediate) { return false; }
    public boolean requestSendAccessibilityEvent(View child, android.view.accessibility.AccessibilityEvent e) { return false; }
    public void childHasTransientStateChanged(View child, boolean has) {}
    public void requestFitSystemWindows() { requestApplyInsets(); }
    public ViewParent getParentForAccessibility() { return null; }
    public void notifySubtreeAccessibilityStateChanged(View child, View source, int type) {}
    public boolean canResolveLayoutDirection() { return true; }
    public boolean isLayoutDirectionResolved() { return true; }
    public int getLayoutDirection() { return View.LAYOUT_DIRECTION_LTR; }
    public boolean canResolveTextDirection() { return true; }
    public boolean isTextDirectionResolved() { return true; }
    public int getTextDirection() { return View.TEXT_DIRECTION_FIRST_STRONG; }
    public boolean canResolveTextAlignment() { return true; }
    public boolean isTextAlignmentResolved() { return true; }
    public int getTextAlignment() { return View.TEXT_ALIGNMENT_GRAVITY; }
    public boolean onStartNestedScroll(View child, View target, int axes) { return false; }
    public void onNestedScrollAccepted(View child, View target, int axes) {}
    public void onStopNestedScroll(View target) {}
    public void onNestedScroll(View target, int dxc, int dyc, int dxu, int dyu) {}
    public void onNestedPreScroll(View target, int dx, int dy, int[] consumed) {}
    public boolean onNestedFling(View target, float vx, float vy, boolean consumed) { return false; }
    public boolean onNestedPreFling(View target, float vx, float vy) { return false; }
    public boolean onNestedPrePerformAccessibilityAction(View target, int action, android.os.Bundle args) { return false; }
}
