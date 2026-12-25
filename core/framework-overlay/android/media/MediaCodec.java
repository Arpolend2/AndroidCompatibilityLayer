// Overlay of core/framework/src/android/media/MediaCodec.java (tools/build-framework.sh).
// It differs in when an input buffer is handed back: not while as many outputs as a decoder has buffers for wait to be
// released (PENDING_VIDEO pictures, PENDING_AUDIO blocks of sound); it is held, and handed back (to dequeueInputBuffer,
// or to Callback.onInputBufferAvailable) when releaseOutputBuffer brings the outputs waiting below that again.
//
// Why. The original hands an input buffer back as soon as queueInputBuffer has decoded it, whatever has come out, so the
// decoder never fills. Android's decoders do fill: an input buffer stays the decoder's until the decoder has room for what
// it makes, and players pace themselves by it. ExoPlayer feeds a renderer for as long as dequeueInputBuffer gives it a
// buffer and its source has samples, and its source holds up to fifty seconds: given buffers without end, it decodes
// everything loaded in one turn of its loop -- seconds of decoding in a call that is meant to take milliseconds, and every
// picture kept until its time to be shown (at 720p, 1.4 MB each). The NDK's decoder in this layer (core/src/ndk/mg_media.c)
// learned the same from Unity, which played a film's whole sound in its first seconds. It differs too in where a video
// frame goes for a SurfaceTexture's Surface (drawSurfaceTexture: the texture's front buffer at the picture's own size, or,
// for a picture decoded on the graphics processor, the texture's frame there, MediaCodecNative.showFrame), and in saying
// INFO_OUTPUT_BUFFERS_CHANGED when its output slots grow (mBuffersChanged), and in handing AAC's DRC keys to the decoder
// (MediaCodecNative.setDrc, for libxaac's: core/src/xaac/mg_xaac.h), and in saying each decoder's hand-overs in the log
// (meglerSay: configured, started, flushed, its output surface changed, stopped, released), and in keeping which buffers
// are the app's, as Android's MediaCodec does (BufferInfo.mOwnedByClient there): an input buffer is the app's from
// dequeueInputBuffer or onInputBufferAvailable until it queues it, an output from dequeueOutputBuffer or
// onOutputBufferAvailable until it releases it, and a flush or a stop makes every buffer the codec's again -- one the app
// queues or releases that is not its own is refused (CodecException, -EACCES), and a flush waits for a sample being
// decoded and lets nothing queued before it reach the decoder or the app after it. Everything else is the original's,
// unchanged.
package android.media;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.Handler;
import android.os.Looper;
import android.view.Surface;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayDeque;

/**
 * A decoder (megler.MediaCodecNative). Input is decoded as it is queued, on the queuing thread; outputs wait in order for
 * dequeueOutputBuffer, or go to the Callback on its handler (the async mode ExoPlayer uses). A video frame released with render
 * is drawn into the output Surface (a SurfaceView's software buffer), scaled to it; to a SurfaceTexture's Surface it goes at its
 * own size, as a decoder's buffers do on Android, for the consumer to scale (drawSurfaceTexture). No encoders, no DRM.
 */
@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class MediaCodec {
    public static final int BUFFER_FLAG_CODEC_CONFIG = 2;
    public static final int BUFFER_FLAG_DECODE_ONLY = 32;
    public static final int BUFFER_FLAG_END_OF_STREAM = 4;
    public static final int BUFFER_FLAG_KEY_FRAME = 1;
    public static final int BUFFER_FLAG_MUXER_DATA = 16;
    public static final int BUFFER_FLAG_PARTIAL_FRAME = 8;
    public static final int BUFFER_FLAG_SYNC_FRAME = 1;
    public static final int CONFIGURE_FLAG_DETACHED_SURFACE = 8;
    public static final int CONFIGURE_FLAG_ENCODE = 1;
    public static final int CONFIGURE_FLAG_USE_BLOCK_MODEL = 2;
    public static final int CONFIGURE_FLAG_USE_CRYPTO_ASYNC = 4;
    public static final int CRYPTO_MODE_AES_CBC = 2;
    public static final int CRYPTO_MODE_AES_CTR = 1;
    public static final int CRYPTO_MODE_UNENCRYPTED = 0;
    public static final int INFO_OUTPUT_BUFFERS_CHANGED = -3;
    public static final int INFO_OUTPUT_FORMAT_CHANGED = -2;
    public static final int INFO_TRY_AGAIN_LATER = -1;
    public static final java.lang.String PARAMETER_KEY_HDR10_PLUS_INFO = "hdr10-plus-info";
    public static final java.lang.String PARAMETER_KEY_LOW_LATENCY = "low-latency";
    public static final java.lang.String PARAMETER_KEY_OFFSET_TIME = "time-offset-us";
    public static final java.lang.String PARAMETER_KEY_QP_OFFSET_MAP = "qp-offset-map";
    public static final java.lang.String PARAMETER_KEY_QP_OFFSET_RECTS = "qp-offset-rects";
    public static final java.lang.String PARAMETER_KEY_REQUEST_SYNC_FRAME = "request-sync";
    public static final java.lang.String PARAMETER_KEY_SUSPEND = "drop-input-frames";
    public static final java.lang.String PARAMETER_KEY_SUSPEND_TIME = "drop-start-time-us";
    public static final java.lang.String PARAMETER_KEY_TUNNEL_PEEK = "tunnel-peek";
    public static final java.lang.String PARAMETER_KEY_VIDEO_BITRATE = "video-bitrate";
    public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT = 1;
    public static final int VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING = 2;
    /* ST_FLUSHED: flushed in the asynchronous mode, until start() (Android's FLUSHED): no callbacks, no buffer the app's. */
    private static final int INPUTS = 8, ST_UNINITIALIZED = 0, ST_CONFIGURED = 1, ST_RUNNING = 2, ST_RELEASED = 3, ST_FLUSHED = 4;
    /** Android's status for a buffer that is not the app's (MediaCodec::onQueueInputBuffer, onReleaseOutputBuffer): -EACCES. */
    private static final int ERROR_NOT_OWNED = -13;
    /** Outputs that may wait to be released before input buffers are held back: what a phone's decoders have buffers for. */
    private static final int PENDING_VIDEO = 8, PENDING_AUDIO = 16;
    /** Input buffers decoded while too many outputs waited: handed back as outputs are released. */
    private final ArrayDeque<Integer> mHeldInputs = new ArrayDeque<>();
    private static final class Out { int index = -1; long pts; int flags, size; long frame; ByteBuffer data; boolean owned; }
    /* Which input buffers are the app's now (dequeued, or handed to onInputBufferAvailable, and not queued since). */
    private final boolean[] mInOwned = new boolean[INPUTS];
    /*
     * Held while a sample is decoded (queueInputBuffer) and while the decoder is flushed, stopped, reset or let go: a flush
     * waits for a sample being decoded, and a sample queued before a flush (from another thread, with a buffer that was the
     * app's then) is not given to the decoder after it. TikTok Lite's player flushes its H.265 decoder on one thread to play
     * the next clip on it while its other threads still queue and release; here the flush made the shell's decoder anew
     * (some 100 ms to 1 s), and a sample of the clip before, or one of its outputs released late, could land on the next
     * clip's decoder -- the next clip then never showed a picture (0.1.0.916, at a swipe).
     */
    private final Object mDecodeLock = new Object();
    private final String mName, mMime;
    private final boolean mVideo;
    private long mNative;
    private int mState = ST_UNINITIALIZED, mGeneration, mScaling = VIDEO_SCALING_MODE_SCALE_TO_FIT;
    private final Object mLock = new Object();
    private Surface mSurface;
    private MediaFormat mInputFormat, mOutputFormat;
    private ByteBuffer[] mInputs;
    private final ArrayDeque<Integer> mFreeInputs = new ArrayDeque<>();
    private final ArrayDeque<Out> mQueue = new ArrayDeque<>();
    private Out[] mSlots = new Out[16];
    /* The slots grew since an output was last dequeued: INFO_OUTPUT_BUFFERS_CHANGED comes first, for an app that keeps
       getOutputBuffers()'s array (TikTok Lite's player, which held more than sixteen outputs and indexed its array of
       sixteen with 16 and 17: ArrayIndexOutOfBoundsException, and its next video never played). */
    private boolean mBuffersChanged;
    private boolean mFormatPending;
    private CodecException mError;
    private int mOutW, mOutH, mRate, mChannels;
    private Callback mCallback; private Handler mCallbackHandler;
    private OnFrameRenderedListener mRendered; private Handler mRenderedHandler;
    private Bitmap mFrame;
    /* The frames handed to a SurfaceTexture, three in turn (drawSurfaceTexture). */
    private final Bitmap[] mTextureFrames = new Bitmap[3];
    private int mTextureNext;
    private final Paint mPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final long[] mInfo = new long[3];
    private static final class VideoPostStats {
        boolean reported;
        long since, frames, totalUs, maxUs, slow;
    }
    private static final class VideoStageStats {
        boolean reported;
        long since, frames;
        final long[] totalUs = new long[4], maxUs = new long[4], slow = new long[4];
    }
    private final VideoPostStats mSurfacePost = new VideoPostStats(), mTexturePost = new VideoPostStats();
    private final VideoStageStats mSurfaceStages = new VideoStageStats();
    /*
     * Each decoder's hand-overs said in the log (MeglerMedia): configured (where its output goes, sync or async), started,
     * flushed, its output surface changed, stopped, released -- with what it holds then: outputs the app has not released,
     * input buffers held back for them, the samples and outputs so far. A player that stops for good at a swipe (TikTok Lite,
     * 0.1.0.916: the next clip never started, nothing said why) shows there which decoder was handed what, and what it was
     * still waiting for. A few lines a clip; at most 3000 a run.
     */
    private static final java.util.concurrent.atomic.AtomicInteger sMeglerNo = new java.util.concurrent.atomic.AtomicInteger();
    private static final java.util.concurrent.atomic.AtomicInteger sMeglerSaid = new java.util.concurrent.atomic.AtomicInteger();
    private final int mMeglerNo = sMeglerNo.incrementAndGet();
    private long mMeglerQueued, mMeglerOut, mMeglerRendered;
    private void meglerSay(String what) {
        if (sMeglerSaid.incrementAndGet() > 3000) return;
        int pending, held;
        long queued, out, rendered;
        synchronized (mLock) { pending = pendingOutputs(); held = mHeldInputs.size(); queued = mMeglerQueued; out = mMeglerOut; rendered = mMeglerRendered; }
        android.util.Log.i("MeglerMedia", "codec #" + mMeglerNo + " (" + mMime + "): " + what + "; " + queued + " samples in, " + out + " outputs out ("
            + rendered + " rendered), " + pending + " not released by the app, " + held + " input buffers held back for them; on "
            + Thread.currentThread().getName());
    }
    /** What a surface is, for the log: a TextureView's texture, a SurfaceView's, another texture of the app's (and its class), or none. */
    static String meglerSurface(Surface s) {
        if (s == null) return "no surface";
        String own = s.getClass() == Surface.class ? "" : " (a " + s.getClass().getName() + ")";
        String valid = s.isValid() ? "" : ", not valid";
        android.graphics.SurfaceTexture t = s.meglerTexture;
        if (t != null) {
            android.view.View v = t.meglerView;
            return "the surface of texture @" + Integer.toHexString(System.identityHashCode(t)) + own + (v != null ? ", shown by a " + v.getClass().getName() : ", shown by no view")
                + valid;
        }
        if (s.meglerView != null) return "the surface of a " + s.meglerView.getClass().getName() + own + valid;
        return "a surface of no view" + own + valid;
    }

    private MediaCodec(String name, String mime) throws IOException {
        mName = name; mMime = mime; mVideo = mime.startsWith("video/");
        mNative = megler.MediaCodecNative.create(mime);
        if (mNative == 0) throw new IOException("Failed to initialize " + name + ", error 0xfffffff4");
    }
    protected MediaCodec() { mName = ""; mMime = ""; mVideo = false; }
    public static MediaCodec createByCodecName(String name) throws IOException {
        MediaCodecInfo i = MediaCodecList.getInfoFor(name);
        if (i == null) throw new IllegalArgumentException("Failed to initialize " + name + ", error 0xfffffffe");
        if (i.isEncoder()) throw new IOException("Megler has no encoder " + name);
        return new MediaCodec(name, i.getSupportedTypes()[0]);
    }
    public static MediaCodec createByCodecNameForClient(String name, int pid, int uid) throws IOException { return createByCodecName(name); }
    public static MediaCodec createDecoderByType(String type) throws IOException {
        if (type == null) throw new NullPointerException();
        for (MediaCodecInfo i : MediaCodecList.infos()) for (String t : i.getSupportedTypes()) if (t.equalsIgnoreCase(type)) return new MediaCodec(i.getName(), t);
        throw new IOException("Failed to create a decoder for " + type + " (Megler decodes H.264, HEVC, AAC and MP3)");
    }
    public static MediaCodec createEncoderByType(String type) throws IOException { throw new IOException("Megler has no " + type + " encoder"); }
    public static Surface createPersistentInputSurface() { throw new IllegalArgumentException("Megler has no encoders"); }
    public static java.util.List getGloballyAvailableResources() { return new java.util.ArrayList(); }
    public static android.media.Image mapHardwareBuffer(android.hardware.HardwareBuffer b) { return null; }

    private static byte[] bytes(ByteBuffer b) {
        if (b == null) return null;
        ByteBuffer d = b.duplicate(); d.position(0); d.limit(b.limit());
        byte[] r = new byte[d.remaining()]; d.get(r); return r;
    }
    public void configure(MediaFormat format, Surface surface, MediaCrypto crypto, int flags) {
        synchronized (mLock) {
            if (mState != ST_UNINITIALIZED) throw new IllegalStateException("configure in state " + mState);
            if ((flags & CONFIGURE_FLAG_ENCODE) != 0) throw new IllegalStateException("Megler has no encoders");
            MediaFormat f = format != null ? new MediaFormat(format) : new MediaFormat();
            mInputFormat = f; mSurface = surface;
            int w = f.getInteger(MediaFormat.KEY_WIDTH, 0), h = f.getInteger(MediaFormat.KEY_HEIGHT, 0);
            int rate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE, 0), ch = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT, 0);
            if (MediaFormat.MIMETYPE_AUDIO_AAC.equalsIgnoreCase(mMime)) {
                // AAC's DRC keys, as Android's AAC decoders take them (libxaac's applies them: core/src/xaac/mg_xaac.h).
                int none = Integer.MIN_VALUE;
                megler.MediaCodecNative.setDrc(mNative, f.getInteger("aac-target-ref-level", none), f.getInteger("aac-encoded-target-level", none),
                    f.getInteger("aac-drc-cut-level", none), f.getInteger("aac-drc-boost-level", none), f.getInteger("aac-drc-heavy-compression", none),
                    f.getInteger("aac-drc-effect-type", none));
            }
            if (!megler.MediaCodecNative.configure(mNative, w, h, rate, ch, bytes(f.getByteBuffer("csd-0")), bytes(f.getByteBuffer("csd-1")), bytes(f.getByteBuffer("csd-2"))))
                throw new CodecException(0x80001000, "the codec refused the format " + format);
            int max = f.getInteger(MediaFormat.KEY_MAX_INPUT_SIZE, 0);
            if (max <= 0) max = mVideo ? Math.max(1 << 20, w * h * 3 / 2) : 1 << 16;
            mInputs = new ByteBuffer[INPUTS];
            for (int i = 0; i < INPUTS; i++) mInputs[i] = ByteBuffer.allocateDirect(max).order(ByteOrder.nativeOrder());
            if (mVideo) {
                int s = megler.MediaCodecNative.size(mNative);
                mOutW = s > 0 ? s >>> 16 : w; mOutH = s > 0 ? s & 0xffff : h;
                mOutputFormat = videoFormat(mOutW, mOutH);
            } else {
                mRate = rate > 0 ? rate : 44100; mChannels = ch > 0 ? ch : 2;
                mOutputFormat = audioFormat(mRate, mChannels);
            }
            mState = ST_CONFIGURED;
        }
        meglerSay("configured, " + (mVideo ? mOutW + "x" + mOutH + ", its pictures to " + meglerSurface(surface) : mRate + " Hz, " + mChannels + " channels")
            + (mCallback != null ? ", its buffers through a callback on " + meglerLooperName(mCallbackHandler) : ""));
    }
    private static String meglerLooperName(Handler h) {
        Looper l = h != null ? h.getLooper() : null;
        Thread t = l != null ? l.getThread() : null;
        return t != null ? "\"" + t.getName() + "\"" : "no thread";
    }
    public void configure(MediaFormat format, Surface surface, int flags, MediaDescrambler d) { configure(format, surface, (MediaCrypto) null, flags); }
    private static MediaFormat videoFormat(int w, int h) {
        MediaFormat f = MediaFormat.createVideoFormat("video/raw", w, h);
        f.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        f.setInteger("crop-left", 0); f.setInteger("crop-top", 0); f.setInteger("crop-right", w - 1); f.setInteger("crop-bottom", h - 1);
        f.setInteger("stride", w); f.setInteger("slice-height", h);
        return f;
    }
    private static MediaFormat audioFormat(int rate, int ch) {
        MediaFormat f = MediaFormat.createAudioFormat("audio/raw", rate, ch);
        f.setInteger("pcm-encoding", AudioFormat.ENCODING_PCM_16BIT);
        return f;
    }
    public void start() {
        int gen; Integer[] inputs;
        boolean fresh;
        synchronized (mLock) {
            if (mState == ST_UNINITIALIZED || mState == ST_RELEASED) throw new IllegalStateException("start in state " + mState);
            fresh = mState == ST_CONFIGURED;
            if (!fresh && mState != ST_FLUSHED) { meglerSay("started while it ran (nothing done)"); return; }
            mState = ST_RUNNING;
            if (fresh) giveAllBack();
            if (mCallback == null) { meglerSay(fresh ? "started" : "started again after a flush"); return; }
            gen = mGeneration; inputs = mFreeInputs.toArray(new Integer[0]);
        }
        meglerSay((fresh ? "started" : "started again after a flush") + ", " + inputs.length + " input buffers handed to the callback");
        for (Integer i : inputs) postInput(gen, i);
    }
    private void requireRunning() {
        if (mState != ST_RUNNING) throw new IllegalStateException("not executing (state " + mState + ")");
        if (mError != null) throw mError;
    }
    /** Every buffer the codec's again, none waiting (a start, a flush, a stop), with mLock held. */
    private void giveAllBack() {
        mFreeInputs.clear(); mHeldInputs.clear();
        for (int i = 0; i < INPUTS; i++) { mFreeInputs.add(i); mInOwned[i] = false; }
    }
    public int dequeueInputBuffer(long timeoutUs) {
        synchronized (mLock) {
            requireRunning();
            if (mCallback != null) throw new IllegalStateException("dequeueInputBuffer in async mode");
            long end = System.nanoTime() + timeoutUs * 1000;
            while (mFreeInputs.isEmpty()) {
                if (timeoutUs == 0) return INFO_TRY_AGAIN_LATER;
                long left = timeoutUs < 0 ? 100 : (end - System.nanoTime()) / 1000000;
                if (left <= 0) return INFO_TRY_AGAIN_LATER;
                try { mLock.wait(left); } catch (InterruptedException e) { return INFO_TRY_AGAIN_LATER; }
                requireRunning();
            }
            int i = mFreeInputs.poll();
            mInOwned[i] = true;
            return i;
        }
    }
    public ByteBuffer getInputBuffer(int i) { if (mInputs == null || i < 0 || i >= mInputs.length) return null; ByteBuffer b = mInputs[i]; b.clear(); return b; }
    public ByteBuffer[] getInputBuffers() { if (mInputs != null) for (ByteBuffer b : mInputs) b.clear(); return mInputs; }
    public android.media.Image getInputImage(int i) { return null; }
    public void queueInputBuffer(int index, int offset, int size, long ptsUs, int flags) {
        if (index < 0 || index >= INPUTS) throw new IllegalArgumentException("bad input index " + index);
        int gen;
        synchronized (mLock) {
            requireRunning();
            if (!mInOwned[index]) {
                meglerSay("input buffer " + index + " queued that is not the app's (refused, as Android does)");
                throw new CodecException(ERROR_NOT_OWNED, "input buffer " + index + " is not the app's: queued already, or handed out before a flush or a stop");
            }
            if (offset < 0 || size < 0 || offset > mInputs[index].capacity() - size)
                throw new IllegalArgumentException("invalid input range");
            mInOwned[index] = false;
            gen = mGeneration;
        }
        byte[] data = new byte[Math.max(0, size)];
        if (size > 0) { ByteBuffer d = mInputs[index].duplicate(); d.clear(); d.position(offset); d.get(data, 0, size); }
        synchronized (mDecodeLock) {
            boolean now;
            synchronized (mLock) { now = gen == mGeneration && mState == ST_RUNNING && mError == null; }
            // (A flush or a stop came between: the sample is of what came before it, and goes nowhere, as Android's would.)
            if (!now || !decode(data, size, ptsUs, flags, gen)) return;
        }
        boolean back;
        synchronized (mLock) {
            // (A flush or a stop since gave every buffer back to the codec, this one too.)
            if (gen != mGeneration || mState != ST_RUNNING || mError != null) return;
            mMeglerQueued++;
            back = pendingOutputs() < (mVideo ? PENDING_VIDEO : PENDING_AUDIO);
            if (back) { mFreeInputs.add(index); mLock.notifyAll(); } else mHeldInputs.add(index);
        }
        if (back && mCallback != null) postInput(gen, index);
    }
    /** Outputs made and not yet released, with mLock held. */
    private int pendingOutputs() { int n = 0; for (Out o : mSlots) if (o != null) n++; return n; }
    /** After an output is released: an input buffer held back is handed back when the outputs waiting are fewer than a decoder has. */
    private void handBack() {
        Integer index; int gen;
        synchronized (mLock) {
            if (mHeldInputs.isEmpty() || mState != ST_RUNNING || mError != null || pendingOutputs() >= (mVideo ? PENDING_VIDEO : PENDING_AUDIO)) return;
            index = mHeldInputs.poll(); gen = mGeneration;
            mFreeInputs.add(index); mLock.notifyAll();
        }
        if (mCallback != null) postInput(gen, index);
    }
    public void queueSecureInputBuffer(int index, int offset, CryptoInfo info, long ptsUs, int flags) {
        if (info != null && info.mode != CRYPTO_MODE_UNENCRYPTED) throw new CryptoException(CryptoException.ERROR_UNSUPPORTED_OPERATION, "Megler cannot decrypt protected media");
        int size = 0;
        if (info != null && info.numBytesOfClearData != null) for (int i = 0; i < info.numSubSamples; i++) size += info.numBytesOfClearData[i] + (info.numBytesOfEncryptedData != null ? info.numBytesOfEncryptedData[i] : 0);
        queueInputBuffer(index, offset, size, ptsUs, flags);
    }
    public void queueInputBuffers(int index, ArrayDeque infos) {
        for (Object o : infos) { BufferInfo b = (BufferInfo) o; queueInputBuffer(index, b.offset, b.size, b.presentationTimeUs, b.flags); }
    }
    public void queueSecureInputBuffers(int index, ArrayDeque infos, ArrayDeque cryptos) { throw new CryptoException(CryptoException.ERROR_UNSUPPORTED_OPERATION, "Megler cannot decrypt protected media"); }
    private boolean decode(byte[] data, int size, long pts, int flags, int generation) {
        if (megler.MediaCodecNative.decode(mNative, data, size, pts, flags) != 0) {
            CodecException error;
            int gen;
            boolean async;
            synchronized (mLock) {
                if (generation != mGeneration || mState != ST_RUNNING) return false;
                if (mError != null) return false;
                error = mError = new CodecException(0x80001000, "the decoder failed on an input buffer");
                gen = ++mGeneration;
                async = mCallback != null;
                mLock.notifyAll();
            }
            if (!async) throw error;
            postCallback(gen, () -> mCallback.onError(this, error));
            return false;
        }
        collect(generation);
        if ((flags & BUFFER_FLAG_END_OF_STREAM) != 0) { Out e = new Out(); e.pts = pts; e.flags = BUFFER_FLAG_END_OF_STREAM; emit(e, false, generation); }
        return true;
    }
    private void collect(int gen) {
        for (;;) {
            Out o = new Out();
            boolean changed = false;
            if (mVideo) {
                long f = megler.MediaCodecNative.nextFrame(mNative, mInfo);
                if (f == 0) return;
                o.frame = f; o.pts = mInfo[0];
                int w = (int) mInfo[1], h = (int) mInfo[2];
                o.size = Math.max(1, w * h * 3 / 2);
                if (w != mOutW || h != mOutH || mFormatPendingFirst) {
                    // (Said: the size the app learns from the format, its crop the whole picture -- how a player sizes its view.)
                    if (w != mOutW || h != mOutH) meglerSay("its output format now " + w + "x" + h + " (crop 0,0 to " + (w - 1) + "," + (h - 1) + "), from " + mOutW + "x" + mOutH);
                    mOutW = w; mOutH = h; mOutputFormat = videoFormat(w, h); changed = true;
                }
            } else {
                byte[] p = megler.MediaCodecNative.nextPcm(mNative, mInfo);
                if (p == null) return;
                o.data = ByteBuffer.allocateDirect(p.length).order(ByteOrder.nativeOrder()); o.data.put(p); o.data.flip();
                o.size = p.length; o.pts = mInfo[0];
                if ((int) mInfo[1] != mRate || (int) mInfo[2] != mChannels || mFormatPendingFirst) { mRate = (int) mInfo[1]; mChannels = (int) mInfo[2]; mOutputFormat = audioFormat(mRate, mChannels); changed = true; }
            }
            mFormatPendingFirst = false;
            emit(o, changed, gen);
        }
    }
    /* Android reports the output format once before the first output */
    private boolean mFormatPendingFirst = true;
    private void emit(Out o, boolean formatChanged, int gen) {
        MediaFormat fmt;
        synchronized (mLock) {
            if (gen != mGeneration || mError != null || mState != ST_RUNNING) {
                // (Made from a sample queued before a flush or a stop: not the app's to see.)
                if (o.frame != 0) megler.MediaCodecNative.freeFrame(o.frame);
                return;
            }
            int i = 0; while (i < mSlots.length && mSlots[i] != null) i++;
            if (i == mSlots.length) { mSlots = java.util.Arrays.copyOf(mSlots, mSlots.length * 2); if (mCallback == null) mBuffersChanged = true; }
            o.index = i; mSlots[i] = o;
            mMeglerOut++;
            if (formatChanged && mCallback == null) mFormatPending = true;
            if (mCallback == null) { mQueue.add(o); mLock.notifyAll(); return; }
            fmt = mOutputFormat;
        }
        final MediaFormat f = fmt; final Out out = o; final int g = gen;
        if (formatChanged) postCallback(g, () -> mCallback.onOutputFormatChanged(this, f));
        Handler h = mCallbackHandler;
        if (h == null) return;
        // The output is the app's once the callback has it, as on Android; one flushed meanwhile is never told.
        h.post(() -> {
            synchronized (mLock) {
                if (g != mGeneration || mState != ST_RUNNING || mCallback == null || out.index >= mSlots.length || mSlots[out.index] != out) return;
                out.owned = true;
            }
            BufferInfo bi = new BufferInfo(); bi.set(0, out.size, out.pts, out.flags); mCallback.onOutputBufferAvailable(this, out.index, bi);
        });
    }
    /** An input buffer to the callback: the app's once it is told, if it is still the codec's to give then. */
    private void postInput(int gen, int index) {
        Handler h = mCallbackHandler;
        if (h == null) return;
        h.post(() -> {
            synchronized (mLock) {
                if (gen != mGeneration || mState != ST_RUNNING || mCallback == null || mInOwned[index] || !mFreeInputs.remove((Integer) index)) return;
                mInOwned[index] = true;
            }
            mCallback.onInputBufferAvailable(this, index);
        });
    }
    private void postCallback(int gen, Runnable r) {
        Handler h = mCallbackHandler;
        if (h == null) return;
        h.post(() -> { synchronized (mLock) { if (gen != mGeneration || mState != ST_RUNNING || mCallback == null) return; } r.run(); });
    }
    public int dequeueOutputBuffer(BufferInfo info, long timeoutUs) {
        synchronized (mLock) {
            requireRunning();
            if (mCallback != null) throw new IllegalStateException("dequeueOutputBuffer in async mode");
            long end = System.nanoTime() + timeoutUs * 1000;
            for (;;) {
                if (mFormatPending) { mFormatPending = false; return INFO_OUTPUT_FORMAT_CHANGED; }
                if (mBuffersChanged) { mBuffersChanged = false; return INFO_OUTPUT_BUFFERS_CHANGED; }
                Out o = mQueue.poll();
                if (o != null) { o.owned = true; info.set(0, o.size, o.pts, o.flags); return o.index; }
                if (timeoutUs == 0) return INFO_TRY_AGAIN_LATER;
                long left = timeoutUs < 0 ? 100 : (end - System.nanoTime()) / 1000000;
                if (left <= 0) return INFO_TRY_AGAIN_LATER;
                try { mLock.wait(left); } catch (InterruptedException e) { return INFO_TRY_AGAIN_LATER; }
                requireRunning();
            }
        }
    }
    private Out slot(int i) { synchronized (mLock) { return i >= 0 && i < mSlots.length ? mSlots[i] : null; } }
    public ByteBuffer getOutputBuffer(int i) {
        Out o = slot(i);
        if (o == null || o.data == null) return null;
        ByteBuffer b = o.data.duplicate().order(ByteOrder.nativeOrder()); b.position(0); b.limit(o.size); return b;
    }
    public ByteBuffer[] getOutputBuffers() {
        synchronized (mLock) { ByteBuffer[] r = new ByteBuffer[mSlots.length]; for (int i = 0; i < r.length; i++) r[i] = mSlots[i] != null && mSlots[i].data != null ? mSlots[i].data : ByteBuffer.allocateDirect(0); return r; }
    }
    public android.media.Image getOutputImage(int i) { return null; }
    public MediaFormat getOutputFormat() { synchronized (mLock) { if (mState == ST_UNINITIALIZED) throw new IllegalStateException(); return new MediaFormat(mOutputFormat); } }
    public MediaFormat getOutputFormat(int i) { return getOutputFormat(); }
    public MediaFormat getInputFormat() { synchronized (mLock) { if (mState == ST_UNINITIALIZED) throw new IllegalStateException(); return new MediaFormat(mInputFormat); } }
    public void releaseOutputBuffer(int index, boolean render) { release(index, render, 0, false); }
    public void releaseOutputBuffer(int index, long renderTimestampNs) { release(index, true, renderTimestampNs, true); }
    static long surfaceTextureTimestampNs(long presentationTimeUs, boolean hasWhen, long renderTimestampNs) {
        return hasWhen ? renderTimestampNs : presentationTimeUs * 1000L;
    }
    private void release(int index, boolean render, long whenNs, boolean hasWhen) {
        Out o;
        synchronized (mLock) {
            if (mState != ST_RUNNING && mState != ST_FLUSHED) throw new IllegalStateException("releaseOutputBuffer when not executing");
            if (index < 0 || index >= mSlots.length || mSlots[index] == null || !mSlots[index].owned) {
                // (One from before a flush or a stop, or released already: Android refuses it, and the output now in that place,
                // which the app has not been given yet, is not let go in its stead.)
                meglerSay("output buffer " + index + " released that is not the app's (refused, as Android does)");
                throw new CodecException(ERROR_NOT_OWNED, "output buffer " + index + " is not the app's: released already, or dequeued before a flush or a stop");
            }
            o = mSlots[index]; mSlots[index] = null;
        }
        if (o.frame != 0) {
            if (TRACE && !render) mSkipped++;
            long t0 = TRACE ? System.nanoTime() : 0;
            try { if (render) draw(o, surfaceTextureTimestampNs(o.pts, hasWhen, whenNs)); } finally { megler.MediaCodecNative.freeFrame(o.frame); }
            if (TRACE && render) mDrawNs += System.nanoTime() - t0;
        }
        handBack();
    }
    private static final boolean TRACE = System.getenv("TL_MEDIA_TRACE") != null;
    private int mDrawn, mSkipped;
    private long mDrawNs;
    private static String videoPostTiming(VideoPostStats stats, String path, long start, long end) {
        long elapsed = end - start;
        if (elapsed < 0) return null;
        String message = null;
        synchronized (stats) {
            long us = elapsed / 1000;
            stats.frames++; stats.totalUs += us; stats.maxUs = Math.max(stats.maxUs, us);
            if (elapsed > 10000000L) stats.slow++;
            long interval = stats.reported && end - stats.since >= 0 ? end - stats.since : 0;
            if (!stats.reported || end - stats.since < 0 || interval >= 3000000000L) {
                message = "ACL codec: video post: path=" + path + " interval_ms=" + interval / 1000000 +
                          " frames=" + stats.frames + " post_us=" + stats.totalUs + " post_max_us=" + stats.maxUs;
                if (stats.slow != 0) message += "\nACL codec: video slow: path=" + path +
                    " interval_ms=" + interval / 1000000 + " attempts=" + stats.frames + " slow=" + stats.slow;
                stats.reported = true; stats.since = end;
                stats.frames = stats.totalUs = stats.maxUs = stats.slow = 0;
            }
        }
        return message;
    }
    private static void logVideoPost(VideoPostStats stats, String path, long start) {
        String message = videoPostTiming(stats, path, start, System.nanoTime());
        logVideoMetrics(message);
    }
    private static void logVideoMetrics(String message) {
        if (message == null) return;
        int newline = message.indexOf('\n');
        if (newline < 0) android.util.Log.i("ACLVideo", message);
        else {
            android.util.Log.i("ACLVideo", message.substring(0, newline));
            android.util.Log.i("ACLVideo", message.substring(newline + 1));
        }
    }
    private static String videoStageTiming(VideoStageStats stats, long start, long locked, long cleared, long drawn, long posted) {
        if (locked < start || cleared < locked || drawn < cleared || posted < drawn) return null;
        synchronized (stats) {
            stats.frames++;
            addVideoStage(stats, 0, locked - start);
            addVideoStage(stats, 1, cleared - locked);
            addVideoStage(stats, 2, drawn - cleared);
            addVideoStage(stats, 3, posted - drawn);
            long interval = stats.reported && posted - stats.since >= 0 ? posted - stats.since : 0;
            if (stats.reported && posted - stats.since >= 0 && interval < 3000000000L) return null;
            String message = "ACL codec: video stages: interval_ms=" + interval / 1000000 +
                " frames=" + stats.frames +
                " lock_us=" + stats.totalUs[0] + " lock_max_us=" + stats.maxUs[0] +
                " clear_us=" + stats.totalUs[1] + " clear_max_us=" + stats.maxUs[1] +
                " draw_us=" + stats.totalUs[2] + " draw_max_us=" + stats.maxUs[2] +
                " post_us=" + stats.totalUs[3] + " post_max_us=" + stats.maxUs[3];
            if (stats.slow[0] + stats.slow[1] + stats.slow[2] + stats.slow[3] != 0)
                message += "\nACL codec: video stages slow: interval_ms=" + interval / 1000000 +
                    " frames=" + stats.frames + " lock=" + stats.slow[0] + " clear=" + stats.slow[1] +
                    " draw=" + stats.slow[2] + " post=" + stats.slow[3];
            stats.reported = true; stats.since = posted; stats.frames = 0;
            java.util.Arrays.fill(stats.totalUs, 0);
            java.util.Arrays.fill(stats.maxUs, 0);
            java.util.Arrays.fill(stats.slow, 0);
            return message;
        }
    }
    private static void addVideoStage(VideoStageStats stats, int stage, long ns) {
        long us = ns / 1000;
        stats.totalUs[stage] += us;
        stats.maxUs[stage] = Math.max(stats.maxUs[stage], us);
        if (ns > 10000000L) stats.slow[stage]++;
    }
    private void draw(Out o, long timestampNs) {
        Surface s = mSurface;
        if (TRACE && mDrawn++ % 30 == 0) android.util.Log.d("MediaCodec", mName + ": frame " + mDrawn + " at " + o.pts + " (" + mSkipped + " skipped, " + (mDrawn > 1 ? mDrawNs / 1000000 / (mDrawn - 1) : 0) + " ms a draw) " + mOutW + "x" + mOutH + " to " + (s != null ? s.meglerView : null));
        if (s == null || !s.isValid() || mOutW <= 0 || mOutH <= 0) return;
        if (s.meglerTexture != null) {
            if (drawSurfaceTexture(o, s.meglerTexture, timestampNs)) rendered(o);
            return;
        }
        // A SurfaceView's surface: a picture decoded on the graphics processor stays there, as a TextureView's does, the view
        // drawing it from the shell's copy (or the shell laying it under the views); nothing read back and drawn again.
        if (s.meglerView instanceof android.view.SurfaceView) {
            android.view.SurfaceView sv = (android.view.SurfaceView) s.meglerView;
            int id = sv.meglerGpuId(), shown = id != 0 ? megler.MediaCodecNative.showFrame(o.frame, id) : 0;
            if (shown != 0) { sv.meglerGpuFrame(mOutW, mOutH, mScaling, shown == 2); rendered(o); return; }
        }
        if (mFrame == null || mFrame.getWidth() != mOutW || mFrame.getHeight() != mOutH) {
            mFrame = Bitmap.createBitmap(mOutW, mOutH, Bitmap.Config.ARGB_8888);
            // Native rendering writes opaque pixels; also make untouched pixels opaque.
            mFrame.eraseColor(0xFF000000);
        }
        if (!megler.MediaCodecNative.renderFrame(o.frame, mFrame)) return;
        long postStart = System.nanoTime();
        String stages = null;
        try {
            Canvas c;
            boolean ownSurface;
            try {
                android.view.SurfaceView sv = s.meglerView;
                ownSurface = sv != null && sv.meglerOwnsSurface(s);
                c = ownSurface ? sv.meglerLockVideoCanvas() : s.lockCanvas(null);
            } catch (RuntimeException e) { return; }
            if (c == null) return;
            long locked = System.nanoTime(), cleared, drawn;
            try {
                int cw = c.getWidth(), ch = c.getHeight();
                Rect dst = new Rect(0, 0, cw, ch);
                if (mScaling == VIDEO_SCALING_MODE_SCALE_TO_FIT_WITH_CROPPING) {
                    float sc = Math.max((float) cw / mOutW, (float) ch / mOutH);
                    int w = Math.round(mOutW * sc), h = Math.round(mOutH * sc);
                    dst.set((cw - w) / 2, (ch - h) / 2, (cw + w) / 2, (ch + h) / 2);
                }
                if (!ownSurface || dst.left > 0 || dst.top > 0 || dst.right < cw || dst.bottom < ch)
                    c.drawColor(0xFF000000);
                cleared = System.nanoTime();
                megler.MediaCodecNative.videoDrawBegin();
                try { c.drawBitmap(mFrame, null, dst, mPaint); }
                finally { megler.MediaCodecNative.videoDrawEnd(); }
                drawn = System.nanoTime();
            } finally { s.unlockCanvasAndPost(c); }
            stages = videoStageTiming(mSurfaceStages, postStart, locked, cleared, drawn, System.nanoTime());
        } finally { logVideoPost(mSurfacePost, "surface", postStart); }
        logVideoMetrics(stages);
        rendered(o);
    }
    /*
     * A frame for a SurfaceTexture's Surface (a TextureView's, as TikTok Lite's player has it): the texture's front buffer at the
     * picture's own size, as a decoder's buffers are on Android, where the consumer scales them -- the TextureView to the view,
     * under the app's transform. One of three bitmaps in turn, posted whole (SurfaceTexture.meglerPostBitmap, as the camera's
     * preview is), so the producer never writes into the one shown nor the one before it. Drawn into a canvas of the texture's
     * size first, it was scaled to the view on the graphics processor, read back whole, posted, and sent up again: at 1440x2560
     * 15 MB each way a frame, which left TikTok Lite's videos at four pictures a second.
     */
    private boolean drawSurfaceTexture(Out o, android.graphics.SurfaceTexture t, long timestampNs) {
        // A picture decoded on the graphics processor stays there: the texture's newest frame, which its TextureView draws
        // from there (as an OpenGL ES frame), nothing read back into a bitmap and sent up again.
        // Where the shell lays the video under the views, it has shown the window already: the view is not drawn again.
        int id = t.meglerGpuId(), shown = id != 0 ? megler.MediaCodecNative.showFrame(o.frame, id) : 0;
        if (shown != 0) { t.meglerGpuFrame(id, mOutW, mOutH, shown == 2); return true; }
        int i = mTextureNext;
        Bitmap b = mTextureFrames[i];
        if (b == null || b.getWidth() != mOutW || b.getHeight() != mOutH) mTextureFrames[i] = b = Bitmap.createBitmap(mOutW, mOutH, Bitmap.Config.ARGB_8888);
        if (!megler.MediaCodecNative.renderFrame(o.frame, b)) return false;
        mTextureNext = (i + 1) % mTextureFrames.length;
        long postStart = System.nanoTime();
        try { return t.meglerPostBitmap(b, timestampNs); }
        finally { logVideoPost(mTexturePost, "texture", postStart); }
    }
    private void rendered(Out o) {
        mMeglerRendered++;
        OnFrameRenderedListener l = mRendered;
        if (l != null) {
            final long pts = o.pts, now = System.nanoTime();
            Handler h = mRenderedHandler;
            if (h != null) h.post(() -> l.onFrameRendered(this, pts, now)); else l.onFrameRendered(this, pts, now);
        }
    }
    private void dropOutputs() {
        java.util.ArrayList<Out> drop = new java.util.ArrayList<>();
        synchronized (mLock) {
            for (int i = 0; i < mSlots.length; i++) if (mSlots[i] != null) { drop.add(mSlots[i]); mSlots[i] = null; }
            mQueue.clear();
        }
        for (Out o : drop) if (o.frame != 0) megler.MediaCodecNative.freeFrame(o.frame);
    }
    /*
     * A flush as Android's: at once every buffer is the codec's again and every output not yet released is gone, nothing
     * told before it reaches the app after it; in the asynchronous mode the codec then waits for start() (ST_FLUSHED), and
     * hands every input buffer to the callback again. It waits for a sample being decoded on another thread
     * (mDecodeLock), and the decoder is flushed before anything is queued after it.
     */
    public void flush() {
        synchronized (mDecodeLock) {
            synchronized (mLock) {
                if (mState != ST_RUNNING && mState != ST_FLUSHED) throw new IllegalStateException("flush when not executing");
                mGeneration++;
                giveAllBack();
                mError = null;
                if (mCallback != null) mState = ST_FLUSHED;
                mLock.notifyAll();
            }
            meglerSay("flushed (what it held let go)");
            dropOutputs();
            megler.MediaCodecNative.flush(mNative);
        }
    }
    public void stop() {
        synchronized (mDecodeLock) {
            synchronized (mLock) {
                if (mState == ST_RELEASED) throw new IllegalStateException();
                mGeneration++;
                giveAllBack();
                mError = null;
                if (mState == ST_RUNNING || mState == ST_FLUSHED) mState = ST_CONFIGURED;
                mLock.notifyAll();
            }
            meglerSay("stopped (what it held let go)");
            dropOutputs();
            if (mNative != 0) megler.MediaCodecNative.flush(mNative);
        }
    }
    public void reset() {
        stop();
        synchronized (mDecodeLock) {
            synchronized (mLock) {
                if (mNative != 0) megler.MediaCodecNative.destroy(mNative);
                mNative = megler.MediaCodecNative.create(mMime);
                mState = ST_UNINITIALIZED; mCallback = null; mCallbackHandler = null; mFormatPending = false; mFormatPendingFirst = true;
            }
        }
    }
    public void release() {
        synchronized (mLock) { if (mState == ST_RELEASED) return; mGeneration++; mState = ST_RELEASED; mLock.notifyAll(); }
        meglerSay("released");
        dropOutputs();
        // (Not under a sample being decoded on another thread: the decoder goes once it has given it back.)
        long n;
        synchronized (mDecodeLock) { synchronized (mLock) { n = mNative; mNative = 0; } }
        if (n != 0) megler.MediaCodecNative.destroy(n);
        mFrame = null;
    }
    protected void finalize() { release(); }
    public void setCallback(Callback cb, Handler h) {
        synchronized (mLock) {
            if (mState != ST_UNINITIALIZED && mState != ST_CONFIGURED) throw new IllegalStateException("setCallback after start");
            mCallback = cb;
            mCallbackHandler = cb == null ? null : h != null ? h : new Handler(Looper.myLooper() != null ? Looper.myLooper() : Looper.getMainLooper());
        }
    }
    public void setCallback(Callback cb) { setCallback(cb, null); }
    public void setOnFrameRenderedListener(OnFrameRenderedListener l, Handler h) { mRendered = l; mRenderedHandler = h; }
    public void setOnFirstTunnelFrameReadyListener(Handler h, OnFirstTunnelFrameReadyListener l) {}
    public void setOutputSurface(Surface s) {
        if (!mVideo) throw new IllegalStateException("not a video codec");
        mSurface = s;
        meglerSay("its pictures to " + meglerSurface(s) + " now");
    }
    public void detachOutputSurface() { mSurface = null; meglerSay("its output surface let go"); }
    public void setVideoScalingMode(int mode) { mScaling = mode; }
    public void setParameters(android.os.Bundle b) {}
    public void setAudioPresentation(AudioPresentation p) {}
    public void setInputSurface(Surface s) { throw new IllegalStateException("Megler has no encoders"); }
    public Surface createInputSurface() { throw new IllegalStateException("Megler has no encoders"); }
    public void signalEndOfInputStream() { throw new IllegalStateException("Megler has no encoders"); }
    public String getName() { return mName; }
    public String getCanonicalName() { return mName; }
    public MediaCodecInfo getCodecInfo() { return MediaCodecList.getInfoFor(mName); }
    public android.os.PersistableBundle getMetrics() {
        android.os.PersistableBundle b = new android.os.PersistableBundle();
        b.putString(MetricsConstants.CODEC, mName); b.putString(MetricsConstants.MIME_TYPE, mMime); b.putString(MetricsConstants.MODE, mVideo ? MetricsConstants.MODE_VIDEO : MetricsConstants.MODE_AUDIO);
        b.putInt(MetricsConstants.ENCODER, 0); b.putInt(MetricsConstants.WIDTH, mOutW); b.putInt(MetricsConstants.HEIGHT, mOutH);
        return b;
    }
    public OutputFrame getOutputFrame(int i) { return null; }
    public ParameterDescriptor getParameterDescriptor(String n) { return null; }
    public QueueRequest getQueueRequest(int i) { throw new IllegalStateException("block model is not supported"); }
    public java.util.List getRequiredResources() { return new java.util.ArrayList(); }
    public java.util.List getSupportedVendorParameters() { return new java.util.ArrayList(); }
    public void subscribeToVendorParameters(java.util.List l) {}
    public void unsubscribeFromVendorParameters(java.util.List l) {}

    public static final class BufferInfo {
        public int offset, size, flags;
        public long presentationTimeUs;
        public BufferInfo() {}
        public void set(int newOffset, int newSize, long newTimeUs, int newFlags) { offset = newOffset; size = newSize; presentationTimeUs = newTimeUs; flags = newFlags; }
        public BufferInfo dup() { BufferInfo b = new BufferInfo(); b.set(offset, size, presentationTimeUs, flags); return b; }
    }
    public static abstract class Callback {
        public Callback() {}
        public abstract void onInputBufferAvailable(MediaCodec codec, int index);
        public abstract void onOutputBufferAvailable(MediaCodec codec, int index, BufferInfo info);
        public abstract void onError(MediaCodec codec, CodecException e);
        public abstract void onOutputFormatChanged(MediaCodec codec, MediaFormat format);
        public void onCryptoError(MediaCodec codec, CryptoException e) {}
        public void onMetricsFlushed(MediaCodec codec, android.os.PersistableBundle metrics) {}
        public void onOutputBuffersAvailable(MediaCodec codec, int index, ArrayDeque infos) {}
        public void onRequiredResourcesChanged(MediaCodec codec) {}
    }
    public static final class CodecException extends IllegalStateException {
        public static final int ERROR_INSUFFICIENT_RESOURCE = 1100, ERROR_RECLAIMED = 1101;
        private final int mCode;
        CodecException(int code, String msg) { super(msg); mCode = code; }
        protected CodecException() { this(0, null); }
        public boolean isTransient() { return false; }
        public boolean isRecoverable() { return false; }
        public int getErrorCode() { return mCode; }
        public String getDiagnosticInfo() { return "android.media.MediaCodec.error_" + (mCode < 0 ? "neg_" : "") + Math.abs(mCode); }
    }
    public static final class CryptoException extends RuntimeException implements MediaDrmThrowable {
        public static final int ERROR_NO_KEY = 1, ERROR_KEY_EXPIRED = 2, ERROR_RESOURCE_BUSY = 3, ERROR_INSUFFICIENT_OUTPUT_PROTECTION = 4, ERROR_SESSION_NOT_OPENED = 5,
            ERROR_UNSUPPORTED_OPERATION = 6, ERROR_INSUFFICIENT_SECURITY = 7, ERROR_FRAME_TOO_LARGE = 8, ERROR_LOST_STATE = 9;
        private final int mCode;
        private CryptoInfo mInfo;
        public CryptoException(int code, String msg) { super(msg); mCode = code; }
        public CryptoException(String msg, int code, int vendor, int oem, int context, CryptoInfo info) { super(msg); mCode = code; mInfo = info; }
        public int getErrorCode() { return mCode; }
        public CryptoInfo getCryptoInfo() { return mInfo; }
        public int getVendorError() { return 0; }
        public int getOemError() { return 0; }
        public int getErrorContext() { return 0; }
    }
    public static final class CryptoInfo {
        public int numSubSamples;
        public int[] numBytesOfClearData, numBytesOfEncryptedData;
        public byte[] key, iv;
        public int mode;
        private Pattern mPattern = new Pattern(0, 0);
        public CryptoInfo() {}
        public void set(int subSamples, int[] clear, int[] encrypted, byte[] key, byte[] iv, int mode) {
            numSubSamples = subSamples; numBytesOfClearData = clear; numBytesOfEncryptedData = encrypted; this.key = key; this.iv = iv; this.mode = mode;
        }
        public void setPattern(Pattern p) { mPattern = p != null ? p : new Pattern(0, 0); }
        public Pattern getPattern() { return mPattern; }
        @Override public String toString() { return numSubSamples + " subsamples, mode " + mode; }
        public static final class Pattern {
            private int mEncrypt, mSkip;
            public Pattern(int encryptBlocks, int skipBlocks) { set(encryptBlocks, skipBlocks); }
            public void set(int encryptBlocks, int skipBlocks) { mEncrypt = encryptBlocks; mSkip = skipBlocks; }
            public int getEncryptBlocks() { return mEncrypt; }
            public int getSkipBlocks() { return mSkip; }
        }
    }
    public static final class GlobalResourceInfo {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public GlobalResourceInfo() {}
        public long getAvailable() { return (meglerProps.get("Available") instanceof Long ? (Long) meglerProps.get("Available") : 0L); }
        public long getCapacity() { return (meglerProps.get("Capacity") instanceof Long ? (Long) meglerProps.get("Capacity") : 0L); }
        public java.lang.String getName() { return (java.lang.String) meglerProps.get("Name"); }
    }
    public static class IncompatibleWithBlockModelException extends java.lang.RuntimeException {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        protected IncompatibleWithBlockModelException() { super(); }
    }
    public static final class InstanceResourceInfo {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public InstanceResourceInfo() {}
        public java.lang.String getName() { return (java.lang.String) meglerProps.get("Name"); }
        public long getPerFrameCount() { return (meglerProps.get("PerFrameCount") instanceof Long ? (Long) meglerProps.get("PerFrameCount") : 0L); }
        public long getStaticCount() { return (meglerProps.get("StaticCount") instanceof Long ? (Long) meglerProps.get("StaticCount") : 0L); }
    }
    public static class InvalidBufferFlagsException extends java.lang.RuntimeException {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        protected InvalidBufferFlagsException() { super(); }
    }
    public static final class LinearBlock {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static boolean isCodecCopyFreeCompatible(java.lang.String[] p0) { return false; }
        public static android.media.MediaCodec.LinearBlock obtain(int p0, java.lang.String[] p1) { return new LinearBlock(); }
        protected void finalize() {}
        public boolean isMappable() { return (meglerProps.get("Mappable") instanceof Boolean ? (Boolean) meglerProps.get("Mappable") : false); }
        public java.nio.ByteBuffer map() { return null; }
        public void recycle() {}
        protected LinearBlock() {}
    }
    public static class MediaImage extends android.media.Image {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public MediaImage(java.nio.ByteBuffer p0, java.nio.ByteBuffer p1, boolean p2, long p3, int p4, int p5, android.graphics.Rect p6) { super(); }
        public MediaImage(java.nio.ByteBuffer[] p0, int[] p1, int[] p2, int p3, int p4, int p5, boolean p6, long p7, int p8, int p9, android.graphics.Rect p10, long p11) { super(); }
        public void close() {}
        public int getFormat() { return (meglerProps.get("Format") instanceof Integer ? (Integer) meglerProps.get("Format") : 0); }
        public int getHeight() { return (meglerProps.get("Height") instanceof Integer ? (Integer) meglerProps.get("Height") : 0); }
        public android.media.Image.Plane[] getPlanes() { return (android.media.Image.Plane[]) meglerProps.get("Planes"); }
        public int getScalingMode() { return (meglerProps.get("ScalingMode") instanceof Integer ? (Integer) meglerProps.get("ScalingMode") : 0); }
        public long getTimestamp() { return (meglerProps.get("Timestamp") instanceof Long ? (Long) meglerProps.get("Timestamp") : 0L); }
        public int getTransform() { return (meglerProps.get("Transform") instanceof Integer ? (Integer) meglerProps.get("Transform") : 0); }
        public int getWidth() { return (meglerProps.get("Width") instanceof Integer ? (Integer) meglerProps.get("Width") : 0); }
        public void setCropRect(android.graphics.Rect p0) { meglerProps.put("CropRect", p0); }
        MediaImage() { this((java.nio.ByteBuffer) null, (java.nio.ByteBuffer) null, (boolean) false, (long) 0L, (int) 0, (int) 0, (android.graphics.Rect) null); }
    }
    public static final class MetricsConstants {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static final java.lang.String CODEC = "android.media.mediacodec.codec";
        public static final java.lang.String ENCODER = "android.media.mediacodec.encoder";
        public static final java.lang.String HEIGHT = "android.media.mediacodec.height";
        public static final java.lang.String MIME_TYPE = "android.media.mediacodec.mime";
        public static final java.lang.String MODE = "android.media.mediacodec.mode";
        public static final java.lang.String MODE_AUDIO = "audio";
        public static final java.lang.String MODE_VIDEO = "video";
        public static final java.lang.String ROTATION = "android.media.mediacodec.rotation";
        public static final java.lang.String SECURE = "android.media.mediacodec.secure";
        public static final java.lang.String WIDTH = "android.media.mediacodec.width";
        protected MetricsConstants() {}
    }
    public interface OnFirstTunnelFrameReadyListener {
        void onFirstTunnelFrameReady(android.media.MediaCodec p0);
    }
    public interface OnFrameRenderedListener {
        void onFrameRendered(android.media.MediaCodec p0, long p1, long p2);
    }
    public static final class OutputFrame {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public java.util.ArrayDeque getBufferInfos() { return (java.util.ArrayDeque) meglerProps.get("BufferInfos"); }
        public java.util.Set getChangedKeys() { return (meglerProps.get("ChangedKeys") != null ? (java.util.Set) meglerProps.get("ChangedKeys") : new java.util.HashSet()); }
        public int getFlags() { return (meglerProps.get("Flags") instanceof Integer ? (Integer) meglerProps.get("Flags") : 0); }
        public android.media.MediaFormat getFormat() { return (android.media.MediaFormat) meglerProps.get("Format"); }
        public android.hardware.HardwareBuffer getHardwareBuffer() { return (android.hardware.HardwareBuffer) meglerProps.get("HardwareBuffer"); }
        public android.media.MediaCodec.LinearBlock getLinearBlock() { return (android.media.MediaCodec.LinearBlock) meglerProps.get("LinearBlock"); }
        public long getPresentationTimeUs() { return (meglerProps.get("PresentationTimeUs") instanceof Long ? (Long) meglerProps.get("PresentationTimeUs") : 0L); }
        protected OutputFrame() {}
    }
    public static class ParameterDescriptor {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public java.lang.String getName() { return (java.lang.String) meglerProps.get("Name"); }
        public int getType() { return (meglerProps.get("Type") instanceof Integer ? (Integer) meglerProps.get("Type") : 0); }
        protected ParameterDescriptor() {}
    }
    public static final class QueueRequest {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public void queue() {}
        public android.media.MediaCodec.QueueRequest setByteBufferParameter(java.lang.String p0, java.nio.ByteBuffer p1) { return this; }
        public android.media.MediaCodec.QueueRequest setEncryptedLinearBlock(android.media.MediaCodec.LinearBlock p0, int p1, int p2, android.media.MediaCodec.CryptoInfo p3) { return this; }
        public android.media.MediaCodec.QueueRequest setFlags(int p0) { meglerProps.put("Flags", Integer.valueOf(p0)); return this; }
        public android.media.MediaCodec.QueueRequest setFloatParameter(java.lang.String p0, float p1) { return this; }
        public android.media.MediaCodec.QueueRequest setHardwareBuffer(android.hardware.HardwareBuffer p0) { meglerProps.put("HardwareBuffer", p0); return this; }
        public android.media.MediaCodec.QueueRequest setIntegerParameter(java.lang.String p0, int p1) { return this; }
        public android.media.MediaCodec.QueueRequest setLinearBlock(android.media.MediaCodec.LinearBlock p0, int p1, int p2) { return this; }
        public android.media.MediaCodec.QueueRequest setLongParameter(java.lang.String p0, long p1) { return this; }
        public android.media.MediaCodec.QueueRequest setMultiFrameEncryptedLinearBlock(android.media.MediaCodec.LinearBlock p0, java.util.ArrayDeque p1, java.util.ArrayDeque p2) { return this; }
        public android.media.MediaCodec.QueueRequest setMultiFrameLinearBlock(android.media.MediaCodec.LinearBlock p0, java.util.ArrayDeque p1) { return this; }
        public android.media.MediaCodec.QueueRequest setPresentationTimeUs(long p0) { meglerProps.put("PresentationTimeUs", Long.valueOf(p0)); return this; }
        public android.media.MediaCodec.QueueRequest setStringParameter(java.lang.String p0, java.lang.String p1) { return this; }
        protected QueueRequest() {}
    }
}
