package androidx.compose.ui.platform;

import android.content.Context;
import android.graphics.Rect;
import android.os.Bundle;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;

public final class AndroidComposeView extends View {
    public static final class LayoutId {
        private final String id;
        LayoutId(String id) { this.id = id; }
        public Object getLayoutId() { return id; }
    }

    public static final class Coordinator {
        private final LayoutId id;
        Coordinator(String id) { this.id = id == null ? null : new LayoutId(id); }
        public Object getParentData() { return id; }
    }

    public static final class Coordinates {
        public float x, y, scale = 1;
        public int width, height;
        public boolean clipped;
        public Coordinates parent;
        Coordinates(float x, float y, int width, int height) {
            this.x = x; this.y = y; this.width = width; this.height = height;
        }
        public boolean isAttached() { return true; }
        public Coordinates getParentCoordinates() { return parent; }
        public Bounds localBoundingBoxOf(Coordinates source, boolean clip) {
            return new Bounds(source.x, source.y, source.x + source.width - (clip && source.clipped ? 4 : 0),
                    source.y + source.height);
        }
        public long localToRoot(long offset) {
            float localX = Float.intBitsToFloat((int) (offset >> 32));
            float localY = Float.intBitsToFloat((int) offset);
            return ((long) Float.floatToRawIntBits(x + scale * localX) << 32)
                    | (Float.floatToRawIntBits(y + scale * localY) & 0xffffffffL);
        }
    }

    public static final class Bounds {
        private final float left, top, right, bottom;
        Bounds(float left, float top, float right, float bottom) {
            this.left = left; this.top = top; this.right = right; this.bottom = bottom;
        }
        public float getLeft() { return left; }
        public float getTop() { return top; }
        public float getRight() { return right; }
        public float getBottom() { return bottom; }
    }

    public static final class LayoutNode {
        public final List<LayoutNode> children = new ArrayList<>();
        public final int semanticsId;
        public final Coordinator coordinator;
        public final Coordinates coordinates;
        public int width, height;
        public boolean placed = true;
        public LayoutNode(int id, String layoutId, int x, int y, int width, int height) {
            semanticsId = id;
            coordinator = new Coordinator(layoutId);
            coordinates = new Coordinates(x, y, width, height);
            this.width = width;
            this.height = height;
        }
        public List<LayoutNode> getChildren$ui_release() { return children; }
        public Coordinator getOuterCoordinator$ui_release() { return coordinator; }
        public Coordinates getCoordinates() { return coordinates; }
        public int getSemanticsId() { return semanticsId; }
        public int getWidth() { return width; }
        public int getHeight() { return height; }
        public boolean isPlaced() { return placed; }
    }

    public final class Provider extends AccessibilityNodeProvider {
        public final HashMap<Integer, AccessibilityNodeInfo> nodes = new HashMap<>();
        public int clicked = -1;
        public boolean accept = true;
        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) { return nodes.get(id); }
        @Override public boolean performAction(int id, int action, Bundle arguments) {
            if (!accept || action != AccessibilityNodeInfo.ACTION_CLICK) return false;
            clicked = id;
            return true;
        }
        public AccessibilityNodeInfo add(int id, String label, Rect bounds, boolean clickable) {
            AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(AndroidComposeView.this, id);
            info.setVisibleToUser(true);
            info.setEnabled(true);
            info.setBoundsInScreen(bounds);
            if (clickable) {
                info.setContentDescription(label);
                info.setClickable(true);
                info.addAction(AccessibilityNodeInfo.ACTION_CLICK);
            } else info.setText(label);
            nodes.put(id, info);
            return info;
        }
        public void addToRoot(int id) {
            AccessibilityNodeInfo rootInfo = nodes.get(HOST_VIEW_ID);
            if (rootInfo == null) {
                rootInfo = AccessibilityNodeInfo.obtain(AndroidComposeView.this, HOST_VIEW_ID);
                rootInfo.setVisibleToUser(true);
                nodes.put(HOST_VIEW_ID, rootInfo);
            }
            rootInfo.addChild(AndroidComposeView.this, id);
        }
        public void removeFromRoot(int id) {
            nodes.get(HOST_VIEW_ID).removeChild(AndroidComposeView.this, id);
            nodes.remove(id);
        }
    }

    public final LayoutNode root;
    public final Provider provider = new Provider();

    public AndroidComposeView(Context context, int width, int height) {
        super(context);
        root = new LayoutNode(1, null, 0, 0, width, height);
    }
    public LayoutNode getRoot() { return root; }
    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() { return provider; }
}
