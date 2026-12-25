package android.animation;
/*
 * As Android's: the listener is called once a frame from the animation's time (and once as it starts, without a start delay,
 * total and delta 0), never from a value -- animateValue does nothing, so end() calls no listener -- and it never ends by
 * itself. Called from animateValue, a listener that ends the animator in onTimeUpdate (Kotatsu's AnimatedFaviconDrawable.stop:
 * TimeAnimator.end()) was called again from end, which ended it again, until the stack was full (Kaisoku, compatibility
 * report #177, 0.1.0.884).
 */
public class TimeAnimator extends ValueAnimator {
    public interface TimeListener { void onTimeUpdate(TimeAnimator a, long total, long delta); }
    private TimeListener mListener; private long mStart = -1, mPrev = -1, mPausedAt = -1;
    public TimeAnimator() { setFloatValues(0f, 1f); setDuration(Long.MAX_VALUE / 4); setInterpolator(null); }
    public void setTimeListener(TimeListener l) { mListener = l; }
    @Override void animateValue(float f) {}
    private void tick(long now) {
        if (mStart < 0) mStart = now;
        long delta = mPrev < 0 ? 0 : now - mPrev;
        mPrev = now;
        if (mListener != null) mListener.onTimeUpdate(this, now - mStart, delta);
    }
    @Override boolean doFrame(long now) {
        super.doFrame(now);
        if (isRunning() && !mPaused) tick(now);
        return false;
    }
    @Override public void start() {
        mStart = -1; mPrev = -1; mPausedAt = -1;
        super.start();
        if (isRunning()) tick(android.view.animation.AnimationUtils.currentAnimationTimeMillis());
    }
    @Override public void setCurrentPlayTime(long t) {
        long now = android.view.animation.AnimationUtils.currentAnimationTimeMillis();
        mStart = mStart < 0 ? now - t : Math.max(mStart, now - t);
        tick(now);
    }
    @Override public void pause() {
        if (isStarted() && !mPaused) mPausedAt = android.view.animation.AnimationUtils.currentAnimationTimeMillis();
        super.pause();
    }
    @Override public void resume() {
        if (mPaused && mPausedAt >= 0) {
            long gone = android.view.animation.AnimationUtils.currentAnimationTimeMillis() - mPausedAt;
            if (mStart >= 0) mStart += gone;
            if (mPrev >= 0) mPrev += gone;
            mPausedAt = -1;
        }
        super.resume();
    }
}
