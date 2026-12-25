// Overlay of core/framework/gen-src/android/media/EncoderProfiles.java (tools/build-framework.sh), in place of the
// generated stub, whose VideoProfile had no methods and whose profiles could not be made.
//
// Why. Since Android 12 a camera's camcorder profiles are read as EncoderProfiles (CamcorderProfile.getAll): Instagram's
// camera (Facebook's Optic) takes each profile's frame rate from getAll's first video profile on Android 12 and later,
// and ends with a NullPointerException where there is none; CameraX reads its video qualities the same way.
//
// What it is: Android's class as an app sees it -- the default duration, the file format, the video profiles (codec, media
// type, bit rate, frame rate, size, codec profile, 8 bits, 4:2:0, no HDR) and the audio ones -- made by this layer's
// CamcorderProfile.getAll (meglerOf).
package android.media;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class EncoderProfiles {
    private final int mDuration, mFileFormat;
    private final java.util.List<VideoProfile> mVideo;
    private final java.util.List<AudioProfile> mAudio;

    private EncoderProfiles(int duration, int fileFormat, java.util.List<VideoProfile> video, java.util.List<AudioProfile> audio) {
        mDuration = duration;
        mFileFormat = fileFormat;
        mVideo = java.util.Collections.unmodifiableList(video);
        mAudio = java.util.Collections.unmodifiableList(audio);
    }

    /** This layer's: the profiles of one camcorder profile, its one video and one audio encoder. */
    public static EncoderProfiles meglerOf(CamcorderProfile p) {
        java.util.List<VideoProfile> video = new java.util.ArrayList<>();
        java.util.List<AudioProfile> audio = new java.util.ArrayList<>();
        video.add(new VideoProfile(p.videoCodec, p.videoFrameWidth, p.videoFrameHeight, p.videoFrameRate, p.videoBitRate, -1));
        audio.add(new AudioProfile(p.audioCodec, p.audioChannels, p.audioSampleRate, p.audioBitRate, -1));
        return new EncoderProfiles(p.duration, p.fileFormat, video, audio);
    }

    public java.util.List getAudioProfiles() { return mAudio; }
    public int getDefaultDurationSeconds() { return mDuration; }
    public int getRecommendedFileFormat() { return mFileFormat; }
    public java.util.List getVideoProfiles() { return mVideo; }

    public static final class AudioProfile {
        private final int mCodec, mChannels, mSampleRate, mBitrate, mProfile;

        AudioProfile(int codec, int channels, int sampleRate, int bitrate, int profile) {
            mCodec = codec;
            mChannels = channels;
            mSampleRate = sampleRate;
            mBitrate = bitrate;
            mProfile = profile;
        }

        public int getBitrate() { return mBitrate; }
        public int getChannels() { return mChannels; }
        public int getCodec() { return mCodec; }
        /** The MIME type of the codec, as Android's says it (MediaRecorder.AudioEncoder's numbers). */
        public java.lang.String getMediaType() {
            switch (mCodec) {
            case 1: return MediaFormat.MIMETYPE_AUDIO_AMR_NB;
            case 2: return MediaFormat.MIMETYPE_AUDIO_AMR_WB;
            case 3: case 4: case 5: return MediaFormat.MIMETYPE_AUDIO_AAC;
            case 6: return MediaFormat.MIMETYPE_AUDIO_VORBIS;
            case 7: return MediaFormat.MIMETYPE_AUDIO_OPUS;
            default: throw new IllegalArgumentException("Unknown Audio codec " + mCodec);
            }
        }
        public int getProfile() { return mProfile; }
        public int getSampleRate() { return mSampleRate; }
    }

    public static final class VideoProfile {
        public static final int HDR_NONE = 0, HDR_HLG = 1, HDR_HDR10 = 2, HDR_HDR10PLUS = 3, HDR_DOLBY_VISION = 4;
        public static final int YUV_420 = 0x10, YUV_422 = 0x20, YUV_444 = 0x40;
        private final int mCodec, mWidth, mHeight, mFrameRate, mBitrate, mProfile;

        VideoProfile(int codec, int width, int height, int frameRate, int bitrate, int profile) {
            mCodec = codec;
            mWidth = width;
            mHeight = height;
            mFrameRate = frameRate;
            mBitrate = bitrate;
            mProfile = profile;
        }

        public int getCodec() { return mCodec; }
        /** The MIME type of the codec, as Android's says it (MediaRecorder.VideoEncoder's numbers). */
        public java.lang.String getMediaType() {
            switch (mCodec) {
            case 1: return MediaFormat.MIMETYPE_VIDEO_H263;
            case 2: return MediaFormat.MIMETYPE_VIDEO_AVC;
            case 3: return MediaFormat.MIMETYPE_VIDEO_MPEG4;
            case 4: return MediaFormat.MIMETYPE_VIDEO_VP8;
            case 5: return MediaFormat.MIMETYPE_VIDEO_HEVC;
            case 6: return MediaFormat.MIMETYPE_VIDEO_VP9;
            case 7: return MediaFormat.MIMETYPE_VIDEO_DOLBY_VISION;
            case 8: return MediaFormat.MIMETYPE_VIDEO_AV1;
            default: throw new IllegalArgumentException("Unknown Video codec " + mCodec);
            }
        }
        public int getBitrate() { return mBitrate; }
        public int getFrameRate() { return mFrameRate; }
        public int getWidth() { return mWidth; }
        public int getHeight() { return mHeight; }
        public int getProfile() { return mProfile; }
        public int getBitDepth() { return 8; }
        public int getChromaSubsampling() { return YUV_420; }
        public int getHdrFormat() { return HDR_NONE; }
    }
}
