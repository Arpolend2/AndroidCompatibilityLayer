// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: an
// utterance being synthesized, played on TextToSpeechService's playback thread as the engine hands its sound over
// (PlaybackSynthesisCallback.audioAvailable puts, the playback thread takes and writes), half a second of it waiting at
// most. onStart as it begins to play, onDone once all of it has been heard (or onStop, onError), and onRangeStart as the
// track reaches each mark the engine set (rangeStart), told by the track's position as it plays (BlockingAudioTrack.Progress)
// where Android has its AudioTrack's marker notifications.
package android.speech.tts;

import java.util.LinkedList;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.locks.Condition;
import java.util.concurrent.locks.Lock;
import java.util.concurrent.locks.ReentrantLock;

final class SynthesisPlaybackQueueItem extends PlaybackQueueItem {
    private static final long MAX_UNCONSUMED_AUDIO_MS = 500;
    private static final int NOT_RUN = 0, RUN_CALLED = 1, STOP_CALLED = 2;

    private final Lock mListLock = new ReentrantLock();
    private final Condition mReadReady = mListLock.newCondition(), mNotFull = mListLock.newCondition();
    private final LinkedList<byte[]> mDataBufferList = new LinkedList<>();
    private int mUnconsumedBytes;
    private volatile boolean mStopped, mDone;
    private volatile int mStatusCode = TextToSpeech.SUCCESS;
    private final BlockingAudioTrack mAudioTrack;
    private final AtomicInteger mRunState = new AtomicInteger(NOT_RUN);

    /* A word's mark: the frame of the utterance's sound it begins at, and where it is in the text. */
    private static final class ProgressMarker {
        final int frames, start, end;
        ProgressMarker(int frames, int start, int end) { this.frames = frames; this.start = start; this.end = end; }
    }
    private final ConcurrentLinkedQueue<ProgressMarker> markerList = new ConcurrentLinkedQueue<>();

    SynthesisPlaybackQueueItem(TextToSpeechService.AudioOutputParams audioParams, int sampleRate, int audioFormat, int channelCount,
            TextToSpeechService.UtteranceProgressDispatcher dispatcher, Object callerIdentity) {
        super(dispatcher, callerIdentity);
        mAudioTrack = new BlockingAudioTrack(audioParams, sampleRate, audioFormat, channelCount);
    }

    @Override
    public void run() {
        if (!mRunState.compareAndSet(NOT_RUN, RUN_CALLED)) return;   // (stopped before it ran: told so already)
        final TextToSpeechService.UtteranceProgressDispatcher dispatcher = getDispatcher();
        dispatcher.dispatchOnStart();
        if (!mAudioTrack.init()) {
            dispatcher.dispatchOnError(TextToSpeech.ERROR_OUTPUT);
            return;
        }
        mAudioTrack.setProgress(this::reached);
        try {
            byte[] buffer;
            while ((buffer = take()) != null) mAudioTrack.write(buffer);
        } catch (InterruptedException e) {
            // (the service is going: what was written is waited for, below)
        }
        mAudioTrack.waitAndRelease();
        dispatchEndStatus();
    }

    /* The marks the track has played to, said in order; whether any is left to say. */
    private boolean reached(int frame) {
        ProgressMarker m;
        while ((m = markerList.peek()) != null && !mStopped && Math.max(m.frames, 1) <= frame) {
            markerList.poll();
            getDispatcher().dispatchOnRangeStart(m.start, m.end, m.frames);
        }
        return !markerList.isEmpty();
    }

    private void dispatchEndStatus() {
        final TextToSpeechService.UtteranceProgressDispatcher dispatcher = getDispatcher();
        if (mStatusCode == TextToSpeech.SUCCESS) dispatcher.dispatchOnSuccess();
        else if (mStatusCode == TextToSpeech.STOPPED) dispatcher.dispatchOnStop();
        else dispatcher.dispatchOnError(mStatusCode);
    }

    @Override
    void stop(int statusCode) {
        boolean ran;
        mListLock.lock();
        try {
            mStopped = true;
            mStatusCode = statusCode;
            mNotFull.signal();
            ran = mRunState.getAndSet(STOP_CALLED) != NOT_RUN;
            if (ran) mReadReady.signal();
        } finally {
            mListLock.unlock();
        }
        // (Not run yet: it never will, and its end is told here. Running: the track stops and run tells it.)
        if (!ran) dispatchEndStatus();
        else mAudioTrack.stop();
    }

    void done() {
        mListLock.lock();
        try {
            mDone = true;
            mReadReady.signal();
            mNotFull.signal();
        } finally {
            mListLock.unlock();
        }
    }

    void rangeStart(int markerInFrames, int start, int end) { markerList.add(new ProgressMarker(markerInFrames, start, end)); }

    void put(byte[] buffer) throws InterruptedException {
        mListLock.lock();
        try {
            while (mAudioTrack.getAudioLengthMs(mUnconsumedBytes) > MAX_UNCONSUMED_AUDIO_MS && !mStopped) mNotFull.await();
            if (mStopped) return;
            mDataBufferList.add(buffer);
            mUnconsumedBytes += buffer.length;
            mReadReady.signal();
        } finally {
            mListLock.unlock();
        }
    }

    private byte[] take() throws InterruptedException {
        mListLock.lock();
        try {
            while (mDataBufferList.isEmpty() && !mStopped && !mDone) mReadReady.await();
            if (mStopped) return null;
            byte[] b = mDataBufferList.poll();
            if (b == null) return null;
            mUnconsumedBytes -= b.length;
            mNotFull.signal();
            return b;
        } finally {
            mListLock.unlock();
        }
    }
}
