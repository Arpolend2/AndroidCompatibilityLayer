package megler;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CharsetDecoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

final class MdnsPacket {
    static final int A = 1, PTR = 12, TXT = 16, AAAA = 28, SRV = 33, ANY = 255;
    static final int MAX_PACKET = 9000;

    static class Question {
        final List<String> name;
        final int type;
        final boolean unicast;
        Question(List<String> name, int type, boolean unicast) {
            this.name = name;
            this.type = type;
            this.unicast = unicast;
        }
    }

    static final class Record extends Question {
        final long ttl;
        final byte[] data;
        final List<String> target;
        final int port;
        Record(List<String> name, int type, long ttl, byte[] data, List<String> target, int port) {
            super(name, type, false);
            this.ttl = ttl;
            this.data = data;
            this.target = target;
            this.port = port;
        }
    }

    final int id;
    final boolean response;
    final List<Question> questions = new ArrayList<>();
    final List<Record> records = new ArrayList<>();
    private MdnsPacket(int id, boolean response) { this.id = id; this.response = response; }

    static boolean sameName(List<String> a, List<String> b) {
        if (a.size() != b.size()) return false;
        for (int i = 0; i < a.size(); i++)
            if (!key(a.get(i)).equals(key(b.get(i)))) return false;
        return true;
    }

    private static String key(String label) { return label.toLowerCase(Locale.ROOT); }

    static List<String> name(String instance, String domain) {
        List<String> labels = new ArrayList<>();
        if (instance != null) labels.add(instance);
        labels.addAll(Arrays.asList(domain.split("\\.")));
        return labels;
    }

    private static final class Reader {
        final byte[] bytes;
        final int length;
        final CharsetDecoder decoder = StandardCharsets.UTF_8.newDecoder();
        int at;
        Reader(byte[] bytes, int length) { this.bytes = bytes; this.length = length; }

        int u16() {
            require(at + 2 <= length);
            int n = (bytes[at] & 255) << 8 | (bytes[at + 1] & 255);
            at += 2;
            return n;
        }

        List<String> name(int end) {
            List<String> labels = new ArrayList<>();
            int p = at, expanded = 1, jumps = 0;
            while (true) {
                require(p < end);
                int n = bytes[p++] & 255;
                if (n == 0) {
                    if (jumps == 0) at = p;
                    return labels;
                }
                if ((n & 192) == 192) {
                    require(p < end && jumps < 32);
                    int target = (n & 63) << 8 | (bytes[p] & 255);
                    require(target >= 12 && target < p - 1);
                    if (jumps++ == 0) at = p + 1;
                    end = p - 1;
                    p = target;
                    continue;
                }
                expanded += n + 1;
                require(n <= 63 && expanded <= 255 && p + n <= end);
                try { labels.add(decoder.decode(ByteBuffer.wrap(bytes, p, n)).toString()); }
                catch (CharacterCodingException e) { throw new IllegalArgumentException("Invalid mDNS label", e); }
                p += n;
            }
        }
    }

    private static void require(boolean valid) {
        if (!valid) throw new IllegalArgumentException("Invalid mDNS packet");
    }

    static MdnsPacket parse(byte[] packet, int length) {
        require(length >= 12 && length <= MAX_PACKET && length <= packet.length);
        Reader r = new Reader(packet, length);
        int id = r.u16(), flags = r.u16();
        require((flags & 0x7a0f) == 0);
        MdnsPacket m = new MdnsPacket(id, (flags & 0x8000) != 0);
        int questions = r.u16(), answers = r.u16(), authority = r.u16(), additional = r.u16();
        require(questions <= 32);
        for (int i = 0; i < questions; i++) {
            List<String> name = r.name(length);
            int type = r.u16(), klass = r.u16();
            if ((klass & 32767) == 1) m.questions.add(new Question(name, type, (klass & 32768) != 0));
        }
        for (int i = 0; i < answers + authority + additional; i++) {
            List<String> name = r.name(length);
            int type = r.u16(), klass = r.u16() & 32767;
            long ttl = ((long) r.u16() << 16) | r.u16();
            int size = r.u16(), start = r.at, end = start + size, port = 0;
            require(end <= length);
            List<String> target = null;
            if (klass == 1 && (type == PTR || type == SRV)) {
                if (type == SRV) {
                    require(size >= 7);
                    r.at += 4;
                    port = r.u16();
                }
                target = r.name(end);
                require(!target.isEmpty() && r.at == end);
            }
            if (klass == 1) m.records.add(new Record(name, type, ttl, Arrays.copyOfRange(packet, start, end), target, port));
            r.at = end;
        }
        return m;
    }

    static final class Writer {
        final ByteArrayOutputStream questions = new ByteArrayOutputStream(), answers = new ByteArrayOutputStream();
        final boolean response, legacy;
        int queryCount, answerCount;
        Writer(boolean response, boolean legacy) { this.response = response; this.legacy = legacy; }
        void question(List<String> name, int type) {
            putName(questions, name);
            put16(questions, type);
            put16(questions, 1);
            queryCount++;
        }
        void answer(List<String> name, int type, int ttl, byte[] payload) {
            putName(answers, name);
            put16(answers, type);
            put16(answers, legacy || type == PTR ? 1 : 0x8001);
            put16(answers, ttl >>> 16);
            put16(answers, ttl);
            put16(answers, payload.length);
            answers.write(payload, 0, payload.length);
            answerCount++;
        }
        byte[] bytes(int id) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            put16(out, id);
            put16(out, response ? 0x8400 : 0);
            put16(out, queryCount);
            put16(out, answerCount);
            put16(out, 0);
            put16(out, 0);
            byte[] q = questions.toByteArray(), a = answers.toByteArray();
            out.write(q, 0, q.length);
            out.write(a, 0, a.length);
            return out.toByteArray();
        }
    }

    private static void put16(ByteArrayOutputStream out, int n) { out.write(n >>> 8); out.write(n); }
    private static void putName(ByteArrayOutputStream out, List<String> name) {
        int size = 1;
        for (String label : name) {
            byte[] bytes = label.getBytes(StandardCharsets.UTF_8);
            size += 1 + bytes.length;
            if (bytes.length == 0 || bytes.length > 63 || size > 255) throw new IllegalArgumentException("Invalid mDNS name");
            out.write(bytes.length);
            out.write(bytes, 0, bytes.length);
        }
        out.write(0);
    }

    static byte[] target(List<String> name, int port) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        if (port != 0) { put16(out, 0); put16(out, 0); put16(out, port); }
        putName(out, name);
        return out.toByteArray();
    }
}
