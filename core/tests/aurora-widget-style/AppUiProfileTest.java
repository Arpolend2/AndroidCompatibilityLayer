package megler;

/** App profiles: 4PDA 1.9.43's own checkboxes recognised, other versions and apps left to Android. */
public final class AppUiProfileTest {
    private static void check(boolean ok, String what) {
        if (!ok) throw new AssertionError(what);
    }

    public static void main(String[] args) {
        Class<?> box = ru.fourpda.client.Widgets.CheckboxView.class;
        Class<?> row = ru.fourpda.client.Widgets.CheckboxTextView.class;
        Class<?> edit = ru.fourpda.client.Widgets.ScrollingEditText.class;

        check(AppUiProfile.activate("ru.fourpda.client", 10943), "4PDA 1.9.43 has a profile");
        check(AppUiProfile.kindFor(box, 0x7f06010c) == AppUiProfile.CHECKBOX, "CheckboxView is a checkbox");
        check(AppUiProfile.kindFor(row, 0x7f060061) == AppUiProfile.CHECKBOX_TEXT, "CheckboxTextView is a checkbox row");
        check(AppUiProfile.kindFor(box, 0x7f0600d8) == AppUiProfile.NONE, "the expand arrow CheckboxView stays Android");
        check(AppUiProfile.kindFor(edit, 1) == AppUiProfile.NONE, "unprofiled classes stay Android");

        check(!AppUiProfile.activate("ru.fourpda.client", 10944), "another 4PDA version has no profile");
        check(AppUiProfile.kindFor(box, 0x7f06010c) == AppUiProfile.NONE, "another version keeps Android checkboxes");
        check(!AppUiProfile.activate("other.app", 10943), "other apps have no profile");
        check(AppUiProfile.kindFor(row, 1) == AppUiProfile.NONE, "other apps keep Android");

        float[] centred = AppUiProfile.box(AppUiProfile.CHECKBOX, 56, 36, 1f, false);
        check(centred != null && centred[2] == 32 && centred[0] == 12 && centred[1] == 2, "checkbox centred, at most 32 dp");
        float[] start = AppUiProfile.box(AppUiProfile.CHECKBOX_TEXT, 300, 42, 2f, false);
        check(start != null && start[0] == 0 && start[2] == 42 && start[1] == 0, "row box at the start, within the height");
        float[] end = AppUiProfile.box(AppUiProfile.CHECKBOX_TEXT, 300, 80, 2f, true);
        check(end != null && end[2] == 48 && end[0] == 252 && end[1] == 16, "row box at the end, 24 dp, centred vertically");
        check(AppUiProfile.box(AppUiProfile.CHECKBOX, 0, 20, 1f, false) == null, "an empty view has no box");
        System.out.println("AppUiProfileTest passed");
    }
}
