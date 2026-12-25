package android.content.res;

import android.util.TypedValue;
import java.lang.reflect.Field;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import sun.misc.Unsafe;

public final class AndroidColorResourcesTest {
    private static final int FIRST = 0x0106001d, LAST = 0x010600d1;
    private static final int APP_ALIAS = 0x7f060001, APP_STYLE = 0x7f030001, APP_LITERAL = 0x7f060002;
    private static final int PLATFORM_ALIAS = 0x010601f0, PLATFORM_STYLE = 0x01030001;
    private static final int LIGHT_BACKGROUND = 0x0106006a, DARK_BACKGROUND = 0x01060095;
    private static final int LIGHT_PRIMARY = 0x01060060, DARK_PRIMARY = 0x0106008b;
    private static final int MISSING = 0x01060091;

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static final class Table {
        final ByteBuffer bytes = ByteBuffer.allocate(16384).order(ByteOrder.LITTLE_ENDIAN);
        final ResTable table;
        int next = 8;

        Table() {
            bytes.putShort(0, (short) 2).putShort(2, (short) 8).putInt(4, 8);
            table = new ResTable(bytes, 0);
        }

        int entry(int id, boolean bag) {
            int pkg = id >>> 24, type = (id >>> 16) & 255;
            ResTable.Package p = table.byId[pkg];
            if (p == null) {
                p = new ResTable.Package();
                p.id = pkg;
                table.byId[pkg] = p;
                table.packages.add(p);
            }
            ResTable.Type t = p.types[type];
            if (t == null) {
                t = new ResTable.Type();
                t.id = type;
                t.name = type == 3 ? "style" : "color";
                p.types[type] = t;
            }
            ResTable.TypeChunk chunk = new ResTable.TypeChunk();
            chunk.src = table;
            chunk.sparse = true;
            chunk.entryCount = 1;
            chunk.indexStart = next;
            chunk.entriesStart = next + 4;
            bytes.putShort(next, (short) id).putShort(next + 2, (short) 0);
            int off = chunk.entriesStart;
            bytes.putShort(off, (short) (bag ? 16 : 8));
            bytes.putShort(off + 2, (short) (bag ? 1 : 0));
            t.configs.add(chunk);
            next += 36;
            return off;
        }

        void value(int id, int type, int data) {
            int off = entry(id, false);
            bytes.putShort(off + 8, (short) 8).put(off + 11, (byte) type).putInt(off + 12, data);
        }

        void style(int id, int attr, int reference) {
            int off = entry(id, true);
            bytes.putInt(off + 8, 0).putInt(off + 12, 1).putInt(off + 16, attr);
            bytes.putShort(off + 20, (short) 8).put(off + 23, (byte) TypedValue.TYPE_REFERENCE);
            bytes.putInt(off + 24, reference);
        }
    }

    private static final class TableResources extends Resources {
        final Table platform = new Table(), app = new Table();
        int xmlLoads;

        TableResources() throws Exception {
            super((ClassLoader) null);
            Field field = Unsafe.class.getDeclaredField("theUnsafe");
            field.setAccessible(true);
            ResourcesImpl impl = (ResourcesImpl) ((Unsafe) field.get(null)).allocateInstance(ResourcesImpl.class);
            impl.mCfg = new ResTable.Config("en", "US", 360, 640, 160, false, 28);
            field = ResourcesImpl.class.getDeclaredField("mColorCache");
            field.setAccessible(true);
            field.set(impl, new java.util.HashMap<Integer, ColorStateList>());
            field = Resources.class.getDeclaredField("mResourcesImpl");
            field.setAccessible(true);
            field.set(this, impl);
        }

        @Override ResTable table(int id) {
            return id >>> 24 == 1 ? platform.table : app.table;
        }

        @Override public XmlResourceParser meglerXml(String path, int id) {
            xmlLoads++;
            throw new NotFoundException("Synthetic selector cache miss");
        }
    }

    private static final class SelectorResources extends Resources {
        final ColorStateList selector = new ColorStateList(
                new int[][] {new int[] {android.R.attr.state_pressed}, new int[0]},
                new int[] {0xff123456, 0xffabcdef});

        SelectorResources() { super((ClassLoader) null); }

        @Override public void getValue(int id, TypedValue out, boolean resolveRefs) {
            out.type = TypedValue.TYPE_STRING;
            out.string = "res/color/app_selector.xml";
        }

        @Override public ColorStateList loadColorStateList(TypedValue value, int id, Theme theme) {
            return selector;
        }
    }

    private static int original(int id) {
        return 0x7f000000 | (id * 73 & 0x00ffffff);
    }

    private static XmlBlock.Parser attributes(Resources resources, int origin, int type, int data) throws Exception {
        ByteBuffer b = ByteBuffer.allocate(100).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 3).putShort((short) 8).putInt(100);
        b.putShort((short) 0x0180).putShort((short) 8).putInt(12).putInt(android.R.attr.colorAccent);
        b.putShort((short) 0x0102).putShort((short) 16).putInt(56).putInt(1).putInt(-1);
        b.putInt(-1).putInt(0).putShort((short) 20).putShort((short) 20).putShort((short) 1);
        b.putShort((short) 0).putShort((short) 0).putShort((short) 0);
        b.putInt(-1).putInt(0).putInt(-1).putShort((short) 8).put((byte) 0).put((byte) type).putInt(data);
        b.putShort((short) 0x0103).putShort((short) 16).putInt(24).putInt(1).putInt(-1).putInt(-1).putInt(0);
        XmlBlock.Parser parser = new XmlBlock(b.array(), "colour-provenance.xml").newParser();
        parser.mRes = resources;
        parser.meglerPlatform = origin >>> 24 == 1;
        parser.next();
        return parser;
    }

    public static void main(String[] args) throws Exception {
        int[] nativeColors = {
            0xfff1f3f5, 0xff111315, 0xff67696b, 0xff175f8b, 0xff22665a, 0xffdee5eb, 0xff654175, 0xffb12030,
            0xff111820, 0xfff2f4f6, 0xffa4a8ac, 0xff70bcde, 0xff78c8aa, 0xff263c50, 0xffbd9dcb, 0xffed8999
        };
        megler.Native.nativeMaterialColors = nativeColors;
        TableResources resources = new TableResources();
        for (int id = FIRST; id <= LAST; id++) {
            if (id != MISSING)
                resources.platform.value(id, TypedValue.TYPE_INT_COLOR_ARGB8, original(id));
        }
        resources.app.value(APP_ALIAS, TypedValue.TYPE_REFERENCE, FIRST);
        resources.app.value(APP_LITERAL, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff293a4b);
        resources.platform.value(PLATFORM_ALIAS, TypedValue.TYPE_REFERENCE, FIRST);
        resources.app.style(APP_STYLE, android.R.attr.colorAccent, FIRST);
        resources.platform.style(PLATFORM_STYLE, android.R.attr.colorAccent, FIRST);
        int inherited = resources.app.entry(0x7f030002, true);
        resources.app.bytes.putInt(inherited + 8, PLATFORM_STYLE).putInt(inherited + 12, 0);

        TypedValue value = new TypedValue();
        for (int id = FIRST; id <= LAST; id++) {
            if (id == MISSING) continue;
            check(resources.meglerValue(id, value, true) && value.data == original(id),
                    "internal framework lookup preserves Android 9 table colour");
        }
        int deviceDefaultAccent = 0x0106002c;
        check(resources.meglerValue(deviceDefaultAccent, value, true)
                && value.data == original(deviceDefaultAccent), "DeviceDefault accent resolves as an Android 9 colour");
        check(resources.getColor(deviceDefaultAccent, null) != value.data,
                "public lookup of the same ID uses its Material You meaning");
        for (int id = FIRST; id <= LAST; id++) {
            resources.getValue(id, value, true);
            check(value.type == TypedValue.TYPE_INT_COLOR_ARGB8, "all public Material You colours resolve");
            String name = megler.MaterialYouColors.name(id);
            check(resources.getIdentifier("android:color/" + name, null, null) == id, "system colour name lookup");
            check(resources.getResourceName(id).equals("android:color/" + name), "system colour metadata");
        }
        check(resources.getColor(LIGHT_BACKGROUND, null) == nativeColors[0], "light background is native Aurora");
        check(resources.getColor(DARK_BACKGROUND, null) == nativeColors[8], "dark background is native Aurora");
        check(resources.getColor(LIGHT_PRIMARY, null) == nativeColors[3], "light accent is native Aurora");
        check(resources.getColor(DARK_PRIMARY, null) == nativeColors[11], "dark accent is native Aurora");
        check(resources.getColor(0x0106006b, null) == nativeColors[1], "on-background is native primary text");
        check(resources.getColor(0x010600a1, null) == nativeColors[10], "dark variant text is native secondary");
        check(resources.getColor(0x01060078, null) == nativeColors[7], "error uses native error, not accent");
        check(resources.getColor(0x0106003f, null) == nativeColors[3], "Android 12 light tonal accent anchor");
        check(resources.getColor(0x0106003b, null) == nativeColors[11], "Android 12 dark tonal accent anchor");
        check(resources.getColorStateList(LIGHT_PRIMARY, null).getDefaultColor() == nativeColors[3],
                "Material You ColorStateList uses native accent");
        check(resources.getColor(APP_LITERAL, null) == 0xff293a4b, "app-authored literal is not recoloured");
        check(resources.getColor(PLATFORM_ALIAS, null) == original(FIRST), "Android 9 aliases are not bridged");
        resources.getValue(APP_ALIAS, value, false);
        check(value.type == TypedValue.TYPE_REFERENCE && value.data == FIRST, "unresolved app reference preserved");
        resources.getValue(APP_ALIAS, value, true);
        check(value.data == nativeColors[0], "app reference to a Material You slot uses native palette");
        check(resources.getColor(APP_ALIAS, null) == nativeColors[0], "app Material You alias is bridged");
        Resources.Bag bag = resources.meglerBag(APP_STYLE);
        int index = bag.indexOf(android.R.attr.colorAccent);
        check(index >= 0 && bag.types[index] == TypedValue.TYPE_REFERENCE && bag.data[index] == FIRST,
                "style reference is not rewritten into a generated colour");
        Resources.Theme appTheme = resources.newTheme();
        appTheme.applyStyle(APP_STYLE, true);
        check(appTheme.resolveAttribute(android.R.attr.colorAccent, value, true) && value.data == nativeColors[0],
                "app theme explicitly requesting Material You is bridged");
        TypedArray attrs = appTheme.obtainStyledAttributes(new int[] {android.R.attr.colorAccent});
        check(attrs.getColor(0, 0) == nativeColors[0], "app styled attribute uses native palette");
        attrs.recycle();
        Resources.Theme inheritedTheme = resources.newTheme();
        inheritedTheme.applyStyle(0x7f030002, true);
        check(inheritedTheme.resolveAttribute(android.R.attr.colorAccent, value, true) && value.data == original(FIRST),
                "inheriting a platform style does not opt its private colours into Material You");
        check(resources.getIntArray(APP_STYLE)[0] == nativeColors[0], "app array may explicitly request Material You");
        check(resources.getIntArray(PLATFORM_STYLE)[0] == original(FIRST), "framework array retains old namespace");
        attrs = resources.obtainTypedArray(APP_STYLE);
        check(attrs.getColor(0, 0) == nativeColors[0], "app typed array is bridged");
        attrs.recycle();
        attrs = resources.obtainTypedArray(PLATFORM_STYLE);
        check(attrs.getColor(0, 0) == original(FIRST), "framework typed array is not recoloured");
        attrs.recycle();
        Resources.Theme platformTheme = resources.newTheme();
        platformTheme.applyStyle(PLATFORM_STYLE, true);
        check(platformTheme.resolveAttribute(android.R.attr.colorAccent, value, true) && value.data == original(FIRST),
                "platform theme retains Android 9 private colour despite ID collision");
        attrs = platformTheme.obtainStyledAttributes(new int[] {android.R.attr.colorAccent});
        check(attrs.getColor(0, 0) == original(FIRST), "platform styled attribute is not recoloured");
        attrs.recycle();
        resources.platform.style(0x01030002, android.R.attr.colorAccent, deviceDefaultAccent);
        Resources.Theme deviceTheme = resources.newTheme();
        deviceTheme.applyStyle(0x01030002, true);
        attrs = deviceTheme.obtainStyledAttributes(new int[] {android.R.attr.colorAccent});
        TypedValue platformAccent = new TypedValue();
        boolean platformResolved = (Boolean) Resources.class.getMethod(
                "meglerValue", int.class, TypedValue.class, boolean.class)
                .invoke(resources, deviceDefaultAccent, platformAccent, true);
        check(platformResolved && attrs.getColor(0, 0) == platformAccent.data,
                "DeviceDefault theme matches its framework resource, not the public colliding colour");
        attrs.recycle();
        TypedValue unresolved = new TypedValue();
        unresolved.type = TypedValue.TYPE_REFERENCE;
        unresolved.data = FIRST;
        attrs = new TypedArray(resources, null, 1);
        attrs.set(0, unresolved);
        check(attrs.getColor(0, 0) == original(FIRST), "typed array colour lookup retains platform namespace");
        check(attrs.getColorStateList(0).getDefaultColor() == original(FIRST),
                "typed array colour-state-list lookup retains platform namespace");
        attrs.recycle();
        attrs = resources.obtainAttributes(attributes(resources, 0x7f020001, TypedValue.TYPE_REFERENCE, FIRST),
                new int[] {android.R.attr.colorAccent});
        check(attrs.getColor(0, 0) == nativeColors[0], "app XML reference opts into Material You");
        attrs.recycle();
        attrs = resources.obtainAttributes(attributes(resources, 0x01020001, TypedValue.TYPE_REFERENCE, FIRST),
                new int[] {android.R.attr.colorAccent});
        check(attrs.getColor(0, 0) == original(FIRST), "platform XML retains its Android 9 selector namespace");
        attrs.recycle();
        attrs = resources.obtainAttributes(attributes(resources, 0x7f020001, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff293a4b),
                new int[] {android.R.attr.colorAccent});
        check(attrs.getColor(0, 0) == 0xff293a4b, "app XML literal is unchanged");
        attrs.recycle();

        TypedValue xml = new TypedValue();
        xml.type = TypedValue.TYPE_STRING;
        xml.string = "res/color/native-selector.xml";
        ResourcesImpl impl = resources.getImpl();
        impl.meglerSyncMaterialColors();
        ColorStateList cached = ColorStateList.valueOf(nativeColors[3]);
        impl.mColorCache.put(APP_LITERAL, cached);
        check(resources.loadColorStateList(xml, APP_LITERAL, null) == cached && resources.xmlLoads == 0,
                "unchanged native palette keeps selector cache warm");

        SelectorResources selectors = new SelectorResources();
        check(selectors.getColorStateList(FIRST, null) == selectors.selector, "state list is not flattened");
        check(selectors.getColor(FIRST, null) == selectors.selector.getDefaultColor(), "selector default preserved");
        check(selectors.getColorStateList(FIRST, null).getColorForState(
                new int[] {android.R.attr.state_pressed}, 0) == 0xff123456, "pressed colour preserved");

        int[] updated = nativeColors.clone();
        updated[0] = 0xffe6e8ea;
        updated[3] = 0xff356f55;
        megler.Native.nativeMaterialColors = updated;
        check(resources.getColor(LIGHT_PRIMARY, null) == updated[3], "native palette changes are reflected");
        check(appTheme.resolveAttribute(android.R.attr.colorAccent, value, true) && value.data == updated[0],
                "theme does not cache substituted literals");
        check(resources.getColor(APP_LITERAL, null) == 0xff293a4b, "native theme changes do not recolour app literals");
        boolean invalidated = false;
        try { resources.loadColorStateList(xml, APP_LITERAL, null); }
        catch (Resources.NotFoundException expected) { invalidated = true; }
        check(invalidated && resources.xmlLoads == 1, "native palette change invalidates inflated selector colours");
        bag.put(android.R.attr.colorAccent, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff293a4b, null, 0, APP_STYLE);
        appTheme.applyStyle(APP_STYLE, true);
        check(appTheme.resolveAttribute(android.R.attr.colorAccent, value, true) && value.data == 0xff293a4b,
                "an application's explicit theme accent overrides its earlier Material You request");

        megler.Native.nativeMaterialColors = null;
        for (int api = 0; api < 3; api++) {
            boolean missing = false;
            try {
                if (api == 0) resources.getValue(MISSING, value, true);
                else if (api == 1) resources.getColor(MISSING, null);
                else resources.getColorStateList(MISSING, null);
            } catch (Resources.NotFoundException expected) {
                missing = true;
            }
            check(missing, "missing native palette is explicit, never a fixed blue fallback for API " + api);
        }
        System.out.println("AndroidColorResourcesTest passed");
    }
}
