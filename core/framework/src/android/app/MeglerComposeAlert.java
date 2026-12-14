package android.app;

import android.graphics.Point;
import android.graphics.Rect;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.widget.ImageView;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Shows Compose dialogs and plain row menus using their native Aurora surfaces. */
final class MeglerComposeAlert {
    private static final int MAX_NODES = 1024;
    private static final int MAX_CHOICES = 512;
    private static final int MAX_BUTTONS = 64;
    private static final int MAX_PENDING_FRAMES = 30;
    private static final long MENU_TOUCH_MS = 500;
    private static final int MENU_WINDOW_FLAGS = WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
            | WindowManager.LayoutParams.FLAG_DIM_BEHIND;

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

        boolean checkable() {
            return info.isCheckable() || info.isSelected();
        }

        boolean checked() {
            return info.isSelected() || info.isChecked()
                    || info.getChecked() == AccessibilityNodeInfo.CHECKED_STATE_TRUE;
        }

        String className() {
            CharSequence value = info.getClassName();
            return value == null ? "" : value.toString();
        }
    }

    private static final class Choice {
        final Node click;
        final Node state;
        final int mode;
        final String text;

        Choice(Node click, Node state, int mode, String text) {
            this.click = click;
            this.state = state;
            this.mode = mode;
            this.text = text;
        }
    }

    private static final class Content {
        final List<Node> buttons = new ArrayList<>();
        final List<String> buttonText = new ArrayList<>();
        final List<Choice> choices = new ArrayList<>();
        String title = "";
        String message = "";
        int choiceMode;
        int filteredRows;
        boolean forceMenu, filteredUnsupported;
    }

    private final Dialog dialog;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ViewTreeObserver.OnPreDrawListener preDraw = () -> {
        update();
        return true;
    };
    private final View.OnAttachStateChangeListener detach = new View.OnAttachStateChangeListener() {
        @Override public void onViewAttachedToWindow(View view) {}
        @Override public void onViewDetachedFromWindow(View view) { close(); }
    };
    private final megler.UiActions.Listener listener =
            (action, value) -> onAction(action, value);

    private View decor;
    private View host;
    private AccessibilityNodeProvider provider;
    private ViewTreeObserver observer;
    private int request;
    private int revision;
    private int pendingFrames;
    private boolean semanticsPending;
    private boolean rejected;
    private boolean menuRequest;
    private boolean filteredOtherContent;
    private boolean sourceWindowHidden;
    private float sourceWindowAlpha;
    private int sourceWindowFlags;
    private Point menuPoint;
    private String model;
    private String lastFallback;

    MeglerComposeAlert(Dialog dialog) { this.dialog = dialog; }

    boolean active() { return request != 0; }

    void open() {
        if (!megler.NativeUi.enabled() || request != 0 || !dialog.isShowing() || dialog.meglerHasOnKeyListener()) return;
        decor = dialog.mDecor;
        if (decor == null) return;
        decor.addOnAttachStateChangeListener(detach);
        observer = decor.getViewTreeObserver();
        observer.addOnPreDrawListener(preDraw);
        pendingFrames = 0;
        update();
    }

    void update() {
        rejected = false;
        if (dialog.meglerHasOnKeyListener() || !dialog.isShowing()) {
            close();
            return;
        }
        try {
            View found = findComposeHost();
            if (found == null) {
                if (request != 0) close();
                else stopTracking();
                return;
            }
            AccessibilityNodeProvider foundProvider = found.getAccessibilityNodeProvider();
            if (foundProvider == null) {
                if (request != 0) close();
                else stopTracking();
                return;
            }
            host = found;
            provider = foundProvider;
            Content content = readContent();
            if (content == null) {
                if (request == 0 && semanticsPending && ++pendingFrames < MAX_PENDING_FRAMES) return;
                if (semanticsPending) fallback("semantics unavailable");
                else if (lastFallback == null) fallback("unsupported content");
                close();
                return;
            }
            if (ambiguousSingleAction(content)) {
                menuFallback("ambiguous single action");
                close();
                return;
            }
            if (filteredOtherContent && !isMenuContent(content)) {
                fallback("unsupported dialog content");
                close();
                return;
            }
            if (filteredOtherContent) content.filteredUnsupported = true;
            if (isMenuContent(content) && (content.filteredUnsupported || content.filteredRows != 0)) {
                menuFallback("unsupported or incomplete content");
                close();
                return;
            }
            if (request == 0) {
                menuRequest = isMenuContent(content);
                if (menuRequest) {
                    menuPoint = megler.HeldTouch.takeRecent(MENU_TOUCH_MS);
                    if (menuPoint == null) {
                        menuFallback("anchor unavailable");
                        close();
                        return;
                    }
                }
                revision = 1;
                String payload = serialize(content);
                if (payload == null) { close(); return; }
                request = megler.UiActions.open(payload, listener, dialog.getOwnerActivity(), this::close);
                if (request == 0) {
                    if (menuRequest) menuFallback("native menu unavailable");
                    close();
                    return;
                }
                if (!hideSourceWindow()) {
                    if (menuRequest) menuFallback("source window hide failed");
                    else fallback("source window hide failed");
                    close();
                    return;
                }
                model = payload;
                lastFallback = null;
                if (menuRequest) {
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose menu requested rows="
                            + menuItemCount(content));
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose menu anchored at touch point");
                } else {
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose dialog requested");
                }
                if (!menuRequest && !content.choices.isEmpty())
                    android.util.Log.i("AuroraStyle", "ACL aurora-style: native compose dialog choices requested");
                return;
            }
            if (isMenuContent(content) != menuRequest) {
                if (menuRequest) menuFallback("content changed");
                close();
                return;
            }
            String payload = serialize(content);
            if (payload == null) { close(); return; }
            if (payload.equals(model)) return;
            if (revision == 0x7fff) {
                android.util.Log.w("AuroraStyle", "Native Compose dialog model exceeds protocol limits");
                close();
                return;
            }
            ++revision;
            payload = serialize(content);
            if (payload == null) { close(); return; }
            if (megler.UiActions.update(request, payload)) model = payload;
            else {
                if (menuRequest) menuFallback("native menu update refused");
                else android.util.Log.w("AuroraStyle", "Native Compose dialog update was not accepted");
                close();
            }
        } catch (RuntimeException failure) {
            if (menuRequest)
                android.util.Log.w("AuroraStyle", "ACL aurora-style: compose menu kept Android: failure", failure);
            else
                android.util.Log.w("AuroraStyle", "ACL aurora-style: compose dialog kept Android: failure", failure);
            close();
        }
    }

    void close() {
        int id = request;
        boolean wasMenu = menuRequest;
        request = 0;
        restoreSourceWindow();
        stopTracking();
        host = null;
        provider = null;
        model = null;
        menuRequest = false;
        menuPoint = null;
        pendingFrames = 0;
        semanticsPending = false;
        if (id != 0) {
            megler.UiActions.close(id);
            android.util.Log.i("AuroraStyle", wasMenu ? "ACL aurora-style: native menu close requested"
                    : "ACL aurora-style: native compose dialog close requested");
        }
    }

    private void stopTracking() {
        if (observer != null && observer.isAlive()) observer.removeOnPreDrawListener(preDraw);
        observer = null;
        if (decor != null) decor.removeOnAttachStateChangeListener(detach);
        decor = null;
    }

    private View findComposeHost() {
        List<View> hosts = new ArrayList<>();
        String[] outsideContent = { null };
        filteredOtherContent = false;
        findHosts(decor, hosts, outsideContent);
        if (hosts.isEmpty()) return null;
        filteredOtherContent = outsideContent[0] != null || hosts.size() > 1;
        View selected = hosts.get(0);
        int mostActions = -1;
        for (View candidate : hosts) {
            AccessibilityNodeProvider candidateProvider = candidate.getAccessibilityNodeProvider();
            int actions = candidateProvider == null ? -1
                    : countActions(candidateProvider, candidate.getAccessibilityViewId(),
                            AccessibilityNodeProvider.HOST_VIEW_ID, new HashSet<>());
            if (actions > mostActions) {
                mostActions = actions;
                selected = candidate;
            }
        }
        return selected;
    }

    private int countActions(AccessibilityNodeProvider sourceProvider, int hostId, int id, Set<Integer> visited) {
        if (visited.size() >= MAX_NODES || !visited.add(id)) return 0;
        AccessibilityNodeInfo info = sourceProvider.createAccessibilityNodeInfo(id);
        if (info == null || !info.isVisibleToUser()) return 0;
        long source = info.getSourceNodeId();
        if (AccessibilityNodeInfo.getAccessibilityViewId(source) != hostId
                || AccessibilityNodeInfo.getVirtualDescendantId(source) != id) return 0;
        int count = info.isClickable() || info.isCheckable() ? 1 : 0;
        for (int i = 0; i < info.getChildCount() && visited.size() < MAX_NODES; i++) {
            long childId = info.getChildId(i);
            if (AccessibilityNodeInfo.getAccessibilityViewId(childId) == hostId)
                count += countActions(sourceProvider, hostId,
                        AccessibilityNodeInfo.getVirtualDescendantId(childId), visited);
        }
        return count;
    }

    private void findHosts(View view, List<View> hosts, String[] outsideContent) {
        if (view == null || view.getVisibility() != View.VISIBLE) return;
        if (view instanceof android.webkit.WebView) {
            outsideContent[0] = "custom view";
            return;
        }
        AccessibilityNodeProvider candidate = view.getAccessibilityNodeProvider();
        if (candidate != null) {
            hosts.add(view);
            return;
        }
        if (view instanceof TextView) {
            CharSequence text = ((TextView) view).getText();
            if (text != null && text.length() != 0) outsideContent[0] = "custom view";
        } else if (view instanceof ImageView && ((ImageView) view).getDrawable() != null) {
            outsideContent[0] = "custom view";
        } else if (view.isClickable() || view.isLongClickable() || view.meglerHasCustomInputListeners()) {
            outsideContent[0] = "custom view";
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++)
                findHosts(group.getChildAt(i), hosts, outsideContent);
        }
    }

    private Content readContent() {
        if (host == null || provider == null) return null;
        AccessibilityNodeInfo root = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID);
        semanticsPending = root == null || root.getChildCount() == 0;
        if (semanticsPending) return null;
        Map<Integer, Node> nodes = new HashMap<>();
        List<Node> orderedNodes = new ArrayList<>();
        Set<Integer> visiting = new HashSet<>();
        Node tree = readNode(AccessibilityNodeProvider.HOST_VIEW_ID, root, null, nodes, orderedNodes, visiting);
        if (tree == null || rejected) return null;
        return classify(tree, orderedNodes);
    }

    private Node readNode(int id, AccessibilityNodeInfo info, Node parent, Map<Integer, Node> nodes,
            List<Node> orderedNodes, Set<Integer> visiting) {
        if (info == null) {
            fallback("incomplete semantics");
            return null;
        }
        if (!info.isVisibleToUser()) return null;
        long source = info.getSourceNodeId();
        if (AccessibilityNodeInfo.getAccessibilityViewId(source) != host.getAccessibilityViewId()
                || AccessibilityNodeInfo.getVirtualDescendantId(source) != id) {
            fallback("incomplete semantics");
            return null;
        }
        if (nodes.size() >= MAX_NODES || nodeDepth(parent) >= 64
                || nodes.containsKey(id) || !visiting.add(id)) {
            fallback("incomplete semantics");
            return null;
        }
        Node node = new Node(id, info, parent);
        nodes.put(id, node);
        orderedNodes.add(node);
        for (int i = 0; i < info.getChildCount(); i++) {
            long childId = info.getChildId(i);
            if (AccessibilityNodeInfo.getAccessibilityViewId(childId) != host.getAccessibilityViewId()) {
                continue;
            }
            int virtualId = AccessibilityNodeInfo.getVirtualDescendantId(childId);
            AccessibilityNodeInfo child = info.getChild(i);
            Node parsed = readNode(virtualId, child, node, nodes, orderedNodes, visiting);
            if (parsed != null) node.children.add(parsed);
        }
        visiting.remove(id);
        return node;
    }

    private int nodeDepth(Node parent) { return parent == null ? 0 : parent.depth; }

    private Content classify(Node root, List<Node> flat) {
        boolean needsFiltering = false;
        for (Node node : flat) {
            if (unsupportedFeature(node)) {
                needsFiltering = true;
                break;
            }
            if (node.clickable()) {
                for (Node parent = node.parent; parent != null; parent = parent.parent) {
                    if (parent.clickable()) {
                        needsFiltering = true;
                        break;
                    }
                }
            }
            if (needsFiltering) break;
        }
        if (needsFiltering) {
            Content filtered = classifyFilteredMenu(root, flat);
            if (filtered != null) return filtered;
        }

        List<Node> clickable = new ArrayList<>();
        List<Node> checkable = new ArrayList<>();
        List<Node> headings = new ArrayList<>();
        List<Node> texts = new ArrayList<>();
        for (Node node : flat) {
            AccessibilityNodeInfo info = node.info;
            if (info.isEditable()) { fallback("editor"); return null; }
            if (info.getRangeInfo() != null || isClass(node, "android.widget.ProgressBar")) {
                fallback(isClass(node, "android.widget.SeekBar") ? "slider" : "progress");
                return null;
            }
            if (info.isLongClickable() && !node.clickable()) {
                fallback("interactive content");
                return null;
            }
            CharSequence text = info.getText();
            if (text instanceof android.text.Spanned
                    && ((android.text.Spanned) text).getSpans(0, text.length(),
                            android.text.style.ClickableSpan.class).length != 0) {
                fallback("links");
                return null;
            }
            if (node.clickable() && isFullRootScrim(node, root)) continue;
            if (node.clickable()) clickable.add(node);
            if (node.checkable()) checkable.add(node);
            if (hasText(node)) {
                if (info.isHeading()) headings.add(node);
                else texts.add(node);
            }
        }

        Map<Node, Node> rowState = new HashMap<>();
        Set<Node> consumedCheckable = new HashSet<>();
        for (Node node : clickable) {
            List<Node> descendants = checkableDescendants(node);
            if (!descendants.isEmpty()) {
                if (descendants.size() != 1 || !onlyTextAndCheckable(node, descendants.get(0))) {
                    fallback("interactive content");
                    return null;
                }
                rowState.put(node, descendants.get(0));
                consumedCheckable.add(descendants.get(0));
            }
        }
        for (Node node : clickable) {
            for (Node parent = node.parent; parent != null; parent = parent.parent) {
                if (!parent.clickable()) continue;
                if (rowState.get(parent) != node) {
                    fallback("interactive content");
                    return null;
                }
                break;
            }
        }

        Content result = new Content();
        List<Node> rows = new ArrayList<>();
        for (Node node : clickable) {
            if (consumedCheckable.contains(node)) continue;
            if (rowState.containsKey(node)) {
                Node state = rowState.get(node);
                int mode = choiceType(state);
                if (mode == 0) { fallback("choice"); return null; }
                if (result.choices.size() < MAX_CHOICES)
                    result.choices.add(new Choice(node, state, mode, label(node)));
                else result.filteredRows++;
            } else if (node.checkable()) {
                int mode = choiceType(node);
                if (mode == 0) { fallback("choice"); return null; }
                if (result.choices.size() < MAX_CHOICES)
                    result.choices.add(new Choice(node, node, mode, label(node)));
                else result.filteredRows++;
            } else if (isButton(node)) {
                addButton(result, node);
            } else {
                rows.add(node);
            }
        }
        for (Node node : checkable) {
            if (!consumedCheckable.contains(node) && !node.clickable()) {
                fallback("choice");
                return null;
            }
        }
        if (result.choices.isEmpty() && rows.size() >= 2) {
            result.forceMenu = true;
            for (Node node : rows) {
                if (result.choices.size() == MAX_CHOICES) {
                    result.filteredRows++;
                    continue;
                }
                String text = label(node);
                if (text.isEmpty()) {
                    result.filteredRows++;
                    continue;
                }
                result.choices.add(new Choice(node, null, 0, text));
            }
        } else {
            for (Node node : rows) addButton(result, node);
        }
        if (rejected) return null;
        if (result.choices.isEmpty() && result.buttons.isEmpty()) {
            fallback("no buttons");
            return null;
        }
        if (!result.choices.isEmpty()) {
            int mode = result.choices.get(0).mode;
            for (Choice choice : result.choices) {
                if (choice.mode != mode) { fallback("mixed choices"); return null; }
            }
            result.choiceMode = mode;
        }
        List<Node> bodyNodes = new ArrayList<>();
        for (Node node : headings) if (!insideActionable(node, clickable)) bodyNodes.add(node);
        List<Node> plainTexts = new ArrayList<>();
        for (Node node : texts) if (!insideActionable(node, clickable)) plainTexts.add(node);
        List<String> body = new ArrayList<>();
        if (!bodyNodes.isEmpty()) {
            result.title = textOf(bodyNodes.get(0));
            for (int i = 1; i < bodyNodes.size(); i++) appendUnique(body, textOf(bodyNodes.get(i)));
        } else if (plainTexts.size() >= 2) {
            result.title = textOf(plainTexts.get(0));
            plainTexts.remove(0);
        }
        for (Node node : plainTexts) appendUnique(body, textOf(node));
        result.message = join(body);
        return result;
    }

    private Content classifyFilteredMenu(Node root, List<Node> flat) {
        List<Node> actions = new ArrayList<>();
        int plainRows = 0;
        for (Node node : flat) {
            if (!node.clickable() || node.checkable() || isFullRootScrim(node, root)) continue;
            boolean nested = false;
            for (Node parent = node.parent; parent != null; parent = parent.parent) {
                if (parent.clickable()) {
                    nested = true;
                    break;
                }
            }
            if (nested) continue;
            actions.add(node);
            if (!isButton(node)) plainRows++;
        }
        if (plainRows < 2 && !verticallyStackedNodes(actions)) return null;

        Content result = new Content();
        result.forceMenu = true;
        result.filteredUnsupported = true;
        for (Node node : actions) {
            if (containsUnsupportedFeature(node) || hasInteractiveDescendant(node)) {
                result.filteredRows++;
                continue;
            }
            String text = label(node);
            if (text.isEmpty()) {
                result.filteredRows++;
                continue;
            }
            if (isButton(node)) {
                if (result.buttons.size() >= MAX_BUTTONS) {
                    result.filteredRows++;
                    continue;
                }
                result.buttons.add(node);
                result.buttonText.add(text);
            } else if (result.choices.size() < MAX_CHOICES) {
                result.choices.add(new Choice(node, null, 0, text));
            } else {
                result.filteredRows++;
            }
        }

        List<Node> headings = new ArrayList<>();
        List<Node> texts = new ArrayList<>();
        for (Node node : flat) {
            if (insideActionable(node, actions) || hasUnsupportedAncestor(node)) continue;
            if (!hasText(node)) continue;
            if (node.info.isHeading()) headings.add(node);
            else texts.add(node);
        }
        List<String> body = new ArrayList<>();
        if (!headings.isEmpty()) {
            result.title = textOf(headings.get(0));
            for (int i = 1; i < headings.size(); i++) appendUnique(body, textOf(headings.get(i)));
        } else if (texts.size() >= 2) {
            result.title = textOf(texts.get(0));
            texts.remove(0);
        }
        for (Node node : texts) appendUnique(body, textOf(node));
        result.message = join(body);
        return result;
    }

    private boolean unsupportedFeature(Node node) {
        AccessibilityNodeInfo info = node.info;
        if (info.isEditable() || isClass(node, "android.widget.SeekBar") || info.getRangeInfo() != null
                || isClass(node, "android.widget.ProgressBar") || info.isLongClickable() && !node.clickable())
            return true;
        CharSequence text = info.getText();
        return text instanceof android.text.Spanned
                && ((android.text.Spanned) text).getSpans(0, text.length(),
                        android.text.style.ClickableSpan.class).length != 0;
    }

    private boolean containsUnsupportedFeature(Node node) {
        if (unsupportedFeature(node)) return true;
        for (Node child : node.children) if (containsUnsupportedFeature(child)) return true;
        return false;
    }

    private boolean hasInteractiveDescendant(Node node) {
        for (Node child : node.children) {
            if (child.clickable() || child.checkable() || hasInteractiveDescendant(child)) return true;
        }
        return false;
    }

    private boolean hasUnsupportedAncestor(Node node) {
        for (Node current = node; current != null; current = current.parent)
            if (unsupportedFeature(current)) return true;
        return false;
    }

    private boolean verticallyStackedNodes(List<Node> nodes) {
        if (nodes.size() < 2) return false;
        Rect previous = null;
        for (Node node : nodes) {
            Rect bounds = new Rect();
            node.info.getBoundsInScreen(bounds);
            if (bounds.isEmpty()) return false;
            if (previous != null && (bounds.top < previous.bottom
                    || Math.abs(bounds.left - previous.left) > 8
                    || Math.abs(bounds.right - previous.right) > 8)) return false;
            previous = bounds;
        }
        return true;
    }

    private boolean insideActionable(Node node, List<Node> clickable) {
        for (Node current = node; current != null; current = current.parent)
            if (clickable.contains(current)) return true;
        return false;
    }

    private boolean hasText(Node node) {
        return nonempty(node.info.getText()) || nonempty(node.info.getContentDescription());
    }

    private static boolean nonempty(CharSequence text) { return text != null && text.length() != 0; }

    private boolean isFullRootScrim(Node node, Node root) {
        if (node == root || hasText(node) || !node.children.isEmpty()) return false;
        Rect bounds = node.info.getBoundsInScreen();
        Rect rootBounds = root.info.getBoundsInScreen();
        return !bounds.isEmpty() && bounds.equals(rootBounds);
    }

    private List<Node> checkableDescendants(Node parent) {
        List<Node> result = new ArrayList<>();
        collectCheckables(parent, result);
        return result;
    }

    private void collectCheckables(Node current, List<Node> out) {
        for (Node child : current.children) {
            if (child.checkable()) out.add(child);
            else collectCheckables(child, out);
        }
    }

    private boolean onlyTextAndCheckable(Node row, Node check) {
        for (Node child : row.children) {
            if (child == check || hasText(child) && child.children.isEmpty()) continue;
            if (child.children.size() == 1 && child.children.get(0) == check) continue;
            return false;
        }
        return true;
    }

    private int choiceType(Node node) {
        if (isClass(node, "android.widget.CheckBox") || isClass(node, "android.widget.Switch")) return 2;
        if (node.info.isSelected() || isClass(node, "android.widget.RadioButton")
                || node.className().length() == 0) return 1;
        return 0;
    }

    private boolean isButton(Node node) {
        return isClass(node, "android.widget.Button");
    }

    private static boolean isClass(Node node, String name) { return name.equals(node.className()); }

    private void addButton(Content content, Node node) {
        String text = label(node);
        if (text.length() == 0) {
            content.filteredRows++;
            return;
        }
        if (content.buttons.size() >= MAX_BUTTONS) {
            content.filteredRows++;
            return;
        }
        content.buttons.add(node);
        content.buttonText.add(text);
    }

    private String label(Node node) {
        List<String> labels = new ArrayList<>();
        appendUnique(labels, textOf(node));
        if (labels.isEmpty()) collectLabels(node, labels);
        return join(labels);
    }

    private void collectLabels(Node node, List<String> labels) {
        for (Node child : node.children) {
            appendUnique(labels, textOf(child));
            collectLabels(child, labels);
        }
    }

    private String textOf(Node node) {
        CharSequence value = node.info.getText();
        if (!nonempty(value)) value = node.info.getContentDescription();
        return value == null ? "" : value.toString();
    }

    private static void appendUnique(List<String> values, String value) {
        if (value == null || value.length() == 0 || values.contains(value)) return;
        values.add(value);
    }

    private static String join(List<String> values) {
        StringBuilder text = new StringBuilder();
        for (String value : values) {
            if (text.length() != 0) text.append('\n');
            text.append(value);
        }
        return text.toString();
    }

    private String serialize(Content content) {
        try {
            JSONObject result = new JSONObject();
            JSONArray menuItems = null;
            if (menuRequest) {
                result.put("kind", "menu");
                result.put("nested", false);
                result.put("revision", revision);
                result.put("title", menuTitle(content));
                menuItems = new JSONArray();
                for (int i = 0; i < menuItemCount(content); i++) {
                    JSONObject item = new JSONObject();
                    item.put("title", menuItemText(content, i));
                    Node node = menuItemNode(content, i);
                    item.put("enabled", node.info.isEnabled()
                            && (node.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0);
                    item.put("checkable", false);
                    item.put("checked", false);
                    item.put("radio", false);
                    item.put("submenu", false);
                    menuItems.put(item);
                }
                JSONObject anchor = menuAnchor();
                if (anchor == null) {
                    menuFallback("anchor unavailable");
                    return null;
                }
                result.put("items", menuItems);
                result.put("anchor", anchor);
            } else {
                result.put("kind", "dialog");
                result.put("title", content.title);
                result.put("message", content.message);
                result.put("cancelable", dialog.mCancelable);
                result.put("revision", revision);
                result.put("choiceRevision", revision);
                result.put("choiceMode", content.choiceMode);
                JSONArray choices = new JSONArray();
                for (Choice choice : content.choices) {
                    JSONObject item = new JSONObject();
                    item.put("text", choice.text);
                    item.put("checked", choice.state != null && choice.state.checked());
                    item.put("enabled", choice.click.info.isEnabled()
                            && (choice.click.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0);
                    choices.put(item);
                }
                result.put("choices", choices);
                JSONArray buttons = new JSONArray();
                for (int i = 0; i < content.buttons.size(); i++) {
                    JSONObject item = new JSONObject();
                    item.put("index", i);
                    item.put("text", content.buttonText.get(i));
                    Node node = content.buttons.get(i);
                    item.put("enabled", node.info.isEnabled()
                            && (node.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0);
                    buttons.put(item);
                }
                result.put("buttons", buttons);
            }
            String payload = result.toString();
            String bounded = menuRequest ? new JSONObject().put("payload", payload).toString() : payload;
            if (bounded.getBytes(java.nio.charset.StandardCharsets.UTF_8).length > 60 * 1024) {
                if (menuRequest) menuFallback("complex content");
                else fallback("complex content");
                return null;
            }
            if (menuRequest && menuItems.length() == 0) {
                menuFallback("no supported actions");
                return null;
            }
            return payload;
        } catch (JSONException failure) {
            throw new IllegalStateException("Cannot serialize native Compose dialog", failure);
        }
    }

    private boolean isMenuContent(Content content) {
        if (content.forceMenu) return true;
        if (!content.choices.isEmpty()) {
            for (Choice choice : content.choices)
                if (choice.mode != 0 || choice.state != null) return false;
            return true;
        }
        return verticallyStackedButtons(content);
    }

    private boolean ambiguousSingleAction(Content content) {
        return !content.forceMenu && content.choices.isEmpty()
                && content.buttons.size() == 1 && content.message.trim().isEmpty();
    }

    private boolean verticallyStackedButtons(Content content) {
        if (content.buttons.size() < 2) return false;
        Rect previous = null;
        for (Node node : content.buttons) {
            Rect bounds = new Rect();
            node.info.getBoundsInScreen(bounds);
            if (bounds.isEmpty()) return false;
            if (previous != null && (bounds.top < previous.bottom
                    || Math.abs(bounds.left - previous.left) > 8
                    || Math.abs(bounds.right - previous.right) > 8)) return false;
            previous = bounds;
        }
        return true;
    }

    private int menuItemCount(Content content) {
        return content.choices.size() + content.buttons.size();
    }

    private Node menuItemNode(Content content, int index) {
        if (index < content.choices.size()) return content.choices.get(index).click;
        return content.buttons.get(index - content.choices.size());
    }

    private String menuItemText(Content content, int index) {
        if (index < content.choices.size()) return content.choices.get(index).text;
        return content.buttonText.get(index - content.choices.size());
    }

    private String menuTitle(Content content) {
        if (content.title.isEmpty()) return content.message;
        if (content.message.isEmpty()) return content.title;
        return content.title + "\n" + content.message;
    }

    private JSONObject menuAnchor() throws JSONException {
        int width = megler.Native.screenWidth(), height = megler.Native.screenHeight();
        if (menuPoint == null || width <= 0 || height <= 0) return null;
        JSONObject anchor = new JSONObject();
        anchor.put("x", Math.max(0, Math.min(menuPoint.x, width - 1)));
        anchor.put("y", Math.max(0, Math.min(menuPoint.y, height - 1)));
        anchor.put("width", 1);
        anchor.put("height", 1);
        anchor.put("screenWidth", width);
        anchor.put("screenHeight", height);
        return anchor;
    }

    private boolean hideSourceWindow() {
        if (decor == null) return false;
        WindowManager.LayoutParams attributes = dialog.mWindow.getAttributes();
        sourceWindowAlpha = decor.getAlpha();
        sourceWindowFlags = attributes.flags & MENU_WINDOW_FLAGS;
        sourceWindowHidden = true;
        try {
            dialog.mWindow.setFlags(WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE, MENU_WINDOW_FLAGS);
            decor.setAlpha(0f);
            return true;
        } catch (RuntimeException failure) {
            restoreSourceWindow();
            android.util.Log.w("AuroraStyle", "Could not hide Compose source window", failure);
            return false;
        }
    }

    private void restoreSourceWindow() {
        if (!sourceWindowHidden) return;
        sourceWindowHidden = false;
        if (decor != null) {
            try {
                decor.setAlpha(sourceWindowAlpha);
            } catch (RuntimeException failure) {
                android.util.Log.w("AuroraStyle", "Could not restore Compose source window alpha", failure);
            }
        }
        try {
            dialog.mWindow.setFlags(sourceWindowFlags, MENU_WINDOW_FLAGS);
        } catch (RuntimeException failure) {
            android.util.Log.w("AuroraStyle", "Could not restore Compose source window flags", failure);
        }
    }

    private void onAction(int action, int value) {
        if (request == 0) return;
        if (action == megler.UiActions.SELECT && menuRequest) {
            update();
            if (request == 0 || !menuRequest) return;
            if ((value >>> 16) != revision) return;
            int index = value & 0xffff;
            Content content = readContent();
            if (content == null || filteredOtherContent || content.filteredUnsupported || content.filteredRows != 0
                    || !isMenuContent(content) || index >= menuItemCount(content)
                    || !model.equals(serialize(content))) {
                update();
                return;
            }
            Node item = menuItemNode(content, index);
            if (!item.info.isEnabled()
                    || (item.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) == 0) return;
            provider.performAction(item.id, AccessibilityNodeInfo.ACTION_CLICK, null);
            dialog.dismiss();
            return;
        }
        if (action == megler.UiActions.SELECT && value >= 0 && value < MAX_BUTTONS) {
            if (host != null && provider != null) {
                Content content = readContent();
                if (content != null && value < content.buttons.size()) {
                    Node button = content.buttons.get(value);
                    if (button.info.isEnabled()
                            && (button.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0)
                        provider.performAction(button.id, AccessibilityNodeInfo.ACTION_CLICK, null);
                }
            }
            update();
        } else if (action == megler.UiActions.SELECT && (value >>> 16) == revision) {
            int index = (value & 0xffff) - 3;
            Content content = readContent();
            if (content != null && index >= 0 && index < content.choices.size()) {
                Choice choice = content.choices.get(index);
                if (choice.click.info.isEnabled()
                        && (choice.click.info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0)
                    provider.performAction(choice.click.id, AccessibilityNodeInfo.ACTION_CLICK, null);
            }
            update();
        } else if (action == megler.UiActions.BACK || action == megler.UiActions.DISMISS) {
            if (menuRequest) dialog.dismiss();
            else dialog.onBackPressed();
            close();
            handler.postDelayed(() -> {
                if (dialog.isShowing() && request == 0 && !dialog.meglerHasOnKeyListener()) open();
            }, 400);
        } else if (action == megler.UiActions.FAILED) {
            if (menuRequest) menuFallback("native menu unavailable");
            else android.util.Log.w("AuroraStyle", "ACL aurora-style: native Compose dialog unavailable");
            close();
        }
    }

    private void fallback(String reason) {
        rejected = true;
        if (reason.equals(lastFallback)) return;
        lastFallback = reason;
        android.util.Log.i("AuroraStyle", "ACL aurora-style: compose dialog kept Android: " + reason);
    }

    private void menuFallback(String reason) {
        rejected = true;
        if (reason.equals(lastFallback)) return;
        lastFallback = reason;
        android.util.Log.i("AuroraStyle", "ACL aurora-style: compose menu kept Android: " + reason);
    }
}
