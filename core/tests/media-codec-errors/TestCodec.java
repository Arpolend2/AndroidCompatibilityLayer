import android.media.MediaCodec;
import android.media.MediaFormat;
import android.os.Handler;
import android.os.Looper;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

public class TestCodec {
    static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    static MediaCodec make() throws Exception {
        MediaCodec c = MediaCodec.createDecoderByType("video/avc");
        c.configure(MediaFormat.createVideoFormat("video/avc", 16, 16), null, (android.media.MediaCrypto) null, 0);
        return c;
    }

    static void concurrentFlush() throws Exception {
        MediaCodec codec = make();
        codec.start();
        int input = codec.dequeueInputBuffer(0);
        CountDownLatch entered = new CountDownLatch(1), proceed = new CountDownLatch(1);
        AtomicReference<Throwable> failure = new AtomicReference<>();
        megler.MediaCodecNative.decodeEntered = entered;
        megler.MediaCodecNative.decodeContinue = proceed;
        megler.MediaCodecNative.flushCalled = false;
        Thread decode = new Thread(() -> {
            try { codec.queueInputBuffer(input, 0, 0, 100, MediaCodec.BUFFER_FLAG_END_OF_STREAM); }
            catch (Throwable t) { failure.compareAndSet(null, t); }
        });
        Thread flush = new Thread(() -> {
            try { codec.flush(); }
            catch (Throwable t) { failure.compareAndSet(null, t); }
        });
        decode.start();
        try {
            check(entered.await(5, TimeUnit.SECONDS), "decode entered");
            flush.start();
            long until = System.nanoTime() + TimeUnit.SECONDS.toNanos(3);
            while (flush.getState() != Thread.State.BLOCKED && flush.isAlive() && System.nanoTime() < until)
                Thread.yield();
            check(flush.getState() == Thread.State.BLOCKED && !megler.MediaCodecNative.flushCalled,
                    "flush waits for in-flight decode");
        } finally {
            proceed.countDown();
            decode.join(5000);
            if (flush.getState() != Thread.State.NEW) flush.join(5000);
            megler.MediaCodecNative.decodeEntered = null;
            megler.MediaCodecNative.decodeContinue = null;
        }
        check(!decode.isAlive() && !flush.isAlive() && failure.get() == null, "decode and flush completed");
        check(megler.MediaCodecNative.flushCalled, "decoder flushed");
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        check(codec.dequeueOutputBuffer(info, 0) < 0, "pre-flush output discarded");
        codec.queueInputBuffer(codec.dequeueInputBuffer(0), 0, 0, 101, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
        int output = codec.dequeueOutputBuffer(info, 0);
        check(output >= 0 && info.presentationTimeUs == 101, "post-flush output survives");
        codec.releaseOutputBuffer(output, false);
        codec.release();
    }

    public static void main(String[] args) throws Exception {
        MediaCodec c = make();
        c.start();
        int held = c.dequeueInputBuffer(0);
        c.flush();
        try {
            c.queueInputBuffer(held, 0, 0, 0, 0);
            throw new AssertionError("flushed input remained owned");
        } catch (MediaCodec.CodecException expected) {}
        held = c.dequeueInputBuffer(0);
        try {
            c.queueInputBuffer(held, -1, 0, 0, 0);
            throw new AssertionError("invalid input range accepted");
        } catch (IllegalArgumentException expected) {}
        megler.MediaCodecNative.fail = true;
        try {
            c.queueInputBuffer(held, 0, 0, 42, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
            throw new AssertionError("synchronous error missing");
        } catch (MediaCodec.CodecException expected) {}
        try {
            c.dequeueOutputBuffer(new MediaCodec.BufferInfo(), 0);
            throw new AssertionError("decoder did not remain failed");
        } catch (MediaCodec.CodecException expected) {}
        megler.MediaCodecNative.fail = false;
        c.flush();
        c.queueInputBuffer(c.dequeueInputBuffer(0), 0, 0, 43, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        int output = c.dequeueOutputBuffer(info, 0);
        check(output >= 0 && info.presentationTimeUs == 43 && (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0, "EOS after flush");
        c.releaseOutputBuffer(output, false);
        c.release();

        c = make();
        Handler handler = new Handler(new Looper());
        int[] events = new int[3];
        c.setCallback(new MediaCodec.Callback() {
            public void onInputBufferAvailable(MediaCodec codec, int index) { events[0]++; }
            public void onOutputBufferAvailable(MediaCodec codec, int index, MediaCodec.BufferInfo bi) { events[1]++; }
            public void onOutputFormatChanged(MediaCodec codec, MediaFormat format) {}
            public void onError(MediaCodec codec, MediaCodec.CodecException error) { events[2]++; }
        }, handler);
        c.start();
        handler.runAll();
        check(events[0] == 8, "initial async inputs");
        events[0] = 0;
        megler.MediaCodecNative.fail = true;
        c.queueInputBuffer(0, 0, 0, 44, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
        handler.runAll();
        check(events[0] == 0 && events[1] == 0 && events[2] == 1, "async callback, stale input and EOS");
        megler.MediaCodecNative.fail = false;
        c.flush();
        c.start();
        handler.runAll();
        check(events[0] == 8 && events[1] == 0 && events[2] == 1, "async input after flush");
        c.queueInputBuffer(0, 0, 0, 45, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
        handler.runAll();
        check(events[1] == 1, "async EOS after successful decode");
        c.release();
        concurrentFlush();
        System.out.println("MediaCodec error checks passed");
    }
}
