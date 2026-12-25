package org.megler.droid;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.os.Build;
import android.util.Log;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.ShortBuffer;
import java.util.ArrayDeque;

/**
 * megler_codec_host's sound (core/include/megler.h) by this device's own decoders, android.media.MediaCodec (Android 4.1
 * and later): an app's AAC and MP3, which the core hands over a packet at a time (jni/droid_codec.c). Without it the core
 * had AAC alone (its libxaac) and no MP3, and VK's music played on in silence. Pictures (H.264, H.265) are not done here
 * yet: they are not listed, as before.
 *
 * Each decoder is a {@link Codec}, used by one thread at a time. What it decodes comes out in blocks of 16-bit samples,
 * two channels at most (more are mixed down to two, as the contract asks).
 */
@SuppressWarnings("deprecation")
final class HostCodec {
    private HostCodec() {}

    static final int AAC = 3, MP3 = 4;
    private static final String TAG = "Megler";

    private static String mime(int kind) { return kind == AAC ? "audio/mp4a-latm" : kind == MP3 ? "audio/mpeg" : null; }

    /** Whether this device has a decoder of the kind. */
    static boolean supports(int kind) {
        String m = mime(kind);
        if (m == null) return false;
        try {
            int n = MediaCodecList.getCodecCount();
            for (int i = 0; i < n; i++) {
                MediaCodecInfo info = MediaCodecList.getCodecInfoAt(i);
                if (info.isEncoder()) continue;
                for (String t : info.getSupportedTypes())
                    if (t.equalsIgnoreCase(m)) return true;
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "codec: the device's decoders could not be listed: " + e);
        }
        return false;
    }

    /** A block of sound out of a decoder. */
    static final class Block {
        short[] samples;
        int frames, rate, channels;
        long timeUs;
    }

    static final class Codec {
        final MediaCodec codec;
        final String what;
        final MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        ByteBuffer[] inputs, outputs;          // (before Android 5.0: the codec's buffers, by index)
        int rate, channels;                    // what comes out, as the decoder last said
        boolean ended;                         // the end of the stream went in (drain), and not yet started afresh
        boolean done;                          // ... and came out
        final ArrayDeque<Block> waiting = new ArrayDeque<Block>();
        // What pull hands the native half: the block taken last.
        short[] samples = new short[0];
        int frames, outRate, outChannels;
        long timeUs;

        Codec(MediaCodec codec, String what, int rate, int channels) {
            this.codec = codec;
            this.what = what;
            this.rate = rate;
            this.channels = channels;
        }
    }

    /** A decoder for the kind: `config` is AAC's AudioSpecificConfig (csd-0), nothing for MP3. Null where there is none. */
    static Codec open(int kind, int rate, int channels, byte[] config) {
        String m = mime(kind);
        if (m == null) return null;
        MediaCodec c = null;
        try {
            c = MediaCodec.createDecoderByType(m);
            MediaFormat f = MediaFormat.createAudioFormat(m, rate, channels);
            if (config != null && config.length > 0) f.setByteBuffer("csd-0", ByteBuffer.wrap(config));
            if (kind == AAC) f.setInteger(MediaFormat.KEY_IS_ADTS, 0);
            c.configure(f, null, null, 0);
            c.start();
            Codec k = new Codec(c, m, rate, channels);
            if (Build.VERSION.SDK_INT < 21) {
                k.inputs = c.getInputBuffers();
                k.outputs = c.getOutputBuffers();
            }
            Log.i(TAG, "codec: " + m + " at " + rate + " Hz, " + channels + " channel(s), by the device's " + name(c));
            return k;
        } catch (Exception e) {
            Log.w(TAG, "codec: the device has no decoder of " + m + " for " + rate + " Hz, " + channels + " channel(s): " + e);
            if (c != null) {
                try { c.release(); } catch (RuntimeException ignored) {}
            }
            return null;
        }
    }

    private static String name(MediaCodec c) {
        if (Build.VERSION.SDK_INT >= 18) return Api18.name(c);
        return "decoder";
    }

    @android.annotation.TargetApi(18)
    private static final class Api18 {
        static String name(MediaCodec c) { return c.getName(); }
    }

    @android.annotation.TargetApi(21)
    private static final class Api21 {
        static ByteBuffer input(MediaCodec c, int i) { return c.getInputBuffer(i); }
        static ByteBuffer output(MediaCodec c, int i) { return c.getOutputBuffer(i); }
    }

    private static ByteBuffer input(Codec k, int i) {
        return Build.VERSION.SDK_INT >= 21 ? Api21.input(k.codec, i) : k.inputs[i];
    }

    private static ByteBuffer output(Codec k, int i) {
        return Build.VERSION.SDK_INT >= 21 ? Api21.output(k.codec, i) : k.outputs[i];
    }

    /**
     * One output of the decoder taken into `waiting`, if one is ready within `timeoutUs`. False when none came (or the
     * end of the stream did).
     */
    private static boolean takeOutput(Codec k, long timeoutUs) {
        if (k.done) return false;
        int i = k.codec.dequeueOutputBuffer(k.info, timeoutUs);
        if (i == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
            MediaFormat f = k.codec.getOutputFormat();
            if (f.containsKey(MediaFormat.KEY_SAMPLE_RATE)) k.rate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE);
            if (f.containsKey(MediaFormat.KEY_CHANNEL_COUNT)) k.channels = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
            return true;
        }
        if (i == MediaCodec.INFO_OUTPUT_BUFFERS_CHANGED) {
            if (Build.VERSION.SDK_INT < 21) k.outputs = k.codec.getOutputBuffers();
            return true;
        }
        if (i < 0) return false;
        boolean end = (k.info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
        if (k.info.size > 0) {
            ByteBuffer b = output(k, i);
            b.position(k.info.offset);
            b.limit(k.info.offset + k.info.size);
            ShortBuffer s = b.slice().order(ByteOrder.nativeOrder()).asShortBuffer();
            int ch = Math.max(1, k.channels), total = s.remaining(), frames = total / ch;
            short[] all = new short[frames * ch];
            s.get(all, 0, frames * ch);
            Block blk = new Block();
            blk.rate = k.rate;
            blk.timeUs = k.info.presentationTimeUs;
            blk.frames = frames;
            if (ch <= 2) {
                blk.samples = all;
                blk.channels = ch;
            } else {
                // More than two channels: front left and right, with the centre (Android's order: FL, FR, FC, LFE...)
                // mixed into both at -3 dB.
                short[] two = new short[frames * 2];
                for (int f = 0; f < frames; f++) {
                    int c = ch >= 3 ? all[f * ch + 2] : 0;
                    int l = all[f * ch] + c * 707 / 1000, r = all[f * ch + 1] + c * 707 / 1000;
                    two[f * 2] = (short) Math.max(-32768, Math.min(32767, l));
                    two[f * 2 + 1] = (short) Math.max(-32768, Math.min(32767, r));
                }
                blk.samples = two;
                blk.channels = 2;
            }
            k.waiting.add(blk);
        }
        k.codec.releaseOutputBuffer(i, false);
        if (end) k.done = true;
        return !end;
    }

    /** A packet to decode, with its time. False when the decoder failed on it. */
    static boolean push(Codec k, byte[] data, int size, long timeUs) {
        try {
            if (k.ended) {
                // Samples after the end of the stream: what the decoder still held comes out first, then it starts afresh.
                for (int n = 0; n < 50 && takeOutput(k, 10000); n++) { }
                k.codec.flush();
                k.ended = k.done = false;
            }
            for (int tries = 0; tries < 200; tries++) {
                int i = k.codec.dequeueInputBuffer(5000);
                if (i >= 0) {
                    ByteBuffer b = input(k, i);
                    b.clear();
                    if (b.remaining() < size) {
                        Log.w(TAG, "codec: a packet of " + size + " bytes is more than " + k.what + "'s input buffer holds (" + b.remaining() + ")");
                        k.codec.queueInputBuffer(i, 0, 0, timeUs, 0);
                        return false;
                    }
                    b.put(data, 0, size);
                    k.codec.queueInputBuffer(i, 0, size, timeUs, 0);
                    return true;
                }
                // No input buffer free: the decoder's outputs are full. Taken out here, they wait for pull.
                while (takeOutput(k, 0)) { }
            }
            Log.w(TAG, "codec: " + k.what + " took no packet for a second");
            return false;
        } catch (RuntimeException e) {
            Log.w(TAG, "codec: " + k.what + " failed on a packet: " + e);
            return false;
        }
    }

    /** The end of the stream: what the decoder holds back comes out of the pulls that follow. */
    static void drain(Codec k) {
        try {
            if (k.ended) return;
            for (int tries = 0; tries < 200; tries++) {
                int i = k.codec.dequeueInputBuffer(5000);
                if (i >= 0) {
                    k.codec.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                    k.ended = true;
                    return;
                }
                while (takeOutput(k, 0)) { }
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "codec: " + k.what + " could not be drained: " + e);
        }
    }

    /** The next block of sound into the codec's fields (samples, frames, outRate, outChannels, timeUs); false when none is ready. */
    static boolean pull(Codec k) {
        try {
            if (k.waiting.isEmpty()) {
                // (After the end of the stream went in, a little longer: what is held back is on its way.)
                long wait = k.ended && !k.done ? 20000 : 0;
                for (int n = 0; n < 4 && k.waiting.isEmpty() && takeOutput(k, wait); n++) { }
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "codec: " + k.what + " failed: " + e);
        }
        Block b = k.waiting.poll();
        if (b == null) return false;
        k.samples = b.samples;
        k.frames = b.frames;
        k.outRate = b.rate;
        k.outChannels = b.channels;
        k.timeUs = b.timeUs;
        return true;
    }

    /** What was pushed and not pulled is dropped: the app has sought. */
    static void flush(Codec k) {
        try {
            k.codec.flush();
        } catch (RuntimeException e) {
            Log.w(TAG, "codec: " + k.what + " could not be flushed: " + e);
        }
        k.waiting.clear();
        k.ended = k.done = false;
    }

    static void close(Codec k) {
        try {
            k.codec.stop();
        } catch (RuntimeException ignored) {
        }
        try {
            k.codec.release();
        } catch (RuntimeException ignored) {
        }
        k.waiting.clear();
    }
}
