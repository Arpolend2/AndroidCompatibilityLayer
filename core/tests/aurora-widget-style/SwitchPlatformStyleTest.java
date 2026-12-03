package android.content.res;

import android.content.ContextWrapper;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.RadioButton;
import android.widget.Switch;
import android.widget.ProgressBar;
import android.widget.AbsSeekBar;
import android.widget.SeekBar;
import android.widget.Button;
import android.widget.EditText;
import android.widget.Spinner;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.ToggleButton;
import android.widget.AutoCompleteTextView;
import android.widget.MultiAutoCompleteTextView;
import android.widget.CheckedTextView;
import android.widget.AbsListView;
import android.widget.ListView;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.HashMap;

public final class SwitchPlatformStyleTest {
    private static final int THEME = 0x01030011, STYLE = 0x01030012;
    private static final int THUMB = 0x01080011, TRACK = 0x01080012, BUTTON = 0x01080013;
    private static final int PROGRESS = 0x01080014;
    private static final int BACKGROUND = 0x01080015;
    private static final int SELECTOR = 0x01080016;
    private static final int CUSTOM_STYLE_ATTR = 0x01010023;

    private static final class TestDrawable extends Drawable {
        int draws;
        @Override public void draw(Canvas canvas) {
            draws++;
            if (canvas instanceof RecordingCanvas) ((RecordingCanvas) canvas).order += "S";
        }
        @Override public int getIntrinsicWidth() { return 24; }
        @Override public int getIntrinsicHeight() { return 24; }
    }

    private static final class FakeResources extends Resources {
        final HashMap<Integer, Bag> bags = new HashMap<>();
        final DisplayMetrics metrics = new DisplayMetrics();
        final Configuration configuration = new Configuration();
        final TestDrawable thumb = new TestDrawable(), track = new TestDrawable();
        final TestDrawable button = new TestDrawable();
        final TestDrawable progress = new TestDrawable();
        final TestDrawable background = new TestDrawable();
        final TestDrawable selector = new TestDrawable();
        boolean platform = true;
        byte[] xml;
        FakeResources() {
            super((ClassLoader) null);
            metrics.density = metrics.scaledDensity = 1;
            Bag theme = new Bag(), style = new Bag();
            bags.put(THEME, theme); bags.put(STYLE, style);
            theme.put(android.R.attr.switchStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.checkboxStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.radioButtonStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(CUSTOM_STYLE_ATTR, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.progressBarStyleHorizontal, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.seekBarStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.buttonStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.editTextStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.spinnerStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.imageButtonStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.buttonStyleToggle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.autoCompleteTextViewStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.checkedTextViewStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.listViewStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
            theme.put(android.R.attr.listChoiceIndicatorSingle, TypedValue.TYPE_REFERENCE, BUTTON, null, 0, THEME);
            theme.put(android.R.attr.listChoiceIndicatorMultiple, TypedValue.TYPE_REFERENCE, BUTTON, null, 0, THEME);
            theme.put(android.R.attr.textCheckMark, TypedValue.TYPE_REFERENCE, BUTTON, null, 0, THEME);
            theme.put(android.R.attr.colorAccent, TypedValue.TYPE_INT_COLOR_ARGB8, 0xff126789, null, 0, THEME);
            style.put(megler.S.Switch[megler.S.Switch_thumb], TypedValue.TYPE_REFERENCE, THUMB, null, 0, STYLE);
            style.put(megler.S.Switch[megler.S.Switch_track], TypedValue.TYPE_REFERENCE, TRACK, null, 0, STYLE);
            style.put(megler.S.CompoundButton[megler.S.CompoundButton_button], TypedValue.TYPE_REFERENCE, BUTTON, null, 0, STYLE);
            style.put(megler.S.ProgressBar[megler.S.ProgressBar_progressDrawable], TypedValue.TYPE_REFERENCE, PROGRESS, null, 0, STYLE);
            style.put(android.R.attr.background, TypedValue.TYPE_REFERENCE, BACKGROUND, null, 0, STYLE);
            style.put(android.R.attr.listSelector, TypedValue.TYPE_REFERENCE, SELECTOR, null, 0, STYLE);
        }
        @Override boolean meglerCanClassifyPlatformDefaults() { return platform; }
        @Override public Bag meglerBag(int id) { return bags.get(id); }
        @Override public DisplayMetrics getDisplayMetrics() { return metrics; }
        @Override public Configuration getConfiguration() { return configuration; }
        @Override public byte[] meglerFile(String path, int id) {
            if (xml == null) throw new Resources.NotFoundException(path);
            return xml;
        }
        @Override public boolean meglerValue(int id, TypedValue out, boolean resolve) {
            if (id != THUMB && id != TRACK && id != BUTTON && id != PROGRESS && id != BACKGROUND && id != SELECTOR) return false;
            out.type = TypedValue.TYPE_STRING;
            out.string = "res/drawable/test.xml";
            out.resourceId = id;
            return true;
        }
        @Override public Drawable loadDrawable(TypedValue value, int id, Theme theme) {
            return id == THUMB ? thumb : id == TRACK ? track : id == BUTTON ? button :
                    id == PROGRESS ? progress : id == BACKGROUND ? background : id == SELECTOR ? selector : null;
        }
    }

    private static final class FakeContext extends ContextWrapper {
        final FakeResources resources;
        final Resources.Theme theme;
        FakeContext(FakeResources resources) {
            super(null);
            this.resources = resources;
            theme = resources.newTheme();
            theme.applyStyle(THEME, true);
        }
        @Override public Resources getResources() { return resources; }
        @Override public Resources.Theme getTheme() { return theme; }
        @Override public Object getSystemService(String name) { return null; }
        @Override public String getPackageName() { return "test.package"; }
    }

    private static final class AppCheckBox extends CheckBox {
        AppCheckBox(FakeContext context) { super(context); }
    }
    private static final class AppSeekBar extends SeekBar {
        AppSeekBar(FakeContext context) { super(context); }
    }
    private static final class AppButton extends Button {
        AppButton(FakeContext context) { super(context); }
    }
    private static final class AppEditText extends EditText {
        AppEditText(FakeContext context) { super(context); }
    }
    private static final class AppSpinner extends Spinner {
        AppSpinner(FakeContext context) { super(context); }
    }
    private static final class AppImageButton extends ImageButton {
        AppImageButton(FakeContext context) { super(context); }
    }
    private static final class AppToggleButton extends ToggleButton {
        AppToggleButton(FakeContext context) { super(context); }
    }
    private static final class AppAutoComplete extends AutoCompleteTextView {
        AppAutoComplete(FakeContext context) { super(context); }
    }
    private static final class AppCheckedTextView extends CheckedTextView {
        AppCheckedTextView(FakeContext context, android.util.AttributeSet attrs) { super(context, attrs); }
    }
    private static final class AppListView extends ListView {
        AppListView(FakeContext context) { super(context); }
        void addRow(android.view.View row) {
            addViewInLayout(row, -1, new android.widget.AbsListView.LayoutParams(200, 40), true);
        }
    }

    private static final class RecordingCanvas extends Canvas {
        int circles, lines, color, lineColor;
        int rounds, rectangles;
        int nativeCalls, nativeKind, nativeFlags;
        boolean acceptsNative;
        String order = "";
        float lastLeft, lastTop, lastRight, lastBottom, circleX;
        @Override public boolean beginAuroraNativeFallback(int kind, float l, float t, float w, float h,
                                                           float value, float secondary, int flags, int color) {
            return kind == megler.Gfx.CONTROL_BUTTON
                    && drawAuroraNativeControl(kind, l, t, w, h, value, secondary, flags, color);
        }
        @Override public void endAuroraNativeFallback() {}
        @Override public boolean drawAuroraNativeControl(int kind, float l, float t, float w, float h,
                                                         float value, float secondary, int flags, int color) {
            order += "N";
            if (!acceptsNative) return false;
            nativeCalls++; nativeKind = kind; nativeFlags = flags;
            lastLeft = l; lastTop = t; lastRight = l + w; lastBottom = t + h;
            return true;
        }
        @Override public void drawCircle(float x, float y, float radius, Paint paint) {
            circles++; color = paint.getColor(); circleX = x;
        }
        @Override public void drawLine(float x1, float y1, float x2, float y2, Paint paint) { lines++; lineColor = paint.getColor(); }
        @Override public void drawRoundRect(float l, float t, float r, float b, float rx, float ry, Paint paint) {
            rounds++; lastRight = r; color = paint.getColor();
        }
        @Override public void drawRect(float l, float t, float r, float b, Paint paint) {
            rectangles++; lastLeft = l; lastTop = t; lastRight = r; lastBottom = b; color = paint.getColor();
        }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void drawListSelector(ListView list, TestDrawable selector, RecordingCanvas canvas, int[] state) throws Exception {
        selector.setState(state);
        Field bounds = AbsListView.class.getDeclaredField("mSelectorRect");
        bounds.setAccessible(true);
        ((android.graphics.Rect) bounds.get(list)).set(10, 20, 210, 60);
        Method draw = AbsListView.class.getDeclaredMethod("drawSelector", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(list, canvas);
    }

    private static void dispatchListSelector(ListView list, TestDrawable selector, RecordingCanvas canvas, int[] state)
            throws Exception {
        selector.setState(state);
        Field bounds = AbsListView.class.getDeclaredField("mSelectorRect");
        bounds.setAccessible(true);
        ((android.graphics.Rect) bounds.get(list)).set(10, 20, 210, 60);
        Method draw = AbsListView.class.getDeclaredMethod("dispatchDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(list, canvas);
    }

    private static void draw(Switch control, RecordingCanvas canvas) throws Exception {
        Method draw = Switch.class.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static void layout(Switch control) throws Exception {
        Field width = Switch.class.getDeclaredField("mSwitchWidth");
        Field height = Switch.class.getDeclaredField("mSwitchHeight");
        width.setAccessible(true); height.setAccessible(true);
        width.setInt(control, 48); height.setInt(control, 24);
        control.layout(0, 0, 48, 48);
    }

    private static void draw(CompoundButton control, RecordingCanvas canvas) throws Exception {
        Method draw = CompoundButton.class.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static void draw(ProgressBar control, RecordingCanvas canvas) throws Exception {
        Method draw = ProgressBar.class.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static void draw(SeekBar control, RecordingCanvas canvas) throws Exception {
        Method draw = AbsSeekBar.class.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static SeekBar seekBar(FakeResources resources) {
        SeekBar control = new SeekBar(new FakeContext(resources));
        control.layout(0, 0, 100, 40);
        control.setProgress(50);
        return control;
    }

    private static void drawBackground(android.view.View control, RecordingCanvas canvas) throws Exception {
        Method draw = android.view.View.class.getDeclaredMethod("drawBackground", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static Button button(FakeResources resources) {
        Button control = new Button(new FakeContext(resources));
        control.layout(0, 0, 100, 40);
        return control;
    }

    private static EditText editText(FakeResources resources) {
        EditText control = new EditText(new FakeContext(resources));
        control.layout(0, 0, 100, 40);
        return control;
    }

    private static Spinner spinner(FakeResources resources, int rightPadding) {
        Spinner control = new Spinner(new FakeContext(resources));
        control.setPadding(0, 0, rightPadding, 0);
        control.layout(0, 0, 100, 40);
        return control;
    }

    private static byte[] choiceXml(int attribute) throws Exception {
        return choiceXml(attribute, android.R.attr.checkMark);
    }

    private static byte[] choiceXml(int attribute, int drawableAttribute) throws Exception {
        return choiceXml(attribute, drawableAttribute, false);
    }

    private static byte[] choiceXml(int attribute, int drawableAttribute, boolean styleAttribute) throws Exception {
        byte[] tag = "CheckedTextView".getBytes("UTF-8");
        byte[] name = (styleAttribute ? "style" : drawableAttribute == android.R.attr.drawableStart ? "drawableStart" : "checkMark").getBytes("UTF-8");
        int first = tag.length + 3, second = name.length + 3;
        int poolSize = (36 + first + second + 3) & ~3;
        java.nio.ByteBuffer b = java.nio.ByteBuffer.allocate(8 + poolSize + 16 + 56 + 24)
                .order(java.nio.ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 3).putShort((short) 8).putInt(b.capacity());
        b.putShort((short) 1).putShort((short) 28).putInt(poolSize);
        b.putInt(2).putInt(0).putInt(0x100).putInt(36).putInt(0);
        b.putInt(0).putInt(first);
        b.put((byte) tag.length).put((byte) tag.length).put(tag).put((byte) 0);
        b.put((byte) name.length).put((byte) name.length).put(name).put((byte) 0);
        b.position(8 + poolSize);
        b.putShort((short) 0x180).putShort((short) 8).putInt(16).putInt(0).putInt(styleAttribute ? 0 : drawableAttribute);
        b.putShort((short) 0x102).putShort((short) 16).putInt(56).putInt(1).putInt(-1);
        b.putInt(-1).putInt(0).putShort((short) 20).putShort((short) 20).putShort((short) 1);
        b.putShort((short) 0).putShort((short) 0).putShort((short) (styleAttribute ? 1 : 0));
        b.putInt(-1).putInt(1).putInt(-1).putShort((short) 8).put((byte) 0).put((byte) TypedValue.TYPE_ATTRIBUTE).putInt(attribute);
        b.putShort((short) 0x103).putShort((short) 16).putInt(24).putInt(1).putInt(-1).putInt(-1).putInt(0);
        return b.array();
    }

    private static XmlBlock.Parser choiceAttributes(FakeResources resources, int layout, int attribute) throws Exception {
        boolean material = layout == megler.IR.layout.select_dialog_singlechoice_material
                || layout == megler.IR.layout.select_dialog_multichoice_material;
        boolean spinner = layout == android.R.layout.simple_spinner_dropdown_item;
        XmlBlock.Parser p = new XmlBlock(choiceXml(attribute, material ? android.R.attr.drawableStart : android.R.attr.checkMark, spinner), "test-choice.xml").newParser();
        p.mRes = resources;
        p.mMeglerResourceId = layout;
        check(p.next() == org.xmlpull.v1.XmlPullParser.START_TAG, "choice XML start tag");
        return p;
    }

    private static void drawChoice(CheckedTextView control, RecordingCanvas canvas) throws Exception {
        Method draw = CheckedTextView.class.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(control, canvas);
    }

    private static void spinnerChoiceStyle(FakeResources resources) {
        resources.bags.get(THEME).put(android.R.attr.spinnerDropDownItemStyle, TypedValue.TYPE_REFERENCE, STYLE, null, 0, THEME);
        resources.bags.get(STYLE).put(android.R.attr.checkMark, TypedValue.TYPE_ATTRIBUTE,
                android.R.attr.listChoiceIndicatorSingle, null, 0, STYLE);
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        int[] pressed = { android.R.attr.state_pressed, android.R.attr.state_enabled };
        FakeResources deferredResources = new FakeResources();
        ListView deferredList = new ListView(new FakeContext(deferredResources));
        RecordingCanvas deferredCanvas = new RecordingCanvas();
        dispatchListSelector(deferredList, deferredResources.selector, deferredCanvas, pressed);
        check(deferredResources.selector.draws == 0 && deferredCanvas.nativeCalls == 0,
                "unavailable native selector does not draw the Android selector");
        deferredCanvas.acceptsNative = true;
        dispatchListSelector(deferredList, deferredResources.selector, deferredCanvas, pressed);
        check(deferredResources.selector.draws == 0 && deferredCanvas.nativeCalls == 1 &&
                deferredCanvas.nativeKind == megler.Gfx.CONTROL_BACKGROUND,
                "available native selector replaces the Android selector");
        FakeResources orderResources = new FakeResources();
        FakeContext orderContext = new FakeContext(orderResources);
        AppListView orderList = new AppListView(orderContext);
        orderList.layout(0, 0, 220, 100);
        android.view.View row = new android.view.View(orderContext) {
            @Override public void draw(Canvas c) { ((RecordingCanvas) c).order += "R"; }
        };
        row.layout(0, 0, 200, 40);
        orderList.addRow(row);
        RecordingCanvas orderCanvas = new RecordingCanvas();
        orderCanvas.acceptsNative = true;
        dispatchListSelector(orderList, orderResources.selector, orderCanvas, pressed);
        check("RN".equals(orderCanvas.order), "native selector is above opaque row content");
        orderList.setSelector(orderResources.selector);
        orderCanvas.order = "";
        dispatchListSelector(orderList, orderResources.selector, orderCanvas, pressed);
        check("SR".equals(orderCanvas.order), "custom selector keeps original Android drawing order");
        FakeResources listResources = new FakeResources();
        ListView list = new ListView(new FakeContext(listResources));
        RecordingCanvas listCanvas = new RecordingCanvas();
        listCanvas.acceptsNative = true;
        drawListSelector(list, listResources.selector, listCanvas, pressed);
        check(listCanvas.nativeCalls == 1 && listCanvas.nativeKind == megler.Gfx.CONTROL_BACKGROUND
                && listCanvas.lastLeft == 10 && listCanvas.lastTop == 20
                && listCanvas.lastRight == 210 && listCanvas.lastBottom == 60
                && listResources.selector.draws == 0, "platform list selector uses native highlight within row");
        drawListSelector(list, listResources.selector, listCanvas,
                new int[] { android.R.attr.state_enabled, android.R.attr.state_selected });
        check(listCanvas.nativeCalls == 2, "selected list item uses native highlight");
        drawListSelector(list, listResources.selector, listCanvas,
                new int[] { android.R.attr.state_enabled, android.R.attr.state_focused });
        check(listCanvas.nativeCalls == 3, "focused list item uses native highlight");
        drawListSelector(list, listResources.selector, listCanvas, new int[] { android.R.attr.state_enabled });
        check(listResources.selector.draws == 0, "inactive platform selector remains hidden");
        list.setEnabled(false);
        drawListSelector(list, listResources.selector, listCanvas, pressed);
        check(listResources.selector.draws == 0, "disabled platform selector remains hidden");

        FakeResources explicitListResources = new FakeResources();
        explicitListResources.bags.get(STYLE).put(android.R.attr.listSelector, TypedValue.TYPE_REFERENCE,
                SELECTOR, null, 0, 0x7f030001);
        ListView explicitList = new ListView(new FakeContext(explicitListResources));
        drawListSelector(explicitList, explicitListResources.selector, new RecordingCanvas(), pressed);
        check(explicitListResources.selector.draws == 1, "app selector style is preserved");

        FakeResources unverifiedListResources = new FakeResources();
        unverifiedListResources.platform = false;
        ListView unverifiedList = new ListView(new FakeContext(unverifiedListResources));
        drawListSelector(unverifiedList, unverifiedListResources.selector, new RecordingCanvas(), pressed);
        check(unverifiedListResources.selector.draws == 1, "unverified resource source is preserved");

        FakeResources tintedListResources = new FakeResources();
        ListView tintedList = new ListView(new FakeContext(tintedListResources));
        tintedListResources.selector.setTint(0xffabcdef);
        drawListSelector(tintedList, tintedListResources.selector, new RecordingCanvas(), pressed);
        check(tintedListResources.selector.draws == 1, "tinted selector is preserved");

        FakeResources subclassListResources = new FakeResources();
        ListView subclassList = new AppListView(new FakeContext(subclassListResources));
        RecordingCanvas subclassListCanvas = new RecordingCanvas();
        subclassListCanvas.acceptsNative = true;
        drawListSelector(subclassList, subclassListResources.selector, subclassListCanvas, pressed);
        check(subclassListResources.selector.draws == 0
                && subclassListCanvas.nativeKind == megler.Gfx.CONTROL_BACKGROUND,
                "list subclass with platform selector uses native highlight");
        subclassListResources.selector.setTint(0xffabcdef);
        drawListSelector(subclassList, subclassListResources.selector, subclassListCanvas, pressed);
        check(subclassListResources.selector.draws == 1, "tinted list subclass selector is preserved");

        FakeResources accessedListResources = new FakeResources();
        ListView accessedList = new ListView(new FakeContext(accessedListResources));
        check(accessedList.getSelector() == accessedListResources.selector, "original selector remains accessible");
        drawListSelector(accessedList, accessedListResources.selector, new RecordingCanvas(), pressed);
        check(accessedListResources.selector.draws == 1, "access to selector preserves possible mutations");

        FakeResources replacedListResources = new FakeResources();
        ListView replacedList = new ListView(new FakeContext(replacedListResources));
        TestDrawable listReplacement = new TestDrawable();
        replacedList.setSelector(listReplacement);
        drawListSelector(replacedList, listReplacement, new RecordingCanvas(), pressed);
        check(listReplacement.draws == 1, "replacement selector is preserved");

        FakeResources sourceResources = new FakeResources();
        sourceResources.xml = choiceXml(android.R.attr.listChoiceIndicatorSingle);
        Field platformXml = Class.forName("megler.Native").getDeclaredField("testPlatformXml");
        if (args.length != 0) {
            try (java.util.zip.ZipFile apk = new java.util.zip.ZipFile(args[0])) {
                java.io.ByteArrayOutputStream tableBytes = new java.io.ByteArrayOutputStream();
                try (java.io.InputStream in = apk.getInputStream(apk.getEntry("resources.arsc"))) {
                    byte[] buffer = new byte[8192];
                    for (int n; (n = in.read(buffer)) != -1;) tableBytes.write(buffer, 0, n);
                }
                ResTable table = new ResTable(tableBytes.toByteArray());
                ResTable.Config config = new ResTable.Config("en", "US", 400, 800, 320, false, 28);
                int listStyleId = table.identifier("android", "style", "Widget.Material.ListView");
                ResTable.Entry listStyle = table.find(listStyleId, config);
                check(listStyle != null, "actual platform list style exists");
                boolean listSelectorMatches = false;
                TypedValue listValue = new TypedValue();
                for (int i = 0; i < table.bagCount(listStyle); i++) {
                    if (table.bagItem(listStyle, i, listValue) == android.R.attr.listSelector)
                        listSelectorMatches = listValue.type == TypedValue.TYPE_ATTRIBUTE
                                && listValue.data == android.R.attr.listChoiceBackgroundIndicator;
                }
                check(listSelectorMatches, "actual platform list style names the choice background");
                ResTable.Entry spinnerStyle = table.find(android.R.style.Widget_DropDownItem_Spinner, config);
                check(spinnerStyle != null, "actual platform spinner style exists");
                boolean spinnerStyleMatches = false;
                TypedValue spinnerValue = new TypedValue();
                for (int i = 0; i < table.bagCount(spinnerStyle); i++) {
                    if (table.bagItem(spinnerStyle, i, spinnerValue) == android.R.attr.checkMark)
                        spinnerStyleMatches = spinnerValue.type == TypedValue.TYPE_ATTRIBUTE
                                && spinnerValue.data == android.R.attr.listChoiceIndicatorSingle;
                }
                check(spinnerStyleMatches, "actual platform spinner style names the single choice indicator");
                String[] paths = { "res/layout/select_dialog_singlechoice_material.xml", "res/layout/select_dialog_multichoice_material.xml",
                        "res/layout/select_dialog_singlechoice.xml", "res/layout/select_dialog_multichoice.xml",
                        "res/layout/select_dialog_singlechoice_holo.xml", "res/layout/select_dialog_multichoice_holo.xml",
                        "res/layout/simple_list_item_checked.xml", "res/layout/simple_spinner_dropdown_item.xml" };
                int[] ids = { megler.IR.layout.select_dialog_singlechoice_material, megler.IR.layout.select_dialog_multichoice_material,
                        android.R.layout.select_dialog_singlechoice, android.R.layout.select_dialog_multichoice,
                        megler.IR.layout.select_dialog_singlechoice_holo, megler.IR.layout.select_dialog_multichoice_holo,
                        android.R.layout.simple_list_item_checked, android.R.layout.simple_spinner_dropdown_item };
                for (int i = 0; i < paths.length; i++) {
                    java.io.ByteArrayOutputStream data = new java.io.ByteArrayOutputStream();
                    try (java.io.InputStream in = apk.getInputStream(apk.getEntry(paths[i]))) {
                        byte[] buffer = new byte[4096];
                        for (int n; (n = in.read(buffer)) != -1;) data.write(buffer, 0, n);
                    }
                    platformXml.set(null, data.toByteArray());
                    XmlBlock.Parser parser = (XmlBlock.Parser) sourceResources.meglerXml(paths[i], ids[i]);
                    check(parser.next() == org.xmlpull.v1.XmlPullParser.START_TAG, "actual material XML start tag");
                    if (i == 7) spinnerChoiceStyle(sourceResources);
                    FakeContext context = new FakeContext(sourceResources);
                    int drawableAttr = i < 2 ? android.R.attr.drawableStart : android.R.attr.checkMark;
                    TypedArray values = context.obtainStyledAttributes(parser, new int[] { drawableAttr },
                            android.R.attr.checkedTextViewStyle, 0);
                    check(context.getTheme().meglerPlatformChoiceIndicator(parser, values, 0, drawableAttr) == (i == 7 ? 6 : i == 6 ? 5 : 3 + i % 2),
                            "actual choice XML is recognized: " + paths[i]);
                    values.recycle();
                }
            }
        }
        platformXml.set(null, sourceResources.xml);
        XmlBlock.Parser systemXml = (XmlBlock.Parser) sourceResources.meglerXml(
                "res/layout/simple_list_item_single_choice.xml", android.R.layout.simple_list_item_single_choice);
        check(systemXml.mMeglerResourceId == android.R.layout.simple_list_item_single_choice
                && systemXml.mRes == sourceResources, "system APK origin is retained");
        XmlBlock.Parser secondXml = (XmlBlock.Parser) sourceResources.meglerXml(
                "res/layout/simple_list_item_single_choice.xml", android.R.layout.simple_list_item_single_choice);
        check(systemXml.next() == org.xmlpull.v1.XmlPullParser.START_TAG
                && secondXml.getEventType() == org.xmlpull.v1.XmlPullParser.START_DOCUMENT
                && secondXml.next() == org.xmlpull.v1.XmlPullParser.START_TAG
                && systemXml.getName() == secondXml.getName(), "parsers share decoded names but not cursors");
        systemXml.close();
        check(secondXml.next() == org.xmlpull.v1.XmlPullParser.END_TAG, "closing a sibling leaves the cursor usable");
        FakeResources customXml = new FakeResources();
        customXml.platform = false;
        for (int indicator : new int[] { android.R.attr.listChoiceIndicatorMultiple, android.R.attr.listChoiceIndicatorSingle }) {
            customXml.xml = choiceXml(indicator);
            XmlBlock.Parser custom = (XmlBlock.Parser) customXml.meglerXml(
                    "res/layout/simple_list_item_single_choice.xml", android.R.layout.simple_list_item_single_choice);
            check(custom.next() == org.xmlpull.v1.XmlPullParser.START_TAG && custom.getAttributeData(0) == indicator
                    && custom.mMeglerResourceId == 0, "custom XML reader takes precedence over cached APK bytes");
            custom.close();
        }
        platformXml.set(null, null);
        sourceResources.flushLayoutCache();
        XmlBlock.Parser fallbackXml = (XmlBlock.Parser) sourceResources.meglerXml(
                "res/layout/simple_list_item_single_choice.xml", android.R.layout.simple_list_item_single_choice);
        check(fallbackXml.mMeglerResourceId == 0, "unproven XML fallback is not marked as system APK");
        Field choiceLogged = CheckedTextView.class.getDeclaredField("sAuroraChoiceLogged");
        choiceLogged.setAccessible(true);
        choiceLogged.setBoolean(null, true);
        Field dialogChoiceLogged = CheckedTextView.class.getDeclaredField("sAuroraDialogChoiceLogged");
        dialogChoiceLogged.setAccessible(true);
        dialogChoiceLogged.setBoolean(null, true);
        Field checkedItemLogged = CheckedTextView.class.getDeclaredField("sAuroraCheckedItemLogged");
        checkedItemLogged.setAccessible(true);
        checkedItemLogged.setBoolean(null, true);
        Field spinnerItemLogged = CheckedTextView.class.getDeclaredField("sAuroraSpinnerItemLogged");
        spinnerItemLogged.setAccessible(true);
        spinnerItemLogged.setBoolean(null, true);
        FakeResources spinnerItemResources = new FakeResources();
        spinnerChoiceStyle(spinnerItemResources);
        CheckedTextView spinnerItem = new CheckedTextView(new FakeContext(spinnerItemResources),
                choiceAttributes(spinnerItemResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        spinnerItem.layout(0, 0, 24, 40);
        spinnerItem.setPadding(24, 0, 0, 0);
        RecordingCanvas spinnerItemCanvas = new RecordingCanvas();
        drawChoice(spinnerItem, spinnerItemCanvas);
        check(spinnerItemCanvas.circles == 1 && spinnerItemResources.button.draws == 0,
                "platform spinner item draws unchecked radio");
        spinnerItem.setChecked(true);
        drawChoice(spinnerItem, spinnerItemCanvas);
        check(spinnerItemCanvas.circles == 3 && spinnerItem.isChecked(), "spinner item remains checked");
        spinnerItem.layout(0, 0, 100, 24);
        spinnerItem.setPadding(100, 0, 0, 0);
        drawChoice(spinnerItem, spinnerItemCanvas);
        check(spinnerItemResources.button.getBounds().left == 76 && spinnerItemResources.button.getBounds().right == 100,
                "spinner item retains landscape indicator bounds");
        spinnerItem.getCheckMarkDrawable();
        drawChoice(spinnerItem, spinnerItemCanvas);
        check(spinnerItemResources.button.draws == 1, "exposed spinner item indicator stays original");

        FakeResources appSpinnerStyleResources = new FakeResources();
        spinnerChoiceStyle(appSpinnerStyleResources);
        appSpinnerStyleResources.bags.get(THEME).put(android.R.attr.spinnerDropDownItemStyle,
                TypedValue.TYPE_REFERENCE, STYLE, null, 0, 0x7f030001);
        CheckedTextView appSpinnerStyle = new CheckedTextView(new FakeContext(appSpinnerStyleResources),
                choiceAttributes(appSpinnerStyleResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        appSpinnerStyle.layout(0, 0, 24, 40);
        appSpinnerStyle.setPadding(24, 0, 0, 0);
        drawChoice(appSpinnerStyle, new RecordingCanvas());
        check(appSpinnerStyleResources.button.draws == 1, "app spinner theme preserves original indicator");

        FakeResources appSpinnerMarkResources = new FakeResources();
        spinnerChoiceStyle(appSpinnerMarkResources);
        appSpinnerMarkResources.bags.get(STYLE).put(android.R.attr.checkMark, TypedValue.TYPE_ATTRIBUTE,
                android.R.attr.listChoiceIndicatorSingle, null, 0, 0x7f030001);
        CheckedTextView appSpinnerMark = new CheckedTextView(new FakeContext(appSpinnerMarkResources),
                choiceAttributes(appSpinnerMarkResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        appSpinnerMark.layout(0, 0, 24, 40);
        appSpinnerMark.setPadding(24, 0, 0, 0);
        drawChoice(appSpinnerMark, new RecordingCanvas());
        check(appSpinnerMarkResources.button.draws == 1, "app spinner style indicator stays original");

        FakeResources directSpinnerMarkResources = new FakeResources();
        spinnerChoiceStyle(directSpinnerMarkResources);
        directSpinnerMarkResources.bags.get(STYLE).put(android.R.attr.checkMark, TypedValue.TYPE_REFERENCE,
                BUTTON, null, 0, STYLE);
        CheckedTextView directSpinnerMark = new CheckedTextView(new FakeContext(directSpinnerMarkResources),
                choiceAttributes(directSpinnerMarkResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        directSpinnerMark.layout(0, 0, 24, 40);
        directSpinnerMark.setPadding(24, 0, 0, 0);
        drawChoice(directSpinnerMark, new RecordingCanvas());
        check(directSpinnerMarkResources.button.draws == 1, "spinner indicator without proven theme attribute stays original");

        FakeResources tintSpinnerResources = new FakeResources();
        spinnerChoiceStyle(tintSpinnerResources);
        CheckedTextView tintedSpinnerItem = new CheckedTextView(new FakeContext(tintSpinnerResources),
                choiceAttributes(tintSpinnerResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        tintedSpinnerItem.setCheckMarkTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        tintedSpinnerItem.layout(0, 0, 24, 40);
        tintedSpinnerItem.setPadding(24, 0, 0, 0);
        drawChoice(tintedSpinnerItem, new RecordingCanvas());
        check(tintSpinnerResources.button.draws == 1, "tinted spinner list indicator stays original");

        FakeResources replacedSpinnerItemResources = new FakeResources();
        spinnerChoiceStyle(replacedSpinnerItemResources);
        CheckedTextView replacedSpinnerItem = new CheckedTextView(new FakeContext(replacedSpinnerItemResources),
                choiceAttributes(replacedSpinnerItemResources, android.R.layout.simple_spinner_dropdown_item, android.R.attr.spinnerDropDownItemStyle));
        TestDrawable replacementSpinnerItem = new TestDrawable();
        replacedSpinnerItem.setCheckMarkDrawable(replacementSpinnerItem);
        replacedSpinnerItem.layout(0, 0, 24, 40);
        replacedSpinnerItem.setPadding(24, 0, 0, 0);
        drawChoice(replacedSpinnerItem, new RecordingCanvas());
        check(replacementSpinnerItem.draws == 1, "replacement spinner list indicator stays original");
        FakeResources checkedResources = new FakeResources();
        CheckedTextView checkedItem = new CheckedTextView(new FakeContext(checkedResources),
                choiceAttributes(checkedResources, android.R.layout.simple_list_item_checked, android.R.attr.textCheckMark));
        checkedItem.layout(0, 0, 24, 40);
        checkedItem.setPadding(24, 0, 0, 0);
        RecordingCanvas checkedCanvas = new RecordingCanvas();
        drawChoice(checkedItem, checkedCanvas);
        check(checkedCanvas.lines == 2 && checkedCanvas.circles == 0 && checkedCanvas.lineColor == 0x59000000
                && checkedResources.button.draws == 0, "unchecked list item draws a dimmed mark");
        checkedItem.setChecked(true);
        drawChoice(checkedItem, checkedCanvas);
        check(checkedCanvas.lines == 4 && checkedCanvas.lineColor == 0xff126789 && checkedItem.isChecked(),
                "checked list item draws an accent mark");
        checkedItem.setEnabled(false);
        drawChoice(checkedItem, checkedCanvas);
        check(checkedCanvas.lineColor == 0x66126789, "disabled checked list mark is dimmed");
        checkedItem.layout(0, 0, 100, 24);
        checkedItem.setPadding(100, 0, 0, 0);
        drawChoice(checkedItem, checkedCanvas);
        check(checkedResources.button.getBounds().left == 76 && checkedResources.button.getBounds().right == 100,
                "checked list mark preserves landscape indicator bounds");
        checkedItem.getCheckMarkDrawable();
        drawChoice(checkedItem, checkedCanvas);
        check(checkedResources.button.draws == 1, "exposed checked list drawable stays original");

        FakeResources appMarkResources = new FakeResources();
        appMarkResources.bags.get(THEME).put(android.R.attr.textCheckMark,
                TypedValue.TYPE_REFERENCE, BUTTON, null, 0, 0x7f030001);
        CheckedTextView appMark = new CheckedTextView(new FakeContext(appMarkResources),
                choiceAttributes(appMarkResources, android.R.layout.simple_list_item_checked, android.R.attr.textCheckMark));
        appMark.layout(0, 0, 24, 40);
        appMark.setPadding(24, 0, 0, 0);
        drawChoice(appMark, new RecordingCanvas());
        check(appMarkResources.button.draws == 1, "app theme checked list indicator stays original");

        FakeResources tintedMarkResources = new FakeResources();
        tintedMarkResources.bags.get(STYLE).put(android.R.attr.checkMarkTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        CheckedTextView tintedMark = new CheckedTextView(new FakeContext(tintedMarkResources),
                choiceAttributes(tintedMarkResources, android.R.layout.simple_list_item_checked, android.R.attr.textCheckMark));
        tintedMark.layout(0, 0, 24, 40);
        tintedMark.setPadding(24, 0, 0, 0);
        drawChoice(tintedMark, new RecordingCanvas());
        check(tintedMarkResources.button.draws == 1, "tinted checked list indicator stays original");

        FakeResources replacedMarkResources = new FakeResources();
        CheckedTextView replacedMarkItem = new CheckedTextView(new FakeContext(replacedMarkResources),
                choiceAttributes(replacedMarkResources, android.R.layout.simple_list_item_checked, android.R.attr.textCheckMark));
        TestDrawable replacementMark = new TestDrawable();
        replacedMarkItem.setCheckMarkDrawable(replacementMark);
        replacedMarkItem.layout(0, 0, 24, 40);
        replacedMarkItem.setPadding(24, 0, 0, 0);
        drawChoice(replacedMarkItem, new RecordingCanvas());
        check(replacementMark.draws == 1, "replacement checked list indicator stays original");
        FakeResources holoResources = new FakeResources();
        CheckedTextView holoChoice = new CheckedTextView(new FakeContext(holoResources),
                choiceAttributes(holoResources, megler.IR.layout.select_dialog_singlechoice_holo, android.R.attr.listChoiceIndicatorSingle));
        holoChoice.layout(0, 0, 24, 40);
        holoChoice.setPadding(24, 0, 0, 0);
        RecordingCanvas holoCanvas = new RecordingCanvas();
        drawChoice(holoChoice, holoCanvas);
        check(holoCanvas.circles == 1 && holoResources.button.draws == 0, "holo dialog single choice draws radio");
        FakeResources classicResources = new FakeResources();
        CheckedTextView classicChoice = new CheckedTextView(new FakeContext(classicResources),
                choiceAttributes(classicResources, android.R.layout.select_dialog_multichoice, android.R.attr.listChoiceIndicatorMultiple));
        classicChoice.layout(0, 0, 24, 40);
        classicChoice.setPadding(24, 0, 0, 0);
        classicChoice.setChecked(true);
        RecordingCanvas classicCanvas = new RecordingCanvas();
        drawChoice(classicChoice, classicCanvas);
        check(classicCanvas.lines == 2 && classicResources.button.draws == 0, "classic dialog multiple choice draws check mark");
        FakeResources dialogSingleResources = new FakeResources();
        CheckedTextView dialogSingle = new CheckedTextView(new FakeContext(dialogSingleResources),
                choiceAttributes(dialogSingleResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorSingle));
        dialogSingle.layout(0, 0, 100, 40);
        dialogSingle.setPadding(76, 0, 0, 0);
        RecordingCanvas dialogCanvas = new RecordingCanvas();
        drawChoice(dialogSingle, dialogCanvas);
        check(dialogCanvas.circles == 1 && dialogSingleResources.button.draws == 0,
                "material single choice draws radio in compound drawable bounds");
        dialogSingle.setChecked(true);
        drawChoice(dialogSingle, dialogCanvas);
        check(dialogCanvas.circles == 3 && dialogSingle.isChecked(), "material single choice remains checked");
        check(dialogSingle.getCompoundPaddingLeft() == 100, "material choice preserves compound padding");
        dialogSingle.layout(0, 0, 200, 24);
        dialogSingle.setPadding(176, 0, 0, 0);
        drawChoice(dialogSingle, dialogCanvas);
        check(dialogCanvas.circles == 5 && dialogSingle.getCompoundPaddingLeft() == 200,
                "material choice preserves indicator bounds in landscape");
        check(dialogSingle.getCompoundDrawables()[0] == dialogSingleResources.button,
                "material choice exposes original compound drawable");
        drawChoice(dialogSingle, dialogCanvas);
        check(dialogSingleResources.button.draws == 1, "exposed material indicator stays original");

        FakeResources dialogMultipleResources = new FakeResources();
        CheckedTextView dialogMultiple = new CheckedTextView(new FakeContext(dialogMultipleResources),
                choiceAttributes(dialogMultipleResources, megler.IR.layout.select_dialog_multichoice_material, android.R.attr.listChoiceIndicatorMultiple));
        dialogMultiple.layout(0, 0, 100, 40);
        dialogMultiple.setPadding(76, 0, 0, 0);
        dialogMultiple.setChecked(true);
        dialogMultiple.setEnabled(false);
        RecordingCanvas dialogMultipleCanvas = new RecordingCanvas();
        drawChoice(dialogMultiple, dialogMultipleCanvas);
        check(dialogMultipleCanvas.lines == 2 && (dialogMultipleCanvas.color >>> 24) == 102
                && dialogMultipleResources.button.draws == 0, "disabled material multiple choice remains checked and dimmed");
        dialogMultiple.setCompoundDrawableTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawChoice(dialogMultiple, dialogMultipleCanvas);
        check(dialogMultipleResources.button.draws == 1, "material compound tint preserves original indicator");

        FakeResources tintedDialogResources = new FakeResources();
        tintedDialogResources.bags.get(STYLE).put(android.R.attr.drawableTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        CheckedTextView tintedDialog = new CheckedTextView(new FakeContext(tintedDialogResources),
                choiceAttributes(tintedDialogResources, megler.IR.layout.select_dialog_multichoice_material, android.R.attr.listChoiceIndicatorMultiple));
        tintedDialog.layout(0, 0, 100, 40);
        tintedDialog.setPadding(76, 0, 0, 0);
        drawChoice(tintedDialog, new RecordingCanvas());
        check(tintedDialogResources.button.draws == 1, "material style tint keeps original indicator");

        FakeResources wrongDialogResources = new FakeResources();
        CheckedTextView wrongDialog = new CheckedTextView(new FakeContext(wrongDialogResources),
                choiceAttributes(wrongDialogResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorMultiple));
        wrongDialog.layout(0, 0, 100, 40);
        wrongDialog.setPadding(76, 0, 0, 0);
        drawChoice(wrongDialog, new RecordingCanvas());
        check(wrongDialogResources.button.draws == 1, "mismatched material indicator stays original");

        FakeResources subclassDialogResources = new FakeResources();
        AppCheckedTextView subclassDialog = new AppCheckedTextView(new FakeContext(subclassDialogResources),
                choiceAttributes(subclassDialogResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorSingle));
        subclassDialog.layout(0, 0, 100, 40);
        subclassDialog.setPadding(76, 0, 0, 0);
        drawChoice(subclassDialog, new RecordingCanvas());
        check(subclassDialogResources.button.draws == 1, "material choice subclass keeps original indicator");

        FakeResources zeroBoundsResources = new FakeResources();
        CheckedTextView zeroBounds = new CheckedTextView(new FakeContext(zeroBoundsResources),
                choiceAttributes(zeroBoundsResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorSingle));
        zeroBounds.layout(0, 0, 100, 40);
        zeroBounds.setPadding(100, 0, 0, 0);
        zeroBoundsResources.button.setBounds(0, 0, 0, 0);
        drawChoice(zeroBounds, new RecordingCanvas());
        check(zeroBoundsResources.button.draws == 1, "empty material indicator bounds fall back to original");

        FakeResources customDialogResources = new FakeResources();
        customDialogResources.bags.get(THEME).put(android.R.attr.listChoiceIndicatorSingle,
                TypedValue.TYPE_REFERENCE, BUTTON, null, 0, 0x7f030001);
        CheckedTextView customDialog = new CheckedTextView(new FakeContext(customDialogResources),
                choiceAttributes(customDialogResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorSingle));
        customDialog.layout(0, 0, 100, 40);
        customDialog.setPadding(76, 0, 0, 0);
        drawChoice(customDialog, new RecordingCanvas());
        check(customDialogResources.button.draws == 1, "app theme material indicator stays original");

        FakeResources replacedDialogResources = new FakeResources();
        CheckedTextView replacedDialog = new CheckedTextView(new FakeContext(replacedDialogResources),
                choiceAttributes(replacedDialogResources, megler.IR.layout.select_dialog_singlechoice_material, android.R.attr.listChoiceIndicatorSingle));
        TestDrawable dialogReplacement = new TestDrawable();
        replacedDialog.setCompoundDrawablesWithIntrinsicBounds(dialogReplacement, null, null, null);
        replacedDialog.layout(0, 0, 100, 40);
        replacedDialog.setPadding(76, 0, 0, 0);
        drawChoice(replacedDialog, new RecordingCanvas());
        check(dialogReplacement.draws == 1, "replacement material indicator stays original");

        FakeResources singleResources = new FakeResources();
        CheckedTextView single = new CheckedTextView(new FakeContext(singleResources),
                choiceAttributes(singleResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        single.layout(0, 0, 24, 40);
        single.setPadding(24, 0, 0, 0);
        RecordingCanvas singleCanvas = new RecordingCanvas();
        drawChoice(single, singleCanvas);
        check(singleCanvas.circles == 1 && singleCanvas.circleX == 12 && singleResources.button.draws == 0,
                "platform single choice uses radio in existing bounds");
        single.setChecked(true);
        drawChoice(single, singleCanvas);
        check(singleCanvas.circles > 1 && single.isChecked(), "single choice remains checked");
        single.layout(0, 0, 100, 24);
        single.setPadding(100, 0, 0, 0);
        drawChoice(single, singleCanvas);
        check(singleCanvas.circleX == 88, "landscape choice stays in indicator bounds");
        single.getCheckMarkDrawable();
        drawChoice(single, singleCanvas);
        check(singleResources.button.draws == 1, "exposed choice indicator stays original");

        FakeResources multipleResources = new FakeResources();
        CheckedTextView multiple = new CheckedTextView(new FakeContext(multipleResources),
                choiceAttributes(multipleResources, android.R.layout.simple_list_item_multiple_choice, android.R.attr.listChoiceIndicatorMultiple));
        multiple.layout(0, 0, 24, 40);
        multiple.setPadding(24, 0, 0, 0);
        multiple.setChecked(true);
        RecordingCanvas multipleCanvas = new RecordingCanvas();
        drawChoice(multiple, multipleCanvas);
        check(multipleCanvas.lines == 2 && multipleResources.button.draws == 0,
                "platform multiple choice uses check mark");
        multiple.setEnabled(false);
        drawChoice(multiple, multipleCanvas);
        check((multipleCanvas.color >>> 24) == 102 && multiple.isChecked(),
                "disabled multiple choice remains checked and dimmed");
        multiple.setCheckMarkTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawChoice(multiple, multipleCanvas);
        check(multipleResources.button.draws == 1, "choice tint mode keeps original indicator");

        FakeResources replacedChoiceResources = new FakeResources();
        CheckedTextView replacedChoice = new CheckedTextView(new FakeContext(replacedChoiceResources),
                choiceAttributes(replacedChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        TestDrawable replacedMark = new TestDrawable();
        replacedChoice.setCheckMarkDrawable(replacedMark);
        replacedChoice.layout(0, 0, 24, 40);
        replacedChoice.setPadding(24, 0, 0, 0);
        drawChoice(replacedChoice, new RecordingCanvas());
        check(replacedMark.draws == 1, "replacement choice indicator stays original");

        FakeResources appChoiceResources = new FakeResources();
        CheckedTextView appChoice = new CheckedTextView(new FakeContext(appChoiceResources),
                choiceAttributes(appChoiceResources, 0x7f090001, android.R.attr.listChoiceIndicatorSingle));
        appChoice.layout(0, 0, 24, 40);
        appChoice.setPadding(24, 0, 0, 0);
        drawChoice(appChoice, new RecordingCanvas());
        check(appChoiceResources.button.draws == 1, "app layout keeps original indicator");
        FakeResources wrongChoiceResources = new FakeResources();
        CheckedTextView wrongChoice = new CheckedTextView(new FakeContext(wrongChoiceResources),
                choiceAttributes(wrongChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorMultiple));
        wrongChoice.layout(0, 0, 24, 40);
        wrongChoice.setPadding(24, 0, 0, 0);
        drawChoice(wrongChoice, new RecordingCanvas());
        check(wrongChoiceResources.button.draws == 1, "mismatched choice attribute stays original");
        FakeResources unknownChoiceResources = new FakeResources();
        unknownChoiceResources.platform = false;
        CheckedTextView unknownChoice = new CheckedTextView(new FakeContext(unknownChoiceResources),
                choiceAttributes(unknownChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        unknownChoice.layout(0, 0, 24, 40);
        unknownChoice.setPadding(24, 0, 0, 0);
        drawChoice(unknownChoice, new RecordingCanvas());
        check(unknownChoiceResources.button.draws == 1, "unproven choice resources stay original");
        FakeResources tintedChoiceResources = new FakeResources();
        tintedChoiceResources.bags.get(STYLE).put(android.R.attr.checkMarkTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        CheckedTextView tintedChoice = new CheckedTextView(new FakeContext(tintedChoiceResources),
                choiceAttributes(tintedChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        tintedChoice.layout(0, 0, 24, 40);
        tintedChoice.setPadding(24, 0, 0, 0);
        drawChoice(tintedChoice, new RecordingCanvas());
        check(tintedChoiceResources.button.draws == 1, "choice style tint keeps original indicator");
        FakeResources appThemeChoiceResources = new FakeResources();
        appThemeChoiceResources.bags.get(THEME).put(android.R.attr.listChoiceIndicatorSingle,
                TypedValue.TYPE_REFERENCE, BUTTON, null, 0, 0x7f030001);
        CheckedTextView appThemeChoice = new CheckedTextView(new FakeContext(appThemeChoiceResources),
                choiceAttributes(appThemeChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        appThemeChoice.layout(0, 0, 24, 40);
        appThemeChoice.setPadding(24, 0, 0, 0);
        drawChoice(appThemeChoice, new RecordingCanvas());
        check(appThemeChoiceResources.button.draws == 1, "app theme choice indicator stays original");
        FakeResources subclassChoiceResources = new FakeResources();
        AppCheckedTextView subclassChoice = new AppCheckedTextView(new FakeContext(subclassChoiceResources),
                choiceAttributes(subclassChoiceResources, android.R.layout.simple_list_item_single_choice, android.R.attr.listChoiceIndicatorSingle));
        subclassChoice.layout(0, 0, 24, 40);
        subclassChoice.setPadding(24, 0, 0, 0);
        RecordingCanvas subclassChoiceCanvas = new RecordingCanvas();
        drawChoice(subclassChoice, subclassChoiceCanvas);
        check(subclassChoiceResources.button.draws == 0 && subclassChoiceCanvas.lines == 2,
                "choice subclass uses temporary override");

        FakeResources explicitStyleResources = new FakeResources();
        int emptyStyle = 0x7f030001;
        Resources.Bag emptyStyleBag = new Resources.Bag();
        emptyStyleBag.put(android.R.attr.background, TypedValue.TYPE_NULL, 0, null, 0, emptyStyle);
        explicitStyleResources.bags.put(emptyStyle, emptyStyleBag);
        android.util.AttributeSet explicitStyle = (android.util.AttributeSet) java.lang.reflect.Proxy.newProxyInstance(
                android.util.AttributeSet.class.getClassLoader(), new Class<?>[] { android.util.AttributeSet.class },
                (proxy, method, values) -> {
                    if ("getStyleAttribute".equals(method.getName())) return emptyStyle;
                    if (method.getReturnType() == int.class) return 0;
                    if (method.getReturnType() == boolean.class) return false;
                    if (method.getReturnType() == float.class) return 0f;
                    return null;
                });
        Button explicitStyleButton = new Button(new FakeContext(explicitStyleResources), explicitStyle);
        explicitStyleButton.layout(0, 0, 100, 40);
        RecordingCanvas explicitStyleCanvas = new RecordingCanvas();
        drawBackground(explicitStyleButton, explicitStyleCanvas);
        check(explicitStyleResources.background.draws == 0 && explicitStyleCanvas.rectangles == 0,
                "button explicit style without background uses Aurora drawing");

        Field autoLogged = EditText.class.getDeclaredField("sAuroraAutocompleteLogged");
        autoLogged.setAccessible(true);
        autoLogged.setBoolean(null, true);
        FakeResources autoResources = new FakeResources();
        AutoCompleteTextView auto = new AutoCompleteTextView(new FakeContext(autoResources));
        auto.layout(0, 0, 100, 40);
        auto.setText("Hello", false);
        auto.setSelection(2);
        auto.setThreshold(3);
        RecordingCanvas autoCanvas = new RecordingCanvas();
        drawBackground(auto, autoCanvas);
        check(autoCanvas.rectangles == 1 && autoResources.background.draws == 0
                && "Hello".contentEquals(auto.getText()) && auto.getSelectionStart() == 2
                && auto.getThreshold() == 3 && auto.enoughToFilter(), "autocomplete field preserves text and filtering");
        auto.setError("Error");
        drawBackground(auto, autoCanvas);
        check(autoResources.background.draws == 1, "autocomplete error keeps original background");
        auto.setError(null);
        drawBackground(auto, autoCanvas);
        check(autoCanvas.rectangles == 2, "autocomplete resumes styling after error clears");
        auto.getBackground();
        drawBackground(auto, autoCanvas);
        check(autoResources.background.draws == 2, "exposed autocomplete background stays original");
        FakeResources multiResources = new FakeResources();
        MultiAutoCompleteTextView multi = new MultiAutoCompleteTextView(new FakeContext(multiResources));
        multi.layout(0, 0, 40, 100);
        multi.setTokenizer(new MultiAutoCompleteTextView.CommaTokenizer());
        multi.setText("one, two", false);
        multi.setSelection(8);
        drawBackground(multi, new RecordingCanvas());
        check(multiResources.background.draws == 0 && multi.enoughToFilter()
                && multi.getSelectionStart() == 8, "multi autocomplete preserves token filtering");
        FakeResources autoCustomResources = new FakeResources();
        AutoCompleteTextView autoCustom = new AutoCompleteTextView(new FakeContext(autoCustomResources));
        autoCustom.layout(0, 0, 100, 40);
        TestDrawable autoReplacement = new TestDrawable();
        autoCustom.setBackground(autoReplacement);
        drawBackground(autoCustom, new RecordingCanvas());
        check(autoReplacement.draws == 1, "custom autocomplete background stays original");
        FakeResources autoTintResources = new FakeResources();
        AutoCompleteTextView autoTint = new AutoCompleteTextView(new FakeContext(autoTintResources));
        autoTint.layout(0, 0, 100, 40);
        autoTint.setBackgroundTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawBackground(autoTint, new RecordingCanvas());
        check(autoTintResources.background.draws == 1, "tinted autocomplete background stays original");
        FakeResources autoAppResources = new FakeResources();
        autoAppResources.platform = false;
        AutoCompleteTextView autoApp = new AutoCompleteTextView(new FakeContext(autoAppResources));
        autoApp.layout(0, 0, 100, 40);
        drawBackground(autoApp, new RecordingCanvas());
        check(autoAppResources.background.draws == 1, "unproven autocomplete background stays original");
        FakeResources autoStyleResources = new FakeResources();
        AutoCompleteTextView autoStyle = new AutoCompleteTextView(new FakeContext(autoStyleResources), null, CUSTOM_STYLE_ATTR);
        autoStyle.layout(0, 0, 100, 40);
        drawBackground(autoStyle, new RecordingCanvas());
        check(autoStyleResources.background.draws == 1, "alternate autocomplete style stays original");
        FakeResources autoSubclassResources = new FakeResources();
        AppAutoComplete autoSubclass = new AppAutoComplete(new FakeContext(autoSubclassResources));
        autoSubclass.layout(0, 0, 100, 40);
        RecordingCanvas autoSubclassCanvas = new RecordingCanvas();
        drawBackground(autoSubclass, autoSubclassCanvas);
        check(autoSubclassResources.background.draws == 0 && autoSubclassCanvas.rectangles == 1,
                "autocomplete subclass with platform background uses native styling");
        autoSubclass.setText("query", false);
        autoSubclass.setSelection(3);
        check(autoSubclass.enoughToFilter() && autoSubclass.getSelectionStart() == 3,
                "autocomplete subclass keeps filtering and selection");
        autoSubclass.setError("Error");
        drawBackground(autoSubclass, autoSubclassCanvas);
        check(autoSubclassResources.background.draws == 1, "autocomplete subclass keeps error feedback");
        autoSubclass.setError(null);
        TestDrawable autoSubclassReplacement = new TestDrawable();
        autoSubclass.setBackground(autoSubclassReplacement);
        autoSubclass.getText().insert(3, "!");
        drawBackground(autoSubclass, autoSubclassCanvas);
        check(autoSubclassReplacement.draws == 1 && "que!ry".contentEquals(autoSubclass.getText())
                && autoSubclass.enoughToFilter(), "autocomplete subclass preserves custom background and editing");

        Field toggleLogged = ToggleButton.class.getDeclaredField("sAuroraPlatformLogged");
        toggleLogged.setAccessible(true);
        toggleLogged.setBoolean(null, true);
        FakeResources toggleResources = new FakeResources();
        ToggleButton toggle = new ToggleButton(new FakeContext(toggleResources));
        toggle.layout(0, 0, 100, 40);
        toggle.setTextOn("Yes");
        toggle.setTextOff("No");
        toggle.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        final int[] changes = { 0 };
        toggle.setOnCheckedChangeListener((button, checked) -> changes[0]++);
        RecordingCanvas toggleCanvas = new RecordingCanvas();
        toggleCanvas.acceptsNative = true;
        drawBackground(toggle, toggleCanvas);
        check(toggleCanvas.nativeCalls == 1 && (toggleCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) == 0
                && toggleResources.background.draws == 0
                && !toggle.isChecked() && "No".contentEquals(toggle.getText()), "unchecked platform toggle");
        toggle.setPressed(true);
        drawBackground(toggle, toggleCanvas);
        check((toggleCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0, "pressed toggle state");
        toggle.setPressed(false);
        toggle.setChecked(true);
        drawBackground(toggle, toggleCanvas);
        check((toggleCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0
                && toggle.isChecked() && "Yes".contentEquals(toggle.getText()) && changes[0] == 1,
                "checked toggle keeps text and listener");
        toggle.setEnabled(false);
        drawBackground(toggle, toggleCanvas);
        check((toggleCanvas.nativeFlags & megler.Gfx.CONTROL_ENABLED) == 0 && toggle.getWidth() == 100 && toggle.getHeight() == 40,
                "disabled checked toggle keeps state and geometry");
        toggle.getBackground();
        drawBackground(toggle, toggleCanvas);
        check(toggleResources.background.draws == 0, "tinted exposed toggle background remains native");
        FakeResources toggleDrawableResources = new FakeResources();
        ToggleButton toggleDrawable = new ToggleButton(new FakeContext(toggleDrawableResources));
        TestDrawable customIndicator = new TestDrawable();
        toggleDrawable.setButtonDrawable(customIndicator);
        toggleDrawable.layout(0, 0, 100, 40);
        drawBackground(toggleDrawable, new RecordingCanvas());
        check(toggleDrawable.getButtonDrawable() == customIndicator, "custom toggle indicator is preserved");
        FakeResources toggleTintResources = new FakeResources();
        ToggleButton toggleTint = new ToggleButton(new FakeContext(toggleTintResources));
        toggleTint.layout(0, 0, 100, 40);
        toggleTint.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        RecordingCanvas toggleTintCanvas = new RecordingCanvas();
        toggleTintCanvas.acceptsNative = true;
        drawBackground(toggleTint, toggleTintCanvas);
        check(toggleTintResources.background.draws == 0 && toggleTintCanvas.nativeKind == megler.Gfx.CONTROL_BUTTON,
                "tinted toggle background uses native button");
        FakeResources toggleCustomResources = new FakeResources();
        ToggleButton toggleCustom = new ToggleButton(new FakeContext(toggleCustomResources));
        toggleCustom.layout(0, 0, 100, 40);
        TestDrawable toggleReplacement = new TestDrawable();
        toggleCustom.setBackground(toggleReplacement);
        drawBackground(toggleCustom, new RecordingCanvas());
        check(toggleReplacement.draws == 1, "unknown untinted toggle background is preserved");
        FakeResources toggleAppResources = new FakeResources();
        toggleAppResources.platform = false;
        ToggleButton toggleApp = new ToggleButton(new FakeContext(toggleAppResources));
        toggleApp.layout(0, 0, 100, 40);
        drawBackground(toggleApp, new RecordingCanvas());
        check(toggleAppResources.background.draws == 1, "unknown app-defined toggle background is preserved");
        FakeResources toggleStyleResources = new FakeResources();
        ToggleButton toggleStyle = new ToggleButton(new FakeContext(toggleStyleResources), null, CUSTOM_STYLE_ATTR);
        toggleStyle.layout(0, 0, 100, 40);
        drawBackground(toggleStyle, new RecordingCanvas());
        check(toggleStyleResources.background.draws == 1, "unknown alternate toggle background is preserved");
        FakeResources toggleSubclassResources = new FakeResources();
        AppToggleButton toggleSubclass = new AppToggleButton(new FakeContext(toggleSubclassResources));
        toggleSubclass.layout(0, 0, 100, 40);
        RecordingCanvas toggleSubclassCanvas = new RecordingCanvas();
        drawBackground(toggleSubclass, toggleSubclassCanvas);
        check(toggleSubclassResources.background.draws == 1 && toggleSubclassCanvas.rectangles == 0,
                "unknown untinted toggle subclass background is preserved");

        Field imageButtonLogged = ImageButton.class.getDeclaredField("sAuroraPlatformLogged");
        imageButtonLogged.setAccessible(true);
        imageButtonLogged.setBoolean(null, true);
        FakeResources imageResources = new FakeResources();
        ImageButton imageButton = new ImageButton(new FakeContext(imageResources));
        imageButton.setScaleType(ImageView.ScaleType.FIT_XY);
        imageButton.layout(0, 0, 100, 40);
        TestDrawable image = new TestDrawable();
        imageButton.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        imageButton.setImageDrawable(image);
        check(image.getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_RTL,
                "new image inherits the image view's explicit RTL direction");
        imageButton.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_LTR);
        check(image.getLayoutDirection() == android.view.View.LAYOUT_DIRECTION_LTR,
                "existing image follows an explicit direction change");
        imageButton.setImageTintList(android.content.res.ColorStateList.valueOf(0xff129876));
        imageButton.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        RecordingCanvas imageCanvas = new RecordingCanvas();
        imageCanvas.acceptsNative = true;
        drawBackground(imageButton, imageCanvas);
        check(imageCanvas.nativeKind == megler.Gfx.CONTROL_BUTTON && imageResources.background.draws == 0,
                "platform image button uses styled background");
        Method imageDraw = ImageView.class.getDeclaredMethod("onDraw", Canvas.class);
        imageDraw.setAccessible(true);
        imageDraw.invoke(imageButton, imageCanvas);
        check(image.draws == 1 && imageButton.getDrawable() == image
                && image.meglerTintList() != null && imageButton.getWidth() == 100 && imageButton.getHeight() == 40,
                "image, tint, and geometry are preserved");
        imageButton.setPressed(true);
        drawBackground(imageButton, imageCanvas);
        check((imageCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "pressed image button uses native feedback");
        imageButton.setPressed(false);
        imageButton.setActivated(true);
        drawBackground(imageButton, imageCanvas);
        check((imageCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "activated media image button uses native feedback");
        imageButton.setActivated(false);
        drawBackground(imageButton, imageCanvas);
        check((imageCanvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) == 0,
                "deactivated media image button clears native feedback");
        imageButton.setEnabled(false);
        drawBackground(imageButton, imageCanvas);
        check((imageCanvas.nativeFlags & megler.Gfx.CONTROL_ENABLED) == 0, "disabled image button state");
        imageButton.getBackground();
        drawBackground(imageButton, imageCanvas);
        check(imageResources.background.draws == 0, "tinted exposed image button remains native");
        FakeResources darkImageResources = new FakeResources();
        darkImageResources.configuration.uiMode = Configuration.UI_MODE_NIGHT_YES;
        ImageButton darkImage = new ImageButton(new FakeContext(darkImageResources));
        darkImage.layout(0, 0, 40, 100);
        RecordingCanvas darkImageCanvas = new RecordingCanvas();
        drawBackground(darkImage, darkImageCanvas);
        check(darkImageCanvas.rectangles == 0 && darkImage.getWidth() == 40 && darkImage.getHeight() == 100,
                "dark image button remains flat in portrait bounds");
        FakeResources imageTintResources = new FakeResources();
        ImageButton imageTint = new ImageButton(new FakeContext(imageTintResources));
        imageTint.layout(0, 0, 100, 40);
        imageTint.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        RecordingCanvas imageTintCanvas = new RecordingCanvas();
        imageTintCanvas.acceptsNative = true;
        drawBackground(imageTint, imageTintCanvas);
        check(imageTintResources.background.draws == 0 && imageTintCanvas.nativeKind == megler.Gfx.CONTROL_BUTTON,
                "tinted image-button background uses native button");
        FakeResources imageCustomResources = new FakeResources();
        ImageButton imageCustom = new ImageButton(new FakeContext(imageCustomResources));
        imageCustom.layout(0, 0, 100, 40);
        TestDrawable imageReplacement = new TestDrawable();
        imageCustom.setBackground(imageReplacement);
        drawBackground(imageCustom, new RecordingCanvas());
        check(imageReplacement.draws == 1, "unknown untinted image-button background is preserved");
        FakeResources imageAppResources = new FakeResources();
        imageAppResources.platform = false;
        ImageButton imageApp = new ImageButton(new FakeContext(imageAppResources));
        imageApp.layout(0, 0, 100, 40);
        drawBackground(imageApp, new RecordingCanvas());
        check(imageAppResources.background.draws == 1, "unknown app-defined image-button background is preserved");
        FakeResources imageStyleResources = new FakeResources();
        ImageButton imageStyle = new ImageButton(new FakeContext(imageStyleResources), null, CUSTOM_STYLE_ATTR);
        imageStyle.layout(0, 0, 100, 40);
        drawBackground(imageStyle, new RecordingCanvas());
        check(imageStyleResources.background.draws == 1, "unknown alternate image-button background is preserved");
        FakeResources imageSubclassResources = new FakeResources();
        AppImageButton imageSubclass = new AppImageButton(new FakeContext(imageSubclassResources));
        imageSubclass.layout(0, 0, 100, 40);
        RecordingCanvas imageSubclassCanvas = new RecordingCanvas();
        drawBackground(imageSubclass, imageSubclassCanvas);
        check(imageSubclassResources.background.draws == 1 && imageSubclassCanvas.rectangles == 0,
                "unknown untinted image button subclass background is preserved");

        Field spinnerLogged = Spinner.class.getDeclaredField("sAuroraPlatformLogged");
        spinnerLogged.setAccessible(true);
        spinnerLogged.setBoolean(null, true);
        FakeResources spinnerResources = new FakeResources();
        Spinner spinner = spinner(spinnerResources, 24);
        RecordingCanvas spinnerCanvas = new RecordingCanvas();
        drawBackground(spinner, spinnerCanvas);
        check(spinnerCanvas.lines == 2 && spinnerResources.background.draws == 0
                && spinner.getPaddingRight() == 24, "platform spinner uses its existing indicator space");
        spinner.getBackground();
        drawBackground(spinner, spinnerCanvas);
        check(spinnerResources.background.draws == 1, "exposed spinner background retains original");
        FakeResources tightSpinnerResources = new FakeResources();
        RecordingCanvas tightSpinnerCanvas = new RecordingCanvas();
        drawBackground(spinner(tightSpinnerResources, 4), tightSpinnerCanvas);
        check(tightSpinnerResources.background.draws == 0 && tightSpinnerCanvas.lines == 2,
                "spinner reserves a separate indicator slot when padding is small");
        FakeResources overlapSpinnerResources = new FakeResources();
        Spinner overlapSpinner = spinner(overlapSpinnerResources, 24);
        android.view.View selected = new android.view.View(new FakeContext(overlapSpinnerResources));
        selected.layout(0, 0, 90, 40);
        Field selectedView = Spinner.class.getDeclaredField("mSelectedView");
        selectedView.setAccessible(true);
        selectedView.set(overlapSpinner, selected);
        drawBackground(overlapSpinner, new RecordingCanvas());
        check(overlapSpinnerResources.background.draws == 1, "overlapping selected view keeps original background");
        selected.layout(0, 0, 76, 40);
        RecordingCanvas clearSpinnerCanvas = new RecordingCanvas();
        drawBackground(overlapSpinner, clearSpinnerCanvas);
        check(clearSpinnerCanvas.lines == 2, "selected view outside indicator space allows styling");
        FakeResources replacedSpinnerResources = new FakeResources();
        Spinner replacedSpinner = spinner(replacedSpinnerResources, 24);
        TestDrawable replacement = new TestDrawable();
        replacedSpinner.setBackground(replacement);
        drawBackground(replacedSpinner, new RecordingCanvas());
        check(replacement.draws == 1, "replacement spinner background stays original");
        FakeResources alternateSpinnerResources = new FakeResources();
        Spinner alternateSpinner = new Spinner(new FakeContext(alternateSpinnerResources), null, CUSTOM_STYLE_ATTR);
        alternateSpinner.setPadding(0, 0, 24, 0);
        alternateSpinner.layout(0, 0, 100, 40);
        drawBackground(alternateSpinner, new RecordingCanvas());
        check(alternateSpinnerResources.background.draws == 1, "alternate spinner style stays original");
        FakeResources spinnerTintResources = new FakeResources();
        Spinner spinnerTint = spinner(spinnerTintResources, 24);
        spinnerTint.setBackgroundTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawBackground(spinnerTint, new RecordingCanvas());
        check(spinnerTintResources.background.draws == 1, "spinner tint mode keeps original background");
        FakeResources spinnerRtlResources = new FakeResources();
        Spinner spinnerRtl = spinner(spinnerRtlResources, 24);
        spinnerRtl.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        RecordingCanvas rtlSpinnerCanvas = new RecordingCanvas();
        drawBackground(spinnerRtl, rtlSpinnerCanvas);
        check(spinnerRtlResources.background.draws == 0 && rtlSpinnerCanvas.lines == 2,
                "RTL spinner uses a left-side indicator slot");
        FakeResources spinnerAppResources = new FakeResources();
        spinnerAppResources.platform = false;
        drawBackground(spinner(spinnerAppResources, 24), new RecordingCanvas());
        check(spinnerAppResources.background.draws == 1, "unproven spinner keeps original background");
        FakeResources spinnerSubclassResources = new FakeResources();
        AppSpinner spinnerSubclass = new AppSpinner(new FakeContext(spinnerSubclassResources));
        spinnerSubclass.setPadding(0, 0, 24, 0);
        spinnerSubclass.layout(0, 0, 100, 40);
        RecordingCanvas spinnerSubclassCanvas = new RecordingCanvas();
        drawBackground(spinnerSubclass, spinnerSubclassCanvas);
        check(spinnerSubclassResources.background.draws == 0 && spinnerSubclassCanvas.lines == 2,
                "spinner subclass uses temporary override");

        Field editLogged = EditText.class.getDeclaredField("sAuroraPlatformLogged");
        editLogged.setAccessible(true);
        editLogged.setBoolean(null, true);
        FakeResources editResources = new FakeResources();
        EditText edit = editText(editResources);
        edit.setText("Hello");
        edit.setSelection(2);
        int editPadding = edit.getPaddingLeft();
        RecordingCanvas editCanvas = new RecordingCanvas();
        drawBackground(edit, editCanvas);
        check(editCanvas.rectangles == 1 && editResources.background.draws == 0,
                "platform text field background uses Aurora drawing");
        check("Hello".contentEquals(edit.getText()) && edit.getSelectionStart() == 2
                && edit.getPaddingLeft() == editPadding && edit.getWidth() == 100,
                "text field text, selection and geometry are preserved");
        edit.setError("error");
        drawBackground(edit, editCanvas);
        check(editResources.background.draws == 1, "error retains original background");
        edit.setError(null);
        drawBackground(edit, editCanvas);
        check(editCanvas.rectangles == 2, "text field styling resumes after error clears");
        edit.getBackground();
        drawBackground(edit, editCanvas);
        check(editResources.background.draws == 2, "exposed text field background retains original");
        FakeResources editTintResources = new FakeResources();
        EditText editTint = editText(editTintResources);
        editTint.setBackgroundTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawBackground(editTint, new RecordingCanvas());
        check(editTintResources.background.draws == 1, "text field runtime tint retains original");
        FakeResources editCustomResources = new FakeResources();
        EditText editCustom = editText(editCustomResources);
        TestDrawable editCustomBackground = new TestDrawable();
        editCustom.setBackground(editCustomBackground);
        drawBackground(editCustom, new RecordingCanvas());
        check(editCustomBackground.draws == 1, "text field custom background remains intact");
        FakeResources editXmlResources = new FakeResources();
        editXmlResources.bags.get(STYLE).put(android.R.attr.backgroundTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        drawBackground(editText(editXmlResources), new RecordingCanvas());
        check(editXmlResources.background.draws == 1, "text field XML tint retains original");
        FakeResources editAppResources = new FakeResources();
        editAppResources.platform = false;
        drawBackground(editText(editAppResources), new RecordingCanvas());
        check(editAppResources.background.draws == 1, "unproven text field background remains intact");
        FakeResources editSubclassResources = new FakeResources();
        AppEditText editSubclass = new AppEditText(new FakeContext(editSubclassResources));
        editSubclass.layout(0, 0, 100, 40);
        RecordingCanvas editSubclassCanvas = new RecordingCanvas();
        drawBackground(editSubclass, editSubclassCanvas);
        check(editSubclassResources.background.draws == 0 && editSubclassCanvas.rectangles == 1,
                "text field subclass with platform background uses native styling");
        FakeResources editAlternateResources = new FakeResources();
        EditText editAlternate = new EditText(new FakeContext(editAlternateResources), null, CUSTOM_STYLE_ATTR);
        editAlternate.layout(0, 0, 100, 40);
        drawBackground(editAlternate, new RecordingCanvas());
        check(editAlternateResources.background.draws == 1, "alternate text field style remains intact");

        FakeResources buttonResources = new FakeResources();
        Button standardButton = button(buttonResources);
        RecordingCanvas buttonCanvas = new RecordingCanvas();
        drawBackground(standardButton, buttonCanvas);
        check(buttonCanvas.rectangles == 0 && buttonResources.background.draws == 1,
                "unavailable native button keeps its original background");
        standardButton.setPadding(50, 0, 50, 0);
        standardButton.draw(buttonCanvas);
        check(buttonCanvas.rectangles == 0 && buttonResources.background.draws == 2,
                "full View.draw keeps the platform button background");
        standardButton.setPressed(true);
        Field privateFlags = android.view.View.class.getDeclaredField("mPrivateFlags");
        privateFlags.setAccessible(true);
        check((privateFlags.getInt(standardButton) & 4) != 0,
                "pressed state invalidates a non-stateful styled background");
        drawBackground(standardButton, buttonCanvas);
        check(buttonCanvas.rectangles == 0 && buttonResources.background.draws == 3,
                "pressed button retains the original background when native rendering is unavailable");
        standardButton.setPressed(false);
        standardButton.getBackground();
        drawBackground(standardButton, buttonCanvas);
        check(buttonResources.background.draws == 4, "exposed background remains intact");
        FakeResources customBackgroundResources = new FakeResources();
        Button customBackgroundButton = button(customBackgroundResources);
        TestDrawable customBackground = new TestDrawable();
        customBackgroundButton.setBackground(customBackground);
        customBackgroundButton.layout(0, 0, 100, 40);
        RecordingCanvas customButtonCanvas = new RecordingCanvas();
        drawBackground(customBackgroundButton, customButtonCanvas);
        check(customBackground.draws == 1 && customButtonCanvas.rectangles == 0,
                "custom button background is preserved while idle");
        customBackgroundButton.setPressed(true);
        drawBackground(customBackgroundButton, customButtonCanvas);
        check(customBackground.draws == 2 && customButtonCanvas.rectangles == 0,
                "custom button background is preserved when pressed");
        FakeResources buttonTintResources = new FakeResources();
        Button buttonTint = button(buttonTintResources);
        buttonTint.setBackgroundTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        drawBackground(buttonTint, new RecordingCanvas());
        check(buttonTintResources.background.draws == 1, "unavailable native button retains its background");
        FakeResources buttonXmlResources = new FakeResources();
        buttonXmlResources.bags.get(STYLE).put(android.R.attr.backgroundTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        Button buttonXml = button(buttonXmlResources);
        drawBackground(buttonXml, new RecordingCanvas());
        check(buttonXmlResources.background.draws == 1, "unavailable native button retains XML background");
        FakeResources buttonAppResources = new FakeResources();
        buttonAppResources.platform = false;
        drawBackground(button(buttonAppResources), new RecordingCanvas());
        check(buttonAppResources.background.draws == 1, "app-defined button background is preserved");
        FakeResources buttonSubclassResources = new FakeResources();
        AppButton subclassButton = new AppButton(new FakeContext(buttonSubclassResources));
        subclassButton.layout(0, 0, 100, 40);
        RecordingCanvas buttonSubclassCanvas = new RecordingCanvas();
        drawBackground(subclassButton, buttonSubclassCanvas);
        check(buttonSubclassResources.background.draws == 1 && buttonSubclassCanvas.rectangles == 0,
                "button subclass keeps its custom background");
        FakeResources buttonAlternateResources = new FakeResources();
        Button buttonAlternate = new Button(new FakeContext(buttonAlternateResources), null, CUSTOM_STYLE_ATTR);
        buttonAlternate.layout(0, 0, 100, 40);
        drawBackground(buttonAlternate, new RecordingCanvas());
        check(buttonAlternateResources.background.draws == 1, "alternate button background is preserved");
        android.view.View plainView = new android.view.View(new FakeContext(new FakeResources()));
        TestDrawable plainBackground = new TestDrawable();
        plainView.setBackground(plainBackground);
        plainView.layout(0, 0, 100, 40);
        drawBackground(plainView, new RecordingCanvas());
        check(plainBackground.draws == 1, "other View backgrounds remain unchanged");

        Field seekLogged = AbsSeekBar.class.getDeclaredField("sAuroraPlatformLogged");
        seekLogged.setAccessible(true);
        seekLogged.setBoolean(null, true);
        FakeResources seekResources = new FakeResources();
        SeekBar seek = seekBar(seekResources);
        RecordingCanvas seekCanvas = new RecordingCanvas();
        draw(seek, seekCanvas);
        check(seekCanvas.circles == 1 && seekCanvas.rounds == 2
                && seekCanvas.circleX == 50
                && seekResources.progress.draws == 0 && seekResources.thumb.draws == 0,
                "platform seek bar uses Aurora drawing at touch position");
        seek.setThumbOffset(4);
        seek.setProgress(25);
        draw(seek, seekCanvas);
        check(seekCanvas.circleX == 34 && seek.getThumbOffset() == 4,
                "custom thumb offset retains API value while enlarged thumb stays inside bounds");
        seek.onTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 34, 20, 0));
        check(seek.getProgress() == 25, "custom thumb offset keeps touch aligned with enlarged thumb");
        seek.onTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_UP, 34, 20, 0));
        seek.getThumb();
        draw(seek, seekCanvas);
        check(seekResources.progress.draws == 1 && seekResources.thumb.draws == 1,
                "exposed thumb retains original drawables");
        FakeResources seekTrackResources = new FakeResources();
        SeekBar seekTrack = seekBar(seekTrackResources);
        seekTrack.getProgressDrawable();
        draw(seekTrack, new RecordingCanvas());
        check(seekTrackResources.progress.draws == 1 && seekTrackResources.thumb.draws == 1,
                "exposed progress drawable retains original drawables");
        FakeResources seekTintResources = new FakeResources();
        SeekBar seekTint = seekBar(seekTintResources);
        seekTint.setThumbTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        draw(seekTint, new RecordingCanvas());
        check(seekTintResources.progress.draws == 1 && seekTintResources.thumb.draws == 1,
                "runtime thumb tint mode retains original drawables");
        FakeResources seekSplitResources = new FakeResources();
        seekSplitResources.bags.get(STYLE).put(android.R.attr.splitTrack,
                TypedValue.TYPE_INT_BOOLEAN, 1, null, 0, STYLE);
        SeekBar seekSplit = seekBar(seekSplitResources);
        RecordingCanvas seekSplitCanvas = new RecordingCanvas();
        draw(seekSplit, seekSplitCanvas);
        check(seekSplitCanvas.circles == 1 && seekSplitResources.thumb.draws == 0,
                "platform split track remains eligible");
        seekSplit.setSplitTrack(false);
        draw(seekSplit, new RecordingCanvas());
        check(seekSplitResources.progress.draws == 1 && seekSplitResources.thumb.draws == 1,
                "runtime split track retains original drawables");
        FakeResources seekProgressTintResources = new FakeResources();
        SeekBar seekProgressTint = seekBar(seekProgressTintResources);
        seekProgressTint.setSecondaryProgressTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        draw(seekProgressTint, new RecordingCanvas());
        check(seekProgressTintResources.progress.draws == 1 && seekProgressTintResources.thumb.draws == 1,
                "runtime secondary tint mode retains original drawables");
        FakeResources seekCustomResources = new FakeResources();
        SeekBar seekCustom = seekBar(seekCustomResources);
        TestDrawable customThumb = new TestDrawable();
        seekCustom.setThumb(customThumb);
        draw(seekCustom, new RecordingCanvas());
        check(seekCustomResources.progress.draws == 1 && customThumb.draws == 1,
                "custom thumb retains original drawables");
        FakeResources seekCustomTrackResources = new FakeResources();
        SeekBar seekCustomTrack = seekBar(seekCustomTrackResources);
        TestDrawable customTrack = new TestDrawable();
        seekCustomTrack.setProgressDrawable(customTrack);
        draw(seekCustomTrack, new RecordingCanvas());
        check(customTrack.draws == 1 && seekCustomTrackResources.thumb.draws == 1,
                "custom progress drawable retains original drawing");
        FakeResources seekXmlResources = new FakeResources();
        seekXmlResources.bags.get(STYLE).put(android.R.attr.tickMarkTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        SeekBar seekXml = seekBar(seekXmlResources);
        draw(seekXml, new RecordingCanvas());
        check(seekXmlResources.progress.draws == 1 && seekXmlResources.thumb.draws == 1,
                "XML tick tint mode retains original drawables");
        FakeResources seekXmlTrackResources = new FakeResources();
        seekXmlTrackResources.bags.get(STYLE).put(android.R.attr.progressTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        SeekBar seekXmlTrack = seekBar(seekXmlTrackResources);
        draw(seekXmlTrack, new RecordingCanvas());
        check(seekXmlTrackResources.progress.draws == 1 && seekXmlTrackResources.thumb.draws == 1,
                "XML progress tint mode retains original drawables");
        FakeResources seekAppResources = new FakeResources();
        seekAppResources.platform = false;
        SeekBar seekApp = seekBar(seekAppResources);
        draw(seekApp, new RecordingCanvas());
        check(seekAppResources.progress.draws == 1 && seekAppResources.thumb.draws == 1,
                "unproven seekbar resources retain original drawables");
        FakeResources seekSubclassResources = new FakeResources();
        AppSeekBar seekSubclass = new AppSeekBar(new FakeContext(seekSubclassResources));
        seekSubclass.layout(0, 0, 100, 40);
        RecordingCanvas seekSubclassCanvas = new RecordingCanvas();
        draw(seekSubclass, seekSubclassCanvas);
        check(seekSubclassResources.progress.draws == 0 && seekSubclassResources.thumb.draws == 0
                && seekSubclassCanvas.circles == 1, "seekbar subclass uses temporary override");
        FakeResources seekAlternateResources = new FakeResources();
        SeekBar seekAlternate = new SeekBar(new FakeContext(seekAlternateResources), null, CUSTOM_STYLE_ATTR);
        seekAlternate.layout(0, 0, 100, 40);
        draw(seekAlternate, new RecordingCanvas());
        check(seekAlternateResources.progress.draws == 1 && seekAlternateResources.thumb.draws == 1,
                "alternate seekbar style retains original drawables");
        FakeResources seekRtlResources = new FakeResources();
        SeekBar seekRtl = seekBar(seekRtlResources);
        seekRtl.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        draw(seekRtl, new RecordingCanvas());
        check(seekRtlResources.progress.draws == 1 && seekRtlResources.thumb.draws == 1,
                "RTL retains original drawables");

        Field logged = Switch.class.getDeclaredField("sAuroraPlatformLogged");
        logged.setAccessible(true);
        logged.setBoolean(null, true);
        FakeResources resources = new FakeResources();
        Switch control = new Switch(new FakeContext(resources));
        layout(control);
        RecordingCanvas canvas = new RecordingCanvas();
        draw(control, canvas);
        check(canvas.circles == 1 && resources.thumb.draws == 0 && resources.track.draws == 0,
                "proven platform default uses Aurora drawing");
        control.setChecked(true);
        draw(control, canvas);
        check(canvas.circles == 2 && canvas.lines == 2 && canvas.color == 0xff126789,
                "checked state draws a check mark in the theme accent");
        Field enabled = android.view.View.class.getDeclaredField("mEnabled");
        enabled.setAccessible(true);
        enabled.setBoolean(control, false);
        draw(control, canvas);
        check((canvas.color >>> 24) < 255, "disabled state is attenuated");
        control.getThumbDrawable();
        draw(control, canvas);
        check(resources.thumb.draws == 1 && resources.track.draws == 1,
                "exposed drawable remains available for app customization");
        FakeResources appResources = new FakeResources();
        appResources.platform = false;
        Switch appControl = new Switch(new FakeContext(appResources));
        layout(appControl);
        draw(appControl, canvas);
        check(appResources.thumb.draws == 1 && appResources.track.draws == 1,
                "unproven drawable keeps original drawing");
        FakeResources tintedResources = new FakeResources();
        Switch tintedControl = new Switch(new FakeContext(tintedResources));
        layout(tintedControl);
        tintedControl.setThumbTintList(ColorStateList.valueOf(0xff12ab34));
        draw(tintedControl, canvas);
        check(tintedResources.thumb.draws == 1 && tintedResources.track.draws == 1,
                "application tint keeps the original drawables");
        FakeResources customResources = new FakeResources();
        Switch customControl = new Switch(new FakeContext(customResources));
        layout(customControl);
        TestDrawable custom = new TestDrawable();
        customControl.setThumbDrawable(custom);
        draw(customControl, canvas);
        check(custom.draws == 1 && customResources.track.draws == 1,
                "application drawable keeps original drawing");
        FakeResources modeResources = new FakeResources();
        modeResources.bags.get(STYLE).put(android.R.attr.thumbTintMode, TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        Switch modeControl = new Switch(new FakeContext(modeResources));
        layout(modeControl);
        draw(modeControl, canvas);
        check(modeResources.thumb.draws == 1 && modeResources.track.draws == 1,
                "switch tint mode retains original drawables");
        FakeResources alternateResources = new FakeResources();
        Switch alternateControl = new Switch(new FakeContext(alternateResources), null, CUSTOM_STYLE_ATTR);
        layout(alternateControl);
        draw(alternateControl, canvas);
        check(alternateResources.thumb.draws == 1 && alternateResources.track.draws == 1,
                "explicit alternative switch style keeps original drawables");
        for (String name : new String[] {"sAuroraCheckboxLogged", "sAuroraRadioLogged"}) {
            Field flag = CompoundButton.class.getDeclaredField(name);
            flag.setAccessible(true);
            flag.setBoolean(null, true);
        }
        FakeResources checkResources = new FakeResources();
        CheckBox checkbox = new CheckBox(new FakeContext(checkResources));
        checkbox.layout(0, 0, 24, 48);
        RecordingCanvas checkCanvas = new RecordingCanvas();
        draw(checkbox, checkCanvas);
        check(checkCanvas.circles == 1 && checkResources.button.draws == 0,
                "platform checkbox uses Aurora drawing");
        checkbox.setChecked(true);
        draw(checkbox, checkCanvas);
        check(checkCanvas.lines == 2, "checked checkbox draws a check mark");
        checkbox.getButtonDrawable();
        draw(checkbox, checkCanvas);
        check(checkResources.button.draws == 1, "exposed checkbox drawable uses original drawing");

        FakeResources radioResources = new FakeResources();
        RadioButton radio = new RadioButton(new FakeContext(radioResources));
        radio.layout(0, 0, 24, 48);
        RecordingCanvas radioCanvas = new RecordingCanvas();
        draw(radio, radioCanvas);
        check(radioCanvas.circles == 1 && radioResources.button.draws == 0,
                "platform radio uses Aurora drawing");
        radio.setChecked(true);
        draw(radio, radioCanvas);
        check(radioCanvas.circles == 3 && radioCanvas.lines == 0, "checked radio draws an inner dot");
        radio.setButtonTintList(ColorStateList.valueOf(0xff12ab34));
        draw(radio, radioCanvas);
        check(radioResources.button.draws == 1, "application radio tint keeps original drawing");
        FakeResources customButtonResources = new FakeResources();
        customButtonResources.platform = false;
        CheckBox customCheckbox = new CheckBox(new FakeContext(customButtonResources));
        customCheckbox.layout(0, 0, 24, 48);
        draw(customCheckbox, checkCanvas);
        check(customButtonResources.button.draws == 1, "unproven checkbox keeps original drawing");
        FakeResources buttonModeResources = new FakeResources();
        buttonModeResources.bags.get(STYLE).put(android.R.attr.buttonTintMode, TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        CheckBox modeCheckbox = new CheckBox(new FakeContext(buttonModeResources));
        modeCheckbox.layout(0, 0, 24, 48);
        draw(modeCheckbox, checkCanvas);
        check(buttonModeResources.button.draws == 1, "checkbox tint mode retains original drawable");
        FakeResources subclassResources = new FakeResources();
        AppCheckBox subclass = new AppCheckBox(new FakeContext(subclassResources));
        subclass.layout(0, 0, 24, 48);
        RecordingCanvas subclassCanvas = new RecordingCanvas();
        draw(subclass, subclassCanvas);
        check(subclassResources.button.draws == 0 && subclassCanvas.circles == 1,
                "checkbox subclass uses temporary override");
        FakeResources alternateButtonResources = new FakeResources();
        CheckBox alternateCheckbox = new CheckBox(new FakeContext(alternateButtonResources), null, CUSTOM_STYLE_ATTR);
        alternateCheckbox.layout(0, 0, 24, 48);
        draw(alternateCheckbox, checkCanvas);
        check(alternateButtonResources.button.draws == 1, "explicit alternative checkbox style keeps original drawable");
        Field progressLogged = ProgressBar.class.getDeclaredField("sAuroraPlatformLogged");
        progressLogged.setAccessible(true);
        progressLogged.setBoolean(null, true);
        FakeResources progressResources = new FakeResources();
        ProgressBar progress = new ProgressBar(new FakeContext(progressResources), null,
                android.R.attr.progressBarStyleHorizontal);
        progress.layout(0, 0, 100, 20);
        progress.setProgress(25);
        progress.setSecondaryProgress(75);
        RecordingCanvas progressCanvas = new RecordingCanvas();
        draw(progress, progressCanvas);
        check(progressCanvas.rounds == 3 && progressCanvas.lastRight == 25 && progressResources.progress.draws == 0,
                "platform progress uses Aurora drawing and progress values");
        progress.getCurrentDrawable();
        draw(progress, progressCanvas);
        check(progressResources.progress.draws == 1, "exposed progress drawable keeps original drawing");
        FakeResources progressTintResources = new FakeResources();
        progressTintResources.bags.get(STYLE).put(android.R.attr.secondaryProgressTintMode,
                TypedValue.TYPE_INT_DEC, 5, null, 0, STYLE);
        ProgressBar tintedProgress = new ProgressBar(new FakeContext(progressTintResources), null,
                android.R.attr.progressBarStyleHorizontal);
        tintedProgress.layout(0, 0, 100, 20);
        draw(tintedProgress, progressCanvas);
        check(progressTintResources.progress.draws == 1, "secondary tint mode keeps original progress drawable");
        FakeResources progressCustomResources = new FakeResources();
        ProgressBar customProgress = new ProgressBar(new FakeContext(progressCustomResources), null,
                android.R.attr.progressBarStyleHorizontal);
        customProgress.layout(0, 0, 100, 20);
        TestDrawable customProgressDrawable = new TestDrawable();
        customProgress.setProgressDrawable(customProgressDrawable);
        draw(customProgress, progressCanvas);
        check(customProgressDrawable.draws == 1, "application progress drawable keeps original drawing");
        FakeResources rtlResources = new FakeResources();
        ProgressBar rtlProgress = new ProgressBar(new FakeContext(rtlResources), null,
                android.R.attr.progressBarStyleHorizontal);
        rtlProgress.layout(0, 0, 100, 20);
        rtlProgress.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        draw(rtlProgress, progressCanvas);
        check(rtlResources.progress.draws == 1, "RTL keeps original progress drawable");
        FakeResources runtimeTintResources = new FakeResources();
        ProgressBar runtimeTintProgress = new ProgressBar(new FakeContext(runtimeTintResources), null,
                android.R.attr.progressBarStyleHorizontal);
        runtimeTintProgress.layout(0, 0, 100, 20);
        runtimeTintProgress.setSecondaryProgressTintMode(android.graphics.PorterDuff.Mode.SRC_IN);
        draw(runtimeTintProgress, progressCanvas);
        check(runtimeTintResources.progress.draws == 1, "runtime tint mode keeps original progress drawable");
        System.out.println("SwitchPlatformStyleTest passed");
    }
}
