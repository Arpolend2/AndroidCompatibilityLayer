package android.content.res;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.Rect;
import android.graphics.Shader;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.VectorDrawable;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import megler.SystemThemeIcons;

public final class AuroraThemeIconsTest {
    private static final int APP_ICON = 0x7f080001;
    private static final class FakeResources extends Resources {
        String name = "ic_search";
        String attributeName = "colorControlNormal";
        String attributeType = "attr";
        String packageName = "example.app";
        boolean verifiedFramework;
        FakeResources() { super((ClassLoader) null); }
        @Override public String getResourceEntryName(int id) { return (id >>> 16 & 0xff) == 4 ? attributeName : name; }
        @Override public String getResourcePackageName(int id) { return packageName; }
        @Override public String getResourceTypeName(int id) { return attributeType; }
        @Override boolean meglerCanClassifyPlatformDefaults() { return verifiedFramework; }
    }
    private static class RecordingCanvas extends Canvas {
        Bitmap bitmap;
        Rect bounds;
        int alpha;
        ColorFilter filter;
        @Override public void drawBitmap(Bitmap b, Rect src, Rect dst, Paint paint) {
            bitmap = b;
            bounds = new Rect(dst);
            alpha = paint.getAlpha();
            filter = paint.getColorFilter();
        }
    }
    private static final class MirrorBitmapCanvas extends RecordingCanvas {
        int saves, restores;
        float translateX, scaleX = 1;
        @Override public int save() { saves++; return 7; }
        @Override public void restoreToCount(int count) { check(count == 7, "saved bitmap canvas restored"); restores++; }
        @Override public void translate(float x, float y) { translateX = x; }
        @Override public void scale(float x, float y) { scaleX = x; }
    }
    private static final class MirrorCanvas extends Canvas {
        final StringBuilder operations = new StringBuilder();
        @Override public int save() { operations.append("save;"); return 1; }
        @Override public void restoreToCount(int count) { operations.append("restore;"); }
        @Override public void translate(float x, float y) { operations.append("t(").append(x).append(',').append(y).append(");"); }
        @Override public void scale(float x, float y) { operations.append("s(").append(x).append(',').append(y).append(");"); }
        @Override public void drawPath(android.graphics.Path path, Paint paint) { operations.append("path;"); }
    }
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static Bitmap bitmap(int width, int height) throws Exception {
        Constructor<Bitmap> ctor = Bitmap.class.getDeclaredConstructor(
                long.class, int.class, int.class, Bitmap.Config.class, boolean.class);
        ctor.setAccessible(true);
        return ctor.newInstance(1L, width, height, Bitmap.Config.ARGB_8888, false);
    }
    private static void disableNativeLog(String name) throws Exception {
        Field field = AuroraThemeIcons.class.getDeclaredField(name);
        field.setAccessible(true);
        field.setBoolean(null, true);
    }
    private static void setVectorSize(VectorDrawable vector, String name, int value) throws Exception {
        Field field = VectorDrawable.class.getDeclaredField(name);
        field.setAccessible(true);
        field.setInt(vector, value);
    }
    private static void addStatefulPath(VectorDrawable vector) throws Exception {
        addVectorPath(vector, new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                new int[] {0xff123456, 0xff654321}), null);
    }
    private static void addVectorPath(VectorDrawable vector, ColorStateList color, android.graphics.Path shape) throws Exception {
        Class<?> pathClass = Class.forName("android.graphics.drawable.VectorDrawable$PathNode");
        Constructor<?> constructor = pathClass.getDeclaredConstructor();
        constructor.setAccessible(true);
        Object path = constructor.newInstance();
        Field fill = pathClass.getDeclaredField("fill");
        fill.setAccessible(true);
        fill.set(path, color);
        Field shapeField = pathClass.getDeclaredField("path");
        shapeField.setAccessible(true);
        shapeField.set(path, shape);
        Field rootField = VectorDrawable.class.getDeclaredField("mRoot");
        rootField.setAccessible(true);
        Object root = rootField.get(vector);
        Field kidsField = root.getClass().getDeclaredField("kids");
        kidsField.setAccessible(true);
        Object kids = kidsField.get(root);
        kids.getClass().getMethod("add", Object.class).invoke(kids, path);
    }
    private static void xmlStart(java.nio.ByteBuffer b, int tag, int[][] attrs) {
        b.putShort((short) 0x102).putShort((short) 16).putInt(36 + 20 * attrs.length).putInt(1).putInt(-1);
        b.putInt(-1).putInt(tag).putShort((short) 20).putShort((short) 20).putShort((short) attrs.length);
        b.putShort((short) 0).putShort((short) 0).putShort((short) 0);
        for (int[] attr : attrs)
            b.putInt(-1).putInt(attr[0]).putInt(-1).putShort((short) 8).put((byte) 0).put((byte) attr[1]).putInt(attr[2]);
    }
    private static void xmlEnd(java.nio.ByteBuffer b, int tag) {
        b.putShort((short) 0x103).putShort((short) 16).putInt(24).putInt(1).putInt(-1).putInt(-1).putInt(tag);
    }
    private static int utf8LengthBytes(int length) { return length < 0x80 ? 1 : 2; }
    private static void putUtf8Length(java.nio.ByteBuffer b, int length) {
        if (length < 0x80) b.put((byte) length);
        else b.put((byte) ((length >>> 8) | 0x80)).put((byte) (length & 0xff));
    }
    private static byte[] testVectorXml(String path, int width, boolean extraAttribute) throws Exception {
        return testVectorXml(path, width, extraAttribute, true, 0xffffffff);
    }
    private static byte[] testVectorXml(String path, int width, boolean extraAttribute, boolean themed, int fill)
            throws Exception {
        return testVectorXml(path, width, extraAttribute, themed, fill, false);
    }
    private static byte[] testVectorXml(String path, int width, boolean extraAttribute, boolean themed, int fill,
            boolean autoMirrored) throws Exception {
        return testVectorXml(path, width, extraAttribute, themed, fill, autoMirrored, 0, 0, 0);
    }
    private static byte[] testVectorXml(String path, int width, boolean extraAttribute, boolean themed, int fill,
            boolean autoMirrored, int pathAttribute, int pathType, int pathValue) throws Exception {
        String[] strings = {"vector", "path", "tint", "height", "width", "viewportWidth", "viewportHeight",
                "fillColor", "pathData", path, "alpha", "autoMirrored", "extra"};
        byte[][] encoded = new byte[strings.length][];
        int dataSize = 0;
        for (int i = 0; i < strings.length; i++) {
            encoded[i] = strings[i].getBytes("UTF-8");
            dataSize += encoded[i].length + 2 * utf8LengthBytes(encoded[i].length) + 1;
        }
        int poolSize = (28 + 4 * strings.length + dataSize + 3) & ~3;
        int mapSize = 8 + 4 * strings.length;
        int rootAttributes = (themed ? 5 : 4) + (extraAttribute ? 1 : 0) + (autoMirrored ? 1 : 0);
        java.nio.ByteBuffer b = java.nio.ByteBuffer.allocate(8 + poolSize + mapSize + 36 + rootAttributes * 20
                + 76 + (pathAttribute == 0 ? 0 : 20) + 48)
                .order(java.nio.ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 3).putShort((short) 8).putInt(b.capacity());
        b.putShort((short) 1).putShort((short) 28).putInt(poolSize);
        b.putInt(strings.length).putInt(0).putInt(0x100).putInt(28 + 4 * strings.length).putInt(0);
        int offset = 0;
        for (byte[] s : encoded) { b.putInt(offset); offset += s.length + 2 * utf8LengthBytes(s.length) + 1; }
        for (byte[] s : encoded) {
            putUtf8Length(b, s.length);
            putUtf8Length(b, s.length);
            b.put(s).put((byte) 0);
        }
        b.position(8 + poolSize);
        int[] ids = {0, 0, android.R.attr.tint, android.R.attr.height, android.R.attr.width,
                android.R.attr.viewportWidth, android.R.attr.viewportHeight, android.R.attr.fillColor,
                android.R.attr.pathData, 0, android.R.attr.alpha, android.R.attr.autoMirrored, pathAttribute};
        b.putShort((short) 0x180).putShort((short) 8).putInt(mapSize);
        for (int id : ids) b.putInt(id);
        int[][] themedAttrs = {
                {2, android.util.TypedValue.TYPE_ATTRIBUTE, 0x7f040123},
                {3, android.util.TypedValue.TYPE_DIMENSION, 0x1801},
                {4, android.util.TypedValue.TYPE_DIMENSION, width},
                {5, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(24f)},
                {6, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(24f)}
        };
        int[][] attrs = themed ? themedAttrs : java.util.Arrays.copyOfRange(themedAttrs, 1, themedAttrs.length);
        if (autoMirrored) {
            attrs = java.util.Arrays.copyOf(attrs, attrs.length + 1);
            attrs[attrs.length - 1] = new int[] {11, android.util.TypedValue.TYPE_INT_BOOLEAN, -1};
        }
        if (extraAttribute) {
            attrs = java.util.Arrays.copyOf(attrs, attrs.length + 1);
            attrs[attrs.length - 1] = new int[] {10, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(0.5f)};
        }
        xmlStart(b, 0, attrs);
        int[][] pathAttrs = {
                {7, themed ? android.util.TypedValue.TYPE_REFERENCE : android.util.TypedValue.TYPE_INT_COLOR_RGB8,
                        themed ? android.R.color.white : fill},
                {8, android.util.TypedValue.TYPE_STRING, 9}
        };
        if (pathAttribute != 0) {
            pathAttrs = java.util.Arrays.copyOf(pathAttrs, pathAttrs.length + 1);
            pathAttrs[pathAttrs.length - 1] = new int[] {12, pathType, pathValue};
        }
        xmlStart(b, 1, pathAttrs);
        xmlEnd(b, 1);
        xmlEnd(b, 0);
        return b.array();
    }
    private static boolean verifiedVector(FakeResources resources, byte[] xml, String hash) throws Exception {
        return AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(xml, "test.xml").newParser(), 0x7f, hash, true);
    }
    private static void checkAppCompatIcons(String apkPath, Bitmap systemBitmap, boolean includeMenuIcons) throws Exception {
        try (java.util.zip.ZipFile apk = new java.util.zip.ZipFile(apkPath)) {
            byte[] tableBytes;
            try (java.io.InputStream in = apk.getInputStream(apk.getEntry("resources.arsc"));
                    java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream()) {
                byte[] buffer = new byte[8192];
                for (int n; (n = in.read(buffer)) != -1;) out.write(buffer, 0, n);
                tableBytes = out.toByteArray();
            }
            final ResTable table = new ResTable(tableBytes);
            final ResTable.Config config = new ResTable.Config("en", "US", 400, 800, 320, false, 28);
            class AppResources extends Resources {
                byte[] override;
                boolean classifiable = true;
                AppResources() { super(new AssetManager()); }
                @Override boolean meglerCanClassifyPlatformDefaults() { return classifiable; }
                @Override public String getResourceEntryName(int id) {
                    String name = table.keyName(id, config);
                    if (name == null) throw new NotFoundException("unknown resource");
                    return name;
                }
                @Override public String getResourceTypeName(int id) {
                    String type = table.typeName(id);
                    if (type == null) throw new NotFoundException("unknown resource");
                    return type;
                }
                @Override public boolean meglerValue(int id, android.util.TypedValue value, boolean resolve) {
                    ResTable.Entry entry = table.find(id, config);
                    if (entry == null || !table.value(entry, value)) return false;
                    value.resourceId = id;
                    return true;
                }
                @Override public byte[] meglerFile(String path, int id) {
                    if (override != null) return override;
                    try (java.io.InputStream in = apk.getInputStream(apk.getEntry(path));
                            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream()) {
                        byte[] buffer = new byte[8192];
                        for (int n; (n = in.read(buffer)) != -1;) out.write(buffer, 0, n);
                        return out.toByteArray();
                    } catch (java.io.IOException e) { throw new RuntimeException(e); }
                }
            }
            AppResources resources = new AppResources();
            String[] names = {"abc_ic_clear_material", "abc_ic_menu_overflow_material",
                    "abc_ic_search_api_material", "abc_ic_voice_search_api_material",
                    "abc_ic_menu_paste_mtrl_am_alpha", "abc_ic_menu_selectall_mtrl_alpha",
                    "abc_ic_menu_share_mtrl_alpha", "abc_ic_menu_copy_mtrl_am_alpha", "abc_ic_menu_cut_mtrl_alpha"};
            String[] icons = {SystemThemeIcons.CLOSE, SystemThemeIcons.MORE,
                    SystemThemeIcons.SEARCH, SystemThemeIcons.MICROPHONE,
                    SystemThemeIcons.PASTE, SystemThemeIcons.SELECT_ALL, SystemThemeIcons.SHARE,
                    SystemThemeIcons.COPY, SystemThemeIcons.CUT};
            VectorDrawable original = new VectorDrawable();
            setVectorSize(original, "mW", 24);
            setVectorSize(original, "mH", 24);
            original.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                    new int[] {0xff123456, 0xff654321}));
            original.setState(new int[] {1});
            VectorDrawable statefulPath = new VectorDrawable();
            setVectorSize(statefulPath, "mW", 24);
            setVectorSize(statefulPath, "mH", 24);
            statefulPath.setTintList(original.meglerTintList());
            addStatefulPath(statefulPath);
            VectorDrawable whiteOriginal = new VectorDrawable();
            setVectorSize(whiteOriginal, "mW", 24);
            setVectorSize(whiteOriginal, "mH", 24);
            final String[] requested = {null};
            AuroraThemeIcons.Source source = icon -> { requested[0] = icon; return systemBitmap; };
            for (int i = 0; i < (includeMenuIcons ? names.length : 4); i++) {
                int id = table.identifier(null, "drawable", names[i]);
                if (i >= 7 && id == 0) continue;
                original.setAutoMirrored(i >= 7);
                original.setLayoutDirection(i >= 7 ? android.view.View.LAYOUT_DIRECTION_RTL
                        : android.view.View.LAYOUT_DIRECTION_LTR);
                Drawable result = AuroraThemeIcons.replace(resources, id, original, source);
                check(result != original && result.isStateful() && icons[i].equals(requested[0]),
                        "verified AppCompat drawable " + names[i]);
                if (i >= 7) {
                    check(result.isAutoMirrored()
                            && result.getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_RTL,
                            "AppCompat drawable preserves auto-mirroring and RTL direction");
                    result.setBounds(3, 5, 23, 25);
                    MirrorBitmapCanvas mirrored = new MirrorBitmapCanvas();
                    result.draw(mirrored);
                    check(mirrored.saves == 1 && mirrored.restores == 1 && mirrored.translateX == 26
                            && mirrored.scaleX == -1, "AppCompat drawable mirrors its system icon in RTL");
                }
                result.setBounds(0, 0, 24, 24);
                RecordingCanvas canvas = new RecordingCanvas();
                result.draw(canvas);
                check(canvas.filter instanceof PorterDuffColorFilter
                        && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff123456,
                        "AppCompat drawable preserves its initial stateful tint");
                result.setState(new int[0]);
                result.draw(canvas);
                check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xff654321,
                        "AppCompat drawable follows later state changes");
                if (i >= 4) {
                    Drawable whiteResult = AuroraThemeIcons.replace(resources, id, whiteOriginal, source);
                    check(whiteResult != whiteOriginal, "verified menu vector is replaced");
                    whiteResult.setBounds(0, 0, 24, 24);
                    whiteResult.draw(canvas);
                    check(canvas.filter instanceof PorterDuffColorFilter
                            && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xffffffff,
                            "menu vector preserves its white fill without a tint");
                    whiteResult.setTint(0xff123456);
                    whiteResult.draw(canvas);
                    check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xff123456,
                            "explicit tint overrides the menu vector fill");
                    whiteResult.setTintList(null);
                    Drawable copied = whiteResult.getConstantState().newDrawable();
                    copied.setBounds(0, 0, 24, 24);
                    copied.draw(canvas);
                    check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xffffffff,
                            "clearing tint and copying restores the original white fill");
                }
                resources.override = testVectorXml("M0,0 L1,1", 0x1801, false);
                requested[0] = null;
                check(AuroraThemeIcons.replace(resources, id, original, source) == original && requested[0] == null,
                        "overridden AppCompat drawable remains unchanged");
                resources.override = null;
                resources.classifiable = false;
                check(AuroraThemeIcons.replace(resources, id, original, source) == original,
                        "unverified AppCompat resources remain unchanged");
                resources.classifiable = true;
                check(AuroraThemeIcons.replace(resources, id, statefulPath, source) == statefulPath,
                        "stateful paths are not replaced");
                Drawable.ConstantState cached = new Drawable.ConstantState() {
                    @Override public Drawable newDrawable() { return original; }
                };
                resources.getImpl().mDrawableCache.put(id, cached);
                check(AuroraThemeIcons.replace(resources, id, original, source) == original,
                        "cached drawable is not assumed to match its XML");
                resources.getImpl().mDrawableCache.remove(id);
                android.util.TypedValue value = new android.util.TypedValue();
                check(resources.meglerValue(id, value, true), "AppCompat value is available");
                long key = (((long) value.assetCookie) << 32) | value.data;
                int direction = resources.getImpl().mConfiguration.getLayoutDirection();
                ResourcesImpl.sPreloadedDrawables[direction].put(key, cached);
                check(AuroraThemeIcons.replace(resources, id, original, source) == original,
                        "preloaded drawable is not assumed to match its XML");
                ResourcesImpl.sPreloadedDrawables[direction].remove(key);
                original.setAutoMirrored(true);
                check(AuroraThemeIcons.replace(resources, id, original, source) == original,
                        "auto-mirrored AppCompat drawable remains unchanged");
                original.setAutoMirrored(false);
                check(AuroraThemeIcons.replace(resources, id, original, icon -> null) == original,
                        "unavailable system icon keeps AppCompat drawable");
            }
        }
    }
    private static void checkFrameworkIcons(String apkPath) throws Exception {
        try (java.util.zip.ZipFile apk = new java.util.zip.ZipFile(apkPath);
                java.io.InputStream input = apk.getInputStream(apk.getEntry("resources.arsc"));
                java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream()) {
            byte[] buffer = new byte[8192];
            for (int n; (n = input.read(buffer)) != -1;) bytes.write(buffer, 0, n);
            ResTable table = new ResTable(bytes.toByteArray());
            ResTable.Config config = new ResTable.Config("en", "US", 400, 800, 320, false, 28);
            String[] names = {"ic_menu_copy", "ic_menu_cut", "ic_menu_paste", "ic_menu_share_material",
                    "ic_menu_search_material", "ic_menu_moreoverflow_material", "ic_menu_find_material",
                    "ic_search_api_material", "ic_voice_search_api_material", "ic_clear_material",
                    "ic_dialog_alert_material", "ic_menu_moreoverflow_material_dark",
                    "ic_menu_moreoverflow_material_light", "ic_camera", "ic_info_outline", "ic_info_outline_24",
                    "ic_menu_refresh", "ic_refresh", "ic_mic", "ic_print", "ic_screenshot", "ic_sd_card_48dp",
                    "ic_settings_24dp", "ic_usb_48dp", "ic_close"};
            String[] icons = {SystemThemeIcons.COPY, SystemThemeIcons.CUT, SystemThemeIcons.PASTE,
                    SystemThemeIcons.SHARE, SystemThemeIcons.SEARCH, SystemThemeIcons.MORE,
                    SystemThemeIcons.SEARCH, SystemThemeIcons.SEARCH, SystemThemeIcons.MICROPHONE,
                    SystemThemeIcons.CLOSE, SystemThemeIcons.WARNING, SystemThemeIcons.MORE, SystemThemeIcons.MORE,
                    SystemThemeIcons.CAMERA, SystemThemeIcons.INFO, SystemThemeIcons.INFO, SystemThemeIcons.REFRESH,
                    SystemThemeIcons.REFRESH, SystemThemeIcons.MICROPHONE, SystemThemeIcons.PRINT,
                    SystemThemeIcons.SCREENSHOT, SystemThemeIcons.SDCARD, SystemThemeIcons.SETTINGS,
                    SystemThemeIcons.USB, SystemThemeIcons.CLOSE};
            for (int i = 0; i < names.length; i++) {
                int id = table.identifier("android", "drawable", names[i]);
                check((id >>> 24) == 1 && names[i].equals(table.keyName(id, config))
                        && icons[i].equals(AuroraThemeIcons.iconFor(id, names[i])),
                        "actual framework drawable mapping " + names[i]);
            }
        }
    }
    public static void main(String[] args) throws Exception {
        java.util.List<String> unmapped = java.util.Collections.synchronizedList(new java.util.ArrayList<String>());
        AuroraThemeIcons.sUnmappedSink = unmapped::add;
        Field mirrorLogged = VectorDrawable.class.getDeclaredField("sMirrorLogged");
        mirrorLogged.setAccessible(true);
        mirrorLogged.setBoolean(null, false);
        VectorDrawable directional = new VectorDrawable();
        Field viewportWidth = VectorDrawable.class.getDeclaredField("mVw");
        Field viewportHeight = VectorDrawable.class.getDeclaredField("mVh");
        viewportWidth.setAccessible(true);
        viewportHeight.setAccessible(true);
        viewportWidth.setFloat(directional, 24);
        viewportHeight.setFloat(directional, 24);
        directional.setBounds(3, 5, 51, 29);
        final int[] invalidations = {0};
        Drawable.Callback callback = new Drawable.Callback() {
            @Override public void invalidateDrawable(Drawable who) { invalidations[0]++; }
            @Override public void scheduleDrawable(Drawable who, Runnable what, long when) {}
            @Override public void unscheduleDrawable(Drawable who, Runnable what) {}
        };
        directional.setCallback(callback);
        directional.setAutoMirrored(true);
        check(invalidations[0] == 1, "changing auto-mirroring invalidates the drawable");
        MirrorCanvas ltr = new MirrorCanvas();
        directional.draw(ltr);
        check(ltr.operations.indexOf("s(-1.0,1.0);") < 0, "LTR vector is not mirrored");
        check(directional.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL),
                "mirrored drawable reports a direction change");
        check(invalidations[0] == 2, "changing the direction invalidates a mirrored drawable");
        MirrorCanvas rtl = new MirrorCanvas();
        directional.draw(rtl);
        check(rtl.operations.indexOf("t(3.0,5.0);t(48.0,0.0);s(-1.0,1.0);s(2.0,1.0);") >= 0,
                "RTL vector mirrors within its offset, non-square bounds before viewport scaling");
        check(!mirrorLogged.getBoolean(null), "empty mirrored vector does not report a drawn path");
        android.graphics.Path path = new android.graphics.Path();
        path.addRect(1, 2, 10, 12, android.graphics.Path.Direction.CW);
        addVectorPath(directional, ColorStateList.valueOf(0xffffffff), path);
        directional.setAlpha(0);
        directional.draw(new MirrorCanvas());
        check(!mirrorLogged.getBoolean(null), "transparent mirrored vector does not report a visible path");
        directional.setAlpha(255);
        directional.draw(new MirrorCanvas());
        check(mirrorLogged.getBoolean(null), "visible mirrored path is reported");
        directional.setAutoMirrored(false);
        MirrorCanvas explicit = new MirrorCanvas();
        directional.draw(explicit);
        check(explicit.operations.indexOf("s(-1.0,1.0);") < 0, "non-mirrored RTL vector is unchanged");
        disableNativeLog("sUnavailableLogged");
        disableNativeLog("sDrawnLogged");
        Resources plainResources = new Resources(new AssetManager());
        check(plainResources.meglerCanClassifyPlatformDefaults(), "plain resources are classifiable");
        android.content.res.loader.ResourcesLoader loader = new android.content.res.loader.ResourcesLoader();
        plainResources.addLoaders(loader);
        check(!plainResources.meglerCanClassifyPlatformDefaults(), "resources with a loader are not classifiable");
        plainResources.removeLoaders(loader);
        check(plainResources.meglerCanClassifyPlatformDefaults(), "classification resumes after loader removal");
        FakeResources resources = new FakeResources();
        resources.verifiedFramework = true;
        String testHash = "5d0305ebb5f9da9d83b7ab1d1314a2ebda0f9756627a8dcd2f42fb8e39deac13";
        check(verifiedVector(resources, testVectorXml("M0,0 L1,1", 0x1801, false), testHash),
                "matching vector structure and shape is accepted");
        check(!verifiedVector(resources, testVectorXml("M0,0 L1,2", 0x1801, false), testHash)
                && !verifiedVector(resources, testVectorXml("M0,0 L1,1", 0x1901, false), testHash)
                && !verifiedVector(resources, testVectorXml("M0,0 L1,1", 0x1801, true), testHash),
                "custom shape, size and extra attributes are preserved");
        resources.attributeName = "customTint";
        check(!verifiedVector(resources, testVectorXml("M0,0 L1,1", 0x1801, false), testHash),
                "custom tint attribute is preserved");
        resources.attributeName = "colorControlNormal";
        resources.attributeType = "color";
        check(!verifiedVector(resources, testVectorXml("M0,0 L1,1", 0x1801, false), testHash),
                "non-attribute tint is preserved");
        resources.attributeType = "attr";
        byte[] menuVector = testVectorXml("M0,0 L1,1", 0x1801, false, false, 0xffffffff);
        check(AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(menuVector, "test.xml").newParser(),
                0x7f, testHash, false), "untinted menu vector is accepted");
        String copyPath = "M16,1L4,1c-1.1,0 -2,0.9 -2,2v14h2L4,3h12L16,1zM19,5L8,5c-1.1,0 -2,0.9 -2,2v14c0,1.1 0.9,2 2,2h11c1.1,0 2,-0.9 2,-2L21,7c0,-1.1 -0.9,-2 -2,-2zM19,21L8,21L8,7h11v14z";
        String copyHash = "5f90d0c6eac4f26a9bce6a3ad44728fdf2719930621fe131ca3a90a8d56a17fc";
        byte[] mirroredCopy = testVectorXml(copyPath, 0x1801, false, false, 0xffffffff, true);
        check(AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(mirroredCopy, "copy.xml").newParser(),
                0x7f, copyHash, false, true), "verified auto-mirrored AppCompat copy vector is accepted");
        check(!AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(mirroredCopy, "copy.xml").newParser(),
                0x7f, copyHash, false), "auto-mirrored vector is not mistaken for a non-mirrored icon");
        byte[] nonMirroredCopy = testVectorXml(copyPath, 0x1801, false, false, 0xffffffff);
        check(!AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(nonMirroredCopy, "copy.xml").newParser(),
                0x7f, copyHash, false, true), "copy vector without autoMirrored is preserved");
        String cutPath = "M9.64,7.64c0.23,-0.5 0.36,-1.05 0.36,-1.64 0,-2.21 -1.79,-4 -4,-4S2,3.79 2,6s1.79,4 4,4c0.59,0 1.14,-0.13 1.64,-0.36L10,12l-2.36,2.36C7.14,14.13 6.59,14 6,14c-2.21,0 -4,1.79 -4,4s1.79,4 4,4 4,-1.79 4,-4c0,-0.59 -0.13,-1.14 -0.36,-1.64L12,14l7,7h3v-1L9.64,7.64zM6,8c-1.1,0 -2,-0.89 -2,-2s0.9,-2 2,-2 2,0.89 2,2 -0.9,2 -2,2zM6,20c-1.1,0 -2,-0.89 -2,-2s0.9,-2 2,-2 2,0.89 2,2 -0.9,2 -2,2zM12,12.5c-0.28,0 -0.5,-0.22 -0.5,-0.5s0.22,-0.5 0.5,-0.5 0.5,0.22 0.5,0.5 -0.22,0.5 -0.5,0.5zM19,3l-6,6 2,2 7,-7L22,3z";
        String cutHash = "095bfccc58a73dbb95667e28b8f51607adbb27b8a03976d1b74d9d8d60dc155f";
        byte[] mirroredCut = testVectorXml(cutPath, 0x1801, false, false, 0xffffffff, true);
        check(AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(mirroredCut, "cut.xml").newParser(),
                0x7f, cutHash, false, true), "verified auto-mirrored AppCompat cut vector is accepted");
        byte[] customFill = testVectorXml("M0,0 L1,1", 0x1801, false, false, 0xffff0000);
        check(!AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(customFill, "test.xml").newParser(),
                0x7f, testHash, false), "custom menu vector fill is preserved");
        byte[] customMenu = testVectorXml("M0,0 L1,1", 0x1801, true, false, 0xffffffff);
        check(!AuroraThemeIcons.matchesAppCompatVector(resources, new XmlBlock(customMenu, "test.xml").newParser(),
                0x7f, testHash, false), "custom menu vector attributes are preserved");
        Bitmap originalBitmap = bitmap(24, 32);
        Bitmap systemBitmap = bitmap(64, 64);
        VectorDrawable autoMirroredSource = new VectorDrawable();
        autoMirroredSource.setAutoMirrored(true);
        autoMirroredSource.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        AuroraThemeIcons.IconVector fromAutoMirroredSource =
                new AuroraThemeIcons.IconVector(autoMirroredSource, systemBitmap, true);
        Drawable copiedAutoMirrored = fromAutoMirroredSource.getConstantState().newDrawable();
        check(copiedAutoMirrored.isAutoMirrored()
                && copiedAutoMirrored.getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_RTL,
                "replaced vector state preserves auto-mirroring and RTL layout direction");
        AuroraThemeIcons.IconVector themed = new AuroraThemeIcons.IconVector(new VectorDrawable(), systemBitmap);
        themed.setBounds(3, 5, 23, 25);
        themed.setAutoMirrored(true);
        themed.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        MirrorBitmapCanvas mirroredIcon = new MirrorBitmapCanvas();
        themed.draw(mirroredIcon);
        check(mirroredIcon.bitmap == systemBitmap && mirroredIcon.saves == 1 && mirroredIcon.restores == 1
                && mirroredIcon.translateX == 26 && mirroredIcon.scaleX == -1,
                "replaced vector mirrors within its actual bounds and restores the canvas");
        themed.setAutoMirrored(false);
        MirrorBitmapCanvas plainIcon = new MirrorBitmapCanvas();
        themed.draw(plainIcon);
        check(plainIcon.bitmap == systemBitmap && plainIcon.saves == 0,
                "replaced vector respects a later change disabling mirroring");
        if (args.length > 1) checkAppCompatIcons(args[1], systemBitmap, args.length > 2);
        BitmapDrawable original = new BitmapDrawable(originalBitmap);
        final String[] requested = {null};
        AuroraThemeIcons.Source source = icon -> {
            requested[0] = icon;
            return systemBitmap;
        };
        check(AuroraThemeIcons.replace(plainResources, android.R.drawable.ic_menu_search, original, source) != original,
                "plain resources replace public platform drawable");
        Field uiState = megler.NativeUi.class.getDeclaredField("sState");
        uiState.setAccessible(true);
        int previousUiState = uiState.getInt(null);
        try {
            uiState.setInt(null, 2);
            check(!megler.NativeUi.enabled(), "Android-only UI mode");
            boolean reachedNativeIconSource = false;
            try {
                AuroraThemeIcons.replace(plainResources, android.R.drawable.ic_menu_search, original);
            } catch (UnsatisfiedLinkError expected) {
                reachedNativeIconSource = expected.getMessage().contains("SystemThemeIcons.read");
            }
            check(reachedNativeIconSource, "Android-only UI mode tries the system icon source");
        } finally {
            uiState.setInt(null, previousUiState);
        }
        plainResources.addLoaders(loader);
        requested[0] = null;
        check(AuroraThemeIcons.replace(plainResources, android.R.drawable.ic_menu_search, original, source) == original
                && requested[0] == null, "loader-backed public drawable is not replaced");
        plainResources.removeLoaders(loader);
        Resources subclass = new Resources((ClassLoader) null) {};
        subclass.setImpl(plainResources.getImpl());
        check(AuroraThemeIcons.replace(subclass, android.R.drawable.ic_menu_search, original, source) == original,
                "subclass public drawable is not replaced");
        check(SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.iconFor(android.R.drawable.ic_menu_search, null)),
                "platform search mapping");
        check(SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_search")),
                "explicit app search mapping");
        check(SystemThemeIcons.REPEAT.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_repeat"))
                && SystemThemeIcons.REPEAT.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_media_repeat"))
                && SystemThemeIcons.REPEAT.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_repeat")),
                "repeat controls map to the native Aurora theme icon");
        check(SystemThemeIcons.SHUFFLE.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_shuffle"))
                && SystemThemeIcons.SHUFFLE.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_media_shuffle"))
                && SystemThemeIcons.SHUFFLE.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_shuffle")),
                "shuffle controls map to the native Aurora theme icon");
        check(AuroraThemeIcons.iconFor(APP_ICON, "ic_search_brand") == null,
                "unknown name is not replaced");
        check(AuroraThemeIcons.iconFor(0x0108ffff, "ic_search") == null,
                "unknown platform ID is not matched by name");
        Object[][] platformIcons = {
                {android.R.drawable.ic_media_play, SystemThemeIcons.PLAY},
                {android.R.drawable.ic_media_pause, SystemThemeIcons.PAUSE},
                {android.R.drawable.ic_media_next, SystemThemeIcons.NEXT},
                {android.R.drawable.ic_media_previous, SystemThemeIcons.PREVIOUS},
                {android.R.drawable.ic_menu_call, SystemThemeIcons.CALL},
                {android.R.drawable.ic_dialog_email, SystemThemeIcons.MAIL},
                {android.R.drawable.ic_menu_upload, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_menu_preferences, SystemThemeIcons.SETTINGS},
                {android.R.drawable.ic_menu_recent_history, SystemThemeIcons.HISTORY},
                {android.R.drawable.ic_menu_gallery, SystemThemeIcons.IMAGE},
                {android.R.drawable.ic_lock_lock, SystemThemeIcons.LOCK},
                {android.R.drawable.ic_lock_idle_lock, SystemThemeIcons.LOCK},
                {android.R.drawable.ic_dialog_alert, SystemThemeIcons.WARNING},
                {android.R.drawable.ic_menu_crop, SystemThemeIcons.CROP},
                {android.R.drawable.ic_menu_rotate, SystemThemeIcons.ROTATE},
                {android.R.drawable.ic_media_ff, SystemThemeIcons.FAST_FORWARD},
                {android.R.drawable.ic_media_rew, SystemThemeIcons.REWIND},
                {android.R.drawable.ic_menu_day, SystemThemeIcons.CALENDAR_DAY},
                {android.R.drawable.ic_menu_month, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_popup_sync, SystemThemeIcons.SYNC},
                {android.R.drawable.stat_notify_sync_noanim, SystemThemeIcons.SYNC},
                {android.R.drawable.ic_input_delete, SystemThemeIcons.BACKSPACE},
                {android.R.drawable.ic_dialog_dialer, SystemThemeIcons.DIALPAD},
                {android.R.drawable.ic_lock_power_off, SystemThemeIcons.POWER},
                {android.R.drawable.ic_lock_idle_alarm, SystemThemeIcons.ALARM_CLOCK},
                {android.R.drawable.ic_menu_help, SystemThemeIcons.HELP},
                {android.R.drawable.ic_menu_info_details, SystemThemeIcons.INFO},
                {android.R.drawable.ic_dialog_info, SystemThemeIcons.INFO},
                {android.R.drawable.ic_btn_speak_now, SystemThemeIcons.MICROPHONE},
                {android.R.drawable.ic_lock_silent_mode, SystemThemeIcons.SPEAKER_MUTE},
                {android.R.drawable.ic_lock_silent_mode_off, SystemThemeIcons.SPEAKER_ON},
                {android.R.drawable.sym_action_email, SystemThemeIcons.MAIL},
                {android.R.drawable.sym_action_chat, SystemThemeIcons.CHAT},
                {android.R.drawable.stat_notify_voicemail, SystemThemeIcons.VOICEMAIL},
                {android.R.drawable.stat_sys_data_bluetooth, SystemThemeIcons.BLUETOOTH},
                {android.R.drawable.stat_notify_chat, SystemThemeIcons.CHAT},
                {android.R.drawable.stat_notify_error, SystemThemeIcons.WARNING},
                {android.R.drawable.stat_sys_warning, SystemThemeIcons.WARNING},
                {android.R.drawable.stat_sys_phone_call, SystemThemeIcons.CALL},
                {android.R.drawable.stat_notify_sdcard, SystemThemeIcons.SDCARD},
                {android.R.drawable.stat_sys_headset, SystemThemeIcons.HEADSET},
                {android.R.drawable.ic_popup_reminder, SystemThemeIcons.REMINDER},
                {android.R.drawable.sym_action_call, SystemThemeIcons.CALL},
                {android.R.drawable.sym_call_incoming, SystemThemeIcons.INCOMING_CALL},
                {android.R.drawable.sym_call_outgoing, SystemThemeIcons.OUTGOING_CALL},
                {android.R.drawable.sym_call_missed, SystemThemeIcons.MISSED_CALL},
                {android.R.drawable.stat_notify_missed_call, SystemThemeIcons.MISSED_CALL},
                {android.R.drawable.ic_lock_idle_lock, SystemThemeIcons.LOCK},
                {android.R.drawable.stat_notify_sync_noanim, SystemThemeIcons.SYNC},
                {android.R.drawable.ic_menu_sort_by_size, SystemThemeIcons.SORT_DESC},
                {android.R.drawable.ic_search_category_default, SystemThemeIcons.SEARCH},
                {android.R.drawable.ic_delete, SystemThemeIcons.DELETE},
                {android.R.drawable.ic_notification_clear_all, SystemThemeIcons.DELETE},
                {android.R.drawable.ic_menu_agenda, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_manage, SystemThemeIcons.SETTINGS},
                {android.R.drawable.ic_menu_my_calendar, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_today, SystemThemeIcons.CALENDAR_DAY},
                {android.R.drawable.ic_menu_week, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_zoom, SystemThemeIcons.SEARCH},
                {android.R.drawable.ic_menu_upload_you_tube, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_partial_secure, SystemThemeIcons.LOCK},
                {android.R.drawable.ic_popup_disk_full, SystemThemeIcons.WARNING},
                {android.R.drawable.ic_secure, SystemThemeIcons.LOCK},
                {android.R.drawable.stat_notify_more, SystemThemeIcons.MORE},
                {android.R.drawable.stat_sys_download, SystemThemeIcons.DOWNLOAD},
                {android.R.drawable.stat_sys_speakerphone, SystemThemeIcons.SPEAKER_ON},
                {android.R.drawable.stat_sys_upload, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_info, SystemThemeIcons.INFO},
                {android.R.drawable.ic_safety_protection, SystemThemeIcons.LOCK},
        };
        for (Object[] mapping : platformIcons)
            check(mapping[1].equals(AuroraThemeIcons.iconFor((Integer) mapping[0], null)), "platform icon mapping");
        Object[][] additionalIcons = {
                {android.R.drawable.sym_action_email, SystemThemeIcons.MAIL},
                {android.R.drawable.sym_action_chat, SystemThemeIcons.CHAT},
                {android.R.drawable.stat_notify_voicemail, SystemThemeIcons.VOICEMAIL},
                {android.R.drawable.stat_sys_data_bluetooth, SystemThemeIcons.BLUETOOTH},
                {android.R.drawable.stat_notify_chat, SystemThemeIcons.CHAT},
                {android.R.drawable.stat_notify_error, SystemThemeIcons.WARNING},
                {android.R.drawable.stat_sys_warning, SystemThemeIcons.WARNING},
                {android.R.drawable.stat_sys_phone_call, SystemThemeIcons.CALL},
                {android.R.drawable.stat_notify_sdcard, SystemThemeIcons.SDCARD},
                {android.R.drawable.stat_sys_headset, SystemThemeIcons.HEADSET},
                {android.R.drawable.ic_popup_reminder, SystemThemeIcons.REMINDER},
                {android.R.drawable.sym_action_call, SystemThemeIcons.CALL},
                {android.R.drawable.sym_call_incoming, SystemThemeIcons.INCOMING_CALL},
                {android.R.drawable.sym_call_outgoing, SystemThemeIcons.OUTGOING_CALL},
                {android.R.drawable.sym_call_missed, SystemThemeIcons.MISSED_CALL},
                {android.R.drawable.stat_notify_missed_call, SystemThemeIcons.MISSED_CALL},
                {android.R.drawable.ic_menu_sort_by_size, SystemThemeIcons.SORT_DESC},
                {android.R.drawable.ic_search_category_default, SystemThemeIcons.SEARCH},
                {android.R.drawable.ic_delete, SystemThemeIcons.DELETE},
                {android.R.drawable.ic_notification_clear_all, SystemThemeIcons.DELETE},
                {android.R.drawable.ic_menu_agenda, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_manage, SystemThemeIcons.SETTINGS},
                {android.R.drawable.ic_menu_my_calendar, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_today, SystemThemeIcons.CALENDAR_DAY},
                {android.R.drawable.ic_menu_week, SystemThemeIcons.CALENDAR_MONTH},
                {android.R.drawable.ic_menu_zoom, SystemThemeIcons.SEARCH},
                {android.R.drawable.ic_menu_upload_you_tube, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_partial_secure, SystemThemeIcons.LOCK},
                {android.R.drawable.ic_popup_disk_full, SystemThemeIcons.WARNING},
                {android.R.drawable.ic_secure, SystemThemeIcons.LOCK},
                {android.R.drawable.stat_notify_more, SystemThemeIcons.MORE},
                {android.R.drawable.stat_sys_download, SystemThemeIcons.DOWNLOAD},
                {android.R.drawable.stat_sys_speakerphone, SystemThemeIcons.SPEAKER_ON},
                {android.R.drawable.stat_sys_upload, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_info, SystemThemeIcons.INFO},
                {android.R.drawable.ic_safety_protection, SystemThemeIcons.LOCK},
                {android.R.drawable.stat_notify_sync, SystemThemeIcons.SYNC},
                {android.R.drawable.stat_sys_download_done, SystemThemeIcons.DOWNLOAD},
                {android.R.drawable.stat_sys_upload_done, SystemThemeIcons.UPLOAD},
                {android.R.drawable.ic_menu_mylocation, SystemThemeIcons.LOCATION},
                {android.R.drawable.ic_menu_myplaces, SystemThemeIcons.LOCATION},
                {android.R.drawable.ic_menu_directions, SystemThemeIcons.LOCATION},
                {android.R.drawable.ic_dialog_map, SystemThemeIcons.LOCATION},
                {android.R.drawable.ic_menu_sort_alphabetically, SystemThemeIcons.SORT_ASC},
                {android.R.drawable.stat_notify_call_mute, SystemThemeIcons.MICROPHONE_MUTE},
                {android.R.drawable.sym_contact_card, SystemThemeIcons.PERSON},
                {android.R.drawable.stat_notify_sdcard_prepare, SystemThemeIcons.SDCARD},
                {android.R.drawable.stat_notify_sdcard_usb, SystemThemeIcons.USB}
        };
        for (Object[] mapping : additionalIcons) {
            requested[0] = null;
            check(AuroraThemeIcons.replace(resources, (Integer) mapping[0], original, source) != original
                    && mapping[1].equals(requested[0]), "additional icon replacement");
            check(AuroraThemeIcons.replace(resources, (Integer) mapping[0], original, icon -> null) == original,
                    "additional icon fallback");
        }
        String[] frameworkNames = {"ic_menu_copy", "ic_menu_cut", "ic_menu_paste", "ic_menu_share_material",
                "ic_menu_search_material", "ic_menu_moreoverflow_material", "ic_menu_find_material",
                "ic_search_api_material", "ic_voice_search_api_material", "ic_clear_material",
                "ic_dialog_alert_material", "ic_menu_moreoverflow_material_dark",
                "ic_menu_moreoverflow_material_light", "ic_camera", "ic_info_outline", "ic_info_outline_24",
                "ic_menu_refresh", "ic_refresh", "ic_mic", "ic_print", "ic_screenshot", "ic_sd_card_48dp",
                "ic_settings_24dp", "ic_usb_48dp", "ic_close"};
        String[] frameworkIcons = {SystemThemeIcons.COPY, SystemThemeIcons.CUT, SystemThemeIcons.PASTE,
                SystemThemeIcons.SHARE, SystemThemeIcons.SEARCH, SystemThemeIcons.MORE,
                SystemThemeIcons.SEARCH, SystemThemeIcons.SEARCH, SystemThemeIcons.MICROPHONE,
                SystemThemeIcons.CLOSE, SystemThemeIcons.WARNING, SystemThemeIcons.MORE, SystemThemeIcons.MORE,
                SystemThemeIcons.CAMERA, SystemThemeIcons.INFO, SystemThemeIcons.INFO, SystemThemeIcons.REFRESH,
                SystemThemeIcons.REFRESH, SystemThemeIcons.MICROPHONE, SystemThemeIcons.PRINT,
                SystemThemeIcons.SCREENSHOT, SystemThemeIcons.SDCARD, SystemThemeIcons.SETTINGS,
                SystemThemeIcons.USB, SystemThemeIcons.CLOSE};
        resources.verifiedFramework = false;
        resources.name = frameworkNames[0];
        check(AuroraThemeIcons.replace(resources, 0x0108ffff, original, source) == original,
                "unverified framework resources stay unchanged");
        check(AuroraThemeIcons.replace(resources, android.R.drawable.ic_menu_search, original, source) == original,
                "unverified public framework drawable stays unchanged");
        resources.verifiedFramework = true;
        for (int i = 0; i < frameworkNames.length; i++) {
            resources.name = frameworkNames[i];
            requested[0] = null;
            check(AuroraThemeIcons.replace(resources, 0x0108ffff, original, source) != original
                    && frameworkIcons[i].equals(requested[0]), "private framework icon replacement");
            check(AuroraThemeIcons.replace(resources, 0x0108ffff, original, icon -> null) == original,
                    "private framework icon fallback");
        }
        resources.name = "ic_search";
        check(AuroraThemeIcons.replace(resources, 0x0108ffff, original, source) == original,
                "app icon names do not match unrecognised platform IDs");
        resources.verifiedFramework = false;
        if (args.length != 0) checkFrameworkIcons(args[0]);
        check(SystemThemeIcons.SETTINGS.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_settings")),
                "app settings mapping");
        check(SystemThemeIcons.PLAY.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_play")),
                "play name is normalized");
        String[] actionNames = {"ic_action_crop", "ic_action_rotate", "ic_action_fast_forward",
                "ic_action_rewind", "ic_action_calendar_day", "ic_action_calendar_month",
                "ic_action_download", "ic_action_copy", "ic_action_cut", "ic_action_paste",
                "ic_action_print", "ic_action_filter", "ic_action_sync"};
        String[] actionIcons = {SystemThemeIcons.CROP, SystemThemeIcons.ROTATE, SystemThemeIcons.FAST_FORWARD,
                SystemThemeIcons.REWIND, SystemThemeIcons.CALENDAR_DAY, SystemThemeIcons.CALENDAR_MONTH,
                SystemThemeIcons.DOWNLOAD, SystemThemeIcons.COPY, SystemThemeIcons.CUT, SystemThemeIcons.PASTE,
                SystemThemeIcons.PRINT, SystemThemeIcons.FILTER, SystemThemeIcons.SYNC};
        for (int i = 0; i < actionNames.length; i++)
            check(actionIcons[i].equals(AuroraThemeIcons.iconFor(APP_ICON, actionNames[i])), "app action icon mapping");
        String[] moreActionNames = {"ic_action_backspace", "ic_action_dialpad", "ic_action_alarm_clock",
                "ic_action_microphone", "ic_action_incoming_call", "ic_action_outgoing_call",
                "ic_action_missed_call", "ic_action_bluetooth", "ic_action_voicemail", "ic_action_headset",
                "ic_action_speaker_mute", "ic_action_speaker_on", "ic_action_help", "ic_action_info",
                "ic_action_chat", "ic_action_power_off", "ic_action_sd_card",
                "ic_action_show_password", "ic_action_hide_password",
                "ic_action_airplane_mode", "ic_action_flashlight", "ic_action_usb", "ic_action_nfc",
                "ic_action_screenshot", "ic_action_timer", "ic_action_stopwatch", "ic_action_calculator",
                "ic_action_keyboard", "ic_action_select_all", "ic_action_new_folder", "ic_action_reboot",
                "ic_action_reply", "ic_action_reply_all", "ic_action_forward_message"};
        String[] moreActionIcons = {SystemThemeIcons.BACKSPACE, SystemThemeIcons.DIALPAD, SystemThemeIcons.ALARM_CLOCK,
                SystemThemeIcons.MICROPHONE, SystemThemeIcons.INCOMING_CALL, SystemThemeIcons.OUTGOING_CALL,
                SystemThemeIcons.MISSED_CALL, SystemThemeIcons.BLUETOOTH, SystemThemeIcons.VOICEMAIL,
                SystemThemeIcons.HEADSET, SystemThemeIcons.SPEAKER_MUTE, SystemThemeIcons.SPEAKER_ON,
                SystemThemeIcons.HELP, SystemThemeIcons.INFO, SystemThemeIcons.CHAT, SystemThemeIcons.POWER,
                SystemThemeIcons.SDCARD, SystemThemeIcons.SHOW_PASSWORD, SystemThemeIcons.HIDE_PASSWORD,
                SystemThemeIcons.AIRPLANE_MODE, SystemThemeIcons.FLASHLIGHT, SystemThemeIcons.USB,
                SystemThemeIcons.NFC, SystemThemeIcons.SCREENSHOT, SystemThemeIcons.TIMER,
                SystemThemeIcons.STOPWATCH, SystemThemeIcons.CALCULATOR, SystemThemeIcons.KEYBOARD,
                SystemThemeIcons.SELECT_ALL, SystemThemeIcons.NEW_FOLDER, SystemThemeIcons.REBOOT,
                SystemThemeIcons.REPLY, SystemThemeIcons.REPLY_ALL, SystemThemeIcons.FORWARD_MESSAGE};
        for (int i = 0; i < moreActionNames.length; i++) {
            resources.name = moreActionNames[i];
            requested[0] = null;
            check(AuroraThemeIcons.replace(resources, APP_ICON, original, source) != original
                    && moreActionIcons[i].equals(requested[0]), "app action icon replacement");
            check(AuroraThemeIcons.replace(resources, APP_ICON, original, icon -> null) == original,
                    "app action icon fallback");
        }
        resources.name = "ic_search";
        check(SystemThemeIcons.ALARM_CLOCK.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_alarm"))
                && AuroraThemeIcons.iconFor(APP_ICON, "ic_action_sort") == null
                && SystemThemeIcons.SORT_DESC.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_sort_by_size"))
                && SystemThemeIcons.SHOW_PASSWORD.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_visibility"))
                && SystemThemeIcons.VIDEO.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_action_video"))
                && AuroraThemeIcons.iconFor(APP_ICON, "ic_action_forward") == null,
                "normalized app action icons and ambiguous forward remain distinct");
        check(SystemThemeIcons.LOCATION.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_location"))
                && SystemThemeIcons.BOOKMARK.equals(AuroraThemeIcons.iconFor(APP_ICON, "ic_bookmark")),
                "common location and bookmark icons are normalized");
        String[] normalizedNames = {"baseline_search_24", "outline_settings_24", "round_favorite_24",
                "ic_search_white_24dp", "ic_action_folder_black_24dp", "mtrl_ic_cancel",
                "mtrl_ic_arrow_drop_down", "mtrl_ic_error", "design_ic_visibility",
                "design_ic_visibility_off", "abc_ic_ab_back_material", "ic_menu_moreoverflow_material_dark",
                "ic_menu_close_clear_cancel", "ic_input_delete", "ic_menu_add", "ic_menu_share",
                "ic_menu_delete", "ic_menu_edit", "ic_menu_camera", "ic_menu_call", "ic_menu_send",
                "ic_menu_save", "ic_menu_settings", "ic_menu_help", "ic_menu_info", "ic_menu_refresh",
                "ic_menu_gallery", "ic_menu_upload", "ic_menu_download"};
        String[] normalizedIcons = {SystemThemeIcons.SEARCH, SystemThemeIcons.SETTINGS, SystemThemeIcons.FAVORITE,
                SystemThemeIcons.SEARCH, SystemThemeIcons.FOLDER, SystemThemeIcons.CLOSE,
                SystemThemeIcons.CHEVRON_DOWN, SystemThemeIcons.ERROR, SystemThemeIcons.SHOW_PASSWORD,
                SystemThemeIcons.HIDE_PASSWORD, SystemThemeIcons.BACK, SystemThemeIcons.MORE,
                SystemThemeIcons.CLOSE, SystemThemeIcons.BACKSPACE, SystemThemeIcons.ADD,
                SystemThemeIcons.SHARE, SystemThemeIcons.DELETE, SystemThemeIcons.EDIT,
                SystemThemeIcons.CAMERA, SystemThemeIcons.CALL, SystemThemeIcons.SEND,
                SystemThemeIcons.SAVE, SystemThemeIcons.SETTINGS, SystemThemeIcons.HELP,
                SystemThemeIcons.INFO, SystemThemeIcons.REFRESH, SystemThemeIcons.IMAGE,
                SystemThemeIcons.UPLOAD, SystemThemeIcons.DOWNLOAD};
        for (int i = 0; i < normalizedNames.length; i++)
            check(normalizedIcons[i].equals(AuroraThemeIcons.iconFor(APP_ICON, normalizedNames[i])),
                    "normalized/library icon mapping " + normalizedNames[i]);
        VectorDrawable whiteVariant = new VectorDrawable();
        setVectorSize(whiteVariant, "mW", 24);
        setVectorSize(whiteVariant, "mH", 24);
        resources.name = "ic_search_white_24dp";
        Drawable themedWhiteVariant = AuroraThemeIcons.replace(resources, APP_ICON, whiteVariant, source);
        themedWhiteVariant.setBounds(0, 0, 24, 24);
        RecordingCanvas whiteCanvas = new RecordingCanvas();
        themedWhiteVariant.draw(whiteCanvas);
        check(themedWhiteVariant != whiteVariant && SystemThemeIcons.SEARCH.equals(requested[0])
                && whiteCanvas.filter instanceof PorterDuffColorFilter
                && ((PorterDuffColorFilter) whiteCanvas.filter).getColor() == 0xffffffff,
                "normalized white icon variants preserve their white fill");
        themedWhiteVariant.setTint(0xff123456);
        themedWhiteVariant.draw(whiteCanvas);
        check(((PorterDuffColorFilter) whiteCanvas.filter).getColor() == 0xff123456,
                "explicit tint overrides normalized white icon fill");
        themedWhiteVariant.setTintList(null);
        Drawable whiteVariantCopy = themedWhiteVariant.getConstantState().newDrawable();
        whiteVariantCopy.setBounds(0, 0, 24, 24);
        whiteVariantCopy.draw(whiteCanvas);
        check(whiteCanvas.filter instanceof PorterDuffColorFilter
                && ((PorterDuffColorFilter) whiteCanvas.filter).getColor() == 0xffffffff,
                "normalized white icon fill survives copying after clearing tint");
        resources.name = "ic_search";
        check(AuroraThemeIcons.iconFor(android.R.drawable.stat_sys_phone_call_on_hold, null) == null
                && AuroraThemeIcons.iconFor(android.R.drawable.stat_sys_vp_phone_call, null) == null,
                "platform icons without matching semantics remain unchanged");

        original.setAlpha(133);
        original.setTint(0xff2481ae);
        Drawable replacement = AuroraThemeIcons.replace(resources, APP_ICON, original, source);
        check(replacement instanceof BitmapDrawable && replacement != original
                && ((BitmapDrawable) replacement).getBitmap() == systemBitmap
                && SystemThemeIcons.SEARCH.equals(requested[0]), "typed bitmap replacement");
        check(AuroraThemeIcons.isSystemIcon(replacement)
                && AuroraThemeIcons.isSystemIcon(replacement.getConstantState().newDrawable())
                && !AuroraThemeIcons.isSystemIcon(original)
                && !AuroraThemeIcons.isSystemIcon(null),
                "only verified Aurora drawable replacements are identified as native icons");
        check(SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.systemIconName(replacement))
                && SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.systemIconName(replacement.getConstantState().newDrawable()))
                && AuroraThemeIcons.systemIconName(original) == null
                && ("image://theme/" + SystemThemeIcons.SEARCH).equals(megler.NativeUiIcon.appBarThemeSource(replacement)),
                "bitmap mapping and copies expose their exact native theme icon");
        Drawable copy = replacement.getConstantState().newDrawable();
        check(copy instanceof BitmapDrawable && copy.getIntrinsicWidth() == original.getIntrinsicWidth()
                && copy.getIntrinsicHeight() == original.getIntrinsicHeight(), "bitmap constant state");
        check(replacement.getIntrinsicWidth() == original.getIntrinsicWidth()
                && replacement.getIntrinsicHeight() == original.getIntrinsicHeight()
                && replacement.getMinimumWidth() == original.getMinimumWidth()
                && replacement.getMinimumHeight() == original.getMinimumHeight(), "intrinsic geometry");
        Rect before = new Rect(), after = new Rect();
        check(original.getPadding(before) == replacement.getPadding(after) && before.equals(after),
                "padding");
        replacement.setBounds(4, 9, 40, 37);
        RecordingCanvas canvas = new RecordingCanvas();
        replacement.draw(canvas);
        check(canvas.bitmap == systemBitmap && canvas.bounds.equals(new Rect(4, 9, 40, 37)),
                "system bitmap is drawn inside existing bounds");
        check(canvas.alpha == 133 && canvas.filter instanceof PorterDuffColorFilter
                && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff2481ae, "alpha and tint");
        replacement.setTint(0xff334455);
        replacement.draw(canvas);
        check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xff334455, "later app tint");
        replacement.setAlpha(97);
        replacement.setChangingConfigurations(123);
        Drawable.ConstantState bitmapState = replacement.getConstantState();
        check(bitmapState.getChangingConfigurations() == 123, "bitmap constant state configurations");
        Drawable bitmapCopy = bitmapState.newDrawable();
        bitmapCopy.setBounds(0, 0, 24, 32);
        bitmapCopy.draw(canvas);
        check(canvas.alpha == 97 && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff334455
                && bitmapCopy.getChangingConfigurations() == 123, "bitmap copy retains updated properties");
        originalBitmap.setDensity(160);
        int originalWidth = replacement.getIntrinsicWidth();
        ((BitmapDrawable) bitmapCopy).setTargetDensity(320);
        check(replacement.getIntrinsicWidth() == originalWidth
                && bitmapCopy.getIntrinsicWidth() == 48, "bitmap copies keep density independent");
        plainResources.getDisplayMetrics().densityDpi = 240;
        Drawable densityCopy = bitmapState.newDrawable(plainResources);
        check(densityCopy.getIntrinsicWidth() == 36 && replacement.getIntrinsicWidth() == originalWidth,
                "bitmap copy uses resource density independently");
        ColorFilter filter = new PorterDuffColorFilter(0xff778899, PorterDuff.Mode.SRC_IN);
        replacement.setColorFilter(filter);
        replacement.draw(canvas);
        check(canvas.filter == filter, "explicit color filter has precedence");
        Bitmap updated = bitmap(11, 13);
        ((BitmapDrawable) replacement).setBitmap(updated);
        check(AuroraThemeIcons.systemIconName(replacement) == null
                && megler.NativeUiIcon.appBarThemeSource(replacement) == null,
                "replaced bitmap no longer claims the old theme mapping");
        replacement.draw(canvas);
        check(canvas.bitmap == updated && replacement.getIntrinsicWidth() == 11
                && replacement.getIntrinsicHeight() == 13, "later app bitmap");
        check(((BitmapDrawable) bitmapState.newDrawable()).getBitmap() == systemBitmap,
                "constant state retains its original bitmap after replacement");

        VectorDrawable vector = new VectorDrawable();
        setVectorSize(vector, "mW", 30);
        setVectorSize(vector, "mH", 20);
        resources.name = "ic_menu_copy";
        resources.verifiedFramework = true;
        vector.setAutoMirrored(true);
        check(AuroraThemeIcons.replace(resources, 0x0108ffff, vector, source) == vector,
                "auto-mirrored framework icon stays unchanged");
        vector.setAutoMirrored(false);
        resources.name = "ic_search";
        resources.verifiedFramework = false;
        vector.setAlpha(81);
        vector.setTint(0xff102030);
        vector.setColorFilter(filter);
        Drawable vectorReplacement = AuroraThemeIcons.replace(resources, APP_ICON, vector, source);
        check(AuroraThemeIcons.isSystemIcon(vectorReplacement)
                && AuroraThemeIcons.isSystemIcon(vectorReplacement.getConstantState().newDrawable())
                && !AuroraThemeIcons.isSystemIcon(vector),
                "verified Aurora vector replacement is identified after cloning");
        check(SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.systemIconName(vectorReplacement))
                && SystemThemeIcons.SEARCH.equals(AuroraThemeIcons.systemIconName(vectorReplacement.getConstantState().newDrawable())),
                "vector mapping and copies expose their exact native theme icon");
        vectorReplacement.setBounds(0, 0, 30, 20);
        vectorReplacement.draw(canvas);
        check(vectorReplacement instanceof VectorDrawable && vectorReplacement != vector
                && canvas.alpha == 81 && canvas.filter == filter,
                "vector alpha and explicit filter");
        check(vectorReplacement.getConstantState().newDrawable() instanceof VectorDrawable,
                "vector constant state");
        vectorReplacement.clearColorFilter();
        vectorReplacement.draw(canvas);
        check(canvas.filter instanceof PorterDuffColorFilter
                && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff102030,
                "vector XML tint survives replacement");
        vectorReplacement.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                new int[] {0xff123456, 0xff654321}));
        vectorReplacement.setState(new int[] {1});
        vectorReplacement.draw(canvas);
        check(vectorReplacement.isStateful()
                && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff123456,
                "later stateful tint");
        vectorReplacement.setAlpha(42);
        vectorReplacement.setChangingConfigurations(456);
        Drawable.ConstantState vectorState = vectorReplacement.getConstantState();
        check(vectorState.getChangingConfigurations() == 456, "vector constant state configurations");
        Drawable vectorCopy = vectorState.newDrawable();
        vectorCopy.setState(new int[] {1});
        vectorCopy.setBounds(0, 0, 30, 20);
        vectorCopy.draw(canvas);
        check(canvas.alpha == 42 && canvas.filter instanceof PorterDuffColorFilter
                && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xff123456
                && vectorCopy.getChangingConfigurations() == 456,
                "vector copy retains updated properties");

        VectorDrawable genericVector = new VectorDrawable();
        setVectorSize(genericVector, "mW", 24);
        setVectorSize(genericVector, "mH", 24);
        String[] genericAliases = {"ic_pencil", "ic_plus", "ic_xmark_white", "ic_comment",
                "ic_clock_black_24dp", "ic_place_pin"};
        String[] genericAliasIcons = {SystemThemeIcons.EDIT, SystemThemeIcons.ADD, SystemThemeIcons.CLOSE,
                SystemThemeIcons.CHAT, SystemThemeIcons.TIME, SystemThemeIcons.PIN};
        for (String packageName : new String[] {"example.app", "com.bandcamp.android"}) {
            resources.packageName = packageName;
            for (int i = 0; i < genericAliases.length; i++) {
                resources.name = genericAliases[i];
                requested[0] = null;
                Drawable genericIcon = AuroraThemeIcons.replace(resources, APP_ICON, genericVector, source);
                check(genericIcon != genericVector && AuroraThemeIcons.isSystemIcon(genericIcon)
                        && genericAliasIcons[i].equals(requested[0]),
                        "generic alias applies in every package: " + packageName + "/" + resources.name);
            }
            for (String removed : new String[] {"shared_ic_play", "ic_tralbum_download", "playlist_edit",
                    "shared_ic_place_pin_aqua", "ic_icxmarkwhite", "ic_vol_mute", "ic_password_reveal_hidden",
                    "ic_tabbar_search_on", "ic_check_white_disabled"}) {
                resources.name = removed;
                requested[0] = null;
                check(AuroraThemeIcons.replace(resources, APP_ICON, genericVector, source) == genericVector
                        && requested[0] == null,
                        "app-specific or disabled drawable stays unchanged: " + packageName + "/" + removed);
            }
        }
        resources.packageName = "example.app";
        resources.name = "ic_search";
        genericVector.setAutoMirrored(true);
        requested[0] = null;
        check(AuroraThemeIcons.replace(resources, APP_ICON, genericVector, source) == genericVector
                && requested[0] == null, "unverified mirrored vector stays unchanged");
        genericVector.setAutoMirrored(false);
        addStatefulPath(genericVector);
        check(AuroraThemeIcons.replace(resources, APP_ICON, genericVector, source) == genericVector
                && requested[0] == null, "unverified vector with stateful paths stays unchanged");

        check(AuroraThemeIcons.replace(resources, APP_ICON, original, icon -> null) == original,
                "unavailable icon falls back to original");
        resources.name = "ic_search_brand";
        check(AuroraThemeIcons.replace(resources, APP_ICON, original, source) == original,
                "unrecognised image stays unchanged");
        resources.name = "ic_search";
        original.setTileModeX(Shader.TileMode.REPEAT);
        check(AuroraThemeIcons.replace(resources, APP_ICON, original, source) == original,
                "tiled drawable stays unchanged");
        original.setTileModeX(null);
        original.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                new int[] {0xff000000, 0xffffffff}));
        check(AuroraThemeIcons.replace(resources, APP_ICON, original, source) == original,
                "stateful drawable stays unchanged");
        checkUnmappedRecording(resources, original, source, unmapped);
        checkBackgroundRecognition(systemBitmap);
        System.out.println("AuroraThemeIconsTest passed");
    }

    private static void drainRecognizer(AuroraThemeIcons.Recognizer recognizer) throws Exception {
        long deadline = System.nanoTime() + java.util.concurrent.TimeUnit.SECONDS.toNanos(5);
        while (true) {
            try {
                recognizer.worker.submit(() -> {}).get(5, java.util.concurrent.TimeUnit.SECONDS);
                return;
            } catch (java.util.concurrent.RejectedExecutionException busy) {
                if (System.nanoTime() >= deadline) throw busy;
                Thread.sleep(1);
            }
        }
    }

    private static VectorDrawable inflateIconVector(Resources resources, String path, int fill, boolean mirrored)
            throws Exception {
        return inflateIconVector(resources, testVectorXml(path, 0x1801, false, false, fill, mirrored));
    }

    private static VectorDrawable inflateIconVector(Resources resources, byte[] xml) throws Exception {
        XmlBlock.Parser parser = new XmlBlock(xml, "icon.xml").newParser();
        parser.mRes = resources;
        check(parser.next() == org.xmlpull.v1.XmlPullParser.START_TAG, "vector fixture starts with a tag");
        return VectorDrawable.meglerInflate(resources, parser, null, parser);
    }

    private static void checkBackgroundRecognition(Bitmap systemBitmap) throws Exception {
        String[] names = {"yt_outline_experimental_search_vd_theme_24", "quantum_ic_more_vert_white_24",
                "other_outline_gear_48dp", "another_outline_bell_vd_theme_24", "sample_outline_x_black_24",
                "example_fill_favorite_24", "example_fill_bookmark_24"};
        String[] icons = {SystemThemeIcons.SEARCH, SystemThemeIcons.MORE, SystemThemeIcons.SETTINGS,
                SystemThemeIcons.REMINDER, SystemThemeIcons.CLOSE, SystemThemeIcons.FAVORITE_SELECTED,
                SystemThemeIcons.BOOKMARK_ACTIVE};
        for (int i = 0; i < names.length; i++) {
            AuroraThemeIcons.Recognizer.Match match = AuroraThemeIcons.Recognizer.classify(names[i], null);
            check(match != null && icons[i].equals(match.icon) && !match.byContour,
                    "semantic family recognition: " + names[i]);
        }
        check(AuroraThemeIcons.Recognizer.classify(names[1], null).white, "white family variant is retained");
        for (String name : new String[] {"ic_search_brand", "brand_outline_search_24", "ic_play_pause_24",
                "search_ic_close_24", "ic_launcher_search", "shared_ic_play", "ic_tabbar_search_on",
                "yt_outline_experimental_search_disabled_vd_theme_24", "example_fill_home_24",
                "yt_fill_skip_back_10_vd_theme_24", "yt_outline_shorts_24", "ic_search_suggestion",
                "abc_ic_clear_material", "ic_check_white_disabled", "ic_search_white_black_24", "x"}) {
            check(AuroraThemeIcons.Recognizer.classify(name, null) == null,
                    "ambiguous, state-specific and branded names are not guessed: " + name);
        }
        String copyPath = "M16,1L4,1c-1.1,0 -2,0.9 -2,2v14h2L4,3h12L16,1zM19,5L8,5c-1.1,0 -2,0.9 -2,2v14c0,1.1 0.9,2 2,2h11c1.1,0 2,-0.9 2,-2L21,7c0,-1.1 -0.9,-2 -2,-2zM19,21L8,21L8,7h11v14z";
        AuroraThemeIcons.Recognizer.Match contour = AuroraThemeIcons.Recognizer.classify("a123", copyPath);
        check(contour != null && contour.byContour && SystemThemeIcons.COPY.equals(contour.icon),
                "known contour is recognized independently of its resource name");
        check(AuroraThemeIcons.Recognizer.classify(names[0], copyPath) == null
                && AuroraThemeIcons.Recognizer.classify("ic_launcher", copyPath) == null
                && AuroraThemeIcons.Recognizer.classify("a123", copyPath + "M1,1") == null,
                "conflicting evidence, launcher assets and modified contours stay original");

        AuroraThemeIcons.Recognizer recognizer = new AuroraThemeIcons.Recognizer();
        java.util.concurrent.CountDownLatch release = new java.util.concurrent.CountDownLatch(1);
        try {
            java.util.concurrent.CountDownLatch started = new java.util.concurrent.CountDownLatch(1);
            final Thread[] background = {null};
            recognizer.worker.execute(() -> {
                background[0] = Thread.currentThread();
                started.countDown();
                try { release.await(); }
                catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            });
            check(started.await(5, java.util.concurrent.TimeUnit.SECONDS), "background worker starts");
            check(background[0] != Thread.currentThread() && background[0].isDaemon()
                    && background[0].getPriority() == Thread.MIN_PRIORITY, "one low-priority daemon processes recognition");
            FakeResources resources = new FakeResources();
            resources.setImpl(new Resources(new AssetManager()).getImpl());
            resources.name = names[0];
            BitmapDrawable original = new BitmapDrawable(bitmap(24, 24));
            java.util.concurrent.atomic.AtomicInteger sourceCalls = new java.util.concurrent.atomic.AtomicInteger();
            final String[] requested = {null};
            AuroraThemeIcons.Source source = icon -> {
                sourceCalls.incrementAndGet();
                requested[0] = icon;
                return systemBitmap;
            };
            java.util.concurrent.FutureTask<Drawable> request = new java.util.concurrent.FutureTask<>(
                    () -> AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer));
            Thread caller = new Thread(request, "icon-test-caller");
            caller.setDaemon(true);
            caller.start();
            check(request.get(2, java.util.concurrent.TimeUnit.SECONDS) == original && sourceCalls.get() == 0,
                    "resource loading returns the exact original without waiting for a blocked worker");
            caller.join(2000);
            check(AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer) == original
                    && recognizer.worker.getQueue().size() == 1, "pending requests are deduplicated");
            release.countDown();
            drainRecognizer(recognizer);
            Drawable matched = AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer);
            check(matched != original && AuroraThemeIcons.isSystemIcon(matched)
                    && SystemThemeIcons.SEARCH.equals(requested[0]), "ready result applies at the next resource load");
            check(AuroraThemeIcons.replace(resources, APP_ICON, original, icon -> null, recognizer) == original,
                    "a cached match still keeps the original when the native icon is unavailable");
            check(original.getBitmap() != systemBitmap, "background result does not mutate an existing drawable");
            long tasks = recognizer.worker.getTaskCount();
            AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer);
            check(recognizer.worker.getTaskCount() == tasks, "cached recognition needs no further background work");

            resources.name = "quantum_ic_more_vert_white_48dp";
            check(AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer) == original,
                    "another name at the same resource ID does not reuse an old match");
            drainRecognizer(recognizer);
            Drawable white = AuroraThemeIcons.replace(resources, APP_ICON, original, source, recognizer);
            white.setBounds(4, 9, 40, 37);
            RecordingCanvas canvas = new RecordingCanvas();
            white.draw(canvas);
            check(white instanceof BitmapDrawable && canvas.bitmap == systemBitmap
                    && white.getIntrinsicWidth() == original.getIntrinsicWidth()
                    && canvas.filter instanceof PorterDuffColorFilter
                    && ((PorterDuffColorFilter) canvas.filter).getColor() == 0xffffffff,
                    "background bitmap match preserves geometry and its white variant");
            white.setTint(0xff123456);
            white.draw(canvas);
            check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xff123456, "app tint overrides white variant");
            white.setTintList(null);
            Drawable whiteCopy = white.getConstantState().newDrawable();
            whiteCopy.setBounds(0, 0, 24, 24);
            whiteCopy.draw(canvas);
            check(((PorterDuffColorFilter) canvas.filter).getColor() == 0xffffffff,
                    "white variant survives cloning and clearing tint");
            ((BitmapDrawable) whiteCopy).setBitmap(bitmap(12, 12));
            whiteCopy.draw(canvas);
            check(canvas.filter == null, "replacement bitmap supplied by the app does not inherit the white fallback");

            VectorDrawable vector = inflateIconVector(resources, copyPath, 0xffffffff, true);
            check(copyPath.equals(vector.meglerIconPathData()) && vector.meglerIconWhiteFill()
                    && copyPath.equals(((VectorDrawable) vector.getConstantState().newDrawable()).meglerIconPathData()),
                    "inflation retains bounded immutable contour metadata across resource clones");
            int[][] unsupportedPaths = {
                {android.R.attr.name, android.util.TypedValue.TYPE_STRING, 0},
                {android.R.attr.strokeWidth, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(1)},
                {android.R.attr.trimPathEnd, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(0.5f)},
                {android.R.attr.fillAlpha, android.util.TypedValue.TYPE_FLOAT, Float.floatToIntBits(0.5f)},
                {android.R.attr.fillType, android.util.TypedValue.TYPE_INT_DEC, 1}
            };
            for (int[] attr : unsupportedPaths) {
                VectorDrawable complex = inflateIconVector(resources, testVectorXml(copyPath, 0x1801, false,
                        false, 0xffffffff, false, attr[0], attr[1], attr[2]));
                check(complex.meglerIconPathData() == null,
                        "animated targets, strokes, trimming and custom fills are not simple contours");
            }
            vector.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
            vector.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                    new int[] {0xff123456, 0xff654321}));
            vector.setState(new int[] {1});
            vector.setAlpha(133);
            resources.name = "a123";
            check(AuroraThemeIcons.replace(resources, APP_ICON, vector, source, recognizer) == vector,
                    "unknown mirrored vector is not synchronously inspected");
            drainRecognizer(recognizer);
            Drawable verified = AuroraThemeIcons.replace(resources, APP_ICON, vector, source, recognizer);
            check(verified != vector && verified instanceof VectorDrawable
                    && SystemThemeIcons.COPY.equals(requested[0]), "actual contour permits a renamed vector replacement");
            verified.setBounds(3, 5, 23, 25);
            MirrorBitmapCanvas mirrored = new MirrorBitmapCanvas();
            verified.draw(mirrored);
            check(mirrored.saves == 1 && mirrored.restores == 1 && mirrored.scaleX == -1
                    && mirrored.alpha == 133 && ((PorterDuffColorFilter) mirrored.filter).getColor() == 0xff123456,
                    "verified background match preserves RTL, alpha and initial tint state");
            verified.setState(new int[0]);
            verified.draw(mirrored);
            check(((PorterDuffColorFilter) mirrored.filter).getColor() == 0xff654321,
                    "verified background match follows later tint states");
            addStatefulPath(vector);
            check(AuroraThemeIcons.replace(resources, APP_ICON, vector, source, recognizer) == vector,
                    "cached recognition never overrides stateful path content");
            VectorDrawable changed = inflateIconVector(resources, "M0,0 L1,1", 0xffffffff, false);
            check(AuroraThemeIcons.replace(resources, APP_ICON, changed, source, recognizer) == changed,
                    "different resource content does not reuse a contour match");
            drainRecognizer(recognizer);
            tasks = recognizer.worker.getTaskCount();
            check(AuroraThemeIcons.replace(resources, APP_ICON, changed, source, recognizer) == changed
                    && recognizer.worker.getTaskCount() == tasks, "negative decisions are cached too");
            resources.name = "another_outline_search_24";
            changed.setAutoMirrored(true);
            changed.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
            changed.setTintList(new ColorStateList(new int[][] {new int[] {1}, new int[0]},
                    new int[] {0xff123456, 0xff654321}));
            changed.setState(new int[] {1});
            check(AuroraThemeIcons.replace(resources, APP_ICON, changed, source, recognizer) == changed,
                    "semantic recognition is asynchronous even for a tint-only stateful vector");
            drainRecognizer(recognizer);
            Drawable namedVector = AuroraThemeIcons.replace(resources, APP_ICON, changed, source, recognizer);
            namedVector.setBounds(0, 0, 24, 24);
            MirrorBitmapCanvas namedCanvas = new MirrorBitmapCanvas();
            namedVector.draw(namedCanvas);
            check(namedVector != changed && namedVector.isStateful() && namedCanvas.scaleX == -1
                    && ((PorterDuffColorFilter) namedCanvas.filter).getColor() == 0xff123456,
                    "simple monochrome vectors preserve mirroring and tint states after name recognition");
            VectorDrawable colored = inflateIconVector(resources, copyPath, 0xffff0000, false);
            check(colored.meglerIconPathData() == null, "custom-colored artwork is not a contour candidate");
            resources.name = names[0];
            resources.verifiedFramework = false;
            check(AuroraThemeIcons.replace(resources, 0x0108ffff, original, source, recognizer) == original,
                    "background results cannot bypass framework resource validation");
            tasks = recognizer.worker.getTaskCount();
            resources.name = "some_outline_search_24";
            BitmapDrawable large = new BitmapDrawable(bitmap(1024, 1024));
            check(AuroraThemeIcons.replace(resources, APP_ICON, large, source, recognizer) == large
                    && recognizer.worker.getTaskCount() == tasks,
                    "large images do not enter the recognition queue");
            check(recognizer.lookup(new String(new char[193]), null) == null
                    && recognizer.lookup(null, new String(new char[4097])) == null
                    && recognizer.worker.getTaskCount() == tasks, "unbounded metadata is never queued");

            for (int i = 0; i <= AuroraThemeIcons.Recognizer.MAX_CACHED; i++) {
                recognizer.lookup("ic_unknown_" + i, null);
                if ((i & 15) == 15) drainRecognizer(recognizer);
            }
            drainRecognizer(recognizer);
            tasks = recognizer.worker.getTaskCount();
            check(recognizer.lookup(names[0], null) == null && recognizer.worker.getTaskCount() == tasks + 1,
                    "bounded cache evicts old decisions instead of growing with every resource");
            drainRecognizer(recognizer);

            java.util.concurrent.CountDownLatch busy = new java.util.concurrent.CountDownLatch(1);
            java.util.concurrent.CountDownLatch unblock = new java.util.concurrent.CountDownLatch(1);
            try {
                recognizer.worker.execute(() -> {
                    busy.countDown();
                    try { unblock.await(); }
                    catch (InterruptedException e) { Thread.currentThread().interrupt(); }
                });
                check(busy.await(5, java.util.concurrent.TimeUnit.SECONDS), "saturation test blocks the worker");
                for (int i = 0; i < AuroraThemeIcons.Recognizer.MAX_PENDING; i++)
                    recognizer.lookup("ic_queued_" + i, null);
                check(recognizer.worker.getQueue().size() == AuroraThemeIcons.Recognizer.MAX_PENDING,
                        "recognition queue has a fixed upper bound");
                check(recognizer.lookup("last_outline_search_24", null) == null
                        && recognizer.worker.getQueue().size() == AuroraThemeIcons.Recognizer.MAX_PENDING,
                        "full queue leaves the icon unchanged without running analysis on the caller");
            } finally { unblock.countDown(); }
            drainRecognizer(recognizer);
            recognizer.lookup("last_outline_search_24", null);
            drainRecognizer(recognizer);
            check(recognizer.lookup("last_outline_search_24", null) != null,
                    "a request rejected under load can be retried later");
        } finally {
            release.countDown();
            recognizer.worker.shutdownNow();
            check(recognizer.worker.awaitTermination(5, java.util.concurrent.TimeUnit.SECONDS),
                    "recognition test leaves no worker running");
        }
        AuroraThemeIcons.Recognizer unavailable = new AuroraThemeIcons.Recognizer();
        try {
            unavailable.worker.setThreadFactory(work -> { throw new IllegalStateException("test worker start failure"); });
            check(unavailable.lookup(names[0], null) == null && unavailable.worker.getQueue().isEmpty(),
                    "worker startup failure is reported without retaining queued work");
            check(unavailable.lookup(names[1], null) == null && unavailable.worker.getQueue().isEmpty(),
                    "unavailable recognition keeps originals without retrying on every load");
        } finally { unavailable.worker.shutdownNow(); }
    }

    private static void checkUnmappedRecording(FakeResources resources, BitmapDrawable stateful,
            AuroraThemeIcons.Source source, java.util.List<String> unmapped) throws Exception {
        BitmapDrawable plain = new BitmapDrawable(bitmap(24, 32));
        String size = plain.getIntrinsicWidth() + "x" + plain.getIntrinsicHeight();
        resources.packageName = "example.app";
        resources.verifiedFramework = true;
        AuroraThemeIcons.sUnmappedSeen.clear();
        unmapped.clear();
        resources.name = "ic_brand_badge_24dp";
        check(AuroraThemeIcons.replace(resources, APP_ICON, plain, source) == plain
                && AuroraThemeIcons.replace(resources, APP_ICON, plain, source) == plain
                && unmapped.equals(java.util.Collections.singletonList(
                        "example.app/ic_brand_badge_24dp\tunmapped\tbrand_badge\t" + size + "\tbitmap")),
                "unmapped icon is recorded once: " + unmapped);

        AuroraThemeIcons.sUnmappedSeen.clear();
        unmapped.clear();
        resources.name = "ic_search";
        check(AuroraThemeIcons.replace(resources, APP_ICON, plain, source) != plain && unmapped.isEmpty(),
                "mapped icon is not recorded");
        for (String launcher : new String[] {"ic_launcher", "ic_launcher_foreground"}) {
            resources.name = launcher;
            check(AuroraThemeIcons.replace(resources, APP_ICON, plain, source) == plain && unmapped.isEmpty(),
                    "launcher icon is not recorded: " + launcher);
            AuroraThemeIcons.sUnmappedSeen.clear();
        }
        resources.name = "ic_brand_badge";
        for (Bitmap notIcon : new Bitmap[] {bitmap(300, 300), bitmap(8, 64), bitmap(4, 4)}) {
            AuroraThemeIcons.sUnmappedSeen.clear();
            check(AuroraThemeIcons.replace(resources, APP_ICON, new BitmapDrawable(notIcon), source) != null
                    && unmapped.isEmpty(), "large, thin or tiny image is not recorded");
        }
        resources.verifiedFramework = false;
        check(AuroraThemeIcons.replace(resources, 0x0108ffff, plain, source) == plain && unmapped.isEmpty(),
                "unverified framework drawable is not recorded");
        resources.verifiedFramework = true;

        VectorDrawable mirrored = new VectorDrawable();
        setVectorSize(mirrored, "mW", 24);
        setVectorSize(mirrored, "mH", 24);
        mirrored.setAutoMirrored(true);
        resources.name = "ic_search";
        AuroraThemeIcons.sUnmappedSeen.clear();
        check(AuroraThemeIcons.replace(resources, APP_ICON, mirrored, source) == mirrored
                && unmapped.equals(java.util.Collections.singletonList(
                        "example.app/ic_search\tmirrored\tsearch\t24x24\tvector")),
                "mapped mirrored icon is recorded as mirrored: " + unmapped);
        unmapped.clear();
        AuroraThemeIcons.sUnmappedSeen.clear();
        String statefulSize = stateful.getIntrinsicWidth() + "x" + stateful.getIntrinsicHeight();
        check(stateful.isStateful() && AuroraThemeIcons.replace(resources, APP_ICON, stateful, source) == stateful
                && unmapped.equals(java.util.Collections.singletonList(
                        "example.app/ic_search\tstateful\tsearch\t" + statefulSize + "\tbitmap")),
                "mapped stateful icon is recorded as stateful: " + unmapped);

        java.io.File dir = java.nio.file.Files.createTempDirectory("acl-unmapped-icons").toFile();
        java.io.File file = new java.io.File(dir, AuroraThemeIcons.UNMAPPED_FILE);
        AuroraThemeIcons.FileUnmappedSink first = new AuroraThemeIcons.FileUnmappedSink(file);
        first.write("a/ic_one\tunmapped\tone\t24x24\tvector");
        first.write("a/ic_one\tunmapped\tone\t48x48\tvector");
        first.write("a/ic_one\tstateful\tone\t24x24\tvector");
        AuroraThemeIcons.FileUnmappedSink nextLaunch = new AuroraThemeIcons.FileUnmappedSink(file);
        nextLaunch.write("a/ic_one\tunmapped\tone\t24x24\tvector");
        nextLaunch.record("b/ic_two\tunmapped\ttwo\t24x24\tbitmap");
        java.util.List<String> expected = java.util.Arrays.asList("a/ic_one\tunmapped\tone\t24x24\tvector",
                "a/ic_one\tstateful\tone\t24x24\tvector", "b/ic_two\tunmapped\ttwo\t24x24\tbitmap");
        java.util.List<String> lines = java.util.Collections.emptyList();
        for (int i = 0; i < 200 && !lines.equals(expected); i++) {
            Thread.sleep(10);
            lines = java.nio.file.Files.readAllLines(file.toPath(), java.nio.charset.StandardCharsets.UTF_8);
        }
        check(lines.equals(expected), "unmapped icon file accumulates unique lines across launches: " + lines);
        java.io.File missing = new java.io.File(new java.io.File(dir, "missing"), AuroraThemeIcons.UNMAPPED_FILE);
        AuroraThemeIcons.FileUnmappedSink unavailable = new AuroraThemeIcons.FileUnmappedSink(missing);
        unavailable.write("a/ic_one\tunmapped\tone\t24x24\tvector");
        unavailable.write("a/ic_two\tunmapped\ttwo\t24x24\tvector");
        check(!missing.exists(), "unavailable unmapped icon file is skipped");
        file.delete();
        dir.delete();
    }
}
