// Overlay of core/framework/src/megler/InputMethods.java (tools/build-framework.sh).
// It differs in what deliverPending writes in the log. What it does with the keyboard's text is the original's, moved
// unchanged into apply().
//
// Why. On the phone typed text has never been seen to reach a field, and the shell's log can only say that the text left
// the shell (megler_text_commit, megler_text_key). Once per run the first thing the keyboard sends now says where it went:
// - which view has the focus (its class, or none), and whether it gave an input connection;
// - for a text view, its text's length before and after, so it shows whether the commit was applied. The text itself is
//   never written.
// After that a line is written only when something changes: when text arrives while no view has the focus, or while the
// focused view has no input connection, and when text reaches a field again.
// And, for a password field the keyboard typed into, whether the field holds what the keyboard typed, when the field is
// left or its Enter pressed: the lengths and yes or no, never the characters. Facebook said a password was wrong that the
// user had typed right; with the dots in its field nobody could see what it held.
//
// And it differs in how the host is asked for the keyboard (ask). The original calls Native.showKeyboard for every show
// and every restart alike, so the host could not tell the field it already serves, asked for once more -- a touch of the
// field that has the focus (twice: the touch and its click), an app's showSoftInput -- from a field to begin afresh in,
// and began afresh each time. A keyboard that was composing (Chinese, Japanese: the letters typed stand in the field until
// the characters are chosen for them) lost what it composed there: it stayed in the field as typed (issue #7 of
// megler-w10m). Now a show for the connection the host was last asked for, of the same kind, while the keyboard is up
// and the field's selection and length are as the keyboard left them, is Native.showKeyboardAgain, and the host leaves
// its keyboard alone. Anything else is showKeyboard as before: another field; a restart (the app set the text or the
// kind, which makes a new connection, as Android's restartInput does); a cursor the user or the app moved (Android tells
// its keyboard by updateSelection, which ends a composition too; here the keyboard's next replacement would count its
// Backspaces from the wrong place); a view that is no TextView, whose selection is not known here; the keyboard closed or
// sent away since.
//
// And a restart of the field the keyboard is up for, whose text and cursor are as the keyboard left them once the app is
// done (asked a turn of the message loop later, when the app has put its cursor back), is Native.showKeyboardAgain too:
// the app set its own text back. The Google app's Gemini field (RobinTextInputEditText, 17.6.63) does after every
// character typed: its input controller applies its state to the field, setText of the very text and setSelection, and
// setText restarts the input. Each character began the host's text afresh, so the phone's keyboard was told after every
// letter that the text it typed was gone, and Gemini's typed text came out in reverse on an HP Elite x3 (0.1.0.739) --
// whether this is what reversed it there is not known: no Windows 10 Mobile keyboard can be tried here. The text and the
// cursor are compared whole (the text itself, not only its length), so a restart for text the app changed is afresh.
package megler;

import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;

/**
 * The soft keyboard: the host's keyboard comes up for a focused view that edits text, and what is typed goes to that view's input
 * connection (text committed, backspace as a delete before the cursor, return as the editor action). Text arrives through
 * Native.pollText as a list of strings: "t<text>" commit, "d" delete one, "e" the editor action.
 */
public final class InputMethods {
    private static View sFocused;
    private static View sNativeEditor;
    private static boolean sNativeShown;
    private static InputConnection sConn;
    private static EditorInfo sInfo;
    private static boolean sShown;
    /* What the log last said of where the keyboard's text goes: 0 nothing yet, 1 into a view's input connection, 2 nowhere for want of a focused view, 3 nowhere for want of an input connection. */
    private static int sSaid;
    /* For a password field: what the keyboard's text and Backspaces make of the text the field had (typed at its end), and whether it was typed into. */
    private static StringBuilder sTyped;
    private static boolean sTypedInto;
    /* What the host was last asked the keyboard for, while that stands (null once the keyboard was sent away or closed): the
       connection and Android's two words about its field; and the field's selection and length as the keyboard last left
       them (a length of -1: no TextView, not known). */
    private static InputConnection sAsked;
    private static int sAskedType, sAskedIme, sLeftStart = -1, sLeftEnd = -1, sLeftLength = -1;
    /* ... the view that connection is of, and the field's text as the keyboard left it (null: not known); and whether a
       restart's asking is waiting for the app's turn to end. */
    private static View sAskedView;
    private static String sLeftText;
    private static boolean sRestartAsk;
    private static android.os.Handler sHandler;
    private InputMethods() {}
    public static View focused() { return sFocused; }
    private static AuroraWebViewSession nativeWebView(View view) {
        Object provider = view instanceof android.webkit.WebView
                ? ((android.webkit.WebView) view).getWebViewProvider() : null;
        AuroraWebViewSession session = provider instanceof AuroraWebViewSession.Owner
                ? ((AuroraWebViewSession.Owner) provider).auroraWebViewSession() : null;
        return session != null && session.id() != 0 ? session : null;
    }
    public static void nativeWebViewKeyboardChanged(View view, boolean visible) {
        if (!allowed(view)) return;
        if (visible && view.hasFocus()) {
            if (sFocused == view) sConn = null;
            start(view);
            sShown = true;
            sAsked = null;
        } else if (sFocused == view) {
            sShown = false;
            sAsked = null;
            sConn = null;
        }
    }
    public static boolean shown() { return sShown || sNativeShown; }
    public static boolean nativeKeyboardVisible(View view) { return view != sNativeEditor || sNativeShown; }
    public static boolean claimNativeEditor(View view) {
        if (!allowed(view)) throw new IllegalStateException("Native editor does not own this input window");
        if (sNativeEditor != null && sNativeEditor != view) return false;
        hideAllowed();
        sNativeEditor = view;
        sNativeShown = view.isEnabled() && view.isFocusable();
        if (sNativeShown && !view.requestFocus()) {
            releaseNativeEditor(view);
            return false;
        }
        return true;
    }
    public static void releaseNativeEditor(View view) {
        if (sNativeEditor == view) { sNativeEditor = null; sNativeShown = false; }
    }
    static void resetShared() {
        NativeTextOverlay.closeActive();
        NativeComposeTextOverlay.closeActive();
        if (sShown && allowed(sFocused)) hideAllowed();
        sNativeEditor = null;
        sNativeShown = false;
        finish();
        sShown = false;
        sAsked = null;
        sInfo = null;
    }
    private static boolean allowed(View view) {
        return !SharedMicrogWorker.isActive() ||
            (view != null && ViewRoot.sharedMicrogOwnsInputToken(view.getWindowToken()));
    }
    public static void focusChanged(View old, View now) {
        if (SharedMicrogWorker.isActive() && !allowed(now != null ? now : old)) return;
        NativeTextOverlay.focusChanged(old, now);
        if (now != null && now.onCheckIsTextEditor()) { start(now); }
        else if (old != null && old == sFocused) {
            android.os.IBinder token = old.getWindowToken();
            finish();
            hideFromWindow(token);
        }
    }
    private static void start(View v) {
        if (sFocused == v && sConn != null) return;
        if (sConn != null) sConn.finishComposingText();
        checkTyped();
        sFocused = v;
        sInfo = new EditorInfo();
        sConn = v.onCreateInputConnection(sInfo);
        sTyped = sConn != null && isPassword(sInfo.inputType) && v instanceof android.widget.TextView ? new StringBuilder(((android.widget.TextView) v).getText()) : null;
        sTypedInto = false;
    }
    private static void finish() { if (sConn != null) sConn.finishComposingText(); checkTyped(); sConn = null; sFocused = null; }
    public static void restart(View v) {
        if (!allowed(v) || v != sFocused) return;
        sConn = null;
        start(v);
        NativeComposeTextOverlay.restart(v, sConn, sInfo);
        if (!sShown || sRestartAsk) return;
        /* The host is asked once the app's turn is over: a setText restarts with the cursor at the start, and the app puts it
           back after (the header says why). */
        sRestartAsk = true;
        if (sHandler == null) sHandler = new android.os.Handler(android.os.Looper.getMainLooper());
        final View restarting = v;
        sHandler.post(new Runnable() { public void run() { sRestartAsk = false; if (sShown && sConn != null && sFocused == restarting && allowed(restarting)) ask(true, true); } });
    }
    public static boolean show(View v) {
        if (v == null || !allowed(v)) return false;
        if (v == sNativeEditor) {
            if (!v.isEnabled()) return false;
            sNativeShown = true;
            v.invalidate();
            NativeTextOverlay.refresh(v);
            return true;
        }
        if (v != sFocused) start(v);
        if (sConn == null) return false;
        AuroraWebViewSession browser = nativeWebView(v);
        if (browser != null) {
            browser.keyboard(true);
            sShown = true;
            return true;
        }
        if (v instanceof android.widget.EditText &&
                NativeTextOverlay.show((android.widget.EditText) v)) return true;
        if (!(v instanceof android.widget.EditText) && NativeComposeTextOverlay.show(v, sConn, sInfo)) return true;
        boolean up = sShown;
        sShown = true;
        ask(up);
        return true;
    }
    public static boolean hide() {
        if (SharedMicrogWorker.isActive()) return false;
        return hideAllowed();
    }
    public static boolean hide(View view) {
        if (!allowed(view)) return false;
        return hideAllowed();
    }
    public static boolean hideFromWindow(android.os.IBinder token) {
        if (SharedMicrogWorker.isActive() && !ViewRoot.sharedMicrogOwnsInputToken(token)) return false;
        return hideAllowed();
    }
    public static void toggleFromWindow(android.os.IBinder token) {
        if (SharedMicrogWorker.isActive() && !ViewRoot.sharedMicrogOwnsInputToken(token)) return;
        if (shown()) hideFromWindow(token);
        else show(focused());
    }
    public static void toggle() {
        if (SharedMicrogWorker.isActive()) return;
        if (shown()) hide(); else show(focused());
    }
    private static boolean hideAllowed() {
        sAskedView = null;
        AuroraWebViewSession browser = nativeWebView(sFocused);
        if (browser != null) {
            boolean was = sShown;
            sShown = false;
            sAsked = null;
            if (was) browser.keyboard(false);
            return was;
        }
        if (sNativeEditor != null) {
            boolean was = sNativeShown;
            sNativeShown = false;
            sNativeEditor.invalidate();
            NativeTextOverlay.refresh(sNativeEditor);
            return was;
        }
        boolean was = sShown; sShown = false; sAsked = null; Native.showKeyboard(false, 0, 0); return was;
    }
    /**
     * The host is asked for its keyboard, for the field being edited (`up`: it was up already, as far as is known here). Once
     * more as it is, when it is up for this very connection and kind and the field's selection and length are as the
     * keyboard left them: what the keyboard is composing is still good. A restart (`restarted`) makes a new connection of the
     * same view: the same so far as the view and its text and cursor are. Afresh otherwise (the header says which and why).
     */
    private static void ask(boolean up) { ask(up, false); }
    private static void ask(boolean up, boolean restarted) {
        AuroraWebViewSession browser = nativeWebView(sFocused);
        if (browser != null) { browser.keyboard(true); return; }
        if (sFocused == sNativeEditor && sNativeEditor != null) return;
        int type = sInfo != null ? sInfo.inputType : 1, ime = sInfo != null ? sInfo.imeOptions : 0;
        boolean same = sAsked == sConn || (restarted && sAskedView != null && sAskedView == sFocused);
        boolean again = up && sConn != null && same && sAskedType == type && sAskedIme == ime && asLeft();
        sAsked = sConn; sAskedView = sFocused; sAskedType = type; sAskedIme = ime;
        if (again) { Native.showKeyboardAgain(type, ime); return; }
        left();
        Native.showKeyboard(true, type, ime);
    }
    /** The edited field's selection, length and text, noted: what the host's keyboard knows of the field from now on. */
    private static void left() {
        if (sFocused instanceof android.widget.TextView) {
            android.widget.TextView t = (android.widget.TextView) sFocused;
            sLeftStart = t.getSelectionStart(); sLeftEnd = t.getSelectionEnd(); sLeftLength = t.length();
            sLeftText = String.valueOf(t.getText());
        } else { sLeftLength = -1; sLeftText = null; }
    }
    /** Whether they are still that. */
    private static boolean asLeft() {
        if (sLeftLength < 0 || !(sFocused instanceof android.widget.TextView)) return false;
        android.widget.TextView t = (android.widget.TextView) sFocused;
        return sLeftStart == t.getSelectionStart() && sLeftEnd == t.getSelectionEnd() && sLeftLength == t.length()
            && sLeftText != null && sLeftText.contentEquals(t.getText());
    }
    /** The host has text for us (an event in the input queue said so). */
    public static void deliverPending() {
        String[] items = Native.pollText();
        if (items == null) return;
        deliverItems(items);
    }
    static void deliverShared(String item) { deliverItems(new String[] { item }); }
    static void sharedEnter() {
        deliverShared(sInfo != null && (sInfo.imeOptions & 0x40000000) != 0 ? "t\n" : "e");
    }
    private static void deliverItems(String[] items) {
        for (String it : items) {
            if (it.isEmpty()) continue;
            char k = it.charAt(0);
            if (k == 'h') { sShown = false; sAsked = null; sAskedView = null; continue; }   /* the host closed the keyboard */
            if (sNativeEditor != null || nativeWebView(sFocused) != null) {
                android.util.Log.w("NativeText", "ACL native-ime: legacy keyboard input ignored while native editor owns input");
                continue;
            }
            int state = sConn != null ? 1 : sFocused == null ? 2 : 3;
            View target = sFocused;
            int before = state == 1 && state != sSaid ? length(target) : -1;
            boolean took = apply(k, it);
            if (state == 1) typed(k, it);
            if (state != sSaid) tell(state, k, it, target, before, took);
        }
        /* The field is as the keyboard left it now (and as the field's own watchers made that), while it is still the one the
           keyboard is up for -- through a new connection too, when the watchers set the text and so restarted it. */
        if (sAsked != null && (sAsked == sConn || (sAskedView != null && sAskedView == sFocused))) left();
    }
    /** One thing the keyboard sent, as the original's deliverPending handles it; false when a commit was refused. */
    private static boolean apply(char k, String it) {
        if (sConn == null) {
            if (sFocused != null) { long t = android.os.SystemClock.uptimeMillis(); if (k == 'd') { sFocused.dispatchKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DEL, 0)); sFocused.dispatchKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_DEL, 0)); } }
            return false;
        }
        switch (k) {
        case 't': return sConn.commitText(it.substring(1), 1);
        case 'd': {
            CharSequence sel = sConn.getSelectedText(0);
            if (sel != null && sel.length() > 0) sConn.commitText("", 1);
            else {
                CharSequence before = sConn.getTextBeforeCursor(2, 0);
                int n = before != null && before.length() == 2 && Character.isSurrogatePair(before.charAt(0), before.charAt(1)) ? 2 : 1;
                if (before == null || before.length() == 0) { long t = android.os.SystemClock.uptimeMillis(); sConn.sendKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_DEL, 0)); sConn.sendKeyEvent(new KeyEvent(t, t, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_DEL, 0)); }
                else sConn.deleteSurroundingText(n, 0);
            }
            return true;
        }
        case 'e': {
            int action = enterAction(sInfo);
            if (action == EditorInfo.IME_ACTION_NONE) sConn.commitText("\n", 1);
            else sConn.performEditorAction(action);
            return true;
        }
        }
        return true;
    }
    /**
     * What Enter does in the field, as Android's own keyboard decides it (LatinIME's InputLogic, CODE_ENTER, with
     * InputTypeUtils.getImeOptionsActionIdFromEditorInfo): IME_ACTION_NONE, a new line, where the field says Enter is no
     * action there (IME_FLAG_NO_ENTER_ACTION, which a text view of several lines sets) or that it has none (IME_ACTION_NONE,
     * a web page's text area); the id of the field's own label for the key, where it has one; else its action, an action
     * not named being Done. Whether the field has lines does not decide it: Google Play's search box (54.3) has lines and
     * Search as its action, and until 0.1.0.794 Enter typed a new line there instead of searching.
     */
    private static int enterAction(EditorInfo info) {
        if (info == null) return EditorInfo.IME_ACTION_DONE;
        if ((info.imeOptions & EditorInfo.IME_FLAG_NO_ENTER_ACTION) != 0) return EditorInfo.IME_ACTION_NONE;
        int action = info.actionLabel != null && info.actionId != EditorInfo.IME_ACTION_NONE ? info.actionId : info.imeOptions & EditorInfo.IME_MASK_ACTION;
        return action == EditorInfo.IME_ACTION_UNSPECIFIED ? EditorInfo.IME_ACTION_DONE : action;
    }
    /** A line in the log: where what the keyboard sent went, the first time and whenever that changes (see the header). */
    private static void tell(int state, char k, String it, View target, int before, boolean took) {
        String what = k == 't' ? "typed text (" + count(it.length() - 1, "character") + ")" : k == 'd' ? "a Backspace" : "an Enter";
        String lead = sSaid == 0 ? "the first thing the keyboard sent, " + what + "," : what;
        View keys = ViewRoot.keyFocus();
        String window = keys == target ? "" : "; the window's focused view is " + (keys == null ? "none" : keys.getClass().getName());
        String line;
        if (state == 2) {
            line = lead + " finds no view with the focus: it goes nowhere" + window;
        } else if (state == 3) {
            line = lead + " finds " + target.getClass().getName() + " with the focus but without an input connection: "
                   + (k == 'd' ? "it goes to the view as a Delete key" : "it goes nowhere") + window;
        } else {
            int after = length(target);
            line = lead + (sSaid == 0 ? " went" : " now goes") + " to " + target.getClass().getName() + ", which has the focus and an input connection"
                   + (k == 't' && !took ? ", and the connection refused it" : "")
                   + (before >= 0 && after >= 0 ? "; its text was " + count(before, "character") + " long and is " + after + " now" : "; it is not a TextView, so its text is not measured")
                   + window;
        }
        sSaid = state;
        android.util.Log.i("Megler", "keyboard: " + line);
    }
    private static boolean isPassword(int type) {
        int cls = type & android.text.InputType.TYPE_MASK_CLASS, variation = type & android.text.InputType.TYPE_MASK_VARIATION;
        return cls == android.text.InputType.TYPE_CLASS_TEXT ? variation == 0x80 || variation == 0x90 || variation == 0xE0
               : cls == android.text.InputType.TYPE_CLASS_NUMBER && variation == 0x10;
    }
    /** What one thing the keyboard sent makes of a password field's text, as typed at its end; its Enter checks it. */
    private static void typed(char k, String it) {
        if (sTyped == null) return;
        if (k == 't') { sTyped.append(it, 1, it.length()); sTypedInto = true; }
        else if (k == 'd') { if (sTyped.length() > 0) sTyped.setLength(sTyped.length() - (sTyped.length() > 1 && Character.isSurrogatePair(sTyped.charAt(sTyped.length() - 2), sTyped.charAt(sTyped.length() - 1)) ? 2 : 1)); sTypedInto = true; }
        else if (k == 'e') checkTyped();
    }
    /** For the password field being left (or whose Enter was pressed): whether it holds what the keyboard typed, in the log. */
    private static void checkTyped() {
        if (sTyped == null || !sTypedInto || !(sFocused instanceof android.widget.TextView)) return;
        sTypedInto = false;
        CharSequence held = ((android.widget.TextView) sFocused).getText();
        String field = sFocused.getClass().getName();
        if (held != null && held.toString().contentEquals(sTyped))
            android.util.Log.i("Megler", "keyboard: the password field " + field + " holds what the keyboard typed (" + count(sTyped.length(), "character") + ")");
        else
            android.util.Log.w("Megler", "keyboard: the password field " + field + " holds " + count(held == null ? 0 : held.length(), "character")
                               + ", not the " + sTyped.length() + " the keyboard typed at its end: the field changed them, or its cursor was moved");
        sTyped = held == null ? new StringBuilder() : new StringBuilder(held);
    }
    private static int length(View v) { return v instanceof android.widget.TextView ? ((android.widget.TextView) v).length() : -1; }
    private static String count(int n, String what) { return n + " " + what + (n == 1 ? "" : "s"); }
    /** A hardware key with a text view focused: printable keys become text there. */
    public static boolean key(KeyEvent e) { return false; }
}
