package android.content.res;

import android.util.AttributeSet;
import android.util.TypedValue;
import java.lang.reflect.Proxy;
import java.util.HashMap;

public final class PlatformDefaultStyleTest {
    private static final int PLATFORM_THEME = 0x01030001, PLATFORM_STYLE = 0x01030002;
    private static final int APP_THEME = 0x7f030001, APP_STYLE = 0x7f030002;
    private static final int EMPTY_STYLE = 0x7f030003, MISSING_STYLE = 0x7f030004;
    private static final int STYLE_ATTR = 0x01010001, DRAWABLE_ATTR = 0x01010002;
    private static final int VALUE_ATTR = 0x01010003, ICON = 0x01080001, OTHER_ICON = 0x01080002;

    private static final class FakeResources extends Resources {
        final HashMap<Integer, Bag> bags = new HashMap<>();
        int resolvedIcon = ICON;
        boolean iconIsThemeAlias;
        boolean allowClassification = true;
        FakeResources() { super((ClassLoader) null); }
        @Override boolean meglerCanClassifyPlatformDefaults() { return allowClassification; }
        @Override public Bag meglerBag(int id) { return bags.get(id); }
        @Override public boolean meglerValue(int id, TypedValue out, boolean resolve) {
            if (id != ICON) return false;
            out.type = iconIsThemeAlias ? TypedValue.TYPE_ATTRIBUTE : TypedValue.TYPE_STRING;
            out.data = iconIsThemeAlias ? VALUE_ATTR : 0;
            out.string = iconIsThemeAlias ? null : "res/drawable/icon.png";
            out.resourceId = resolvedIcon;
            return true;
        }
        Bag bag(int id) {
            Bag bag = new Bag();
            bags.put(id, bag);
            return bag;
        }
    }

    private static void put(Resources.Bag bag, int attr, int type, int value, int origin) {
        bag.put(attr, type, value, null, 0, origin);
    }

    private static AttributeSet attributes(final int style, final boolean explicitDrawable) {
        return (AttributeSet) Proxy.newProxyInstance(AttributeSet.class.getClassLoader(),
                new Class<?>[] { AttributeSet.class }, (proxy, method, args) -> {
                    switch (method.getName()) {
                    case "getStyleAttribute": return style;
                    case "getAttributeCount": return explicitDrawable ? 1 : 0;
                    case "getAttributeNameResource": return DRAWABLE_ATTR;
                    case "getAttributeValue": return "explicit";
                    default:
                        if (method.getReturnType() == boolean.class) return false;
                        if (method.getReturnType() == int.class) return 0;
                        if (method.getReturnType() == float.class) return 0f;
                        return null;
                    }
                });
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static boolean platform(Resources.Theme theme, AttributeSet attrs) {
        TypedArray values = theme.obtainStyledAttributes(attrs, new int[] { DRAWABLE_ATTR }, STYLE_ATTR, 0);
        boolean result = values.meglerIsPlatformDefault(0);
        values.recycle();
        return result;
    }

    public static void main(String[] args) {
        check(!new Resources((ClassLoader) null).meglerCanClassifyPlatformDefaults(),
                "resources without an implementation are not classified");
        FakeResources resources = new FakeResources();
        Resources.Bag systemTheme = resources.bag(PLATFORM_THEME);
        put(systemTheme, STYLE_ATTR, TypedValue.TYPE_REFERENCE, PLATFORM_STYLE, PLATFORM_THEME);
        Resources.Bag systemStyle = resources.bag(PLATFORM_STYLE);
        put(systemStyle, DRAWABLE_ATTR, TypedValue.TYPE_REFERENCE, ICON, PLATFORM_STYLE);
        Resources.Theme theme = resources.newTheme();
        theme.applyStyle(PLATFORM_THEME, true);
        check(platform(theme, null), "platform default");
        resources.allowClassification = false;
        check(!platform(theme, null), "unknown or overridden resources");
        resources.allowClassification = true;
        check(!platform(theme, attributes(0, true)), "explicit XML drawable");
        check(!platform(theme, attributes(PLATFORM_STYLE, false)), "explicit platform XML style");
        TypedArray fallbackStyle = theme.obtainStyledAttributes(null, new int[] { DRAWABLE_ATTR }, 0, PLATFORM_STYLE);
        check(!fallbackStyle.meglerIsPlatformDefault(0), "explicit default style resource");
        fallbackStyle.recycle();

        Resources.Bag explicitStyle = resources.bag(APP_STYLE);
        put(explicitStyle, DRAWABLE_ATTR, TypedValue.TYPE_REFERENCE, ICON, PLATFORM_STYLE);
        check(!platform(theme, attributes(APP_STYLE, false)), "explicit style inherits platform drawable");
        resources.bag(EMPTY_STYLE);
        check(!platform(theme, attributes(EMPTY_STYLE, false)), "explicit style without drawable keeps default unchanged");
        check(!platform(theme, attributes(MISSING_STYLE, false)), "unresolved explicit style is not proven default");

        Resources.Bag appTheme = resources.bag(APP_THEME);
        put(appTheme, STYLE_ATTR, TypedValue.TYPE_REFERENCE, PLATFORM_STYLE, APP_THEME);
        theme.applyStyle(APP_THEME, true);
        check(!platform(theme, null), "app explicitly selects platform style");
        Resources.Theme appCopy = resources.newTheme();
        appCopy.setTo(theme);
        check(!platform(appCopy, null), "theme copy retains app origin");

        put(appTheme, STYLE_ATTR, TypedValue.TYPE_REFERENCE, PLATFORM_STYLE, PLATFORM_THEME);
        theme.applyStyle(APP_THEME, true);
        check(platform(theme, null), "app theme inherits platform default");
        put(systemStyle, DRAWABLE_ATTR, TypedValue.TYPE_ATTRIBUTE, VALUE_ATTR, PLATFORM_STYLE);
        put(appTheme, VALUE_ATTR, TypedValue.TYPE_REFERENCE, ICON, APP_THEME);
        theme.applyStyle(APP_THEME, true);
        check(!platform(theme, null), "app overrides referenced theme attribute");

        put(appTheme, VALUE_ATTR, TypedValue.TYPE_REFERENCE, ICON, PLATFORM_THEME);
        theme.applyStyle(APP_THEME, true);
        check(platform(theme, null), "platform attribute chain");
        theme.rebase();
        check(platform(theme, null), "theme rebase retains origin");
        put(systemStyle, DRAWABLE_ATTR, TypedValue.TYPE_REFERENCE, ICON, PLATFORM_STYLE);
        resources.iconIsThemeAlias = true;
        check(!platform(theme, null), "resource alias through theme is not proven");
        resources.iconIsThemeAlias = false;
        put(systemStyle, DRAWABLE_ATTR, TypedValue.TYPE_ATTRIBUTE, VALUE_ATTR, PLATFORM_STYLE);
        resources.resolvedIcon = OTHER_ICON;
        check(!platform(theme, null), "resource alias does not claim proven default");

        Resources.Theme copy = resources.newTheme();
        copy.setTo(theme);
        resources.resolvedIcon = ICON;
        check(platform(copy, null), "theme copy retains origin");
        System.out.println("PlatformDefaultStyleTest passed");
    }
}
