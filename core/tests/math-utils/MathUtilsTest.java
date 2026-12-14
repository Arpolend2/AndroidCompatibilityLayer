import android.graphics.Rect;
import android.util.MathUtils;

public final class MathUtilsTest {
    private static void check(float actual, float expected) {
        if (!(Math.abs(actual - expected) < 0.00001f))
            throw new AssertionError("Expected " + expected + ", got " + actual);
    }

    public static void main(String[] args) throws Exception {
        check(MathUtils.sqrt(MathUtils.norm(10f, 90f, 30f)), 0.5f);
        check(MathUtils.log(MathUtils.exp(2f)), 2f);
        check(MathUtils.map(10f, 30f, -10f, 10f, 15f), -5f);
        check(MathUtils.constrainedMap(-10f, 10f, 10f, 30f, 100f), 10f);
        check(MathUtils.lerpDeg(350f, 10f, 0.5f), 360f);
        check(MathUtils.lerpDeg(10f, 350f, 0.5f), 0f);
        check(MathUtils.dist(4f, 5f, 1f, 0f, 2f, 1f), 5f);
        check(MathUtils.addOrThrow(Integer.MIN_VALUE, Integer.MAX_VALUE), -1f);
        try {
            MathUtils.addOrThrow(Integer.MAX_VALUE, 1);
            throw new AssertionError("addition wrapped instead of throwing");
        } catch (IllegalArgumentException expected) {}
        Rect rect = new Rect(-4, 2, 8, 8);
        MathUtils.fitRect(rect, 24);
        if (rect.left != -8 || rect.top != 4 || rect.right != 16 || rect.bottom != 16)
            throw new AssertionError("fitRect changed origin or aspect ratio: " + rect);
        if (MathUtils.class.getMethod("max", int.class, int.class).getReturnType() != float.class)
            throw new AssertionError("integer-argument max lost its existing guest descriptor");
    }
}
