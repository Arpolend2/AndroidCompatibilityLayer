package android.graphics;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.lang.management.ManagementFactory;
import java.util.Arrays;

public final class BitmapStreamTest {
    private static volatile int sink;

    private static final class PartialStream extends InputStream {
        final byte[] data;
        final int maxRead;
        final int hint;
        int pos;
        boolean closed;
        PartialStream(byte[] data, int maxRead) { this(data, maxRead, 0); }
        PartialStream(byte[] data, int maxRead, int hint) {
            this.data = data; this.maxRead = maxRead; this.hint = hint;
        }
        @Override public int read() { return pos < data.length ? data[pos++] & 255 : -1; }
        @Override public int read(byte[] out, int off, int len) {
            if (pos == data.length) return -1;
            int n = Math.min(Math.min(len, maxRead), data.length - pos);
            System.arraycopy(data, pos, out, off, n);
            pos += n;
            return n;
        }
        @Override public int available() throws IOException {
            if (hint == -2) throw new IOException("available failed");
            if (hint == -4) throw new UnsupportedOperationException("available unsupported");
            if (hint == -1) return data.length - pos;
            return hint;
        }
        @Override public void close() { closed = true; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static byte[] data(int length) {
        byte[] data = new byte[length];
        for (int i = 0; i < length; i++) data[i] = (byte) (i * 13 + 19);
        return data;
    }

    private static void verify(int size, int maxRead, boolean bounds, int hint) {
        byte[] expected = data(size);
        PartialStream input = new PartialStream(expected, maxRead, hint);
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = bounds;
        megler.Gfx.capture = true;
        Bitmap result = BitmapFactory.decodeStream(input, null, options);
        check(Arrays.equals(expected, megler.Gfx.decoded), "decoded data at " + size + "/" + maxRead);
        check(input.pos == size && !input.closed, "stream ownership");
        check(options.outWidth == 4 && options.outHeight == 5, "decoded dimensions");
        check((result == null) == bounds, "bounds-only result");
        if (size == 32768 && hint == Integer.MAX_VALUE)
            check(megler.Gfx.bufferCapacity <= 65536, "oversized hint is bounded");
    }

    private static void benchmark(int size, int hint) {
        byte[] source = data(size);
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        megler.Gfx.capture = false;
        for (int i = 0; i < 500; i++) BitmapFactory.decodeStream(new PartialStream(source, 16384, hint), null, options);
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId();
        int count = 1000;
        double[] times = new double[5], bytes = new double[5];
        for (int r = 0; r < times.length; r++) {
            long before = bean.getThreadAllocatedBytes(id), start = System.nanoTime();
            for (int i = 0; i < count; i++) BitmapFactory.decodeStream(new PartialStream(source, 16384, hint), null, options);
            times[r] = (double) (System.nanoTime() - start) / count;
            bytes[r] = (double) (bean.getThreadAllocatedBytes(id) - before) / count;
        }
        Arrays.sort(times);
        sink = megler.Gfx.decodeCount;
        System.out.printf("stream %d B, hint %d: %.1f ns/decode (%.1f..%.1f), %.1f allocated bytes%n",
                size, hint, times[2], times[0], times[4], bytes[2]);
    }

    public static void main(String[] args) {
        if (args.length != 0) { benchmark(Integer.parseInt(args[0]), Integer.parseInt(args[1])); return; }
        for (int size : new int[] {0, 1, 16383, 16384, 16385, 32768, 70000, 262144}) {
            verify(size, 16384, true, 0);
            verify(size, 16384, true, -1);
            verify(size, 13, false, 0);
        }
        verify(32768, 16384, true, Integer.MAX_VALUE);
        verify(32768, 16384, true, -2);
        verify(32768, 16384, true, -4);
        verify(70000, 16384, true, -3);
        verify(70000, 16384, true, 1);
        verify(70000, 16384, true, 2048);
        check(BitmapFactory.decodeStream(null, null, null) == null, "null stream");
        int calls = megler.Gfx.decodeCount;
        InputStream broken = new InputStream() {
            @Override public int read() throws IOException { throw new IOException("test"); }
        };
        check(BitmapFactory.decodeStream(broken, null, null) == null && megler.Gfx.decodeCount == calls,
                "read failure");
        InputStream brokenLater = new InputStream() {
            int calls;
            @Override public int read() throws IOException { throw new IOException("test"); }
            @Override public int read(byte[] out, int off, int len) throws IOException {
                if (calls++ != 0) throw new IOException("later test");
                Arrays.fill(out, off, off + len, (byte) 1);
                return len;
            }
        };
        check(BitmapFactory.decodeStream(brokenLater, null, null) == null && megler.Gfx.decodeCount == calls,
                "read failure after first chunk");
        final byte[] prefix = data(16384);
        InputStream zeroRead = new InputStream() {
            boolean first = true;
            @Override public int read() { return -1; }
            @Override public int read(byte[] out, int off, int len) {
                if (!first) return 0;
                first = false;
                System.arraycopy(prefix, 0, out, off, prefix.length);
                return prefix.length;
            }
        };
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        BitmapFactory.decodeStream(zeroRead, null, options);
        check(Arrays.equals(prefix, megler.Gfx.decoded), "zero read retains earlier data");
        check(BitmapFactory.decodeStream(new ByteArrayInputStream(data(4))) != null, "simple overload");
        System.out.println("BitmapStreamTest passed");
    }
}
