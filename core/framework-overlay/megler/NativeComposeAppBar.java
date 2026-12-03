package megler;

import android.graphics.Rect;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Bridges simple Material 3 top bars whose layout and accessibility actions are recognizable. */
final class NativeComposeAppBar implements ViewTreeObserver.OnPreDrawListener {
    private static final int MAX_LAYOUT_NODES = 1024;
    private static final int MAX_DEPTH = 64;
    private static final int MAX_ACTIONS = 16;
    private static final long SEARCH_INTERVAL = 250;
    private final DecorView decor;
    private final Window window;
    private final NativeCompatAppBar compat;
    private final float density;
    private final HashMap<Class<?>, HashMap<String, Method>> methods = new HashMap<>();
    private final ArrayList<Integer> actions = new ArrayList<>();
    private View host;
    private AccessibilityNodeProvider provider;
    private Object bar;
    private String model, lastFailure;
    private int request, revision;
    private long searchAt, retryAt;
    private boolean ready, stopped;

    NativeComposeAppBar(DecorView decor, Window window, NativeCompatAppBar compat) {
        this.decor = decor;
        this.window = window;
        this.compat = compat;
        density = decor.getResources().getDisplayMetrics().density;
    }

    void attach() { decor.getViewTreeObserver().addOnPreDrawListener(this); }
    void detach() {
        decor.getViewTreeObserver().removeOnPreDrawListener(this);
        close();
        methods.clear();
    }
    void focusChanged(boolean focused) {
        if (focused) { stopped = false; searchAt = 0; decor.post(() -> sync(false)); }
        else close();
    }
    @Override public boolean onPreDraw() { sync(false); return true; }

    private static boolean named(View view, String name) {
        for (Class<?> type = view.getClass(); type != null; type = type.getSuperclass())
            if (name.equals(type.getName())) return true;
        return false;
    }

    private void findHosts(View view, ArrayList<View> hosts, boolean[] toolbar, int[] budget) {
        if (--budget[0] < 0 || view.getVisibility() != View.VISIBLE || !view.isShown()) return;
        if (view instanceof android.widget.Toolbar
                || named(view, "androidx.appcompat.widget.Toolbar")
                || named(view, "android.support.v7.widget.Toolbar")) {
            toolbar[0] = true;
            return;
        }
        if (named(view, "androidx.compose.ui.platform.AndroidComposeView")) {
            hosts.add(view);
            return;
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount() && budget[0] >= 0; i++)
                findHosts(group.getChildAt(i), hosts, toolbar, budget);
        }
    }

    private Method method(Object target, String name, int parameters) throws ReflectiveOperationException {
        Class<?> type = target.getClass();
        HashMap<String, Method> cached = methods.get(type);
        if (cached == null) { cached = new HashMap<>(); methods.put(type, cached); }
        String key = name + "/" + parameters;
        Method result = cached.get(key);
        if (result != null) return result;
        for (Method candidate : type.getMethods()) {
            String actual = candidate.getName();
            if ((actual.equals(name) || actual.startsWith(name + "$") || actual.startsWith(name + "-"))
                    && candidate.getParameterTypes().length == parameters) {
                if (result != null) throw new NoSuchMethodException("ambiguous " + name);
                result = candidate;
            }
        }
        if (result == null) throw new NoSuchMethodException(type.getName() + "." + name);
        result.setAccessible(true);
        cached.put(key, result);
        return result;
    }

    private Object call(Object target, String name, Object... args) throws ReflectiveOperationException {
        try {
            return method(target, name, args.length).invoke(target, args);
        } catch (InvocationTargetException failure) {
            throw new ReflectiveOperationException(name + " failed", failure.getCause());
        }
    }

    private List<?> children(Object node) throws ReflectiveOperationException {
        Object value = call(node, "getChildren");
        if (!(value instanceof List)) throw new NoSuchMethodException("Compose children");
        return (List<?>) value;
    }

    private String layoutId(Object node) throws ReflectiveOperationException {
        Object coordinator = call(node, "getOuterCoordinator");
        Object data = call(coordinator, "getParentData");
        if (data == null) return "";
        Object id;
        try { id = call(data, "getLayoutId"); }
        catch (NoSuchMethodException absent) { return ""; }
        return id instanceof String ? (String) id : "";
    }

    private void findBars(Object node, ArrayList<Object> found, int[] budget, int depth,
                          IdentityHashMap<Object, Boolean> visited) throws ReflectiveOperationException {
        if (node == null || --budget[0] < 0 || depth > MAX_DEPTH || visited.put(node, Boolean.TRUE) != null)
            throw new IllegalArgumentException("complex Compose layout");
        List<?> list = children(node);
        if (list.size() == 3 && "navigationIcon".equals(layoutId(list.get(0)))
                && "title".equals(layoutId(list.get(1))) && "actionIcons".equals(layoutId(list.get(2)))
                && Boolean.TRUE.equals(call(node, "isPlaced"))) found.add(node);
        if (found.size() > 1) return;
        for (Object child : list) {
            findBars(child, found, budget, depth + 1, visited);
            if (found.size() > 1) return;
        }
    }

    private static long offset(float x, float y) {
        return ((long) Float.floatToRawIntBits(x) << 32) | (Float.floatToRawIntBits(y) & 0xffffffffL);
    }
    private static float x(long offset) { return Float.intBitsToFloat((int) (offset >> 32)); }
    private static float y(long offset) { return Float.intBitsToFloat((int) offset); }
    private static boolean near(float a, float b) { return Float.isFinite(a) && Math.abs(a - b) <= 1f; }

    private Rect bounds(Object node, View view) throws ReflectiveOperationException {
        int width = ((Number) call(node, "getWidth")).intValue();
        int height = ((Number) call(node, "getHeight")).intValue();
        if (width <= 0 || height <= 0) return null;
        Object coordinates = call(node, "getCoordinates");
        if (!Boolean.TRUE.equals(call(coordinates, "isAttached"))) return null;
        long origin = ((Number) call(coordinates, "localToRoot", offset(0, 0))).longValue();
        long right = ((Number) call(coordinates, "localToRoot", offset(width, 0))).longValue();
        long bottom = ((Number) call(coordinates, "localToRoot", offset(0, height))).longValue();
        if (!near(x(right), x(origin) + width) || !near(y(right), y(origin))
                || !near(x(bottom), x(origin)) || !near(y(bottom), y(origin) + height)) return null;
        Object root = coordinates;
        IdentityHashMap<Object, Boolean> visited = new IdentityHashMap<>();
        for (int depth = 0; ; depth++) {
            if (depth > MAX_DEPTH || visited.put(root, Boolean.TRUE) != null) return null;
            Object parent = call(root, "getParentCoordinates");
            if (parent == null) break;
            root = parent;
        }
        Object clipped = call(root, "localBoundingBoxOf", coordinates, true);
        if (clipped == null || !near(((Number) call(clipped, "getLeft")).floatValue(), x(origin))
                || !near(((Number) call(clipped, "getTop")).floatValue(), y(origin))
                || !near(((Number) call(clipped, "getRight")).floatValue(), x(origin) + width)
                || !near(((Number) call(clipped, "getBottom")).floatValue(), y(origin) + height)) return null;
        int[] screen = new int[2];
        view.getLocationOnScreen(screen);
        int left = screen[0] + Math.round(x(origin)), top = screen[1] + Math.round(y(origin));
        Rect bounds = new Rect(left, top, left + width, top + height);
        Rect visible = new Rect();
        if (!view.getGlobalVisibleRect(visible) || !visible.contains(bounds)) return null;
        int[] windowLocation = new int[2];
        decor.getLocationOnScreen(windowLocation);
        if (top < windowLocation[1] || top > windowLocation[1] + 150 * density
                || height > 150 * density || width < decor.getWidth() / 2
                || Native.screenWidth() <= 0 || Native.screenHeight() <= 0) return null;
        return bounds;
    }

    private boolean unobscured(View view, Rect bounds) {
        for (View current = view; current != null;) {
            if (current.getAlpha() != 1f || !current.hasIdentityMatrix()
                    || current.getAnimation() != null) return false;
            ViewParent parent = current.getParent();
            if (!(parent instanceof ViewGroup)) return current == decor;
            ViewGroup group = (ViewGroup) parent;
            Rect otherBounds = new Rect();
            for (int i = 0; i < group.getChildCount(); i++) {
                View other = group.getChildAt(i);
                if (other != current && other.getVisibility() == View.VISIBLE && other.getAlpha() > 0
                        && other.getGlobalVisibleRect(otherBounds) && Rect.intersects(bounds, otherBounds))
                    return false;
            }
            current = group;
        }
        return false;
    }

    private static final class Contents {
        String title = "";
        final ArrayList<Integer> ids = new ArrayList<>();
        final JSONArray items = new JSONArray();
    }

    private void checkOtherSemantics(AccessibilityNodeInfo info, int id, Rect bounds, HashSet<Integer> barIds,
                                     HashSet<Integer> visited, int[] budget, int depth) {
        if (info == null) throw new IllegalArgumentException("missing semantics");
        long source = info.getSourceNodeId();
        if (AccessibilityNodeInfo.getAccessibilityViewId(source) != host.getAccessibilityViewId()
                || AccessibilityNodeInfo.getVirtualDescendantId(source) != id
                || !visited.add(id) || --budget[0] < 0 || depth > MAX_DEPTH)
            throw new IllegalArgumentException("invalid semantics tree");
        if (id != AccessibilityNodeProvider.HOST_VIEW_ID && info.isVisibleToUser() && !barIds.contains(id)) {
            Rect other = new Rect();
            info.getBoundsInScreen(other);
            if (Rect.intersects(bounds, other)) {
                boolean interactive = info.isClickable() || info.isCheckable() || info.isEditable()
                        || info.isScrollable() || info.isLongClickable()
                        || (info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0;
                CharSequence text = info.getText(), description = info.getContentDescription();
                if (!other.contains(bounds) || interactive || (text != null && text.length() != 0)
                        || (description != null && description.length() != 0))
                    throw new IllegalArgumentException("overlapping Compose semantics");
            }
        }
        for (int i = 0; i < info.getChildCount(); i++) {
            long child = info.getChildId(i);
            if (AccessibilityNodeInfo.getAccessibilityViewId(child) != host.getAccessibilityViewId())
                throw new IllegalArgumentException("embedded Android view");
            checkOtherSemantics(info.getChild(i), AccessibilityNodeInfo.getVirtualDescendantId(child), bounds,
                    barIds, visited, budget, depth + 1);
        }
    }

    private void collect(Object node, int role, boolean insideAction, Rect bounds, Contents out,
                         HashSet<Integer> seen, int[] budget, int depth) throws ReflectiveOperationException, JSONException {
        if (node == null || --budget[0] < 0 || depth > MAX_DEPTH)
            throw new IllegalArgumentException("complex Compose content");
        int id = ((Number) call(node, "getSemanticsId")).intValue();
        AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(id);
        boolean actionHere = false;
        if (info != null && info.isVisibleToUser()) {
            long source = info.getSourceNodeId();
            if (AccessibilityNodeInfo.getAccessibilityViewId(source) != host.getAccessibilityViewId()
                    || AccessibilityNodeInfo.getVirtualDescendantId(source) != id || !seen.add(id))
                throw new IllegalArgumentException("invalid Compose semantics");
            Rect nodeBounds = new Rect();
            info.getBoundsInScreen(nodeBounds);
            if (nodeBounds.isEmpty() || !bounds.contains(nodeBounds)) throw new IllegalArgumentException("clipped content");
            if (info.isEditable() || info.isCheckable() || info.isSelected() || info.isScrollable()
                    || info.isLongClickable() || info.getRangeInfo() != null)
                throw new IllegalArgumentException("unsupported Compose control");
            boolean clickable = info.isClickable() || (info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) != 0;
            CharSequence description = info.getContentDescription();
            CharSequence text = info.getText();
            String label = description != null && description.length() != 0 ? description.toString()
                    : text != null ? text.toString() : "";
            if (clickable) {
                if (role == 1 || insideAction || label.trim().isEmpty()
                        || out.ids.size() >= MAX_ACTIONS)
                    throw new IllegalArgumentException("unsupported Compose action");
                if (info.isEnabled() && (info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) == 0)
                    throw new IllegalArgumentException("Compose action unavailable");
                actionHere = true;
                out.ids.add(id);
                out.items.put(new JSONObject().put("text", label).put("description", label)
                        .put("icon", "").put("enabled", info.isEnabled()));
            } else if (!insideAction && label.length() != 0) {
                if (role != 1 || (!out.title.isEmpty() && !out.title.equals(label)))
                    throw new IllegalArgumentException("unsupported Compose content");
                out.title = label;
            }
        }
        for (Object child : children(node)) collect(child, role, insideAction || actionHere, bounds, out, seen, budget, depth + 1);
    }

    private void sync(boolean force) {
        if (stopped || !window.meglerIsActivityWindow() || window.isFloating() || window.isDestroyed()
                || !decor.isAttachedToWindow() || !decor.hasWindowFocus() || compat.active()) { close(); return; }
        long now = SystemClock.uptimeMillis();
        if (!force && (now < searchAt || now < retryAt)) return;
        searchAt = now + (request == 0 ? 750 : SEARCH_INTERVAL);
        boolean candidate = false;
        try {
            ArrayList<View> hosts = new ArrayList<>();
            boolean[] toolbar = {false};
            int[] viewBudget = {MAX_LAYOUT_NODES};
            findHosts(decor, hosts, toolbar, viewBudget);
            if (viewBudget[0] < 0 || toolbar[0] || hosts.size() != 1) { close(); return; }
            View nextHost = hosts.get(0);
            AccessibilityNodeProvider nextProvider = nextHost.getAccessibilityNodeProvider();
            if (nextProvider == null) { close(); return; }
            candidate = true;
            Object root = call(nextHost, "getRoot");
            ArrayList<Object> found = new ArrayList<>();
            findBars(root, found, new int[] {MAX_LAYOUT_NODES}, 0, new IdentityHashMap<>());
            if (found.size() != 1) { close(); return; }
            Object nextBar = found.get(0);
            Rect bounds = bounds(nextBar, nextHost);
            if (bounds == null || !unobscured(nextHost, bounds)) { close(); return; }
            if (host != nextHost || provider != nextProvider || bar != nextBar) {
                close();
                host = nextHost;
                provider = nextProvider;
                bar = nextBar;
            }
            Contents contents = new Contents();
            HashSet<Integer> seen = new HashSet<>();
            List<?> parts = children(bar);
            for (int i = 0; i < 3; i++) {
                int before = contents.ids.size();
                collect(parts.get(i), i, false, bounds, contents, seen, new int[] {MAX_LAYOUT_NODES}, 0);
                int width = ((Number) call(parts.get(i), "getWidth")).intValue();
                if (width > 12 * density && (i == 1 ? contents.title.isEmpty() : before == contents.ids.size()))
                    throw new IllegalArgumentException("unrepresented Compose content");
            }
            if (contents.ids.isEmpty()) { close(); return; }
            AccessibilityNodeInfo rootInfo = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID);
            HashSet<Integer> visibleIds = new HashSet<>();
            checkOtherSemantics(rootInfo, AccessibilityNodeProvider.HOST_VIEW_ID, bounds, seen,
                    visibleIds, new int[] {MAX_LAYOUT_NODES}, 0);
            if (!visibleIds.containsAll(seen)) throw new IllegalArgumentException("unreachable Compose semantics");
            JSONObject anchor = new JSONObject().put("x", bounds.left).put("y", bounds.top)
                    .put("width", bounds.width()).put("height", bounds.height())
                    .put("screenWidth", Native.screenWidth()).put("screenHeight", Native.screenHeight());
            JSONObject data = new JSONObject().put("title", contents.title).put("subtitle", "")
                    .put("logo", "").put("anchor", anchor).put("items", contents.items)
                    .put("strictLayout", true);
            String current = data.toString();
            if (current.length() > 65536) { fallback("native model too large"); return; }
            if (current.equals(model) && contents.ids.equals(actions)) return;
            int nextRevision = revision == 32767 ? 1 : revision + 1;
            data.put("revision", nextRevision);
            if (request == 0) {
                int id = UiActions.openAppBar(data.toString(), this::action,
                        UiActions.ownerOf(host.getContext()), () -> { stopped = true; close(); });
                if (id == 0) { fallback("native failed"); return; }
                request = id;
                decor.postDelayed(() -> { if (request == id && !ready) fallback("native timed out"); }, 2000);
            } else if (!UiActions.updateAppBar(request, data.toString())) {
                fallback("native update failed");
                return;
            }
            revision = nextRevision;
            model = current;
            actions.clear();
            actions.addAll(contents.ids);
            lastFailure = null;
        } catch (ReflectiveOperationException | JSONException | RuntimeException | LinkageError failure) {
            String reason = failure.getClass().getName() + ": " + failure.getMessage();
            if ((candidate || request != 0) && !reason.equals(lastFailure)) {
                android.util.Log.w("AuroraStyle", "ACL aurora-compose-appbar: native failed, Android fallback", failure);
                lastFailure = reason;
            }
            close();
        }
    }

    private void action(int action, int value) {
        if (request == 0) return;
        if (action == UiActions.SELECT && value == -1) {
            int current = request;
            sync(true);
            if (request != current) return;
            ready = true;
            android.util.Log.i("AuroraStyle", "ACL aurora-compose-appbar: native ready");
            return;
        }
        if (action != UiActions.SELECT) { fallback("native failed"); return; }
        int current = request;
        sync(true);
        int index = value & 0xffff;
        if (request != current || !ready || value >>> 16 != revision || index >= actions.size()) return;
        AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(actions.get(index));
        if (info == null || !info.isVisibleToUser() || !info.isEnabled()
                || (info.getActions() & AccessibilityNodeInfo.ACTION_CLICK) == 0) return;
        UiActions.noteAppBarTouch();
        if (!provider.performAction(actions.get(index), AccessibilityNodeInfo.ACTION_CLICK, null)) {
            fallback("native failed");
            return;
        }
        android.util.Log.i("AuroraStyle", "ACL aurora-compose-appbar: native action");
    }

    private void fallback(String reason) {
        android.util.Log.w("AuroraStyle", "ACL aurora-compose-appbar: " + reason + ", Android fallback");
        close();
        retryAt = SystemClock.uptimeMillis() + 2000;
        decor.postDelayed(() -> sync(false), 2000);
    }

    private void close() {
        int id = request;
        request = 0;
        ready = false;
        model = null;
        actions.clear();
        host = null;
        provider = null;
        bar = null;
        if (id != 0) UiActions.close(id);
    }
}
