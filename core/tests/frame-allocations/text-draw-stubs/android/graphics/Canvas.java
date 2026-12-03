package android.graphics;

import java.util.ArrayList;
import java.util.List;
import megler.Gfx;

public class Canvas {
    public final List<String> operations = new ArrayList<String>();
    public boolean clipped;
    public final Rect clip = new Rect();
    public boolean getClipBounds(Rect bounds) { bounds.set(clip.left, clip.top, clip.right, clip.bottom); return clipped; }
    public void translate(float x, float y) {}
    public void drawPath(Path path, Paint paint) {}
    public void drawRect(float l, float t, float r, float b, Paint paint) { operations.add("rect:" + l + ":" + r + ":" + paint.getColor()); }
    public void drawText(String s, int start, int end, float x, float y, Paint paint) {
        float width = Gfx.shapeDraw(s, start, end, paint.mP);
        operations.add("text:" + s.substring(start, end) + ":" + x + ":" + y + ":" + width + ":" + paint.getTextSize());
    }
}
