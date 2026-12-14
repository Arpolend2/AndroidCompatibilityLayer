// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: the
// SynthesisCallback an engine speaks an utterance into (TextToSpeech.speak). start queues the utterance's playback
// (SynthesisPlaybackQueueItem) on the service's playback thread; audioAvailable hands it the sound, waiting while half a
// second of it is still to be played; rangeStart a word's mark; done the end, once all of it is heard.
package android.speech.tts;

import android.util.Log;

class PlaybackSynthesisCallback extends AbstractSynthesisCallback {
    private static final String TAG = "PlaybackSynthesisRequest";
    private static final int MIN_AUDIO_BUFFER_SIZE = 8192;

    private final TextToSpeechService.AudioOutputParams mAudioParams;
    private final AudioPlaybackHandler mAudioTrackHandler;
    private final TextToSpeechService.UtteranceProgressDispatcher mDispatcher;
    private final Object mCallerIdentity;
    private final Object mStateLock = new Object();
    private SynthesisPlaybackQueueItem mItem;
    private volatile boolean mDone;
    protected int mStatusCode = TextToSpeech.SUCCESS;

    PlaybackSynthesisCallback(TextToSpeechService.AudioOutputParams audioParams, AudioPlaybackHandler audioTrackHandler,
            TextToSpeechService.UtteranceProgressDispatcher dispatcher, Object callerIdentity, boolean clientIsUsingV2) {
        super(clientIsUsingV2);
        mAudioParams = audioParams;
        mAudioTrackHandler = audioTrackHandler;
        mDispatcher = dispatcher;
        mCallerIdentity = callerIdentity;
    }

    @Override
    void stop() {
        synchronized (mStateLock) {
            if (mDone) return;
            if (mStatusCode == TextToSpeech.STOPPED) {
                Log.w(TAG, "stop() called twice");
                return;
            }
            mStatusCode = TextToSpeech.STOPPED;
            if (mItem != null) mItem.stop(TextToSpeech.STOPPED);
            else mDispatcher.dispatchOnStop();
        }
    }

    @Override public int getMaxBufferSize() { return MIN_AUDIO_BUFFER_SIZE; }

    @Override public boolean hasStarted() { synchronized (mStateLock) { return mItem != null; } }

    @Override public boolean hasFinished() { synchronized (mStateLock) { return mDone; } }

    @Override
    public int start(int sampleRateInHz, int audioFormat, int channelCount) {
        if (audioFormat != android.media.AudioFormat.ENCODING_PCM_8BIT && audioFormat != android.media.AudioFormat.ENCODING_PCM_16BIT
                && audioFormat != android.media.AudioFormat.ENCODING_PCM_FLOAT)
            Log.w(TAG, "Audio format encoding " + audioFormat + " not supported. Please use one of AudioFormat.ENCODING_PCM_8BIT, "
                + "AudioFormat.ENCODING_PCM_16BIT or AudioFormat.ENCODING_PCM_FLOAT");
        mDispatcher.dispatchOnBeginSynthesis(sampleRateInHz, audioFormat, channelCount);
        int channelConfig = BlockingAudioTrack.getChannelConfig(channelCount);
        synchronized (mStateLock) {
            if (channelConfig == 0) {
                Log.e(TAG, "Unsupported number of channels :" + channelCount);
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            if (mStatusCode != TextToSpeech.SUCCESS) return TextToSpeech.ERROR;
            if (mItem != null) {
                Log.e(TAG, "Start called twice");
                return TextToSpeech.ERROR;
            }
            SynthesisPlaybackQueueItem item = new SynthesisPlaybackQueueItem(mAudioParams, sampleRateInHz, audioFormat, channelCount, mDispatcher, mCallerIdentity);
            mAudioTrackHandler.enqueue(item);
            mItem = item;
        }
        return TextToSpeech.SUCCESS;
    }

    @Override
    public int audioAvailable(byte[] buffer, int offset, int length) {
        if (length > getMaxBufferSize() || length <= 0)
            throw new IllegalArgumentException("buffer is too large or of zero length (" + length + " bytes)");
        SynthesisPlaybackQueueItem item;
        synchronized (mStateLock) {
            if (mItem == null) {
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            if (mStatusCode != TextToSpeech.SUCCESS) return TextToSpeech.ERROR;
            item = mItem;
        }
        byte[] bufferCopy = new byte[length];
        System.arraycopy(buffer, offset, bufferCopy, 0, length);
        mDispatcher.dispatchOnAudioAvailable(bufferCopy);
        // (Outside the lock, unlike Android's: a put waits while the queue is full, and a stop must get the lock meanwhile.)
        try {
            item.put(bufferCopy);
        } catch (InterruptedException e) {
            synchronized (mStateLock) {
                mStatusCode = TextToSpeech.ERROR_OUTPUT;
                return TextToSpeech.ERROR;
            }
        }
        synchronized (mStateLock) {
            return mStatusCode == TextToSpeech.STOPPED ? errorCodeOnStop() : TextToSpeech.SUCCESS;
        }
    }

    @Override
    public int done() {
        synchronized (mStateLock) {
            if (mDone) {
                Log.w(TAG, "Duplicate call to done()");
                return TextToSpeech.ERROR;
            }
            if (mStatusCode == TextToSpeech.STOPPED) return errorCodeOnStop();
            mDone = true;
            if (mItem == null) {
                // (done before start: an engine that has nothing to say, or failed before it began)
                Log.w(TAG, "done() was called before start() call");
                if (mStatusCode == TextToSpeech.SUCCESS) mDispatcher.dispatchOnSuccess();
                else mDispatcher.dispatchOnError(mStatusCode);
                return TextToSpeech.ERROR;
            }
            if (mStatusCode == TextToSpeech.SUCCESS) mItem.done();
            else mItem.stop(mStatusCode);
            return TextToSpeech.SUCCESS;
        }
    }

    @Override public void error() { error(TextToSpeech.ERROR_SYNTHESIS); }

    @Override
    public void error(int errorCode) {
        synchronized (mStateLock) {
            if (mDone) return;
            mStatusCode = errorCode;
        }
    }

    @Override
    public void rangeStart(int markerInFrames, int start, int end) {
        SynthesisPlaybackQueueItem item;
        synchronized (mStateLock) { item = mItem; }
        if (item == null) Log.e(TAG, "mItem is null");
        else item.rangeStart(markerInFrames, start, end);
    }
}
