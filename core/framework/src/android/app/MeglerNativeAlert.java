package android.app;

import android.graphics.drawable.Drawable;
import android.text.Spanned;
import android.text.style.ClickableSpan;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.widget.AbsListView;
import android.widget.AdapterView;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.ListAdapter;
import android.widget.ListView;
import android.widget.ProgressBar;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Shows an AndroidX AppCompat or Material Components alert dialog on the native Aurora dialog page.
 * The dialog is recognised by the AlertController layout it inflated (parentPanel, contentPanel,
 * buttonPanel and the platform button ids), not by class names, so shrunk applications are covered.
 * Anything the page cannot represent faithfully keeps the Android-rendered dialog.
 */
final class MeglerNativeAlert {
    private static final int TOP = 1, CONTENT = 2, BUTTONS = 3;
    static final int MAX_CHOICES = 512;
    private static final int[] BUTTON_IDS = { android.R.id.button1, android.R.id.button2, android.R.id.button3 };

    private static final class Content {
        final StringBuilder title = new StringBuilder(), message = new StringBuilder();
        final TextView[] buttons = new TextView[BUTTON_IDS.length];
        ImageView icon;
        ListView list;
        EditText editor;
        String[] choices;
        boolean[] checked, enabled;
    }

    private final Dialog dialog;
    private final megler.NativeUiIcon.Cache iconCache = new megler.NativeUiIcon.Cache();
    private boolean idsResolved;
    private int parentPanel, topPanel, contentPanel, buttonPanel, alertTitle;
    private int request, revision;
    private String model, lastFallback;
    private Content content;
    private megler.NativeTextSession text;
    private ListAdapter rowsAdapter;
    private View[] rows;
    private int[] rowTypes;
    private View decor;
    private ViewTreeObserver observer;
    private final ViewTreeObserver.OnPreDrawListener preDraw = () -> { update(); return true; };
    private final View.OnAttachStateChangeListener detach = new View.OnAttachStateChangeListener() {
        @Override public void onViewAttachedToWindow(View view) {}
        @Override public void onViewDetachedFromWindow(View view) { close(); }
    };
    private final megler.UiActions.TextListener listener = new megler.UiActions.TextListener() {
        @Override public void onText(String payload) {
            if (text == null) { close(); return; }
            try {
                text.apply(payload);
                update();
            } catch (IllegalArgumentException | IllegalStateException failure) {
                android.util.Log.w("NativeText", "ACL native-ime: editor action failed", failure);
                close();
            }
        }
        @Override public void onAction(int action, int value) { MeglerNativeAlert.this.onAction(action, value); }
    };

    MeglerNativeAlert(Dialog dialog) { this.dialog = dialog; }

    boolean active() { return request != 0; }

    void open() {
        if (!megler.NativeUi.enabled() || request != 0 || dialog instanceof AlertDialog || !dialog.isShowing()) return;
        try {
            openNow();
        } catch (RuntimeException failure) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: appcompat dialog kept Android: failure", failure);
            close();
        }
    }

    private void openNow() {
        View root = root();
        if (root == null) return;
        if (dialog.meglerHasOnKeyListener()) { fallback("key listener"); return; }
        revision = 1;
        Content found = scan(root);
        if (found == null) { release(); return; }
        if (found.editor != null) {
            text = new megler.NativeTextSession(found.editor);
            boolean claimed;
            try {
                claimed = megler.InputMethods.claimNativeEditor(found.editor);
            } catch (IllegalStateException failure) {
                claimed = false;
            }
            if (!claimed) {
                text = null;
                fallback("editor focus");
                release();
                return;
            }
            found = scan(root);
            if (found == null || found.editor != text.editor()) {
                if (found != null) fallback("editor");
                release();
                return;
            }
        }
        content = found;
        String payload = serialize(found);
        if (payload == null) { release(); return; }
        request = megler.UiActions.open(payload, listener, dialog.getOwnerActivity(), this::close);
        if (request == 0) { release(); return; }
        model = payload;
        lastFallback = null;
        decor = dialog.mDecor;
        observer = decor.getViewTreeObserver();
        observer.addOnPreDrawListener(preDraw);
        decor.addOnAttachStateChangeListener(detach);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native appcompat dialog requested");
        if (text != null) android.util.Log.i("NativeText", "ACL native-ime: native dialog editor opened");
        if (found.icon != null)
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native appcompat dialog icon requested");
        if (found.list != null)
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native appcompat dialog choices requested");
    }

    void update() {
        if (request == 0) return;
        try {
            updateNow();
        } catch (RuntimeException failure) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: appcompat dialog kept Android: failure", failure);
            close();
        }
    }

    private void updateNow() {
        if (!dialog.isShowing() || dialog.meglerHasOnKeyListener()) { close(); return; }
        String payload = current();
        if (payload == null) { close(); return; }
        if (payload.equals(model)) return;
        if (revision == 0x7fff) {
            android.util.Log.w("AuroraStyle", "Native AppCompat dialog model exceeds protocol limits");
            close();
            return;
        }
        ++revision;
        payload = current();
        if (payload == null) { close(); return; }
        if (megler.UiActions.update(request, payload)) model = payload;
        else {
            android.util.Log.w("AuroraStyle", "Native AppCompat dialog update was not accepted");
            close();
        }
    }

    void close() {
        if (observer != null && observer.isAlive()) observer.removeOnPreDrawListener(preDraw);
        observer = null;
        if (decor != null) decor.removeOnAttachStateChangeListener(detach);
        decor = null;
        int id = request;
        request = 0;
        release();
        if (id != 0) {
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native appcompat dialog close requested");
        }
    }

    private void release() {
        model = null;
        content = null;
        rowsAdapter = null;
        rows = null;
        rowTypes = null;
        iconCache.clear();
        if (text != null) {
            megler.InputMethods.releaseNativeEditor(text.editor());
            text = null;
        }
    }

    private void onAction(int action, int value) {
        if (request == 0) return;
        if (action == megler.UiActions.SELECT && value >= 0 && value < BUTTON_IDS.length) {
            TextView button = content == null ? null : content.buttons[value];
            if (button != null && button.getVisibility() == View.VISIBLE && button.isEnabled()) {
                button.performClick();
                update();
            }
        } else if (action == megler.UiActions.SELECT && (value >>> 16) == revision) {
            String before = model;
            update();
            if (request == 0 || !before.equals(model) || content == null || content.list == null) return;
            ListView list = content.list;
            ListAdapter adapter = list.getAdapter();
            int position = (value & 0xffff) - BUTTON_IDS.length;
            if (adapter == null || position < 0 || position >= adapter.getCount() || !adapter.isEnabled(position))
                return;
            list.performItemClick(rowView(list, position), position, adapter.getItemId(position));
            update();
        } else if (action == megler.UiActions.FAILED) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: native appcompat dialog unavailable");
            close();
        } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS) {
            dialog.onBackPressed();
            // Back was consumed without dismissing: the page is gone, so the Android dialog takes over.
            if (request != 0) close();
        }
    }

    private View rowView(ListView list, int position) {
        int child = position - list.getFirstVisiblePosition();
        if (child >= 0 && child < list.getChildCount()) return list.getChildAt(child);
        return rows != null && position < rows.length ? rows[position] : null;
    }

    private String current() {
        View root = root();
        if (root == null) { fallback("layout changed"); return null; }
        Content found = scan(root);
        if (found == null) return null;
        if (text != null ? found.editor != text.editor() : found.editor != null) {
            fallback("editor");
            return null;
        }
        if (text != null && !megler.NativeTextSession.eligible(found.editor)) {
            android.util.Log.w("NativeText", "ACL native-ime: editor became unsupported");
            return null;
        }
        content = found;
        return serialize(found);
    }

    private View root() {
        if (!idsResolved) {
            idsResolved = true;
            parentPanel = id("parentPanel");
            topPanel = id("topPanel");
            contentPanel = id("contentPanel");
            buttonPanel = id("buttonPanel");
            alertTitle = id("alertTitle");
        }
        View decorView = dialog.mDecor;
        if (decorView == null || parentPanel == 0 || contentPanel == 0 || buttonPanel == 0) return null;
        View root = decorView.findViewById(parentPanel);
        if (root == null || root.getVisibility() != View.VISIBLE || root.findViewById(contentPanel) == null
                || root.findViewById(buttonPanel) == null || root.findViewById(android.R.id.button1) == null)
            return null;
        return root;
    }

    private int id(String name) {
        try {
            return dialog.getContext().getResources().getIdentifier(name, "id", null);
        } catch (RuntimeException failure) {
            return 0;
        }
    }

    private void fallback(String reason) {
        if (reason.equals(lastFallback)) return;
        lastFallback = reason;
        android.util.Log.i("AuroraStyle", "ACL aurora-style: appcompat dialog kept Android: " + reason);
    }

    /** Collects what the native page shows, or returns null after logging why it cannot. */
    private Content scan(View root) {
        Content found = new Content();
        String reason = scan(root, 0, found);
        if (reason == null) reason = choices(found);
        if (reason == null && found.editor != null && !megler.NativeTextSession.eligible(found.editor))
            reason = "editor";
        if (reason == null && found.title.length() == 0 && found.message.length() == 0
                && found.list == null && found.editor == null && found.buttons[0] == null
                && found.buttons[1] == null && found.buttons[2] == null)
            reason = "empty";
        if (reason == null) return found;
        fallback(reason);
        return null;
    }

    private String scan(View view, int region, Content found) {
        if (view.getVisibility() != View.VISIBLE) return null;
        int id = view.getId();
        if (id != View.NO_ID && id != 0) {
            if (id == topPanel) region = TOP;
            else if (id == contentPanel) region = CONTENT;
            else if (id == buttonPanel) region = BUTTONS;
        }
        if (region == BUTTONS && view instanceof TextView) {
            for (int i = 0; i < BUTTON_IDS.length; i++) {
                if (id != BUTTON_IDS[i]) continue;
                if (found.buttons[i] != null) return "interactive content";
                found.buttons[i] = (TextView) view;
                return null;
            }
        }
        if (view instanceof android.webkit.WebView) return "custom view";
        // Controls keep their state only in the Android dialog, even before their style made them clickable.
        if (view instanceof android.widget.Checkable || view instanceof android.widget.Button
                || view instanceof android.widget.ImageButton)
            return "interactive content";
        if (view instanceof AbsListView) {
            if (!(view instanceof ListView) || found.list != null) return "list";
            found.list = (ListView) view;
            return null;
        }
        if (view instanceof AdapterView) return "interactive content";
        if (view instanceof TextView) {
            TextView label = (TextView) view;
            if (label.onCheckIsTextEditor()) {
                if (!(view instanceof EditText) || found.editor != null) return "editor";
                found.editor = (EditText) view;
                return null;
            }
            if (interactive(view) && !(view.isLongClickable() && label.isTextSelectable()
                    && !view.isClickable() && !view.meglerHasCustomInputListeners()))
                return "interactive content";
            CharSequence value = label.getText();
            if (label.getMovementMethod() instanceof android.text.method.LinkMovementMethod
                    || (value instanceof Spanned
                        && ((Spanned) value).getSpans(0, value.length(), ClickableSpan.class).length != 0))
                return "links";
            if (value == null || value.length() == 0) return null;
            boolean title = region == TOP || (id == alertTitle && alertTitle != 0);
            append(title ? found.title : found.message, value);
            return null;
        }
        if (view instanceof ImageView) {
            ImageView image = (ImageView) view;
            if (interactive(view)) return "interactive content";
            if (region == TOP && id == android.R.id.icon) {
                if (found.icon != null) return "image";
                found.icon = image;
                return null;
            }
            return image.getDrawable() == null ? null : "image";
        }
        if (view instanceof ProgressBar) return "progress";
        if (view instanceof ViewGroup) {
            if (interactive(view)) return "interactive content";
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                View child = group.getChildAt(i);
                if (child == null) continue;
                String reason = scan(child, region, found);
                if (reason != null) return reason;
            }
            return null;
        }
        if (interactive(view)) return "interactive content";
        Class<?> type = view.getClass();
        if (type == View.class || view instanceof android.widget.Space || type.getName().endsWith(".Space"))
            return null;
        return "custom view";
    }

    private static boolean interactive(View view) {
        return view.isClickable() || view.isLongClickable() || view.meglerHasCustomInputListeners();
    }

    private static void append(StringBuilder target, CharSequence value) {
        if (target.length() != 0) target.append('\n');
        target.append(value);
    }

    private String choices(Content found) {
        ListView list = found.list;
        if (list == null) return null;
        ListAdapter adapter = list.getAdapter();
        if (adapter == null) {
            found.list = null;
            return null;
        }
        int mode = list.getChoiceMode();
        int count = adapter.getCount();
        if (count > MAX_CHOICES || (mode != AbsListView.CHOICE_MODE_NONE
                && mode != AbsListView.CHOICE_MODE_SINGLE && mode != AbsListView.CHOICE_MODE_MULTIPLE))
            return "list";
        if (rowsAdapter != adapter || rows == null || rows.length != count) {
            rowsAdapter = adapter;
            rows = new View[count];
            rowTypes = new int[count];
        }
        found.choices = new String[count];
        found.checked = new boolean[count];
        found.enabled = new boolean[count];
        for (int i = 0; i < count; i++) {
            // AndroidX applies initial multi-choice checks while it binds a row, so bind before reading them.
            String label = rowText(adapter, list, i);
            if (label == null) return "list";
            found.choices[i] = label;
            found.checked[i] = list.isItemChecked(i);
            found.enabled[i] = adapter.isEnabled(i);
        }
        return null;
    }

    private String rowText(ListAdapter adapter, ListView list, int position) {
        int type = adapter.getItemViewType(position);
        View convert = rows[position] != null && rowTypes[position] == type ? rows[position] : null;
        View row = adapter.getView(position, convert, list);
        rows[position] = row;
        rowTypes[position] = type;
        if (row == null || row.isClickable() || row.meglerHasCustomInputListeners()) return null;
        StringBuilder label = new StringBuilder();
        return rowText(row, label, true) ? label.toString() : null;
    }

    private static boolean rowText(View view, StringBuilder label, boolean row) {
        if (view.getVisibility() != View.VISIBLE) return true;
        if (!row && interactive(view)) return false;
        if (view instanceof TextView) {
            TextView text = (TextView) view;
            if (text.onCheckIsTextEditor()) return false;
            CharSequence value = text.getText();
            if (value != null && value.length() != 0) {
                if (label.length() != 0) label.append(' ');
                label.append(value);
            }
            return true;
        }
        if (view instanceof AdapterView || view instanceof android.webkit.WebView) return false;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                View child = group.getChildAt(i);
                if (child != null && !rowText(child, label, false)) return false;
            }
        }
        return true;
    }

    private String serialize(Content found) {
        try {
            JSONObject result = new JSONObject();
            result.put("kind", "dialog");
            result.put("title", found.title.toString());
            result.put("message", found.message.toString());
            result.put("cancelable", dialog.mCancelable);
            result.put("choiceRevision", revision);
            result.put("choiceMode", found.list == null ? AbsListView.CHOICE_MODE_NONE : found.list.getChoiceMode());
            if (text != null) result.put("editor", text.snapshot());
            JSONArray choices = new JSONArray();
            if (found.choices != null) {
                for (int i = 0; i < found.choices.length; i++) {
                    JSONObject entry = new JSONObject();
                    entry.put("text", found.choices[i]);
                    entry.put("checked", found.checked[i]);
                    entry.put("enabled", found.enabled[i]);
                    choices.put(entry);
                }
            }
            result.put("choices", choices);
            JSONArray buttons = new JSONArray();
            for (int i = 0; i < found.buttons.length; i++) {
                TextView button = found.buttons[i];
                if (button == null) continue;
                JSONObject entry = new JSONObject();
                entry.put("index", i);
                entry.put("text", button.getText() == null ? "" : button.getText().toString());
                entry.put("enabled", button.isEnabled());
                buttons.put(entry);
            }
            result.put("buttons", buttons);
            Drawable drawable = found.icon == null ? null : found.icon.getDrawable();
            if (drawable != null) {
                if (drawable instanceof android.graphics.drawable.Animatable) { fallback("icon"); return null; }
                String icon = iconCache.encode(drawable, 48);
                if (icon == null) { fallback("icon"); return null; }
                result.put("icon", icon);
                String envelope = new JSONObject().put("payload", result.toString()).toString();
                if (envelope.getBytes(java.nio.charset.StandardCharsets.UTF_8).length > 60 * 1024) {
                    fallback("icon");
                    return null;
                }
            } else iconCache.clear();
            return result.toString();
        } catch (JSONException failure) {
            throw new IllegalStateException("Cannot serialize native AppCompat dialog", failure);
        }
    }
}
