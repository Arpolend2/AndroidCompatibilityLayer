package android.graphics;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public final class RegionTest {
    public static void main(String[] args) {
        holeLeavesFrame();
        unionRestoresSingleRectangle();
        xorKeepsOnlyOneCover();
        rectAndRegionOperands();
        queriesAndTransforms();
        composeFindsEveryUncoveredNode();
        System.out.println("Region OK");
    }

    private static void holeLeavesFrame() {
        Region frame = new Region(0, 0, 100, 100);
        check(frame.op(new Rect(25, 25, 75, 75), Region.Op.DIFFERENCE), "difference keeps a frame");
        check(rects(frame).equals("(0,0,100,25)(0,25,25,75)(75,25,100,75)(0,75,100,100)"), "frame rectangles " + rects(frame));
        check(frame.isComplex() && !frame.isRect(), "frame is complex");
        check(frame.getBounds().equals(new Rect(0, 0, 100, 100)), "frame bounds");
        check(frame.contains(10, 50) && !frame.contains(50, 50) && !frame.contains(100, 50), "frame contains");
        check(!frame.quickContains(10, 10, 20, 20), "complex region never quick-contains");
        Path path = new Path();
        check(frame.getBoundaryPath(path) && !path.isEmpty(), "boundary path of frame");
        check(!new Region().getBoundaryPath(new Path()), "empty region has no boundary");
    }

    private static void unionRestoresSingleRectangle() {
        Region frame = new Region(0, 0, 100, 100);
        frame.op(25, 25, 75, 75, Region.Op.DIFFERENCE);
        Region copy = new Region(frame);
        check(frame.op(new Region(25, 25, 75, 75), Region.Op.UNION), "union is not empty");
        check(frame.isRect() && frame.equals(new Region(0, 0, 100, 100)), "touching bands merge " + frame);
        check(frame.hashCode() == new Region(0, 0, 100, 100).hashCode(), "equal regions hash alike");
        check(copy.isComplex(), "a copy is not changed by later operations");
        Region stacked = new Region(0, 0, 50, 10);
        stacked.union(new Rect(0, 10, 50, 20));
        check(stacked.isRect() && stacked.equals(new Region(0, 0, 50, 20)), "stacked rectangles merge " + stacked);
    }

    private static void xorKeepsOnlyOneCover() {
        Region region = new Region(0, 0, 10, 10);
        region.op(new Rect(5, 5, 15, 15), Region.Op.XOR);
        check(rects(region).equals("(0,0,10,5)(0,5,5,10)(10,5,15,10)(5,10,15,15)"), "xor rectangles " + rects(region));
        check(!region.contains(7, 7) && region.contains(2, 7) && region.contains(12, 7), "xor drops the overlap");
        Region same = new Region(0, 0, 10, 10);
        check(!same.op(new Rect(0, 0, 10, 10), Region.Op.XOR) && same.isEmpty(), "xor with itself is empty");
    }

    private static void rectAndRegionOperands() {
        Region target = new Region();
        Region space = new Region(0, 0, 100, 100);
        check(!target.op(new Rect(200, 200, 300, 300), space, Region.Op.INTERSECT) && target.isEmpty(), "disjoint intersect");
        check(target.op(new Rect(0, 0, 40, 100), space, Region.Op.REVERSE_DIFFERENCE), "region minus rect");
        check(target.equals(new Region(40, 0, 100, 100)), "reverse difference removes the rect " + target);
        check(!target.op(new Rect(0, 0, 40, 100), space, Region.Op.DIFFERENCE) && target.equals(new Region()), "rect inside region leaves nothing");
        Region left = new Region(0, 0, 60, 60), right = new Region(40, 40, 100, 100);
        check(target.op(left, right, Region.Op.INTERSECT) && target.equals(new Region(40, 40, 60, 60)), "region intersect");
        check(target.op(left, right, Region.Op.REPLACE) && target.equals(right), "replace takes second region");
        check(target.op(left, new Region(), Region.Op.UNION) && target.equals(left), "union with empty region");
        check(!target.op(new Region(), right, Region.Op.DIFFERENCE), "empty minus region");
        check(!new Region().op(5, 5, 5, 10, Region.Op.UNION), "inverted rectangle is empty");
    }

    private static void queriesAndTransforms() {
        Region region = new Region(10, 20, 30, 40);
        check(region.quickContains(new Rect(12, 22, 28, 38)) && !region.quickContains(5, 22, 28, 38), "quick contains");
        check(region.quickReject(30, 20, 40, 40) && !region.quickReject(new Rect(29, 39, 50, 50)), "quick reject");
        check(region.quickReject(new Region()) && new Region().quickReject(region), "empty regions reject");
        Region moved = new Region();
        region.translate(5, -5, moved);
        check(moved.equals(new Region(15, 15, 35, 35)) && region.equals(new Region(10, 20, 30, 40)), "translate into destination");
        region.translate(-10, -20);
        check(region.equals(new Region(0, 0, 20, 20)), "translate in place");
        region.op(10, 10, 20, 20, Region.Op.DIFFERENCE);
        region.scale(0.5f);
        check(rects(region).equals("(0,0,10,5)(0,5,5,10)"), "scale halves every rectangle " + rects(region));
        Rect bounds = new Rect(1, 2, 3, 4);
        check(!new Region().getBounds(bounds) && bounds.isEmpty(), "empty bounds");
        RegionIterator iterator = new RegionIterator(region);
        region.setEmpty();
        Rect r = new Rect();
        check(iterator.next(r) && r.equals(new Rect(0, 0, 10, 5)), "iterator keeps its snapshot");
        check(iterator.next(r) && !iterator.next(r), "iterator ends");
        try {
            new RegionIterator(new Region(0, 0, 1, 1)).next(null);
            throw new AssertionError("iterator accepted a null rectangle");
        } catch (NullPointerException expected) {
        }
    }

    /** Repeats the walk AndroidComposeViewAccessibilityDelegateCompat uses to pick the nodes it reports. */
    private static void composeFindsEveryUncoveredNode() {
        Node root = new Node(-1, 0, 0, 800, 480, false);
        Node card = root.add(new Node(1, 100, 80, 700, 400, false));
        card.add(new Node(2, 130, 100, 670, 140, true));
        card.add(new Node(3, 130, 150, 670, 250, true));
        Node dismiss = card.add(new Node(4, 400, 320, 520, 380, true));
        dismiss.add(new Node(5, 420, 335, 500, 365, true));
        Node confirm = card.add(new Node(6, 540, 320, 680, 380, true));
        confirm.add(new Node(7, 560, 335, 660, 365, true));
        card.add(new Node(8, 130, 160, 300, 200, true));
        card.add(new Node(9, 120, 150, 680, 260, true));
        Map<Integer, Rect> nodes = new LinkedHashMap<>();
        Region space = new Region(root.bounds);
        walk(root, root, space, new Region(), nodes);
        check(nodes.keySet().toString().equals("[-1, 1, 9, 6, 7, 4, 5, 2]"), "compose nodes " + nodes.keySet());
        check(nodes.get(4).equals(new Rect(400, 320, 520, 380)), "button keeps its bounds");
        check(!nodes.containsKey(3) && !nodes.containsKey(8), "covered nodes are dropped");
    }

    private static void walk(Node root, Node node, Region space, Region region, Map<Integer, Rect> nodes) {
        if (space.isEmpty()) return;
        region.set(node.bounds);
        if (region.op(space, region, Region.Op.INTERSECT)) {
            nodes.put(node.id, region.getBounds());
            for (int i = node.children.size() - 1; i >= 0; i--) walk(root, node.children.get(i), space, region, nodes);
            if (node.important) space.op(node.bounds, space, Region.Op.REVERSE_DIFFERENCE);
        } else if (node == root) {
            nodes.put(node.id, new Rect(node.bounds));
        }
    }

    private static final class Node {
        final int id;
        final Rect bounds;
        final boolean important;
        final List<Node> children = new ArrayList<>();
        Node(int id, int l, int t, int r, int b, boolean important) {
            this.id = id;
            bounds = new Rect(l, t, r, b);
            this.important = important;
        }
        Node add(Node child) { children.add(child); return child; }
    }

    private static String rects(Region region) {
        StringBuilder text = new StringBuilder();
        RegionIterator iterator = new RegionIterator(region);
        Rect r = new Rect();
        while (iterator.next(r)) text.append('(').append(r.left).append(',').append(r.top).append(',').append(r.right).append(',').append(r.bottom).append(')');
        return text.toString();
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
}
