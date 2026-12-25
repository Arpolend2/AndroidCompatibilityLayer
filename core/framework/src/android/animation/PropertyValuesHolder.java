package android.animation;

import android.util.Property;
import java.lang.reflect.Method;

public class PropertyValuesHolder implements Cloneable {
    String mName;
    Property mProperty;
    Object[] mValues;
    Class<?> mType;
    TypeEvaluator mEvaluator;
    Object mAnimated;
    private Method mSetter, mGetter;
    private Class<?> mBoundClass;
    /* A converter of the values before they are set (ofObject with a TypeConverter: a path's points to a property's type), and
       the points of a path to follow, [fraction, x, y] each (Path.approximate), in place of mValues. */
    TypeConverter mConverter;
    private float[] mPath;

    private PropertyValuesHolder(String name) { mName = name; }
    private PropertyValuesHolder(Property p) { mProperty = p; if (p != null) mName = p.getName(); }
    public static PropertyValuesHolder ofFloat(String name, float... v) { PropertyValuesHolder h = new PropertyValuesHolder(name); h.setFloatValues(v); return h; }
    public static PropertyValuesHolder ofFloat(Property<?, Float> p, float... v) { PropertyValuesHolder h = new PropertyValuesHolder(p); h.setFloatValues(v); return h; }
    public static PropertyValuesHolder ofInt(String name, int... v) { PropertyValuesHolder h = new PropertyValuesHolder(name); h.setIntValues(v); return h; }
    public static PropertyValuesHolder ofInt(Property<?, Integer> p, int... v) { PropertyValuesHolder h = new PropertyValuesHolder(p); h.setIntValues(v); return h; }
    public static PropertyValuesHolder ofObject(String name, TypeEvaluator e, Object... v) { PropertyValuesHolder h = new PropertyValuesHolder(name); h.setObjectValues(v); h.mEvaluator = e; return h; }
    public static <V> PropertyValuesHolder ofObject(Property p, TypeEvaluator<V> e, V... v) { PropertyValuesHolder h = new PropertyValuesHolder(p); h.setObjectValues(v); h.mEvaluator = e; return h; }
    public static PropertyValuesHolder ofKeyframe(String name, Keyframe... k) {
        PropertyValuesHolder h = new PropertyValuesHolder(name);
        Object[] v = new Object[k.length]; for (int i = 0; i < k.length; i++) v[i] = k[i].getValue();
        h.mValues = v; h.mType = k.length > 0 ? k[0].getType() : float.class;
        return h;
    }
    public static PropertyValuesHolder ofKeyframe(Property p, Keyframe... k) { PropertyValuesHolder h = ofKeyframe(p.getName(), k); h.mProperty = p; return h; }
    public static PropertyValuesHolder ofMultiFloat(String name, float[][] v) { return ofFloat(name, v.length > 0 ? v[0] : new float[0]); }
    public void setFloatValues(float... v) { mType = float.class; mValues = new Object[v.length]; for (int i = 0; i < v.length; i++) mValues[i] = v[i]; }
    public void setIntValues(int... v) { mType = int.class; mValues = new Object[v.length]; for (int i = 0; i < v.length; i++) mValues[i] = v[i]; }
    public void setObjectValues(Object... v) { mType = v.length > 0 && v[0] != null ? v[0].getClass() : Object.class; mValues = v; }
    public void setEvaluator(TypeEvaluator e) { mEvaluator = e; }
    public void setPropertyName(String n) { mName = n; }
    public String getPropertyName() { return mName; }
    public void setProperty(Property p) { mProperty = p; }
    /* A float's or an int's holder gives 0 until it is first worked out, as Android's Float- and IntPropertyValuesHolder: never null. */
    public Object getAnimatedValue() {
        if (mAnimated == null && mType == float.class) return 0f;
        if (mAnimated == null && mType == int.class) return 0;
        return mAnimated;
    }

    void calculate(float f) {
        if (mPath != null) { Object point = pathPoint(f); mAnimated = mConverter != null ? mConverter.convert(point) : point; return; }
        calculateValue(f);
        if (mConverter != null && mAnimated != null) mAnimated = mConverter.convert(mAnimated);
    }
    /* The point of the path at that fraction of its length, between the two points of Path.approximate around it. */
    private android.graphics.PointF pathPoint(float f) {
        int n = mPath.length / 3, i = 1;
        if (f <= 0) return new android.graphics.PointF(mPath[1], mPath[2]);
        if (f >= 1) return new android.graphics.PointF(mPath[3 * n - 2], mPath[3 * n - 1]);
        while (i < n - 1 && mPath[3 * i] < f) i++;
        float f0 = mPath[3 * (i - 1)], f1 = mPath[3 * i], t = f1 > f0 ? (f - f0) / (f1 - f0) : 0;
        return new android.graphics.PointF(mPath[3 * i - 2] + t * (mPath[3 * i + 1] - mPath[3 * i - 2]), mPath[3 * i - 1] + t * (mPath[3 * i + 2] - mPath[3 * i - 1]));
    }
    private void calculateValue(float f) {
        if (mValues == null || mValues.length == 0) return;
        if (mValues.length == 1) { mAnimated = mValues[0]; return; }
        float scaled = f * (mValues.length - 1);
        int i = Math.max(0, Math.min(mValues.length - 2, (int) Math.floor(scaled)));
        float local = scaled - i;
        Object a = mValues[i], b = mValues[i + 1];
        if (mEvaluator != null) mAnimated = mEvaluator.evaluate(local, a, b);
        else if (a instanceof Float) mAnimated = (Float) a + local * ((Float) b - (Float) a);
        else if (a instanceof Integer) mAnimated = (int) ((Integer) a + local * ((Integer) b - (Integer) a));
        else mAnimated = local < 1 ? a : b;
    }
    private static String setterName(String prefix, String n) { return prefix + Character.toUpperCase(n.charAt(0)) + n.substring(1); }
    private Method find(Class<?> c, String name, Class<?>... args) {
        for (Class<?> k = c; k != null; k = k.getSuperclass()) {
            try { Method m = k.getDeclaredMethod(name, args); m.setAccessible(true); return m; } catch (NoSuchMethodException e) {}
        }
        try { return c.getMethod(name, args); } catch (NoSuchMethodException e) { return null; }
    }
    private void bind(Object target) {
        if (mBoundClass == target.getClass() || mProperty != null || mName == null) return;
        mBoundClass = target.getClass();
        Class<?> t = mConverter != null && mConverter.getTargetType() != null ? mConverter.getTargetType() : mType;
        t = t == Float.class ? float.class : t == Integer.class ? int.class : t;
        mSetter = find(mBoundClass, setterName("set", mName), t);
        if (mSetter == null && t == float.class) mSetter = find(mBoundClass, setterName("set", mName), Float.class);
        if (mSetter == null && t == int.class) mSetter = find(mBoundClass, setterName("set", mName), Integer.class);
        if (mSetter == null) mSetter = find(mBoundClass, setterName("set", mName), Object.class);
        mGetter = find(mBoundClass, setterName("get", mName));
    }
    @SuppressWarnings("unchecked")
    void setupStart(Object target) {
        if (target == null || mPath != null || mConverter != null || mValues == null || mValues.length != 1) return;
        Object start = null;
        try {
            if (mProperty != null) start = mProperty.get(target);
            else { bind(target); if (mGetter != null) start = mGetter.invoke(target); }
        } catch (Exception e) {}
        if (start != null) mValues = new Object[] { start, mValues[0] };
    }
    @SuppressWarnings("unchecked")
    void apply(Object target) {
        if (target == null || mAnimated == null) return;
        try {
            if (mProperty != null) mProperty.set(target, mAnimated);
            else { bind(target); if (mSetter != null) mSetter.invoke(target, mAnimated); }
        } catch (Exception e) { android.util.Log.w("PropertyValuesHolder", "cannot set " + mName + " on " + target.getClass().getName(), e); }
    }
    /*
     * A holder whose values are converted before they are set, and one that follows a path, as Android's: its points
     * (PointF) converted to the property's type. AndroidX's transitions (ChangeBounds, ChangeTransform, ArcMotion) animate a
     * view's position along a path so, and these answered null: 99 of 205 apps (stubaudit, 2026-11-23).
     */
    public static PropertyValuesHolder ofObject(Property p, TypeConverter c, TypeEvaluator e, Object... v) { PropertyValuesHolder h = ofObject(p, e, v); h.mConverter = c; return h; }
    public static PropertyValuesHolder ofObject(Property p, TypeConverter c, android.graphics.Path path) { return onPath(new PropertyValuesHolder(p), c, path); }
    public static PropertyValuesHolder ofObject(String name, TypeConverter c, android.graphics.Path path) { return onPath(new PropertyValuesHolder(name), c, path); }
    static PropertyValuesHolder onPath(PropertyValuesHolder h, TypeConverter c, android.graphics.Path path) {
        h.mPath = path.approximate(0.5f);
        h.mType = android.graphics.PointF.class;
        h.mConverter = c;
        return h;
    }
    public void setConverter(TypeConverter c) { mConverter = c; }
    /* The type of the values before they are converted. */
    public Class getValueType() { return mType; }
    @Override public PropertyValuesHolder clone() { try { PropertyValuesHolder h = (PropertyValuesHolder) super.clone(); h.mValues = mValues == null ? null : mValues.clone(); return h; } catch (CloneNotSupportedException e) { throw new AssertionError(); } }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static android.animation.PropertyValuesHolder ofMultiFloat(java.lang.String p0, android.animation.TypeConverter p1, android.animation.TypeEvaluator p2, android.animation.Keyframe[] p3) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiFloat(java.lang.String p0, android.animation.TypeConverter p1, android.animation.TypeEvaluator p2, java.lang.Object[] p3) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiFloat(java.lang.String p0, android.graphics.Path p1) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiInt(java.lang.String p0, android.animation.TypeConverter p1, android.animation.TypeEvaluator p2, android.animation.Keyframe[] p3) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiInt(java.lang.String p0, android.animation.TypeConverter p1, android.animation.TypeEvaluator p2, java.lang.Object[] p3) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiInt(java.lang.String p0, android.graphics.Path p1) { return null; }
    public static android.animation.PropertyValuesHolder ofMultiInt(java.lang.String p0, int[][] p1) { return null; }
    public void getPropertyValues(android.animation.PropertyValuesHolder.PropertyValues p0) {}
    public void setKeyframes(android.animation.Keyframe[] p0) {}
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static class PropertyValues {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public android.animation.PropertyValuesHolder.PropertyValues.DataSource dataSource;
        public java.lang.Object endValue;
        public java.lang.String propertyName;
        public java.lang.Object startValue;
        public java.lang.Class type;
        public PropertyValues() {}
        public interface DataSource {
            java.lang.Object getValueAtFraction(float p0);
        }
    }
    // ---- end of generated nested classes
}
