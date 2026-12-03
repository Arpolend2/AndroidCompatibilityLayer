package android.app;

import android.content.ContextWrapper;
import android.content.res.Configuration;
import android.content.res.Resources;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.content.Context;
import android.view.Display;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.TextView;
import java.lang.reflect.Method;

public final class AlertDialogSurfaceTest {
    private static final class TestResources extends Resources {
        final Configuration configuration = new Configuration();
        final DisplayMetrics metrics = new DisplayMetrics();
        final Resources.Bag themeBag = new Resources.Bag();
        final Drawable toastFrame = new ColorDrawable(0xff765432);
        TestResources(int mode, int textColor, float density) throws Exception {
            super((ClassLoader) null);
            configuration.uiMode = Configuration.UI_MODE_TYPE_NORMAL | mode;
            metrics.density = density;
            for (Method method : Resources.Bag.class.getDeclaredMethods()) {
                if (!method.getName().equals("put")) continue;
                method.setAccessible(true);
                if (method.getParameterCount() == 5)
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8, textColor, null, 0);
                else
                    method.invoke(themeBag, android.R.attr.textColorPrimary, TypedValue.TYPE_INT_COLOR_ARGB8, textColor, null, 0, 0x01030001);
                return;
            }
            throw new AssertionError("style bag put method not found");
        }
        @Override public Bag meglerBag(int id) { return themeBag; }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        @Override public String getString(int id) { return id == android.R.string.ok ? "OK" : "Cancel"; }
        @Override public Drawable getDrawable(int id, Theme theme) {
            return id == android.R.drawable.toast_frame ? toastFrame : super.getDrawable(id, theme);
        }
    }

    private static final class TestContext extends ContextWrapper {
        final TestResources resources;
        final Resources.Theme theme;
        final TestWindowManager windows = new TestWindowManager();
        TestContext(int mode, int textColor, float density) throws Exception {
            super(null);
            resources = new TestResources(mode, textColor, density);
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

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static void flushMainQueue() throws Exception {
        boolean[] flushed = {false};
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> flushed[0] = true);
        Method next = android.os.MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        while (!flushed[0]) {
            android.os.Message message = (android.os.Message) next.invoke(android.os.Looper.myQueue(), false);
            if (message != null) message.getTarget().dispatchMessage(message);
        }
    }

    private static void testComposingInput(Context context) {
        android.view.inputmethod.BaseInputConnection input =
                new android.view.inputmethod.BaseInputConnection(new View(context), true);
        android.text.Editable text = input.getEditable();
        text.append("abc");
        text.setFilters(new android.text.InputFilter[] { new android.text.InputFilter.LengthFilter(4) });
        android.text.Selection.setSelection(text, 1);
        final int[] changes = { 0 };
        text.setSpan(new android.text.TextWatcher() {
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            public void onTextChanged(CharSequence s, int start, int before, int count) { changes[0]++; }
            public void afterTextChanged(android.text.Editable s) {}
        }, 0, text.length(), android.text.Spanned.SPAN_INCLUSIVE_INCLUSIVE);
        input.setComposingText("XY", 1);
        check("aXbc".contentEquals(text) && changes[0] == 1, "composition uses filters and watchers");
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 1
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 2,
                "composition range follows filtered text");
        text.setFilters(new android.text.InputFilter[0]);
        text.insert(0, "!");
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 2
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 3,
                "composition range follows application edits");
        input.setComposingText("YZ", 1);
        check("!aYZbc".contentEquals(text)
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 4,
                "subsequent preedit replaces the current composition");
        input.commitText("Q", 1);
        check("!aQbc".contentEquals(text)
                && android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == -1,
                "commit replaces and clears composition");
        input.setComposingRegion(4, 1);
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 1
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 4,
                "composing region normalizes reversed bounds");
        input.finishComposingText();
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == -1,
                "finish removes composition");
        input.setSelection(1, 1);
        input.setComposingText("\ud83d\ude00", 1);
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text)
                - android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 2,
                "composition offsets use UTF-16");
        input.setComposingText("", 1);
        check(android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == -1,
                "empty composition removes the span");
        text.replace(0, text.length(), "abCDxy");
        input.setComposingRegion(2, 4);
        input.setSelection(3, 3);
        check(input.deleteSurroundingText(1, 1) && "aCDy".contentEquals(text)
                && android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 1
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 3,
                "surrounding deletion preserves and shifts the composition");
        input.setComposingText("Z", 1);
        check("aZy".contentEquals(text), "new preedit replaces the preserved composition");
        android.text.Selection.removeSelection(text);
        check(!input.deleteSurroundingText(1, 1) && "aZy".contentEquals(text),
                "surrounding deletion rejects an absent selection");
        text.replace(0, text.length(), "a\ud83d\ude00X\ud83d\ude01b");
        input.setComposingRegion(3, 4);
        input.setSelection(4, 4);
        check(input.deleteSurroundingTextInCodePoints(1, 1) && "aXb".contentEquals(text)
                && android.view.inputmethod.BaseInputConnection.getComposingSpanStart(text) == 1
                && android.view.inputmethod.BaseInputConnection.getComposingSpanEnd(text) == 2,
                "code point deletion preserves the composition and removes complete surrogate pairs");
        input.finishComposingText();
        text.replace(0, text.length(), "a\ud83dX");
        input.setSelection(2, 2);
        check(input.deleteSurroundingTextInCodePoints(1, 1) && "a\ud83dX".contentEquals(text),
                "code point deletion leaves malformed surrogate text unchanged");
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        TestContext dayWithLightText = new TestContext(Configuration.UI_MODE_NIGHT_NO, 0xffffffff, 2f);
        TestContext nightWithDarkText = new TestContext(Configuration.UI_MODE_NIGHT_YES, 0xff000000, 1f);
        TypedValue text = new TypedValue();
        check(dayWithLightText.getTheme().resolveAttribute(android.R.attr.textColorPrimary, text, true)
                && text.data == 0xffffffff, "day theme has light text");
        check(nightWithDarkText.getTheme().resolveAttribute(android.R.attr.textColorPrimary, text, true)
                && text.data == 0xff000000, "night theme has dark text");
        megler.Native.acceptUiRequest = false;
        AlertDialog fallback = new AlertDialog.Builder(dayWithLightText).setMessage("Fallback").create();
        Drawable appDialogBackground = new ColorDrawable(0xff765432);
        fallback.getWindow().setBackgroundDrawable(appDialogBackground);
        fallback.show();
        java.lang.reflect.Field windowBackground = android.view.Window.class.getDeclaredField("mBackground");
        windowBackground.setAccessible(true);
        check(windowBackground.get(fallback.getWindow()) == appDialogBackground,
                "Android fallback dialog keeps its app-provided window background");
        fallback.dismiss();

        android.widget.Toast themedToast = android.widget.Toast.makeText(
                dayWithLightText, "Theme toast", android.widget.Toast.LENGTH_SHORT);
        Method makeToastView = android.widget.Toast.class.getDeclaredMethod("makeView");
        makeToastView.setAccessible(true);
        TextView toastView = (TextView) makeToastView.invoke(themedToast);
        check(toastView.getBackground() == dayWithLightText.resources.toastFrame,
                "Android fallback toast uses the app's platform toast drawable");

        int[] clicked = {0}, dismissed = {0}, canceled = {0};
        megler.Native.acceptUiRequest = true;
        AlertDialog dialog = new AlertDialog.Builder(dayWithLightText)
                .setTitle("Question").setMessage("Message")
                .setPositiveButton("OK", (d, which) -> clicked[0]++)
                .setOnDismissListener(d -> dismissed[0]++)
                .setOnCancelListener(d -> canceled[0]++).create();
        dialog.show();
        int id = megler.Native.uiId;
        org.json.JSONObject model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "dialog".equals(model.getString("kind")), "native dialog opens");
        Method deliver = megler.UiActions.class.getDeclaredMethod("deliver", int.class, int.class, int.class);
        deliver.setAccessible(true);
        deliver.invoke(null, id, megler.UiActions.SELECT, 0);
        deliver.invoke(null, id, megler.UiActions.SELECT, 0);
        check(clicked[0] == 1 && dismissed[0] == 1 && canceled[0] == 0
                && megler.Native.uiOperation == megler.UiActions.CLOSE, "button and dismiss delivered once");

        dialog = new AlertDialog.Builder(dayWithLightText).setMessage("Question")
                .setOnCancelListener(d -> canceled[0]++).create();
        dialog.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        check(canceled[0] == 1 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "back cancels and closes native dialog");

        dialog = new AlertDialog.Builder(dayWithLightText).setMessage("Wait")
                .setCancelable(false).create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(!model.getBoolean("cancelable"), "non-cancelable state is sent to native page");
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        check(dialog.isShowing() && canceled[0] == 1, "back does not cancel non-cancelable dialog");
        dialog.dismiss();
        check(megler.Native.uiOperation == megler.UiActions.CLOSE, "programmatic dismiss closes native dialog");

        megler.Native.uiOperation = 0;
        dialog = new AlertDialog.Builder(dayWithLightText).setView(new View(dayWithLightText)).create();
        dialog.show();
        check(dialog.isShowing() && megler.Native.uiOperation == 0, "custom view remains Android");
        dialog.dismiss();
        megler.Native.uiOperation = 0;
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setOnKeyListener((d, key, event) -> false).create();
        dialog.show();
        check(dialog.isShowing() && megler.Native.uiOperation == 0, "key listener remains Android");
        dialog.dismiss();
        int[] single = {-1};
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(new CharSequence[] {"One", "Two"}, 0,
                        (d, which) -> single[0] = which).create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getInt("choiceMode") == 1
                && model.getJSONArray("choices").getJSONObject(0).getBoolean("checked")
                && !model.getJSONArray("choices").getJSONObject(1).getBoolean("checked"),
                "single choice initial state");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 4);
        check(single[0] == 1 && dialog.isShowing() && dialog.getListView().isItemChecked(1)
                && !dialog.getListView().isItemChecked(0), "single choice updates Android without dismissing");
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getInt("choiceRevision") == 2
                && model.getJSONArray("choices").getJSONObject(1).getBoolean("checked"),
                "single choice update reaches native UI");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        check(single[0] == 1 && dialog.getListView().isItemChecked(1), "stale choice is ignored");
        dialog.dismiss();

        CharSequence[] mutableItems = {new StringBuilder("Before"), "Other"};
        single[0] = -1;
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(mutableItems, 0, (d, which) -> single[0] = which).create();
        dialog.show();
        id = megler.Native.uiId;
        dialog.getListView().setItemChecked(1, true);
        ((StringBuilder) mutableItems[0]).append(" changed");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(single[0] == -1 && model.getInt("choiceRevision") == 2
                && model.getJSONArray("choices").getJSONObject(1).getBoolean("checked")
                && "Before changed".equals(model.getJSONArray("choices").getJSONObject(0).getString("text")),
                "changed Android model rejects stale click and updates native choices");
        dialog.getListView().setAdapter(new android.widget.BaseAdapter() {
            public int getCount() { return 1; }
            public Object getItem(int position) { return "Replacement"; }
            public long getItemId(int position) { return position; }
            public View getView(int position, View convertView, ViewGroup parent) { return new View(dayWithLightText); }
        });
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16) | 3);
        check(single[0] == -1 && dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "replaced adapter closes native page without dispatching old choice");
        dialog.dismiss();

        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(new CharSequence[] {"One"}, 0, (d, which) -> {}).create();
        dialog.show();
        id = megler.Native.uiId;
        dialog.getListView().setChoiceMode(android.widget.AbsListView.CHOICE_MODE_MULTIPLE);
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        check(dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "changed choice mode closes native page");
        dialog.dismiss();

        boolean[] checked = {false, true};
        int[] multi = {-1, -1};
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setMultiChoiceItems(new CharSequence[] {"One", "Two"}, checked,
                        (d, which, value) -> { multi[0] = which; multi[1] = value ? 1 : 0; }).create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getInt("choiceMode") == 2, "multiple choice mode reaches native UI");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 4);
        check(multi[0] == 1 && multi[1] == 0 && !checked[1]
                && !dialog.getListView().isItemChecked(1), "multi choice toggles and dispatches");
        deliver.invoke(null, id, megler.UiActions.SELECT, (2 << 16) | 3);
        check(multi[0] == 0 && multi[1] == 1 && checked[0], "multiple choices remain independent");
        dialog.dismiss();

        int[] plainItem = {-1};
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setItems(new CharSequence[] {"Plain", "Second"}, (d, which) -> plainItem[0] = which)
                .create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && model.getInt("choiceMode") == android.widget.AbsListView.CHOICE_MODE_NONE
                && "Plain".equals(model.getJSONArray("choices").getJSONObject(0).getString("text")),
                "plain item list uses native text rows");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        check(plainItem[0] == 0 && !dialog.isShowing(), "plain native item dispatches and dismisses");

        int[] adapterItem = {-1};
        android.widget.BaseAdapter textAdapter = new android.widget.BaseAdapter() {
            public int getCount() { return 2; }
            public Object getItem(int position) { return "Adapter " + position; }
            public long getItemId(int position) { return position + 10; }
            public boolean isEnabled(int position) { return position == 0; }
            public View getView(int position, View convertView, ViewGroup parent) {
                TextView text = convertView instanceof TextView ? (TextView) convertView
                        : new TextView(dayWithLightText);
                text.setText(getItem(position).toString());
                return text;
            }
        };
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setAdapter(textAdapter, (d, which) -> adapterItem[0] = which).create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "Adapter 0".equals(model.getJSONArray("choices").getJSONObject(0).getString("text"))
                && !model.getJSONArray("choices").getJSONObject(1).getBoolean("enabled"),
                "standard text adapter and disabled rows are represented natively");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 4);
        check(adapterItem[0] == -1 && dialog.isShowing(), "disabled adapter row is not dispatched");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        check(adapterItem[0] == 0 && !dialog.isShowing(), "enabled adapter row dispatches");

        dialog = new AlertDialog.Builder(dayWithLightText)
                .setAdapter(new android.widget.BaseAdapter() {
                    public int getCount() { return 1; }
                    public Object getItem(int position) { return "Custom"; }
                    public long getItemId(int position) { return position; }
                    public View getView(int position, View convertView, ViewGroup parent) {
                        return new View(dayWithLightText);
                    }
                }, (d, which) -> {}).create();
        megler.Native.uiOperation = 0;
        dialog.show();
        check(dialog.isShowing() && megler.Native.uiOperation == 0,
                "custom adapter rows stay Android-rendered");
        dialog.dismiss();

        android.database.MatrixCursor cursor = new android.database.MatrixCursor(
                new String[] {"label", "checked"});
        cursor.addRow(new Object[] {"Cursor one", 1});
        cursor.addRow(new Object[] {"Cursor two", 0});
        int[] cursorItem = {-1};
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setCursor(cursor, (d, which) -> cursorItem[0] = which, "label").create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "Cursor one".equals(model.getJSONArray("choices").getJSONObject(0).getString("text")),
                "cursor labels are extracted as native text");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 4);
        check(cursorItem[0] == 1 && !dialog.isShowing(), "cursor row click reaches listener");

        cursorItem[0] = -1;
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(cursor, 1, "label", (d, which) -> cursorItem[0] = which).create();
        dialog.show();
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getInt("choiceMode") == android.widget.AbsListView.CHOICE_MODE_SINGLE
                && model.getJSONArray("choices").getJSONObject(1).getBoolean("checked"),
                "cursor single-choice selection is preserved");
        dialog.dismiss();

        int[] cursorMulti = {-1, -1};
        dialog = new AlertDialog.Builder(dayWithLightText)
                .setMultiChoiceItems(cursor, "checked", "label",
                        (d, which, value) -> { cursorMulti[0] = which; cursorMulti[1] = value ? 1 : 0; })
                .create();
        dialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getInt("choiceMode") == android.widget.AbsListView.CHOICE_MODE_MULTIPLE
                && model.getJSONArray("choices").getJSONObject(0).getBoolean("checked")
                && !model.getJSONArray("choices").getJSONObject(1).getBoolean("checked"),
                "cursor multi-choice state is preserved");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 4);
        check(cursorMulti[0] == 1 && cursorMulti[1] == 1, "cursor multi-choice callback is delivered");
        dialog.dismiss();

        android.widget.BaseAdapter longTextAdapter = new android.widget.BaseAdapter() {
            public int getCount() { return 120; }
            public Object getItem(int position) { return "Choice " + position; }
            public long getItemId(int position) { return position + 100; }
            public boolean isEnabled(int position) { return position != 1; }
            public View getView(int position, View convertView, ViewGroup parent) {
                TextView text = convertView instanceof TextView ? (TextView) convertView
                        : new TextView(dayWithLightText);
                text.setText(getItem(position).toString());
                return text;
            }
        };
        int[] popupItem = {-1}, popupDismissed = {0};
        android.widget.ListPopupWindow listPopup = new android.widget.ListPopupWindow(dayWithLightText);
        listPopup.setAdapter(longTextAdapter);
        listPopup.setAnchorView(new View(dayWithLightText));
        listPopup.setSelection(3);
        listPopup.setOnItemClickListener((parent, view, position, itemId) -> popupItem[0] = position);
        listPopup.setOnDismissListener(() -> popupDismissed[0]++);
        int nativeRequestBeforeTextPopup = megler.Native.uiId;
        int nativeOperationBeforeTextPopup = megler.Native.uiOperation;
        listPopup.show();
        check(listPopup.isShowing(), "ordinary text ListPopupWindow opens in Android");
        check(megler.Native.uiId == nativeRequestBeforeTextPopup
                && megler.Native.uiOperation == nativeOperationBeforeTextPopup,
                "ordinary text ListPopupWindow does not request the native menu bridge");
        check(listPopup.performItemClick(4) && popupItem[0] == 4 && listPopup.isShowing(),
                "Android ListPopupWindow selection callback is preserved");
        listPopup.setSelection(4);
        listPopup.dismiss();
        check(popupDismissed[0] == 1 && megler.Native.uiId == nativeRequestBeforeTextPopup,
                "Android ListPopupWindow dismiss callback runs once without a native menu request");

        android.widget.ListPopupWindow fallbackPopup = new android.widget.ListPopupWindow(dayWithLightText);
        java.lang.reflect.Method enableNative = android.widget.ListPopupWindow.class
                .getDeclaredMethod("meglerSetNativeChoice");
        enableNative.setAccessible(true);
        enableNative.invoke(fallbackPopup);
        fallbackPopup.setAdapter(longTextAdapter);
        fallbackPopup.setAnchorView(new View(dayWithLightText));
        megler.Native.acceptUiRequest = false;
        fallbackPopup.show();
        int rejectedId = megler.Native.uiId;
        check(fallbackPopup.isShowing(), "rejected native list shows Android fallback");
        megler.Native.acceptUiRequest = true;
        longTextAdapter.notifyDataSetChanged();
        check(fallbackPopup.isShowing() && megler.Native.uiId == rejectedId,
                "visible Android list does not open a second native popup during an update");
        fallbackPopup.dismiss();
        fallbackPopup.show();
        check(megler.Native.uiId != rejectedId && megler.Native.uiOperation == megler.UiActions.OPEN,
                "native list can open after the Android popup is dismissed");
        fallbackPopup.dismiss();

        android.widget.Spinner dropdownSpinner = new android.widget.Spinner(dayWithLightText,
                android.widget.Spinner.MODE_DROPDOWN);
        dropdownSpinner.setAdapter(longTextAdapter);
        dropdownSpinner.layout(0, 0, 300, 48);
        dropdownSpinner.performClick();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "menu".equals(model.getString("kind"))
                && model.getJSONArray("items").length() == 120
                && model.getJSONArray("items").getJSONObject(0).getBoolean("checked")
                && model.getJSONArray("items").getJSONObject(0).getBoolean("radio"),
                "dropdown Spinner opens native list with current selection");
        check(model.optJSONObject("anchor") != null && model.getJSONObject("anchor").getInt("width") == 300
                && model.getJSONObject("anchor").getInt("height") == 48,
                "dropdown Spinner anchors the Aurora popup to the Spinner");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 6);
        check(dropdownSpinner.getSelectedItemPosition() == 6
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "dropdown Spinner selection reaches Android and closes");

        android.widget.Spinner dialogSpinner = new android.widget.Spinner(dayWithLightText,
                android.widget.Spinner.MODE_DIALOG);
        dialogSpinner.setAdapter(longTextAdapter);
        dialogSpinner.setPrompt("Choose");
        dialogSpinner.performClick();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.OPEN
                && "dialog".equals(model.getString("kind"))
                && "Choose".equals(model.getString("title"))
                && model.getInt("choiceMode") == android.widget.AbsListView.CHOICE_MODE_SINGLE,
                "dialog-mode Spinner uses native single-choice AlertDialog");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 10);
        check(dialogSpinner.getSelectedItemPosition() == 7
                && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "dialog-mode Spinner selection reaches Android and closes");

        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(new CharSequence[] {}, -1, (d, which) -> {}).create();
        dialog.show();
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getJSONArray("choices").length() == 0, "empty choice list opens");
        dialog.dismiss();

        dialog = new AlertDialog.Builder(dayWithLightText)
                .setSingleChoiceItems(new CharSequence[] {"One", "Two"}, 0, (d, which) -> {}).create();
        dialog.show();
        id = megler.Native.uiId;
        dialog.getListView().setItemChecked(1, true);
        megler.Native.acceptUiRequest = false;
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 3);
        check(dialog.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "rejected update closes native page and preserves Android dialog");
        dialog.dismiss();
        megler.Native.acceptUiRequest = false;
        dialog = new AlertDialog.Builder(dayWithLightText).setMessage("Fallback").create();
        dialog.show();
        check(dialog.isShowing(), "rejected native dialog leaves Android dialog usable");
        dialog.dismiss();
        megler.Native.acceptUiRequest = true;
        int[] time = {-1, -1}, timeDismissed = {0}, timeCanceled = {0};
        TimePickerDialog timeDialog = new TimePickerDialog(dayWithLightText,
                (view, hour, minute) -> { time[0] = hour; time[1] = minute; }, 13, 30, true);
        timeDialog.setOnDismissListener(d -> timeDismissed[0]++);
        timeDialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check("timePicker".equals(model.getString("kind")) && model.getInt("hour") == 13
                && model.getInt("minute") == 30 && model.getBoolean("is24"),
                "native time picker receives Android time");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | (23 * 60 + 59));
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | (23 * 60 + 59));
        check(time[0] == 23 && time[1] == 59 && timeDismissed[0] == 1
                && megler.Native.uiOperation == megler.UiActions.CLOSE, "time selection and close occur once");

        TimePickerDialog canceledTime = new TimePickerDialog(dayWithLightText, null, 1, 2, true);
        canceledTime.setOnCancelListener(d -> timeCanceled[0]++);
        canceledTime.setOnDismissListener(d -> timeDismissed[0]++);
        canceledTime.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        check(!canceledTime.isShowing() && timeCanceled[0] == 1 && timeDismissed[0] == 2,
                "native time back cancels and dismisses once");
        timeCanceled[0] = 0;

        TimePickerDialog guarded = new TimePickerDialog(dayWithLightText,
                (view, hour, minute) -> { time[0] = hour; time[1] = minute; }, 4, 5, false);
        guarded.setOnCancelListener(d -> timeCanceled[0]++);
        guarded.show();
        id = megler.Native.uiId;
        guarded.setCancelable(false);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(!model.getBoolean("cancelable") && model.getInt("revision") == 2, "cancelability update uses revision");
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | 5);
        check(guarded.isShowing() && timeCanceled[0] == 0 && time[0] == 23,
                "stale selection and back cannot dismiss non-cancelable time dialog");
        guarded.updateTime(7, 45);
        check(guarded.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE
                && guarded.getTimePicker().getHour() == 7, "programmatic time change preserves Android dialog");
        guarded.dismiss();
        TimePickerDialog midnight = new TimePickerDialog(dayWithLightText,
                (view, hour, minute) -> { time[0] = hour; time[1] = minute; }, 12, 45, false);
        midnight.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(!model.getBoolean("is24"), "12-hour mode is passed to the native picker");
        midnight.getButton(android.content.DialogInterface.BUTTON_POSITIVE).setEnabled(false);
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(midnight.isShowing() && time[0] == 23 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "disabled accept closes the native page without selecting a time");
        midnight.dismiss();
        midnight = new TimePickerDialog(dayWithLightText,
                (view, hour, minute) -> { time[0] = hour; time[1] = minute; }, 12, 45, false);
        midnight.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(time[0] == 0 && time[1] == 0 && !midnight.isShowing(), "midnight selection succeeds");

        TimePickerDialog disabled = new TimePickerDialog(dayWithLightText, null, 1, 2, true);
        disabled.getTimePicker().setEnabled(false);
        megler.Native.uiOperation = 0;
        disabled.show();
        check(disabled.isShowing() && megler.Native.uiOperation != megler.UiActions.OPEN,
                "disabled picker remains in Android");
        disabled.dismiss();

        TimePickerDialog closedByListener = new TimePickerDialog(dayWithLightText, null, 1, 2, true);
        closedByListener.show();
        id = megler.Native.uiId;
        closedByListener.getTimePicker().setOnTimeChangedListener((view, hour, minute) -> closedByListener.dismiss());
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 16) | (3 * 60 + 4));
        check(!closedByListener.isShowing() && closedByListener.getTimePicker().getMinute() == 2,
                "dismissal during hour callback stops applying native selection");

        int[] date = {-1, -1, -1};
        DatePickerDialog dateDialog = new DatePickerDialog(dayWithLightText,
                (view, year, month, day) -> { date[0] = year; date[1] = month; date[2] = day; }, 2024, 1, 28);
        java.util.Calendar dateLimit = java.util.Calendar.getInstance();
        dateLimit.clear(); dateLimit.set(2024, 1, 29);
        dateDialog.getDatePicker().setMinDate(dateLimit.getTimeInMillis());
        dateLimit.set(2024, 2, 1);
        dateDialog.getDatePicker().setMaxDate(dateLimit.getTimeInMillis());
        dateDialog.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check("datePicker".equals(model.getString("kind")) && model.getInt("day") == 29,
                "date picker opens with the clamped Android date");
        check(model.getInt("minDay") == (2024 << 9) + (1 << 5) + 29
                && model.getInt("maxDay") == (2024 << 9) + (2 << 5) + 1,
                "date picker receives local calendar bounds");
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 23) | (2024 << 9) | (1 << 5) | 29);
        check(date[0] == 2024 && date[1] == 1 && date[2] == 29 && !dateDialog.isShowing(),
                "leap day at minimum boundary is delivered");

        int[] dateCanceled = {0}, dateDismissed = {0};
        DatePickerDialog canceledDate = new DatePickerDialog(dayWithLightText, null, 2024, 1, 29);
        canceledDate.setOnCancelListener(d -> dateCanceled[0]++);
        canceledDate.setOnDismissListener(d -> dateDismissed[0]++);
        canceledDate.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        deliver.invoke(null, id, megler.UiActions.DISMISS, 0);
        check(!canceledDate.isShowing() && dateCanceled[0] == 1 && dateDismissed[0] == 1,
                "native date back cancels and dismisses once");

        DatePickerDialog outOfRange = new DatePickerDialog(dayWithLightText,
                (view, year, month, day) -> date[2] = day, 2024, 1, 29);
        dateLimit.set(2024, 1, 29);
        outOfRange.getDatePicker().setMinDate(dateLimit.getTimeInMillis());
        dateLimit.set(2024, 2, 1);
        outOfRange.getDatePicker().setMaxDate(dateLimit.getTimeInMillis());
        outOfRange.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 23) | (2024 << 9) | (2 << 5) | 2);
        check(outOfRange.isShowing() && date[2] == 29 && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "out-of-range selection does not clamp and accept");
        outOfRange.dismiss();

        DatePickerDialog invalidDate = new DatePickerDialog(dayWithLightText, null, 2024, 1, 29);
        invalidDate.show();
        id = megler.Native.uiId;
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 23) | (2023 << 9) | (1 << 5) | 29);
        check(invalidDate.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "invalid leap day is rejected");
        invalidDate.dismiss();

        DatePickerDialog staleDate = new DatePickerDialog(dayWithLightText, null, 2024, 1, 29);
        staleDate.show();
        id = megler.Native.uiId;
        staleDate.setCancelable(false);
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        deliver.invoke(null, id, megler.UiActions.SELECT, (1 << 23) | (2024 << 9) | (1 << 5) | 29);
        check(staleDate.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "non-cancelable back and stale date preserve the Android dialog");
        staleDate.dismiss();
        if (args.length == 1 && "pickers".equals(args[0])) {
            System.out.println("Picker dialog tests passed");
            return;
        }

        int[] progressClicks = {0};
        ProgressDialog progress = new ProgressDialog(dayWithLightText);
        progress.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
        progress.setMax(200);
        progress.setProgress(20);
        progress.setMessage("Loading");
        progress.setButton(android.content.DialogInterface.BUTTON_POSITIVE, "OK",
                (d, which) -> progressClicks[0]++);
        progress.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check("progress".equals(model.getString("kind")) && !model.getBoolean("spinner")
                && model.getInt("max") == 200 && model.getInt("value") == 20,
                "determinate progress opens with current state");
        progress.setProgress(80);
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(megler.Native.uiOperation == megler.UiActions.UPDATE && model.getInt("value") == 80
                && model.getInt("revision") == 2, "progress update advances revision");
        deliver.invoke(null, id, megler.UiActions.SELECT, 1 << 16);
        check(progress.isShowing() && progressClicks[0] == 0, "stale progress action is ignored");
        deliver.invoke(null, id, megler.UiActions.SELECT, 2 << 16);
        check(!progress.isShowing() && progressClicks[0] == 1
                && megler.Native.uiOperation == megler.UiActions.CLOSE, "progress button dismisses once");
        ProgressDialog spinner = new ProgressDialog(dayWithLightText);
        spinner.setCancelable(false);
        spinner.show();
        id = megler.Native.uiId;
        model = new org.json.JSONObject(megler.Native.uiPayload);
        check(model.getBoolean("spinner") && model.getBoolean("indeterminate"),
                "spinner progress opens natively");
        deliver.invoke(null, id, megler.UiActions.BACK, 0);
        check(spinner.isShowing(), "non-cancelable progress ignores back");
        spinner.dismiss();
        ProgressDialog secondary = new ProgressDialog(dayWithLightText);
        secondary.setProgressStyle(ProgressDialog.STYLE_HORIZONTAL);
        secondary.show();
        secondary.setSecondaryProgress(5);
        check(secondary.isShowing() && megler.Native.uiOperation == megler.UiActions.CLOSE,
                "unsupported secondary progress returns to Android dialog");
        secondary.dismiss();

        java.lang.reflect.Field toastHandler = android.widget.Toast.class.getDeclaredField("sHandler");
        toastHandler.setAccessible(true);
        toastHandler.set(null, new android.os.Handler(android.os.Looper.getMainLooper()));
        Method showToast = android.widget.Toast.class.getDeclaredMethod("display", android.widget.Toast.class);
        Method hideToast = android.widget.Toast.class.getDeclaredMethod("hide", android.widget.Toast.class);
        showToast.setAccessible(true);
        hideToast.setAccessible(true);
        int[] toastCallbacks = {0, 0};
        android.widget.Toast toast = android.widget.Toast.makeText(dayWithLightText, "Toast test", android.widget.Toast.LENGTH_SHORT);
        toast.addCallback(new android.widget.Toast.Callback() {
            public void onToastShown() { toastCallbacks[0]++; }
            public void onToastHidden() { toastCallbacks[1]++; }
        });
        showToast.invoke(null, toast);
        int toastId = megler.Native.uiId;
        check(megler.Native.uiOperation == megler.UiActions.TOAST_OPEN
                && "Toast test".equals(new org.json.JSONObject(megler.Native.uiPayload).getString("text"))
                && toastCallbacks[0] == 1, "text toast opens natively");
        toast.cancel();
        flushMainQueue();
        check(megler.Native.uiOperation == megler.UiActions.TOAST_CLOSE
                && megler.Native.uiId == toastId && toastCallbacks[1] == 1, "toast closes exactly once");
        showToast.invoke(null, toast);
        toastId = megler.Native.uiId;
        deliver.invoke(null, toastId, megler.UiActions.FAILED, 0);
        check(megler.Native.uiOperation == megler.UiActions.TOAST_CLOSE && toastCallbacks[0] == 2,
                "failed native toast preserves Android display");
        hideToast.invoke(null, toast);
        check(toastCallbacks[1] == 2, "fallback toast is hidden exactly once");
        android.widget.Toast firstToast = android.widget.Toast.makeText(dayWithLightText, "First", android.widget.Toast.LENGTH_LONG);
        android.widget.Toast secondToast = android.widget.Toast.makeText(dayWithLightText, "Second", android.widget.Toast.LENGTH_SHORT);
        firstToast.show();
        secondToast.show();
        flushMainQueue();
        check("First".equals(new org.json.JSONObject(megler.Native.uiPayload).getString("text")),
                "second toast waits in Android queue");
        firstToast.cancel();
        flushMainQueue();
        check(megler.Native.uiOperation == megler.UiActions.TOAST_OPEN
                && "Second".equals(new org.json.JSONObject(megler.Native.uiPayload).getString("text")),
                "canceling first toast opens the next");
        secondToast.cancel();
        flushMainQueue();
        check(megler.Native.uiOperation == megler.UiActions.TOAST_CLOSE, "second toast cancels");
        testComposingInput(dayWithLightText);
        System.out.println("AlertDialogSurfaceTest passed");
    }
}
