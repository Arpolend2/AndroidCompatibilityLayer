import android.hardware.display.DisplayManager;
import android.view.Display;

public final class DisplayCategoryTest {
    private static void check(boolean value, String description) {
        if (!value) throw new AssertionError(description);
    }

    private static void mainDisplay(DisplayManager manager, String category) {
        Display[] displays = manager.getDisplays(category);
        check(displays.length == 1 && displays[0] == manager.getDisplay(Display.DEFAULT_DISPLAY),
            "main display for " + category);
        check(displays[0].getType() == Display.TYPE_INTERNAL, "internal type for " + category);
    }

    public static void main(String[] args) throws Exception {
        DisplayManager manager = new DisplayManager();
        mainDisplay(manager, null);
        mainDisplay(manager, new String(DisplayManager.DISPLAY_CATEGORY_ALL_INCLUDING_DISABLED));
        mainDisplay(manager, new String(DisplayManager.DISPLAY_CATEGORY_BUILT_IN_DISPLAYS));
        check(manager.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION).length == 0, "no presentation display");
        check(manager.getDisplays(DisplayManager.DISPLAY_CATEGORY_REAR).length == 0, "no rear display");
        check(manager.getDisplays("example.UNKNOWN").length == 0, "no unknown category");
        check((Integer) Display.class.getMethod("getType").invoke(manager.getDisplay(0)) == Display.TYPE_INTERNAL,
            "reflective internal type");
        check(megler.Native.messages.contains("ACL display: built-in display category resolved"), "category diagnostic");
        check(megler.Native.messages.contains("ACL display: main display type is internal"), "type diagnostic");
        System.out.println("Display categories and internal type OK");
    }
}
