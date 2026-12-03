import android.content.ContextWrapper;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.TextView;
import java.lang.reflect.Field;

public final class ViewAccessibilityTest {
    private static final class TestGroup extends android.view.ViewGroup {
        TestGroup(android.content.Context context) { super(context); }
        void attach(View child) { attachViewToParent(child, -1, new LayoutParams(100, 40)); }
        @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {}
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        ContextWrapper context = new ContextWrapper(null);
        View view = new View(context);
        View other = new View(context);
        check(view.getAccessibilityViewId() != other.getAccessibilityViewId(), "distinct view ids");

        view.setAccessibilityHeading(true);
        view.setAccessibilityPaneTitle("page");
        view.setContentDescription("description");
        view.setClickable(true);
        AccessibilityNodeInfo info = view.createAccessibilityNodeInfo();
        check(info.isHeading() && "page".contentEquals(info.getPaneTitle())
                && "description".contentEquals(info.getContentDescription()) && info.isClickable(),
                "view metadata");
        check(AccessibilityNodeInfo.getAccessibilityViewId(info.getSourceNodeId())
                == view.getAccessibilityViewId(), "source identity");

        AccessibilityNodeProvider provider = new AccessibilityNodeProvider() {};
        final boolean[] initialized = { false };
        view.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public AccessibilityNodeProvider getAccessibilityNodeProvider(View host) {
                return provider;
            }
            @Override public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo node) {
                initialized[0] = true;
                super.onInitializeAccessibilityNodeInfo(host, node);
            }
        });
        check(view.getAccessibilityNodeProvider() == provider, "delegate provider");
        check(view.createAccessibilityNodeInfo().isHeading() && initialized[0], "delegate initialization");
        view.setAccessibilityDelegate(null);
        check(view.getAccessibilityNodeProvider() == null, "removed delegate");
        view.setAccessibilityHeading(false);
        view.setAccessibilityPaneTitle(null);
        info = view.createAccessibilityNodeInfo();
        check(!info.isHeading() && info.getPaneTitle() == null, "cleared metadata");

        Field unsafeField = sun.misc.Unsafe.class.getDeclaredField("theUnsafe");
        unsafeField.setAccessible(true);
        sun.misc.Unsafe unsafe = (sun.misc.Unsafe) unsafeField.get(null);
        TextView title = (TextView) unsafe.allocateInstance(TextView.class);
        TextView subtitle = (TextView) unsafe.allocateInstance(TextView.class);
        androidx.appcompat.widget.Toolbar toolbar = new androidx.appcompat.widget.Toolbar(context);
        check(megler.NativeSceneSemantics.sceneRole(toolbar) == megler.Gfx.SEMANTIC_TOP_PANEL,
                "AppCompat toolbar has a top panel role");
        check(megler.NativeSceneSemantics.panelRole(view) == 0,
                "ordinary views are not panels");
        com.bandcamp.android.root.Switcher switcher =
                (com.bandcamp.android.root.Switcher) unsafe.allocateInstance(com.bandcamp.android.root.Switcher.class);
        com.google.android.material.bottomnavigation.BottomNavigationView navigation =
                (com.google.android.material.bottomnavigation.BottomNavigationView)
                        unsafe.allocateInstance(com.google.android.material.bottomnavigation.BottomNavigationView.class);
        check(megler.NativeSceneSemantics.sceneRole(switcher) == megler.Gfx.SEMANTIC_BOTTOM_PANEL &&
                megler.NativeSceneSemantics.sceneRole(navigation) == megler.Gfx.SEMANTIC_BOTTOM_PANEL,
                "Bandcamp and Material bottom navigation roles");
        toolbar.setTestTitle(title);
        Field parent = View.class.getDeclaredField("mParent");
        parent.setAccessible(true);
        android.widget.ImageView icon =
                (android.widget.ImageView) unsafe.allocateInstance(android.widget.ImageView.class);
        android.graphics.drawable.VectorDrawable vector =
                (android.graphics.drawable.VectorDrawable)
                        unsafe.allocateInstance(android.graphics.drawable.VectorDrawable.class);
        com.bandcamp.android.home.widget.SwitcherButton switcherIcon =
                (com.bandcamp.android.home.widget.SwitcherButton)
                        unsafe.allocateInstance(com.bandcamp.android.home.widget.SwitcherButton.class);
        parent.set(switcherIcon, switcher);
        check(megler.NativeSceneSemantics.panelIconRole(switcherIcon, vector) == megler.Gfx.SEMANTIC_PANEL_ICON,
                "direct bottom navigation icon");
        parent.set(icon, switcher);
        check(megler.NativeSceneSemantics.panelIconRole(icon, vector) == 0,
                "other bottom navigation images are not assumed to be icons");
        parent.set(icon, toolbar);
        check(megler.NativeSceneSemantics.panelIconRole(icon, vector) == 0,
                "toolbar artwork is not automatically treated as an icon");
        androidx.appcompat.widget.ActionMenuView menu =
                (androidx.appcompat.widget.ActionMenuView)
                        unsafe.allocateInstance(androidx.appcompat.widget.ActionMenuView.class);
        parent.set(menu, toolbar);
        parent.set(icon, menu);
        check(megler.NativeSceneSemantics.panelIconRole(icon, vector) == megler.Gfx.SEMANTIC_PANEL_ICON,
                "vector action menu icon");
        android.graphics.drawable.ColorDrawable artwork =
                (android.graphics.drawable.ColorDrawable)
                        unsafe.allocateInstance(android.graphics.drawable.ColorDrawable.class);
        check(megler.NativeSceneSemantics.panelIconRole(icon, artwork) == 0,
                "action menu artwork is not treated as an icon");
        parent.set(icon, null);
        parent.set(title, toolbar);
        parent.set(subtitle, toolbar);
        Field platformBackground = View.class.getDeclaredField("mMeglerPlatformBackground");
        platformBackground.setAccessible(true);
        platformBackground.setBoolean(title, true);
        check(megler.NativeSceneSemantics.textRole(title) == megler.Gfx.SEMANTIC_PANEL_PAGE_TITLE,
                "AppCompat toolbar title");
        check(platformBackground.getBoolean(title), "role lookup does not mutate platform background state");
        check(megler.NativeSceneSemantics.textRole(subtitle) == megler.Gfx.SEMANTIC_PANEL_TEXT,
                "transparent toolbar subtitle belongs to the panel");
        title.setClickable(true);
        check(megler.NativeSceneSemantics.textRole(title) == megler.Gfx.SEMANTIC_PANEL_TEXT,
                "interactive title remains ordinary panel text");
        parent.set(title, null);
        parent.set(subtitle, null);
        title.setClickable(false);
        Field node = View.class.getDeclaredField("mMeglerNode");
        Field valid = View.class.getDeclaredField("mMeglerListValid");
        Field role = View.class.getDeclaredField("mMeglerRecordedSemanticRole");
        node.setAccessible(true);
        valid.setAccessible(true);
        role.setAccessible(true);
        node.set(switcherIcon, unsafe.allocateInstance(android.graphics.RenderNode.class));
        valid.setBoolean(switcherIcon, true);
        switcherIcon.setPressed(true);
        check(!valid.getBoolean(switcherIcon), "panel icon redraws when pressed");
        node.set(title, unsafe.allocateInstance(android.graphics.RenderNode.class));
        valid.setBoolean(title, true);
        toolbar.attachForTest(title);
        check(!valid.getBoolean(title), "reattached title invalidates its old display list");
        role.setInt(title, megler.Gfx.SEMANTIC_PANEL_PAGE_TITLE);
        valid.setBoolean(title, true);
        toolbar.detachForTest(title);
        androidx.appcompat.widget.Toolbar otherToolbar = new androidx.appcompat.widget.Toolbar(context);
        otherToolbar.attachForTest(title);
        check(!valid.getBoolean(title), "reparented text invalidates its old title role");
        TestGroup group = new TestGroup(context);
        toolbar.attachForTest(group);
        TextView label = (TextView) unsafe.allocateInstance(TextView.class);
        node.set(label, unsafe.allocateInstance(android.graphics.RenderNode.class));
        group.attach(label);
        check(megler.NativeSceneSemantics.textRole(label) == megler.Gfx.SEMANTIC_PANEL_TEXT,
                "transparent descendant belongs to panel");
        role.setInt(label, megler.Gfx.SEMANTIC_PANEL_TEXT);
        valid.setBoolean(label, true);
        group.setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(0xff000000));
        check(megler.NativeSceneSemantics.textRole(label) == 0 && !valid.getBoolean(label),
                "opaque ancestor invalidates recorded panel text");
        role.setInt(label, 0);
        valid.setBoolean(label, true);
        group.setBackgroundDrawable(null);
        check(megler.NativeSceneSemantics.textRole(label) == megler.Gfx.SEMANTIC_PANEL_TEXT &&
                !valid.getBoolean(label), "removing ancestor background restores panel text role");
        android.widget.Button button = (android.widget.Button) unsafe.allocateInstance(android.widget.Button.class);
        android.widget.EditText edit = (android.widget.EditText) unsafe.allocateInstance(android.widget.EditText.class);
        check(megler.NativeSceneSemantics.textRole(button) == megler.Gfx.SEMANTIC_BUTTON_TEXT,
                "button text has a control owner role");
        check(megler.NativeSceneSemantics.textRole(edit) == megler.Gfx.SEMANTIC_EDIT_TEXT,
                "editable text has a distinct owner role");
    }
}
