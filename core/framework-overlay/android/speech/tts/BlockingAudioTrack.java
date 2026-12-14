// Megler: a class the framework did not have (core/framework-overlay; tools/build-framework.sh adds it). Android's: the
// streaming AudioTrack an utterance plays through (the app's own sound, Megler's mixer: android.media.AudioTrack), written
// as the engine makes the speech, and waited on until what was written has been heard, so that onDone comes when the speech
// ends, not when it was made.
//
// It differs from Android's in two things. A short utterance is waited on by the track's position as a long one is: Android
// stops its track, which plays out what it holds, where Megler's AudioTrack.stop drops what it holds. And it is told where
// the track is as it plays (Progress: after each write and while it waits), which SynthesisPlaybackQueueItem says the
// engine's word marks by (onRangeStart): Megler's AudioTrack has no marker notifications.
package android.speech.tts;

import android.media.AudioFormat;
import android.media.AudioTrack;
import android.util.Log;

class BlockingAudioTrack {
    private static final String TAG = "TTS.BlockingAudioTrack";
    private static final int MIN_AUDIO_BUFFER_SIZE = 8192;
    private static final long MIN_SLEEP_TIME_MS = 20, MAX_SLEEP_TIME_MS = 2500, MAX_PROGRESS_WAIT_MS = 2500;
    /* How long it sleeps at most while it waits and the position is wanted (a word's mark may be due). */
    private static final long PROGRESS_SLEEP_MS = 20;

    /* Told the frame the track has played to; true while it wants to be told again soon. */
    interface Progress { boolean at(int frame); }

    private final TextToSpeechService.AudioOutputParams mAudioParams;
    private final int mSampleRateInHz, mAudioFormat, mChannelCount, mBytesPerFrame;
    private final Object mAudioTrackLock = new Object();
    private AudioTrack mAudioTrack;
    private volatile boolean mStopped;
    private int mBytesWritten;
    private Progress mProgress;

    BlockingAudioTrack(TextToSpeechService.AudioOutputParams audioParams, int sampleRate, int audioFormat, int channelCount) {
        mAudioParams = audioParams;
        mSampleRateInHz = sampleRate;
        mAudioFormat = audioFormat;
        mChannelCount = channelCount;
        mBytesPerFrame = AbstractSynthesisCallback.bytesPerSample(mAudioFormat) * mChannelCount;
    }

    boolean init() {
        AudioTrack track = createStreamingAudioTrack();
        synchronized (mAudioTrackLock) { mAudioTrack = track; }
        return track != null;
    }

    void setProgress(Progress p) { mProgress = p; }

    void stop() {
        // (Stopped first, then the track: a write the flush wakes then sees it and writes no more into a paused track.)
        mStopped = true;
        synchronized (mAudioTrackLock) {
            if (mAudioTrack != null) mAudioTrack.stop();
        }
    }

    int write(byte[] data) {
        AudioTrack track;
        synchronized (mAudioTrackLock) { track = mAudioTrack; }
        if (track == null || mStopped) return -1;
        if (track.getPlayState() != AudioTrack.PLAYSTATE_PLAYING) track.play();
        int count = 0;
        while (count < data.length && !mStopped) {
            int written = track.write(data, count, data.length - count);
            if (written <= 0) break;
            count += written;
        }
        mBytesWritten += count;
        tell(track);
        return count;
    }

    private boolean tell(AudioTrack track) {
        Progress p = mProgress;
        return p != null && p.at(track.getPlaybackHeadPosition());
    }

    void waitAndRelease() {
        AudioTrack track;
        synchronized (mAudioTrackLock) { track = mAudioTrack; }
        if (track == null) return;
        if (!mStopped) blockUntilCompletion(track);
        synchronized (mAudioTrackLock) { mAudioTrack = null; }
        track.release();
    }

    static int getChannelConfig(int channelCount) {
        return channelCount == 1 ? AudioFormat.CHANNEL_OUT_MONO : channelCount == 2 ? AudioFormat.CHANNEL_OUT_STEREO : 0;
    }

    long getAudioLengthMs(int numBytes) { return (long) (numBytes / mBytesPerFrame) * 1000 / mSampleRateInHz; }

    private AudioTrack createStreamingAudioTrack() {
        int channelConfig = getChannelConfig(mChannelCount);
        int bufferSizeInBytes = Math.max(MIN_AUDIO_BUFFER_SIZE, AudioTrack.getMinBufferSize(mSampleRateInHz, channelConfig, mAudioFormat));
        AudioFormat format = new AudioFormat.Builder().setChannelMask(channelConfig).setEncoding(mAudioFormat).setSampleRate(mSampleRateInHz).build();
        AudioTrack track = new AudioTrack(mAudioParams.mAudioAttributes, format, bufferSizeInBytes, AudioTrack.MODE_STREAM, mAudioParams.mSessionId);
        if (track.getState() != AudioTrack.STATE_INITIALIZED) {
            Log.w(TAG, "Unable to create audio track.");
            track.release();
            return null;
        }
        setupVolume(track, mAudioParams.mVolume, mAudioParams.mPan);
        return track;
    }

    /* Until the track has played all that was written, it is stopped, or it has not moved for MAX_PROGRESS_WAIT_MS. */
    private void blockUntilCompletion(AudioTrack track) {
        if (mBytesWritten <= 0) return;
        int lengthInFrames = mBytesWritten / mBytesPerFrame, previousPosition = -1;
        long blockedTimeMs = 0;
        int position;
        while ((position = track.getPlaybackHeadPosition()) < lengthInFrames && track.getPlayState() == AudioTrack.PLAYSTATE_PLAYING && !mStopped) {
            long sleepTimeMs = clip((long) (lengthInFrames - position) * 1000 / track.getSampleRate(), MIN_SLEEP_TIME_MS, MAX_SLEEP_TIME_MS);
            if (tell(track)) sleepTimeMs = Math.min(sleepTimeMs, PROGRESS_SLEEP_MS);
            if (position == previousPosition) {
                blockedTimeMs += sleepTimeMs;
                if (blockedTimeMs > MAX_PROGRESS_WAIT_MS) {
                    Log.w(TAG, "Waited unsuccessfully for " + MAX_PROGRESS_WAIT_MS + "ms for AudioTrack to make progress, Aborting");
                    return;
                }
            } else {
                blockedTimeMs = 0;
            }
            previousPosition = position;
            try {
                Thread.sleep(sleepTimeMs);
            } catch (InterruptedException e) {
                return;
            }
        }
        if (!mStopped) tell(track);
    }

    private static void setupVolume(AudioTrack track, float volume, float pan) {
        float vol = clip(volume, 0.0f, 1.0f), panning = clip(pan, -1.0f, 1.0f), left = vol, right = vol;
        if (panning > 0.0f) left *= (1.0f - panning);
        else if (panning < 0.0f) right *= (1.0f + panning);
        if (track.setStereoVolume(left, right) != AudioTrack.SUCCESS) Log.e(TAG, "Failed to set volume");
    }

    private static long clip(long value, long min, long max) { return value < min ? min : value < max ? value : max; }
    private static float clip(float value, float min, float max) { return value < min ? min : value < max ? value : max; }
}
