package megler;

import android.graphics.Rect;

public final class ComposeSemanticControlsTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        Rect visible = new Rect(0, 100, 1280, 800);
        Rect[] p = ComposeSemanticControls.placement(new Rect(200, 300, 252, 332), null, visible, 0, 100, 0, 0, null);
        check(p != null && p[0].equals(new Rect(200, 200, 252, 232)) && p[1].equals(p[0]), "control placed on the host");

        p = ComposeSemanticControls.placement(new Rect(200, 300, 252, 332), null, visible, 10, 100, 4, 6, null);
        check(p != null && p[0].equals(new Rect(194, 206, 246, 238)), "host location and scroll applied");

        Rect scroll = new Rect(0, 200, 1280, 700);
        check(ComposeSemanticControls.placement(new Rect(200, 300, 252, 332), scroll, visible, 0, 100, 0, 0, null) != null,
                "control inside its scrolling container");
        check(ComposeSemanticControls.whole(new Rect(200, 300, 252, 332), scroll, visible)
                && !ComposeSemanticControls.whole(new Rect(200, 200, 252, 232), scroll, visible),
                "whole size learnt only away from the edges");
        check(ComposeSemanticControls.placement(new Rect(200, 200, 252, 220), scroll, visible, 0, 100, 0, 0, null) == null,
                "control cut by an edge, its size unknown, left to Android");

        int[] known = {52, 32};
        p = ComposeSemanticControls.placement(new Rect(200, 200, 252, 220), scroll, visible, 0, 100, 0, 0, known);
        check(p != null && p[0].equals(new Rect(200, 88, 252, 120)) && p[1].equals(new Rect(200, 100, 252, 120)),
                "control cut by the container's top edge: whole size above, only its shown part drawn");
        p = ComposeSemanticControls.placement(new Rect(200, 690, 252, 700), scroll, visible, 0, 100, 0, 0, known);
        check(p != null && p[0].equals(new Rect(200, 590, 252, 622)) && p[1].equals(new Rect(200, 590, 252, 600)),
                "control cut by the container's bottom edge: whole size below");
        p = ComposeSemanticControls.placement(new Rect(1250, 300, 1302, 332), null, visible, 0, 100, 0, 0, known);
        check(p != null && p[0].equals(new Rect(1250, 200, 1302, 232)) && p[1].equals(new Rect(1250, 200, 1280, 232)),
                "control past the visible host's right edge clipped to it (landscape 1280x800)");
        check(ComposeSemanticControls.placement(new Rect(200, 300, 252, 332), new Rect(0, 310, 1280, 320), visible,
                0, 100, 0, 0, known) == null, "control cut on both sides left to Android");
        check(ComposeSemanticControls.placement(new Rect(200, 300, 200, 332), null, visible, 0, 100, 0, 0, known) == null,
                "empty control ignored");
        check(ComposeSemanticControls.placement(new Rect(200, 900, 252, 932), null, visible, 0, 100, 0, 0, known) == null,
                "control off the visible host ignored");

        java.util.List<Rect> placed = java.util.Arrays.asList(new Rect(0, 0, 50, 30), new Rect(0, 40, 50, 70));
        check(ComposeSemanticControls.clear(placed, new Rect(0, 80, 50, 110)), "separate control kept with the others");
        check(!ComposeSemanticControls.clear(placed, new Rect(40, 20, 90, 50)), "overlapping control alone left to Android");
        int[] g = ComposeSemanticControls.guessSize("android.widget.Switch", 52, 10);
        check(g[0] == 52 && g[1] == 32, "unseen switch cut at the bottom takes its whole height");
        g = ComposeSemanticControls.guessSize("android.widget.CheckBox", 20, 48);
        check(g[0] == 48 && g[1] == 48, "unseen check box cut at the side is square");
        g = ComposeSemanticControls.guessSize("android.widget.ProgressBar", 600, 4);
        check(g[0] == 600 && g[1] == 4, "linear progress keeps its shown size");
        p = ComposeSemanticControls.placement(new Rect(200, 790, 252, 800), null, visible, 0, 100, 0, 0,
                ComposeSemanticControls.guessSize("android.widget.Switch", 52, 10));
        check(p != null && p[0].equals(new Rect(200, 690, 252, 722)) && p[1].equals(new Rect(200, 690, 252, 700)),
                "first switch scrolling in is placed whole from its guessed size");
        System.out.println("ComposeSemanticControlsTest passed");
    }
}
