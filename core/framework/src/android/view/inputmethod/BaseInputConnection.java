package android.view.inputmethod;

import android.os.Bundle;
import android.text.Editable;
import android.text.NoCopySpan;
import android.text.Selection;
import android.text.Spannable;
import android.text.Spanned;
import android.view.KeyEvent;
import android.view.View;

/** An input connection over an Editable: text committed at the cursor, deletes around it, keys sent to the view. */
public class BaseInputConnection implements InputConnection {
    protected final InputMethodManager mIMM;
    final View mTargetView;
    final boolean mFallbackMode;
    private Editable mDefaultEditable;
    private static final Object COMPOSING = new NoCopySpan.Concrete();
    private int mBatch;
    public BaseInputConnection(View targetView, boolean fullEditor) {
        mIMM = (InputMethodManager) targetView.getContext().getSystemService(android.content.Context.INPUT_METHOD_SERVICE);
        mTargetView = targetView; mFallbackMode = !fullEditor;
    }
    public Editable getEditable() {
        if (mDefaultEditable == null) { mDefaultEditable = Editable.Factory.getInstance().newEditable(""); Selection.setSelection(mDefaultEditable, 0); }
        return mDefaultEditable;
    }
    public static int getComposingSpanStart(Spannable t) { return t.getSpanStart(COMPOSING); }
    public static int getComposingSpanEnd(Spannable t) { return t.getSpanEnd(COMPOSING); }
    public static void removeComposingSpans(Spannable t) {
        t.removeSpan(COMPOSING);
        for (Object span : t.getSpans(0, t.length(), Object.class)) {
            if ((t.getSpanFlags(span) & Spanned.SPAN_COMPOSING) != 0) t.removeSpan(span);
        }
    }
    public static void setComposingSpans(Spannable t) { setComposingSpans(t, 0, t.length()); }
    public boolean beginBatchEdit() { mBatch++; return true; }
    public boolean endBatchEdit() { if (mBatch > 0) mBatch--; return mBatch > 0; }
    public void closeConnection() { finishComposingText(); }
    public boolean clearMetaKeyStates(int s) { return false; }
    public boolean commitCompletion(CompletionInfo t) { return false; }
    public boolean commitCorrection(CorrectionInfo i) { return false; }
    public boolean commitText(CharSequence text, int pos) { replace(text, pos, false); return true; }
    public boolean deleteSurroundingText(int before, int after) {
        Editable c = getEditable(); if (c == null) return false;
        int a = Selection.getSelectionStart(c), b = Selection.getSelectionEnd(c);
        if (a > b) { int t = a; a = b; b = t; }
        if (a < 0 || b < 0) return false;
        int ca = getComposingSpanStart(c), cb = getComposingSpanEnd(c);
        if (ca > cb) { int t = ca; ca = cb; cb = t; }
        if (ca >= 0 && cb >= 0) { a = Math.min(a, ca); b = Math.max(b, cb); }
        beginBatchEdit();
        int ds = (int) Math.max(0L, (long) a - Math.max(0, before));
        int deleted = a - ds;
        if (deleted > 0) c.delete(ds, a);
        b -= deleted;
        int de = (int) Math.min((long) c.length(), (long) b + Math.max(0, after));
        if (de > b) c.delete(b, de);
        endBatchEdit();
        return true;
    }
    public boolean deleteSurroundingTextInCodePoints(int before, int after) {
        Editable c = getEditable(); if (c == null) return false;
        int a = Selection.getSelectionStart(c), b = Selection.getSelectionEnd(c);
        if (a > b) { int t = a; a = b; b = t; }
        if (a < 0 || b < 0) return true;
        int ca = getComposingSpanStart(c), cb = getComposingSpanEnd(c);
        if (ca > cb) { int t = ca; ca = cb; cb = t; }
        if (ca >= 0 && cb >= 0) { a = Math.min(a, ca); b = Math.max(b, cb); }
        int start = codePointBoundary(c, a, Math.max(0, before), false);
        int end = codePointBoundary(c, b, Math.max(0, after), true);
        if (start < 0 || end < 0) return true;
        beginBatchEdit();
        int deleted = a - start;
        if (deleted > 0) c.delete(start, a);
        if (end > b) c.delete(b - deleted, end - deleted);
        endBatchEdit();
        return true;
    }
    private static int codePointBoundary(CharSequence text, int position, int count, boolean forward) {
        int index = position;
        while (count-- > 0 && (forward ? index < text.length() : index > 0)) {
            char ch = text.charAt(forward ? index++ : --index);
            if (forward && Character.isHighSurrogate(ch)) {
                if (index >= text.length() || !Character.isLowSurrogate(text.charAt(index))) return -1;
                ++index;
            } else if (!forward && Character.isLowSurrogate(ch)) {
                if (index == 0 || !Character.isHighSurrogate(text.charAt(index - 1))) return -1;
                --index;
            } else if (Character.isSurrogate(ch)) return -1;
        }
        return index;
    }
    public boolean finishComposingText() { Editable c = getEditable(); if (c != null) removeComposingSpans(c); return true; }
    public int getCursorCapsMode(int req) { Editable c = getEditable(); if (c == null) return 0; int a = Selection.getSelectionStart(c); return android.text.TextUtils.getCapsMode(c, Math.max(0, a), req); }
    public ExtractedText getExtractedText(ExtractedTextRequest r, int f) { return null; }
    public CharSequence getTextBeforeCursor(int n, int flags) {
        Editable c = getEditable(); if (c == null) return null;
        int a = Math.min(Selection.getSelectionStart(c), Selection.getSelectionEnd(c));
        if (a <= 0) return "";
        if (n > a) n = a;
        return c.subSequence(a - n, a).toString();
    }
    public CharSequence getSelectedText(int flags) {
        Editable c = getEditable(); if (c == null) return null;
        int a = Selection.getSelectionStart(c), b = Selection.getSelectionEnd(c);
        if (a == b || a < 0) return null;
        return c.subSequence(Math.min(a, b), Math.max(a, b)).toString();
    }
    public CharSequence getTextAfterCursor(int n, int flags) {
        Editable c = getEditable(); if (c == null) return null;
        int b = Math.max(Selection.getSelectionStart(c), Selection.getSelectionEnd(c));
        if (b < 0) b = 0;
        if (b + n > c.length()) n = c.length() - b;
        return c.subSequence(b, b + n).toString();
    }
    public boolean performEditorAction(int action) {
        long t = android.os.SystemClock.uptimeMillis();
        sendKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER, 0));
        sendKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_ENTER, 0));
        return true;
    }
    public boolean performContextMenuAction(int id) { return false; }
    public boolean performPrivateCommand(String a, Bundle d) { return false; }
    public boolean requestCursorUpdates(int m) { return false; }
    public android.os.Handler getHandler() { return null; }
    public boolean setComposingText(CharSequence text, int pos) { replace(text, pos, true); return true; }
    public boolean setComposingRegion(int s, int e) {
        Editable c = getEditable(); if (c == null) return false;
        int start = Math.max(0, Math.min(Math.min(s, e), c.length()));
        int end = Math.max(0, Math.min(Math.max(s, e), c.length()));
        removeComposingSpans(c);
        if (start != end) c.setSpan(COMPOSING, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | Spanned.SPAN_COMPOSING);
        return true;
    }
    public boolean setSelection(int s, int e) { Editable c = getEditable(); if (c == null) return false; int len = c.length(); if (s > len || e > len || s < 0 || e < 0) return true; Selection.setSelection(c, s, e); return true; }
    public boolean sendKeyEvent(KeyEvent e) { mTargetView.dispatchKeyEvent(e); return false; }
    public boolean reportFullscreenMode(boolean e) { return true; }
    public boolean commitContent(InputContentInfo i, int f, Bundle o) { return false; }
    /*
     * The text in place of the composing text, or of the selection, as Android's replaceText: the cursor is put where it is to be
     * before the text goes in, at the end of what is replaced (or newCursor away), so that it moves with the edit -- and a
     * TextWatcher that rewrites the text and puts the cursor itself has the last word. It was put after, at the replaced
     * range's start plus the text's length: WhatsApp's phone number field, which adds dashes as one types, had its cursor put
     * back before the dash it had just added, and the next digit went in there, the digits out of order.
     */
    private void replace(CharSequence text, int newCursor, boolean composing) {
        Editable c = getEditable(); if (c == null) return;
        int a, b;
        a = getComposingSpanStart(c); b = getComposingSpanEnd(c);
        if (a >= 0 && b >= 0) { if (b < a) { int t = a; a = b; b = t; } }
        else { a = Selection.getSelectionStart(c); b = Selection.getSelectionEnd(c); if (a < 0) a = 0; if (b < 0) b = 0; if (b < a) { int t = a; a = b; b = t; } }
        a = Math.min(a, c.length()); b = Math.min(b, c.length());
        removeComposingSpans(c);
        int cursor = newCursor > 0 ? b + newCursor - 1 : a + newCursor;
        if (cursor < 0) cursor = 0; if (cursor > c.length()) cursor = c.length();
        Selection.setSelection(c, cursor);
        if (composing) c.setSpan(COMPOSING, a, b, Spanned.SPAN_INCLUSIVE_INCLUSIVE | Spanned.SPAN_COMPOSING);
        c.replace(a, b, text);
        if (composing) {
            int start = c.getSpanStart(COMPOSING), end = c.getSpanEnd(COMPOSING);
            if (start >= 0 && end > start)
                c.setSpan(COMPOSING, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | Spanned.SPAN_COMPOSING);
            else c.removeSpan(COMPOSING);
        }
    }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static void setComposingSpans(Spannable text, int start, int end) {
        for (Object span : text.getSpans(start, end, Object.class)) {
            if (span == COMPOSING) continue;
            int flags = text.getSpanFlags(span);
            if ((flags & (Spanned.SPAN_COMPOSING | Spanned.SPAN_POINT_MARK_MASK))
                    != (Spanned.SPAN_COMPOSING | Spanned.SPAN_EXCLUSIVE_EXCLUSIVE))
                text.setSpan(span, text.getSpanStart(span), text.getSpanEnd(span),
                        (flags & ~Spanned.SPAN_POINT_MARK_MASK) | Spanned.SPAN_COMPOSING | Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
        text.setSpan(COMPOSING, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | Spanned.SPAN_COMPOSING);
    }
    public void endComposingRegionEditInternal() {}
    public boolean replaceText(int p0, int p1, java.lang.CharSequence p2, int p3, android.view.inputmethod.TextAttribute p4) { return false; }
    // ---- end of generated members
}
