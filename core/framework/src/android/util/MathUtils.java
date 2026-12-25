package android.util;
/*
 * Android's hidden MathUtils, every member as Android's (12's, which has Android 9's and more). They were signatures alone,
 * each answering 0, and Android's own Settings (AOSP 9) said 0% under Display > Brightness level whatever the level: its
 * settingslib's BrightnessUtils.convertLinearToGamma is norm, sqrt and log.
 */
public final class MathUtils {
    private MathUtils() {}

    public static int constrain(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
    public static float constrain(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
    public static float lerp(float a, float b, float t) { return a + (b - a) * t; }
    public static float abs(float v) { return Math.abs(v); }
    public static float acos(float v) { return (float) Math.acos(v); }
    public static int addOrThrow(int a, int b) {
        long result = (long) a + b;
        if (result < Integer.MIN_VALUE || result > Integer.MAX_VALUE)
            throw new IllegalArgumentException("Addition overflow: " + a + " + " + b);
        return (int) result;
    }
    public static float asin(float v) { return (float) Math.asin(v); }
    public static float atan(float v) { return (float) Math.atan(v); }
    public static float atan2(float y, float x) { return (float) Math.atan2(y, x); }
    public static long constrain(long v, long lo, long hi) { return v < lo ? lo : v > hi ? hi : v; }
    public static float constrainedMap(float outLo, float outHi, float inLo, float inHi, float value) {
        return lerp(outLo, outHi, lerpInvSat(inLo, inHi, value));
    }
    public static float cross(float ax, float ay, float bx, float by) { return ax * by - ay * bx; }
    public static float degrees(float r) { return (float) Math.toDegrees(r); }
    public static float dist(float ax, float ay, float bx, float by) { return mag(bx - ax, by - ay); }
    public static float dist(float ax, float ay, float az, float bx, float by, float bz) {
        return mag(bx - ax, by - ay, bz - az);
    }
    public static float dot(float ax, float ay, float bx, float by) { return ax * bx + ay * by; }
    public static float exp(float v) { return (float) Math.exp(v); }
    public static void fitRect(android.graphics.Rect rect, int size) {
        if (rect.isEmpty()) return;
        float scale = size / (float) Math.max(rect.width(), rect.height());
        rect.set(Math.round(rect.left * scale), Math.round(rect.top * scale),
                 Math.round(rect.right * scale), Math.round(rect.bottom * scale));
    }
    public static float lerp(int a, int b, float t) { return lerp((float) a, (float) b, t); }
    public static float lerpDeg(float a, float b, float t) {
        float delta = (b - a) % 360f;
        if (delta < -180f) delta += 360f;
        if (delta >= 180f) delta -= 360f;
        return a + delta * t;
    }
    public static float lerpInv(float a, float b, float value) { return a == b ? 0f : norm(a, b, value); }
    public static float lerpInvSat(float a, float b, float value) { return saturate(lerpInv(a, b, value)); }
    public static float log(float v) { return (float) Math.log(v); }
    public static float mag(float x, float y) { return (float) Math.hypot(x, y); }
    public static float mag(float x, float y, float z) { return sqrt(sq(x) + sq(y) + sq(z)); }
    public static float map(float inLo, float inHi, float outLo, float outHi, float value) {
        return lerp(outLo, outHi, norm(inLo, inHi, value));
    }
    public static float max(float a, float b) { return a > b ? a : b; }
    public static float max(float a, float b, float c) { return max(max(a, b), c); }
    public static float max(int a, int b) { return Math.max(a, b); }
    public static float max(int a, int b, int c) { return Math.max(Math.max(a, b), c); }
    public static float min(float a, float b) { return a < b ? a : b; }
    public static float min(float a, float b, float c) { return min(min(a, b), c); }
    public static float min(int a, int b) { return Math.min(a, b); }
    public static float min(int a, int b, int c) { return Math.min(Math.min(a, b), c); }
    public static float norm(float a, float b, float value) { return (value - a) / (b - a); }
    public static float pow(float a, float b) { return (float) Math.pow(a, b); }
    public static float radians(float d) { return (float) Math.toRadians(d); }
    public static float saturate(float value) { return constrain(value, 0f, 1f); }
    public static float smoothStep(float a, float b, float value) { return saturate(norm(a, b, value)); }
    public static float sq(float v) { return v * v; }
    public static float sqrt(float v) { return (float) Math.sqrt(v); }
    public static float tan(float v) { return (float) Math.tan(v); }
}
