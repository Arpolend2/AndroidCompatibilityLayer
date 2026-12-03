package megler;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.view.View;
import android.widget.ProgressBar;
import java.lang.reflect.Constructor;
import java.util.ArrayList;

public final class ProgressIndicatorStyleTest {
    private static final class RecordingCanvas extends Canvas {
        boolean acceptsNative = true;
        int begins, ends, kind, flags;
        float left, top, width, height, value, secondary;
        String order = "";
        @Override public boolean beginAuroraNativeFallback(int kind, float l, float t, float w, float h,
                                                          float value, float secondary, int flags, int color) {
            if (!acceptsNative) return false;
            order += "[";
            begins++;
            this.kind = kind; this.flags = flags; this.value = value; this.secondary = secondary;
            left = l; top = t; width = w; height = h;
            return true;
        }
        @Override public void endAuroraNativeFallback() { ends++; order += "]"; }
    }

    private static final class TestDrawable extends Drawable {
        int draws;
        @Override public void draw(Canvas c) {
            draws++;
            if (c instanceof RecordingCanvas) ((RecordingCanvas) c).order += "D";
        }
    }

    /** Material's shape: the spec held as its abstract type, a Runnable, helpers, the drawables. */
    abstract static class BaseSpec { int trackThickness = 4; int[] indicatorColors = { 0 }; }
    /** 1.13's LinearProgressIndicatorSpec: three booleans, the inverse one known by name. */
    static final class LinearSpec extends BaseSpec {
        int indeterminateAnimationType, indicatorDirection, trackStopIndicatorSize;
        boolean drawHorizontallyInverse, useRelativeTrackInnerCornerRadius, hasInnerCornerRadius;
    }
    static final class CircularSpec extends BaseSpec { int indicatorSize = 40, indicatorInset; }
    static final class DurationProvider { boolean enabled; }
    abstract static class Callback { abstract void done(); }

    static class Base<S extends BaseSpec> extends ProgressBar {
        S spec;
        final Runnable delayedHide = new Runnable() { @Override public void run() {} };
        final DurationProvider provider = new DurationProvider();
        final Callback callback = new Callback() { boolean fired; @Override void done() { fired = true; } };
        final Drawable determinate = new TestDrawable(), indeterminate = new TestDrawable();
        int ownDraws;
        boolean fail;
        Base(Context c, S spec) {
            super(c, null, android.R.attr.progressBarStyleHorizontal);
            this.spec = spec;
        }
        @Override public Drawable getCurrentDrawable() { return isIndeterminate() ? indeterminate : determinate; }
        @Override protected synchronized void onDraw(Canvas canvas) {
            ownDraws++;
            if (fail) throw new IllegalStateException("drawing failed");
            int save = canvas.save();
            if (getPaddingLeft() != 0 || getPaddingTop() != 0) canvas.translate(getPaddingLeft(), getPaddingTop());
            getCurrentDrawable().draw(canvas);
            canvas.restoreToCount(save);
        }
    }

    /** R8 dropped getIndicatorDirection but kept the names. */
    static class Linear extends Base<LinearSpec> {
        Linear(Context c) { super(c, new LinearSpec()); }
    }

    static class Circular extends Base<CircularSpec> {
        Circular(Context c) { super(c, new CircularSpec()); }
        public int getIndicatorSize() { return spec.indicatorSize; }
    }

    static final class CustomLinear extends Linear {
        CustomLinear(Context c) { super(c); }
        @Override protected synchronized void onDraw(Canvas canvas) { super.onDraw(canvas); }
    }

    /** Material up to 1.12, renamed by R8: the spec's one boolean is the inverse track. */
    static final class RenamedSpec extends BaseSpec { int a, b; boolean c; }
    static final class RenamedLinear extends Base<RenamedSpec> {
        RenamedLinear(Context c) { super(c, new RenamedSpec()); }
    }

    /** 1.13 renamed: several booleans and no getIndicatorDirection, so the direction is unknown. */
    static final class AmbiguousSpec extends BaseSpec { int indicatorDirection; boolean a, b; }
    static final class AmbiguousLinear extends Base<AmbiguousSpec> {
        AmbiguousLinear(Context c) { super(c, new AmbiguousSpec()); }
    }

    /** getIndicatorDirection kept: Material's own formula with the layout direction decides, the spec is not read. */
    static final class DirectionLinear extends Base<LinearSpec> {
        DirectionLinear(Context c) { super(c, new LinearSpec()); }
        public int getIndicatorDirection() { return spec.indicatorDirection; }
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

    private static ProgressIndicatorStyle style(Class<?> linear, Class<?> circular) {
        ArrayList<ProgressIndicatorStyle> styles = ProgressIndicatorStyle.schema(linear, circular);
        check(styles != null && styles.size() == 1, "one inherited onDraw, one hook");
        ProgressIndicatorStyle style = styles.get(0);
        style.original = style.onDraw;
        style.original.setAccessible(true);
        return style;
    }

    private static RecordingCanvas draw(ProgressIndicatorStyle style, View view, boolean accepts) throws Throwable {
        RecordingCanvas canvas = new RecordingCanvas();
        canvas.acceptsNative = accepts;
        check(style.callback(new Object[] { view, canvas }) == null, "onDraw is void");
        check(canvas.begins == canvas.ends, "every native fallback ends: " + canvas.order);
        return canvas;
    }

    private static int draws(Drawable drawable) { return ((TestDrawable) drawable).draws; }

    public static void main(String[] args) throws Throwable {
        android.os.Looper.prepareMainLooper();
        Context context = context();

        check(ProgressIndicatorStyle.schema(null, null) == null, "no Material indicator, nothing hooked");
        check(ProgressIndicatorStyle.schema(View.class, null) == null, "a class without onDraw below ProgressBar is kept");
        ProgressIndicatorStyle style = style(Linear.class, Circular.class);
        check(style.onDraw.getDeclaringClass() == Base.class && style.linear == Linear.class
                && style.circular == Circular.class, "BaseProgressIndicator's onDraw serves both indicators");

        Linear linear = new Linear(context);
        linear.setIndeterminate(false);
        linear.setMax(200);
        linear.setProgress(50);
        linear.setPadding(16, 4, 16, 4);
        linear.layout(0, 0, 800, 12);
        linear.determinate.setBounds(0, 0, 768, 4);
        linear.indeterminate.setBounds(0, 0, 768, 4);
        check(!linear.isIndeterminate() && linear.getProgress() == 50, "determinate fake indicator");
        RecordingCanvas canvas = draw(style, linear, true);
        check(canvas.begins == 1 && canvas.kind == Gfx.CONTROL_WIDGET_PROGRESS && canvas.left == 16 && canvas.top == 4
                && canvas.width == 768 && canvas.height == 4 && canvas.value == 0.25f && canvas.secondary == 0
                && canvas.flags == Gfx.CONTROL_ENABLED,
                "landscape linear: Silica ProgressBar over the content box with the progress fraction");
        check(canvas.order.equals("[D]") && linear.ownDraws == 1,
                "Material's drawing stays inside the fallback for the host to replace: " + canvas.order);

        linear.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        canvas = draw(style, linear, true);
        check(canvas.begins == 1, "RTL layout without an inverse track stays native (the spec decides)");
        linear.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);

        linear.setIndeterminate(true);
        canvas = draw(style, linear, true);
        check(canvas.begins == 1 && canvas.kind == Gfx.CONTROL_WIDGET_PROGRESS && canvas.value == 0
                && canvas.flags == (Gfx.CONTROL_ENABLED | Gfx.CONTROL_ACTIVE) && draws(linear.indeterminate) == 1,
                "indeterminate linear: running Silica ProgressBar");
        linear.setIndeterminate(false);

        linear.setEnabled(false);
        canvas = draw(style, linear, true);
        check(canvas.flags == 0, "disabled reaches the native control");
        linear.setEnabled(true);

        linear.spec.drawHorizontallyInverse = true;
        int before = draws(linear.determinate);
        canvas = draw(style, linear, true);
        check(canvas.begins == 0 && draws(linear.determinate) == before + 1,
                "a track drawn right to left keeps Material's drawing");
        linear.spec.drawHorizontallyInverse = false;

        linear.determinate.setVisible(false, false);
        canvas = draw(style, linear, true);
        check(canvas.begins == 0 && linear.ownDraws > 0, "a hidden indicator shows nothing native");
        linear.determinate.setVisible(true, false);

        linear.determinate.setBounds(0, 0, 0, 0);
        canvas = draw(style, linear, true);
        check(canvas.begins == 0, "empty drawable bounds: nothing native");
        linear.determinate.setBounds(0, 0, 768, 4);

        before = draws(linear.determinate);
        canvas = draw(style, linear, false);
        check(canvas.begins == 0 && canvas.ends == 0 && draws(linear.determinate) == before + 1,
                "outside the native scene Material draws itself");

        linear.layout(0, 0, 32, 8);
        canvas = draw(style, linear, true);
        check(canvas.begins == 0, "no content box: nothing native");
        linear.layout(0, 0, 800, 12);

        linear.fail = true;
        RecordingCanvas failing = new RecordingCanvas();
        try {
            style.callback(new Object[] { linear, failing });
            check(false, "the drawing's failure reaches the caller");
        } catch (IllegalStateException expected) {
            check(failing.begins == 1 && failing.ends == 1, "a failing drawing still ends the native fallback");
        }
        linear.fail = false;

        Circular circular = new Circular(context);
        circular.setIndeterminate(false);
        circular.setProgress(40);
        circular.layout(0, 0, 120, 80);
        circular.determinate.setBounds(0, 0, 120, 80);
        circular.indeterminate.setBounds(0, 0, 120, 80);
        canvas = draw(style, circular, true);
        check(canvas.begins == 1 && canvas.kind == Gfx.CONTROL_WIDGET_PROGRESS_CIRCLE && canvas.width == 40
                && canvas.height == 40 && canvas.left == 40 && canvas.top == 20 && canvas.value == 0.4f
                && canvas.secondary == 0 && canvas.order.equals("[D]"),
                "landscape determinate circle: Silica ProgressCircle of the indicator's size, centred");

        circular.spec.indicatorSize = 200;
        circular.setPadding(0, 8, 0, 8);
        circular.layout(0, 0, 48, 112);
        canvas = draw(style, circular, true);
        check(canvas.width == 48 && canvas.height == 48 && canvas.left == 0 && canvas.top == 32,
                "portrait: the circle is kept inside the content box");

        circular.setIndeterminate(true);
        float density = circular.getResources().getDisplayMetrics().density;
        canvas = draw(style, circular, true);
        check(canvas.begins == 1 && canvas.kind == Gfx.CONTROL_WIDGET_BUSY && canvas.secondary == 1
                && Math.abs(canvas.value - 48 / (density > 0 ? density : 1)) < 0.001f
                && (canvas.flags & Gfx.CONTROL_ACTIVE) != 0 && draws(circular.indeterminate) == 1,
                "indeterminate circle: Silica BusyIndicator sized in dp");

        CustomLinear custom = new CustomLinear(context);
        custom.layout(0, 0, 800, 12);
        custom.determinate.setBounds(0, 0, 800, 12);
        canvas = draw(style, custom, true);
        check(canvas.begins == 0 && custom.ownDraws == 1, "a subclass drawing around Material's keeps Android");

        ProgressIndicatorStyle renamedStyle = style(RenamedLinear.class, null);
        RenamedLinear renamed = new RenamedLinear(context);
        renamed.layout(0, 0, 800, 12);
        renamed.determinate.setBounds(0, 0, 800, 12);
        canvas = draw(renamedStyle, renamed, true);
        check(canvas.begins == 1, "renamed spec, left to right: native");
        renamed.spec.c = true;
        canvas = draw(renamedStyle, renamed, true);
        check(canvas.begins == 0 && draws(renamed.determinate) == 2, "renamed spec's one boolean marks the inverse track");

        ProgressIndicatorStyle ambiguousStyle = style(AmbiguousLinear.class, null);
        AmbiguousLinear ambiguous = new AmbiguousLinear(context);
        ambiguous.layout(0, 0, 800, 12);
        ambiguous.determinate.setBounds(0, 0, 800, 12);
        canvas = draw(ambiguousStyle, ambiguous, true);
        check(canvas.begins == 0 && draws(ambiguous.determinate) == 1, "unknown direction keeps Material's drawing");

        ProgressIndicatorStyle directionStyle = style(DirectionLinear.class, null);
        DirectionLinear direction = new DirectionLinear(context);
        direction.layout(0, 0, 800, 12);
        direction.determinate.setBounds(0, 0, 800, 12);
        direction.spec.drawHorizontallyInverse = true;
        canvas = draw(directionStyle, direction, true);
        check(canvas.begins == 1, "left to right by getIndicatorDirection is native");
        direction.spec.indicatorDirection = 1;
        canvas = draw(directionStyle, direction, true);
        check(canvas.begins == 0, "right to left by getIndicatorDirection keeps Android");
        direction.spec.indicatorDirection = 2;
        canvas = draw(directionStyle, direction, true);
        check(canvas.begins == 1, "start to end in LTR is native");
        direction.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);
        canvas = draw(directionStyle, direction, true);
        check(canvas.begins == 0, "start to end in RTL keeps Android");
        direction.spec.indicatorDirection = 3;
        canvas = draw(directionStyle, direction, true);
        check(canvas.begins == 1, "end to start in RTL is native");

        ProgressBar plain = new ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal);
        plain.layout(0, 0, 800, 12);
        check(!style.begin(plain, new RecordingCanvas()), "a framework ProgressBar is not a Material indicator");
        System.out.println("ProgressIndicatorStyleTest: ok");
    }
}
