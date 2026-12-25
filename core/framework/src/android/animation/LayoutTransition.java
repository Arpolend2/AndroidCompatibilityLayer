package android.animation;

import android.view.View;
import android.view.ViewGroup;
import android.view.animation.AccelerateDecelerateInterpolator;
import android.view.animation.DecelerateInterpolator;
import java.util.ArrayList;
import java.util.List;

/*
 * Android's LayoutTransition as an object: what it is given it keeps and answers -- an animator, a duration, a start delay, a
 * stagger and an interpolator for each of its five kinds of change, the kinds enabled, its listeners -- and a new one has
 * Android's defaults: the change animators of left/top/right/bottom/scrollX/scrollY, fades in and out of alpha, 300 ms, the
 * appearing fade and the disappearing change after 300 ms, CHANGING off. It was a stub whose setters dropped their argument
 * and whose getAnimator answered null: Office's PanelImpl.setupLayoutTransition reads an animator's values back and Word,
 * Excel and PowerPoint ended after two or three minutes with a NullPointerException (issue #96).
 *
 * A ViewGroup here does not run the transitions yet (it never calls addChild, removeChild or layoutChange): a change of its
 * children is shown at once, as with no LayoutTransition, and listeners hear nothing.
 */
public class LayoutTransition {
    public static final int CHANGE_APPEARING = 0, CHANGE_DISAPPEARING = 1, APPEARING = 2, DISAPPEARING = 3, CHANGING = 4;
    private static final int FLAG_APPEARING = 0x01, FLAG_DISAPPEARING = 0x02, FLAG_CHANGE_APPEARING = 0x04, FLAG_CHANGE_DISAPPEARING = 0x08, FLAG_CHANGING = 0x10;
    private static final long DEFAULT_DURATION = 300;
    private static ObjectAnimator defaultChange, defaultChangeIn, defaultChangeOut, defaultFadeIn, defaultFadeOut;
    private static final TimeInterpolator ACCEL_DECEL_INTERPOLATOR = new AccelerateDecelerateInterpolator(), DECEL_INTERPOLATOR = new DecelerateInterpolator();
    private Animator mDisappearingAnim, mAppearingAnim, mChangingAppearingAnim, mChangingDisappearingAnim, mChangingAnim;
    private long mChangingAppearingDuration = DEFAULT_DURATION, mChangingDisappearingDuration = DEFAULT_DURATION, mChangingDuration = DEFAULT_DURATION,
        mAppearingDuration = DEFAULT_DURATION, mDisappearingDuration = DEFAULT_DURATION;
    private long mAppearingDelay = DEFAULT_DURATION, mDisappearingDelay = 0, mChangingAppearingDelay = 0, mChangingDisappearingDelay = DEFAULT_DURATION, mChangingDelay = 0;
    private long mChangingAppearingStagger = 0, mChangingDisappearingStagger = 0, mChangingStagger = 0;
    private TimeInterpolator mAppearingInterpolator = ACCEL_DECEL_INTERPOLATOR, mDisappearingInterpolator = ACCEL_DECEL_INTERPOLATOR,
        mChangingAppearingInterpolator = DECEL_INTERPOLATOR, mChangingDisappearingInterpolator = DECEL_INTERPOLATOR, mChangingInterpolator = DECEL_INTERPOLATOR;
    private int mTransitionTypes = FLAG_CHANGE_APPEARING | FLAG_CHANGE_DISAPPEARING | FLAG_APPEARING | FLAG_DISAPPEARING;
    private boolean mAnimateParentHierarchy = true;
    private ArrayList<TransitionListener> mListeners;

    public LayoutTransition() {
        synchronized (LayoutTransition.class) {
            if (defaultChangeIn == null) {
                PropertyValuesHolder pvhLeft = PropertyValuesHolder.ofInt("left", 0, 1), pvhTop = PropertyValuesHolder.ofInt("top", 0, 1),
                    pvhRight = PropertyValuesHolder.ofInt("right", 0, 1), pvhBottom = PropertyValuesHolder.ofInt("bottom", 0, 1),
                    pvhScrollX = PropertyValuesHolder.ofInt("scrollX", 0, 1), pvhScrollY = PropertyValuesHolder.ofInt("scrollY", 0, 1);
                defaultChangeIn = ObjectAnimator.ofPropertyValuesHolder((Object) null, pvhLeft, pvhTop, pvhRight, pvhBottom, pvhScrollX, pvhScrollY);
                defaultChangeIn.setDuration(DEFAULT_DURATION);
                defaultChangeIn.setStartDelay(0);
                defaultChangeIn.setInterpolator(DECEL_INTERPOLATOR);
                defaultChangeOut = defaultChangeIn.clone();
                defaultChangeOut.setStartDelay(DEFAULT_DURATION);
                defaultChange = defaultChangeIn.clone();
                defaultChange.setStartDelay(0);
                defaultChange.setInterpolator(DECEL_INTERPOLATOR);
                defaultFadeIn = ObjectAnimator.ofFloat(null, "alpha", 0f, 1f);
                defaultFadeIn.setDuration(DEFAULT_DURATION);
                defaultFadeIn.setStartDelay(DEFAULT_DURATION);
                defaultFadeIn.setInterpolator(ACCEL_DECEL_INTERPOLATOR);
                defaultFadeOut = ObjectAnimator.ofFloat(null, "alpha", 1f, 0f);
                defaultFadeOut.setDuration(DEFAULT_DURATION);
                defaultFadeOut.setStartDelay(0);
                defaultFadeOut.setInterpolator(ACCEL_DECEL_INTERPOLATOR);
            }
        }
        mChangingAppearingAnim = defaultChangeIn;
        mChangingDisappearingAnim = defaultChangeOut;
        mChangingAnim = defaultChange;
        mAppearingAnim = defaultFadeIn;
        mDisappearingAnim = defaultFadeOut;
    }

    public void setDuration(long duration) {
        mChangingAppearingDuration = mChangingDisappearingDuration = mChangingDuration = mAppearingDuration = mDisappearingDuration = duration;
    }
    public void enableTransitionType(int transitionType) { mTransitionTypes |= flag(transitionType); }
    public void disableTransitionType(int transitionType) { mTransitionTypes &= ~flag(transitionType); }
    public boolean isTransitionTypeEnabled(int transitionType) { int f = flag(transitionType); return f != 0 && (mTransitionTypes & f) == f; }
    private static int flag(int type) {
        switch (type) {
        case APPEARING: return FLAG_APPEARING;
        case DISAPPEARING: return FLAG_DISAPPEARING;
        case CHANGE_APPEARING: return FLAG_CHANGE_APPEARING;
        case CHANGE_DISAPPEARING: return FLAG_CHANGE_DISAPPEARING;
        case CHANGING: return FLAG_CHANGING;
        default: return 0;
        }
    }
    public void setStartDelay(int transitionType, long delay) {
        switch (transitionType) {
        case CHANGE_APPEARING: mChangingAppearingDelay = delay; break;
        case CHANGE_DISAPPEARING: mChangingDisappearingDelay = delay; break;
        case CHANGING: mChangingDelay = delay; break;
        case APPEARING: mAppearingDelay = delay; break;
        case DISAPPEARING: mDisappearingDelay = delay; break;
        }
    }
    public long getStartDelay(int transitionType) {
        switch (transitionType) {
        case CHANGE_APPEARING: return mChangingAppearingDelay;
        case CHANGE_DISAPPEARING: return mChangingDisappearingDelay;
        case CHANGING: return mChangingDelay;
        case APPEARING: return mAppearingDelay;
        case DISAPPEARING: return mDisappearingDelay;
        }
        return 0;
    }
    public void setDuration(int transitionType, long duration) {
        switch (transitionType) {
        case CHANGE_APPEARING: mChangingAppearingDuration = duration; break;
        case CHANGE_DISAPPEARING: mChangingDisappearingDuration = duration; break;
        case CHANGING: mChangingDuration = duration; break;
        case APPEARING: mAppearingDuration = duration; break;
        case DISAPPEARING: mDisappearingDuration = duration; break;
        }
    }
    public long getDuration(int transitionType) {
        switch (transitionType) {
        case CHANGE_APPEARING: return mChangingAppearingDuration;
        case CHANGE_DISAPPEARING: return mChangingDisappearingDuration;
        case CHANGING: return mChangingDuration;
        case APPEARING: return mAppearingDuration;
        case DISAPPEARING: return mDisappearingDuration;
        }
        return 0;
    }
    public void setStagger(int transitionType, long duration) {
        switch (transitionType) {
        case CHANGE_APPEARING: mChangingAppearingStagger = duration; break;
        case CHANGE_DISAPPEARING: mChangingDisappearingStagger = duration; break;
        case CHANGING: mChangingStagger = duration; break;
        }
    }
    public long getStagger(int transitionType) {
        switch (transitionType) {
        case CHANGE_APPEARING: return mChangingAppearingStagger;
        case CHANGE_DISAPPEARING: return mChangingDisappearingStagger;
        case CHANGING: return mChangingStagger;
        }
        return 0;
    }
    public void setInterpolator(int transitionType, TimeInterpolator interpolator) {
        switch (transitionType) {
        case CHANGE_APPEARING: mChangingAppearingInterpolator = interpolator; break;
        case CHANGE_DISAPPEARING: mChangingDisappearingInterpolator = interpolator; break;
        case CHANGING: mChangingInterpolator = interpolator; break;
        case APPEARING: mAppearingInterpolator = interpolator; break;
        case DISAPPEARING: mDisappearingInterpolator = interpolator; break;
        }
    }
    public TimeInterpolator getInterpolator(int transitionType) {
        switch (transitionType) {
        case CHANGE_APPEARING: return mChangingAppearingInterpolator;
        case CHANGE_DISAPPEARING: return mChangingDisappearingInterpolator;
        case CHANGING: return mChangingInterpolator;
        case APPEARING: return mAppearingInterpolator;
        case DISAPPEARING: return mDisappearingInterpolator;
        }
        return null;
    }
    public void setAnimator(int transitionType, Animator animator) {
        switch (transitionType) {
        case CHANGE_APPEARING: mChangingAppearingAnim = animator; break;
        case CHANGE_DISAPPEARING: mChangingDisappearingAnim = animator; break;
        case CHANGING: mChangingAnim = animator; break;
        case APPEARING: mAppearingAnim = animator; break;
        case DISAPPEARING: mDisappearingAnim = animator; break;
        }
    }
    public Animator getAnimator(int transitionType) {
        switch (transitionType) {
        case CHANGE_APPEARING: return mChangingAppearingAnim;
        case CHANGE_DISAPPEARING: return mChangingDisappearingAnim;
        case CHANGING: return mChangingAnim;
        case APPEARING: return mAppearingAnim;
        case DISAPPEARING: return mDisappearingAnim;
        }
        return null;
    }
    public void setAnimateParentHierarchy(boolean animateParentHierarchy) { mAnimateParentHierarchy = animateParentHierarchy; }
    /** Nothing runs here (see the head of the file), so nothing is changing or running. */
    public boolean isChangingLayout() { return false; }
    public boolean isRunning() { return false; }
    public void addTransitionListener(TransitionListener listener) { if (mListeners == null) mListeners = new ArrayList<>(); mListeners.add(listener); }
    public void removeTransitionListener(TransitionListener listener) { if (mListeners != null) mListeners.remove(listener); }
    public List<TransitionListener> getTransitionListeners() { return mListeners; }
    public void addChild(ViewGroup parent, View child) {}
    public void removeChild(ViewGroup parent, View child) {}
    public void showChild(ViewGroup parent, View child) {}
    public void showChild(ViewGroup parent, View child, int oldVisibility) {}
    public void hideChild(ViewGroup parent, View child) {}
    public void hideChild(ViewGroup parent, View child, int newVisibility) {}
    public void layoutChange(ViewGroup parent) {}
    public void startChangingAnimations() {}
    public void endChangingAnimations() {}
    public void cancel() {}
    public void cancel(int transitionType) {}

    public interface TransitionListener {
        void startTransition(LayoutTransition transition, ViewGroup container, View view, int transitionType);
        void endTransition(LayoutTransition transition, ViewGroup container, View view, int transitionType);
    }
}
