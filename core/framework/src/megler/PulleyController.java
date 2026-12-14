package megler;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.AuroraPulleyMenu;
import android.widget.FrameLayout;
import android.widget.Toolbar;

/** Options for activity windows without an app bar. Gestures and the menu stay in the decor's window. */
public final class PulleyController {
    private final DecorView mDecor;
    private final Window mWindow;
    private final float mDensity;
    private MenuImpl mMenu;
    private AuroraPulleyMenu mSurface;
    private View mHandle;
    private boolean mInitialized, mCreated, mUpdating, mUpdatePosted, mCandidate, mDragging, mWasEligible, mRegisteredBar;
    private float mStartX, mStartY;
    private int mLeft, mTop, mRight, mBottom;

    public PulleyController(DecorView decor, Window window) {
        mDecor = decor;
        mWindow = window;
        mDensity = decor.getResources().getDisplayMetrics().density;
    }

    private boolean eligible() {
        if (!NativeUi.enabled() || !mWindow.meglerIsActivityWindow() || mWindow.isFloating() || mWindow.isDestroyed()
                || mWindow.getCallback() == null || mDecor.actionBarView() != null || mRegisteredBar) return false;
        View content = mDecor.findViewById(android.R.id.content);
        return content != null && !containsAppBar(content);
    }

    private static boolean containsAppBar(View view) {
        if (view instanceof Toolbar) return true;
        for (Class<?> type = view.getClass(); type != null; type = type.getSuperclass()) {
            String name = type.getName();
            if ("androidx.appcompat.widget.Toolbar".equals(name)
                    || "android.support.v7.widget.Toolbar".equals(name)) return true;
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++)
                if (containsAppBar(group.getChildAt(i))) return true;
        }
        return false;
    }

    private boolean ensureMenu() {
        if (!eligible()) return false;
        if (mInitialized) return mCreated;
        if (mMenu == null) {
            mMenu = new MenuImpl(mDecor.getContext());
            mMenu.meglerSetChangedListener(this::scheduleUpdate);
        }
        mUpdating = true;
        try {
            mMenu.clear();
            mCreated = mWindow.getCallback().onCreatePanelMenu(Window.FEATURE_OPTIONS_PANEL, mMenu);
            mInitialized = true;
        } finally {
            mUpdating = false;
        }
        return mCreated;
    }

    public void scheduleUpdate() {
        if (mUpdating || mUpdatePosted) return;
        mUpdatePosted = true;
        mDecor.post(() -> {
            mUpdatePosted = false;
            if (!eligible()) { hideForAppBar(); return; }
            if (mSurface != null && mSurface.isShowing()) mSurface.refresh();
            updateHandle();
        });
    }

    public void invalidateMenu() {
        mInitialized = false;
        if (mSurface != null) mSurface.dismiss();
        scheduleUpdate();
    }

    public void setRegisteredBar(boolean present) {
        mRegisteredBar = present;
        if (present) hideForAppBar();
        else scheduleUpdate();
    }

    private void updateHandle() {
        boolean available = ensureMenu();
        if (available) {
            mUpdating = true;
            try { available = mWindow.getCallback().onPreparePanel(Window.FEATURE_OPTIONS_PANEL, null, mMenu); }
            finally { mUpdating = false; }
            available &= mMenu.hasVisibleItems() && eligible();
        }
        if (!available) { if (mHandle != null) mHandle.setVisibility(View.GONE); return; }
        if (mHandle == null) {
            mHandle = new Handle(mDecor.getContext());
            mHandle.setContentDescription(mDecor.getResources().getText(IR.string.action_menu_overflow_description, "More options"));
            mHandle.setFocusable(true);
            mHandle.setOnClickListener(v -> open());
            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams((int) (48 * mDensity), (int) (24 * mDensity), Gravity.TOP | Gravity.CENTER_HORIZONTAL);
            lp.topMargin = mTop;
            mDecor.addView(mHandle, lp);
        }
        mHandle.setVisibility(View.VISIBLE);
    }

    public boolean open() {
        if (!ensureMenu() || (mSurface != null && mSurface.isShowing())) return false;
        Window.Callback callback = mWindow.getCallback();
        mUpdating = true;
        boolean ready;
        try { ready = callback.onPreparePanel(Window.FEATURE_OPTIONS_PANEL, null, mMenu); }
        finally { mUpdating = false; }
        if (!ready || !mMenu.hasVisibleItems() || !eligible()
                || !callback.onMenuOpened(Window.FEATURE_OPTIONS_PANEL, mMenu)) return false;
        if (!eligible() || !mMenu.hasVisibleItems()) {
            callback.onPanelClosed(Window.FEATURE_OPTIONS_PANEL, mMenu);
            return false;
        }
        mSurface = new AuroraPulleyMenu(mDecor, mMenu,
                item -> callback.onMenuItemSelected(Window.FEATURE_OPTIONS_PANEL, item),
                () -> callback.onPanelClosed(Window.FEATURE_OPTIONS_PANEL, mMenu), mLeft, mTop, mRight, mBottom);
        return mSurface.show();
    }

    public boolean close() {
        if (mSurface == null || !mSurface.isShowing()) return false;
        mSurface.dismiss();
        return true;
    }
    public boolean isShowing() { return mSurface != null && mSurface.isShowing(); }

    private void hideForAppBar() {
        mCandidate = false;
        mDragging = false;
        close();
        if (mHandle != null) mHandle.setVisibility(View.GONE);
    }

    public void afterLayout() {
        boolean eligible = eligible();
        if (!eligible) hideForAppBar();
        else if (!mWasEligible) scheduleUpdate();
        mWasEligible = eligible;
    }

    public void setInsets(int left, int top, int right, int bottom) {
        mLeft = left; mTop = top; mRight = right; mBottom = bottom;
        if (mHandle != null && mHandle.getLayoutParams() instanceof FrameLayout.LayoutParams) {
            FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) mHandle.getLayoutParams();
            if (lp.topMargin != top) { lp.topMargin = top; mHandle.setLayoutParams(lp); }
        }
    }

    public boolean intercept(MotionEvent event) {
        switch (event.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            mStartX = event.getX(); mStartY = event.getY();
            mCandidate = mStartY >= mTop && mStartY < mTop + 24 * mDensity
                    && surfaceNotShowing() && ensureMenu() && mMenu.hasVisibleItems();
            return false;
        case MotionEvent.ACTION_MOVE:
            if (mCandidate && rejectDirection(event)) mCandidate = false;
            if (mCandidate && isPull(event)) {
                mCandidate = false;
                mDragging = open();
                return mDragging;
            }
            return false;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_CANCEL:
        case MotionEvent.ACTION_POINTER_DOWN:
            mCandidate = false;
            return false;
        default: return false;
        }
    }

    private boolean surfaceNotShowing() { return mSurface == null || !mSurface.isShowing(); }
    private boolean isPull(MotionEvent event) {
        float dy = event.getY() - mStartY;
        return dy > 40 * mDensity && dy > Math.abs(event.getX() - mStartX);
    }
    private boolean rejectDirection(MotionEvent event) {
        float dx = Math.abs(event.getX() - mStartX), dy = event.getY() - mStartY;
        return dy < -24 * mDensity || (dx > 24 * mDensity && dx > Math.abs(dy));
    }

    public boolean touch(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) return mCandidate;
        if (!mDragging && mCandidate && (action == MotionEvent.ACTION_POINTER_DOWN
                || (action == MotionEvent.ACTION_MOVE && rejectDirection(event)))) mCandidate = false;
        if (!mDragging && mCandidate && action == MotionEvent.ACTION_MOVE && isPull(event)) {
            mCandidate = false;
            mDragging = open();
        }
        if (mDragging && mSurface != null) {
            if (action == MotionEvent.ACTION_MOVE) mSurface.updatePull(event.getY() - mStartY);
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                if (action == MotionEvent.ACTION_UP) mSurface.updatePull(event.getY() - mStartY);
                mSurface.finishPull(action == MotionEvent.ACTION_CANCEL);
                mDragging = false;
            }
            return true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) mCandidate = false;
        return mCandidate;
    }

    private static final class Handle extends View {
        private final Paint mPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        Handle(android.content.Context context) { super(context); setWillNotDraw(false); }
        @Override protected void onDraw(Canvas canvas) {
            float d = getResources().getDisplayMetrics().density;
            boolean dark = (getResources().getConfiguration().uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK)
                    == android.content.res.Configuration.UI_MODE_NIGHT_YES;
            mPaint.setColor(dark ? 0xccffffff : 0x99002038);
            mPaint.setStrokeWidth(3 * d);
            mPaint.setStrokeCap(Paint.Cap.ROUND);
            canvas.drawLine(getWidth() / 2f - 10 * d, 4 * d, getWidth() / 2f + 10 * d, 4 * d, mPaint);
        }
    }
}
