package megler;

import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.content.res.AuroraThemeIcons;
import android.view.View;
import android.view.ViewTreeObserver;
import android.widget.EditText;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Replaces an eligible Android editor's drawing and touch surface with Silica's TextField. */
public final class NativeTextOverlay {
    private static Session active;

    private NativeTextOverlay() {}

    public static boolean show(EditText view) {
        if (!NativeUi.enabled()) return false;
        NativeComposeTextOverlay.closeActive();
        if (active != null) {
            if (active.view == view) return true;
            active.close();
        }
        if (!NativeTextSession.eligible(view) || !view.isEnabled()) return false;

        Session session = new Session(view);
        if (!InputMethods.claimNativeEditor(view)) return false;
        active = session;
        String payload = session.snapshot();
        if (payload == null) {
            session.close();
            return false;
        }
        session.request = UiActions.open(payload, session.listener, UiActions.ownerOf(view.getContext()),
                session::close);
        if (session.request == 0) {
            session.close();
            return false;
        }
        session.model = payload;
        view.invalidate();
        view.getViewTreeObserver().addOnPreDrawListener(session);
        view.addOnAttachStateChangeListener(session);
        android.util.Log.i("NativeText", "ACL native-ime: app editor opened");
        return true;
    }

    public static boolean hidesText(View view) {
        return active != null && active.view == view && active.request != 0;
    }

    public static void focusChanged(View oldView, View newView) {
        if (active != null && active.view == oldView && oldView != newView) active.close();
        NativeComposeTextOverlay.focusChanged(oldView, newView);
    }

    public static void refresh(View view) {
        if (active != null && active.view == view) active.update();
        NativeComposeTextOverlay.refresh(view);
    }

    public static void closeActive() {
        if (active != null) active.close();
    }

    private static final class Session implements ViewTreeObserver.OnPreDrawListener, View.OnAttachStateChangeListener {
        final EditText view;
        final NativeTextSession text;
        final NativeUiIcon.Cache[] iconCache = {
                new NativeUiIcon.Cache(), new NativeUiIcon.Cache(),
                new NativeUiIcon.Cache(), new NativeUiIcon.Cache()
        };
        boolean reportedIcons, reportedHiddenIcons;
        final UiActions.TextListener listener = new UiActions.TextListener() {
            @Override public void onText(String payload) {
                if (active != Session.this) return;
                try {
                    text.apply(payload);
                    update();
                } catch (IllegalArgumentException | IllegalStateException failure) {
                    android.util.Log.w("NativeText", "ACL native-ime: app editor action failed", failure);
                    close();
                }
            }

            @Override public void onAction(int action, int value) {
                if (action == UiActions.DISMISS || action == UiActions.BACK || action == UiActions.FAILED)
                    close();
            }
        };
        int request;
        String model;
        boolean closing;

        Session(EditText view) {
            this.view = view;
            text = new NativeTextSession(view);
        }

        String snapshot() {
            if (view.getWidth() <= 0 || view.getHeight() <= 0) return null;
            try {
                int[] location = new int[2];
                view.getLocationOnScreen(location);
                Rect visible = new Rect();
                if (!view.getGlobalVisibleRect(visible)) return null;
                Drawable[] icons = view.getCompoundDrawables();
                JSONArray nativeIcons = new JSONArray();
                boolean[] shown = new boolean[icons.length];
                for (int i = 0; i < icons.length; ++i) {
                    Drawable icon = icons[i];
                    if (icon == null || !icon.isVisible() || !AuroraThemeIcons.isSystemIcon(icon)
                            || icon.getBounds().isEmpty()) {
                        iconCache[i].clear();
                        if (icon != null && !reportedHiddenIcons) {
                            reportedHiddenIcons = true;
                            android.util.Log.i("NativeText", "ACL native-ime: unmapped field icon hidden");
                        }
                        continue;
                    }
                    String encoded = iconCache[i].encode(icon, 96);
                    if (encoded == null) continue;
                    Rect bounds = icon.getBounds();
                    int width = bounds.width(), height = bounds.height();
                    int x = i == 0 ? view.getPaddingLeft()
                            : i == 2 ? view.getWidth() - view.getPaddingRight() - width
                            : view.getCompoundPaddingLeft()
                                    + (view.getWidth() - view.getCompoundPaddingLeft()
                                       - view.getCompoundPaddingRight() - width) / 2;
                    int y = i == 1 ? view.getPaddingTop()
                            : i == 3 ? view.getHeight() - view.getPaddingBottom() - height
                            : view.getExtendedPaddingTop()
                                    + (view.getHeight() - view.getExtendedPaddingTop()
                                       - view.getExtendedPaddingBottom() - height) / 2;
                    nativeIcons.put(new JSONObject().put("source", encoded).put("x", x).put("y", y)
                            .put("width", width).put("height", height));
                    shown[i] = true;
                    if (!reportedIcons) {
                        reportedIcons = true;
                        android.util.Log.i("NativeText", "ACL native-ime: Aurora field icon shown");
                    }
                }
                JSONObject anchor = new JSONObject()
                        .put("x", location[0]).put("y", location[1])
                        .put("width", view.getWidth()).put("height", view.getHeight())
                        .put("screenWidth", Native.screenWidth()).put("screenHeight", Native.screenHeight())
                        .put("paddingLeft", shown[0] ? view.getCompoundPaddingLeft() : view.getPaddingLeft())
                        .put("paddingRight", shown[2] ? view.getCompoundPaddingRight() : view.getPaddingRight())
                        .put("textSize", view.getTextSize());
                return new JSONObject().put("kind", "textEditor")
                        .put("editor", text.snapshot()).put("anchor", anchor)
                        .put("icons", nativeIcons).toString();
            } catch (JSONException | IllegalStateException failure) {
                android.util.Log.w("NativeText", "ACL native-ime: app editor state unavailable", failure);
                return null;
            }
        }

        void update() {
            if (closing || active != this || request == 0) return;
            if (!NativeTextSession.eligible(view) || !view.isEnabled()) {
                close();
                return;
            }
            String next = snapshot();
            if (next == null || next.equals(model)) return;
            if (!UiActions.update(request, next)) {
                android.util.Log.w("NativeText", "ACL native-ime: app editor update was not accepted");
                close();
                return;
            }
            model = next;
        }

        @Override public boolean onPreDraw() {
            update();
            return true;
        }

        @Override public void onViewAttachedToWindow(View view) {}

        @Override public void onViewDetachedFromWindow(View view) {
            close();
        }

        void close() {
            if (closing) return;
            closing = true;
            for (NativeUiIcon.Cache cache : iconCache) cache.clear();
            if (active == this) active = null;
            ViewTreeObserver observer = view.getViewTreeObserver();
            if (observer.isAlive()) observer.removeOnPreDrawListener(this);
            view.removeOnAttachStateChangeListener(this);
            int id = request;
            request = 0;
            if (id != 0) {
                view.invalidate();
                UiActions.close(id);
                android.util.Log.i("NativeText", "ACL native-ime: app editor closed");
            }
            InputMethods.releaseNativeEditor(view);
        }
    }
}
