package android.widget;

import android.view.MenuItem;
import megler.MenuImpl;

public final class AuroraPulleyTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        check(AuroraPulleyMenu.menuHeight(300, 1, 30) == 200, "landscape height is bounded");
        check(AuroraPulleyMenu.menuHeight(1000, 1, 1) == 104, "short menu does not cover the screen");

        MenuImpl menu = new MenuImpl(null);
        final int[] changes = { 0 };
        menu.meglerSetChangedListener(() -> changes[0]++);
        MenuItem later = menu.add(1, 2, 20, "later");
        MenuItem first = menu.add(1, 1, 10, "first");
        check(menu.getItem(0) == first && menu.getItem(1) == later, "ordered original items");
        int before = changes[0];
        first.setVisible(false).setEnabled(false).setCheckable(true).setChecked(true).setTitle("updated");
        check(changes[0] == before + 5 && !first.isVisible() && !first.isEnabled()
                && first.isChecked() && first.getTitle().equals("updated"), "item state changes notify");
        MenuImpl sub = (MenuImpl) menu.addSubMenu(1, 3, 30, "parent");
        before = changes[0];
        MenuItem child = sub.add(0, 4, 0, "child");
        child.setVisible(false);
        check(changes[0] == before + 2 && menu.findItem(4) == child, "nested changes reach root");
        menu.setGroupVisible(1, false);
        check(!first.isVisible() && !later.isVisible(), "group visibility");
        final int[] invoked = { 0 };
        child.setOnMenuItemClickListener(item -> { invoked[0]++; return true; });
        check(((MenuImpl.Item) child).meglerInvoke() && invoked[0] == 1, "original callback");
        System.out.println("AuroraPulleyTest passed");
    }
}
