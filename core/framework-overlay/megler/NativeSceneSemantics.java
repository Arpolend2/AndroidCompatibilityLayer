package megler;

import android.view.View;
import android.view.ViewParent;
import android.widget.EditText;
import android.widget.Button;
import android.widget.TextView;
import android.widget.Toolbar;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

public final class NativeSceneSemantics {
    private NativeSceneSemantics() {}
    private static boolean sToolbarReflectionWarning;

    public static int panelRole(View view) {
        if (view instanceof Toolbar) return Gfx.SEMANTIC_TOP_PANEL;
        for (Class<?> type = view.getClass(); type != null; type = type.getSuperclass()) {
            String name = type.getName();
            if ("androidx.appcompat.widget.Toolbar".equals(name))
                return Gfx.SEMANTIC_TOP_PANEL;
            if ("com.google.android.material.bottomnavigation.BottomNavigationView".equals(name) ||
                    "android.support.design.widget.BottomNavigationView".equals(name) ||
                    "com.bandcamp.android.root.Switcher".equals(name))
                return Gfx.SEMANTIC_BOTTOM_PANEL;
        }
        return 0;
    }

    public static int sceneRole(View view) {
        int panel = panelRole(view);
        return panel != 0 ? panel : textRole(view);
    }

    private static boolean transparentBackground(View view) {
        android.graphics.drawable.Drawable background = view.meglerSceneBackground();
        return background == null ||
                (background instanceof android.graphics.drawable.RippleDrawable &&
                 ((android.graphics.drawable.RippleDrawable) background).getNumberOfLayers() == 0);
    }

    private static boolean unobscuredPanel(View view) {
        for (ViewParent p = view.getParent(); p instanceof View; p = p.getParent()) {
            View ancestor = (View) p;
            if (panelRole(ancestor) != 0) return true;
            if (!transparentBackground(ancestor)) return false;
        }
        return false;
    }

    public static boolean insidePanel(View view) {
        for (ViewParent p = view.getParent(); p instanceof View; p = p.getParent())
            if (panelRole((View) p) != 0) return true;
        return false;
    }

    public static boolean panelRipple(View view, android.graphics.drawable.Drawable background) {
        if (!view.meglerSceneHasDirectInput() ||
                !(background instanceof android.graphics.drawable.RippleDrawable) ||
                ((android.graphics.drawable.RippleDrawable) background).getNumberOfLayers() != 0)
            return false;
        return unobscuredPanel(view);
    }

    public static int panelIconRole(View view, android.graphics.drawable.Drawable drawable) {
        if (!(view instanceof android.widget.ImageView) || drawable == null || !unobscuredPanel(view)) return 0;
        ViewParent parent = view.getParent();
        String name = view.getClass().getName();
        if (parent instanceof View &&
                "com.bandcamp.android.root.Switcher".equals(parent.getClass().getName()) &&
                ("com.bandcamp.android.home.widget.SwitcherButton".equals(name) ||
                 "com.bandcamp.android.shared.ui.SwitcherButton".equals(name) ||
                 "com.bandcamp.android.collection.view.SwitcherButton".equals(name) ||
                 "com.bandcamp.android.radio.view.RadioSwitcherButton".equals(name))) {
            return view.isSelected() || view.isPressed() ? Gfx.SEMANTIC_PANEL_ICON_ACTIVE
                                                        : Gfx.SEMANTIC_PANEL_ICON;
        }
        android.graphics.drawable.Drawable current = drawable.getCurrent();
        if (!(current instanceof android.graphics.drawable.VectorDrawable)) return 0;
        for (ViewParent p = parent; p instanceof View; p = p.getParent()) {
            View ancestor = (View) p;
            String ancestorName = ancestor.getClass().getName();
            if ("androidx.appcompat.widget.ActionMenuView".equals(ancestorName) ||
                    "com.google.android.material.navigation.NavigationBarItemView".equals(ancestorName) ||
                    "com.google.android.material.bottomnavigation.BottomNavigationItemView".equals(ancestorName)) {
                boolean active = view.isSelected() || view.isPressed() ||
                        ancestor.isSelected() || ancestor.isPressed();
                return active ? Gfx.SEMANTIC_PANEL_ICON_ACTIVE : Gfx.SEMANTIC_PANEL_ICON;
            }
            if (panelRole(ancestor) != 0) break;
        }
        return 0;
    }

    public static int textRole(View view) {
        if (view instanceof EditText) return Gfx.SEMANTIC_EDIT_TEXT;
        if (view instanceof Button) return Gfx.SEMANTIC_BUTTON_TEXT;
        if (!(view instanceof TextView) || ((TextView) view).isTextSelectable()) return 0;
        ViewParent parent = view.getParent();
        if (!view.meglerSceneHasDirectInput() &&
                parent instanceof Toolbar && ((Toolbar) parent).meglerTitleView() == view)
            return transparentBackground(view) && unobscuredPanel(view)
                    ? Gfx.SEMANTIC_PANEL_PAGE_TITLE : Gfx.SEMANTIC_PAGE_TITLE;
        if (!view.meglerSceneHasDirectInput() && parent != null) {
            for (Class<?> type = parent.getClass(); type != null; type = type.getSuperclass()) {
                if (!"androidx.appcompat.widget.Toolbar".equals(type.getName())) continue;
                try {
                    Object titleView;
                    try {
                        Method title = type.getDeclaredMethod("getTitleTextView");
                        title.setAccessible(true);
                        titleView = title.invoke(parent);
                    } catch (NoSuchMethodException missingAccessor) {
                        Field title = type.getDeclaredField("mTitleTextView");
                        title.setAccessible(true);
                        titleView = title.get(parent);
                    }
                    if (titleView == view)
                        return transparentBackground(view) && unobscuredPanel(view)
                                ? Gfx.SEMANTIC_PANEL_PAGE_TITLE : Gfx.SEMANTIC_PAGE_TITLE;
                } catch (ReflectiveOperationException | SecurityException e) {
                    if (!sToolbarReflectionWarning) {
                        sToolbarReflectionWarning = true;
                        android.util.Log.w("AuroraStyle", "Native scene: AppCompat toolbar title unavailable", e);
                    }
                }
                break;
            }
        }
        if (!view.meglerSceneHasDirectInput() && view.isAccessibilityHeading())
            return Gfx.SEMANTIC_SECTION_TITLE;
        if (transparentBackground(view) && unobscuredPanel(view)) return Gfx.SEMANTIC_PANEL_TEXT;
        return 0;
    }
}
