package android.graphics;

public final class Rect implements android.os.Parcelable {
    public int left, top, right, bottom;
    public Rect() {}
    public Rect(int l, int t, int r, int b) { set(l, t, r, b); }
    public Rect(Rect o) { if (o != null) set(o.left, o.top, o.right, o.bottom); }
    public void set(int l, int t, int r, int b) { left = l; top = t; right = r; bottom = b; }
    public void set(Rect o) { set(o.left, o.top, o.right, o.bottom); }
    public void setEmpty() { left = top = right = bottom = 0; }
    public int width() { return right - left; }
    public int height() { return bottom - top; }
    public int centerX() { return (left + right) >> 1; }
    public int centerY() { return (top + bottom) >> 1; }
    public float exactCenterX() { return (left + right) * 0.5f; }
    public float exactCenterY() { return (top + bottom) * 0.5f; }
    public boolean isEmpty() { return left >= right || top >= bottom; }
    public boolean contains(int x, int y) { return left < right && top < bottom && x >= left && x < right && y >= top && y < bottom; }
    public boolean contains(int l, int t, int r, int b) { return left < right && top < bottom && left <= l && top <= t && right >= r && bottom >= b; }
    public boolean contains(Rect r) { return contains(r.left, r.top, r.right, r.bottom); }
    public void offset(int dx, int dy) { left += dx; right += dx; top += dy; bottom += dy; }
    public void offsetTo(int x, int y) { right += x - left; bottom += y - top; left = x; top = y; }
    public void inset(int dx, int dy) { left += dx; top += dy; right -= dx; bottom -= dy; }
    public void inset(int l, int t, int r, int b) { left += l; top += t; right -= r; bottom -= b; }
    public void inset(Insets i) { inset(i.left, i.top, i.right, i.bottom); }
    public boolean intersect(int l, int t, int r, int b) {
        if (left < r && l < right && top < b && t < bottom) { if (left < l) left = l; if (top < t) top = t; if (right > r) right = r; if (bottom > b) bottom = b; return true; }
        return false;
    }
    public boolean intersect(Rect r) { return intersect(r.left, r.top, r.right, r.bottom); }
    public boolean setIntersect(Rect a, Rect b) { if (a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom) { set(Math.max(a.left, b.left), Math.max(a.top, b.top), Math.min(a.right, b.right), Math.min(a.bottom, b.bottom)); return true; } return false; }
    public boolean intersects(int l, int t, int r, int b) { return left < r && l < right && top < b && t < bottom; }
    public static boolean intersects(Rect a, Rect b) { return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom; }
    public void union(int l, int t, int r, int b) {
        if (l >= r || t >= b) return;
        if (left < right && top < bottom) { if (left > l) left = l; if (top > t) top = t; if (right < r) right = r; if (bottom < b) bottom = b; }
        else set(l, t, r, b);
    }
    public void union(Rect r) { union(r.left, r.top, r.right, r.bottom); }
    public void union(int x, int y) { if (x < left) left = x; else if (x > right) right = x; if (y < top) top = y; else if (y > bottom) bottom = y; }
    public void sort() { if (left > right) { int t = left; left = right; right = t; } if (top > bottom) { int t = top; top = bottom; bottom = t; } }
    public void scale(float s) { if (s != 1) { left = (int) (left * s + 0.5f); top = (int) (top * s + 0.5f); right = (int) (right * s + 0.5f); bottom = (int) (bottom * s + 0.5f); } }
    @Override public boolean equals(Object o) { if (!(o instanceof Rect)) return false; Rect r = (Rect) o; return left == r.left && top == r.top && right == r.right && bottom == r.bottom; }
    @Override public int hashCode() { return ((left * 31 + top) * 31 + right) * 31 + bottom; }
    @Override public String toString() { return "Rect(" + left + ", " + top + " - " + right + ", " + bottom + ")"; }
    public String toShortString() { return "[" + left + "," + top + "][" + right + "," + bottom + "]"; }
    public String flattenToString() { return left + " " + top + " " + right + " " + bottom; }
    public static Rect unflattenFromString(String value) {
        if (value == null) return null;
        String[] parts = value.trim().split(" ");
        if (parts.length != 4) return null;
        try {
            return new Rect(Integer.parseInt(parts[0]), Integer.parseInt(parts[1]),
                    Integer.parseInt(parts[2]), Integer.parseInt(parts[3]));
        } catch (NumberFormatException e) {
            return null;
        }
    }
    public static Rect copyOrNull(Rect rect) { return rect == null ? null : new Rect(rect); }
    public Rect(Insets insets) { if (insets != null) set(insets.left, insets.top, insets.right, insets.bottom); }
    public void inset(Rect edges) { inset(edges.left, edges.top, edges.right, edges.bottom); }
    public void intersectUnchecked(Rect rect) {
        set(Math.max(left, rect.left), Math.max(top, rect.top), Math.min(right, rect.right), Math.min(bottom, rect.bottom));
    }
    public static final android.os.Parcelable.Creator<Rect> CREATOR = new android.os.Parcelable.Creator<Rect>() {
        public Rect createFromParcel(android.os.Parcel in) { Rect value = new Rect(); value.readFromParcel(in); return value; }
        public Rect[] newArray(int size) { return new Rect[size]; }
    };
    public void readFromParcel(android.os.Parcel in) { set(in.readInt(), in.readInt(), in.readInt(), in.readInt()); }
    public void writeToParcel(android.os.Parcel out, int flags) {
        out.writeInt(left); out.writeInt(top); out.writeInt(right); out.writeInt(bottom);
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public int describeContents() { return 0; }
    public void dumpDebug(android.util.proto.ProtoOutputStream p0, long p1) {}
    public boolean isValid() { return false; }
    public void printShortString(java.io.PrintWriter p0) {}
    public void readFromProto(android.util.proto.ProtoInputStream p0, long p1) {}
    public void splitHorizontally(android.graphics.Rect[] p0) {}
    public void splitVertically(android.graphics.Rect[] p0) {}
    public java.lang.String toShortString(java.lang.StringBuilder p0) { return null; }
    // ---- end of generated members
}
