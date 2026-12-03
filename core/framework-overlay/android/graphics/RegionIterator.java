package android.graphics;

/** Walks the rectangles of a region as it was when the iterator was made, from the top band down. */
public class RegionIterator {
    private final int[][] bands;
    private int band, span = 2;
    public RegionIterator(Region region) { bands = region.meglerBands(); }
    public final boolean next(Rect r) {
        if (r == null) throw new NullPointerException("The Rect must be provided");
        while (band < bands.length) {
            int[] current = bands[band];
            if (span < current.length) {
                r.set(current[span], current[0], current[span + 1], current[1]);
                span += 2;
                return true;
            }
            band++;
            span = 2;
        }
        return false;
    }
}