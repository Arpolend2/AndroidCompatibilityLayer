package megler;

import java.awt.Font;
import java.awt.font.FontRenderContext;
import java.awt.font.LineMetrics;
import java.awt.font.TextAttribute;
import java.awt.font.TextLayout;
import java.awt.geom.AffineTransform;
import java.util.HashMap;
import java.util.Map;

/** Host-only shaping provider; does not represent the device's Aurora theme font. */
public final class Gfx {
    private static final FontRenderContext CONTEXT = new FontRenderContext(null, true, true);
    public static int measureCalls, drawCalls;

    private static Font font(int[] paint) {
        Map<TextAttribute, Object> attrs = new HashMap<TextAttribute, Object>();
        attrs.put(TextAttribute.FAMILY, Font.SANS_SERIF);
        attrs.put(TextAttribute.SIZE, Float.intBitsToFloat(paint[6]));
        attrs.put(TextAttribute.TRACKING, Float.intBitsToFloat(paint[15]));
        attrs.put(TextAttribute.TRANSFORM, AffineTransform.getScaleInstance(Float.intBitsToFloat(paint[13]), 1));
        if ((paint[3] & 4) != 0) attrs.put(TextAttribute.WEIGHT, TextAttribute.WEIGHT_BOLD);
        return new Font(attrs);
    }

    public static float txMeasure(String text, int start, int end, int[] paint, long face) {
        measureCalls++;
        return shape(text, start, end, paint);
    }

    public static float shapeDraw(String text, int start, int end, int[] paint) {
        drawCalls++;
        return shape(text, start, end, paint);
    }

    private static float shape(String text, int start, int end, int[] paint) {
        return start == end ? 0 : new TextLayout(text.substring(start, end), font(paint), CONTEXT).getAdvance();
    }

    public static float txMetrics(int[] paint, long face, float[] out) {
        LineMetrics m = font(paint).getLineMetrics("Ag", CONTEXT);
        out[0] = out[1] = -m.getAscent();
        out[2] = out[3] = m.getDescent();
        out[4] = m.getLeading();
        return m.getHeight();
    }

    public static int txBreak(String text, int start, int end, float width, int[] paint, long face, boolean words) {
        int lastSpace = -1;
        for (int i = start; i < end; i++) {
            if (txMeasure(text, start, i + 1, paint, face) > width) {
                return words && lastSpace >= start ? lastSpace + 1 - start : i - start;
            }
            if (text.charAt(i) == ' ') lastSpace = i;
        }
        return end - start;
    }
}
