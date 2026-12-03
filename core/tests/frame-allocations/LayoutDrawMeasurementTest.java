package android.text;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.text.style.AlignmentSpan;
import android.text.style.BackgroundColorSpan;
import android.text.style.LeadingMarginSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.ReplacementSpan;
import megler.Gfx;

public final class LayoutDrawMeasurementTest {
    private static final boolean BASELINE = Boolean.getBoolean("text.draw.baseline");
    private static int checks;
    private static volatile int sink;

    private static void check(boolean ok, String message) {
        checks++;
        if (!ok) throw new AssertionError(message);
    }

    private static final class TestLayout extends Layout {
        private final int end, ellStart, ellCount;
        TestLayout(CharSequence text, TextPaint paint, Alignment align, int ellStart, int ellCount) {
            super(text, paint, 240, align, 1, 0);
            end = text.length(); this.ellStart = ellStart; this.ellCount = ellCount;
        }
        public int getLineCount() { return 1; }
        public int getLineStart(int line) { return line == 0 ? 0 : end; }
        public int getLineTop(int line) { return line == 0 ? 0 : 32; }
        public int getLineDescent(int line) { return 6; }
        public int getParagraphDirection(int line) { return DIR_LEFT_TO_RIGHT; }
        public boolean getLineContainsTab(int line) { return false; }
        public Directions getLineDirections(int line) { return DIRS_ALL_LEFT_TO_RIGHT; }
        public int getTopPadding() { return 0; }
        public int getBottomPadding() { return 0; }
        public int getEllipsisStart(int line) { return ellStart; }
        public int getEllipsisCount(int line) { return ellCount; }
        public int getEllipsizedWidth() { return 240; }
    }

    private static String draw(CharSequence text, Layout.Alignment align, int ellStart, int ellCount, TextPaint paint, int expectedMeasures) {
        Canvas c = new Canvas();
        TestLayout layout = new TestLayout(text, paint, align, ellStart, ellCount);
        Gfx.measureCalls = Gfx.drawCalls = 0;
        layout.drawText(c, 0, 1);
        int measures = Gfx.measureCalls;
        check(Gfx.drawCalls > 0, "text must be shaped for drawing");
        if (!BASELINE && expectedMeasures >= 0) check(measures == expectedMeasures, "unexpected measurements for " + align + ": " + measures);
        return c.operations.toString();
    }

    public static void main(String[] args) {
        TextPaint paint = new TextPaint();
        paint.setTextSize(21);
        paint.setTextScaleX(1.15f);
        paint.setLetterSpacing(0.03f);
        String s = "Cafe\u0301 \ud83d\ude00 \u05e9\u05dc\u05d5\u05dd office";
        String normal = draw(s, Layout.Alignment.ALIGN_NORMAL, 0, 0, paint, 0);
        String left = draw(s, Layout.Alignment.ALIGN_LEFT, 0, 0, paint, 0);
        String center = draw(s, Layout.Alignment.ALIGN_CENTER, 0, 0, paint, 1);
        String right = draw(s, Layout.Alignment.ALIGN_RIGHT, 0, 0, paint, 1);
        String opposite = draw(s, Layout.Alignment.ALIGN_OPPOSITE, 0, 0, paint, 1);
        check(normal.equals(left), "normal and left draw identically");
        check(center.equals(normal.replace(":0.0:26.0:", ":" + ((240 - paint.measureText(s)) / 2f) + ":26.0:")), "center placement uses shaped width");
        check(right.equals(opposite), "right and opposite draw identically");
        String ellipsis = draw(s, Layout.Alignment.ALIGN_NORMAL, 4, s.length() - 4, paint, 1);
        SpannableStringBuilder styled = new SpannableStringBuilder(s);
        styled.setSpan(new RelativeSizeSpan(1.5f), 0, 5, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        String styledBefore = draw(styled, Layout.Alignment.ALIGN_NORMAL, 0, 0, paint, 4);
        styled.removeSpan(styled.getSpans(0, styled.length(), RelativeSizeSpan.class)[0]);
        String styledAfter = draw(styled, Layout.Alignment.ALIGN_NORMAL, 0, 0, paint, 2);
        check(!styledBefore.equals(styledAfter), "span removal changes output");
        SpannableStringBuilder decorated = new SpannableStringBuilder("foo bar");
        decorated.setSpan(new AlignmentSpan.Standard(Layout.Alignment.ALIGN_RIGHT), 0, decorated.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        decorated.setSpan(new LeadingMarginSpan.Standard(7), 0, decorated.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        decorated.setSpan(new BackgroundColorSpan(0xffabc123), 0, 3, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        decorated.setSpan(new ReplacementSpan() {
            public int getSize(Paint p, CharSequence t, int start, int end, Paint.FontMetricsInt fm) { return 12; }
            public void draw(Canvas c, CharSequence t, int start, int end, float x, int top, int y, int bottom, Paint p) {
                c.drawRect(x, top, x + 12, bottom, p);
            }
        }, 4, 7, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        String decoratedResult = draw(decorated, Layout.Alignment.ALIGN_NORMAL, 0, 0, paint, -1);
        check(decoratedResult.contains("rect:"), "background and replacement spans drawn");
        StringBuilder mutable = new StringBuilder(s);
        String mutableBefore = draw(mutable, Layout.Alignment.ALIGN_LEFT, 0, 0, paint, 0);
        mutable.replace(0, 4, "Music");
        String mutableAfter = draw(mutable, Layout.Alignment.ALIGN_LEFT, 0, 0, paint, 0);
        check(!mutableBefore.equals(mutableAfter), "mutable text is read each draw");
        Canvas clipped = new Canvas(); clipped.clipped = true; clipped.clip.set(0, 100, 240, 200);
        Gfx.measureCalls = Gfx.drawCalls = 0;
        new TestLayout(s, paint, Layout.Alignment.ALIGN_LEFT, 0, 0).drawText(clipped, 0, 1);
        check(Gfx.measureCalls == 0 && Gfx.drawCalls == 0 && clipped.operations.isEmpty(), "clipped text is skipped");
        System.out.println("semantic=" + normal + "|" + center + "|" + right + "|" + ellipsis + "|" + styledBefore + "|" + styledAfter + "|" + decoratedResult + "|" + mutableAfter);

        TestLayout bench = new TestLayout(s, paint, Layout.Alignment.ALIGN_NORMAL, 0, 0);
        Canvas canvas = new Canvas();
        for (int i = 0; i < 10000; i++) { bench.drawText(canvas, 0, 1); canvas.operations.clear(); }
        Gfx.measureCalls = Gfx.drawCalls = 0;
        long start = System.nanoTime();
        for (int i = 0; i < 20000; i++) { bench.drawText(canvas, 0, 1); sink = canvas.operations.size(); canvas.operations.clear(); }
        double micros = (System.nanoTime() - start) / 1000.0 / 20000;
        System.out.printf("normal draw: %.2f us/draw, measureCalls=%d drawShapes=%d%n", micros, Gfx.measureCalls, Gfx.drawCalls);
        if (!BASELINE) check(Gfx.measureCalls == 0 && Gfx.drawCalls == 20000, "plain draws must not shape twice");
        System.out.println("checks=" + checks + (BASELINE ? " baseline" : " optimized"));
    }
}
