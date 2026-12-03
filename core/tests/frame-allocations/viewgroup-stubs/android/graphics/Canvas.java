package android.graphics;

/** No native canvas allocation: this fixture measures only the real ViewGroup's child traversal. */
public class Canvas {
    public int save() { return 1; }
    public boolean clipRect(int left, int top, int right, int bottom) { return true; }
    public void restoreToCount(int count) {}
    public boolean drawAuroraNativeControl(int kind, float left, float top, float width, float height,
            float value, float secondary, int flags, int key) {
        throw new AssertionError("unexpected refresh control in child-order fixture");
    }
}
