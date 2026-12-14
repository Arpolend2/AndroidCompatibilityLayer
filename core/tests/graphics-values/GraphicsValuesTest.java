import android.content.pm.FeatureInfo;
import android.graphics.BlendMode;
import android.graphics.BlendModeColorFilter;
import android.graphics.Insets;
import android.graphics.Rect;

public final class GraphicsValuesTest {
    public static void main(String[] args) {
        Rect original = new Rect(-17, 1, 21, 100);
        Rect rect = Rect.copyOrNull(Rect.unflattenFromString(original.flattenToString()));
        if (!original.equals(rect) || Rect.copyOrNull(null) != null
                || Rect.unflattenFromString("1 2 3") != null
                || Rect.unflattenFromString("1 2 3 2147483648") != null)
            throw new AssertionError("rectangle text parsing");
        rect.inset(new Rect(Insets.of(2, 3, 5, 6)));
        rect.intersectUnchecked(new Rect(-10, 0, 100, 90));
        if (!rect.equals(new Rect(-10, 4, 16, 90)) || original.left != -17)
            throw new AssertionError("rectangle copy or edge operations: " + rect);

        FeatureInfo feature = new FeatureInfo();
        feature.name = "test";
        feature.reqGlEsVersion = 0x30002;
        feature.version = 17;
        feature.flags = FeatureInfo.FLAG_REQUIRED;
        FeatureInfo copy = new FeatureInfo(feature);
        feature.version++;
        if (!"3.2".equals(copy.getGlEsVersion()) || !"test".equals(copy.name)
                || copy.version != 17 || copy.flags != FeatureInfo.FLAG_REQUIRED)
            throw new AssertionError("feature copy lost its declared metadata");
        if (new BlendModeColorFilter(0xff00ff00, BlendMode.MULTIPLY).getMode() != BlendMode.MULTIPLY)
            throw new AssertionError("blend mode lost");
    }
}
