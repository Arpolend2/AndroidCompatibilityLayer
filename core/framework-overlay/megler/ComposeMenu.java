package megler;

import android.graphics.Canvas;
import android.graphics.Point;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.BooleanSupplier;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/*
 * A Jetpack Compose popup that is a menu -- a DropdownMenu, an overflow menu, a menu opened at a long press -- shown as
 * Aurora's popup menu (qml/AndroidNativeUi.qml) instead. Its window stays, laid out and composed but neither drawn nor
 * touched (ViewRoot.nativeMenu); its rows are read from the Compose semantics and chosen through them, and the menu is
 * dismissed through the popup itself (Back, then a touch outside it), so the app's state follows as on Android. The menu
 * opens at the touch that asked for it (HeldTouch), else at the popup's corner. Only supported labelled actions are
 * serialized only when all visible interactive content can be represented.
 */
public final class ComposeMenu {
    /** Keeps the popup's window off the screen and out of touch while the native menu stands for it. */
    public interface Hide { void set(boolean hidden); }

    private static final int MAX_NODES = 1024;
    private static final int MAX_ITEMS = 256;
    private static final int OPEN_STABLE_FRAMES = 2;
    private static final int MAX_OPEN_DELAY_FRAMES = 6;
    private static final int MAX_ENVELOPE_BYTES = 60 * 1024;
    private static final long OPEN_SAMPLE_DELAY_MS = 32;
    private static final long TOUCH_MS = 500;
    private static final long REOPEN_MS = 400;
    private static final long MODEL_UPDATE_INTERVAL_MS = 50;
    private static final long NATIVE_MODEL_UPDATE_INTERVAL_MS = 100;
    /* A canvas without a bitmap: drawing into it does nothing, but a hidden Compose window still lays out what changed. */
    private static Canvas sNoDraw;

    private static final class Node {
        final int id;
        final AccessibilityNodeInfo info;
        final Node parent;
        final int depth;
        final List<Node> children = new ArrayList<>();

        Node(int id, AccessibilityNodeInfo info, Node parent) {
            this.id = id;
            this.info = info;
            this.parent = parent;
            this.depth = parent == null ? 0 : parent.depth + 1;
        }

        boolean clickable() {
            return info.isClickable() || (info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0;
        }

        boolean checkable() { return info.isCheckable() || info.isSelected(); }

        boolean checked() {
            return info.isSelected() || info.isChecked()
                    || info.getChecked() == AccessibilityNodeInfo.CHECKED_STATE_TRUE;
        }

        /* A selected `selectable` row: Compose takes its click action away, though choosing it still calls the app. */
        boolean selectedChoice() { return info.isCheckable() && checked() && !info.isClickable(); }

        String className() {
            CharSequence value = info.getClassName();
            return value == null ? "" : value.toString();
        }
    }

    private static final class Item {
        final Node row;
        final AccessibilityNodeProvider provider;
        final String title;
        final boolean enabled, checkable, checked, radio;
        final int scrollAction;

        Item(Node row, AccessibilityNodeProvider provider, String title, boolean enabled,
                boolean checkable, boolean checked, boolean radio) {
            this(row, provider, title, enabled, checkable, checked, radio, 0);
        }

        Item(Node row, AccessibilityNodeProvider provider, int scrollAction) {
            this(row, provider, "", true, false, false, false, scrollAction);
        }

        private Item(Node row, AccessibilityNodeProvider provider, String title, boolean enabled,
                boolean checkable, boolean checked, boolean radio, int scrollAction) {
            this.row = row;
            this.provider = provider;
            this.title = title;
            this.enabled = enabled;
            this.checkable = checkable;
            this.checked = checked;
            this.radio = radio;
            this.scrollAction = scrollAction;
        }
    }

    private static final class Scroll {
        final Node node;
        final AccessibilityNodeProvider provider;
        final int actions;
        final int rowCount;

        Scroll(Node node, AccessibilityNodeProvider provider, int actions, int rowCount) {
            this.node = node;
            this.provider = provider;
            this.actions = actions;
            this.rowCount = rowCount;
        }
    }

    private static final class Content {
        final List<Item> items = new ArrayList<>();
        Scroll scroll;
        String title = "";
        boolean filteredUnsupported;
        int nodes, panes, containers, rejectedRows, potentialRows;
    }

    private final View window;
    private final WindowManager.LayoutParams lp;
    private final Hide hide;
    private final BooleanSupplier stopped;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Point point;
    private final Runnable throttledUpdate = () -> {
        updatePosted = false;
        update();
    };
    private final ViewTreeObserver.OnPreDrawListener preDraw = () -> {
        requestUpdate();
        return true;
    };
    private final Runnable reopen = () -> {
        dismissing = false;
        update();
    };
    private final Runnable settleOpen = () -> {
        openSettlePosted = false;
        update();
    };
    private ViewTreeObserver observer;
    private View host;
    private AccessibilityNodeProvider provider;
    private JSONObject anchor;
    private String model;
    private String openingModel;
    private String rejected;
    private String lastFallback;
    private String lastReadSummary;
    private int request;
    private int revision;
    private int openFrames;
    private int stableOpenFrames;
    private long scrollPendingUntil;
    private boolean hidden, closed, dismissing, hostSeen, openSettlePosted, menuCandidateSeen;
    private boolean androidSuppressedLogged;
    private boolean waitingLogged;
    private boolean updatePosted;
    private boolean updateSoon;
    private boolean throttleLogged;
    private long lastUpdateMs;

    /** Whether an application popup window may be a Compose menu whose content wraps its rows. */
    public static boolean candidate(WindowManager.LayoutParams lp) {
        return NativeUi.enabled() && lp != null && lp.type >= WindowManager.LayoutParams.FIRST_SUB_WINDOW
                && lp.type <= WindowManager.LayoutParams.LAST_SUB_WINDOW
                && (lp.flags & WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE) == 0;
    }

    /** Watches a window just attached (ViewRoot.add); `stopped`: while its activity is stopped the window is not looked at. */
    public ComposeMenu(View window, WindowManager.LayoutParams lp, Hide hide, BooleanSupplier stopped) {
        this.window = window;
        this.lp = lp;
        this.hide = hide;
        this.stopped = stopped;
        point = HeldTouch.takeRecent(TOUCH_MS);
        observer = window.getViewTreeObserver();
        observer.addOnPreDrawListener(preDraw);
    }

    /** The window was removed: the native menu goes with it. */
    public void close() {
        if (closed) return;
        closed = true;
        handler.removeCallbacks(reopen);
        handler.removeCallbacks(throttledUpdate);
        updatePosted = false;
        resetOpening();
        stopTracking();
        int id = request;
        request = 0;
        if (id != 0) UiActions.close(id);
    }

    private void update() {
        if (closed || observer == null || dismissing || stopped.getAsBoolean()) return;
        if (updatePosted) {
            handler.removeCallbacks(throttledUpdate);
            updatePosted = false;
        }
        lastUpdateMs = SystemClock.uptimeMillis();
        updateSoon = false;
        try {
            if (hidden) redraw();
            rejected = null;
            Content content = read();
            if (rejected != null) {
                keepAndroid(rejected);
                return;
            }
            if (menuCandidateSeen) {
                setHidden(true);
                if (!androidSuppressedLogged) {
                    androidSuppressedLogged = true;
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: Android Compose menu hidden while native model settles");
                }
            }
            if (content == null) {
                closeRequest();
                if (!menuCandidateSeen) setHidden(false);
                if (hostSeen && !waitingLogged) {
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: compose menu waiting for actions");
                    waitingLogged = true;
                }
                return;
            }
            waitingLogged = false;
            String payload = serialize(content, request == 0 ? 1 : revision);
            if (payload == null) {
                keepAndroid(rejected);
                return;
            }
            if (request == 0) {
                openFrames++;
                if (payload.equals(openingModel)) {
                    stableOpenFrames++;
                } else {
                    openingModel = payload;
                    stableOpenFrames = 1;
                }
                if (stableOpenFrames < OPEN_STABLE_FRAMES && openFrames < MAX_OPEN_DELAY_FRAMES) {
                    if (!openSettlePosted)
                        openSettlePosted = handler.postDelayed(settleOpen, OPEN_SAMPLE_DELAY_MS);
                    return;
                }
                resetOpening();
                open(payload, content.items.size());
                return;
            }
            if (payload.equals(model)) return;
            scrollPendingUntil = 0;
            if (revision == 0x7fff) {
                keepAndroid("complex content");
                return;
            }
            payload = serialize(content, revision + 1);
            if (payload == null) {
                keepAndroid(rejected);
                return;
            }
            if (!UiActions.update(request, payload)) {
                keepAndroid("native menu update refused");
                return;
            }
            revision++;
            model = payload;
        } catch (RuntimeException failure) {
            android.util.Log.w("AuroraStyle", "ACL aurora-style: compose menu kept Android: failure", failure);
            keepAndroid(null);
        }
    }

    private void requestUpdate() {
        if (closed || observer == null || dismissing || stopped.getAsBoolean()) return;
        long interval = hidden && request != 0 && !updateSoon
                ? NATIVE_MODEL_UPDATE_INTERVAL_MS : MODEL_UPDATE_INTERVAL_MS;
        long delay = interval - (SystemClock.uptimeMillis() - lastUpdateMs);
        /* While Android is visible, check before every frame; after handoff, poll the model at 10 Hz. */
        if (delay <= 0 || !hidden || updateSoon) {
            update();
            return;
        }
        if (!updatePosted) {
            updatePosted = handler.postDelayed(throttledUpdate, delay);
            if (updatePosted && !throttleLogged) {
                throttleLogged = true;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose menu model refresh capped at 10 Hz");
            }
        }
    }

    private void updateAfterAction() {
        updateSoon = true;
        window.invalidate();
    }

    private void open(String payload, int rowCount) {
        request = UiActions.open(payload, this::onAction, UiActions.ownerOf(window.getContext()), this::onOwnerStopped);
        if (request == 0) {
            keepAndroid("native menu unavailable");
            return;
        }
        revision = 1;
        scrollPendingUntil = 0;
        model = payload;
        resetOpening();
        setHidden(true);
        android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose menu requested rows=" + rowCount
                + " request=" + request);
        if (point != null)
            android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose menu anchored at touch point");
    }

    private void onAction(int action, int value) {
        if (request == 0 || closed) return;
        if (action == UiActions.SELECT) {
            if ((value >>> 16) != revision) return;
            int index = value & 0xffff;
            if (hidden) redraw();
            rejected = null;
            Content content = read();
            if (rejected != null) {
                keepAndroid(rejected);
                return;
            }
            String payload = content == null ? null : serialize(content, revision);
            if (payload == null || !payload.equals(model) || index >= content.items.size()) {
                update();
                return;
            }
            Item item = content.items.get(index);
            if (item.scrollAction != 0) {
                long now = SystemClock.uptimeMillis();
                if (now < scrollPendingUntil) return;
                if (item.provider.performAction(item.row.id, item.scrollAction, null)) {
                    scrollPendingUntil = now + 250;
                    updateAfterAction();
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: compose menu scroll requested");
                } else {
                    android.util.Log.w("AuroraStyle", "ACL aurora-style: compose menu scroll refused");
                    keepAndroid("scroll action refused");
                }
                return;
            }
            /* The app answers as to a tap on the row: a menu that closes removes its window (close), one that stays is
               read again at the next frame (update). */
            if (item.enabled && item.provider.performAction(item.row.id, AccessibilityNodeInfo.ACTION_CLICK, null))
                updateAfterAction();
        } else if (action == UiActions.BACK || action == UiActions.DISMISS) {
            closeRequest();
            dismissing = true;
            if (!dismissWindow()) {
                keepAndroid("dismiss not handled");
                return;
            }
            /* A popup that stays (its app ignored the request) is shown again, as Android would keep it on the screen. */
            if (!closed) handler.postDelayed(reopen, REOPEN_MS);
        } else if (action == UiActions.FAILED) {
            keepAndroid("native menu unavailable");
        }
    }

    /* Its activity stopped: the native menu goes, the window stays hidden, and the menu comes again when it is back. */
    private void onOwnerStopped() { closeRequest(); }

    /* As Android dismisses a focusable popup: the Back key, else a touch outside it. */
    private boolean dismissWindow() {
        long now = SystemClock.uptimeMillis();
        boolean down = key(new KeyEvent(now, now, KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_BACK, 0));
        boolean up = key(new KeyEvent(now, now, KeyEvent.ACTION_UP, KeyEvent.KEYCODE_BACK, 0));
        if (down || up || closed) return true;
        MotionEvent outside = MotionEvent.obtain(now, now, MotionEvent.ACTION_OUTSIDE, -1, -1, 0);
        try {
            return window.dispatchTouchEvent(outside) || closed;
        } finally {
            outside.recycle();
        }
    }

    private boolean key(KeyEvent e) {
        return window.dispatchKeyEventPreIme(e) || window.dispatchKeyEvent(e);
    }

    private void redraw() {
        try {
            if (sNoDraw == null) sNoDraw = new Canvas();
            window.draw(sNoDraw);
        } catch (RuntimeException | LinkageError failure) {
            android.util.Log.w("AuroraStyle", "Hidden Compose menu could not lay out", failure);
        }
    }

    private void closeRequest() {
        int id = request;
        request = 0;
        resetOpening();
        if (id != 0) UiActions.close(id);
    }

    private void resetOpening() {
        handler.removeCallbacks(settleOpen);
        openSettlePosted = false;
        openingModel = null;
        openFrames = 0;
        stableOpenFrames = 0;
    }

    private void keepAndroid(String reason) {
        if (reason != null && !reason.equals(lastFallback)) {
            lastFallback = reason;
            android.util.Log.i("AuroraStyle", "ACL aurora-style: compose menu kept Android: " + reason);
        }
        handler.removeCallbacks(reopen);
        dismissing = false;
        stopTracking();
        setHidden(false);
        closeRequest();
    }

    private void stopTracking() {
        handler.removeCallbacks(throttledUpdate);
        updatePosted = false;
        if (observer != null) observer.removeOnPreDrawListener(preDraw);
        observer = null;
    }

    private void setHidden(boolean value) {
        if (hidden == value) return;
        hidden = value;
        hide.set(value);
    }

    // ---- what the popup shows

    private Content read() {
        menuCandidateSeen = false;
        List<View> hosts = new ArrayList<>();
        findHosts(window, hosts);
        if (hosts.isEmpty()) {
            /* Not Compose (an Android popup): nothing to do. */
            hostSeen = false;
            return null;
        }
        hostSeen = true;
        Content combined = new Content();
        boolean menuFound = false;
        boolean hasPane = false;
        List<Content> contents = new ArrayList<>();
        for (View candidate : hosts) {
            host = candidate;
            provider = host.getAccessibilityNodeProvider();
            if (provider == null) continue;
            AccessibilityNodeInfo root = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID);
            if (root == null || root.getChildCount() == 0) continue;
            Map<Integer, Node> nodes = new HashMap<>();
            List<Node> flat = new ArrayList<>();
            Node tree = readNode(AccessibilityNodeProvider.HOST_VIEW_ID, root, null, nodes, flat, new HashSet<>());
            if (tree == null) continue;
            Content content = classify(flat, provider);
            contents.add(content);
            hasPane |= content.panes != 0;
        }
        for (Content content : contents) {
            if (hasPane && content.panes == 0) continue;
            menuFound = true;
            combined.filteredUnsupported |= content.filteredUnsupported;
            combined.nodes += content.nodes;
            combined.panes += content.panes;
            combined.containers += content.containers;
            combined.rejectedRows += content.rejectedRows;
            combined.potentialRows += content.potentialRows;
            if (content.scroll != null
                    && (combined.scroll == null || content.scroll.rowCount > combined.scroll.rowCount))
                combined.scroll = content.scroll;
            if (combined.title.isEmpty()) combined.title = content.title;
            for (Item item : content.items) {
                if (combined.items.size() == MAX_ITEMS) {
                    combined.filteredUnsupported = true;
                    break;
                }
                combined.items.add(item);
            }
        }
        if (combined.scroll != null) {
            int scrollActions = combined.scroll.actions;
            int controls = Integer.bitCount(scrollActions);
            while (combined.items.size() + controls > MAX_ITEMS) {
                combined.items.remove(combined.items.size() - 1);
                combined.filteredUnsupported = true;
            }
            if ((combined.scroll.actions & AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) != 0
                    && (scrollActions & AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) != 0) {
                combined.items.add(0, new Item(combined.scroll.node, combined.scroll.provider,
                        AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD));
            }
            if ((combined.scroll.actions & AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) != 0
                    && (scrollActions & AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) != 0) {
                combined.items.add(new Item(combined.scroll.node, combined.scroll.provider,
                        AccessibilityNodeInfo.ACTION_SCROLL_FORWARD));
            }
        }
        if (menuFound) {
            String summary = "nodes=" + combined.nodes + " panes=" + combined.panes + " containers="
                    + combined.containers + " rejected=" + combined.rejectedRows + " rows=" + combined.items.size();
            if (!summary.equals(lastReadSummary)) {
                lastReadSummary = summary;
                android.util.Log.i("AuroraStyle", "ACL aurora-style: compose menu model: " + summary);
            }
        }
        if (combined.filteredUnsupported) return reject("unsupported or incomplete content");
        menuCandidateSeen = menuFound && combined.potentialRows != 0;
        return combined.items.isEmpty() ? null : combined;
    }

    private void findHosts(View view, List<View> hosts) {
        if (view == null || view.getVisibility() != View.VISIBLE) return;
        if (view instanceof android.webkit.WebView) return;
        if (view.getAccessibilityNodeProvider() != null) {
            hosts.add(view);
            return;
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++)
                findHosts(group.getChildAt(i), hosts);
        }
    }

    /* Visibility belongs to each accessibility node, not to its structural ancestors. */
    private Node readNode(int id, AccessibilityNodeInfo info, Node parent, Map<Integer, Node> nodes, List<Node> flat,
            Set<Integer> visiting) {
        if (info == null) return rejectNode();
        long source = info.getSourceNodeId();
        if (AccessibilityNodeInfo.getAccessibilityViewId(source) != host.getAccessibilityViewId()
                || AccessibilityNodeInfo.getVirtualDescendantId(source) != id) {
            return rejectNode();
        }
        if (nodes.size() >= MAX_NODES || (parent != null && parent.depth >= 64) || nodes.containsKey(id) || !visiting.add(id)) {
            reject("incomplete semantics");
            return null;
        }
        Node node = new Node(id, info, parent);
        nodes.put(id, node);
        flat.add(node);
        for (int i = 0; i < info.getChildCount(); i++) {
            long childId = info.getChildId(i);
            if (AccessibilityNodeInfo.getAccessibilityViewId(childId) != host.getAccessibilityViewId()) {
                continue;
            }
            Node child = readNode(AccessibilityNodeInfo.getVirtualDescendantId(childId), info.getChild(i), node, nodes,
                    flat, visiting);
            if (child != null) node.children.add(child);
        }
        visiting.remove(id);
        return node;
    }

    private Node rejectNode() {
        reject("incomplete semantics");
        return null;
    }

    private Content classify(List<Node> flat, AccessibilityNodeProvider sourceProvider) {
        Content content = new Content();
        content.nodes = flat.size();
        Set<Node> panes = new HashSet<>();
        for (Node node : flat) {
            CharSequence title = node.info.getPaneTitle();
            if (title != null && title.length() != 0) panes.add(node);
        }
        content.panes = panes.size();
        for (Node pane : panes) {
            if (!pane.info.isVisibleToUser()) return content;
        }
        if (!panes.isEmpty()) {
            List<Node> scoped = new ArrayList<>();
            for (Node node : flat)
                if (panes.contains(node) || insideRow(node, panes)) scoped.add(node);
            flat = scoped;
        }
        /* Modal scrims live outside the pane; anonymous clickable groups are not menu actions. */
        List<Node> rows = new ArrayList<>();
        Set<Node> rowSet = new HashSet<>();
        for (Node node : flat) {
            if (panes.contains(node) || actionContainer(node)) {
                content.containers++;
                continue;
            }
            if (!node.info.isVisibleToUser()) {
                if ((!node.clickable() && !node.checkable()) || node.info.isScrollable() || insideRow(node, rowSet))
                    continue;
                String label = label(node);
                if (!label.isEmpty()) content.potentialRows++;
                continue;
            }
            if (!panes.isEmpty() && (node.info.getActions() & (AccessibilityNodeInfo.ACTION_DISMISS
                    | AccessibilityNodeInfo.ACTION_EXPAND | AccessibilityNodeInfo.ACTION_COLLAPSE)) != 0) continue;
            if ((!node.clickable() && !node.checkable()) || node.info.isScrollable()) continue;
            if (insideRow(node, rowSet)) continue;
            rows.add(node);
            rowSet.add(node);
            if (!label(node).isEmpty()) content.potentialRows++;
        }
        if (rows.isEmpty()) return content;

        Map<Node, Node> state = new HashMap<>();
        Set<Node> unsupported = new HashSet<>();
        boolean contentFiltered = false;
        for (Node node : flat) {
            if (unsupportedFeature(node)) {
                contentFiltered = true;
                break;
            }
        }
        for (Node row : rows) {
            if (containsUnsupported(row)) {
                unsupported.add(row);
                contentFiltered = true;
                continue;
            }
            List<Node> inner = new ArrayList<>();
            collectInteractive(row, inner);
            if (inner.size() > 1 || inner.size() == 1 && !inner.get(0).checkable()) {
                unsupported.add(row);
                contentFiltered = true;
                continue;
            }
            if (row.checkable()) state.put(row, row);
            else if (inner.size() == 1) state.put(row, inner.get(0));
        }

        content.filteredUnsupported = contentFiltered;
        content.rejectedRows = unsupported.size();
        String title = null;
        boolean rowSeen = false;
        for (Node node : flat) {
            if (rowSet.contains(node)) {
                rowSeen = true;
                continue;
            }
            if (insideRow(node, rowSet)) continue;
            if (!node.info.isVisibleToUser()) continue;
            if (rowSeen) continue;
            String text = textOf(node);
            if (text.length() == 0) continue;
            if (title == null) title = text;
        }
        if (title != null) content.title = title;

        /* `selectable` rows show as checkable; a selected one, which lost its click action, says they are a single choice. */
        boolean single = false;
        for (Node row : rows) {
            if (unsupported.contains(row)) continue;
            Node s = state.get(row);
            if (s != null && s == row && row.selectedChoice() && !isToggle(row)) single = true;
        }
        for (Node row : rows) {
            if (unsupported.contains(row)) continue;
            if (content.items.size() == MAX_ITEMS) {
                content.filteredUnsupported = true;
                continue;
            }
            String label = label(row);
            if (label.length() == 0) {
                content.filteredUnsupported = true;
                content.rejectedRows++;
                continue;
            }
            Node s = state.get(row);
            boolean click = (row.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0;
            boolean enabled = row.info.isEnabled() && (click || row.selectedChoice());
            boolean radio = s != null && (isClass(s, "android.widget.RadioButton")
                    || s.info.isSelected() && !s.info.isCheckable() || single && !isToggle(s));
            content.items.add(new Item(row, sourceProvider, label, enabled, s != null, s != null && s.checked(), radio));
        }
        content.scroll = findScroll(content.items, sourceProvider);
        return content;
    }

    private static boolean actionContainer(Node node) {
        if (!node.clickable() || node.checkable() || unsupportedFeature(node)
                || !isClass(node, "android.view.View") && !isClass(node, "android.view.ViewGroup")
                || hasOwnLabel(node)) return false;
        List<Node> actions = new ArrayList<>();
        collectInteractive(node, actions);
        for (Node action : actions) if (action.clickable() && !action.checkable()) return true;
        return false;
    }

    private static boolean hasOwnLabel(Node node) {
        if (node.info.isVisibleToUser() && !textOf(node).isEmpty()) return true;
        for (Node child : node.children) {
            if (!child.clickable() && !child.checkable() && hasOwnLabel(child)) return true;
        }
        return false;
    }

    private static Scroll findScroll(List<Item> items, AccessibilityNodeProvider sourceProvider) {
        Map<Node, Integer> rowCounts = new HashMap<>();
        for (Item item : items) {
            for (Node node = item.row; node != null; node = node.parent) {
                if (!node.info.isEnabled() || !node.info.isScrollable()) continue;
                int actions = node.info.getActions() & (AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD
                        | AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
                if (actions != 0) rowCounts.put(node, rowCounts.getOrDefault(node, 0) + 1);
            }
        }
        Node best = null;
        int bestActions = 0;
        int bestRows = 0;
        for (Map.Entry<Node, Integer> candidate : rowCounts.entrySet()) {
            Node node = candidate.getKey();
            int rowCount = candidate.getValue();
            int actions = node.info.getActions() & (AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD
                    | AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
            if (rowCount > bestRows || rowCount > 0 && rowCount == bestRows
                    && (best == null || node.depth > best.depth)) {
                best = node;
                bestActions = actions;
                bestRows = rowCount;
            }
        }
        return best == null ? null : new Scroll(best, sourceProvider, bestActions, bestRows);
    }

    private static boolean unsupportedFeature(Node node) {
        AccessibilityNodeInfo info = node.info;
        if (!info.isVisibleToUser()) return false;
        if (info.isEditable() || isClass(node, "android.widget.SeekBar") || info.getRangeInfo() != null
                || isClass(node, "android.widget.ProgressBar") || info.isLongClickable() && !node.clickable()) return true;
        CharSequence text = info.getText();
        return text instanceof android.text.Spanned && ((android.text.Spanned) text).getSpans(0, text.length(),
                android.text.style.ClickableSpan.class).length != 0;
    }

    private static boolean containsUnsupported(Node node) {
        if (unsupportedFeature(node)) return true;
        for (Node child : node.children) if (containsUnsupported(child)) return true;
        return false;
    }

    private static boolean isToggle(Node node) {
        return isClass(node, "android.widget.CheckBox") || isClass(node, "android.widget.Switch");
    }

    private static boolean insideRow(Node node, Set<Node> rows) {
        for (Node parent = node.parent; parent != null; parent = parent.parent)
            if (rows.contains(parent)) return true;
        return false;
    }

    private static void collectInteractive(Node node, List<Node> out) {
        for (Node child : node.children) {
            if (child.info.isVisibleToUser() && (child.clickable() || child.checkable())) out.add(child);
            collectInteractive(child, out);
        }
    }

    private static boolean isClass(Node node, String name) { return name.equals(node.className()); }

    /* The row's own text, else its texts below it; descriptions (an icon's) only where there is no text. */
    private static String label(Node row) {
        List<String> texts = new ArrayList<>();
        collect(row, texts, false);
        if (texts.isEmpty()) collect(row, texts, true);
        StringBuilder label = new StringBuilder();
        for (String text : texts) {
            if (label.length() != 0) label.append(' ');
            label.append(text);
        }
        return label.toString();
    }

    private static void collect(Node node, List<String> texts, boolean descriptions) {
        CharSequence value = descriptions ? node.info.getContentDescription() : node.info.getText();
        if (node.info.isVisibleToUser() && value != null && value.length() != 0 && !texts.contains(value.toString()))
            texts.add(value.toString());
        for (Node child : node.children) collect(child, texts, descriptions);
    }

    private static String textOf(Node node) {
        CharSequence value = node.info.getText();
        if (value == null || value.length() == 0) value = node.info.getContentDescription();
        return value == null ? "" : value.toString();
    }

    private String serialize(Content content, int revision) {
        try {
            JSONObject at = anchor();
            int itemCount = content.items.size();
            if (itemCount == 0) {
                reject("no actions fit native menu");
                return null;
            }
            JSONObject result = new JSONObject();
            result.put("kind", "menu");
            result.put("nested", false);
            result.put("revision", revision);
            result.put("title", content.title);
            JSONArray rows = new JSONArray();
            for (int i = 0; i < itemCount; i++) {
                Item item = content.items.get(i);
                JSONObject row = new JSONObject();
                row.put("title", item.title);
                row.put("enabled", item.enabled);
                row.put("checkable", item.checkable);
                row.put("checked", item.checked);
                row.put("radio", item.radio);
                row.put("submenu", false);
                row.put("scrollDirection", item.scrollAction == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD ? -1
                        : item.scrollAction == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD ? 1 : 0);
                rows.put(row);
            }
            result.put("items", rows);
            if (at != null) result.put("anchor", at);
            String payload = result.toString();
            String envelope = new JSONObject().put("payload", payload).toString();
            if (envelope.getBytes(java.nio.charset.StandardCharsets.UTF_8).length <= MAX_ENVELOPE_BYTES)
                return payload;
            reject("menu exceeds native message limit");
            return null;
        } catch (JSONException failure) {
            throw new IllegalStateException("Cannot serialize native Compose menu", failure);
        }
    }

    /* A point on the screen: where the finger asked for the menu, else the popup's corner (Compose puts it at its anchor). */
    private JSONObject anchor() throws JSONException {
        if (anchor != null) return anchor;
        int screenWidth = Native.screenWidth(), screenHeight = Native.screenHeight();
        if (screenWidth <= 0 || screenHeight <= 0) return null;
        int x, y;
        if (point != null) {
            x = point.x;
            y = point.y;
        } else {
            int[] location = new int[2];
            window.getLocationOnScreen(location);
            x = location[0];
            y = location[1];
        }
        JSONObject rect = new JSONObject();
        rect.put("x", Math.max(0, Math.min(x, screenWidth - 1)));
        rect.put("y", Math.max(0, Math.min(y, screenHeight - 1)));
        rect.put("width", 1);
        rect.put("height", 1);
        rect.put("screenWidth", screenWidth);
        rect.put("screenHeight", screenHeight);
        anchor = rect;
        return rect;
    }

    private Content reject(String reason) {
        if (rejected == null) rejected = reason;
        return null;
    }
}
