package android.text;

import android.text.style.RelativeSizeSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.ReplacementSpan;
import android.graphics.Canvas;
import android.graphics.Paint;
import java.lang.management.ManagementFactory;
import java.util.ArrayList;
import java.util.Random;

public final class SpannableTextSnapshotTest {
    private static final boolean BASELINE = Boolean.getBoolean("text.snapshot.baseline");
    private static volatile int sink;
    private static int checks;

    private static void check(boolean value, String message) {
        checks++;
        if (!value) throw new AssertionError(message);
    }

    private static void checkSpanQueries() {
        Random random = new Random(68743);
        SpannableStringBuilder text = new SpannableStringBuilder("abcdefghijklmnopqrst");
        Object[] objects = new Object[40];
        int[] starts = new int[40], ends = new int[40], priorities = new int[40];
        for (int i = 0; i < objects.length; i++) {
            objects[i] = i % 2 == 0 ? new Object() : new String("span" + i);
            starts[i] = random.nextInt(21);
            ends[i] = starts[i] + random.nextInt(21 - starts[i]);
            priorities[i] = random.nextInt(4);
            text.setSpan(objects[i], starts[i], ends[i],
                    Spanned.SPAN_INCLUSIVE_INCLUSIVE | (priorities[i] << Spanned.SPAN_PRIORITY_SHIFT));
        }
        for (int trial = 0; trial < 500; trial++) {
            int start = random.nextInt(21), end = start + random.nextInt(21 - start);
            Class<?> type = trial % 2 == 0 ? Object.class : String.class;
            ArrayList<Object> expected = new ArrayList<Object>();
            ArrayList<Integer> priority = new ArrayList<Integer>();
            for (int i = 0; i < objects.length; i++) {
                if (starts[i] > end || ends[i] < start) continue;
                if (starts[i] != ends[i] && start != end && (starts[i] == end || ends[i] == start)) continue;
                if (!type.isInstance(objects[i])) continue;
                int at = expected.size();
                if (priorities[i] != 0) {
                    at = 0;
                    while (at < expected.size() && priority.get(at) >= priorities[i]) at++;
                }
                expected.add(at, objects[i]);
                priority.add(at, priorities[i]);
            }
            Object[] actual = text.getSpans(start, end, type);
            check(actual.length == expected.size(), "query result length");
            for (int i = 0; i < actual.length; i++)
                check(actual[i] == expected.get(i), "query result order and identity");
        }
    }

    private static String layout(CharSequence text, TextPaint paint, int width, boolean ellipsize) {
        StaticLayout.Builder builder = StaticLayout.Builder.obtain(text, 0, text.length(), paint, width)
                .setLineSpacing(2, 1.1f);
        if (ellipsize) builder.setMaxLines(1).setEllipsize(TextUtils.TruncateAt.END);
        StaticLayout l = builder.build();
        StringBuilder result = new StringBuilder();
        for (int i = 0; i < l.getLineCount(); i++)
            result.append(l.getLineStart(i)).append(':').append(l.getLineTop(i)).append(':')
                    .append(l.getLineDescent(i)).append(':').append(l.getEllipsisStart(i)).append(':')
                    .append(l.getEllipsisCount(i)).append(';');
        return result.append(l.getLineStart(l.getLineCount())).append(':').append(l.getLineTop(l.getLineCount())).toString();
    }

    public static void main(String[] args) {
        SpannableStringBuilder text = new SpannableStringBuilder("Cafe\u0301 \ud83d\ude00 \u05e9\u05dc\u05d5\u05dd music abc def");
        RelativeSizeSpan span = new RelativeSizeSpan(1.6f);
        text.setSpan(span, 0, 10, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        TextPaint paint = new TextPaint();
        paint.setTextSize(17);
        paint.setTextScaleX(1.1f);
        paint.setLetterSpacing(0.02f);
        String first = text.toString();
        final String[] observed = new String[3];
        TextWatcher watcher = new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int start, int count, int after) { observed[0] = s.toString(); }
            public void onTextChanged(CharSequence s, int start, int before, int count) { observed[1] = s.toString(); }
            public void afterTextChanged(Editable s) { observed[2] = s.toString(); }
        };
        text.setSpan(watcher, 0, text.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
        String originalLayout = layout(text, paint, 75, false);
        String originalEllipsis = layout(text, paint, 75, true);
        text.replace(0, 5, "Different");
        check(first.equals(observed[0]), "beforeTextChanged sees original text");
        check(text.toString().equals(observed[1]) && observed[1].equals(observed[2]), "watchers see updated text");
        check(first.equals("Cafe\u0301 \ud83d\ude00 \u05e9\u05dc\u05d5\u05dd music abc def"), "old snapshot remains immutable");
        String edited = text.toString();
        check(edited.startsWith("Different"), "replacement invalidates snapshot");
        check(!originalLayout.equals(layout(text, paint, 75, false)), "layout changes after editing");
        text.append("!"); check(text.toString().equals(edited + "!"), "append invalidates snapshot");
        text.delete(text.length() - 1, text.length()); check(text.toString().equals(edited), "delete invalidates snapshot");
        text.insert(0, "x"); check(text.toString().equals("x" + edited), "insert invalidates snapshot");
        text.delete(0, 1);
        String beforeSpan = layout(text, paint, 75, false);
        text.removeSpan(span);
        check(!beforeSpan.equals(layout(text, paint, 75, false)), "removing span changes layout without text mutation");
        text.setSpan(new RelativeSizeSpan(2), 0, text.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        String styled = layout(text, paint, 75, false);
        check(!styled.equals(layout(new SpannableStringBuilder(text.toString()), paint, 75, false)), "new span affects measurement");
        text.clear(); check(text.toString().isEmpty(), "clear invalidates snapshot");

        SpannableString immutableText = new SpannableString("abc");
        check(immutableText.toString().equals("abc"), "immutable text unchanged");
        final SpannableStringBuilder reentrant = new SpannableStringBuilder("abc");
        reentrant.toString();
        CharSequence source = new CharSequence() {
            public int length() { return 3; }
            public char charAt(int index) {
                if (index == 1) reentrant.toString();
                return "XYZ".charAt(index);
            }
            public CharSequence subSequence(int start, int end) { return "XYZ".subSequence(start, end); }
        };
        reentrant.replace(0, 3, source);
        check(reentrant.toString().equals("XYZ"), "reentrant snapshot invalidated after replacement");
        final SpannableStringBuilder throwing = new SpannableStringBuilder("abc");
        throwing.toString();
        CharSequence badSource = new CharSequence() {
            public int length() { return 3; }
            public char charAt(int index) {
                if (index == 1) { throwing.toString(); throw new IllegalStateException("test"); }
                return 'Z';
            }
            public CharSequence subSequence(int start, int end) { throw new UnsupportedOperationException(); }
        };
        try { throwing.replace(0, 3, badSource); throw new AssertionError("exception not propagated"); }
        catch (IllegalStateException expected) { check(throwing.toString().equals("Zbc"), "failed replacement does not retain stale snapshot"); }
        SpannableStringBuilder spans = new SpannableStringBuilder("abcdef");
        Object low = new Object(), high = new Object(), equal = new Object(), point = new Object();
        spans.setSpan(low, 0, 3, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        spans.setSpan(high, 1, 4, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | (2 << Spanned.SPAN_PRIORITY_SHIFT));
        spans.setSpan(equal, 2, 5, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE | (2 << Spanned.SPAN_PRIORITY_SHIFT));
        spans.setSpan(point, 3, 3, Spanned.SPAN_INCLUSIVE_INCLUSIVE);
        Object[] ordered = spans.getSpans(0, 6, Object.class);
        check(ordered.length == 4 && ordered[0] == high && ordered[1] == equal
                && ordered[2] == low && ordered[3] == point, "priority and insertion order");
        Object[] boundary = spans.getSpans(3, 4, Object.class);
        check(boundary.length == 3 && boundary[0] == high && boundary[1] == equal
                && boundary[2] == point, "exclusive edge and point span");
        check(spans.getSpans(0, 6, MetricAffectingSpan.class).length == 0, "typed empty result");
        spans.removeSpan(high);
        check(spans.getSpans(0, 6, Object.class)[0] == equal, "span removal changes results");
        final int[] replacementCalls = { 0 };
        SpannableStringBuilder replaced = new SpannableStringBuilder("abcdef");
        replaced.setSpan(new ReplacementSpan() {
            public int getSize(Paint p, CharSequence t, int start, int end, Paint.FontMetricsInt fm) {
                replacementCalls[0]++;
                return 200;
            }
            public void draw(Canvas c, CharSequence t, int start, int end, float x, int top, int y, int bottom, Paint p) {}
        }, 1, 4, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        layout(replaced, paint, 75, false);
        check(replacementCalls[0] > 0, "replacement span uses styled layout");
        checkSpanQueries();
        System.out.println("semantic=" + originalLayout + "|" + originalEllipsis + "|" + beforeSpan + "|" + styled);

        StringBuilder longText = new StringBuilder();
        for (int i = 0; i < 80; i++) longText.append("Cafe\u0301 \ud83d\ude00 \u05e9\u05dc\u05d5\u05dd music ");
        SpannableStringBuilder fixture = new SpannableStringBuilder(longText);
        fixture.setSpan(new RelativeSizeSpan(1.3f), 0, fixture.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        for (int i = 0; i < 50; i++) sink = layout(fixture, paint, 180, false).length();
        com.sun.management.ThreadMXBean memory = (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        if (!memory.isThreadAllocatedMemorySupported()) throw new AssertionError("allocation counters unavailable");
        memory.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId();
        for (int i = 0; i < 10000; i++) sink = spans.getSpans(0, 6, MetricAffectingSpan.class).length;
        long spanAllocated = memory.getThreadAllocatedBytes(id);
        for (int i = 0; i < 10000; i++) sink = spans.getSpans(0, 6, MetricAffectingSpan.class).length;
        double spanBytes = (memory.getThreadAllocatedBytes(id) - spanAllocated) / 10000.0;
        System.out.printf("empty span query %.0f bytes/call%n", spanBytes);
        if (!BASELINE) check(spanBytes <= 24, "empty query should only allocate its result array");
        for (int i = 0; i < 10000; i++) sink = fixture.toString().length();
        long allocated = memory.getThreadAllocatedBytes(id);
        for (int i = 0; i < 10000; i++) sink = fixture.toString().length();
        double snapshotBytes = (memory.getThreadAllocatedBytes(id) - allocated) / 10000.0;
        System.out.printf("unchanged toString %.0f bytes/call%n", snapshotBytes);
        if (!BASELINE) check(snapshotBytes < 16, "unchanged text conversion allocates per call");
        int count = 80;
        allocated = memory.getThreadAllocatedBytes(id);
        long start = System.nanoTime();
        for (int i = 0; i < count; i++) sink = layout(fixture, paint, 180, false).length();
        double ms = (System.nanoTime() - start) / 1000000.0 / count;
        double bytes = (memory.getThreadAllocatedBytes(id) - allocated) / (double) count;
        System.out.printf("fixture=%d UTF-16 units, shaped layout %.3f ms/layout, %.0f bytes/layout%n", fixture.length(), ms, bytes);
        System.out.println("checks=" + checks + (BASELINE ? " baseline" : " optimized"));
    }
}
