// Overlay of core/framework/src/android/widget/TableLayout.java (tools/build-framework.sh).
// It is Android's TableLayout: each column as wide as its widest cell (findLargestCells), then the leftover width shared by
// the stretchable columns or the missing width taken from the shrinkable ones (shrinkAndStretchColumns, mutateColumnsWidth),
// a TableRow always as high as its content, and a collapsed column's cells gone. The rows measure and lay themselves out as
// Android's do (see TableRow's overlay), so a cell's layout_weight shares what the columns leave over (issues #95, #100).
// The original split stretch and shrink by a mean of its own, gave a collapsed column width 0 instead of hiding its cells,
// and kept a row's own height. Its LayoutParams' setBaseAttributes is Android's: a row of a table need not say
// layout_width or layout_height -- the width is MATCH_PARENT whatever is said, a missing height WRAP_CONTENT (a table whose
// rows leave them out, as most do, did not inflate: "You must supply a layout_width attribute").
package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.util.AttributeSet;
import android.util.SparseBooleanArray;
import android.view.View;
import android.view.ViewGroup;

/** Rows of cells: each column as wide as its widest cell, stretchable and shrinkable columns share what is left over. */
public class TableLayout extends LinearLayout {
    private int[] mMaxWidths;
    private SparseBooleanArray mStretchableColumns = new SparseBooleanArray(), mShrinkableColumns = new SparseBooleanArray(), mCollapsedColumns = new SparseBooleanArray();
    private boolean mShrinkAllColumns, mStretchAllColumns;
    private boolean mInitialized;
    public TableLayout(Context c) { super(c); setOrientation(VERTICAL); mInitialized = true; }
    public TableLayout(Context c, AttributeSet attrs) {
        super(c, attrs);
        setOrientation(VERTICAL);
        TypedArray a = c.obtainStyledAttributes(attrs, megler.S.TableLayout);
        String s = a.getString(megler.S.TableLayout_stretchColumns);
        if (s != null) { if (!s.isEmpty() && s.charAt(0) == '*') mStretchAllColumns = true; else mStretchableColumns = parseColumns(s); }
        s = a.getString(megler.S.TableLayout_shrinkColumns);
        if (s != null) { if (!s.isEmpty() && s.charAt(0) == '*') mShrinkAllColumns = true; else mShrinkableColumns = parseColumns(s); }
        s = a.getString(megler.S.TableLayout_collapseColumns);
        if (s != null) mCollapsedColumns = parseColumns(s);
        a.recycle();
        mInitialized = true;
    }
    private static SparseBooleanArray parseColumns(String sequence) {
        SparseBooleanArray columns = new SparseBooleanArray();
        for (String columnIdentifier : sequence.split("\\s*,\\s*")) {
            try { int columnIndex = Integer.parseInt(columnIdentifier.trim()); if (columnIndex >= 0) columns.put(columnIndex, true); }
            catch (NumberFormatException e) {}
        }
        return columns;
    }
    @Override public void requestLayout() {
        if (mInitialized) { int count = getChildCount(); for (int i = 0; i < count; i++) getChildAt(i).forceLayout(); }
        super.requestLayout();
    }
    private void requestRowsLayout() {
        if (mInitialized) { int count = getChildCount(); for (int i = 0; i < count; i++) getChildAt(i).requestLayout(); }
    }
    public boolean isShrinkAllColumns() { return mShrinkAllColumns; }
    public void setShrinkAllColumns(boolean s) { mShrinkAllColumns = s; }
    public boolean isStretchAllColumns() { return mStretchAllColumns; }
    public void setStretchAllColumns(boolean s) { mStretchAllColumns = s; }
    public void setColumnCollapsed(int columnIndex, boolean isCollapsed) {
        mCollapsedColumns.put(columnIndex, isCollapsed);
        int count = getChildCount();
        for (int i = 0; i < count; i++) { View v = getChildAt(i); if (v instanceof TableRow) ((TableRow) v).setColumnCollapsed(columnIndex, isCollapsed); }
        requestRowsLayout();
    }
    public boolean isColumnCollapsed(int columnIndex) { return mCollapsedColumns.get(columnIndex); }
    public void setColumnStretchable(int columnIndex, boolean isStretchable) { mStretchableColumns.put(columnIndex, isStretchable); requestRowsLayout(); }
    public boolean isColumnStretchable(int columnIndex) { return mStretchAllColumns || mStretchableColumns.get(columnIndex); }
    public void setColumnShrinkable(int columnIndex, boolean isShrinkable) { mShrinkableColumns.put(columnIndex, isShrinkable); requestRowsLayout(); }
    public boolean isColumnShrinkable(int columnIndex) { return mShrinkAllColumns || mShrinkableColumns.get(columnIndex); }
    private void trackCollapsedColumns(View child) {
        if (!(child instanceof TableRow)) return;
        TableRow row = (TableRow) child;
        SparseBooleanArray collapsed = mCollapsedColumns;
        for (int i = 0; i < collapsed.size(); i++) if (collapsed.valueAt(i)) row.setColumnCollapsed(collapsed.keyAt(i), true);
    }
    @Override public void onViewAdded(View child) { super.onViewAdded(child); trackCollapsedColumns(child); }
    @Override protected void onMeasure(int ws, int hs) { measureVertical(ws, hs); }
    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) { layoutVertical(l, t, r, b); }
    @Override void measureVertical(int ws, int hs) {
        findLargestCells(ws, hs);
        shrinkAndStretchColumns(ws);
        // every row is measured again at the widths just found: its cells were measured for findLargestCells meanwhile
        int count = getChildCount();
        for (int i = 0; i < count; i++) { View c = getChildAt(i); if (c instanceof TableRow && c.getVisibility() != GONE) { ((TableRow) c).setColumnsWidthConstraints(mMaxWidths); c.forceLayout(); } }
        super.measureVertical(ws, hs);
    }
    private void findLargestCells(int ws, int hs) {
        boolean firstRow = true;
        int count = getChildCount();
        for (int i = 0; i < count; i++) {
            View child = getChildAt(i);
            if (child.getVisibility() == GONE || !(child instanceof TableRow)) continue;
            TableRow row = (TableRow) child;
            row.getLayoutParams().height = LayoutParams.WRAP_CONTENT;   // a row is as high as its cells, as Android has it
            int[] widths = row.getColumnsWidths(ws, hs);
            int newLength = widths.length;
            if (firstRow) {
                if (mMaxWidths == null || mMaxWidths.length != newLength) mMaxWidths = new int[newLength];
                System.arraycopy(widths, 0, mMaxWidths, 0, newLength);
                firstRow = false;
            } else {
                int length = mMaxWidths.length, difference = newLength - length;
                if (difference > 0) {
                    int[] old = mMaxWidths;
                    mMaxWidths = new int[newLength];
                    System.arraycopy(old, 0, mMaxWidths, 0, old.length);
                    System.arraycopy(widths, old.length, mMaxWidths, old.length, difference);
                }
                int[] maxWidths = mMaxWidths;
                length = Math.min(length, newLength);
                for (int j = 0; j < length; j++) maxWidths[j] = Math.max(maxWidths[j], widths[j]);
            }
        }
        if (firstRow) mMaxWidths = new int[0];
    }
    private void shrinkAndStretchColumns(int ws) {
        if (mMaxWidths == null) return;
        int totalWidth = 0;
        for (int width : mMaxWidths) totalWidth += width;
        int size = MeasureSpec.getSize(ws) - mPaddingLeft - mPaddingRight;
        if (totalWidth > size && (mShrinkAllColumns || mShrinkableColumns.size() > 0)) mutateColumnsWidth(mShrinkableColumns, mShrinkAllColumns, size, totalWidth);
        else if (totalWidth < size && (mStretchAllColumns || mStretchableColumns.size() > 0)) mutateColumnsWidth(mStretchableColumns, mStretchAllColumns, size, totalWidth);
    }
    private void mutateColumnsWidth(SparseBooleanArray columns, boolean allColumns, int size, int totalWidth) {
        int skipped = 0;
        int[] maxWidths = mMaxWidths;
        int length = maxWidths.length, count = allColumns ? length : columns.size();
        if (count == 0) return;
        int totalExtraSpace = size - totalWidth, extraSpace = totalExtraSpace / count;
        if (allColumns) { for (int i = 0; i < count; i++) maxWidths[i] += extraSpace; return; }
        for (int i = 0; i < count; i++) {
            int column = columns.keyAt(i);
            if (columns.valueAt(i)) { if (column < length) maxWidths[column] += extraSpace; else skipped++; }
        }
        if (skipped > 0 && skipped < count) {
            // what was left to columns that do not exist goes to those that do
            extraSpace = skipped * extraSpace / (count - skipped);
            for (int i = 0; i < count; i++) {
                int column = columns.keyAt(i);
                if (columns.valueAt(i) && column < length) { if (extraSpace > maxWidths[column]) maxWidths[column] = 0; else maxWidths[column] += extraSpace; }
            }
        }
    }
    @Override public LayoutParams generateLayoutParams(AttributeSet a) { return new TableLayout.LayoutParams(getContext(), a); }
    @Override protected LinearLayout.LayoutParams generateDefaultLayoutParams() { return new LayoutParams(); }
    @Override protected boolean checkLayoutParams(ViewGroup.LayoutParams p) { return p instanceof TableLayout.LayoutParams; }
    @Override protected LinearLayout.LayoutParams generateLayoutParams(ViewGroup.LayoutParams p) { return new LayoutParams(p); }
    public static class LayoutParams extends LinearLayout.LayoutParams {
        public LayoutParams(Context c, AttributeSet a) { super(c, a); width = MATCH_PARENT; }
        public LayoutParams(int w, int h) { super(MATCH_PARENT, h); }
        public LayoutParams(int w, int h, float weight) { super(MATCH_PARENT, h, weight); }
        public LayoutParams() { super(MATCH_PARENT, WRAP_CONTENT); }
        public LayoutParams(ViewGroup.LayoutParams p) { super(p); width = MATCH_PARENT; }
        public LayoutParams(MarginLayoutParams p) { super(p); width = MATCH_PARENT; }
        @Override protected void setBaseAttributes(TypedArray a, int widthAttr, int heightAttr) {
            width = MATCH_PARENT;
            height = a.hasValue(heightAttr) ? a.getLayoutDimension(heightAttr, "layout_height") : WRAP_CONTENT;
        }
    }
    @Override public CharSequence getAccessibilityClassName() { return TableLayout.class.getName(); }
}
