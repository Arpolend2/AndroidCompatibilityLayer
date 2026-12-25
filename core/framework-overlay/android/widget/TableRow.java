// Overlay of core/framework/src/android/widget/TableRow.java (tools/build-framework.sh).
// It is Android's TableRow: a horizontal LinearLayout measured and laid out by LinearLayout's own measureHorizontal and
// layoutHorizontal, through the hooks Android gives a row there (getVirtualChildAt and the rest, see LinearLayout's overlay).
// So a cell with a layout_weight takes its share of what the columns leave over, as on Android. The original measured a
// row inside a table with a loop of its own that never read a weight: a cell of layout_width="0dp" and a weight was laid out
// 0 pixels wide, with its text wrapped one letter a line under it (EhViewer's category table, ten coloured cells, was a tall
// empty space: issues #95 and #100). Android's rules kept here besides: a cell that spans columns is the child of each, a
// column without a cell keeps its width, a cell with a horizontal gravity is measured "at most" its columns and placed in
// them by it, and a collapsed column hides its cell. Its LayoutParams' setBaseAttributes is Android's too: a cell need not
// say layout_width or layout_height -- a missing width is MATCH_PARENT, a missing height WRAP_CONTENT (Device Info HW's rows
// of two TextViews with a width and a weight alone did not inflate).
package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.util.AttributeSet;
import android.util.SparseIntArray;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;

/** A row of cells; inside a TableLayout its columns take the table's widths. */
public class TableRow extends LinearLayout {
    private int mNumColumns = 0;
    private int[] mColumnWidths;
    private int[] mConstrainedColumnWidths;
    private SparseIntArray mColumnToChildIndex;
    private int mMappedChildren = -1;
    public TableRow(Context c) { super(c); setOrientation(HORIZONTAL); }
    public TableRow(Context c, AttributeSet a) { super(c, a); setOrientation(HORIZONTAL); }

    /** A collapsed column's cell is gone, as Android's TableLayout.setColumnCollapsed makes it. */
    void setColumnCollapsed(int columnIndex, boolean collapsed) {
        View child = getVirtualChildAt(columnIndex);
        if (child != null) child.setVisibility(collapsed ? GONE : VISIBLE);
    }
    @Override protected void onMeasure(int ws, int hs) { measureHorizontal(ws, hs); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { layoutHorizontal(l, t, r, b); }
    @Override public void onViewAdded(View child) { super.onViewAdded(child); mColumnToChildIndex = null; }
    @Override public void onViewRemoved(View child) { super.onViewRemoved(child); mColumnToChildIndex = null; }

    /** The cell in a column: a cell that spans columns is in each of them; null for a column without a cell. */
    @Override public View getVirtualChildAt(int i) {
        if (mColumnToChildIndex == null || mMappedChildren != getChildCount()) mapIndexAndColumns();
        int deflected = mColumnToChildIndex.get(i, -1);
        return deflected != -1 ? getChildAt(deflected) : null;
    }
    @Override public int getVirtualChildCount() {
        if (mColumnToChildIndex == null || mMappedChildren != getChildCount()) mapIndexAndColumns();
        return mNumColumns;
    }
    private void mapIndexAndColumns() {
        int virtualCount = 0, count = getChildCount();
        SparseIntArray columnToChild = new SparseIntArray();
        for (int i = 0; i < count; i++) {
            LayoutParams lp = (LayoutParams) getChildAt(i).getLayoutParams();
            if (lp.column >= virtualCount) virtualCount = lp.column;
            for (int j = 0; j < lp.span; j++) columnToChild.put(virtualCount++, i);
        }
        mColumnToChildIndex = columnToChild;
        mNumColumns = virtualCount;
        mMappedChildren = count;
    }
    @Override int measureNullChild(int childIndex) {
        return mConstrainedColumnWidths != null && childIndex < mConstrainedColumnWidths.length ? mConstrainedColumnWidths[childIndex] : 0;
    }
    @Override void measureChildBeforeLayout(View child, int childIndex, int ws, int totalWidth, int hs, int totalHeight) {
        if (mConstrainedColumnWidths == null) { super.measureChildBeforeLayout(child, childIndex, ws, totalWidth, hs, totalHeight); return; }
        LayoutParams lp = (LayoutParams) child.getLayoutParams();
        int measureMode = MeasureSpec.EXACTLY, columnWidth = 0;
        int[] widths = mConstrainedColumnWidths;
        for (int i = 0; i < lp.span && childIndex + i < widths.length; i++) columnWidth += widths[childIndex + i];
        int gravity = lp.gravity;
        boolean isHorizontalGravity = Gravity.isHorizontal(gravity);
        if (isHorizontalGravity) measureMode = MeasureSpec.AT_MOST;
        int cws = MeasureSpec.makeMeasureSpec(Math.max(0, columnWidth - lp.leftMargin - lp.rightMargin), measureMode);
        int chs = getChildMeasureSpec(hs, mPaddingTop + mPaddingBottom + lp.topMargin + lp.bottomMargin + totalHeight, lp.height);
        child.measure(cws, chs);
        if (isHorizontalGravity) {
            lp.mOffset[LayoutParams.LOCATION_NEXT] = columnWidth - child.getMeasuredWidth();
            switch (Gravity.getAbsoluteGravity(gravity, getLayoutDirection()) & Gravity.HORIZONTAL_GRAVITY_MASK) {
            case Gravity.LEFT: break;
            case Gravity.RIGHT: lp.mOffset[LayoutParams.LOCATION] = lp.mOffset[LayoutParams.LOCATION_NEXT]; break;
            case Gravity.CENTER_HORIZONTAL: lp.mOffset[LayoutParams.LOCATION] = lp.mOffset[LayoutParams.LOCATION_NEXT] / 2; break;
            }
        } else {
            lp.mOffset[LayoutParams.LOCATION] = lp.mOffset[LayoutParams.LOCATION_NEXT] = 0;
        }
    }
    @Override int getChildrenSkipCount(View child, int index) { return ((LayoutParams) child.getLayoutParams()).span - 1; }
    @Override int getLocationOffset(View child) { return ((LayoutParams) child.getLayoutParams()).mOffset[LayoutParams.LOCATION]; }
    @Override int getNextLocationOffset(View child) { return ((LayoutParams) child.getLayoutParams()).mOffset[LayoutParams.LOCATION_NEXT]; }

    /** Each column's width as this row's cells want it (a cell that spans columns counts in none), as Android measures them. */
    int[] getColumnsWidths(int ws, int hs) {
        int numColumns = getVirtualChildCount();
        if (mColumnWidths == null || numColumns != mColumnWidths.length) mColumnWidths = new int[numColumns];
        int[] columnWidths = mColumnWidths;
        for (int i = 0; i < numColumns; i++) {
            View child = getVirtualChildAt(i);
            if (child != null && child.getVisibility() != GONE) {
                LayoutParams lp = (LayoutParams) child.getLayoutParams();
                if (lp.span == 1) {
                    int spec;
                    switch (lp.width) {
                    case LayoutParams.WRAP_CONTENT: spec = getChildMeasureSpec(ws, 0, LayoutParams.WRAP_CONTENT); break;
                    case LayoutParams.MATCH_PARENT: spec = MeasureSpec.makeSafeMeasureSpec(MeasureSpec.getSize(hs), MeasureSpec.UNSPECIFIED); break;
                    default: spec = MeasureSpec.makeMeasureSpec(lp.width, MeasureSpec.EXACTLY);
                    }
                    child.measure(spec, spec);
                    columnWidths[i] = child.getMeasuredWidth() + lp.leftMargin + lp.rightMargin;
                } else columnWidths[i] = 0;
            } else columnWidths[i] = 0;
        }
        return columnWidths;
    }
    void setColumnsWidthConstraints(int[] columnWidths) {
        if (columnWidths == null || columnWidths.length < getVirtualChildCount()) throw new IllegalArgumentException("columnWidths should be >= getVirtualChildCount()");
        mConstrainedColumnWidths = columnWidths;
    }
    @Override public LayoutParams generateLayoutParams(AttributeSet a) { return new TableRow.LayoutParams(getContext(), a); }
    @Override protected LinearLayout.LayoutParams generateDefaultLayoutParams() { return new LayoutParams(); }
    @Override protected boolean checkLayoutParams(ViewGroup.LayoutParams p) { return p instanceof TableRow.LayoutParams; }
    @Override protected LinearLayout.LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) { return new LayoutParams(p); }
    public static class LayoutParams extends LinearLayout.LayoutParams {
        public int column = -1, span = 1;
        private static final int LOCATION = 0, LOCATION_NEXT = 1;
        private int[] mOffset = new int[2];
        public LayoutParams(Context c, AttributeSet a) {
            super(c, a);
            TypedArray t = c.obtainStyledAttributes(a, megler.S.TableRow_Cell);
            column = t.getInt(megler.S.TableRow_Cell_layout_column, -1);
            span = Math.max(1, t.getInt(megler.S.TableRow_Cell_layout_span, 1));
            t.recycle();
        }
        public LayoutParams(int w, int h) { super(w, h); }
        public LayoutParams(int w, int h, float weight) { super(w, h, weight); }
        public LayoutParams() { super(MATCH_PARENT, WRAP_CONTENT); }
        public LayoutParams(int column) { this(); this.column = column; }
        public LayoutParams(ViewGroup.LayoutParams p) { super(p); }
        public LayoutParams(MarginLayoutParams p) { super(p); }
        @Override protected void setBaseAttributes(TypedArray a, int widthAttr, int heightAttr) {
            width = a.hasValue(widthAttr) ? a.getLayoutDimension(widthAttr, "layout_width") : MATCH_PARENT;
            height = a.hasValue(heightAttr) ? a.getLayoutDimension(heightAttr, "layout_height") : WRAP_CONTENT;
        }
        // ---- generated by tools/compat/fillmembers.py (LayoutParams): the platform's members this class does not write (signatures only)
        protected void encodeProperties(android.view.ViewHierarchyEncoder p0) {}
        // ---- end of generated members (LayoutParams)
    }
    @Override public CharSequence getAccessibilityClassName() { return TableRow.class.getName(); }
}
