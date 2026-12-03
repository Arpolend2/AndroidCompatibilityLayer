package android.graphics;

public final class RenderNodeLayerColorTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static int[] pushLayerPaint(Paint paint) {
        RenderNode node = new RenderNode("Compose graphics layer");
        node.setUseCompositingLayer(true, paint);
        RenderNode.meglerSyncAll();
        int[] sent = megler.Gfx.lastLayerPaint;
        check(sent != null, "layer paint is sent to the renderer");
        return sent;
    }

    public static void main(String[] args) {
        int color = 0x804080C0;
        Paint paint = new Paint();
        paint.setColorFilter(new BlendModeColorFilter(color, BlendMode.SRC_IN));
        int mode = paint.mP[Paint.P_CFMODE];
        int[] sent = pushLayerPaint(paint);
        check(sent[Paint.P_CFCOLOR] == color,
                "Compose graphics-layer BlendModeColorFilter retains its color and alpha");
        check(sent[Paint.P_CFMODE] == mode, "the native renderer receives the original blend mode");
        check(paint.mP[Paint.P_CFCOLOR] == color && paint.mP[Paint.P_CFMODE] == mode,
                "the caller's filter color and mode remain unchanged");

        color = 0x804080C0;
        paint.setColorFilter(new PorterDuffColorFilter(color, PorterDuff.Mode.SRC_IN));
        check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == color,
                "legacy PorterDuff tint filters retain their original color");

        paint.setColorFilter(null);
        paint.mP[Paint.P_CFCOLOR] = 0xFF112233;
        int[] original = paint.mP.clone();
        check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == original[Paint.P_CFCOLOR],
                "a layer without a color filter is passed through unchanged");
        check(java.util.Arrays.equals(paint.mP, original), "layer serialization does not mutate Paint");

        color = 0x00112233;
        paint.setColorFilter(new BlendModeColorFilter(color, BlendMode.SRC_IN));
        check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == color, "a fully transparent tint remains transparent");

        for (int black : new int[] { 0xFF000000, 0x80000000 }) {
            paint.setColorFilter(new BlendModeColorFilter(black, BlendMode.SRC_IN));
            check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == black,
                    "black graphics-layer filters retain their color and alpha");
        }

        color = 0xFF22AA44;
        paint.setColorFilter(new LightingColorFilter(color, 0x00101010));
        check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == color, "non-tint lighting filters keep their original color");

        megler.Native.selectedAccent = 0;
        paint.setColorFilter(new BlendModeColorFilter(0xFF00FF00, BlendMode.SRC_IN));
        check(pushLayerPaint(paint)[Paint.P_CFCOLOR] == 0xFF00FF00,
                "the original color remains when Aurora has no selected accent");
        System.out.println("RenderNodeLayerColorTest passed");
    }
}
