package android.animation;
public abstract class Keyframe implements Cloneable {
    float mFraction; TimeInterpolator mInterpolator;
    /* Whether a value was given (ofFloat(fraction) and the like have none until setValue or the animation's start). */
    boolean mHasValue;
    public static Keyframe ofFloat(float f, float v) { FloatKeyframe k = new FloatKeyframe(); k.mFraction = f; k.v = v; k.mHasValue = true; return k; }
    public static Keyframe ofFloat(float f) { FloatKeyframe k = new FloatKeyframe(); k.mFraction = f; return k; }
    public static Keyframe ofInt(float f, int v) { IntKeyframe k = new IntKeyframe(); k.mFraction = f; k.v = v; k.mHasValue = true; return k; }
    public static Keyframe ofInt(float f) { IntKeyframe k = new IntKeyframe(); k.mFraction = f; return k; }
    public static Keyframe ofObject(float f, Object v) { ObjectKeyframe k = new ObjectKeyframe(); k.mFraction = f; k.v = v; k.mHasValue = v != null; return k; }
    /* A keyframe of an object without its value yet, as Android's: AndroidX's AnimatorInflaterCompat makes one for each
       <keyframe> of an animated vector drawable's path or colour animator without a value, and it answered null (63 of 205 apps,
       stubaudit, 2026-11-23). */
    public static Keyframe ofObject(float f) { ObjectKeyframe k = new ObjectKeyframe(); k.mFraction = f; return k; }
    public abstract Object getValue();
    /* The value's type: float, int, or the object's class (Object while it has none), as Android's. */
    public abstract Class getType();
    public abstract void setValue(Object v);
    public float getFraction() { return mFraction; }
    public void setFraction(float f) { mFraction = f; }
    public TimeInterpolator getInterpolator() { return mInterpolator; }
    public void setInterpolator(TimeInterpolator i) { mInterpolator = i; }
    public boolean hasValue() { return mHasValue; }
    static class FloatKeyframe extends Keyframe { float v; public Object getValue() { return v; } public Class getType() { return float.class; }
        public void setValue(Object o) { if (o instanceof Number) { v = ((Number) o).floatValue(); mHasValue = true; } } }
    static class IntKeyframe extends Keyframe { int v; public Object getValue() { return v; } public Class getType() { return int.class; }
        public void setValue(Object o) { if (o instanceof Number) { v = ((Number) o).intValue(); mHasValue = true; } } }
    static class ObjectKeyframe extends Keyframe { Object v; public Object getValue() { return v; } public Class getType() { return v != null ? v.getClass() : Object.class; }
        public void setValue(Object o) { v = o; mHasValue = o != null; } }
    @Override public Keyframe clone() { try { return (Keyframe) super.clone(); } catch (CloneNotSupportedException e) { throw new AssertionError(); } }
}
