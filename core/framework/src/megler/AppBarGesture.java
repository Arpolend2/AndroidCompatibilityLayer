package megler;

import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.widget.Toolbar;

/** One-finger side-edge shortcut for the platform action bar in this window. */
public final class AppBarGesture {
    private final DecorView mDecor;
    private final Window mWindow;
    private final float mDensity;
    private Toolbar mBar;
    private boolean mCandidate, mActive;
    private float mStartX, mStartY;

    public AppBarGesture(DecorView decor, Window window) {
        mDecor = decor;
        mWindow = window;
        mDensity = decor.getResources().getDisplayMetrics().density;
    }

    private Toolbar eligibleBar() {
        View view = mDecor.actionBarView();
        if (!NativeUi.enabled() || !mWindow.meglerIsActivityWindow() || mWindow.isFloating() || mWindow.isDestroyed()
                || !(view instanceof Toolbar) || view.getVisibility() != View.VISIBLE
                || view.getWidth() <= 0 || view.getHeight() <= 0) return null;
        Toolbar bar = (Toolbar) view;
        if (bar.meglerNativeAppBarReady()) return null;
        int[] location = new int[2];
        bar.getLocationInWindow(location);
        return location[1] <= 150 * mDensity && bar.meglerHasGestureActions() ? bar : null;
    }

    public boolean intercept(MotionEvent event) {
        switch (event.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            cancel();
            mStartX = event.getX();
            mStartY = event.getY();
            mBar = eligibleBar();
            mCandidate = mBar != null && mStartX >= 0 && mStartX < mDecor.getWidth()
                    && (mStartX < 24 * mDensity || mStartX >= mDecor.getWidth() - 24 * mDensity);
            return false;
        case MotionEvent.ACTION_MOVE:
            if (mCandidate && reject(event)) mCandidate = false;
            if (mCandidate && isPull(event) && mBar == eligibleBar()) {
                mCandidate = false;
                mActive = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-appbar: gesture started");
                return true;
            }
            return false;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_CANCEL:
        case MotionEvent.ACTION_POINTER_DOWN:
            mCandidate = false;
            return false;
        default:
            return false;
        }
    }

    private boolean isPull(MotionEvent event) {
        float dy = event.getY() - mStartY;
        return dy > 40 * mDensity && dy > Math.abs(event.getX() - mStartX);
    }
    private boolean reject(MotionEvent event) {
        float dx = Math.abs(event.getX() - mStartX), dy = event.getY() - mStartY;
        return dy < -24 * mDensity || (dx > 24 * mDensity && dx > Math.abs(dy));
    }
    private boolean atStart(MotionEvent event) {
        return Math.abs(event.getX() - mStartX) < 24 * mDensity
                && Math.abs(event.getY() - mStartY) < 24 * mDensity;
    }

    public boolean touch(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) return mCandidate;
        if (!mActive && mCandidate && action == MotionEvent.ACTION_MOVE) {
            if (reject(event)) mCandidate = false;
            else if (isPull(event) && mBar == eligibleBar()) {
                mCandidate = false;
                mActive = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-appbar: gesture started");
            }
        }
        if (!mActive) {
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL
                    || action == MotionEvent.ACTION_POINTER_DOWN) mCandidate = false;
            return mCandidate;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            cancel();
            return true;
        }
        if (action == MotionEvent.ACTION_POINTER_DOWN) {
            if (mBar != null) mBar.meglerClearGestureAction();
            mBar = null;
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: gesture cancelled");
            return true;
        }
        boolean valid = mBar != null && mBar == eligibleBar() && !atStart(event);
        if (mBar != null) mBar.meglerSelectGestureAction(valid ? event.getX() : Float.NaN);
        if (action == MotionEvent.ACTION_UP) {
            Toolbar bar = mBar;
            mActive = false;
            mBar = null;
            if (valid && bar.meglerActivateGestureAction(event.getX(), event.getY()))
                android.util.Log.i("AuroraStyle", "ACL aurora-appbar: action selected");
            else if (bar != null) {
                bar.meglerClearGestureAction();
                android.util.Log.i("AuroraStyle", "ACL aurora-appbar: gesture cancelled");
            }
        }
        return true;
    }

    public void cancel() {
        if (mBar != null) mBar.meglerClearGestureAction();
        if (mActive) android.util.Log.i("AuroraStyle", "ACL aurora-appbar: gesture cancelled");
        mCandidate = false;
        mActive = false;
        mBar = null;
    }

}
