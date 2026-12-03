package android.text;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.management.ManagementFactory;
import java.lang.reflect.Method;
import megler.Gfx;

public final class StaticLayoutAllocationsTest {
    private static final boolean BASELINE = Boolean.getBoolean("frame.allocations.baseline");
    private static final MethodHandle BREAK;
    private static int checks;
    private static volatile int sink;
    static {
        try {
            Method method = StaticLayout.class.getDeclaredMethod("breakLine", CharSequence.class, int.class, int.class, int.class, TextPaint.class);
            method.setAccessible(true);
            BREAK = MethodHandles.lookup().unreflect(method);
        } catch (ReflectiveOperationException e) { throw new ExceptionInInitializerError(e); }
    }
    private static int line(CharSequence text, int start, int end, int width, TextPaint paint) throws Throwable {
        return (int) BREAK.invokeExact(text, start, end, width, paint);
    }
    private static void check(boolean value, String message) {
        checks++;
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) throws Throwable {
        TextPaint paint = new TextPaint();
        String text = "\tprefix:abcdefghijklmnop\t";
        if (!BASELINE) {
            check(line(text, 8, 24, 5, paint) == 13, "range break offset");
            check(Gfx.lastText == text && Gfx.lastStart == 8 && Gfx.lastEnd == 24, "original string and bounded JNI range");
            check(line(text, 8, 24, 50, paint) == 24, "range clamps to end");
            Gfx.refuseWords = true;
            check(line(text, 8, 24, 0, paint) == 9, "zero fit still advances one character");
            Gfx.refuseWords = false;
            int calls = Gfx.calls;
            check(line(text, 8, 8, 5, paint) == 8 && Gfx.calls == calls, "empty range does not call JNI");
            StringBuilder mutable = new StringBuilder("prefix:hello world");
            check(line(mutable, 7, mutable.length(), 5, paint) == 12 && Gfx.lastText.equals("hello world")
                && Gfx.lastStart == 0 && Gfx.lastEnd == 11, "non-string retains bounded conversion");
            SpannableStringBuilder spanned = new SpannableStringBuilder("prefix:hello world");
            spanned.setSpan(new Object(), 0, 6, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            String snapshot = spanned.toString();
            check(line(spanned, 7, spanned.length(), 5, paint) == 12 && Gfx.lastText == snapshot
                && Gfx.lastStart == 7 && Gfx.lastEnd == 18, "spanned text reuses its snapshot with the line range");
            spanned.replace(7, 12, "HELLO");
            check(line(spanned, 7, spanned.length(), 5, paint) == 12 && Gfx.lastText != snapshot
                && Gfx.lastText.equals("prefix:HELLO world") && Gfx.lastStart == 7, "edits replace the spanned snapshot");
            check(line(new SpannedString(spanned), 7, spanned.length(), 50, paint) == 18 && Gfx.lastText.equals("prefix:HELLO world")
                && Gfx.lastStart == 7 && Gfx.lastEnd == 18, "immutable spanned text uses the same range");
        }
        StringBuilder builder = new StringBuilder();
        for (int i = 0; i < 4096; i++) builder.append('x');
        String paragraph = builder.toString();
        com.sun.management.ThreadMXBean memory = (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        if (!memory.isThreadAllocatedMemorySupported()) throw new AssertionError("allocation counters unavailable");
        memory.setThreadAllocatedMemoryEnabled(true);
        double bytes = bytesPerLine(paragraph, paint, memory);
        System.out.printf("StaticLayout plain 4096-char paragraph: %.2f bytes/line%n", bytes);
        if (!BASELINE) check(bytes <= 1, "plain line break allocation budget exceeded");
        SpannableStringBuilder spannedParagraph = new SpannableStringBuilder(paragraph);
        spannedParagraph.setSpan(new Object(), 0, 32, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        bytes = bytesPerLine(spannedParagraph, paint, memory);
        System.out.printf("StaticLayout spanned 4096-char paragraph: %.2f bytes/line%n", bytes);
        if (!BASELINE) check(bytes <= 128, "spanned line break copies the paragraph tail");
        System.out.println("StaticLayout allocations: " + checks + " checks passed" + (BASELINE ? " (baseline measurement only)" : ""));
    }
    private static double bytesPerLine(CharSequence text, TextPaint paint, com.sun.management.ThreadMXBean memory) throws Throwable {
        for (int i = 0; i < 20000; i++) sink = line(text, 64, text.length(), 40, paint);
        long thread = Thread.currentThread().getId(), before = memory.getThreadAllocatedBytes(thread);
        for (int i = 0; i < 20000; i++) sink = line(text, 64, text.length(), 40, paint);
        return (memory.getThreadAllocatedBytes(thread) - before) / 20000.0;
    }
}
