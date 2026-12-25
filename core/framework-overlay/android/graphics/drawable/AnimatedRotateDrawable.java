// Added by the overlay (the original has no such class): Android's AnimatedRotateDrawable, what an <animated-rotate>
// element of a drawable's XML is (megler/ResInflate.java). It wraps a drawable and turns it round a pivot one step at a
// time while it runs -- an Animatable that apps start and stop. Without it the element was a transparent ColorDrawable:
// Apple Music's download icon (res/drawable/ic_active_download.xml, an <animated-rotate> in a <layer-list>) is found by
// its layer's id and cast to Animatable in onPrepareOptionsMenu, and the app ended there (ClassCastException, 0.1.0.826).
//
// As Android 9's: the pivot is a fraction of the wrapped drawable's bounds where the XML gives a fraction ("50%"), else
// pixels from its left and top (0 by default); a turn of 360 degrees in framesCount steps (12 by default), one every
// frameDuration milliseconds (150), scheduled through the drawable's callback; it starts turning from 0 when it is made
// visible, as Android's does, and start() and stop() run and halt it. Its copy through the constant state has the same
// pivot and steps round the wrapped drawable's copy (DrawableWrapper.meglerNewAround).
package android.graphics.drawable;

import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.SystemClock;

/** @hide on Android: an <animated-rotate>, a drawable turned step by step round a pivot while it runs. */
public class AnimatedRotateDrawable extends DrawableWrapper implements Animatable {
    private boolean mPivotXRel, mPivotYRel;
    private float mPivotX, mPivotY;
    private int mFrameDuration = 150, mFramesCount = 12;
    private float mCurrentDegrees, mIncrement = 360.0f / 12;
    private boolean mRunning;

    public AnimatedRotateDrawable() { super(null); }

    private final Runnable mNextFrame = new Runnable() {
        @Override public void run() {
            mCurrentDegrees += mIncrement;
            if (mCurrentDegrees > 360.0f - mIncrement) mCurrentDegrees = 0.0f;
            invalidateSelf();
            nextFrame();
        }
    };

    @Override public void draw(Canvas canvas) {
        Drawable drawable = getDrawable();
        if (drawable == null) return;
        Rect bounds = drawable.getBounds();
        int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
        float px = mPivotXRel ? w * mPivotX : mPivotX;
        float py = mPivotYRel ? h * mPivotY : mPivotY;
        int saveCount = canvas.save();
        canvas.rotate(mCurrentDegrees, px + bounds.left, py + bounds.top);
        drawable.draw(canvas);
        canvas.restoreToCount(saveCount);
    }

    @Override public void start() {
        if (!mRunning) {
            mRunning = true;
            nextFrame();
        }
    }

    @Override public void stop() {
        mRunning = false;
        unscheduleSelf(mNextFrame);
    }

    @Override public boolean isRunning() { return mRunning; }

    private void nextFrame() {
        unscheduleSelf(mNextFrame);
        scheduleSelf(mNextFrame, SystemClock.uptimeMillis() + mFrameDuration);
    }

    @Override public boolean setVisible(boolean visible, boolean restart) {
        // (Android's DrawableWrapper tells the wrapped drawable too, and either's change is a change.)
        boolean changed = super.setVisible(visible, restart);
        Drawable d = getDrawable();
        if (d != null && d.setVisible(visible, restart)) changed = true;
        if (visible) {
            if (changed || restart) {
                mCurrentDegrees = 0.0f;
                nextFrame();
            }
        } else {
            unscheduleSelf(mNextFrame);
        }
        return changed;
    }

    @Override public void setDrawable(Drawable d) {
        super.setDrawable(d);
        // As Android's updateLocalState: the wrapped drawable filtered and antialiased, so that it looks smooth turned.
        if (d != null) {
            d.setFilterBitmap(true);
            if (d instanceof BitmapDrawable) ((BitmapDrawable) d).setAntiAlias(true);
        }
    }

    public void setFramesCount(int framesCount) {
        mFramesCount = framesCount;
        mIncrement = 360.0f / framesCount;
    }

    public void setFramesDuration(int framesDuration) { mFrameDuration = framesDuration; }

    /** Megler: the pivot as the XML gives it, a fraction of the bounds (relative) or pixels, as Android's state holds it. */
    public void meglerSetPivot(boolean xRelative, float x, boolean yRelative, float y) {
        mPivotXRel = xRelative;
        mPivotX = x;
        mPivotYRel = yRelative;
        mPivotY = y;
    }

    /** The angle it is drawn at now, in degrees. */
    public float meglerDegrees() { return mCurrentDegrees; }

    @Override DrawableWrapper meglerNewAround(Drawable d) {
        AnimatedRotateDrawable r = new AnimatedRotateDrawable();
        r.meglerSetPivot(mPivotXRel, mPivotX, mPivotYRel, mPivotY);
        r.setFramesCount(mFramesCount);
        r.setFramesDuration(mFrameDuration);
        r.setDrawable(d);
        return r;
    }
}
