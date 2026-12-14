package android.widget;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import java.util.ArrayList;

public final class AuroraControlStyleTest {
    private static final class Operation {
        final String kind;
        final float left, top, right, bottom;
        final int color;
        final Paint.Style style;
        final ColorFilter filter;
        Operation(String kind, float left, float top, float right, float bottom, Paint p) {
            this.kind = kind;
            this.left = left;
            this.top = top;
            this.right = right;
            this.bottom = bottom;
            color = p.getColor();
            style = p.getStyle();
            filter = p.getColorFilter();
        }
    }

    private static final class RecordingCanvas extends Canvas {
        final ArrayList<Operation> operations = new ArrayList<>();
        boolean acceptsFallback, acceptsNative;
        int begins, ends, flags, kind, color;
        float fallbackHigh, fallbackLow;
        @Override public boolean beginAuroraNativeFallback(int kind, float l, float t, float w, float h,
                                                           float value, float secondary, int state, int color) {
            this.kind = kind;
            this.color = color;
            begins++;
            flags = state;
            fallbackHigh = value;
            fallbackLow = secondary;
            return acceptsFallback;
        }
        @Override public void endAuroraNativeFallback() { ends++; }
        @Override public boolean drawAuroraNativeControl(int kind, float l, float t, float w, float h,
                                                         float value, float secondary, int state, int color) {
            this.kind = kind;
            this.flags = state;
            this.color = color;
            return acceptsNative;
        }
        @Override public void drawCircle(float x, float y, float radius, Paint p) {
            operations.add(new Operation("circle", x - radius, y - radius, x + radius, y + radius, p));
        }
        @Override public void drawLine(float x1, float y1, float x2, float y2, Paint p) {
            operations.add(new Operation("line", x1, y1, x2, y2, p));
        }
        @Override public void drawRoundRect(float l, float t, float r, float b, float rx, float ry, Paint p) {
            operations.add(new Operation("round", l, t, r, b, p));
        }
        @Override public void drawRect(float l, float t, float r, float b, Paint p) {
            operations.add(new Operation("rect", l, t, r, b, p));
        }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        RecordingCanvas c = new RecordingCanvas();
        int accent = 0xff0063b1;
        check(AuroraControlStyle.drawSwitch(c, p, 10, 0, 52, 32, 1, 0, true, false,
                accent, 0xffeeeeee), "unchecked switch");
        Operation ring = c.operations.get(0);
        check(c.operations.size() == 1 && ring.kind.equals("circle") && ring.style == Paint.Style.STROKE
                && ring.color == 0xffeeeeee && ring.left >= 10 && ring.right <= 62, "unchecked outline and bounds");

        c.operations.clear();
        AuroraControlStyle.drawSwitch(c, p, 10, 0, 52, 32, 1, 1, true, false, accent, 0xffeeeeee);
        check(c.operations.size() == 3 && c.operations.get(0).color == accent
                && c.operations.get(0).style == Paint.Style.FILL && c.operations.get(1).kind.equals("line")
                && c.operations.get(1).color == 0xffffffff, "checked disk and contrasting mark");
        check(p.getStyle() == Paint.Style.FILL && p.getStrokeCap() == Paint.Cap.BUTT, "paint restored");

        c.operations.clear();
        AuroraControlStyle.drawSwitch(c, p, 0, 0, 30, 30, 1, 0, true, true, accent, 0xffffffff);
        check(c.operations.get(0).color == accent, "highlighted unchecked outline");
        c.operations.clear();
        AuroraControlStyle.drawSwitch(c, p, 0, 0, 30, 30, 1, 1, false, false, accent, 0xffffffff);
        check(c.operations.get(0).color == 0x66ffffff && c.operations.get(1).color == 0x66000000,
                "disabled disk and mark");
        c.operations.clear();
        check(!AuroraControlStyle.drawSwitch(c, p, 0, 0, 0, 30, 1, 1, true, false, accent, 0xffffffff)
                && c.operations.isEmpty(), "empty switch");

        check(AuroraControlStyle.drawCheckMark(c, p, 10, 4, 24, 32, 1, false, true, accent, 0xffffffff),
                "unchecked list mark");
        check(c.operations.size() == 2 && c.operations.get(0).color == 0x59ffffff
                && c.operations.get(0).left >= 10 && c.operations.get(1).right <= 34,
                "unchecked mark is dim and contained");
        c.operations.clear();
        AuroraControlStyle.drawCheckMark(c, p, 10, 4, 24, 32, 1, true, true, accent, 0xffffffff);
        check(c.operations.size() == 2 && c.operations.get(0).color == accent, "checked mark uses accent");
        c.operations.clear();
        AuroraControlStyle.drawCheckMark(c, p, 10, 4, 24, 32, 1, true, false, accent, 0xffffffff);
        check(c.operations.get(0).color == 0x660063b1 && p.getStyle() == Paint.Style.FILL
                && p.getStrokeCap() == Paint.Cap.BUTT, "disabled mark and restored paint");
        c.operations.clear();
        check(!AuroraControlStyle.drawCheckMark(c, p, 0, 0, 0, 32, 1, true, true, accent, 0xffffffff)
                && c.operations.isEmpty(), "empty list mark falls back");

        c.operations.clear();
        check(AuroraControlStyle.drawProgress(c, p, 100, 12, 1, 0.25f, 0.75f, true, accent, 0xffffffff),
                "progress");
        check(c.operations.size() == 3 && c.operations.get(0).color == 0x33ffffff
                && c.operations.get(0).top == 3 && c.operations.get(0).bottom == 9
                && c.operations.get(1).right == 75 && c.operations.get(2).right == 25
                && c.operations.get(2).color == accent, "track and progress bounds");

        c.operations.clear();
        AuroraControlStyle.drawProgress(c, p, 100, 4, 1, 2, -1, false, accent, 0xff000000);
        check(c.operations.size() == 2 && c.operations.get(0).color == 0x14000000
                && c.operations.get(1).right == 100 && c.operations.get(1).color == 0x660063b1,
                "clamping, dark foreground and disabled alpha");
        c.operations.clear();
        check(!AuroraControlStyle.drawProgress(c, p, 0, 4, 1, 1, 0, true, accent, 0xffffffff)
                && c.operations.isEmpty(), "empty progress");

        c.operations.clear();
        check(AuroraControlStyle.drawSeekBar(c, p, 12, 76, 20, 24, 24, 1, 0.5f, 0.9f,
                true, false, accent, 0xffffffff), "seek bar");
        check(c.operations.size() == 4 && c.operations.get(0).left == 62
                && c.operations.get(1).left == 62 && c.operations.get(1).right > 62
                && c.operations.get(2).left == 12 && c.operations.get(2).right == 38
                && c.operations.get(3).kind.equals("circle") && c.operations.get(3).style == Paint.Style.STROKE
                && c.operations.get(3).left >= 38 && c.operations.get(3).right <= 62,
                "slider geometry, secondary progress and hollow thumb");
        c.operations.clear();
        AuroraControlStyle.drawSeekBar(c, p, 12, 76, 20, 24, 24, 1, 0, 0,
                false, true, accent, 0xffffffff);
        check((c.operations.get(c.operations.size() - 1).color >>> 24) == 102,
                "disabled slider thumb");
        c.operations.clear();
        check(!AuroraControlStyle.drawSeekBar(c, p, 12, 0, 20, 24, 24, 1, 0, 0,
                true, false, accent, 0xffffffff) && c.operations.isEmpty(), "empty slider");

        c.operations.clear();
        ColorDrawable buttonBackground = new ColorDrawable(0x80445566);
        buttonBackground.setBounds(0, 0, 120, 40);
        check(!AuroraControlStyle.drawButton(c, buttonBackground, 120, 40, true, false, accent)
                && c.operations.isEmpty() && c.ends == 0, "unavailable native button leaves background to View");
        c.acceptsFallback = true;
        check(AuroraControlStyle.drawButton(c, buttonBackground, 120, 40, true, true, accent)
                && c.operations.size() == 1 && c.ends == 1 &&
                (c.flags & megler.Gfx.CONTROL_ENABLED) != 0 &&
                (c.flags & megler.Gfx.CONTROL_ACTIVE) != 0 &&
                (c.flags & megler.Gfx.CONTROL_FALLBACK_COLOR) != 0 &&
                c.fallbackHigh == 0x8044 && c.fallbackLow == 0x5566 &&
                c.operations.get(0).color == 0x80445566,
                "button records Android background with native pressed state");
        c.operations.clear();
        buttonBackground.setBounds(0, 0, 40, 100);
        check(AuroraControlStyle.drawButton(c, buttonBackground, 40, 100, false, false, accent)
                && c.operations.size() == 1 && c.ends == 2 &&
                c.flags == megler.Gfx.CONTROL_FALLBACK_COLOR,
                "disabled button retains its portrait fallback");
        c.operations.clear();
        buttonBackground.setBounds(0, 0, 160, 40);
        check(AuroraControlStyle.drawButton(c, buttonBackground, 160, 40, true, false, accent)
                && c.operations.size() == 1 && c.ends == 3,
                "landscape button retains its fallback");
        Drawable customBackground = new Drawable() {
            @Override public void draw(Canvas canvas) { canvas.drawRect(0, 0, 10, 10, p); }
        };
        c.operations.clear();
        int before = c.begins;
        check(!AuroraControlStyle.drawButton(c, customBackground, 40, 40, true, false, accent)
                && c.begins == before && c.operations.isEmpty(),
                "unknown drawable is left to View");
        customBackground.draw(c);
        check(c.operations.size() == 1, "custom background content stays visible");
        ColorDrawable customColor = new ColorDrawable(0xff000000) {
            @Override public void draw(Canvas canvas) { canvas.drawRect(0, 0, 5, 5, p); }
        };
        check(!AuroraControlStyle.drawButton(c, customColor, 40, 40, true, false, accent)
                && c.begins == before, "custom color drawable subclass stays Android-drawn");
        buttonBackground.setTint(0xff00ff00);
        c.operations.clear();
        c.acceptsNative = true;
        check(AuroraControlStyle.drawButton(c, buttonBackground, 40, 40, true, false, accent)
                && c.begins == before && c.kind == megler.Gfx.CONTROL_BUTTON
                && c.flags == megler.Gfx.CONTROL_ENABLED && c.operations.isEmpty(),
                "tinted button uses native control without recording a background");
        buttonBackground.setTintList(null);
        buttonBackground.setColorFilter(new PorterDuffColorFilter(0xff00ff00, PorterDuff.Mode.SRC_IN));
        c.operations.clear();
        check(AuroraControlStyle.drawButton(c, buttonBackground, 40, 40, true, true, accent)
                && c.begins == before && (c.flags & megler.Gfx.CONTROL_ACTIVE) != 0
                && c.operations.isEmpty(), "filtered button uses native control");
        c.acceptsNative = false;
        buttonBackground.clearColorFilter();
        buttonBackground.setBounds(0, 0, 40, 40);
        StateListDrawable selector = new StateListDrawable();
        selector.addState(new int[] { android.R.attr.state_pressed }, new ColorDrawable(0xff112233));
        selector.addState(new int[] {}, new ColorDrawable(0xff334455));
        selector.setBounds(0, 0, 40, 40);
        selector.setState(new int[] { android.R.attr.state_pressed });
        c.operations.clear();
        check(AuroraControlStyle.drawButton(c, selector, 40, 40, true, true, accent)
                && c.operations.size() == 1 && c.operations.get(0).color == 0xff112233,
                "selected solid state records its own Android fallback");
        selector.setState(new int[] {});
        c.operations.clear();
        check(AuroraControlStyle.drawButton(c, selector, 40, 40, true, false, accent)
                && c.operations.size() == 1 && c.operations.get(0).color == 0xff334455,
                "state changes use the current background");
        StateListDrawable imageSelector = new StateListDrawable();
        imageSelector.addState(new int[] {}, customBackground);
        imageSelector.setBounds(0, 0, 40, 40);
        before = c.begins;
        check(!AuroraControlStyle.drawButton(c, imageSelector, 40, 40, true, false, accent)
                && c.begins == before, "unknown selected background is preserved");
        GradientDrawable rounded = new GradientDrawable();
        rounded.setColor(0x80445566);
        rounded.setCornerRadius(7);
        rounded.setBounds(0, 0, 40, 40);
        c.operations.clear();
        check(AuroraControlStyle.drawButton(c, rounded, 40, 40, true, false, accent)
                && c.operations.size() == 1 && c.operations.get(0).kind.equals("round")
                && c.color == 0x80445566 && c.fallbackHigh == 7
                && (c.flags & megler.Gfx.CONTROL_FALLBACK_SHAPE) != 0,
                "rounded solid background records its exact shape fallback");
        rounded.setStroke(2, 0xff000000);
        c.operations.clear();
        before = c.begins;
        check(!AuroraControlStyle.drawButton(c, rounded, 40, 40, true, false, accent)
                && c.begins == before, "stroked background remains Android-drawn");
        rounded.setStroke(0, 0xff000000);
        rounded.setCornerRadii(new float[] { 1, 1, 2, 2, 3, 3, 4, 4 });
        check(!AuroraControlStyle.drawButton(c, rounded, 40, 40, true, false, accent)
                && c.begins == before, "individual corner radii remain Android-drawn");
        rounded.setCornerRadius(7);
        rounded.setColors(new int[] { 0xff000000, 0xffffffff });
        check(!AuroraControlStyle.drawButton(c, rounded, 40, 40, true, false, accent)
                && c.begins == before, "gradient background remains Android-drawn");
        GradientDrawable tintOnly = new GradientDrawable();
        tintOnly.setBounds(0, 0, 40, 40);
        tintOnly.setColorFilter(new PorterDuffColorFilter(accent, PorterDuff.Mode.SRC_IN));
        c.operations.clear();
        tintOnly.draw(c);
        check(c.operations.size() == 1 && c.operations.get(0).kind.equals("rect")
                && c.operations.get(0).filter != null,
                "tint-only shape uses framework overlay drawing");
        c.operations.clear();
        check(!AuroraControlStyle.drawButton(c, buttonBackground, 0, 20, true, false, accent)
                && c.operations.isEmpty(), "empty button");

        c.operations.clear();
        check(AuroraControlStyle.drawTextField(c, p, 120, 40, 1, true, false, 0xffeeeeee, accent),
                "text field underline");
        check(c.operations.size() == 1 && c.operations.get(0).kind.equals("rect")
                && c.kind == megler.Gfx.CONTROL_TEXT_FIELD
                && (c.flags & megler.Gfx.CONTROL_FALLBACK_UNDERLINE) != 0
                && c.fallbackHigh == 8 && c.fallbackLow == 1
                && c.operations.get(0).color == 0xcceeeeee
                && c.operations.get(0).top == 39 && c.operations.get(0).bottom == 40
                && c.operations.get(0).left == 8 && c.operations.get(0).right == 112, "unfocused text field inset");
        c.operations.clear();
        AuroraControlStyle.drawTextField(c, p, 40, 100, 1, true, true, 0xffeeeeee, accent);
        check(c.operations.get(0).kind.equals("rect") && c.operations.get(0).color == 0xcc0063b1
                && c.operations.get(0).top == 98
                && c.operations.get(0).left == 8 && c.operations.get(0).right == 32, "focused text field accent and portrait bounds");
        c.operations.clear();
        AuroraControlStyle.drawTextField(c, p, 40, 20, 1, false, false, 0xffeeeeee, accent);
        check(c.operations.get(0).color == 0x52eeeeee, "disabled text field opacity");
        c.operations.clear();
        check(!AuroraControlStyle.drawTextField(c, p, 0, 20, 1, true, false, 0xffeeeeee, accent)
                && c.operations.isEmpty(), "empty text field");

        c.operations.clear();
        check(AuroraControlStyle.drawSpinner(c, p, 100, 40, 24, 1, false, true, false, 0xffeeeeee, accent),
                "spinner indicator");
        check(c.operations.size() == 2 && c.operations.get(0).kind.equals("line")
                && c.operations.get(0).left >= 76 && c.operations.get(1).right <= 100
                && c.operations.get(0).color == 0xffeeeeee,
                "spinner indicator stays in existing padding");
        c.operations.clear();
        AuroraControlStyle.drawSpinner(c, p, 100, 40, 24, 1, false, true, true, 0xffeeeeee, accent);
        check(c.operations.size() == 3 && c.operations.get(0).color == 0x1a0063b1
                && c.operations.get(1).color == accent, "highlighted spinner");
        c.operations.clear();
        check(!AuroraControlStyle.drawSpinner(c, p, 100, 40, 4, 1, false, true, false, 0xffeeeeee, accent)
                && c.operations.isEmpty(), "insufficient padding keeps original spinner");
        AuroraControlStyle.drawSpinner(c, p, 100, 40, 24, 1, false, false, true, 0xffeeeeee, accent);
        check(c.operations.size() == 2 && c.operations.get(0).color == 0x66eeeeee,
                "disabled spinner ignores highlight and dims indicator");
        c.operations.clear();
        AuroraControlStyle.drawSpinner(c, p, 100, 40, 24, 1, true, true, false, 0xffeeeeee, accent);
        check(c.operations.size() == 2 && c.operations.get(0).left >= 0
                && c.operations.get(1).right <= 24, "RTL indicator uses the left-side slot");

        c.operations.clear();
        ColorFilter filter = new PorterDuffColorFilter(0xff12ab34, PorterDuff.Mode.SRC_IN);
        p.setColorFilter(filter);
        check(AuroraControlStyle.drawBusy(c, p, 40, 30, 0, true, accent), "busy indicator");
        check(c.operations.size() == 10, "busy dots");
        Operation first = c.operations.get(0);
        for (Operation op : c.operations) {
            check(op.kind.equals("circle") && op.left >= 0 && op.top >= 0
                    && op.right <= 40 && op.bottom <= 30 && (op.color & 0x00ffffff) == (accent & 0x00ffffff)
                    && op.filter == filter,
                    "busy dots stay within bounds and preserve tint");
        }
        c.operations.clear();
        AuroraControlStyle.drawBusy(c, p, 40, 30, 300, false, accent);
        check(c.operations.size() == 10 && c.operations.get(0).left != first.left
                && (c.operations.get(0).color >>> 24) < (first.color >>> 24), "busy animation and disabled state");
        c.operations.clear();
        check(!AuroraControlStyle.drawBusy(c, p, 40, 0, 0, true, accent)
                && c.operations.isEmpty(), "empty busy indicator");

        c.operations.clear();
        check(AuroraControlStyle.drawIndeterminate(c, p, 100, 8, 1, 1000, true, accent), "indeterminate bar");
        check(c.operations.size() == 2 && c.operations.get(0).left == 0 && c.operations.get(0).right == 100
                && c.operations.get(1).left == 25 && c.operations.get(1).right == 75
                && c.operations.get(1).color == accent && c.operations.get(1).filter == filter,
                "indeterminate segment, tint and filter");
        c.operations.clear();
        AuroraControlStyle.drawIndeterminate(c, p, 100, 8, 1, 1900, false, accent);
        check(c.operations.size() == 2 && c.operations.get(1).left >= 0 && c.operations.get(1).right == 100
                && c.operations.get(1).color == 0x660063b1, "clipped disabled indeterminate segment");
        c.operations.clear();
        check(!AuroraControlStyle.drawIndeterminate(c, p, 100, 0, 1, 0, true, accent)
                && c.operations.isEmpty(), "empty indeterminate bar");

        megler.Native.nativeUi = false;
        resetNativeUi();
        c.operations.clear();
        check(!AuroraControlStyle.drawSwitch(c, p, 10, 0, 52, 32, 1, 0, true, false, accent, 0xffeeeeee)
                && !AuroraControlStyle.drawCheckMark(c, p, 10, 4, 24, 32, 1, true, true, accent, 0xffffffff)
                && !AuroraControlStyle.drawProgress(c, p, 100, 12, 1, 0.25f, 0.75f, true, accent, 0xffffffff)
                && c.operations.isEmpty(), "Android elements only keeps Android drawing");
        megler.Native.nativeUi = true;
        resetNativeUi();
        check(AuroraControlStyle.drawSwitch(c, p, 10, 0, 52, 32, 1, 0, true, false, accent, 0xffeeeeee),
                "Aurora elements restored");
        System.out.println("AuroraControlStyleTest passed");
    }

    private static void resetNativeUi() {
        try {
            java.lang.reflect.Method reset = megler.NativeUi.class.getDeclaredMethod("reset");
            reset.setAccessible(true);
            reset.invoke(null);
        } catch (ReflectiveOperationException failure) {
            throw new AssertionError(failure);
        }
    }
}
