import android.graphics.Rect;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

public final class NodeInfoTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        View host = new View(42);
        final int[] invoked = { 0, 0 };
        host.provider = new AccessibilityNodeProvider() {
            @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
                AccessibilityNodeInfo info = AccessibilityNodeInfo.obtain(host, id);
                info.setText("node " + id);
                return info;
            }
            @Override public boolean performAction(int id, int action, android.os.Bundle args) {
                invoked[0] = id;
                invoked[1] = action;
                return true;
            }
        };
        AccessibilityNodeInfo root = AccessibilityNodeInfo.obtain(host, -1);
        root.addChild(host, 7);
        root.addChild(host, 7);
        root.addChild(host, 8);
        check(root.getChildCount() == 2, "duplicate virtual child");
        long id = root.getChildId(0);
        check(AccessibilityNodeInfo.getAccessibilityViewId(id) == 42
                && AccessibilityNodeInfo.getVirtualDescendantId(id) == 7, "child id");
        check("node 7".contentEquals(root.getChild(0).getText()), "provider child");
        AccessibilityNodeInfo child = root.getChild(0);
        child.setParent(host, -1);
        check("node -1".contentEquals(child.getParent().getText()), "virtual parent");
        check(child.getParentNodeId() == root.getSourceNodeId(), "virtual parent id");
        check(child.performAction(AccessibilityNodeInfo.ACTION_CLICK)
                && invoked[0] == 7 && invoked[1] == AccessibilityNodeInfo.ACTION_CLICK, "virtual action");
        child.addAction(AccessibilityNodeInfo.ACTION_CLICK | AccessibilityNodeInfo.ACTION_LONG_CLICK);
        AccessibilityNodeInfo.AccessibilityAction custom = new AccessibilityNodeInfo.AccessibilityAction(0x01000001, "custom");
        child.addAction(custom);
        check(child.getActions() == (AccessibilityNodeInfo.ACTION_CLICK | AccessibilityNodeInfo.ACTION_LONG_CLICK)
                && child.getActionList().size() == 3 && "custom".contentEquals(custom.getLabel()), "action metadata");
        check(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK.getId() == AccessibilityNodeInfo.ACTION_CLICK,
                "standard action");
        AccessibilityNodeInfo.AccessibilityAction ime = AccessibilityNodeInfo.AccessibilityAction.ACTION_IME_ENTER;
        check(ime != null && ime.getId() == android.R.id.accessibilityActionImeEnter,
                "standard IME enter action");
        child.addAction(ime);
        check(child.performAction(ime.getId()) && invoked[0] == 7 && invoked[1] == ime.getId(),
                "IME enter reaches the virtual provider");
        check(child.getTextSelectionStart() == -1 && child.getTextSelectionEnd() == -1,
                "unset text selection is undefined");
        child.setTextSelection(2, 5);
        check(child.getTextSelectionStart() == 2 && child.getTextSelectionEnd() == 5,
                "text selection is retained");
        AccessibilityNodeInfo selectionCopy = AccessibilityNodeInfo.obtain(child);
        child.setTextSelection(-1, -1);
        check(selectionCopy.getTextSelectionStart() == 2 && selectionCopy.getTextSelectionEnd() == 5 &&
                child.getTextSelectionStart() == -1 && child.getTextSelectionEnd() == -1,
                "text selection copies and clears independently");
        child.removeAction(ime);
        AccessibilityNodeInfo childCopy = AccessibilityNodeInfo.obtain(child);
        child.removeAction(AccessibilityNodeInfo.ACTION_CLICK);
        check(child.getActions() == AccessibilityNodeInfo.ACTION_LONG_CLICK
                && childCopy.getActionList().size() == 3 && child.removeAction(custom), "action copy and removal");
        Rect bounds = new Rect(10, 20, 40, 60);
        root.setBoundsInScreen(bounds);
        bounds.setEmpty();
        Rect result = new Rect();
        root.getBoundsInScreen(result);
        check(result.left == 10 && result.top == 20 && result.right == 40 && result.bottom == 60,
                "bounds copied on write");
        root.getExtras().putString("role", "heading");
        AccessibilityNodeInfo copy = AccessibilityNodeInfo.obtain(root);
        root.getExtras().putString("role", "other");
        check("heading".equals(copy.getExtras().getString("role")), "extras copied");
        check(copy.removeChild(host, 7) && copy.getChildCount() == 1
                && root.getChildCount() == 2, "copy has independent child list");
        check(!root.removeChild(host, 99), "unknown child");
        check(AccessibilityNodeInfo.getVirtualDescendantId(root.getSourceNodeId()) == -1, "host id");
        AccessibilityNodeInfo.CollectionInfo collection = AccessibilityNodeInfo.CollectionInfo.obtain(12, 3, true);
        check(collection.getRowCount() == 12 && collection.getColumnCount() == 3 && collection.isHierarchical(),
                "collection semantics");
        AccessibilityNodeInfo.CollectionItemInfo section = AccessibilityNodeInfo.CollectionItemInfo.obtain(2, 1, 0, 3, true, true);
        check(section.getRowIndex() == 2 && section.getColumnSpan() == 3 && section.isHeading() && section.isSelected(),
                "collection item semantics");
        child.setCollectionItemInfo(section);
        check(child.isHeading(), "collection item heading");
        child.setCollectionItemInfo(null);
        check(!child.isHeading(), "removed collection item heading");
        child.setHeading(true);
        check(child.isHeading(), "explicit heading");
        AccessibilityNodeInfo.RangeInfo range = AccessibilityNodeInfo.RangeInfo.obtain(
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, -10f, 30f, 12.5f);
        child.setRangeInfo(range);
        AccessibilityNodeInfo.RangeInfo retained = AccessibilityNodeInfo.obtain(child).getRangeInfo();
        check(retained != null && retained.getType() == AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT
                && retained.getMin() == -10f && retained.getMax() == 30f
                && retained.getCurrent() == 12.5f, "virtual control range semantics");
        AccessibilityNodeInfo.RangeInfo constructed = new AccessibilityNodeInfo.RangeInfo(
                AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT, 0f, 100f, 80f);
        check(constructed.getType() == AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT
                && constructed.getMin() == 0f && constructed.getMax() == 100f
                && constructed.getCurrent() == 80f, "constructed range semantics");
        check(AccessibilityNodeInfo.RangeInfo.INDETERMINATE != null
                && AccessibilityNodeInfo.RangeInfo.INDETERMINATE.getType()
                == AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_INDETERMINATE, "indeterminate range");
    }
}
