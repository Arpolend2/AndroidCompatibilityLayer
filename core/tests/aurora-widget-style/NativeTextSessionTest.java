package megler;

import android.text.Editable;
import android.text.InputFilter;
import android.text.Selection;
import android.text.TextWatcher;
import android.view.inputmethod.BaseInputConnection;
import android.widget.EditText;
import org.json.JSONObject;

public final class NativeTextSessionTest {
    private static final class VirtualComposeEditor extends android.view.View {
        final android.view.inputmethod.BaseInputConnection connection;
        final android.view.accessibility.AccessibilityNodeProvider provider;
        final boolean multilineInputType;
        final boolean multilineSemantics;

        VirtualComposeEditor(android.content.Context context, boolean multiline, int focusedFields) {
            this(context, multiline, multiline, focusedFields);
        }

        VirtualComposeEditor(android.content.Context context, boolean multilineInputType,
                boolean multilineSemantics, int focusedFields) {
            super(context);
            this.multilineInputType = multilineInputType;
            this.multilineSemantics = multilineSemantics;
            setFocusable(true);
            setFocusableInTouchMode(true);
            connection = new android.view.inputmethod.BaseInputConnection(this, true) {
                @Override public android.view.inputmethod.ExtractedText getExtractedText(
                        android.view.inputmethod.ExtractedTextRequest request, int flags) {
                    android.text.Editable editable = getEditable();
                    android.view.inputmethod.ExtractedText text = new android.view.inputmethod.ExtractedText();
                    text.text = editable;
                    text.partialStartOffset = -1;
                    text.partialEndOffset = -1;
                    text.selectionStart = android.text.Selection.getSelectionStart(editable);
                    text.selectionEnd = android.text.Selection.getSelectionEnd(editable);
                    return text;
                }
            };
            connection.getEditable().append("compose");
            android.text.Selection.setSelection(connection.getEditable(), 3);
            android.view.accessibility.AccessibilityNodeInfo root =
                    new android.view.accessibility.AccessibilityNodeInfo(this);
            root.setVisibleToUser(true);
            for (int i = 1; i <= focusedFields; i++) {
                root.addChild(this, i);
            }
            provider = new android.view.accessibility.AccessibilityNodeProvider() {
                @Override public android.view.accessibility.AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
                    if (id == android.view.accessibility.AccessibilityNodeProvider.HOST_VIEW_ID) return root;
                    return id > 0 && id <= focusedFields
                            ? createFieldNode(id)
                            : null;
                }

                private android.view.accessibility.AccessibilityNodeInfo createFieldNode(int id) {
                    android.view.accessibility.AccessibilityNodeInfo field =
                            new android.view.accessibility.AccessibilityNodeInfo(VirtualComposeEditor.this, id);
                    field.setVisibleToUser(true);
                    field.setEditable(true);
                    field.setEnabled(true);
                    field.setFocused(true);
                    field.setMultiLine(multilineSemantics);
                    field.setBoundsInScreen(new android.graphics.Rect(30, 40, 330,
                            multilineSemantics ? 136 : 88));
                    field.setTextSelection(3, 3);
                    return field;
                }
            };
        }

        @Override public boolean onCheckIsTextEditor() { return true; }
        @Override public android.view.inputmethod.InputConnection onCreateInputConnection(
                android.view.inputmethod.EditorInfo out) {
            out.inputType = android.text.InputType.TYPE_CLASS_TEXT
                    | (multilineInputType ? android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE : 0);
            out.imeOptions = android.view.inputmethod.EditorInfo.IME_ACTION_DONE;
            out.initialSelStart = android.text.Selection.getSelectionStart(connection.getEditable());
            out.initialSelEnd = android.text.Selection.getSelectionEnd(connection.getEditable());
            return connection;
        }
        @Override public android.view.accessibility.AccessibilityNodeProvider getAccessibilityNodeProvider() {
            return provider;
        }
    }

    private static final class InheritingEditText extends EditText {
        InheritingEditText(android.content.Context context) { super(context); }
    }
    private static final class TrackingEditText extends EditText {
        int invalidations;
        TrackingEditText(android.content.Context context) { super(context); }
        @Override public void invalidate() { ++invalidations; super.invalidate(); }
    }
    private static final class RecordingDrawable extends android.graphics.drawable.Drawable {
        int draws;
        @Override public void draw(android.graphics.Canvas canvas) { ++draws; }
    }
    private static final class CustomDrawingEditText extends EditText {
        CustomDrawingEditText(android.content.Context context) { super(context); }
        @Override protected void onDraw(android.graphics.Canvas canvas) { super.onDraw(canvas); }
    }
    private static final class CustomTouchEditText extends EditText {
        CustomTouchEditText(android.content.Context context) { super(context); }
        @Override public boolean onTouchEvent(android.view.MotionEvent event) { return super.onTouchEvent(event); }
    }

    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
    private static NativeTextSession.State state(String text, int cursor) {
        return new NativeTextSession.State(text, cursor, cursor, -1, -1);
    }
    private static String command(int seq, JSONObject base, NativeTextSession.State proposed) throws Exception {
        return new JSONObject().put("kind", "edit").put("seq", seq).put("revision", base.getInt("revision"))
                .put("base", base).put("state", proposed.json()).toString();
    }
    public static void main(String[] args) throws Exception {
        String emoji = "a\ud83d\ude00b";
        android.text.Layout layout = new android.text.StaticLayout(emoji, new android.text.TextPaint(), 500,
                android.text.Layout.Alignment.ALIGN_NORMAL, 1, 0, false);
        int emojiStart = layout.getOffsetForHorizontal(0, layout.getPrimaryHorizontal(1) + 1);
        int emojiMiddle = layout.getOffsetForHorizontal(0,
                (layout.getPrimaryHorizontal(1) + layout.getPrimaryHorizontal(3)) / 2);
        check(emojiStart != 2 && emojiMiddle != 2
                && layout.getOffsetToRightOf(1) == 3 && layout.getOffsetToLeftOf(3) == 1,
                "cursor hit testing and movement do not split UTF-16 surrogate pairs");
        check("!abcX".equals(NativeTextSession.merge(state("abc", 3), state("abcX", 4),
                state("!abc", 4)).text), "application prefix survives a concurrent insertion");
        check("APPuser".equals(NativeTextSession.merge(state("old", 3), state("user", 4),
                state("APP", 3)).text), "overlapping edits preserve the application replacement and user input");
        check("1-23".equals(NativeTextSession.merge(state("12", 2), state("123", 3),
                state("1-2", 3)).text), "queued input rebases over formatting");
        check("1".equals(NativeTextSession.merge(state("x", 1), state("x1", 2),
                state("", 0)).text), "queued input survives a preceding rejected character");
        check("aXb".equals(NativeTextSession.merge(state("ab", 1), state("aXb", 2),
                state("ab", 1)).text), "current-base edit stays unchanged");
        check("\ud83d\ude01X".equals(NativeTextSession.merge(state("\ud83d\ude00", 2), state("X", 1),
                state("\ud83d\ude01", 2)).text), "concurrent emoji replacement cannot leave an orphan surrogate");
        check("!aXbc?".equals(NativeTextSession.merge(state("abc", 1), state("aXbc", 2),
                state("!abc?", 5)).text), "independent application prefix and suffix are preserved");
        check(NativeTextSession.merge(new NativeTextSession.State("abc", 2, 2, 1, 2),
                new NativeTextSession.State("abc", 1, 1, 1, 2), state("abc", 2)).composingStart == -1,
                "selection-only input cannot resurrect composition ended by the application");
        android.os.Looper.prepareMainLooper();
        Class<?> contextClass = Class.forName("android.app.AlertDialogSurfaceTest$TestContext");
        java.lang.reflect.Constructor<?> constructor = contextClass.getDeclaredConstructor(int.class, int.class, float.class);
        constructor.setAccessible(true);
        android.content.Context context = (android.content.Context) constructor.newInstance(
                android.content.res.Configuration.UI_MODE_NIGHT_NO, 0xffffffff, 1f);
        android.os.Handler imeHandler = new android.os.Handler(android.os.Looper.myLooper());
        int[] keyEvents = {0, 0};
        android.view.View root = new android.view.View(context) {
            @Override public boolean dispatchKeyEvent(android.view.KeyEvent event) {
                keyEvents[0]++;
                keyEvents[1] = event.getKeyCode();
                check(Thread.currentThread() == imeHandler.getLooper().getThread(), "IME key runs on view thread");
                return true;
            }
        };
        boolean[] attached = {true};
        android.view.View keyTarget = new android.view.View(context) {
            @Override public android.os.Handler getHandler() { return attached[0] ? imeHandler : null; }
            @Override public android.view.View getRootView() { return root; }
        };
        android.view.inputmethod.InputMethodManager manager = new android.view.inputmethod.InputMethodManager();
        manager.dispatchKeyEventFromInputMethod(keyTarget,
                new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_DPAD_LEFT));
        check(keyEvents[0] == 1 && keyEvents[1] == android.view.KeyEvent.KEYCODE_DPAD_LEFT,
                "IME arrow key reaches the Android window");
        Thread sender = new Thread(() -> manager.dispatchKeyEventFromInputMethod(keyTarget,
                new android.view.KeyEvent(android.view.KeyEvent.ACTION_UP, android.view.KeyEvent.KEYCODE_DPAD_LEFT)));
        sender.start();
        sender.join(2000);
        check(!sender.isAlive() && keyEvents[0] == 1, "off-thread IME dispatch is nonblocking and queued");
        java.lang.reflect.Method next = android.os.MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        android.os.Message queued = (android.os.Message) next.invoke(android.os.Looper.myQueue(), false);
        imeHandler.dispatchMessage(queued);
        check(keyEvents[0] == 2, "queued IME key reaches the Android window once");
        sender = new Thread(() -> manager.dispatchKeyEventFromInputMethod(keyTarget,
                new android.view.KeyEvent(android.view.KeyEvent.ACTION_DOWN, android.view.KeyEvent.KEYCODE_DPAD_RIGHT)));
        sender.start();
        sender.join(2000);
        attached[0] = false;
        queued = (android.os.Message) next.invoke(android.os.Looper.myQueue(), false);
        imeHandler.dispatchMessage(queued);
        check(keyEvents[0] == 2, "queued IME key is discarded after detachment");
        EditText compositionView = new EditText(context);
        compositionView.setSingleLine(true);
        boolean[] sawComposition = {false}, removeComposition = {false};
        compositionView.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {}
            public void onTextChanged(CharSequence text, int start, int before, int count) {}
            public void afterTextChanged(Editable text) {
                sawComposition[0] = BaseInputConnection.getComposingSpanStart(text) >= 0;
                if (removeComposition[0]) BaseInputConnection.removeComposingSpans(text);
            }
        });
        NativeTextSession compositionSession = new NativeTextSession(compositionView);
        compositionSession.apply(command(1, compositionSession.snapshot(),
                new NativeTextSession.State("ab", 1, 1, 0, 2)));
        check(sawComposition[0] && compositionView.getSelectionStart() == 1,
                "TextWatcher observes a composing span and IME cursor inside preedit");
        removeComposition[0] = true;
        compositionSession.apply(command(2, compositionSession.snapshot(),
                new NativeTextSession.State("abc", 2, 2, 0, 3)));
        check(sawComposition[0] && compositionSession.snapshot().getInt("composingStart") == -1,
                "application ending composition during a watcher is authoritative");
        EditText view = new EditText(context);
        view.setSingleLine(true);
        view.setText("abc");
        view.setSelection(1);
        view.setFilters(new InputFilter[] {new InputFilter.LengthFilter(4)});
        NativeTextSession session = new NativeTextSession(view);
        JSONObject base = session.snapshot();
        NativeTextSession.State preedit = new NativeTextSession.State("aXYbc", 3, 3, 1, 3);
        String first = command(1, base, preedit);
        session.apply(first);
        JSONObject filtered = session.snapshot();
        check("aXbc".equals(filtered.getString("text")) && filtered.getInt("ack") == 1
                && filtered.getInt("composingStart") == 1 && filtered.getInt("composingEnd") == 2,
                "ack contains the filtered text and composing range");
        session.apply(first);
        check("aXbc".contentEquals(view.getText()) && session.snapshot().getInt("ack") == 1,
                "duplicate sequence is idempotent");
        view.setFilters(new InputFilter[0]);
        view.getText().insert(0, "!");
        JSONObject stale = new JSONObject(preedit.json().toString()).put("revision", filtered.getInt("revision"));
        session.apply(command(2, stale, new NativeTextSession.State("aXYZbc", 4, 4, 1, 4)));
        check("!aXZbc".contentEquals(view.getText())
                && BaseInputConnection.getComposingSpanStart(view.getText()) == 2
                && BaseInputConnection.getComposingSpanEnd(view.getText()) == 4,
                "pending preedit rebases over both a filter and application edit");
        view.addTextChangedListener(new TextWatcher() {
            boolean busy;
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {}
            public void onTextChanged(CharSequence text, int start, int before, int count) {}
            public void afterTextChanged(Editable text) {
                if (!busy && !text.toString().endsWith("#")) {
                    busy = true;
                    text.append("#");
                    Selection.setSelection(text, 0);
                    busy = false;
                }
            }
        });
        base = session.snapshot();
        session.apply(command(3, base, state("!aQbc", 3)));
        JSONObject watched = session.snapshot();
        check("!aQbc#".equals(watched.getString("text")) && watched.getInt("selectionStart") == 0
                && watched.getInt("composingStart") == -1, "watcher text and selection have the last word");
        int[] actions = {0};
        view.setOnEditorActionListener((text, action, event) -> { ++actions[0]; return true; });
        session.apply(new JSONObject().put("kind", "action").put("seq", 4)
                .put("revision", watched.getInt("revision")).toString());
        check(actions[0] == 1 && session.snapshot().getInt("ack") == 4, "ordered IME action reaches the listener");
        try {
            session.apply(command(6, session.snapshot(), state("lost", 4)));
            throw new AssertionError("out-of-order sequence accepted");
        } catch (IllegalArgumentException expected) {
            check("!aQbc#".contentEquals(view.getText()), "invalid sequence cannot mutate the editor");
        }
        for (JSONObject invalid : new JSONObject[] {
                new JSONObject().put("kind", "edit").put("seq", 5.5).put("revision", watched.getInt("revision")),
                new JSONObject().put("kind", "edit").put("seq", 5).put("revision", session.snapshot().getInt("revision") + 1),
                new JSONObject(command(5, session.snapshot(), state("short", 99)))
        }) {
            try {
                session.apply(invalid.toString());
                throw new AssertionError("invalid protocol command accepted");
            } catch (IllegalArgumentException expected) {
                check(session.snapshot().getInt("ack") == 4 && "!aQbc#".contentEquals(view.getText()),
                        "invalid revision, integer and range cannot mutate or acknowledge text");
            }
        }
        session.apply(first);
        check(session.snapshot().getInt("ack") == 4, "late duplicate of an older action is idempotent");
        EditText masked = new EditText(context);
        masked.setSingleLine(true);
        masked.setTransformationMethod(android.text.method.PasswordTransformationMethod.getInstance());
        check(new NativeTextSession(masked).snapshot().getBoolean("password"),
                "password masking follows the transformation, not only the input type");
        InheritingEditText inherited = new InheritingEditText(context);
        inherited.setSingleLine(true);
        check(NativeTextSession.eligible(inherited),
                "standard EditText subclasses inherit safe native overlay behavior");
        CustomDrawingEditText customDrawing = new CustomDrawingEditText(context);
        customDrawing.setSingleLine(true);
        check(!NativeTextSession.eligible(customDrawing),
                "custom text drawing keeps the Android-rendered path");
        CustomTouchEditText customTouch = new CustomTouchEditText(context);
        customTouch.setSingleLine(true);
        check(!NativeTextSession.eligible(customTouch),
                "custom touch handling keeps the Android-rendered path");
        android.widget.AutoCompleteTextView suggestions = new android.widget.AutoCompleteTextView(context);
        suggestions.setSingleLine(true);
        check(!NativeTextSession.eligible(suggestions),
                "autocomplete fields retain their Android suggestions");
        masked.setOnTouchListener((target, event) -> true);
        check(!NativeTextSession.eligible(masked), "custom input callbacks retain the Android-rendered path");
        EditText input = new EditText(context);
        input.setSingleLine(true);
        input.setText("abc");
        input.setSelection(1);
        input.setFilters(new InputFilter[] {new InputFilter.AllCaps()});
        Editable original = input.getText();
        String[] buttonText = {null};
        Native.acceptUiRequest = true;
        android.app.AlertDialog dialog = new android.app.AlertDialog.Builder(context).setView(input)
                .setPositiveButton("OK", (whichDialog, which) -> buttonText[0] = input.getText().toString()).create();
        dialog.show();
        int id = Native.uiId;
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(input.isFocused(), "native dialog keeps Android focus semantics");
        check(InputMethods.show(input) && !Native.keyboardShown, "native editor does not request PreviewKeyboard");
        UiActions.deliverText(id, command(1, base, new NativeTextSession.State("axbc", 1, 2, 1, 2)));
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(original == input.getText() && "aXbc".contentEquals(original)
                && base.getInt("selectionStart") == 1 && base.getInt("selectionEnd") == 2,
                "dialog preserves Editable, filters and non-collapsed IME selection");
        InputMethods.hide(input);
        dialog.setMessage("Hidden keyboard");
        dialog.getWindow().getDecorView().getViewTreeObserver().dispatchOnPreDraw();
        check(!new JSONObject(Native.uiPayload).getJSONObject("editor").getBoolean("keyboardVisible"),
                "application keyboard hide is reflected in native model");
        UiActions.deliver(id, UiActions.SELECT, 0);
        check("aXbc".equals(buttonText[0]) && !dialog.isShowing(), "button receives acknowledged text");
        UiActions.deliverText(id, command(2, base, state("late", 4)));
        check("aXbc".contentEquals(original), "late text after close cannot mutate the editor");
        check(InputMethods.show(input) && Native.keyboardShown, "native ownership is released after close");
        int startBeforeUpdate = input.getSelectionStart(), endBeforeUpdate = input.getSelectionEnd();
        manager.updateSelection(input, 1, 1, -1, -1);
        manager.updateSelection(input, 1, 2, 1, 2);
        check(input.getSelectionStart() == startBeforeUpdate && input.getSelectionEnd() == endBeforeUpdate
                && Native.keyboardShown, "IME selection diagnostics do not change the editor or keyboard");
        InputMethods.hide(input);
        dialog = new android.app.AlertDialog.Builder(context).setView(input).create();
        dialog.show();
        id = Native.uiId;
        UiActions.deliver(id, UiActions.BACK, 0);
        check(!dialog.isShowing(), "Back closes the native editor");
        check(InputMethods.claimNativeEditor(input), "native input can be reclaimed");
        InputMethods.resetShared();
        Native.keyboardShown = false;
        check(InputMethods.show(input) && Native.keyboardShown,
                "shared worker reset releases native input ownership");
        Native.acceptUiRequest = true;
        TrackingEditText appField = new TrackingEditText(context);
        appField.setSingleLine(true);
        appField.setText("abc");
        appField.setSelection(1);
        appField.layout(12, 24, 312, 72);
        RecordingDrawable background = new RecordingDrawable();
        RecordingDrawable foreground = new RecordingDrawable();
        RecordingDrawable unknownIcon = new RecordingDrawable();
        unknownIcon.setBounds(0, 0, 16, 16);
        appField.setBackground(background);
        appField.setForeground(foreground);
        appField.setCompoundDrawables(unknownIcon, null, null, null);
        int invalidationsBeforeOpen = appField.invalidations;
        check(InputMethods.show(appField) && !Native.keyboardShown
                && appField.invalidations > invalidationsBeforeOpen,
                "eligible app editor opens the native Aurora text field");
        id = Native.uiId;
        JSONObject overlay = new JSONObject(Native.uiPayload);
        JSONObject anchor = overlay.getJSONObject("anchor");
        base = overlay.getJSONObject("editor");
        check("textEditor".equals(overlay.getString("kind")) && anchor.getInt("x") == 12
                && anchor.getInt("y") == 24 && anchor.getInt("width") == 300 && anchor.getInt("height") == 48
                && anchor.getInt("screenWidth") == 800 && anchor.getInt("screenHeight") == 400
                && anchor.getDouble("textSize") > 0 && anchor.getInt("paddingLeft") >= 0
                && overlay.getJSONArray("icons").length() == 0
                && anchor.getInt("paddingLeft") == appField.getPaddingLeft()
                && NativeTextOverlay.hidesText(appField),
                "native editor receives screen geometry and suppresses duplicate Android text");
        appField.draw(new android.graphics.Canvas());
        check(background.draws == 0 && foreground.draws == 0 && unknownIcon.draws == 0,
                "replaced Android field does not draw its background, foreground or unknown icon");
        UiActions.deliverText(id, command(1, base, state("aXbc", 2)));
        overlay = new JSONObject(Native.uiPayload);
        check("aXbc".contentEquals(appField.getText()) && overlay.getJSONObject("editor").getInt("ack") == 1
                && overlay.getJSONObject("anchor").getInt("x") == 12,
                "native editor updates Android Editable and acknowledges the same text");
        int invalidationsBeforeClose = appField.invalidations;
        UiActions.deliver(id, UiActions.BACK, 0);
        check(Native.uiOperation == UiActions.CLOSE && !NativeTextOverlay.hidesText(appField)
                && appField.invalidations > invalidationsBeforeClose,
                "native editor releases ownership when Aurora closes");
        appField.draw(new android.graphics.Canvas());
        check(foreground.draws == 1 && unknownIcon.draws == 1,
                "Android foreground and icon draw again after the native editor closes");
        Native.acceptUiRequest = false;
        Native.keyboardShown = false;
        check(InputMethods.show(appField) && Native.keyboardShown,
                "unavailable Aurora host falls back to the Android keyboard");
        InputMethods.hide(appField);
        InputMethods.resetShared();
        Native.acceptUiRequest = true;
        VirtualComposeEditor compose = new VirtualComposeEditor(context, false, 1);
        compose.layout(0, 0, 800, 400);
        check(InputMethods.show(compose) && !Native.keyboardShown,
                "focused accessibility-backed Compose editor opens the native Aurora text field");
        id = Native.uiId;
        overlay = new JSONObject(Native.uiPayload);
        anchor = overlay.getJSONObject("anchor");
        base = overlay.getJSONObject("editor");
        check("compose".equals(base.getString("text")) && anchor.getInt("x") == 30
                && anchor.getInt("y") == 40 && anchor.getInt("width") == 300
                && anchor.getInt("height") == 48 && anchor.getInt("screenWidth") == 800
                && anchor.getInt("screenHeight") == 400
                && new android.graphics.Rect(30, 40, 330, 88).equals(NativeComposeTextOverlay.clipRectFor(compose)),
                "Compose replacement uses focused semantics bounds and clips only the field in landscape");
        compose.connection.setComposingRegion(0, 4);
        manager.updateSelection(compose, 3, 3, 0, 4);
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(base.getInt("composingStart") == 0 && base.getInt("composingEnd") == 4,
                "Compose selection callbacks retain the active IME composition range");
        manager.updateSelection(compose, 2, 3, -1, -1);
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(base.getInt("composingStart") == -1 && base.getInt("composingEnd") == -1,
                "Compose selection callback clears a stale composing range");
        compose.connection.setSelection(6, 6);
        manager.updateSelection(compose, 4, 4, -1, -1);
        compose.connection.setSelection(1, 2);
        manager.updateExtractedText(compose, 1, compose.connection.getExtractedText(
                new android.view.inputmethod.ExtractedTextRequest(), 0));
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(base.getInt("selectionStart") == 1 && base.getInt("selectionEnd") == 2,
                "Compose extracted-text refresh supersedes a stale selection callback");
        UiActions.deliverText(id, command(1, base,
                new NativeTextSession.State("comXpose", 4, 4, 0, 4)));
        check("comXpose".contentEquals(compose.connection.getEditable())
                && new JSONObject(Native.uiPayload).getJSONObject("editor").getInt("ack") == 1
                && BaseInputConnection.getComposingSpanStart(compose.connection.getEditable()) == 0
                && BaseInputConnection.getComposingSpanEnd(compose.connection.getEditable()) == 4,
                "Compose edits flow through InputConnection without losing IME composition");
        UiActions.deliver(id, UiActions.BACK, 0);
        check(NativeComposeTextOverlay.clipRectFor(compose) == null,
                "closing the Compose replacement restores its original drawing");
        InputMethods.resetShared();
        VirtualComposeEditor ambiguousCompose = new VirtualComposeEditor(context, false, 2);
        ambiguousCompose.layout(0, 0, 800, 400);
        check(InputMethods.show(ambiguousCompose) && Native.keyboardShown
                && NativeComposeTextOverlay.clipRectFor(ambiguousCompose) == null,
                "ambiguous focused Compose semantics safely keeps the Android keyboard path");
        InputMethods.hide(ambiguousCompose);
        InputMethods.resetShared();
        VirtualComposeEditor multilineCompose = new VirtualComposeEditor(context, true, false, 1);
        multilineCompose.layout(0, 0, 800, 400);
        check(InputMethods.show(multilineCompose) && !Native.keyboardShown,
                "multiline input type opens the native Aurora Compose editor");
        id = Native.uiId;
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(base.getBoolean("multiline")
                && new android.graphics.Rect(30, 40, 330, 88)
                        .equals(NativeComposeTextOverlay.clipRectFor(multilineCompose)),
                "multiline input type selects the multiline overlay without changing its field geometry");
        UiActions.deliver(id, UiActions.BACK, 0);
        InputMethods.resetShared();
        VirtualComposeEditor multilineSemanticsCompose = new VirtualComposeEditor(context, false, true, 1);
        multilineSemanticsCompose.layout(0, 0, 800, 400);
        check(InputMethods.show(multilineSemanticsCompose) && !Native.keyboardShown,
                "multiline accessibility semantics opens the native Aurora Compose editor");
        id = Native.uiId;
        overlay = new JSONObject(Native.uiPayload);
        base = overlay.getJSONObject("editor");
        anchor = overlay.getJSONObject("anchor");
        check(base.getBoolean("multiline") && anchor.getInt("height") == 96
                && new android.graphics.Rect(30, 40, 330, 136)
                        .equals(NativeComposeTextOverlay.clipRectFor(multilineSemanticsCompose)),
                "multiline semantics retain the full field bounds for clipping");
        UiActions.deliverText(id, command(1, base,
                new NativeTextSession.State("com\npose", 4, 4, -1, -1)));
        check("com\npose".contentEquals(multilineSemanticsCompose.connection.getEditable())
                && new JSONObject(Native.uiPayload).getJSONObject("editor").getInt("ack") == 1,
                "multiline Compose edits preserve newline characters through InputConnection");
        multilineSemanticsCompose.connection.setComposingRegion(0, 3);
        manager.updateSelection(multilineSemanticsCompose, 4, 4, 0, 3);
        base = new JSONObject(Native.uiPayload).getJSONObject("editor");
        check(base.getInt("composingStart") == 0 && base.getInt("composingEnd") == 3,
                "multiline Compose keeps IME composition synchronized");
        UiActions.deliver(id, UiActions.BACK, 0);
        check(NativeComposeTextOverlay.clipRectFor(multilineSemanticsCompose) == null,
                "closing the multiline Compose replacement restores its original drawing");
        InputMethods.resetShared();
        System.out.println("NativeTextSession tests passed");
    }
}
