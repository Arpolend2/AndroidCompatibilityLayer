package megler;

import android.text.Editable;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.EditText;
import org.json.JSONException;
import org.json.JSONObject;

/** One native editor; Android's Editable remains authoritative after every acknowledged edit. */
public final class NativeTextSession {
    public static final int MAX_LENGTH = 32768;
    private final EditText view;
    private String lastModel;
    private int revision = 1, acknowledged;
    private String result = "ok";

    public NativeTextSession(EditText view) {
        this.view = view;
    }
    public EditText editor() { return view; }

    /** AndroidX subclasses that only add emoji and content-receive handling on top of the Editable. */
    private static final java.util.Set<String> ANDROIDX_EDITORS = new java.util.HashSet<>(java.util.Arrays.asList(
            "androidx.appcompat.widget.AppCompatEditText",
            "com.google.android.material.textfield.TextInputEditText"));

    public static boolean eligible(EditText view) {
        android.text.method.TransformationMethod transformation = view.getTransformationMethod();
        return supportsOverlayBehavior(view.getClass()) && !(view instanceof android.widget.AutoCompleteTextView)
                && view.onCheckIsTextEditor()
                && !view.meglerHasCustomInputListeners()
                && view.getEditableText() != null && view.length() <= MAX_LENGTH
                && (transformation == null
                    || transformation.getClass() == android.text.method.SingleLineTransformationMethod.class
                    || transformation.getClass() == android.text.method.PasswordTransformationMethod.class)
                && (view.getInputType() & android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE) == 0;
    }

    private static boolean supportsOverlayBehavior(Class<?> type) {
        while (type != null && type != EditText.class) {
            if (!ANDROIDX_EDITORS.contains(type.getName())
                    && (declares(type, "draw", android.graphics.Canvas.class)
                        || declares(type, "onDraw", android.graphics.Canvas.class)
                        || declares(type, "dispatchTouchEvent", android.view.MotionEvent.class)
                        || declares(type, "onTouchEvent", android.view.MotionEvent.class)
                        || declares(type, "dispatchKeyEvent", android.view.KeyEvent.class)
                        || declares(type, "onKeyDown", int.class, android.view.KeyEvent.class)
                        || declares(type, "onKeyUp", int.class, android.view.KeyEvent.class)
                        || declares(type, "performClick")
                        || declares(type, "performLongClick"))) return false;
            type = type.getSuperclass();
        }
        return type == EditText.class;
    }

    private static boolean declares(Class<?> type, String name, Class<?>... parameters) {
        try {
            type.getDeclaredMethod(name, parameters);
            return true;
        } catch (NoSuchMethodException ignored) {
            return false;
        }
    }

    public JSONObject snapshot() throws JSONException {
        Editable text = view.getEditableText();
        if (text == null || text.length() > MAX_LENGTH)
            throw new IllegalStateException("Native editor no longer has a supported Editable");
        JSONObject model = new State(text.toString(), view.getSelectionStart(), view.getSelectionEnd(),
                BaseInputConnection.getComposingSpanStart(text), BaseInputConnection.getComposingSpanEnd(text)).json();
        model.put("inputType", view.getInputType());
        model.put("imeOptions", view.getImeOptions());
        model.put("hint", view.getHint() == null ? "" : view.getHint().toString());
        model.put("error", view.getError() == null ? "" : view.getError().toString());
        model.put("enabled", view.isEnabled());
        model.put("password", view.getTransformationMethod() instanceof android.text.method.PasswordTransformationMethod);
        model.put("keyboardVisible", InputMethods.nativeKeyboardVisible(view));
        String content = model.toString();
        if (lastModel != null && !lastModel.equals(content)) {
            if (revision == Integer.MAX_VALUE) throw new IllegalStateException("Native text revisions exhausted");
            ++revision;
        }
        lastModel = content;
        model.put("revision", revision);
        model.put("ack", acknowledged);
        model.put("result", result);
        return model;
    }

    public void apply(String payload) {
        try {
            JSONObject command = new JSONObject(payload);
            int sequence = integer(command, "seq");
            if (sequence <= 0) throw new IllegalArgumentException("Invalid native text sequence");
            if (sequence <= acknowledged) return;
            if (sequence != acknowledged + 1 || sequence <= 0)
                throw new IllegalArgumentException("Out-of-order native text action");
            if (!eligible(view) || !view.isEnabled())
                throw new IllegalStateException("Native editor is no longer editable");
            snapshot();
            int baseRevision = integer(command, "revision");
            if (baseRevision <= 0 || baseRevision > revision)
                throw new IllegalArgumentException("Invalid native text revision");
            EditorInfo info = new EditorInfo();
            InputConnection connection = view.onCreateInputConnection(info);
            if (connection == null) throw new IllegalStateException("Native editor lost its input connection");
            if ("action".equals(command.getString("kind"))) {
                connection.finishComposingText();
                int action = info.actionId != 0 ? info.actionId : info.imeOptions & EditorInfo.IME_MASK_ACTION;
                if (!connection.performEditorAction(action == EditorInfo.IME_ACTION_UNSPECIFIED
                        ? EditorInfo.IME_ACTION_DONE : action))
                    throw new IllegalStateException("Native editor refused IME action");
                result = "ok";
            } else if ("edit".equals(command.getString("kind"))) {
                State base = State.read(command.getJSONObject("base"));
                State proposed = State.read(command.getJSONObject("state"));
                State current = State.read(snapshot());
                State merged = merge(base, proposed, current);
                if (merged.text.length() > MAX_LENGTH)
                    throw new IllegalArgumentException("Reconciled native text exceeds protocol limits");
                Change delta = new Change(current.text, merged.text);
                boolean composingApplied = false;
                connection.beginBatchEdit();
                try {
                    if (!current.text.equals(merged.text)) {
                        boolean composing = merged.composingStart >= 0
                                && delta.start >= merged.composingStart
                                && delta.start + delta.inserted.length() <= merged.composingEnd;
                        int start = composing ? merged.composingStart : delta.start;
                        int end = composing ? merged.composingEnd - (merged.text.length() - current.text.length()) : delta.end;
                        String replacement = composing
                                ? merged.text.substring(merged.composingStart, merged.composingEnd) : delta.inserted;
                        connection.finishComposingText();
                        if (!connection.setSelection(start, end))
                            throw new IllegalStateException("Native editor refused replacement range");
                        if (!(composing ? connection.setComposingText(replacement, 1) : connection.commitText(replacement, 1)))
                            throw new IllegalStateException("Native editor refused text");
                        composingApplied = composing || BaseInputConnection.getComposingSpanStart(view.getText()) >= 0;
                        Alignment filtered = new Alignment(merged.text, view.getText().toString());
                        int defaultCursor = filtered.map(start + replacement.length(), true);
                        if (view.getSelectionStart() == defaultCursor && view.getSelectionEnd() == defaultCursor
                                && !connection.setSelection(filtered.map(merged.start, merged.start >= merged.end),
                                        filtered.map(merged.end, merged.end >= merged.start)))
                            throw new IllegalStateException("Native editor refused selection");
                    } else if (base.start != proposed.start || base.end != proposed.end) {
                        if (!connection.setSelection(merged.start, merged.end))
                            throw new IllegalStateException("Native editor refused selection");
                    }

                    if (!composingApplied && merged.composingStart >= 0) {
                        Alignment filtered = new Alignment(merged.text, view.getText().toString());
                        int start = filtered.map(merged.composingStart, false);
                        int end = filtered.map(merged.composingEnd, true);
                        if (end <= start) connection.finishComposingText();
                        else if (!connection.setComposingRegion(start, end))
                            throw new IllegalStateException("Native editor refused composing range");
                    } else if (!composingApplied) connection.finishComposingText();
                } finally {
                    connection.endBatchEdit();
                }
                result = base.text.equals(current.text) ? "ok" : "rebased";
                if ("rebased".equals(result))
                    android.util.Log.i("NativeText", "ACL native-ime: concurrent edit rebased");
            } else throw new IllegalArgumentException("Unknown native text action");
            acknowledged = sequence;
            snapshot();
            android.util.Log.i("NativeText", "ACL native-ime: text acknowledged");
        } catch (JSONException e) {
            throw new IllegalArgumentException("Malformed native text action", e);
        }
    }

    private static int integer(JSONObject value, String name) throws JSONException {
        Object raw = value.get(name);
        if (!(raw instanceof Number)) throw new IllegalArgumentException("Invalid native text integer");
        double number = ((Number) raw).doubleValue();
        if (number < Integer.MIN_VALUE || number > Integer.MAX_VALUE || number != Math.floor(number))
            throw new IllegalArgumentException("Invalid native text integer");
        return ((Number) raw).intValue();
    }

    static final class State {
        final String text;
        final int start, end, composingStart, composingEnd;
        State(String text, int start, int end, int composingStart, int composingEnd) {
            this.text = text;
            this.start = start;
            this.end = end;
            this.composingStart = composingStart;
            this.composingEnd = composingEnd;
        }
        JSONObject json() throws JSONException {
            return new JSONObject().put("text", text).put("selectionStart", start).put("selectionEnd", end)
                    .put("composingStart", composingStart).put("composingEnd", composingEnd);
        }
        static State read(JSONObject value) throws JSONException {
            if (!(value.get("text") instanceof String))
                throw new IllegalArgumentException("Invalid native editor text");
            State state = new State(value.getString("text"), integer(value, "selectionStart"),
                    integer(value, "selectionEnd"), integer(value, "composingStart"), integer(value, "composingEnd"));
            if (state.text.length() > MAX_LENGTH || state.start < -1 || state.end < -1
                    || state.start > state.text.length() || state.end > state.text.length()
                    || (state.start == -1) != (state.end == -1)
                    || state.composingStart < -1 || state.composingEnd < -1
                    || (state.composingStart == -1) != (state.composingEnd == -1)
                    || state.composingStart > state.composingEnd || state.composingEnd > state.text.length())
                throw new IllegalArgumentException("Invalid native text ranges");
            return state;
        }
    }

    static final class Change {
        final int start, end;
        final String inserted;
        Change(String before, String after) {
            int a = 0, b = before.length(), c = after.length();
            while (a < b && a < c && before.charAt(a) == after.charAt(a)) ++a;
            if (a > 0 && a < b && Character.isLowSurrogate(before.charAt(a))) --a;
            while (b > a && c > a && before.charAt(b - 1) == after.charAt(c - 1)) { --b; --c; }
            if (b < before.length() && b > a && Character.isLowSurrogate(before.charAt(b))) { ++b; ++c; }
            start = a;
            end = b;
            inserted = after.substring(a, c);
        }
    }

    static State merge(State base, State proposed, State current) {
        if (base.text.equals(current.text) && base.start == current.start && base.end == current.end
                && base.composingStart == current.composingStart && base.composingEnd == current.composingEnd)
            return proposed;
        Change local = new Change(base.text, proposed.text);
        Alignment external = new Alignment(base.text, current.text);
        String merged;
        if (base.text.equals(proposed.text)) merged = current.text;
        else {
            boolean[] remove = new boolean[current.text.length()];
            for (int i = local.start; i < local.end; ++i)
                if (external.matched[i] >= 0) remove[external.matched[i]] = true;
            int insertion = external.map(local.start, true);
            StringBuilder output = new StringBuilder();
            for (int i = 0; i <= current.text.length(); ++i) {
                if (i == insertion) output.append(local.inserted);
                if (i < current.text.length() && !remove[i]) output.append(current.text.charAt(i));
            }
            merged = output.toString();
        }
        Alignment reconciliation = new Alignment(proposed.text, merged);
        boolean selection = base.start != proposed.start || base.end != proposed.end
                || !base.text.equals(proposed.text);
        boolean composing = !base.text.equals(proposed.text) || base.composingStart != proposed.composingStart
                || base.composingEnd != proposed.composingEnd;
        return new State(merged, selection ? reconciliation.map(proposed.start, true) : current.start,
                selection ? reconciliation.map(proposed.end, true) : current.end,
                composing ? reconciliation.map(proposed.composingStart, true) : current.composingStart,
                composing ? reconciliation.map(proposed.composingEnd, false) : current.composingEnd);
    }

    static final class Alignment {
        final int[] matched, left, right;
        Alignment(String before, String after) {
            matched = new int[before.length()];
            java.util.Arrays.fill(matched, -1);
            int prefix = 0, suffix = 0;
            while (prefix < before.length() && prefix < after.length()
                    && before.charAt(prefix) == after.charAt(prefix)) {
                matched[prefix] = prefix;
                ++prefix;
            }
            while (suffix < before.length() - prefix && suffix < after.length() - prefix
                    && before.charAt(before.length() - suffix - 1) == after.charAt(after.length() - suffix - 1)) {
                matched[before.length() - suffix - 1] = after.length() - suffix - 1;
                ++suffix;
            }
            int n = before.length() - prefix - suffix, m = after.length() - prefix - suffix;
            // Bounded Myers alignment. Large wholesale rewrites remain unmatched, preserving the application's insertion.
            int limit = Math.min(n + m, 256), offset = limit + 1;
            int[] path = new int[2 * limit + 3];
            int[][] trace = new int[limit + 1][];
            int distance = -1;
            for (int d = 0; d <= limit; ++d) {
                for (int k = -d; k <= d; k += 2) {
                    int x = k == -d || (k != d && path[offset + k - 1] < path[offset + k + 1])
                            ? path[offset + k + 1] : path[offset + k - 1] + 1;
                    int y = x - k;
                    while (x < n && y < m && before.charAt(prefix + x) == after.charAt(prefix + y)) { ++x; ++y; }
                    path[offset + k] = x;
                    if (x >= n && y >= m) { distance = d; break; }
                }
                trace[d] = path.clone();
                if (distance >= 0) break;
            }
            if (distance >= 0) {
                int x = n, y = m;
                for (int d = distance; d > 0; --d) {
                    int[] previous = trace[d - 1];
                    int k = x - y;
                    int previousK = k == -d || (k != d && previous[offset + k - 1] < previous[offset + k + 1])
                            ? k + 1 : k - 1;
                    int previousX = previous[offset + previousK], previousY = previousX - previousK;
                    while (x > previousX && y > previousY) matched[prefix + --x] = prefix + --y;
                    x = previousX;
                    y = previousY;
                }
                while (x > 0 && y > 0) matched[prefix + --x] = prefix + --y;
            }
            for (int i = 0; i + 1 < before.length(); ++i) {
                if (Character.isSurrogatePair(before.charAt(i), before.charAt(i + 1))) {
                    if (matched[i] < 0 || matched[i + 1] != matched[i] + 1) {
                        matched[i] = matched[i + 1] = -1;
                    }
                    ++i;
                }
            }
            left = new int[before.length() + 1];
            right = new int[before.length() + 1];
            int position = 0;
            for (int i = 0; i <= before.length(); ++i) {
                left[i] = position;
                if (i < before.length() && matched[i] >= 0) position = matched[i] + 1;
            }
            position = after.length();
            for (int i = before.length(); i >= 0; --i) {
                if (i < before.length() && matched[i] >= 0) position = matched[i];
                right[i] = position;
            }
        }
        int map(int position, boolean affinityRight) {
            if (position < 0) return -1;
            return affinityRight ? right[position] : left[position];
        }
    }
}
