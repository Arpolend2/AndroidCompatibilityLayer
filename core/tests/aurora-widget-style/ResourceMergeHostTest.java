package android.content.res;

import android.util.TypedValue;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicReference;

public final class ResourceMergeHostTest {
    private static final int STYLE_A = 0x7f030001, STYLE_B = 0x7f030002;
    private static final int ATTR_A = 0x7f010001, ATTR_B = 0x7f010002;

    private static final class FakeResources extends Resources {
        final Bag first = new Bag(), second = new Bag();
        final byte[] xml;

        FakeResources() {
            super((ClassLoader) null);
            first.put(ATTR_A, TypedValue.TYPE_INT_DEC, 1, null, 0, STYLE_A);
            first.put(ATTR_B, TypedValue.TYPE_INT_DEC, 1, null, 0, STYLE_A);
            second.put(ATTR_A, TypedValue.TYPE_INT_DEC, 2, null, 0, STYLE_B);
            second.put(ATTR_B, TypedValue.TYPE_INT_DEC, 2, null, 0, STYLE_B);
            xml = xml();
        }

        @Override public Bag meglerBag(int id) {
            return id == STYLE_A ? first : id == STYLE_B ? second : null;
        }

        @Override public byte[] meglerFile(String path, int id) { return xml; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static byte[] xml() {
        ByteBuffer b = ByteBuffer.allocate(160).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 3).putShort((short) 8).putInt(b.capacity());
        b.putShort((short) 0x180).putShort((short) 8).putInt(12).putInt(0x00010001);
        b.putShort((short) 0x102).putShort((short) 16).putInt(116).putInt(1).putInt(-1);
        b.putInt(-1).putInt(0).putShort((short) 20).putShort((short) 20).putShort((short) 4);
        b.putShort((short) 0).putShort((short) 0).putShort((short) 0);
        int[] types = { TypedValue.TYPE_REFERENCE, TypedValue.TYPE_ATTRIBUTE,
                TypedValue.TYPE_REFERENCE, TypedValue.TYPE_INT_DEC };
        int[] values = { 0x00020001, 0x00030002, 0x01020003, 0x00040004 };
        for (int i = 0; i < types.length; i++)
            b.putInt(-1).putInt(0).putInt(-1).putShort((short) 8).put((byte) 0)
                    .put((byte) types[i]).putInt(values[i]);
        b.putShort((short) 0x103).putShort((short) 16).putInt(24)
                .putInt(1).putInt(-1).putInt(-1).putInt(0);
        return b.array();
    }

    private static void checkXml(FakeResources resources, int resourceId, int packageId) throws Exception {
        XmlBlock.Parser parser = (XmlBlock.Parser) resources.meglerXml("test.xml", resourceId);
        check(parser.next() == org.xmlpull.v1.XmlPullParser.START_TAG, "XML start tag");
        check(parser.getAttributeNameResource(0) == (packageId | 0x00010001), "XML attribute package");
        check(parser.getAttributeData(0) == (packageId | 0x00020001), "XML reference package");
        check(parser.getAttributeData(1) == (packageId | 0x00030002), "XML theme attribute package");
        check(parser.getAttributeData(2) == 0x01020003, "platform reference remains unchanged");
        check(parser.getAttributeData(3) == 0x00040004, "integer remains unchanged");
    }

    public static void main(String[] args) throws Exception {
        FakeResources resources = new FakeResources();
        checkXml(resources, 0x02040001, 0x02000000);
        checkXml(resources, 0x7f040001, 0x7f000000);
        checkXml(resources, 0x01040001, 0);

        Resources.Theme source = resources.newTheme(), copy = resources.newTheme();
        source.applyStyle(STYLE_A, true);
        copy.setTo(source);
        AtomicReference<Throwable> failure = new AtomicReference<>();
        CountDownLatch start = new CountDownLatch(1);
        Thread writer = new Thread(() -> {
            try {
                start.await();
                for (int i = 0; i < 1000; i++) source.applyStyle((i & 1) == 0 ? STYLE_B : STYLE_A, true);
            } catch (Throwable t) { failure.compareAndSet(null, t); }
        });
        Thread reader = new Thread(() -> {
            try {
                start.await();
                TypedValue a = new TypedValue(), b = new TypedValue();
                for (int i = 0; i < 1000; i++) {
                    copy.setTo(source);
                    check(copy.resolveAttribute(ATTR_A, a, false), "first copied attribute");
                    check(copy.resolveAttribute(ATTR_B, b, false), "second copied attribute");
                    check(a.data == b.data, "copied theme is a consistent snapshot");
                }
            } catch (Throwable t) { failure.compareAndSet(null, t); }
        });
        writer.start();
        reader.start();
        start.countDown();
        writer.join();
        reader.join();
        if (failure.get() != null) throw new AssertionError(failure.get());
        copy.rebase();
        TypedValue value = new TypedValue();
        check(copy.resolveAttribute(ATTR_A, value, false), "rebase preserves copied style");
        System.out.println("ResourceMergeHostTest passed");
    }
}
