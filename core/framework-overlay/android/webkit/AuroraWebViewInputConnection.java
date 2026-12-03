package android.webkit;

import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.Selection;
import android.text.SpannableStringBuilder;
import android.util.Log;
import android.view.KeyEvent;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.ExtractedText;
import android.view.inputmethod.ExtractedTextRequest;
import megler.AuroraWebViewSession;
import org.json.JSONException;
import org.json.JSONObject;

/** One connection per native editor generation; old connections cannot type into a new field. */
final class AuroraWebViewInputConnection extends BaseInputConnection {
    private final AuroraWebViewSession session;
    private final Handler handler;
    private final Editable text = new SpannableStringBuilder();
    final int generation;
    private int sequence;
    private int inputType = 1;
    private volatile boolean active;

    AuroraWebViewInputConnection(WebView view, AuroraWebViewSession session, int generation) {
        super(view, true);
        this.session = session;
        this.generation = generation;
        handler = new Handler(view.getWebViewLooper());
        Selection.setSelection(text, 0);
    }

    synchronized void update(JSONObject state) throws JSONException {
        active = state.getBoolean("editable");
        inputType = state.getInt("inputType");
        if (!active) {
            invalidate();
            return;
        }
        String value = state.getString("text");
        int start = state.getInt("start"), end = state.getInt("end");
        if (start < 0 || end < 0 || start > value.length() || end > value.length())
            throw new JSONException("Invalid native editor selection");
        int acknowledged = state.getInt("sequence");
        if (acknowledged < sequence) return;
        sequence = acknowledged;
        if (getComposingSpanStart(text) >= 0) return;
        text.replace(0, text.length(), value);
        Selection.setSelection(text, start, end);
    }

    synchronized void invalidate() {
        active = false;
        removeComposingSpans(text);
        text.clear();
        Selection.setSelection(text, 0);
    }

    boolean active() { return active && session.id() != 0; }

    synchronized void describe(EditorInfo info) {
        info.inputType = inputType;
        info.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI
                | ((inputType & 0x20000) != 0 ? EditorInfo.IME_ACTION_NONE : EditorInfo.IME_ACTION_DONE);
        info.initialSelStart = Selection.getSelectionStart(text);
        info.initialSelEnd = Selection.getSelectionEnd(text);
    }

    @Override public Editable getEditable() { return text; }
    @Override public Handler getHandler() { return handler; }

    private static JSONObject command(String operation, Object... fields) {
        try {
            JSONObject result = new JSONObject().put("operation", operation);
            for (int i = 0; i < fields.length; i += 2) result.put((String) fields[i], fields[i + 1]);
            return result;
        } catch (JSONException error) {
            throw new IllegalArgumentException("Invalid WebView input", error);
        }
    }

    private synchronized boolean send(final JSONObject request) {
        if (!active()) return false;
        if (sequence == Integer.MAX_VALUE) {
            Log.w("WebView", "Native WebView: input sequence exhausted");
            invalidate();
            return false;
        }
        try {
            request.put("generation", generation).put("sequence", ++sequence);
        } catch (JSONException error) {
            throw new IllegalArgumentException("Invalid WebView input", error);
        }
        Runnable deliver = new Runnable() {
            @Override public void run() {
                if (!active()) return;
                if (!session.input(request)) {
                    invalidate();
                    Log.w("WebView", "Native WebView: input delivery failed");
                }
            }
        };
        if (Looper.myLooper() == handler.getLooper()) {
            deliver.run();
            return active();
        }
        if (handler.post(deliver)) return true;
        Log.w("WebView", "Native WebView: input owner Looper stopped");
        invalidate();
        return false;
    }

    @Override public synchronized boolean commitText(CharSequence value, int cursor) {
        if (value == null || !send(command("commit", "text", value.toString(), "cursor", cursor))) return false;
        return super.commitText(value, cursor);
    }
    @Override public synchronized boolean setComposingText(CharSequence value, int cursor) {
        if (value == null || !send(command("compose", "text", value.toString(), "cursor", cursor))) return false;
        return super.setComposingText(value, cursor);
    }
    @Override public synchronized boolean finishComposingText() {
        if (!active()) return false;
        if (getComposingSpanStart(text) >= 0 && !send(command("finish"))) return false;
        return super.finishComposingText();
    }
    @Override public synchronized boolean setComposingRegion(int start, int end) {
        if (start < 0 || end < 0 || start > text.length() || end > text.length()
                || !send(command("composeRegion", "start", start, "end", end))) return false;
        return super.setComposingRegion(start, end);
    }
    @Override public synchronized boolean setSelection(int start, int end) {
        if (start < 0 || end < 0 || start > text.length() || end > text.length()
                || !send(command("selection", "start", start, "end", end))) return false;
        return super.setSelection(start, end);
    }
    @Override public synchronized boolean deleteSurroundingText(int before, int after) {
        if (before < 0 || after < 0 || !active()) return false;
        int start = Math.min(Selection.getSelectionStart(text), Selection.getSelectionEnd(text));
        int end = Math.max(Selection.getSelectionStart(text), Selection.getSelectionEnd(text));
        int composingStart = getComposingSpanStart(text), composingEnd = getComposingSpanEnd(text);
        if (composingStart >= 0) start = Math.min(start, composingStart);
        if (composingEnd >= 0) end = Math.max(end, composingEnd);
        if (start < 0 || end < 0 || !send(command("delete", "before", Math.min(before, start),
                                                "after", Math.min(after, text.length() - end)))) return false;
        return super.deleteSurroundingText(before, after);
    }
    @Override public synchronized boolean deleteSurroundingTextInCodePoints(int before, int after) {
        if (before < 0 || after < 0 || !active()) return false;
        int start = Math.min(Selection.getSelectionStart(text), Selection.getSelectionEnd(text));
        int end = Math.max(Selection.getSelectionStart(text), Selection.getSelectionEnd(text));
        int composingStart = getComposingSpanStart(text), composingEnd = getComposingSpanEnd(text);
        if (composingStart >= 0) start = Math.min(start, composingStart);
        if (composingEnd >= 0) end = Math.max(end, composingEnd);
        if (start < 0 || end < 0) return false;
        int left = Character.offsetByCodePoints(text, start, -Math.min(before, Character.codePointCount(text, 0, start)));
        int right = Character.offsetByCodePoints(text, end, Math.min(after, Character.codePointCount(text, end, text.length())));
        return deleteSurroundingText(start - left, right - end);
    }
    @Override public boolean sendKeyEvent(KeyEvent event) {
        if (event == null || (event.getAction() != KeyEvent.ACTION_DOWN && event.getAction() != KeyEvent.ACTION_UP)) return false;
        return send(command("key", "code", event.getKeyCode(), "unicode", event.getUnicodeChar(),
                "meta", event.getMetaState(), "down", event.getAction() == KeyEvent.ACTION_DOWN));
    }
    @Override public boolean performEditorAction(int action) {
        if (!active()) return false;
        if (action < EditorInfo.IME_ACTION_UNSPECIFIED || action > EditorInfo.IME_ACTION_PREVIOUS) {
            Log.w("WebView", "Native WebView: unsupported editor action");
            return false;
        }
        int key = action == EditorInfo.IME_ACTION_NEXT || action == EditorInfo.IME_ACTION_PREVIOUS
                ? KeyEvent.KEYCODE_TAB : KeyEvent.KEYCODE_ENTER;
        int meta = action == EditorInfo.IME_ACTION_PREVIOUS ? KeyEvent.META_SHIFT_ON : 0;
        long time = android.os.SystemClock.uptimeMillis();
        boolean down = sendKeyEvent(new KeyEvent(time, time, KeyEvent.ACTION_DOWN, key, 0, meta));
        boolean up = sendKeyEvent(new KeyEvent(time, time, KeyEvent.ACTION_UP, key, 0, meta));
        return down && up;
    }
    @Override public synchronized ExtractedText getExtractedText(ExtractedTextRequest request, int flags) {
        if (!active()) return null;
        ExtractedText result = new ExtractedText();
        result.text = text.toString();
        result.startOffset = 0;
        result.partialStartOffset = result.partialEndOffset = -1;
        result.selectionStart = Selection.getSelectionStart(text);
        result.selectionEnd = Selection.getSelectionEnd(text);
        result.flags = (inputType & 0x20000) == 0 ? ExtractedText.FLAG_SINGLE_LINE : 0;
        return result;
    }
    @Override public synchronized CharSequence getTextBeforeCursor(int length, int flags) {
        return active() && length >= 0 ? super.getTextBeforeCursor(length, flags) : null;
    }
    @Override public synchronized CharSequence getTextAfterCursor(int length, int flags) {
        return active() && length >= 0 ? super.getTextAfterCursor(length, flags) : null;
    }
    @Override public synchronized CharSequence getSelectedText(int flags) {
        return active() ? super.getSelectedText(flags) : null;
    }
    @Override public synchronized void closeConnection() {
        finishComposingText();
        invalidate();
    }
}
