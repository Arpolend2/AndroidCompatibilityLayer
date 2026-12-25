package android.animation;

import android.util.Property;

public final class ObjectAnimator extends ValueAnimator {
    private Object mTarget;
    private String mPropertyName;
    private Property mProperty;
    private boolean mAutoCancel;
    public ObjectAnimator() {}
    private ObjectAnimator(Object target, String name) { mTarget = target; mPropertyName = name; }
    private <T> ObjectAnimator(T target, Property<T, ?> p) { mTarget = target; mProperty = p; }
    public static ObjectAnimator ofInt(Object t, String n, int... v) { ObjectAnimator a = new ObjectAnimator(t, n); a.setIntValues(v); return a; }
    public static <T> ObjectAnimator ofInt(T t, Property<T, Integer> p, int... v) { ObjectAnimator a = new ObjectAnimator(t, p); a.setIntValues(v); return a; }
    public static ObjectAnimator ofArgb(Object t, String n, int... v) { ObjectAnimator a = ofInt(t, n, v); a.setEvaluator(ArgbEvaluator.getInstance()); return a; }
    public static <T> ObjectAnimator ofArgb(T t, Property<T, Integer> p, int... v) { ObjectAnimator a = ofInt(t, p, v); a.setEvaluator(ArgbEvaluator.getInstance()); return a; }
    public static ObjectAnimator ofFloat(Object t, String n, float... v) { ObjectAnimator a = new ObjectAnimator(t, n); a.setFloatValues(v); return a; }
    public static <T> ObjectAnimator ofFloat(T t, Property<T, Float> p, float... v) { ObjectAnimator a = new ObjectAnimator(t, p); a.setFloatValues(v); return a; }
    /*
     * Two properties along a path, x and y of its points, as Android's (it was the first property at 0); and an object's
     * property along a path or through a converter (ofObject with a TypeConverter). AndroidX's transitions animate a view's
     * position along a path so (ObjectAnimatorUtils, ArcMotion), and these answered null: 99 of 205 apps (stubaudit,
     * 2026-11-23).
     */
    public static ObjectAnimator ofFloat(Object t, String xName, String yName, android.graphics.Path path) { return ofPropertyValuesHolder(t, onPath(xName, null, path, 0, false), onPath(yName, null, path, 1, false)); }
    public static ObjectAnimator ofFloat(Object t, Property x, Property y, android.graphics.Path path) { return ofPropertyValuesHolder(t, onPath(null, x, path, 0, false), onPath(null, y, path, 1, false)); }
    public static ObjectAnimator ofInt(Object t, String xName, String yName, android.graphics.Path path) { return ofPropertyValuesHolder(t, onPath(xName, null, path, 0, true), onPath(yName, null, path, 1, true)); }
    public static ObjectAnimator ofInt(Object t, Property x, Property y, android.graphics.Path path) { return ofPropertyValuesHolder(t, onPath(null, x, path, 0, true), onPath(null, y, path, 1, true)); }
    public static ObjectAnimator ofObject(Object t, Property p, TypeConverter c, android.graphics.Path path) { return ofPropertyValuesHolder(t, PropertyValuesHolder.ofObject(p, c, path)); }
    public static ObjectAnimator ofObject(Object t, String n, TypeConverter c, android.graphics.Path path) { return ofPropertyValuesHolder(t, PropertyValuesHolder.ofObject(n, c, path)); }
    public static ObjectAnimator ofObject(Object t, Property p, TypeConverter c, TypeEvaluator e, Object... v) { return ofPropertyValuesHolder(t, PropertyValuesHolder.ofObject(p, c, e, v)); }
    /* A holder of one coordinate of a path's points, by name or property, as a float or an int. */
    private static PropertyValuesHolder onPath(String name, Property p, android.graphics.Path path, final int coordinate, final boolean asInt) {
        TypeConverter c = new TypeConverter(android.graphics.PointF.class, asInt ? Integer.class : Float.class) {
            public Object convert(Object o) { float v = coordinate == 0 ? ((android.graphics.PointF) o).x : ((android.graphics.PointF) o).y; return asInt ? (Object) Math.round(v) : (Object) v; }
        };
        return p != null ? PropertyValuesHolder.ofObject(p, c, path) : PropertyValuesHolder.ofObject(name, c, path);
    }
    public static ObjectAnimator ofObject(Object t, String n, TypeEvaluator e, Object... v) { ObjectAnimator a = new ObjectAnimator(t, n); a.setObjectValues(v); a.setEvaluator(e); return a; }
    public static <T, V> ObjectAnimator ofObject(T t, Property<T, V> p, TypeEvaluator<V> e, V... v) { ObjectAnimator a = new ObjectAnimator(t, p); a.setObjectValues(v); a.setEvaluator(e); return a; }
    public static ObjectAnimator ofPropertyValuesHolder(Object t, PropertyValuesHolder... v) { ObjectAnimator a = new ObjectAnimator(); a.mTarget = t; a.setValues(v); return a; }
    @Override public void setIntValues(int... v) {
        if (mValues == null || mValues.length == 0) setValues(mProperty != null ? PropertyValuesHolder.ofInt(mProperty, v) : PropertyValuesHolder.ofInt(mPropertyName, v));
        else super.setIntValues(v);
    }
    @Override public void setFloatValues(float... v) {
        if (mValues == null || mValues.length == 0) setValues(mProperty != null ? PropertyValuesHolder.ofFloat(mProperty, v) : PropertyValuesHolder.ofFloat(mPropertyName, v));
        else super.setFloatValues(v);
    }
    @Override public void setObjectValues(Object... v) {
        if (mValues == null || mValues.length == 0) { PropertyValuesHolder h = PropertyValuesHolder.ofObject(mPropertyName, null, v); if (mProperty != null) h.setProperty(mProperty); setValues(h); }
        else super.setObjectValues(v);
    }
    public void setPropertyName(String n) { mPropertyName = n; if (mValues != null && mValues.length > 0) mValues[0].setPropertyName(n); }
    public void setProperty(Property p) { mProperty = p; if (mValues != null && mValues.length > 0) mValues[0].setProperty(p); }
    public String getPropertyName() { return mPropertyName != null ? mPropertyName : mProperty != null ? mProperty.getName() : null; }
    @Override public void setTarget(Object t) { if (mTarget != t) { if (isStarted()) cancel(); mTarget = t; mInitialized = false; } }
    public Object getTarget() { return mTarget; }
    public void setAutoCancel(boolean c) { mAutoCancel = c; }
    @Override public ObjectAnimator setDuration(long d) { super.setDuration(d); return this; }
    @Override void initAnimation() {
        if (!mInitialized && mValues != null) for (PropertyValuesHolder h : mValues) h.setupStart(mTarget);
        super.initAnimation();
    }
    @Override void animateValue(float f) {
        super.animateValue(f);
        if (mValues != null) for (PropertyValuesHolder h : mValues) h.apply(mTarget);
    }
    @Override public void setupStartValues() { initAnimation(); }
    @Override public ObjectAnimator clone() { return (ObjectAnimator) super.clone(); }
    @Override public String toString() { return "ObjectAnimator@" + Integer.toHexString(hashCode()) + ", target " + mTarget; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static android.animation.ObjectAnimator ofMultiFloat(java.lang.Object p0, java.lang.String p1, android.animation.TypeConverter p2, android.animation.TypeEvaluator p3, java.lang.Object[] p4) { return null; }
    public static android.animation.ObjectAnimator ofMultiFloat(java.lang.Object p0, java.lang.String p1, android.graphics.Path p2) { return null; }
    public static android.animation.ObjectAnimator ofMultiFloat(java.lang.Object p0, java.lang.String p1, float[][] p2) { return null; }
    public static android.animation.ObjectAnimator ofMultiInt(java.lang.Object p0, java.lang.String p1, android.animation.TypeConverter p2, android.animation.TypeEvaluator p3, java.lang.Object[] p4) { return null; }
    public static android.animation.ObjectAnimator ofMultiInt(java.lang.Object p0, java.lang.String p1, android.graphics.Path p2) { return null; }
    public static android.animation.ObjectAnimator ofMultiInt(java.lang.Object p0, java.lang.String p1, int[][] p2) { return null; }
    // ---- end of generated members
}
