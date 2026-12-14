package megler;

import android.graphics.Rect;
import android.text.Spannable;
import android.view.View;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.ExtractedText;
import android.view.inputmethod.ExtractedTextRequest;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.BaseInputConnection;
import java.util.ArrayDeque;
import java.util.HashSet;
import java.util.Set;
import org.json.JSONException;
import org.json.JSONObject;

/** Replaces one focused accessibility-backed editor while preserving its host and InputConnection. */
public final class NativeComposeTextOverlay {
    private static final int MAX_NODES = 1024;
    private static final int MAX_DEPTH = 64;
    private static Session active;

    private NativeComposeTextOverlay() {}

    public static boolean show(View view, InputConnection connection, EditorInfo info) {
        if (!NativeUi.enabled()) return false;
        if (active != null && active.view == view) return true;
        if (active != null) active.close();
        NativeTextOverlay.closeActive();
        if (view == null || view instanceof android.widget.EditText || !view.isEnabled()
                || !view.onCheckIsTextEditor() || connection == null || info == null) return false;

        Session session = new Session(view, connection, info);
        if (!session.refreshTarget()) {
            session.logFallback("focused editor semantics unavailable");
            return false;
        }
        if (!session.refreshState()) {
            session.logFallback("full extracted text unavailable");
            return false;
        }
        if (!InputMethods.claimNativeEditor(view)) {
            session.logFallback("native input ownership unavailable");
            return false;
        }
        active = session;
        session.updateModel();
        if (session.model == null) {
            session.close();
            return false;
        }
        session.request = UiActions.open(session.model, session.listener,
                UiActions.ownerOf(view.getContext()), session::close);
        if (session.request == 0) {
            session.close();
            return false;
        }
        session.lastSentModel = session.model;
        view.getViewTreeObserver().addOnPreDrawListener(session);
        view.addOnAttachStateChangeListener(session);
        view.invalidate();
        android.util.Log.i("NativeText", "ACL native-ime: Compose text overlay opened");
        return true;
    }

    public static Rect clipRectFor(View view) {
        if (active == null || active.view != view || active.request == 0 || active.bounds == null) return null;
        int[] location = new int[2];
        view.getLocationOnScreen(location);
        Rect clip = new Rect(active.bounds);
        clip.offset(-location[0] + view.getScrollX(), -location[1] + view.getScrollY());
        return clip;
    }

    public static void focusChanged(View oldView, View newView) {
        if (active != null && active.view == oldView && oldView != newView) active.close();
    }

    public static void refresh(View view) {
        if (active != null && active.view == view) active.update();
    }

    public static void restart(View view, InputConnection connection, EditorInfo info) {
        if (active == null || active.view != view) return;
        if (connection == null || info == null) {
            active.fail("input connection restarted unsupported");
            return;
        }
        active.connection = connection;
        active.info = info;
        active.hasSelectionReport = false;
        active.hasCompositionReport = false;
        active.selectionStart = active.selectionEnd = -1;
        active.composingStart = active.composingEnd = -1;
        active.stateDirty = true;
        active.update();
    }

    public static void selectionChanged(View view, int start, int end, int composingStart, int composingEnd) {
        if (active == null || active.view != view) return;
        active.selectionStart = start;
        active.selectionEnd = end;
        active.composingStart = composingStart;
        active.composingEnd = composingEnd;
        active.hasSelectionReport = start >= 0 && end >= 0;
        active.hasCompositionReport = true;
        active.stateDirty = true;
        if (!active.applying) active.update();
    }

    public static void extractedTextChanged(View view, ExtractedText text) {
        if (active == null || active.view != view) return;
        active.hasSelectionReport = false;
        active.hasCompositionReport = false;
        active.stateDirty = true;
        if (!active.applying) active.update();
    }

    public static void closeActive() {
        if (active != null) active.close();
    }

    private static final class Target {
        final AccessibilityNodeInfo info;
        final Rect bounds;

        Target(AccessibilityNodeInfo info, Rect bounds) {
            this.info = info;
            this.bounds = bounds;
        }
    }

    private static final class NodeRef {
        final int id, depth;
        final AccessibilityNodeInfo info;

        NodeRef(int id, int depth, AccessibilityNodeInfo info) {
            this.id = id;
            this.depth = depth;
            this.info = info;
        }
    }

    private static final class Session implements ViewTreeObserver.OnPreDrawListener,
            View.OnAttachStateChangeListener {
        final View view;
        final ExtractedTextRequest extractedRequest = new ExtractedTextRequest();
        final UiActions.TextListener listener = new UiActions.TextListener() {
            @Override public void onText(String payload) {
                if (active != Session.this) return;
                try {
                    apply(payload);
                    update();
                } catch (IllegalArgumentException | IllegalStateException failure) {
                    android.util.Log.w("NativeText", "ACL native-ime: Compose editor action failed", failure);
                    close();
                }
            }

            @Override public void onAction(int action, int value) {
                if (action == UiActions.DISMISS || action == UiActions.BACK || action == UiActions.FAILED)
                    close();
            }
        };
        InputConnection connection;
        EditorInfo info;
        Target target;
        Rect bounds;
        NativeTextSession.State state;
        String model, editorContent;
        String result = "ok";
        int request, revision = 1, acknowledged;
        int selectionStart = -1, selectionEnd = -1, composingStart = -1, composingEnd = -1;
        boolean hasSelectionReport, hasCompositionReport, stateDirty, applying, closing;
        boolean multilineKnown, multiline;
        String lastFallback;

        Session(View view, InputConnection connection, EditorInfo info) {
            this.view = view;
            this.connection = connection;
            this.info = info;
            extractedRequest.token = 1;
        }

        boolean refreshTarget() {
            Target next = findTarget(view);
            if (next == null || !next.info.isEnabled() || next.bounds.isEmpty() || !simpleTransform(view))
                return false;
            boolean nextMultiline = isMultiline(next);
            if ((multilineKnown && multiline != nextMultiline)
                    || (nextMultiline && (next.info.isPassword() || isPassword(info.inputType)))) return false;
            Rect visible = new Rect();
            if (!view.getGlobalVisibleRect(visible) || !visible.contains(next.bounds)) return false;
            multiline = nextMultiline;
            multilineKnown = true;
            target = next;
            return true;
        }

        private boolean isMultiline(Target candidate) {
            return candidate.info.isMultiLine()
                    || (info.inputType & android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE) != 0;
        }

        boolean refreshState() {
            NativeTextSession.State next = readState();
            if (next == null) return false;
            state = next;
            stateDirty = false;
            return true;
        }

        private NativeTextSession.State readState() {
            ExtractedText extracted;
            try {
                extracted = connection.getExtractedText(extractedRequest,
                        InputConnection.GET_EXTRACTED_TEXT_MONITOR);
            } catch (RuntimeException failure) {
                fail("extracted text unavailable");
                return null;
            }
            if (extracted == null || extracted.text == null || extracted.startOffset != 0
                    || extracted.partialStartOffset >= 0 || extracted.partialEndOffset >= 0
                    || extracted.text.length() > NativeTextSession.MAX_LENGTH) return null;
            String text = extracted.text.toString();
            int start = hasSelectionReport ? selectionStart : extracted.selectionStart;
            int end = hasSelectionReport ? selectionEnd : extracted.selectionEnd;
            int cs = hasCompositionReport ? composingStart
                    : extracted.text instanceof Spannable ? BaseInputConnection.getComposingSpanStart((Spannable) extracted.text) : -1;
            int ce = hasCompositionReport ? composingEnd
                    : extracted.text instanceof Spannable ? BaseInputConnection.getComposingSpanEnd((Spannable) extracted.text) : -1;
            if (start < 0 || end < 0 || start > text.length() || end > text.length()
                    || cs < -1 || ce < -1
                    || (cs == -1) != (ce == -1) || cs > ce || ce > text.length()) return null;
            return new NativeTextSession.State(text, start, end, cs, ce);
        }

        void update() {
            if (closing || active != this || request == 0) return;
            try {
                if (!view.isEnabled() || !view.onCheckIsTextEditor() || !refreshTarget()) {
                    fail("focused editor semantics unavailable");
                    return;
                }
                if (stateDirty && !refreshState()) {
                    fail("full extracted text unavailable");
                    return;
                }
                updateModel();
                if (model == null) {
                    fail("editor state unavailable");
                    return;
                }
                String next = model;
                if (!next.equals(lastSentModel)) {
                    if (!UiActions.update(request, next)) {
                        fail("native UI update refused");
                        return;
                    }
                    lastSentModel = next;
                }
            } catch (RuntimeException failure) {
                android.util.Log.w("NativeText", "ACL native-ime: Compose overlay update failed", failure);
                close();
            }
        }

        private String lastSentModel;

        void updateModel() {
            if (target == null || state == null) return;
            try {
                JSONObject editor = state.json()
                        .put("inputType", info.inputType)
                        .put("imeOptions", info.imeOptions)
                        .put("hint", string(target.info.getHintText(), info.hintText))
                        .put("error", value(target.info.getError()))
                        .put("enabled", target.info.isEnabled())
                        .put("multiline", isMultiline(target))
                        .put("password", target.info.isPassword() || isPassword(info.inputType))
                        .put("keyboardVisible", InputMethods.nativeKeyboardVisible(view));
                String content = editor.toString();
                if (editorContent != null && !editorContent.equals(content)) {
                    if (revision == Integer.MAX_VALUE) throw new IllegalStateException("Native text revisions exhausted");
                    ++revision;
                }
                editorContent = content;
                editor.put("revision", revision).put("ack", acknowledged).put("result", result);

                Rect location = target.bounds;
                JSONObject anchor = new JSONObject()
                        .put("x", location.left).put("y", location.top)
                        .put("width", location.width()).put("height", location.height())
                        .put("screenWidth", Native.screenWidth()).put("screenHeight", Native.screenHeight())
                        .put("paddingLeft", 0).put("paddingRight", 0).put("textSize", 0);
                String next = new JSONObject().put("kind", "textEditor")
                        .put("editor", editor).put("anchor", anchor).toString();
                Rect nextBounds = new Rect(target.bounds);
                if (!nextBounds.equals(bounds)) {
                    bounds = nextBounds;
                    view.invalidate();
                }
                model = next;
            } catch (JSONException failure) {
                throw new IllegalStateException("Cannot serialize Compose editor state", failure);
            }
        }

        void apply(String payload) {
            try {
                JSONObject command = new JSONObject(payload);
                int sequence = integer(command, "seq");
                if (sequence <= 0) throw new IllegalArgumentException("Invalid native text sequence");
                if (sequence <= acknowledged) return;
                if (sequence != acknowledged + 1) throw new IllegalArgumentException("Out-of-order native text action");
                if (!view.isEnabled() || !refreshTarget() || !refreshState())
                    throw new IllegalStateException("Compose editor is no longer supported");
                int baseRevision = integer(command, "revision");
                if (baseRevision <= 0 || baseRevision > revision)
                    throw new IllegalArgumentException("Invalid native text revision");
                if ("action".equals(command.getString("kind"))) {
                    connection.finishComposingText();
                    int action = info.actionId != 0 ? info.actionId : info.imeOptions & EditorInfo.IME_MASK_ACTION;
                    if (!connection.performEditorAction(action == EditorInfo.IME_ACTION_UNSPECIFIED
                            ? EditorInfo.IME_ACTION_DONE : action))
                        throw new IllegalStateException("Compose editor refused IME action");
                } else if ("edit".equals(command.getString("kind"))) {
                    applyEdit(command);
                } else throw new IllegalArgumentException("Unknown native text action");
                acknowledged = sequence;
                stateDirty = true;
                if (!refreshState()) throw new IllegalStateException("Compose editor state was not acknowledged");
                updateModel();
                android.util.Log.i("NativeText", "ACL native-ime: Compose text acknowledged");
            } catch (JSONException failure) {
                throw new IllegalArgumentException("Malformed native text action", failure);
            }
        }

        private void applyEdit(JSONObject command) throws JSONException {
            NativeTextSession.State base = NativeTextSession.State.read(command.getJSONObject("base"));
            NativeTextSession.State proposed = NativeTextSession.State.read(command.getJSONObject("state"));
            NativeTextSession.State current = state;
            NativeTextSession.State merged = NativeTextSession.merge(base, proposed, current);
            if (merged.text.length() > NativeTextSession.MAX_LENGTH)
                throw new IllegalArgumentException("Reconciled native text exceeds protocol limits");
            NativeTextSession.Change delta = new NativeTextSession.Change(current.text, merged.text);
            boolean composingApplied = false;
            applying = true;
            hasSelectionReport = false;
            hasCompositionReport = false;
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
                        throw new IllegalStateException("Compose editor refused replacement range");
                    if (!(composing ? connection.setComposingText(replacement, 1)
                            : connection.commitText(replacement, 1)))
                        throw new IllegalStateException("Compose editor refused text");
                    composingApplied = composing;
                    stateDirty = true;
                    if (!refreshState()) throw new IllegalStateException("Compose editor text is unavailable");
                    NativeTextSession.Alignment filtered = new NativeTextSession.Alignment(merged.text, state.text);
                    int defaultCursor = filtered.map(start + replacement.length(), true);
                    if (state.start == defaultCursor && state.end == defaultCursor
                            && !connection.setSelection(filtered.map(merged.start, merged.start >= merged.end),
                                    filtered.map(merged.end, merged.end >= merged.start)))
                        throw new IllegalStateException("Compose editor refused selection");
                } else if (base.start != proposed.start || base.end != proposed.end) {
                    if (!connection.setSelection(merged.start, merged.end))
                        throw new IllegalStateException("Compose editor refused selection");
                    stateDirty = true;
                }

                if (!composingApplied && merged.composingStart >= 0) {
                    stateDirty = true;
                    if (!refreshState()) throw new IllegalStateException("Compose editor text is unavailable");
                    NativeTextSession.Alignment aligned = new NativeTextSession.Alignment(merged.text, state.text);
                    int start = aligned.map(merged.composingStart, false);
                    int end = aligned.map(merged.composingEnd, true);
                    if (end <= start) connection.finishComposingText();
                    else if (!connection.setComposingRegion(start, end))
                        throw new IllegalStateException("Compose editor refused composing range");
                } else if (!composingApplied) connection.finishComposingText();
                result = base.text.equals(current.text) ? "ok" : "rebased";
                if ("rebased".equals(result))
                    android.util.Log.i("NativeText", "ACL native-ime: Compose concurrent edit rebased");
            } finally {
                connection.endBatchEdit();
                applying = false;
            }
        }

        @Override public boolean onPreDraw() {
            update();
            return true;
        }

        @Override public void onViewAttachedToWindow(View view) {}

        @Override public void onViewDetachedFromWindow(View view) {
            close();
        }

        void fail(String reason) {
            logFallback(reason);
            close();
        }

        void logFallback(String reason) {
            if (reason != null && !reason.equals(lastFallback)) {
                lastFallback = reason;
                android.util.Log.i("NativeText", "ACL native-ime: Compose overlay fallback: " + reason);
            }
        }

        void close() {
            if (closing) return;
            closing = true;
            if (active == this) active = null;
            ViewTreeObserver observer = view.getViewTreeObserver();
            if (observer.isAlive()) observer.removeOnPreDrawListener(this);
            view.removeOnAttachStateChangeListener(this);
            int id = request;
            request = 0;
            view.invalidate();
            if (id != 0) {
                UiActions.close(id);
                android.util.Log.i("NativeText", "ACL native-ime: Compose text overlay closed");
            }
            InputMethods.releaseNativeEditor(view);
        }

        private static int integer(JSONObject value, String name) throws JSONException {
            Object raw = value.get(name);
            if (!(raw instanceof Number)) throw new IllegalArgumentException("Invalid native text integer");
            double number = ((Number) raw).doubleValue();
            if (number < Integer.MIN_VALUE || number > Integer.MAX_VALUE || number != Math.floor(number))
                throw new IllegalArgumentException("Invalid native text integer");
            return ((Number) raw).intValue();
        }
    }

    private static Target findTarget(View view) {
        AccessibilityNodeProvider provider = view.getAccessibilityNodeProvider();
        if (provider == null) return null;
        AccessibilityNodeInfo root = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID);
        if (root == null) return null;
        ArrayDeque<NodeRef> pending = new ArrayDeque<>();
        Set<Integer> visited = new HashSet<>();
        pending.add(new NodeRef(AccessibilityNodeProvider.HOST_VIEW_ID, 0, root));
        AccessibilityNodeInfo target = null;
        while (!pending.isEmpty()) {
            NodeRef next = pending.removeFirst();
            AccessibilityNodeInfo info = next.info;
            if (info == null || !info.isVisibleToUser()) continue;
            long source = info.getSourceNodeId();
            if (AccessibilityNodeInfo.getAccessibilityViewId(source) != view.getAccessibilityViewId()
                    || AccessibilityNodeInfo.getVirtualDescendantId(source) != next.id
                    || next.depth > MAX_DEPTH || !visited.add(next.id) || visited.size() > MAX_NODES) return null;
            if (info.isEditable() && info.isFocused()) {
                if (target != null) return null;
                target = info;
            }
            for (int i = 0; i < info.getChildCount(); ++i) {
                long childId = info.getChildId(i);
                if (AccessibilityNodeInfo.getAccessibilityViewId(childId) != view.getAccessibilityViewId()) return null;
                pending.addLast(new NodeRef(AccessibilityNodeInfo.getVirtualDescendantId(childId),
                        next.depth + 1, info.getChild(i)));
                if (pending.size() > MAX_NODES) return null;
            }
        }
        if (target == null || !target.isEnabled()) return null;
        Rect bounds = target.getBoundsInScreen();
        return bounds == null || bounds.isEmpty() ? null : new Target(target, bounds);
    }

    private static boolean simpleTransform(View view) {
        for (View current = view; current != null;) {
            if (!current.hasIdentityMatrix()) return false;
            ViewParent parent = current.getParent();
            current = parent instanceof View ? (View) parent : null;
        }
        return true;
    }

    private static String string(CharSequence first, CharSequence fallback) {
        CharSequence value = first != null ? first : fallback;
        return value == null ? "" : value.toString();
    }

    private static String value(CharSequence value) {
        return value == null ? "" : value.toString();
    }

    private static boolean isPassword(int type) {
        int cls = type & android.text.InputType.TYPE_MASK_CLASS;
        int variation = type & android.text.InputType.TYPE_MASK_VARIATION;
        return cls == android.text.InputType.TYPE_CLASS_TEXT
                ? variation == 0x80 || variation == 0x90 || variation == 0xE0
                : cls == android.text.InputType.TYPE_CLASS_NUMBER && variation == 0x10;
    }
}
