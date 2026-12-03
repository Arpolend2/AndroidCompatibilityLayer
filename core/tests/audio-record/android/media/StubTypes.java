package android.media;

interface AudioRouting {
    interface OnRoutingChangedListener {}
}
class AudioFormat {
    static final int CHANNEL_IN_MONO = 16, CHANNEL_IN_STEREO = 12;
    static final int ENCODING_DEFAULT = 1, ENCODING_PCM_16BIT = 2, ENCODING_PCM_8BIT = 3, ENCODING_PCM_FLOAT = 4;
    int getSampleRate() { return 8000; }
    int getChannelMask() { return CHANNEL_IN_MONO; }
    int getEncoding() { return ENCODING_PCM_16BIT; }
    static class Builder {
        Builder setChannelMask(int x) { return this; }
        Builder setEncoding(int x) { return this; }
        Builder setSampleRate(int x) { return this; }
        AudioFormat build() { return new AudioFormat(); }
    }
}
class AudioAttributes {
    static class Builder { AudioAttributes build() { return new AudioAttributes(); } }
}
class AudioTimestamp { long nanoTime, framePosition; }
class AudioDeviceInfo {}
class AudioPlaybackCaptureConfiguration {}
class MediaSyncEvent {}
class AudioRecordingConfiguration {}
class AudioManager { static class AudioRecordingCallback {} }
