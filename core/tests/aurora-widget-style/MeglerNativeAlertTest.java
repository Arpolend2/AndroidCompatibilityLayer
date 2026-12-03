package android.app;

import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.text.SpannableString;
import android.text.style.ClickableSpan;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Display;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.AbsListView;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.Space;
import android.widget.TextView;
import java.lang.reflect.Method;
import megler.Native;
import megler.UiActions;
import org.json.JSONArray;
import org.json.JSONObject;

/** AndroidX AppCompat / Material alert dialogs (recognised by their AlertController layout) on the native page. */
public final class MeglerNativeAlertTest {
    private static final int PARENT = 0x7f0b0001, TOP = 0x7f0b0002, CONTENT = 0x7f0b0003, BUTTONS = 0x7f0b0004,
            TITLE = 0x7f0b0005, CUSTOM = 0x7f0b0006;

    private static final class TestResources extends Resources {
        final Configuration configuration = new Configuration();
        final DisplayMetrics metrics = new DisplayMetrics();
        final Resources.Bag themeBag = new Resources.Bag();
        TestResources() throws Exception {
            super((ClassLoader) null);
            configuration.uiMode = Configuration.UI_MODE_TYPE_NORMAL | Configuration.UI_MODE_NIGHT_NO;
            configuration.orientation = Configuration.ORIENTATION_LANDSCAPE;
            metrics.density = 1f;
            for (Method method : Resources.Bag.class.getDeclaredMethods()) {
                if (!method.getName().equals("put")) continue;
                method.setAccessible(true);
                if (method.getParameterCount() == 5)
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff000000, null, 0);
                else
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff000000, null, 0, 0x01030001);
                return;
            }
            throw new AssertionError("style bag put method not found");
        }
        @Override public Bag meglerBag(int id) { return themeBag; }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        @Override public String getString(int id) { return id == android.R.string.ok ? "OK" : "Cancel"; }
        @Override public int getIdentifier(String name, String type, String pkg) {
            if (!"id".equals(type) || pkg != null) return 0;
            switch (name) {
                case "parentPanel": return PARENT;
                case "topPanel": return TOP;
                case "contentPanel": return CONTENT;
                case "buttonPanel": return BUTTONS;
                case "alertTitle": return TITLE;
                case "customPanel": return CUSTOM;
                default: return 0;
            }
        }
    }

    private static final class TestContext extends ContextWrapper {
        final TestResources resources;
        final Resources.Theme theme;
        final TestWindowManager windows = new TestWindowManager();
        TestContext() throws Exception {
            super(null);
            resources = new TestResources();
            theme = resources.newTheme();
            theme.applyStyle(0x01030001, true);
        }
        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
        @Override public String getPackageName() { return "test.package"; }
        @Override public Context getApplicationContext() { return this; }
        @Override public android.content.ContentResolver getContentResolver() { return null; }
        @Override public Object getSystemService(String name) {
            return Context.WINDOW_SERVICE.equals(name) ? windows : null;
        }
    }

    private static final class TestWindowManager implements WindowManager {
        public Display getDefaultDisplay() { return null; }
        public void addView(View view, ViewGroup.LayoutParams params) { view.setLayoutParams(params); }
        public void updateViewLayout(View view, ViewGroup.LayoutParams params) {}
        public void removeView(View view) {}
        public void removeViewImmediate(View view) {}
    }

    /** The view tree AndroidX AlertController inflates (abc_alert_dialog_material / mtrl_alert_dialog). */
    private static final class CompatDialog extends Dialog {
        final LinearLayout top = new LinearLayout(getContext());
        final ImageView icon = new ImageView(getContext());
        final TextView title = new TextView(getContext());
        final FrameLayout content = new FrameLayout(getContext());
        final TextView message = new TextView(getContext());
        final FrameLayout custom = new FrameLayout(getContext());
        final Button positive = button(android.R.id.button1), negative = button(android.R.id.button2),
                neutral = button(android.R.id.button3);
        int positiveClicks, negativeClicks, cancels;
        String positiveText;
        CompatDialog(Context context) {
            super(context);
            LinearLayout parent = new LinearLayout(context);
            parent.setOrientation(LinearLayout.VERTICAL);
            parent.setId(PARENT);
            top.setId(TOP);
            icon.setId(android.R.id.icon);
            icon.setVisibility(View.GONE);
            title.setId(TITLE);
            top.addView(icon);
            top.addView(title);
            content.setId(CONTENT);
            LinearLayout scroll = new LinearLayout(context);
            scroll.setOrientation(LinearLayout.VERTICAL);
            message.setId(android.R.id.message);
            scroll.addView(message);
            scroll.addView(new Space(context));
            content.addView(scroll);
            custom.setId(CUSTOM);
            custom.setVisibility(View.GONE);
            LinearLayout buttons = new LinearLayout(context);
            buttons.setId(BUTTONS);
            buttons.addView(neutral);
            buttons.addView(new Space(context));
            buttons.addView(negative);
            buttons.addView(positive);
            neutral.setVisibility(View.GONE);
            parent.addView(new View(context));
            parent.addView(top);
            parent.addView(content);
            parent.addView(custom);
            parent.addView(buttons);
            parent.addView(new View(context));
            positive.setText("OK");
            positive.setOnClickListener(v -> {
                positiveClicks++;
                EditText editor = editor();
                positiveText = editor == null ? null : editor.getText().toString();
                dismiss();
            });
            negative.setText("Cancel");
            negative.setOnClickListener(v -> { negativeClicks++; cancel(); });
            setOnCancelListener(d -> cancels++);
            setContentView(parent);
        }
        private Button button(int id) {
            Button button = new Button(getContext());
            button.setId(id);
            return button;
        }
        EditText editor() {
            return custom.getChildCount() != 0 && custom.getChildAt(0) instanceof EditText
                    ? (EditText) custom.getChildAt(0) : null;
        }
        void customView(View view) {
            custom.removeAllViews();
            custom.addView(view);
            custom.setVisibility(View.VISIBLE);
        }
        void preDraw() { getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw(); }
    }

    /** Binds rows the way AndroidX AlertController's multi-choice adapter does: checks are applied in getView. */
    private static final class Rows extends BaseAdapter {
        final Context context;
        final ListView list;
        final String[] labels;
        final boolean[] checkedItems;
        int binds;
        Rows(Context context, ListView list, String[] labels, boolean[] checkedItems) {
            this.context = context;
            this.list = list;
            this.labels = labels;
            this.checkedItems = checkedItems;
        }
        @Override public int getCount() { return labels.length; }
        @Override public Object getItem(int position) { return labels[position]; }
        @Override public long getItemId(int position) { return position; }
        @Override public View getView(int position, View convert, ViewGroup parent) {
            binds++;
            TextView row = convert instanceof TextView ? (TextView) convert : new TextView(context);
            row.setText(labels[position]);
            if (checkedItems != null && checkedItems[position]) list.setItemChecked(position, true);
            return row;
        }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void deliver(int id, int action, int value) throws Exception {
        Method deliver = UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, action, value);
    }

    private static void deliverText(int id, String payload) throws Exception {
        Method deliver = UiActions.class.getDeclaredMethod("deliverText", int.class, String.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, payload);
    }

    private static JSONObject model() throws Exception { return new JSONObject(Native.uiPayload); }

    private static void expectAndroid(CompatDialog dialog, String reason) {
        Native.uiOperation = 0;
        dialog.show();
        check(Native.uiOperation == 0 && dialog.isShowing(), reason + " keeps the Android dialog");
        dialog.dismiss();
        check(Native.uiOperation == 0, reason + " sends no native close");
    }

    private static CompatDialog basic(Context context) {
        CompatDialog dialog = new CompatDialog(context);
        dialog.title.setText("Delete file?");
        dialog.message.setText("It cannot be restored");
        return dialog;
    }

    private static ListView choices(CompatDialog dialog, int mode, String[] labels, boolean[] checked, int[] clicked) {
        Context context = dialog.getContext();
        ListView list = new ListView(context);
        list.setChoiceMode(mode);
        list.setAdapter(new Rows(context, list, labels, checked));
        list.setOnItemClickListener((parent, view, position, id) -> {
            clicked[0] = position;
            if (checked != null) checked[position] = list.isItemChecked(position);
        });
        dialog.content.removeAllViews();
        dialog.content.addView(list);
        return list;
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Context context = new TestContext();
        Native.acceptUiRequest = true;

        CompatDialog dialog = basic(context);
        Native.uiOperation = 0;
        dialog.show();
        int id = Native.uiId;
        JSONObject model = model();
        JSONArray buttons = model.getJSONArray("buttons");
        check(Native.uiOperation == UiActions.OPEN && "dialog".equals(model.getString("kind"))
                && "Delete file?".equals(model.getString("title"))
                && "It cannot be restored".equals(model.getString("message"))
                && model.getBoolean("cancelable") && model.getInt("choiceMode") == AbsListView.CHOICE_MODE_NONE
                && model.getJSONArray("choices").length() == 0 && !model.has("editor") && !model.has("icon"),
                "AppCompat alert layout opens the native dialog with its title, message and cancelability");
        check(buttons.length() == 2 && buttons.getJSONObject(0).getInt("index") == 0
                && "OK".equals(buttons.getJSONObject(0).getString("text"))
                && buttons.getJSONObject(1).getInt("index") == 1
                && "Cancel".equals(buttons.getJSONObject(1).getString("text")),
                "visible AlertController buttons become native buttons; hidden neutral button is omitted");
        dialog.message.setText("Still cannot be restored");
        dialog.negative.setEnabled(false);
        dialog.preDraw();
        model = model();
        check(Native.uiOperation == UiActions.UPDATE && Native.uiId == id
                && "Still cannot be restored".equals(model.getString("message"))
                && !model.getJSONArray("buttons").getJSONObject(1).getBoolean("enabled")
                && model.getInt("choiceRevision") == 2,
                "application changes reach the native page on the next pre-draw");
        Native.uiOperation = 0;
        dialog.preDraw();
        check(Native.uiOperation == 0, "an unchanged dialog sends no update");
        deliver(id, UiActions.SELECT, 1);
        check(dialog.negativeClicks == 0 && dialog.isShowing(), "disabled button cannot be pressed natively");
        dialog.setCancelable(false);
        check(Native.uiOperation == UiActions.UPDATE && !model().getBoolean("cancelable"),
                "setCancelable reaches the native page");
        deliver(id, UiActions.BACK, 0);
        check(Native.uiOperation == UiActions.CLOSE && Native.uiId == id && dialog.isShowing() && dialog.cancels == 0,
                "Back on a non-cancelable dialog returns to the Android dialog instead of stranding the page");
        dialog.dismiss();

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        deliver(id, UiActions.SELECT, 0);
        check(dialog.positiveClicks == 1 && !dialog.isShowing() && Native.uiOperation == UiActions.CLOSE
                && Native.uiId == id, "native positive button performs the AppCompat click and the dismiss closes");
        deliver(id, UiActions.SELECT, 0);
        check(dialog.positiveClicks == 1, "late action after close is ignored");

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        deliver(id, UiActions.BACK, 0);
        check(dialog.cancels == 1 && !dialog.isShowing() && Native.uiOperation == UiActions.CLOSE,
                "native Back cancels a cancelable dialog");

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        deliver(id, UiActions.DISMISS, 0);
        check(dialog.cancels == 1 && !dialog.isShowing(), "page destroyed without an action cancels like Back");

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        deliver(id, UiActions.FAILED, 0);
        check(Native.uiOperation == UiActions.CLOSE && Native.uiId == id && dialog.isShowing(),
                "native page failure keeps the Android dialog");
        dialog.dismiss();

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        dialog.hide();
        check(Native.uiOperation == UiActions.CLOSE && Native.uiId == id, "hide closes the native page");
        dialog.show();
        check(Native.uiOperation == UiActions.OPEN && Native.uiId != id && dialog.isShowing(),
                "DialogFragment-style show after hide reopens the native page");
        id = Native.uiId;
        dialog.setOnKeyListener((d, keyCode, event) -> false);
        check(Native.uiOperation == UiActions.CLOSE && Native.uiId == id && dialog.isShowing(),
                "a key listener needs the Android dialog");
        dialog.dismiss();

        dialog = basic(context);
        dialog.icon.setImageDrawable(new BitmapDrawable(Bitmap.createBitmap(48, 48, Bitmap.Config.ARGB_8888)));
        dialog.icon.setVisibility(View.VISIBLE);
        dialog.show();
        check(Native.uiOperation == UiActions.OPEN && model().getString("icon").startsWith("data:image/png;base64,"),
                "title icon is sent to the native page");
        dialog.dismiss();

        dialog = new CompatDialog(context);
        dialog.title.setText("Ringtone");
        int[] clicked = {-1};
        ListView list = choices(dialog, AbsListView.CHOICE_MODE_SINGLE, new String[] {"Bell", "Chime", "Echo"}, null, clicked);
        list.setItemChecked(1, true);
        dialog.show();
        id = Native.uiId;
        model = model();
        JSONArray rows = model.getJSONArray("choices");
        check(Native.uiOperation == UiActions.OPEN && model.getInt("choiceMode") == AbsListView.CHOICE_MODE_SINGLE
                && rows.length() == 3 && "Echo".equals(rows.getJSONObject(2).getString("text"))
                && rows.getJSONObject(1).getBoolean("checked") && !rows.getJSONObject(0).getBoolean("checked"),
                "single-choice list becomes native choices with its checked row");
        int revision = model.getInt("choiceRevision");
        deliver(id, UiActions.SELECT, (revision << 16) | (3 + 2));
        model = model();
        check(clicked[0] == 2 && list.getCheckedItemPosition() == 2 && Native.uiOperation == UiActions.UPDATE
                && model.getJSONArray("choices").getJSONObject(2).getBoolean("checked")
                && model.getInt("choiceRevision") == revision + 1,
                "native choice performs the AppCompat item click and reflects the new check");
        deliver(id, UiActions.SELECT, (revision << 16) | 3);
        check(clicked[0] == 2 && list.getCheckedItemPosition() == 2, "choice from a stale model revision is ignored");
        dialog.dismiss();

        dialog = new CompatDialog(context);
        dialog.title.setText("Toppings");
        boolean[] toppings = {false, true, false};
        clicked[0] = -1;
        list = choices(dialog, AbsListView.CHOICE_MODE_MULTIPLE, new String[] {"Ham", "Olives", "Basil"}, toppings, clicked);
        dialog.show();
        id = Native.uiId;
        model = model();
        rows = model.getJSONArray("choices");
        check(model.getInt("choiceMode") == AbsListView.CHOICE_MODE_MULTIPLE
                && rows.getJSONObject(1).getBoolean("checked") && !rows.getJSONObject(0).getBoolean("checked"),
                "multi-choice checks that AndroidX applies while binding rows are read");
        revision = model.getInt("choiceRevision");
        deliver(id, UiActions.SELECT, (revision << 16) | 3);
        rows = model().getJSONArray("choices");
        check(clicked[0] == 0 && toppings[0] && rows.getJSONObject(0).getBoolean("checked")
                && rows.getJSONObject(1).getBoolean("checked"), "native multi-choice toggles the AppCompat row");
        Rows adapter = (Rows) list.getAdapter();
        int binds = adapter.binds;
        dialog.preDraw();
        check(adapter.binds == binds + 3, "rows are rebound for each pre-draw");
        dialog.dismiss();

        dialog = new CompatDialog(context);
        dialog.title.setText("Rename");
        EditText input = new EditText(context);
        input.setSingleLine(true);
        input.setText("abc");
        input.setSelection(3);
        dialog.customView(input);
        dialog.show();
        id = Native.uiId;
        JSONObject editor = model().getJSONObject("editor");
        check(Native.uiOperation == UiActions.OPEN && "abc".equals(editor.getString("text")) && input.isFocused(),
                "AppCompat dialog editor becomes the native text field and keeps Android focus");
        JSONObject state = new JSONObject().put("text", "abcd").put("selectionStart", 4).put("selectionEnd", 4)
                .put("composingStart", -1).put("composingEnd", -1);
        deliverText(id, new JSONObject().put("kind", "edit").put("seq", 1).put("revision", editor.getInt("revision"))
                .put("base", editor).put("state", state).toString());
        check("abcd".contentEquals(input.getText()) && "abcd".equals(model().getJSONObject("editor").getString("text")),
                "native typing reaches the AppCompat EditText");
        deliver(id, UiActions.SELECT, 0);
        check("abcd".equals(dialog.positiveText) && !dialog.isShowing(), "button sees the typed text");
        check(megler.InputMethods.claimNativeEditor(input), "native editor ownership is released on close");
        megler.InputMethods.releaseNativeEditor(input);

        dialog = basic(context);
        SpannableString link = new SpannableString("Read the terms");
        link.setSpan(new ClickableSpan() { @Override public void onClick(View widget) {} }, 0, 4, 0);
        dialog.message.setText(link);
        expectAndroid(dialog, "a link in the message");

        dialog = basic(context);
        CheckBox remember = new CheckBox(context);
        remember.setText("Do not ask again");
        dialog.customView(remember);
        expectAndroid(dialog, "a checkbox in the custom panel");

        dialog = basic(context);
        View tappable = new View(context);
        tappable.setOnClickListener(v -> {});
        dialog.customView(tappable);
        expectAndroid(dialog, "a clickable custom view");

        dialog = basic(context);
        dialog.customView(new android.widget.ProgressBar(context));
        expectAndroid(dialog, "a progress bar");

        dialog = basic(context);
        dialog.setOnKeyListener((d, keyCode, event) -> false);
        expectAndroid(dialog, "a key listener");

        Dialog plain = new Dialog(context);
        TextView body = new TextView(context);
        body.setText("Plain");
        plain.setContentView(body);
        Native.uiOperation = 0;
        plain.show();
        check(Native.uiOperation == 0 && plain.isShowing(), "a dialog without the AlertController layout stays Android");
        plain.dismiss();

        dialog = basic(context);
        Native.acceptUiRequest = false;
        dialog.show();
        check(dialog.isShowing(), "a rejected native request keeps the Android dialog");
        Native.acceptUiRequest = true;
        Native.uiOperation = 0;
        dialog.dismiss();
        check(Native.uiOperation == 0, "a rejected request is not closed natively");

        dialog = basic(context);
        dialog.show();
        id = Native.uiId;
        dialog.customView(new CheckBox(context));
        dialog.preDraw();
        check(Native.uiOperation == UiActions.CLOSE && Native.uiId == id && dialog.isShowing(),
                "a view that appears later returns the dialog to Android");
        dialog.dismiss();

        System.out.println("MeglerNativeAlert tests passed");
    }
}
