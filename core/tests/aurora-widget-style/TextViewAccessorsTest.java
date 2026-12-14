package android.widget;

import android.content.ContextWrapper;
import android.content.res.Resources;
import android.util.DisplayMetrics;
import android.view.ActionMode;
import android.view.Menu;
import android.view.MenuItem;

public final class TextViewAccessorsTest {
    private static final class TestContext extends ContextWrapper {
        private final Resources resources = new Resources((ClassLoader) null) {
            private final DisplayMetrics metrics = new DisplayMetrics();
            @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        };
        private final Resources.Theme theme = resources.newTheme();
        TestContext() { super(null); }
        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
        @Override public String getPackageName() { return "test.package"; }
        @Override public Object getSystemService(String service) { return null; }
    }

    private static final class Callback implements ActionMode.Callback {
        public boolean onCreateActionMode(ActionMode mode, Menu menu) { throw new AssertionError("unexpected action mode"); }
        public boolean onPrepareActionMode(ActionMode mode, Menu menu) { throw new AssertionError("unexpected prepare"); }
        public boolean onActionItemClicked(ActionMode mode, MenuItem item) { throw new AssertionError("unexpected click"); }
        public void onDestroyActionMode(ActionMode mode) { throw new AssertionError("unexpected destroy"); }
    }

    public static void main(String[] args) {
        android.os.Looper.prepareMainLooper();
        TextView view = new TextView(new TestContext());
        Callback insertion = new Callback();
        Callback selection = new Callback();
        view.setCustomInsertionActionModeCallback(insertion);
        view.setCustomSelectionActionModeCallback(selection);
        if (view.getCustomInsertionActionModeCallback() != insertion ||
            view.getCustomSelectionActionModeCallback() != selection)
            throw new AssertionError("custom callback identity was lost");
        view.setCustomInsertionActionModeCallback(null);
        if (view.getCustomInsertionActionModeCallback() != null ||
            view.getCustomSelectionActionModeCallback() != selection)
            throw new AssertionError("clearing insertion callback affected selection");
        String variation = "'wght' 550";
        view.setFontVariationSettings(variation);
        if (!variation.equals(view.getFontVariationSettings()))
            throw new AssertionError("font variation was not read back from Paint");
    }
}
