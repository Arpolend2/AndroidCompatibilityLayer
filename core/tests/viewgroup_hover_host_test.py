"""Exercise the merged hover dispatch against drawing order and child mutation."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/framework-overlay/android/view/ViewGroup.java").read_text(encoding="utf-8")
hover = source[source.index("    private java.util.ArrayList<View> mHoverChildren"):
               source.index("    private static final float[] sPt")]
order = source[source.index("    private View[] meglerTouchOrder()"):
               source.index("    private boolean dispatchToChild(")]
prefix = r"""
import java.util.*;
class MotionEvent {
    static final int ACTION_HOVER_ENTER = 9, ACTION_HOVER_MOVE = 7, ACTION_HOVER_EXIT = 10;
    int action;
    MotionEvent(int action) { this.action = action; }
    static MotionEvent obtain(MotionEvent e) { return new MotionEvent(e.action); }
    int getActionMasked() { return action; }
    void setAction(int action) { this.action = action; }
    float getX() { return 1; }
    float getY() { return 1; }
}
class View {
    static final int VISIBLE = 0;
    ViewGroup mParent;
    float z;
    final ArrayList<Integer> events = new ArrayList<>();
    boolean consume = true;
    Runnable hook;
    int getVisibility() { return VISIBLE; }
    Object getAnimation() { return null; }
    float getZ() { return z; }
    boolean dispatchGenericMotionEvent(MotionEvent e) {
        events.add(e.action);
        if (hook != null) hook.run();
        return consume;
    }
    public boolean dispatchHoverEvent(MotionEvent e) { events.add(e.action); return consume; }
}
class ViewGroup extends View {
    View[] mChildren;
    int mChildrenCount;
    boolean custom;
    boolean onInterceptHoverEvent(MotionEvent e) { return false; }
    MotionEvent toChild(MotionEvent e, View child) { return MotionEvent.obtain(e); }
    boolean isTransformedTouchPointInView(float x, float y, View child, Object out) { return true; }
    boolean isChildrenDrawingOrderEnabled() { return custom; }
    int getChildDrawingOrder(int n, int i) { return n - 1 - i; }
    void children(View... views) {
        mChildren = views;
        mChildrenCount = views.length;
        for (View v : views) v.mParent = this;
    }
"""
suffix = r"""
    static void check(boolean b, String message) { if (!b) throw new AssertionError(message); }
    static void send(ViewGroup group, int action) { group.dispatchHoverEvent(new MotionEvent(action)); }
    public static void main(String[] args) {
        ViewGroup group = new ViewGroup();
        View lower = new View(), upper = new View();
        group.children(lower, upper); lower.z = 2;
        send(group, MotionEvent.ACTION_HOVER_MOVE);
        check(lower.events.equals(Arrays.asList(9, 7)) && upper.events.isEmpty(), "higher Z receives hover");
        lower.z = 0; upper.z = 3;
        send(group, MotionEvent.ACTION_HOVER_MOVE);
        check(lower.events.equals(Arrays.asList(9, 7, 10)) && upper.events.equals(Arrays.asList(9, 7)),
              "changed Z sends exit and enters new target");
        send(group, MotionEvent.ACTION_HOVER_EXIT);
        check(upper.events.equals(Arrays.asList(9, 7, 10)), "target receives hover exit");

        group = new ViewGroup(); lower = new View(); upper = new View();
        group.custom = true; group.children(lower, upper);
        send(group, MotionEvent.ACTION_HOVER_MOVE);
        check(lower.events.equals(Arrays.asList(9, 7)) && upper.events.isEmpty(), "custom drawing order");

        group = new ViewGroup(); lower = new View(); upper = new View();
        group.children(lower, upper); upper.consume = false;
        final View removed = lower;
        upper.hook = () -> removed.mParent = null;
        send(group, MotionEvent.ACTION_HOVER_MOVE);
        check(lower.events.isEmpty(), "detached child must not receive hover");
        System.out.println("viewgroup hover ordering: passed");
    }
}
"""
(out / "ViewGroup.java").write_text(prefix + hover + order + suffix, encoding="utf-8")
subprocess.run(["javac", "-d", str(out), str(out / "ViewGroup.java")], check=True)
subprocess.run(["java", "-cp", str(out), "ViewGroup"], check=True)
