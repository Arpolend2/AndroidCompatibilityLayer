package android.content.res;

import java.io.ByteArrayOutputStream;
import java.lang.management.ManagementFactory;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Random;

public final class ResourceStringPoolTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static void length(ByteArrayOutputStream out, int length) {
        if (length >= 128) out.write((length >>> 8) | 0x80);
        out.write(length & 255);
    }

    private static byte[] poolBytes(String[] values) {
        ByteArrayOutputStream data = new ByteArrayOutputStream();
        int[] offsets = new int[values.length];
        for (int i = 0; i < values.length; i++) {
            offsets[i] = data.size();
            byte[] bytes = values[i].getBytes(StandardCharsets.UTF_8);
            length(data, values[i].length());
            length(data, bytes.length);
            data.write(bytes, 0, bytes.length);
            data.write(0);
        }
        byte[] content = data.toByteArray();
        ByteBuffer b = ByteBuffer.allocate(28 + 4 * values.length + content.length).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 1).putShort((short) 28).putInt(b.capacity());
        b.putInt(values.length).putInt(0).putInt(0x100).putInt(28 + 4 * values.length).putInt(0);
        for (int offset : offsets) b.putInt(offset);
        b.put(content);
        return b.array();
    }

    private static ResTable.StringPool pool(byte[] data, String kind) {
        ByteBuffer b = kind.startsWith("direct") ? ByteBuffer.allocateDirect(data.length + 16)
                                                  : ByteBuffer.allocate(data.length + 16);
        b.position(7);
        b.put(data);
        b.position(4);
        b.limit(7 + data.length);
        b = b.slice().order(ByteOrder.LITTLE_ENDIAN);
        if (kind.endsWith("readonly")) b = b.asReadOnlyBuffer().order(ByteOrder.LITTLE_ENDIAN);
        return new ResTable.StringPool(b, 3);
    }

    private static void verify(String kind) {
        String[] values = {"", "plain_name", "accent_\u00e9_\u0436", "face_\ud83d\ude00", repeat("long", 50)};
        ResTable.StringPool pool = pool(poolBytes(values), kind);
        for (int i = 0; i < values.length; i++) {
            String result = pool.get(i);
            check(values[i].equals(result), kind + " decoded value " + i);
            check(result == pool.get(i), kind + " cached identity " + i);
        }
        check(pool.b.position() == 0, kind + " leaves buffer position unchanged");
        check(pool.get(-1) == null && pool.get(values.length) == null, kind + " bounds");

        byte[] malformed = poolBytes(new String[] {"ABC"});
        int content = 28 + 4 + 2;
        malformed[content] = (byte) 0xc3;
        malformed[content + 1] = 0x28;
        malformed[content + 2] = (byte) 0xff;
        String decoded = new String(malformed, content, 3, StandardCharsets.UTF_8);
        check(decoded.equals(pool(malformed, kind).get(0)), kind + " malformed UTF-8");

        ResTable.StringPool truncated = pool(poolBytes(new String[] {"truncated"}), kind);
        truncated.b.limit(truncated.stringsStart + 2 + 3);
        boolean failed = false;
        try { truncated.get(0); } catch (IndexOutOfBoundsException expected) { failed = true; }
        check(failed, kind + " respects buffer limit");
    }

    private static String repeat(String value, int times) {
        StringBuilder b = new StringBuilder();
        while (times-- > 0) b.append(value);
        return b.toString();
    }

    private static void benchmark(String kind) {
        String[] values = new String[1024];
        for (int i = 0; i < values.length; i++) values[i] = "resource_name_" + i + "_example";
        ResTable.StringPool pool = pool(poolBytes(values), kind);
        for (int i = 0; i < 80; i++) readAll(pool);
        com.sun.management.ThreadMXBean bean =
                (com.sun.management.ThreadMXBean) ManagementFactory.getThreadMXBean();
        check(bean.isThreadAllocatedMemorySupported(), "allocation measurement unavailable");
        bean.setThreadAllocatedMemoryEnabled(true);
        long id = Thread.currentThread().getId(), bytes = bean.getThreadAllocatedBytes(id), start = System.nanoTime();
        int iterations = 300;
        for (int i = 0; i < iterations; i++) readAll(pool);
        long elapsed = System.nanoTime() - start;
        bytes = bean.getThreadAllocatedBytes(id) - bytes;
        int count = iterations * values.length;
        System.out.printf("%s: %.1f ns/string, %.1f bytes/string (%d uncached strings)%n",
                kind, (double) elapsed / count, (double) bytes / count, count);
    }

    private static void readAll(ResTable.StringPool pool) {
        Arrays.fill(pool.cache, null);
        int length = 0;
        for (int i = 0; i < pool.size(); i++) length += pool.get(i).length();
        check(length > 0, "decoded strings");
    }

    private static ResTable table(int seed, int count) {
        byte[] bytes = new byte[8 + 256 * count];
        ByteBuffer b = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort(2, (short) 8);
        b.putInt(4, 8);
        ResTable table = new ResTable(bytes);
        ResTable.Package p = new ResTable.Package();
        p.id = 0x7f;
        ResTable.Type t = new ResTable.Type();
        t.id = 1;
        t.name = "color";
        p.types[1] = t;
        table.byId[p.id] = p;
        table.packages.add(p);
        Random random = new Random(seed);
        for (int i = 0; i < count; i++) {
            ResTable.TypeChunk tc = new ResTable.TypeChunk();
            tc.src = table;
            tc.sparse = i % 3 == 1;
            tc.offset16 = i % 3 == 2;
            tc.entryCount = tc.sparse ? 4 : 8;
            tc.indexStart = 8 + i * 256;
            tc.entriesStart = tc.indexStart + 32;
            tc.cfg[ResTable.Config.LANG] = i % 4 == 0 ? ('f' | 'r' << 8) : 0;
            tc.cfg[ResTable.Config.ORIENTATION] = i % 3;
            tc.cfg[ResTable.Config.DENSITY] = (i % 3) * 160;
            tc.cfg[ResTable.Config.SDK] = i % 4 * 10;
            tc.cfg[ResTable.Config.UIMODE] = i % 5 == 0 ? 0x20 : 0;
            tc.density = tc.cfg[ResTable.Config.DENSITY];
            for (int e = 0; e < tc.entryCount; e++) {
                boolean present = random.nextBoolean();
                int entry = tc.sparse ? 2 * e : e;
                if (tc.sparse) {
                    b.putShort(tc.indexStart + 4 * e, (short) entry);
                    b.putShort(tc.indexStart + 4 * e + 2, (short) (e * 4));
                } else if (tc.offset16) {
                    b.putShort(tc.indexStart + 2 * e, (short) (present ? e * 4 : 0xffff));
                } else {
                    b.putInt(tc.indexStart + 4 * e, present ? e * 16 : -1);
                }
                int off = tc.entriesStart + e * 16;
                b.putShort(off, (short) 8);
                b.putShort(off + 2, (short) 0);
                b.putInt(off + 4, i * 8 + e);
            }
            t.configs.add(tc);
        }
        return table;
    }

    private static ResTable.TypeChunk originalPick(ResTable table, ResTable.Type type, int entry, ResTable.Config cfg) {
        ResTable.TypeChunk best = null;
        for (ResTable.TypeChunk tc : type.configs) {
            if (!cfg.matches(tc.cfg) || table.entryOffset(tc, entry) < 0) continue;
            if (best == null || cfg.isBetter(tc.cfg, best.cfg)) best = tc;
        }
        return best;
    }

    private static void verifySelections(ResTable table, ResTable.Config cfg) {
        ResTable.Type type = table.byId[0x7f].types[1];
        for (int e = 0; e < 12; e++) {
            boolean older = cfg.d[ResTable.Config.SDK] < ResTable.Config.REPORTED_SDK;
            ResTable.Config selected = older && "layout".equals(type.name) ? cfg.reported() : cfg;
            ResTable.TypeChunk expected = originalPick(table, type, e, selected);
            if (older && expected == null) expected = originalPick(table, type, e, cfg.reported());
            ResTable.Entry actual = table.find(0x7f010000 | e, cfg);
            check((actual == null) == (expected == null), "selection presence " + e);
            if (expected != null) {
                check(actual.src == expected.src && actual.off == table.entryOffset(expected, e)
                        && actual.density == expected.density, "selected configuration " + e);
            }
        }
    }

    private static void verifyResourceSelection() {
        ResTable table = table(42, 96);
        ResTable.Config[] configs = {
                new ResTable.Config("en", "US", 400, 800, 320, false, 28),
                new ResTable.Config("fr", "FR", 800, 400, 240, true, 28),
                new ResTable.Config("en", "US", 400, 800, 160, false, 34)
        };
        for (ResTable.Config cfg : configs) {
            verifySelections(table, cfg);
            verifySelections(table, cfg);
        }
        table.merge(table(43, 40));
        for (ResTable.Config cfg : configs) verifySelections(table, cfg);
        table.byId[0x7f].types[1].name = "layout";
        for (ResTable.Config cfg : configs) verifySelections(table, cfg);

        ResTable base = table(1, 2), split = table(2, 1);
        ResTable.TypeChunk baseChunk = base.byId[0x7f].types[1].configs.get(0);
        ResTable.TypeChunk otherChunk = base.byId[0x7f].types[1].configs.get(1);
        ResTable.TypeChunk splitChunk = split.byId[0x7f].types[1].configs.get(0);
        Arrays.fill(baseChunk.cfg, 0);
        Arrays.fill(otherChunk.cfg, 0);
        Arrays.fill(splitChunk.cfg, 0);
        otherChunk.cfg[ResTable.Config.SDK] = 33;
        splitChunk.cfg[ResTable.Config.SDK] = 20;
        base.b.putInt(baseChunk.indexStart, 0);
        split.b.putInt(splitChunk.indexStart, 0);
        check(base.find(0x7f010000, configs[0]).src == base, "base before merge");
        base.merge(split);
        check(base.find(0x7f010000, configs[0]).src == split, "split preferred after cached lookup");

        ResTable styles = table(7, 2);
        ResTable.Type type = styles.byId[0x7f].types[1];
        type.name = "style";
        ResTable.TypeChunk old = type.configs.get(0), newer = type.configs.get(1);
        Arrays.fill(old.cfg, 0);
        Arrays.fill(newer.cfg, 0);
        newer.cfg[ResTable.Config.SDK] = 30;
        styles.b.putInt(old.indexStart, 0);
        styles.b.putShort(old.entriesStart + 2, (short) 1);
        styles.b.putInt(old.entriesStart + 8, 0);
        styles.b.putInt(old.entriesStart + 12, 0);
        styles.b.putShort(newer.entriesStart + 2, (short) 1);
        styles.b.putInt(newer.entriesStart + 8, 0);
        styles.b.putInt(newer.entriesStart + 12, 1);
        ResTable.Entry selected = styles.find(0x7f010000, configs[0]);
        check(selected != null && selected.off == newer.entriesStart, "newer nonempty style fallback");
        selected = styles.find(0x7f010000, configs[0]);
        check(selected != null && selected.off == newer.entriesStart, "cached style fallback");
        selected.off = -1;
        check(styles.find(0x7f010000, configs[0]).off == newer.entriesStart, "cached entry is copied");
    }

    private static volatile int benchmarkSink;
    private static boolean emptyBag(ResTable table, ResTable.TypeChunk chunk, int entry) {
        int off = table.entryOffset(chunk, entry);
        ByteBuffer b = chunk.src.b;
        return (b.getShort(off + 2) & 1) != 0 && b.getInt(off + 8) == 0 && b.getInt(off + 12) == 0;
    }

    private static ResTable.Entry originalFind(ResTable table, int id, ResTable.Config cfg) {
        ResTable.Package p = table.byId[(id >>> 24) & 255];
        if (p == null) return null;
        ResTable.Type type = p.types[(id >>> 16) & 255];
        if (type == null) return null;
        int entry = id & 0xffff;
        boolean older = (id >>> 24) != 1 && cfg.d[ResTable.Config.SDK] < ResTable.Config.REPORTED_SDK;
        boolean reported = "layout".equals(type.name) || "menu".equals(type.name) || "xml".equals(type.name);
        ResTable.TypeChunk best = originalPick(table, type, entry, older && reported ? cfg.reported() : cfg);
        if (older && (best == null || "style".equals(type.name) && emptyBag(table, best, entry))) {
            ResTable.TypeChunk newer = originalPick(table, type, entry, cfg.reported());
            if (newer != null && (best == null || !emptyBag(table, newer, entry))) best = newer;
        }
        if (best == null) return null;
        ResTable.Entry result = new ResTable.Entry();
        result.off = table.entryOffset(best, entry);
        result.src = best.src;
        ByteBuffer bytes = best.src.b;
        int size = bytes.getShort(result.off) & 0xffff;
        result.flags = bytes.getShort(result.off + 2) & 0xffff;
        result.key = (result.flags & 8) != 0 ? size : bytes.getInt(result.off + 4);
        result.density = best.density;
        result.specFlags = type.specFlagsOff >= 0 && entry < type.specCount
                ? type.specSrc.b.getInt(type.specFlagsOff + 4 * entry) : 0;
        return result;
    }

    private static void benchmarkSelection(int count) {
        ResTable table = table(42, count);
        ResTable.Config cfg = new ResTable.Config("en", "US", 400, 800, 320, false, 34);
        for (int pass = 0; pass < 6; pass++) {
            int sum = 0, iterations = 100000;
            boolean cached = (pass & 1) != 0;
            long start = System.nanoTime();
            for (int i = 0; i < iterations; i++) {
                ResTable.Entry result = cached ? table.find(0x7f010000 | (i & 7), cfg)
                                               : originalFind(table, 0x7f010000 | (i & 7), cfg);
                if (result != null) sum += result.off;
            }
            benchmarkSink = sum;
            long elapsed = System.nanoTime() - start;
            if (pass >= 2) System.out.printf("selection %d %s: %.1f ns/lookup%n",
                    count, cached ? "cached" : "original", (double) elapsed / iterations);
        }
    }

    private static void verifyApk(String path) throws Exception {
        byte[] bytes;
        try (java.util.zip.ZipFile apk = new java.util.zip.ZipFile(path);
             java.io.InputStream in = apk.getInputStream(apk.getEntry("resources.arsc"));
             ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[16384];
            for (int n; (n = in.read(buffer)) != -1;) out.write(buffer, 0, n);
            bytes = out.toByteArray();
        }
        ResTable table = new ResTable(bytes);
        ResTable.Config[] configs = {
                new ResTable.Config("en", "US", 400, 800, 320, false, 28),
                new ResTable.Config("fr", "FR", 800, 400, 240, true, 28),
                new ResTable.Config("en", "US", 400, 800, 160, false, 34)
        };
        int checks = 0;
        Random random = new Random(7331);
        for (ResTable.Package p : table.packages) for (ResTable.Type type : p.types) {
            if (type == null || type.configs.isEmpty()) continue;
            int max = type.specCount;
            for (ResTable.TypeChunk tc : type.configs) {
                int count = tc.sparse && tc.entryCount > 0
                        ? (tc.src.b.getShort(tc.indexStart + 4 * (tc.entryCount - 1)) & 0xffff) + 1
                        : tc.entryCount;
                max = Math.max(max, count);
            }
            if (max == 0) continue;
            for (int n = 0; n < Math.min(max, 200); n++) {
                int id = p.id << 24 | type.id << 16 | random.nextInt(max);
                for (ResTable.Config cfg : configs) for (int repeat = 0; repeat < 2; repeat++) {
                    ResTable.Entry expected = originalFind(table, id, cfg), actual = table.find(id, cfg);
                    check((expected == null) == (actual == null), "APK entry presence " + Integer.toHexString(id));
                    if (expected != null) check(expected.off == actual.off && expected.src == actual.src
                            && expected.flags == actual.flags && expected.key == actual.key
                            && expected.density == actual.density && expected.specFlags == actual.specFlags,
                            "APK selected entry " + Integer.toHexString(id));
                    checks++;
                }
            }
        }
        System.out.println("Resource selection APK checks: " + checks + " " + path);
    }

    public static void main(String[] args) throws Exception {
        verify("heap");
        verify("readonly");
        verify("direct");
        verify("direct-readonly");
        verifyResourceSelection();
        benchmarkSelection(1);
        benchmarkSelection(96);
        benchmark("heap");
        benchmark("direct");
        for (String path : args) verifyApk(path);
        System.out.println("ResourceStringPoolTest passed");
    }
}
