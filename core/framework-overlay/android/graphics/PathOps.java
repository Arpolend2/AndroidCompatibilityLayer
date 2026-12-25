// Megler: Path.op's difference, intersection and exclusive or done exactly (Path's overlay calls it), as Skia's PathOps does
// them for Android: what is inside the one path and the other, each by its own fill rule, decided band by band.
//
// Why. Lottie merges a shape's paths by Path.op (MergePathsContent: subtract, intersect, exclude), and Path.op did a
// rectangle's case alone: the rest was the even-odd sum of the two, or the path left as it was. VK's player button, a
// Lottie morph between play and pause, came out as one bar and a piece of the other.
//
// How. Both paths as polygons (their curves cut into short lines, megler.Gfx.pathSegments's stream measured as
// PathMeasure does); the plane cut into horizontal bands at every vertex and every crossing of two edges, so that within a
// band no two edges cross; in each band the edges ordered by where they are at its middle, and between each two the
// question asked of the operation -- inside the one (its winding or its crossings, as its fill type says) and the other.
// Each stretch inside is a trapezoid between two edges; a trapezoid below another between the same two edges continues
// it, so a shape comes out as one polygon a run of bands, not a strip a band. The answer is filled by the winding rule
// (its pieces do not overlap). Inverse fill types and paths of more than MAX_EDGES lines are left to Path's older way.
package android.graphics;

import java.util.ArrayList;
import java.util.Arrays;

final class PathOps {
    private PathOps() {}

    private static final int MAX_EDGES = 6000;
    private static final double EPS = 1e-9;

    /* A line of a polygon: from (x0, y0) to (x1, y1) with y0 < y1; dir +1 where the path went down, -1 up; which path. */
    private static final class Edge {
        double x0, y0, x1, y1;
        int dir;
        boolean b;
        double xAt(double y) { return y1 == y0 ? x0 : x0 + (x1 - x0) * (y - y0) / (y1 - y0); }
    }

    /* A run of trapezoids between the same two edges: its left side's points down, its right side's down. */
    private static final class Chain {
        Edge left, right;
        double lastY;
        final ArrayList<double[]> l = new ArrayList<>(), r = new ArrayList<>();
    }

    /** a op b as a path of its own; null where this cannot do it (Path then does as it did). */
    static Path op(Path a, Path b, Path.Op op) {
        if (a.isInverseFillType() || b.isInverseFillType()) return null;
        ArrayList<Edge> edges = new ArrayList<>();
        if (!edges(a, false, edges) || !edges(b, true, edges) || edges.size() > MAX_EDGES) return null;
        boolean aEvenOdd = a.getFillType() == Path.FillType.EVEN_ODD, bEvenOdd = b.getFillType() == Path.FillType.EVEN_ODD;
        Path out = new Path();
        if (edges.isEmpty()) return out;

        // The bands' bounds: every end of an edge and every crossing of two.
        int n = edges.size();
        double[] ys = new double[2 * n + 16];
        int ny = 0;
        for (Edge e : edges) {
            ys = room(ys, ny + 2);
            ys[ny++] = e.y0;
            ys[ny++] = e.y1;
        }
        Edge[] es = edges.toArray(new Edge[0]);
        Arrays.sort(es, (p, q) -> Double.compare(p.y0, q.y0));
        for (int i = 0; i < n; i++) {
            Edge p = es[i];
            for (int j = i + 1; j < n; j++) {
                Edge q = es[j];
                if (q.y0 >= p.y1) break;
                double y = crossing(p, q);
                if (!Double.isNaN(y)) {
                    ys = room(ys, ny + 1);
                    ys[ny++] = y;
                }
            }
        }
        Arrays.sort(ys, 0, ny);
        int m = 0;
        for (int i = 0; i < ny; i++) if (m == 0 || ys[i] - ys[m - 1] > EPS) ys[m++] = ys[i];

        ArrayList<Chain> open = new ArrayList<>(), next = new ArrayList<>();
        ArrayList<Edge> active = new ArrayList<>();
        int start = 0;
        for (int k = 0; k + 1 < m; k++) {
            double y0 = ys[k], y1 = ys[k + 1], ym = (y0 + y1) / 2;
            active.clear();
            while (start < n && es[start].y1 <= y0 + EPS) start++;
            for (int i = start; i < n && es[i].y0 < y1 - EPS; i++) {
                Edge e = es[i];
                if (e.y0 <= ym && e.y1 >= ym) active.add(e);
            }
            next.clear();
            if (!active.isEmpty()) {
                active.sort((p, q) -> Double.compare(p.xAt(ym), q.xAt(ym)));
                int wa = 0, wb = 0;
                Edge from = null;
                for (Edge e : active) {
                    boolean was = inside(op, aEvenOdd ? (wa & 1) != 0 : wa != 0, bEvenOdd ? (wb & 1) != 0 : wb != 0);
                    if (e.b) wb += e.dir; else wa += e.dir;
                    boolean now = inside(op, aEvenOdd ? (wa & 1) != 0 : wa != 0, bEvenOdd ? (wb & 1) != 0 : wb != 0);
                    if (!was && now) from = e;
                    else if (was && !now && from != null) {
                        trapezoid(from, e, y0, y1, open, next);
                        from = null;
                    }
                }
            }
            for (Chain c : open) emit(c, out);
            open.clear();
            open.addAll(next);
        }
        for (Chain c : open) emit(c, out);
        out.setFillType(Path.FillType.WINDING);
        return out;
    }

    private static boolean inside(Path.Op op, boolean a, boolean b) {
        switch (op) {
        case DIFFERENCE: return a && !b;
        case REVERSE_DIFFERENCE: return b && !a;
        case INTERSECT: return a && b;
        case XOR: return a != b;
        default: return a || b;
        }
    }

    /* The trapezoid between l and r in [y0, y1]: the run above between the same two continued, or a run begun. */
    private static void trapezoid(Edge l, Edge r, double y0, double y1, ArrayList<Chain> open, ArrayList<Chain> next) {
        double lx0 = l.xAt(y0), rx0 = r.xAt(y0), lx1 = l.xAt(y1), rx1 = r.xAt(y1);
        if (rx0 - lx0 <= EPS && rx1 - lx1 <= EPS) return;
        for (int i = 0; i < open.size(); i++) {
            Chain c = open.get(i);
            if (c.left == l && c.right == r && Math.abs(c.lastY - y0) <= EPS) {
                open.remove(i);
                c.l.add(new double[] { lx1, y1 });
                c.r.add(new double[] { rx1, y1 });
                c.lastY = y1;
                next.add(c);
                return;
            }
        }
        Chain c = new Chain();
        c.left = l;
        c.right = r;
        c.l.add(new double[] { lx0, y0 });
        c.l.add(new double[] { lx1, y1 });
        c.r.add(new double[] { rx0, y0 });
        c.r.add(new double[] { rx1, y1 });
        c.lastY = y1;
        next.add(c);
    }

    /* A run as one closed figure: down its left side, up its right. */
    private static void emit(Chain c, Path out) {
        double[] p = c.l.get(0);
        out.moveTo((float) p[0], (float) p[1]);
        for (int i = 1; i < c.l.size(); i++) out.lineTo((float) c.l.get(i)[0], (float) c.l.get(i)[1]);
        for (int i = c.r.size() - 1; i >= 0; i--) out.lineTo((float) c.r.get(i)[0], (float) c.r.get(i)[1]);
        out.close();
    }

    /* Where p and q cross strictly inside both (their y), NaN where they do not. */
    private static double crossing(Edge p, Edge q) {
        double dx1 = p.x1 - p.x0, dy1 = p.y1 - p.y0, dx2 = q.x1 - q.x0, dy2 = q.y1 - q.y0;
        double den = dx1 * dy2 - dy1 * dx2;
        if (Math.abs(den) < 1e-12) return Double.NaN;
        double t = ((q.x0 - p.x0) * dy2 - (q.y0 - p.y0) * dx2) / den;
        double u = ((q.x0 - p.x0) * dy1 - (q.y0 - p.y0) * dx1) / den;
        if (t <= 1e-9 || t >= 1 - 1e-9 || u <= 1e-9 || u >= 1 - 1e-9) return Double.NaN;
        return p.y0 + t * dy1;
    }

    private static double[] room(double[] a, int need) { return need <= a.length ? a : Arrays.copyOf(a, Math.max(need, a.length * 2)); }

    /* The path's figures as edges, every figure closed, its curves cut into lines. False where it cannot be read. */
    private static boolean edges(Path p, boolean b, ArrayList<Edge> out) {
        if (p.n == 0) return true;
        float[] s = megler.Gfx.pathSegments(p.ops, p.n);
        if (s == null) return true;
        double sx = 0, sy = 0, x = 0, y = 0;
        boolean started = false;
        int i = 0;
        while (i < s.length) {
            int verb = (int) s[i];
            if (verb == 0) {
                if (i + 2 >= s.length) return false;
                if (started) line(x, y, sx, sy, b, out);
                sx = x = s[i + 1];
                sy = y = s[i + 2];
                started = true;
                i += 3;
            } else if (verb == 1) {
                if (i + 2 >= s.length) return false;
                line(x, y, s[i + 1], s[i + 2], b, out);
                x = s[i + 1];
                y = s[i + 2];
                i += 3;
            } else if (verb == 2) {
                if (i + 4 >= s.length) return false;
                double[] c = { x, y, s[i + 1], s[i + 2], s[i + 3], s[i + 4] };
                curve(c, b, out);
                x = c[4];
                y = c[5];
                i += 5;
            } else if (verb == 3) {
                if (i + 6 >= s.length) return false;
                double[] c = { x, y, s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5], s[i + 6] };
                curve(c, b, out);
                x = c[6];
                y = c[7];
                i += 7;
            } else if (verb == 4) {
                if (started) line(x, y, sx, sy, b, out);
                x = sx;
                y = sy;
                started = false;
                i++;
            } else {
                return false;
            }
            if (out.size() > MAX_EDGES) return false;
        }
        if (started) line(x, y, sx, sy, b, out);
        return true;
    }

    /* A quad's or a cubic's points (x0 y0, the controls, the end) as lines, the more the longer it is. */
    private static void curve(double[] c, boolean b, ArrayList<Edge> out) {
        double poly = 0;
        for (int k = 2; k < c.length; k += 2) poly += Math.hypot(c[k] - c[k - 2], c[k + 1] - c[k - 1]);
        int steps = (int) Math.max(4, Math.min(128, Math.ceil(Math.sqrt(poly) * 3)));
        double px = c[0], py = c[1];
        for (int k = 1; k <= steps; k++) {
            double t = (double) k / steps, u = 1 - t, x, y;
            if (c.length == 6) {
                x = u * u * c[0] + 2 * u * t * c[2] + t * t * c[4];
                y = u * u * c[1] + 2 * u * t * c[3] + t * t * c[5];
            } else {
                x = u * u * u * c[0] + 3 * u * u * t * c[2] + 3 * u * t * t * c[4] + t * t * t * c[6];
                y = u * u * u * c[1] + 3 * u * u * t * c[3] + 3 * u * t * t * c[5] + t * t * t * c[7];
            }
            line(px, py, x, y, b, out);
            px = x;
            py = y;
        }
    }

    private static void line(double x0, double y0, double x1, double y1, boolean b, ArrayList<Edge> out) {
        if (Math.abs(y1 - y0) <= EPS) return;   // (a level line bounds no band)
        Edge e = new Edge();
        e.b = b;
        if (y0 < y1) {
            e.x0 = x0; e.y0 = y0; e.x1 = x1; e.y1 = y1; e.dir = 1;
        } else {
            e.x0 = x1; e.y0 = y1; e.x1 = x0; e.y1 = y0; e.dir = -1;
        }
        out.add(e);
    }
}
