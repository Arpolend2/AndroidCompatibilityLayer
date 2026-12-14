package android.graphics;
public class BlendModeColorFilter extends ColorFilter {
    private final BlendMode blendMode;
    public BlendModeColorFilter(int c, BlendMode m) { color = c; mode = m.n; blendMode = m; }
    public int getColor() { return color; }
    public BlendMode getMode() { return blendMode; }
}
