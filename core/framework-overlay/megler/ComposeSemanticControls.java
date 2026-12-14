package megler;

import android.graphics.Canvas;
import android.graphics.RecordingCanvas;
import android.graphics.Rect;
import android.graphics.RenderNode;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.WeakHashMap;

/**
 * Native Aurora controls for any accessibility-backed host (Compose's AndroidComposeView, obfuscated or not): the host's
 * semantics name its switches, check boxes, radio buttons, sliders and progress indicators and where they are; its drawing
 * is recorded once and played twice over -- everywhere but the controls, then each control's rectangle alone inside a scene
 * fallback (Gfx.CONTROL_FALLBACK_SCENE) that the Qt scene replaces with the native control when only shapes were drawn
 * there. Input, focus and state stay with the app; where the scene does not accept a control, the app's own drawing shows.
 */
public final class ComposeSemanticControls {
    /* No cap on the controls: every one found is replaced. Only a guard against a runaway semantics tree. */
    private static final int MAX_NODES = 16384;
    private static final int MAX_DEPTH = 64;
    private static final int MAX_SCROLLABLES = 16;
    private static final int MAX_FINGERPRINT_NODES = 64;
    private static final long SCAN_DELAY_MS = 750;
    private static final long SCAN_SLICE_NS = 3000000L;
    /* A scan made in the frame itself always runs to its end: a control is native in the very frame it first shows. */
    private static final long WHOLE_SCAN = -1;
    private static final int NO_SCROLL = Integer.MIN_VALUE;
    /* Frames after a host opens or its structure moves in which it is scanned again, whole, while its content composes. */
    private static final int SETTLE_SCANS = 6;
    /* Each control class's whole size, for a control cut by a scrolling container's edge. */
    private static final java.util.HashMap<String, int[]> KNOWN_SIZES = new java.util.HashMap<>();
    private static final WeakHashMap<View, State> STATES = new WeakHashMap<>();
    private static boolean markerLogged, fallbackLogged, missLogged;
    private static int readyLogs;

    private static final class State implements Runnable {
        final View host;
        int[] ids = new int[0], scrolls = new int[0], scrollables = new int[0];
        long scanned = Long.MIN_VALUE, fingerprint;
        int width, height, settle;
        boolean pending, broken, stale;
        ArrayList<Integer> foundScrollables;
        RenderNode node;
        /* The scan in progress, carried over posts so one never holds the UI thread for long. */
        ArrayDeque<Object[]> queue;
        HashSet<Integer> visited;
        ArrayList<int[]> found;

        State(View host) { this.host = host; }

        @Override public void run() {
            pending = false;
            if (!host.isAttachedToWindow()) {
                queue = null;
                return;
            }
            try {
                /*
                 * The check between frames never changes what is drawn itself: when it finds the controls differ from
                 * those the frames found, the next frame scans again, whole, and draws them.
                 */
                if (scan(this, SCAN_SLICE_NS)) {
                    if (differs(this)) {
                        stale = true;
                        if (!missLogged) {
                            missLogged = true;
                            Log.i("AuroraStyle", "ACL aurora-style: Compose semantic controls missed by frame check");
                        }
                        host.invalidate();
                    } else {
                        scanned = android.os.SystemClock.uptimeMillis();
                    }
                } else {
                    pending = true;
                    if (!host.post(this)) pending = false;
                }
            } catch (RuntimeException | LinkageError failure) {
                broken = true;
                queue = null;
                ids = new int[0];
                scrolls = new int[0];
                fallback("semantics scan failed", failure);
            }
        }
    }

    private static final class Placement {
        final ComposeNativeControlStyle.Control control;
        final Rect rect, clip;
        final float value;

        Placement(ComposeNativeControlStyle.Control control, Rect rect, Rect clip, float value) {
            this.control = control;
            this.rect = rect;
            this.clip = clip;
            this.value = value;
        }
    }

    private ComposeSemanticControls() {}

    /** Draws the host's content (View.meglerDrawContent) with its semantic controls marked; false when it did not draw. */
    public static boolean draw(View host, Canvas c) {
        if (!NativeUi.enabled() || !(host instanceof ViewGroup) || host instanceof android.webkit.WebView
                || !(c instanceof RecordingCanvas) || !c.isHardwareAccelerated()
                || ComposeNativeControlStyle.hookInstalled()) return false;
        int w = host.getWidth(), h = host.getHeight();
        if (w <= 0 || h <= 0) return false;
        ArrayList<Placement> placements;
        State state;
        try {
            if (host.getAccessibilityNodeProvider() == null) return false;
            state = STATES.get(host);
            if (state == null) {
                state = new State(host);
                STATES.put(host, state);
            }
            if (state.broken) return false;
            refresh(state, w, h);
            if (state.ids.length == 0 || !simpleTransform(host)) return false;
            placements = placements(state);
        } catch (RuntimeException | LinkageError failure) {
            fallback("control placement failed", failure);
            return false;
        }
        if (placements.isEmpty()) return false;

        RenderNode node = state.node;
        if (node == null) {
            node = new RenderNode("AuroraSemanticControls");
            node.setClipToBounds(false);
            state.node = node;
        }
        node.setPosition(0, 0, w, h);
        Canvas content = node.beginRecording(w, h);
        try {
            host.meglerDrawContent(content);
        } finally {
            node.endRecording();
        }

        int save = c.save();
        for (Placement p : placements) c.clipOutRect(p.clip);
        c.drawRenderNode(node);
        c.restoreToCount(save);
        for (Placement p : placements) {
            save = c.save();
            c.clipRect(p.clip);
            boolean began = c.beginAuroraNativeFallback(p.control.kind, p.rect.left, p.rect.top,
                    p.rect.width(), p.rect.height(), p.value, ComposeNativeControlStyle.secondary(p.control.kind),
                    p.control.flags | Gfx.CONTROL_FALLBACK_SCENE, 0);
            c.drawRenderNode(node);
            if (began) {
                c.endAuroraNativeFallback();
                if (!markerLogged) {
                    markerLogged = true;
                    Log.i("AuroraStyle", "ACL aurora-style: Compose semantic control marker recorded");
                }
            }
            c.restoreToCount(save);
        }
        return true;
    }

    /**
     * Scans the host whole, in this very frame, when it is new, resized, or its semantic structure moved (a new screen,
     * list items coming in), and again in the next frames drawn while its content composes: each control is native from
     * the first frame it shows and the Android one is never drawn. The controls drawn change only in a frame scanned so,
     * as the content itself does. Otherwise a check now and then, after the frame, only asks for such a frame.
     */
    private static void refresh(State state, int w, int h) {
        boolean open = state.scanned == Long.MIN_VALUE || w != state.width || h != state.height;
        boolean moved = !open && (state.stale || fingerprint(state) != state.fingerprint);
        if (!open && !moved && state.settle <= 0) {
            schedule(state);
            return;
        }
        state.width = w;
        state.height = h;
        state.stale = false;
        if (state.pending) {
            state.host.removeCallbacks(state);
            state.pending = false;
        }
        state.queue = null;
        long started = System.nanoTime();
        String why = open ? "on open in " : moved ? "on change in " : "settling in ";
        scan(state, WHOLE_SCAN);
        state.scanned = android.os.SystemClock.uptimeMillis();
        boolean changed = commit(state, why + (System.nanoTime() - started) / 1000 + " us");
        state.fingerprint = fingerprint(state);
        if (open || moved || changed) state.settle = SETTLE_SCANS;
        else --state.settle;
    }

    /** Whether the check's finished scan found other controls than those drawn; the scan itself is dropped. */
    private static boolean differs(State state) {
        ArrayList<int[]> found = state.found;
        ArrayList<Integer> scrollables = state.foundScrollables;
        state.found = null;
        state.foundScrollables = null;
        state.visited = null;
        if (found == null || found.size() != state.ids.length) return true;
        for (int i = 0; i < state.ids.length; ++i)
            if (found.get(i)[0] != state.ids[i] || found.get(i)[1] != state.scrolls[i]) return true;
        int count = scrollables == null ? 0 : scrollables.size();
        if (count != state.scrollables.length) return true;
        for (int i = 0; i < count; ++i)
            if (scrollables.get(i) != state.scrollables[i]) return true;
        return false;
    }

    /**
     * A cheap mark of the host's semantic structure: the ids under its root two levels down and those under each scrolling
     * container, which change as a screen is replaced or a list composes new items.
     */
    private static long fingerprint(State state) {
        View host = state.host;
        AccessibilityNodeProvider provider = host.getAccessibilityNodeProvider();
        if (provider == null) return 0;
        int viewId = host.getAccessibilityViewId();
        long hash = 1;
        int[] budget = {MAX_FINGERPRINT_NODES};
        /* Scrolling containers first: items coming into a list are what moves most often. */
        for (int id : state.scrollables) {
            hash = hash * 31 - 7;
            hash = hashChildren(provider, viewId, id, hash, budget);
        }
        AccessibilityNodeInfo root = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID);
        --budget[0];
        if (root != null) {
            for (int i = 0; i < root.getChildCount(); ++i) {
                long child = root.getChildId(i);
                if (AccessibilityNodeInfo.getAccessibilityViewId(child) != viewId) continue;
                int id = AccessibilityNodeInfo.getVirtualDescendantId(child);
                hash = hash * 31 + id;
                hash = hashChildren(provider, viewId, id, hash, budget);
            }
        }
        return hash;
    }

    private static long hashChildren(AccessibilityNodeProvider provider, int viewId, int id, long hash, int[] budget) {
        if (budget[0] <= 0) return hash * 31 - 1;
        --budget[0];
        AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(id);
        if (info == null) return hash * 31 - 3;
        hash = hash * 31 - 5;
        for (int i = 0; i < info.getChildCount(); ++i) {
            long child = info.getChildId(i);
            if (AccessibilityNodeInfo.getAccessibilityViewId(child) == viewId)
                hash = hash * 31 + AccessibilityNodeInfo.getVirtualDescendantId(child);
        }
        return hash;
    }

    private static void schedule(State state) {
        if (state.pending) return;
        long now = android.os.SystemClock.uptimeMillis();
        long wait = state.scanned == Long.MIN_VALUE ? 0 : Math.max(0, state.scanned + SCAN_DELAY_MS - now);
        state.pending = true;
        if (!state.host.postDelayed(state, wait)) state.pending = false;
    }

    /** Goes on with the host's scan for a few milliseconds, or to its end for WHOLE_SCAN; whether it is over. */
    private static boolean scan(State state, long sliceNs) {
        View host = state.host;
        AccessibilityNodeProvider provider = host.getAccessibilityNodeProvider();
        if (provider == null || ComposeNativeControlStyle.hookInstalled()) {
            state.queue = null;
            state.found = new ArrayList<>();
            state.foundScrollables = new ArrayList<>();
            return true;
        }
        if (state.queue == null) {
            state.queue = new ArrayDeque<>();
            state.visited = new HashSet<>();
            state.found = new ArrayList<>();
            state.foundScrollables = new ArrayList<>();
            state.queue.add(new Object[] {AccessibilityNodeProvider.HOST_VIEW_ID, 0, NO_SCROLL, null});
        }
        ArrayDeque<Object[]> pending = state.queue;
        HashSet<Integer> visited = state.visited;
        ArrayList<int[]> found = state.found;
        int viewId = host.getAccessibilityViewId();
        long until = System.nanoTime() + sliceNs;
        while (!pending.isEmpty()) {
            if (sliceNs != WHOLE_SCAN && System.nanoTime() > until) return false;
            if (visited.size() >= MAX_NODES) {
                fallback("semantics tree over " + MAX_NODES + " nodes, scan cut short", null);
                break;
            }
            Object[] next = pending.removeFirst();
            int id = (Integer) next[0], depth = (Integer) next[1], scroll = (Integer) next[2];
            if (depth > MAX_DEPTH || !visited.add(id)) continue;
            AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(id);
            if (info == null) continue;
            long source = info.getSourceNodeId();
            if (AccessibilityNodeInfo.getAccessibilityViewId(source) != viewId
                    || AccessibilityNodeInfo.getVirtualDescendantId(source) != id) continue;
            /*
             * Nodes not shown yet are taken too -- list items composed ahead of scrolling in, content behind a transition
             * -- so a control is already known in the frame it first shows; each frame places only those shown.
             */
            if (id != AccessibilityNodeProvider.HOST_VIEW_ID && candidate(host, info)) {
                found.add(new int[] {id, scroll});
                continue;
            }
            int childScroll = id != AccessibilityNodeProvider.HOST_VIEW_ID && info.isScrollable() ? id : scroll;
            if (childScroll == id && state.foundScrollables.size() < MAX_SCROLLABLES) state.foundScrollables.add(id);
            for (int i = 0; i < info.getChildCount(); ++i) {
                long childId = info.getChildId(i);
                if (AccessibilityNodeInfo.getAccessibilityViewId(childId) != viewId
                        || visited.contains(AccessibilityNodeInfo.getVirtualDescendantId(childId))) continue;
                pending.addLast(new Object[] {AccessibilityNodeInfo.getVirtualDescendantId(childId),
                        depth + 1, childScroll});
            }
        }
        state.queue = null;
        return true;
    }

    /** The finished scan's controls taken; whether they changed. */
    private static boolean commit(State state, String how) {
        ArrayList<int[]> found = state.found;
        ArrayList<Integer> scrollables = state.foundScrollables;
        state.found = null;
        state.foundScrollables = null;
        state.visited = null;
        state.scrollables = new int[scrollables == null ? 0 : scrollables.size()];
        for (int i = 0; i < state.scrollables.length; ++i) state.scrollables[i] = scrollables.get(i);
        int[] ids = new int[found.size()], scrolls = new int[found.size()];
        for (int i = 0; i < ids.length; ++i) {
            ids[i] = found.get(i)[0];
            scrolls[i] = found.get(i)[1];
        }
        boolean changed = !java.util.Arrays.equals(ids, state.ids) || !java.util.Arrays.equals(scrolls, state.scrolls);
        state.ids = ids;
        state.scrolls = scrolls;
        if (changed && ids.length != 0 && readyLogs < 8) {
            ++readyLogs;
            Log.i("AuroraStyle", "ACL aurora-style: Compose semantic controls ready: " + ids.length + " " + how);
        }
        return changed;
    }

    private static ArrayList<Placement> placements(State state) {
        View host = state.host;
        AccessibilityNodeProvider provider = host.getAccessibilityNodeProvider();
        ArrayList<Placement> result = new ArrayList<>();
        if (provider == null) return result;
        float density = host.getResources().getDisplayMetrics().density;
        if (density <= 0 || !Float.isFinite(density)) return result;
        Rect visible = new Rect();
        if (!host.getGlobalVisibleRect(visible)) return result;
        int[] location = new int[2];
        host.getLocationOnScreen(location);
        int viewId = host.getAccessibilityViewId();
        int count = state.ids.length;
        AccessibilityNodeInfo[] infos = new AccessibilityNodeInfo[count];
        Rect[] bounds = new Rect[count], scrolls = new Rect[count];
        /* Sizes learnt from the whole controls first, so one cut by an edge in this same frame is already placed. */
        for (int i = 0; i < count; ++i) {
            AccessibilityNodeInfo info = provider.createAccessibilityNodeInfo(state.ids[i]);
            if (info == null || !info.isVisibleToUser()) continue;
            long source = info.getSourceNodeId();
            if (AccessibilityNodeInfo.getAccessibilityViewId(source) != viewId
                    || AccessibilityNodeInfo.getVirtualDescendantId(source) != state.ids[i]) continue;
            Rect box = new Rect();
            info.getBoundsInScreen(box);
            Rect scroll = null;
            if (state.scrolls[i] != NO_SCROLL) {
                AccessibilityNodeInfo container = provider.createAccessibilityNodeInfo(state.scrolls[i]);
                if (container == null) continue;
                scroll = new Rect();
                container.getBoundsInScreen(scroll);
            }
            infos[i] = info;
            bounds[i] = box;
            scrolls[i] = scroll;
            if (whole(box, scroll, visible) && classify(host, info, box) != null)
                KNOWN_SIZES.put(sizeKey(info), new int[] {box.width(), box.height()});
        }
        for (int i = 0; i < count; ++i) {
            AccessibilityNodeInfo info = infos[i];
            if (info == null) continue;
            int[] known = KNOWN_SIZES.get(sizeKey(info));
            if (known == null) known = guessSize(info, bounds[i]);
            Rect[] placed = placement(bounds[i], scrolls[i], visible, location[0], location[1], host.getScrollX(),
                    host.getScrollY(), known);
            if (placed == null) continue;
            Rect local = placed[0];
            ComposeNativeControlStyle.Control control = classify(host, info, local);
            if (control == null) continue;
            float value = control.kind == Gfx.CONTROL_WIDGET_BUSY ? local.height() / density : control.value;
            if (separate(result, placed[1])) result.add(new Placement(control, local, placed[1], value));
        }
        return result;
    }

    /** The class a control's size is learnt for: its semantic class name, at the screen's density. */
    private static String sizeKey(AccessibilityNodeInfo info) {
        return String.valueOf(info.getClassName());
    }

    /**
     * The whole size of a control cut by an edge before one of its class was ever seen whole, from its shape -- so even
     * the first one scrolling in is native from its first frame, never the Android one.
     */
    private static int[] guessSize(AccessibilityNodeInfo info, Rect shown) {
        return guessSize(String.valueOf(info.getClassName()), shown.width(), shown.height());
    }

    static int[] guessSize(String className, int w, int h) {
        if (w <= 0 || h <= 0) return null;
        switch (className) {
            case "android.widget.Switch":
                return new int[] {Math.max(w, h * 52 / 32), Math.max(h, w * 32 / 52)};
            case "android.widget.CheckBox":
            case "android.widget.RadioButton":
                return new int[] {Math.max(w, h), Math.max(w, h)};
            case "android.widget.ProgressBar":
                return w > 2 * h || h > 2 * w ? new int[] {w, h} : new int[] {Math.max(w, h), Math.max(w, h)};
            default:
                return new int[] {w, h};
        }
    }

    /** Whether the rectangle stays clear of every control already placed; one that overlaps is left to Android. */
    private static boolean separate(ArrayList<Placement> placed, Rect rect) {
        ArrayList<Rect> rects = new ArrayList<>(placed.size());
        for (Placement p : placed) rects.add(p.clip);
        return clear(rects, rect);
    }

    static boolean clear(java.util.List<Rect> placed, Rect rect) {
        for (Rect other : placed)
            if (Rect.intersects(other, rect)) return false;
        return true;
    }

    /** Whether the node is a control whatever its size, which for one not shown yet is not known. */
    private static boolean candidate(View host, AccessibilityNodeInfo info) {
        CharSequence text = info.getText(), description = info.getContentDescription();
        if ((text != null && text.length() != 0) || (description != null && description.length() != 0)) return false;
        AccessibilityNodeInfo.RangeInfo range = info.getRangeInfo();
        return ComposeNativeControlStyle.classify(
                info.getClassName() == null ? "" : info.getClassName().toString(),
                info.isEnabled(), info.isCheckable(), info.isChecked(),
                range == null ? -1 : range.getType(), range == null ? 0 : range.getMin(),
                range == null ? 0 : range.getMax(), range == null ? 0 : range.getCurrent(),
                1, 1, host.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) != null;
    }

    /** The control the node is, or null; `local` its rectangle on the host, or null for the size seen in its semantics. */
    private static ComposeNativeControlStyle.Control classify(View host, AccessibilityNodeInfo info, Rect local) {
        CharSequence text = info.getText(), description = info.getContentDescription();
        if ((text != null && text.length() != 0) || (description != null && description.length() != 0)) return null;
        Rect size = local;
        if (size == null) {
            size = new Rect();
            info.getBoundsInScreen(size);
        }
        if (size.isEmpty()) return null;
        AccessibilityNodeInfo.RangeInfo range = info.getRangeInfo();
        ComposeNativeControlStyle.Control control = ComposeNativeControlStyle.classify(
                info.getClassName() == null ? "" : info.getClassName().toString(),
                info.isEnabled(), info.isCheckable(), info.isChecked(),
                range == null ? -1 : range.getType(), range == null ? 0 : range.getMin(),
                range == null ? 0 : range.getMax(), range == null ? 0 : range.getCurrent(),
                size.width(), size.height(), host.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL);
        if (control == null) return null;
        if ((control.kind == Gfx.CONTROL_WIDGET_BUSY || control.kind == Gfx.CONTROL_WIDGET_PROGRESS_CIRCLE)
                && Math.abs(size.width() - size.height()) > 1) return null;
        return control;
    }

    /**
     * The control's rectangle and the part of it shown, on the host, from its bounds on the screen -- which Compose gives
     * already cut by the scrolling container the control is in and by the visible part of the host. A control touching
     * one of their edges may be cut: it takes the full size its class was last seen at, `known` (width, height), anchored
     * at the edge away from the cut, and shows only the part inside. Null when that size is unknown or it is cut on both
     * sides.
     */
    static Rect[] placement(Rect control, Rect scroll, Rect visible, int hostX, int hostY, int scrollX, int scrollY,
                            int[] known) {
        if (control == null || control.isEmpty() || visible == null || !Rect.intersects(visible, control)) return null;
        Rect shown = new Rect(control);
        if (!shown.intersect(visible)) return null;
        if (scroll != null && (scroll.isEmpty() || !shown.intersect(scroll))) return null;
        Rect bound = new Rect(visible);
        if (scroll != null && !bound.intersect(scroll)) return null;
        boolean cutLeft = shown.left <= bound.left, cutRight = shown.right >= bound.right;
        boolean cutTop = shown.top <= bound.top, cutBottom = shown.bottom >= bound.bottom;
        Rect full = new Rect(shown);
        if (cutLeft || cutRight || cutTop || cutBottom) {
            if (known == null) return null;
            if (known[0] > full.width()) {
                if (cutLeft == cutRight) return null;
                if (cutLeft) full.left = full.right - known[0];
                else full.right = full.left + known[0];
            }
            if (known[1] > full.height()) {
                if (cutTop == cutBottom) return null;
                if (cutTop) full.top = full.bottom - known[1];
                else full.bottom = full.top + known[1];
            }
        }
        int dx = -hostX + scrollX, dy = -hostY + scrollY;
        full.offset(dx, dy);
        shown.offset(dx, dy);
        return new Rect[] {full, shown};
    }

    /** Whether the bounds lie wholly inside the scrolling container and the visible host, so their size is whole. */
    static boolean whole(Rect control, Rect scroll, Rect visible) {
        return control.left > visible.left && control.top > visible.top && control.right < visible.right
                && control.bottom < visible.bottom && (scroll == null || (control.left > scroll.left
                && control.top > scroll.top && control.right < scroll.right && control.bottom < scroll.bottom));
    }

    /*
     * Translations -- a screen or window sliding in -- move the host and its semantics bounds alike, so its controls stay
     * native through them; only a scale or rotation leaves the controls to Android.
     */
    private static boolean simpleTransform(View view) {
        for (View current = view; current != null;) {
            if (!current.hasIdentityMatrix() && (current.getScaleX() != 1f || current.getScaleY() != 1f
                    || current.getRotation() != 0f || current.getRotationX() != 0f || current.getRotationY() != 0f))
                return false;
            ViewParent parent = current.getParent();
            current = parent instanceof View ? (View) parent : null;
        }
        return true;
    }

    private static void fallback(String why, Throwable failure) {
        if (fallbackLogged) return;
        fallbackLogged = true;
        Log.w("AuroraStyle", "ACL aurora-style: Compose semantic controls Android fallback: " + why, failure);
    }
}
