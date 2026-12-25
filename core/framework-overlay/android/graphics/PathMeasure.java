// Overlay of core/framework/src/android/graphics/PathMeasure.java (tools/build-framework.sh).
// It differs in all but its constants: the original measured the whole path's length alone, gave (0, 0) for every position
// and a tangent along x, an identity matrix, a segment only when it was the whole path, and one contour, never closed.
// This one measures as Android's (Skia's SkContourMeasure) does: contour by contour (nextContour, contours of no length
// skipped), each one's length along its lines and curves, closed by its close or by forceClosed; getPosTan and getMatrix
// at a distance along it; getSegment as the lines and the pieces of the curves between two distances.
//
// Why. Lottie moves a shape along a curve (a position keyframed with a path: PathKeyframeAnimation) by getPosTan, and cuts
// strokes and fills to a share of their length (trim paths) by getSegment. VK's player draws its buttons as Lottie
// animations: every shape moved along a path stood at (0, 0), drawn outside its matte's layer, and of the next and
// previous buttons only their bars were left, of the download button only its line, of its check mark a stroke.
// Everything else is the original's, unchanged.
package android.graphics;

/** Lengths, positions and pieces along a path's contours, one contour at a time, as Android measures them. */
public class PathMeasure {
    public static final int POSITION_MATRIX_FLAG = 1, TANGENT_MATRIX_FLAG = 2;

    /* A contour: its pieces (lines, quads, cubics), each with its start's distance and its length. */
    private static final class Piece {
        int kind;          // 1 line, 2 quad, 3 cubic
        float[] p;         // its points: x0 y0, then the controls and the end
        float start, length;
        float[] ts, ds;    // a curve's table: parameter and the distance from the piece's start there
    }

    private float[] mSegs;       // the path as megler.Gfx draws it (verbs 0 to 4 with their points)
    private int mAt;             // where the next contour starts in mSegs
    private boolean mForceClosed;
    private Piece[] mPieces = new Piece[0];
    private int mCount;
    private float mLength;
    private boolean mClosed;

    public PathMeasure() {}
    public PathMeasure(Path p, boolean forceClosed) { measure(p, forceClosed); } // no setPath(): a subclass's is not called, as on Android
    public void setPath(Path p, boolean forceClosed) { measure(p, forceClosed); }

    private void measure(Path p, boolean forceClosed) {
        mSegs = p == null || p.n == 0 ? null : megler.Gfx.pathSegments(p.ops, p.n);
        mAt = 0;
        mForceClosed = forceClosed;
        mCount = 0;
        mLength = 0;
        mClosed = false;
        nextContour();
    }

    public float getLength() { return mLength; }
    public boolean isClosed() { return mClosed; }

    /** The next contour that has a length; false when there is none (the measure is then of nothing). */
    public boolean nextContour() {
        mCount = 0;
        mLength = 0;
        mClosed = false;
        float[] s = mSegs;
        if (s == null) return false;
        while (mAt < s.length) {
            if (readContour(s) && mLength > 0) return true;
            mCount = 0;
            mLength = 0;
            mClosed = false;
        }
        return false;
    }

    /* One contour from mAt (a move, what follows, and its close if it has one) into the pieces; mAt past it. */
    private boolean readContour(float[] s) {
        int i = mAt;
        float sx = 0, sy = 0, x = 0, y = 0;
        boolean started = false;
        while (i < s.length) {
            int verb = (int) s[i];
            if (verb == 0) {
                if (started) break;
                if (i + 2 >= s.length) { i = s.length; break; }
                sx = x = s[i + 1]; sy = y = s[i + 2];
                started = true;
                i += 3;
            } else if (verb == 1) {
                if (i + 2 >= s.length) { i = s.length; break; }
                if (!started) { sx = x; sy = y; started = true; }
                add(1, new float[] { x, y, s[i + 1], s[i + 2] });
                x = s[i + 1]; y = s[i + 2];
                i += 3;
            } else if (verb == 2) {
                if (i + 4 >= s.length) { i = s.length; break; }
                if (!started) { sx = x; sy = y; started = true; }
                add(2, new float[] { x, y, s[i + 1], s[i + 2], s[i + 3], s[i + 4] });
                x = s[i + 3]; y = s[i + 4];
                i += 5;
            } else if (verb == 3) {
                if (i + 6 >= s.length) { i = s.length; break; }
                if (!started) { sx = x; sy = y; started = true; }
                add(3, new float[] { x, y, s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5], s[i + 6] });
                x = s[i + 5]; y = s[i + 6];
                i += 7;
            } else if (verb == 4) {
                i++;
                if (started) {
                    mClosed = true;
                    if (x != sx || y != sy) add(1, new float[] { x, y, sx, sy });
                    x = sx; y = sy;
                    break;
                }
            } else {
                i = s.length;
                break;
            }
        }
        mAt = i;
        if (!started) return false;
        if (mForceClosed && !mClosed) {
            mClosed = true;
            if (x != sx || y != sy) add(1, new float[] { x, y, sx, sy });
        }
        return true;
    }

    /* A piece of the contour, measured; one of no length is left out, as Skia leaves it out. */
    private void add(int kind, float[] p) {
        Piece q = new Piece();
        q.kind = kind;
        q.p = p;
        if (kind == 1) {
            q.length = (float) Math.hypot(p[2] - p[0], p[3] - p[1]);
        } else {
            float poly = 0;
            for (int k = 2; k < p.length; k += 2) poly += (float) Math.hypot(p[k] - p[k - 2], p[k + 1] - p[k - 1]);
            int steps = Math.max(8, Math.min(256, (int) Math.ceil(poly / 2)));
            q.ts = new float[steps + 1];
            q.ds = new float[steps + 1];
            float[] at = new float[2];
            float px = p[0], py = p[1], d = 0;
            for (int k = 1; k <= steps; k++) {
                float t = (float) k / steps;
                point(q, t, at);
                d += (float) Math.hypot(at[0] - px, at[1] - py);
                px = at[0]; py = at[1];
                q.ts[k] = t;
                q.ds[k] = d;
            }
            q.length = d;
        }
        if (!(q.length > 0)) return;
        q.start = mLength;
        mLength += q.length;
        if (mCount == mPieces.length) mPieces = java.util.Arrays.copyOf(mPieces, Math.max(8, mCount * 2));
        mPieces[mCount++] = q;
    }

    /* The piece at distance d of the contour (d within it), and the parameter there into t[0]. */
    private Piece pieceAt(float d, float[] t) {
        int lo = 0, hi = mCount - 1;
        while (lo < hi) {
            int mid = (lo + hi + 1) >>> 1;
            if (mPieces[mid].start <= d) lo = mid; else hi = mid - 1;
        }
        Piece q = mPieces[lo];
        float in = Math.max(0, Math.min(q.length, d - q.start));
        if (q.kind == 1) {
            t[0] = q.length > 0 ? in / q.length : 0;
        } else {
            int a = 0, b = q.ds.length - 1;
            while (b - a > 1) {
                int mid = (a + b) >>> 1;
                if (q.ds[mid] <= in) a = mid; else b = mid;
            }
            float span = q.ds[b] - q.ds[a];
            t[0] = span > 0 ? q.ts[a] + (q.ts[b] - q.ts[a]) * (in - q.ds[a]) / span : q.ts[a];
        }
        return q;
    }

    private static void point(Piece q, float t, float[] out) {
        float[] p = q.p;
        float u = 1 - t;
        if (q.kind == 1) {
            out[0] = p[0] + (p[2] - p[0]) * t;
            out[1] = p[1] + (p[3] - p[1]) * t;
        } else if (q.kind == 2) {
            out[0] = u * u * p[0] + 2 * u * t * p[2] + t * t * p[4];
            out[1] = u * u * p[1] + 2 * u * t * p[3] + t * t * p[5];
        } else {
            out[0] = u * u * u * p[0] + 3 * u * u * t * p[2] + 3 * u * t * t * p[4] + t * t * t * p[6];
            out[1] = u * u * u * p[1] + 3 * u * u * t * p[3] + 3 * u * t * t * p[5] + t * t * t * p[7];
        }
    }

    /* The direction of the piece at t, unit length; where the derivative is nothing (a control on its end), the chord's. */
    private static void tangent(Piece q, float t, float[] out) {
        float[] p = q.p;
        float dx, dy;
        if (q.kind == 1) {
            dx = p[2] - p[0]; dy = p[3] - p[1];
        } else if (q.kind == 2) {
            dx = 2 * ((1 - t) * (p[2] - p[0]) + t * (p[4] - p[2]));
            dy = 2 * ((1 - t) * (p[3] - p[1]) + t * (p[5] - p[3]));
        } else {
            float u = 1 - t;
            dx = 3 * (u * u * (p[2] - p[0]) + 2 * u * t * (p[4] - p[2]) + t * t * (p[6] - p[4]));
            dy = 3 * (u * u * (p[3] - p[1]) + 2 * u * t * (p[5] - p[3]) + t * t * (p[7] - p[5]));
        }
        if (dx == 0 && dy == 0) {
            int e = p.length - 2;
            dx = p[e] - p[0]; dy = p[e + 1] - p[1];
        }
        float len = (float) Math.hypot(dx, dy);
        if (len > 0) { out[0] = dx / len; out[1] = dy / len; } else { out[0] = 1; out[1] = 0; }
    }

    public boolean getPosTan(float distance, float[] pos, float[] tan) {
        if (mCount == 0 || !(mLength > 0)) return false;
        float d = distance < 0 ? 0 : distance > mLength ? mLength : distance;
        if (d != d) d = 0;
        float[] t = new float[1];
        Piece q = pieceAt(d, t);
        if (pos != null) point(q, t[0], pos);
        if (tan != null) tangent(q, t[0], tan);
        return true;
    }

    public boolean getMatrix(float distance, Matrix m, int flags) {
        float[] pos = new float[2], tan = new float[2];
        if (!getPosTan(distance, pos, tan)) return false;
        if ((flags & TANGENT_MATRIX_FLAG) != 0) m.setSinCos(tan[1], tan[0]); else m.reset();
        if ((flags & POSITION_MATRIX_FLAG) != 0) m.postTranslate(pos[0], pos[1]);
        return true;
    }

    public boolean getSegment(float startD, float stopD, Path dst, boolean startWithMoveTo) {
        float length = mLength;
        if (startD < 0) startD = 0;
        if (stopD > length) stopD = length;
        if (!(startD < stopD) || mCount == 0) return false;
        float[] t0 = new float[1], t1 = new float[1], at = new float[2];
        Piece a = pieceAt(startD, t0), b = pieceAt(stopD, t1);
        if (startWithMoveTo) {
            point(a, t0[0], at);
            dst.moveTo(at[0], at[1]);
        }
        if (a == b) {
            piece(a, t0[0], t1[0], dst);
            return true;
        }
        piece(a, t0[0], 1, dst);
        int i = 0;
        while (mPieces[i] != a) i++;
        for (i++; mPieces[i] != b; i++) piece(mPieces[i], 0, 1, dst);
        piece(b, 0, t1[0], dst);
        return true;
    }

    /* The piece between parameters t0 and t1 onto dst, from where dst is (its start point is not added). */
    private static void piece(Piece q, float t0, float t1, Path dst) {
        if (t1 <= t0) return;
        float[] p = q.p;
        if (q.kind == 1) {
            dst.lineTo(p[0] + (p[2] - p[0]) * t1, p[1] + (p[3] - p[1]) * t1);
            return;
        }
        float[] c = sub(p, t0, t1);
        if (q.kind == 2) dst.quadTo(c[2], c[3], c[4], c[5]);
        else dst.cubicTo(c[2], c[3], c[4], c[5], c[6], c[7]);
    }

    /* The curve (a quad's or a cubic's points) between t0 and t1, as a curve of its own: de Casteljau twice. */
    private static float[] sub(float[] p, float t0, float t1) {
        float[] r = t1 < 1 ? split(p, t1, true) : p.clone();
        if (t0 > 0) r = split(r, t0 / t1, false);
        return r;
    }

    /* The first (first) or the second part of the curve split at t. */
    private static float[] split(float[] p, float t, boolean first) {
        int n = p.length / 2;
        float[] x = new float[n], y = new float[n], out = new float[p.length];
        for (int k = 0; k < n; k++) { x[k] = p[2 * k]; y[k] = p[2 * k + 1]; }
        for (int level = 0; level < n; level++) {
            int at = first ? level : n - 1 - level;
            out[2 * at] = first ? x[0] : x[n - 1 - level];
            out[2 * at + 1] = first ? y[0] : y[n - 1 - level];
            for (int k = 0; k < n - 1 - level; k++) {
                x[k] = x[k] + (x[k + 1] - x[k]) * t;
                y[k] = y[k] + (y[k + 1] - y[k]) * t;
            }
        }
        return out;
    }
}
