package megler;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.view.View;
import android.widget.CompoundButton;
import java.lang.reflect.Constructor;

public final class SwitchCompatStyleTest {
    private static final class RecordingCanvas extends Canvas {
        boolean acceptsNative = true;
        int nativeCalls, nativeKind, nativeFlags, circles;
        float nativeLeft, nativeTop, nativeWidth, nativeHeight, nativeValue;
        String order = "";
        @Override public boolean drawAuroraNativeControl(int kind, float l, float t, float w, float h,
                                                         float value, float secondary, int flags, int color) {
            if (!acceptsNative) return false;
            order += "N";
            nativeCalls++; nativeKind = kind; nativeFlags = flags; nativeValue = value;
            nativeLeft = l; nativeTop = t; nativeWidth = w; nativeHeight = h;
            return true;
        }
        @Override public void drawCircle(float x, float y, float radius, Paint paint) { circles++; order += "C"; }
    }

    private static final class TestDrawable extends Drawable {
        final String mark;
        int draws;
        TestDrawable(String mark) { this.mark = mark; }
        @Override public void draw(Canvas c) {
            draws++;
            if (c instanceof RecordingCanvas) ((RecordingCanvas) c).order += mark;
        }
        @Override public int getIntrinsicWidth() { return 24; }
        @Override public int getIntrinsicHeight() { return 24; }
    }

    /** SwitchCompat's shape: two drawables, the on/off layouts, getShowText, onDraw drawing after CompoundButton's. */
    static final class AppSwitchCompat extends CompoundButton {
        private Drawable mThumbDrawable;
        private Drawable mTrackDrawable;
        private Layout mOnLayout, mOffLayout;
        private boolean mShowText;
        int ownDraws;
        AppSwitchCompat(Context c) { super(c); }
        public boolean getShowText() { return mShowText; }
        @Override protected void onDraw(Canvas c) {
            super.onDraw(c);
            ownDraws++;
            mTrackDrawable.draw(c);
            mThumbDrawable.draw(c);
        }
    }

    /** R8 dropped getShowText: the on/off layouts tell whether the text is shown. */
    static final class ShrunkSwitchCompat extends CompoundButton {
        private Drawable a, b;
        private Layout c;
        int ownDraws;
        ShrunkSwitchCompat(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) { super.onDraw(canvas); ownDraws++; }
    }

    static final class OneDrawable extends CompoundButton {
        private Drawable a;
        OneDrawable(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) { super.onDraw(c); }
    }

    static final class ThreeDrawables extends CompoundButton {
        private Drawable a, b, c;
        ThreeDrawables(Context context) { super(context); }
        @Override protected void onDraw(Canvas canvas) { super.onDraw(canvas); }
    }

    static final class InheritedDraw extends CompoundButton {
        private Drawable a, b;
        InheritedDraw(Context c) { super(c); }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static Context context() throws Exception {
        Class<?> resourcesClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeResources");
        Constructor<?> resourcesConstructor = resourcesClass.getDeclaredConstructor();
        resourcesConstructor.setAccessible(true);
        Object resources = resourcesConstructor.newInstance();
        Class<?> contextClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeContext");
        Constructor<?> contextConstructor = contextClass.getDeclaredConstructor(resourcesClass);
        contextConstructor.setAccessible(true);
        return (Context) contextConstructor.newInstance(resources);
    }

    private static SwitchCompatStyle style(Class<?> type) throws Exception {
        SwitchCompatStyle style = SwitchCompatStyle.schema(type);
        check(style != null, type.getSimpleName() + " recognised");
        style.original = style.onDraw;
        style.original.setAccessible(true);
        return style;
    }

    private static RecordingCanvas draw(SwitchCompatStyle style, View view) throws Throwable {
        RecordingCanvas canvas = new RecordingCanvas();
        check(style.callback(new Object[] { view, canvas }) == null, "onDraw is void");
        return canvas;
    }

    public static void main(String[] args) throws Throwable {
        android.os.Looper.prepareMainLooper();
        Context context = context();

        check(SwitchCompatStyle.schema(OneDrawable.class) == null, "one drawable is not SwitchCompat's shape");
        check(SwitchCompatStyle.schema(ThreeDrawables.class) == null, "three drawables are not SwitchCompat's shape");
        check(SwitchCompatStyle.schema(InheritedDraw.class) == null, "a class without its own onDraw is kept");
        check(SwitchCompatStyle.schema(String.class) == null, "not a compound button");

        SwitchCompatStyle style = style(AppSwitchCompat.class);
        AppSwitchCompat control = new AppSwitchCompat(context);
        TestDrawable button = new TestDrawable("B"), track = new TestDrawable("T"), thumb = new TestDrawable("H");
        control.setButtonDrawable(button);
        control.mTrackDrawable = track;
        control.mThumbDrawable = thumb;
        control.setText("Wi-Fi");
        control.layout(0, 0, 800, 48);
        track.setBounds(700, 8, 780, 40);
        thumb.setBounds(700, 8, 732, 40);
        RecordingCanvas canvas = draw(style, control);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == Gfx.CONTROL_SWITCH
                && canvas.nativeLeft == 700 && canvas.nativeWidth == 80
                && canvas.nativeTop == 0 && canvas.nativeHeight == 48,
                "landscape row: native switch over the track's place, the row's height");
        check((canvas.nativeFlags & Gfx.CONTROL_CHECKED) == 0 && canvas.nativeValue == 0
                && (canvas.nativeFlags & Gfx.CONTROL_ENABLED) != 0,
                "thumb at the track's start is off");
        check(control.ownDraws == 0 && track.draws == 0 && thumb.draws == 0,
                "SwitchCompat's track and thumb are not drawn");
        check(button.draws == 1 && canvas.order.equals("BN"),
                "CompoundButton's part drawn once, before the native switch: " + canvas.order);

        thumb.setBounds(748, 8, 780, 40);
        canvas = draw(style, control);
        check((canvas.nativeFlags & Gfx.CONTROL_CHECKED) != 0 && canvas.nativeValue == 1, "thumb at the end is on");
        thumb.setBounds(730, 8, 762, 40);
        canvas = draw(style, control);
        check((canvas.nativeFlags & Gfx.CONTROL_CHECKED) != 0 && canvas.nativeValue > 0.5f && canvas.nativeValue < 1,
                "a dragged thumb past the middle is on");

        control.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        track.setBounds(20, 8, 100, 40);
        thumb.setBounds(20, 8, 52, 40);
        canvas = draw(style, control);
        check(canvas.nativeLeft == 20 && (canvas.nativeFlags & Gfx.CONTROL_CHECKED) != 0 && canvas.nativeValue == 1,
                "RTL: the thumb at the track's left is on");
        control.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);

        control.layout(0, 0, 360, 48);
        track.setBounds(260, 8, 340, 40);
        thumb.setBounds(0, 0, 0, 0);
        control.setChecked(true);
        canvas = draw(style, control);
        check(canvas.nativeLeft == 260 && canvas.nativeWidth == 80
                && (canvas.nativeFlags & Gfx.CONTROL_CHECKED) != 0,
                "portrait row; without a thumb place the checked state decides");
        control.setChecked(false);
        track.setBounds(260, 8, 400, 40);
        thumb.setBounds(260, 8, 292, 40);
        canvas = draw(style, control);
        check(canvas.nativeLeft == 260 && canvas.nativeWidth == 100, "the switch is kept inside the view");

        control.setEnabled(false);
        control.setPressed(true);
        canvas = draw(style, control);
        check((canvas.nativeFlags & Gfx.CONTROL_ENABLED) == 0 && (canvas.nativeFlags & Gfx.CONTROL_ACTIVE) != 0,
                "disabled and pressed reach the native switch");
        control.setPressed(false);
        control.setEnabled(true);

        canvas = new RecordingCanvas();
        canvas.acceptsNative = false;
        button.draws = 0;
        style.callback(new Object[] { control, canvas });
        check(canvas.circles == 1 && track.draws == 0 && thumb.draws == 0 && button.draws == 1,
                "outside the native scene the Silica-style fallback replaces track and thumb");

        track.setBounds(0, 0, 0, 0);
        thumb.setBounds(0, 0, 0, 0);
        button.draws = 0;
        canvas = draw(style, control);
        check(canvas.nativeCalls == 0 && control.ownDraws == 1 && button.draws == 1 && track.draws == 1,
                "no switch place: SwitchCompat draws itself, CompoundButton's part once");

        control.ownDraws = 0;
        button.draws = 0;
        track.draws = 0;
        track.setBounds(700, 8, 780, 40);
        thumb.setBounds(700, 8, 732, 40);
        control.layout(0, 0, 800, 48);
        control.mShowText = true;
        canvas = draw(style, control);
        check(canvas.nativeCalls == 0 && control.ownDraws == 1 && button.draws == 1 && track.draws == 1,
                "on/off text inside the thumb keeps SwitchCompat's drawing");
        control.mShowText = false;

        SwitchCompatStyle shrunkStyle = style(ShrunkSwitchCompat.class);
        ShrunkSwitchCompat shrunk = new ShrunkSwitchCompat(context);
        shrunk.layout(0, 0, 800, 48);
        TestDrawable first = new TestDrawable("T"), second = new TestDrawable("H");
        first.setBounds(700, 8, 780, 40);
        second.setBounds(748, 8, 780, 40);
        shrunk.a = first;
        shrunk.b = second;
        canvas = draw(shrunkStyle, shrunk);
        check(canvas.nativeCalls == 1 && (canvas.nativeFlags & Gfx.CONTROL_CHECKED) != 0 && shrunk.ownDraws == 0,
                "renamed fields in either order: the wider one is the track");
        shrunk.c = new StaticLayout("ON", new TextPaint(), 40, Layout.Alignment.ALIGN_NORMAL, 1, 0, false);
        canvas = draw(shrunkStyle, shrunk);
        check(canvas.nativeCalls == 0 && shrunk.ownDraws == 1, "without getShowText an on/off layout keeps Android");
        System.out.println("SwitchCompatStyleTest: ok");
    }
}
