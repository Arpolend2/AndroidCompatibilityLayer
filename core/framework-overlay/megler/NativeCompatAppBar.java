package megler;

import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.view.ViewTreeObserver;
import android.view.Window;
import android.view.MenuItem;
import android.widget.ImageView;
import android.widget.TextView;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.IdentityHashMap;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Bridges recognizable AppCompat toolbars without changing their Android views. */
public final class NativeCompatAppBar implements ViewTreeObserver.OnPreDrawListener {
    private static final IdentityHashMap<View, Boolean> suppressed = new IdentityHashMap<>();
    private final DecorView decor;
    private final Window window;
    private final float density;
    private final NativeComposeAppBar compose;
    private final IdentityHashMap<View, NativeUiIcon.Cache> icons = new IdentityHashMap<>();
    private final ArrayList<View> buttons = new ArrayList<>();
    private ViewGroup bar;
    private int request, revision;
    private long retryAt, searchAt;
    private boolean ready, stopped, searchScheduled;
    private String model;

    public NativeCompatAppBar(DecorView decor, Window window) {
        this.decor = decor;
        this.window = window;
        density = decor.getResources().getDisplayMetrics().density;
        compose = new NativeComposeAppBar(decor, window, this);
    }

    public void attach() {
        if (!NativeUi.enabled()) return;
        decor.getViewTreeObserver().addOnPreDrawListener(this);
        compose.attach();
    }
    public void detach() {
        compose.detach();
        decor.getViewTreeObserver().removeOnPreDrawListener(this);
        close();
    }
    public void focusChanged(boolean focused) {
        compose.focusChanged(focused);
        if (focused) { stopped = false; decor.post(this::sync); }
        else close();
    }
    @Override public boolean onPreDraw() { sync(); return true; }
    boolean active() { return request != 0; }

    public static boolean suppressesDrawing(View view) {
        return NativeUi.enabled() && (suppressed.containsKey(view) || (view instanceof android.widget.Toolbar
                && ((android.widget.Toolbar) view).meglerNativeAppBarReady()));
    }

    public static void invalidateDrawing(View view) {
        view.invalidate();
        ViewParent parent = view.getParent();
        if (parent instanceof View) ((View) parent).invalidate();
    }

    private static boolean named(View view, String androidX, String support) {
        for (Class<?> type = view.getClass(); type != null; type = type.getSuperclass()) {
            String name = type.getName();
            if (androidX.equals(name) || support.equals(name)) return true;
        }
        return false;
    }

    private boolean eligible(View view) {
        if (!(view instanceof ViewGroup) || !view.isShown() || !view.hasWindowFocus()
                || !view.isAttachedToWindow() || view.getVisibility() != View.VISIBLE) return false;
        for (View current = view; current != null;) {
            if (current.getAlpha() != 1f || !current.hasIdentityMatrix()
                    || current.getAnimation() != null) return false;
            ViewParent parent = current.getParent();
            current = parent instanceof View ? (View) parent : null;
        }
        int[] location = new int[2];
        view.getLocationInWindow(location);
        if (location[1] < 0 || location[1] > 150 * density || view.getHeight() <= 0
                || view.getHeight() > 150 * density || view.getWidth() < decor.getWidth() / 2
                || Native.screenWidth() <= 0 || Native.screenHeight() <= 0) return false;
        Rect visible = new Rect();
        if (!view.getGlobalVisibleRect(visible) || visible.width() != view.getWidth()
                || visible.height() != view.getHeight()) return false;
        View current = view;
        Rect otherBounds = new Rect();
        while (current != decor && current.getParent() instanceof ViewGroup) {
            ViewGroup parent = (ViewGroup) current.getParent();
            for (int i = 0; i < parent.getChildCount(); i++) {
                View other = parent.getChildAt(i);
                if (other != current && other.getVisibility() == View.VISIBLE && other.getAlpha() > 0
                        && other.getGlobalVisibleRect(otherBounds) && Rect.intersects(visible, otherBounds))
                    return false;
            }
            current = parent;
        }
        return current == decor;
    }

    private void find(View view, ArrayList<ViewGroup> found, int[] budget, int[] location) {
        if (--budget[0] < 0 || found.size() > 1 || view.getVisibility() != View.VISIBLE) return;
        if (!(view instanceof ViewGroup)) return;
        if (view instanceof android.widget.Toolbar
                || named(view, "androidx.appcompat.widget.Toolbar", "android.support.v7.widget.Toolbar")) {
            if (eligible(view)) found.add((ViewGroup) view);
            return;
        }
        view.getLocationInWindow(location);
        if (location[1] > 150 * density || location[1] + view.getHeight() <= 0) return;
        ViewGroup group = (ViewGroup) view;
        for (int i = 0; budget[0] >= 0 && found.size() < 2 && i < group.getChildCount(); i++)
            find(group.getChildAt(i), found, budget, location);
    }

    private static Object property(View view, String name) throws ReflectiveOperationException {
        Method method = view.getClass().getMethod(name);
        try {
            return method.invoke(view);
        } catch (InvocationTargetException failure) {
            throw new ReflectiveOperationException(name + " failed", failure.getCause());
        }
    }

    private static String text(Object value) { return value instanceof CharSequence ? value.toString() : ""; }

    private static boolean simpleButton(View view) {
        if (!view.isClickable() || view instanceof android.widget.CompoundButton
                || view instanceof android.widget.EditText) return false;
        String name = view.getClass().getName();
        return "androidx.appcompat.view.menu.ActionMenuItemView".equals(name)
                || "android.support.v7.view.menu.ActionMenuItemView".equals(name)
                || "androidx.appcompat.widget.AppCompatImageButton".equals(name)
                || "android.support.v7.widget.AppCompatImageButton".equals(name)
                || "androidx.appcompat.widget.AppCompatButton".equals(name)
                || "android.support.v7.widget.AppCompatButton".equals(name)
                || "android.widget.ImageButton".equals(name) || "android.widget.Button".equals(name)
                || "androidx.appcompat.widget.ActionMenuPresenter$OverflowMenuButton".equals(name)
                || "android.support.v7.widget.ActionMenuPresenter$OverflowMenuButton".equals(name);
    }

    private static boolean fullyVisible(View view) {
        if (!view.isShown() || view.getAlpha() != 1f || !view.hasIdentityMatrix()
                || view.getAnimation() != null || view.getWidth() <= 0 || view.getHeight() <= 0) return false;
        Rect visible = new Rect();
        return view.getGlobalVisibleRect(visible) && visible.width() == view.getWidth()
                && visible.height() == view.getHeight();
    }

    private static boolean simpleMenuItem(View view) throws ReflectiveOperationException {
        String name = view.getClass().getName();
        if (!"androidx.appcompat.view.menu.ActionMenuItemView".equals(name)
                && !"android.support.v7.view.menu.ActionMenuItemView".equals(name)) return true;
        Object item = property(view, "getItemData");
        return item instanceof MenuItem && !((MenuItem) item).isCheckable();
    }

    private static Drawable buttonIcon(View button) {
        if (button instanceof ImageView) return ((ImageView) button).getDrawable();
        if (button instanceof TextView) {
            Drawable[] drawables = ((TextView) button).getCompoundDrawables();
            Drawable found = null;
            if (drawables != null) for (Drawable drawable : drawables) {
                if (drawable == null) continue;
                if (found != null) throw new IllegalArgumentException("multiple button icons");
                found = drawable;
            }
            return found;
        }
        return null;
    }

    private String icon(View view, Drawable drawable) {
        NativeUiIcon.Cache cache = icons.get(view);
        if (cache == null) {
            cache = new NativeUiIcon.Cache();
            icons.put(view, cache);
        }
        return cache.encode(drawable, Math.min(128, Math.max(1, (int) (48 * density))));
    }

    private boolean collectActions(ViewGroup group, ArrayList<View> result) throws ReflectiveOperationException {
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child.getVisibility() != View.VISIBLE) continue;
            if (!simpleButton(child) || !fullyVisible(child) || !simpleMenuItem(child)) return false;
            result.add(child);
        }
        return true;
    }

    private void sync() {
        if (stopped || !window.meglerIsActivityWindow() || window.isFloating() || window.isDestroyed()
                || !decor.isAttachedToWindow() || !decor.hasWindowFocus()) { close(); return; }
        View platform = decor.actionBarView();
        if (platform != null && platform.isShown()) { close(); return; }
        long now = android.os.SystemClock.uptimeMillis();
        if (request == 0 && now < retryAt) return;
        if (bar == null && now < searchAt) {
            if (!searchScheduled) {
                searchScheduled = true;
                decor.postDelayed(() -> { searchScheduled = false; sync(); }, searchAt - now);
            }
            return;
        }
        searchAt = now + 250;
        ArrayList<ViewGroup> found = new ArrayList<>();
        int[] budget = {2048};
        find(decor, found, budget, new int[2]);
        if (budget[0] < 0 || found.size() != 1
                || !named(found.get(0), "androidx.appcompat.widget.Toolbar",
                        "android.support.v7.widget.Toolbar")) { close(); return; }
        if (bar != found.get(0)) { close(); bar = found.get(0); }
        try {
            String title = text(property(bar, "getTitle"));
            String subtitle = text(property(bar, "getSubtitle"));
            Object logoValue = property(bar, "getLogo");
            Drawable logoDrawable = logoValue instanceof Drawable ? (Drawable) logoValue : null;
            View logoView = null;
            ArrayList<View> nextButtons = new ArrayList<>();
            for (int i = 0; i < bar.getChildCount(); i++) {
                View child = bar.getChildAt(i);
                if (child.getVisibility() != View.VISIBLE) continue;
                if (!fullyVisible(child)) { close(); return; }
                if (named(child, "androidx.appcompat.widget.ActionMenuView",
                        "android.support.v7.widget.ActionMenuView") && child instanceof ViewGroup) {
                    if (!collectActions((ViewGroup) child, nextButtons)) { close(); return; }
                } else if (simpleButton(child)) nextButtons.add(child);
                else if (child instanceof ImageView && !child.isClickable()
                        && logoDrawable != null && ((ImageView) child).getDrawable() == logoDrawable) logoView = child;
                else if ((child.getClass() == TextView.class
                        || "androidx.appcompat.widget.AppCompatTextView".equals(child.getClass().getName())
                        || "android.support.v7.widget.AppCompatTextView".equals(child.getClass().getName()))
                        && !child.isClickable()
                        && (text(((TextView) child).getText()).equals(title)
                            || text(((TextView) child).getText()).equals(subtitle))
                        && buttonIcon(child) == null) { }
                else { close(); return; }
            }
            if (nextButtons.isEmpty() || nextButtons.size() > 64 || (logoDrawable != null && logoView == null)) {
                close();
                return;
            }
            JSONArray items = new JSONArray();
            boolean mappedIcon = false;
            for (View button : nextButtons) {
                Drawable drawable = buttonIcon(button);
                String themeIcon = drawable == null ? null : NativeUiIcon.appBarThemeSource(drawable);
                String image = themeIcon != null ? themeIcon : drawable == null ? "" : icon(button, drawable);
                if (image == null) { fallback("icon unavailable"); return; }
                if (themeIcon != null) mappedIcon = true;
                CharSequence label = button instanceof TextView ? ((TextView) button).getText() : null;
                CharSequence description = button.getContentDescription();
                if (image.isEmpty() && (label == null || label.length() == 0)) { close(); return; }
                if (!image.isEmpty() && label != null && label.length() != 0) { close(); return; }
                items.put(new JSONObject().put("text", label == null ? "" : label.toString())
                        .put("icon", image).put("description", description == null ? "" : description.toString())
                        .put("iconMirrored", themeIcon != null && drawable.isAutoMirrored()
                                && drawable.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL)
                        .put("iconAlpha", themeIcon == null ? 255 : drawable.getAlpha())
                        .put("enabled", button.isEnabled()));
            }
            String logo = logoView == null ? "" : icon(logoView, logoDrawable);
            if (logo == null) { fallback("icon unavailable"); return; }
            for (View old : new ArrayList<>(icons.keySet()))
                if (!nextButtons.contains(old) && old != logoView) icons.remove(old).clear();
            int[] location = new int[2];
            bar.getLocationOnScreen(location);
            JSONObject anchor = new JSONObject().put("x", location[0]).put("y", location[1])
                    .put("width", bar.getWidth()).put("height", bar.getHeight())
                    .put("screenWidth", Native.screenWidth()).put("screenHeight", Native.screenHeight());
            JSONObject data = new JSONObject().put("title", title).put("subtitle", subtitle)
                    .put("logo", logo).put("anchor", anchor).put("items", items);
            String current = data.toString();
            if (current.length() > 262144) { fallback("native model too large"); return; }
            if (current.equals(model) && nextButtons.equals(buttons)) return;
            int nextRevision = revision == 32767 ? 1 : revision + 1;
            data.put("revision", nextRevision);
            if (request == 0) {
                int id = UiActions.openAppBar(data.toString(), this::action,
                        UiActions.ownerOf(bar.getContext()), () -> { stopped = true; close(); });
                if (id == 0) { fallback("native request unavailable"); return; }
                request = id;
                decor.postDelayed(() -> {
                    if (request == id && !ready) fallback("native timed out");
                }, 2000);
            } else if (!UiActions.updateAppBar(request, data.toString())) {
                fallback("native update failed");
                return;
            }
            revision = nextRevision;
            model = current;
            buttons.clear();
            buttons.addAll(nextButtons);
            if (mappedIcon) android.util.Log.i("AuroraStyle", "ACL aurora-appbar: mapped theme icon");
        } catch (ReflectiveOperationException | JSONException | RuntimeException | LinkageError failure) {
            android.util.Log.w("AuroraStyle", "ACL aurora-appbar: AppCompat model unavailable, Android fallback", failure);
            close();
        }
    }

    private void action(int action, int value) {
        if (request == 0) return;
        if (action == UiActions.SELECT && value == -1) {
            int currentRequest = request;
            sync();
            if (request != currentRequest || bar == null || !eligible(bar)) return;
            ready = true;
            suppressed.put(bar, Boolean.TRUE);
            invalidateDrawing(bar);
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native ready (AppCompat), Android drawing suppressed");
            return;
        }
        if (action != UiActions.SELECT) { fallback("native failed"); return; }
        int currentRequest = request;
        sync();
        if (request != currentRequest) return;
        int index = value & 0xffff;
        if (!ready || value >>> 16 != revision || index >= buttons.size() || bar == null || !eligible(bar)) return;
        View target = buttons.get(index);
        ViewParent parent = target.getParent();
        if (parent instanceof View && (parent == bar || ((View) parent).getParent() == bar)
                && target.getVisibility() == View.VISIBLE && target.isEnabled() && simpleButton(target)) {
            android.util.Log.i("AuroraStyle", "ACL aurora-appbar: native action (AppCompat)");
            UiActions.noteAppBarTouch();
            target.performClick();
        }
    }

    private void fallback(String reason) {
        android.util.Log.w("AuroraStyle", "ACL aurora-appbar: " + reason + " (AppCompat), Android fallback");
        close();
        retryAt = android.os.SystemClock.uptimeMillis() + 2000;
        decor.postDelayed(this::sync, 2000);
    }

    private void close() {
        int id = request;
        if (bar != null && suppressed.remove(bar) != null) invalidateDrawing(bar);
        request = 0;
        ready = false;
        model = null;
        buttons.clear();
        for (NativeUiIcon.Cache cache : icons.values()) cache.clear();
        icons.clear();
        bar = null;
        if (id != 0) UiActions.close(id);
    }
}
