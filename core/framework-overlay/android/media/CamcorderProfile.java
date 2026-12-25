// Overlay of core/framework/gen-src/android/media/CamcorderProfile.java (tools/build-framework.sh), in place of the
// generated stub, which said no camera had any profile (hasProfile false) and gave an empty one to get().
//
// Why. Every Android phone's cameras have camcorder profiles (the device's media_profiles.xml: at least QUALITY_HIGH and
// QUALITY_LOW for each camera, which the CTS asks for), and apps take a camera's video sizes from them: Instagram's camera
// (Facebook's Optic) lists a camera's profiles by hasProfile as it opens it and takes its video sizes from them -- none,
// and it gave up ("No supported profile found"; "Unable to start camera" in a report from 0.1.0.885) --, CameraX
// its video qualities.
//
// What it is: the profiles of the standard sizes a camera streams at (QCIF 176x144, CIF 352x288, QVGA 320x240, VGA 640x480,
// 480P 720x480, 720P 1280x720, 1080P 1920x1080 and the larger ones), each also as its time-lapse profile; QUALITY_HIGH the
// largest of them and QUALITY_LOW the smallest; H.264 and AAC in MPEG-4 at 30 frames a second, at bit rates a phone's
// profiles have. No high-speed profiles. A camera's sizes are what it said when it was opened (MeglerCameras, which opens it
// once for that). As Android's: get() with a quality of no known kind throws IllegalArgumentException, and one the camera
// has not RuntimeException; getAll, Android 12's way (Instagram's on Android 12 and later), is the same profile as
// EncoderProfiles, or null where there is none.
package android.media;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class CamcorderProfile {
    public static final int QUALITY_1080P = 6;
    public static final int QUALITY_2160P = 8;
    public static final int QUALITY_2K = 12;
    public static final int QUALITY_480P = 4;
    public static final int QUALITY_4KDCI = 10;
    public static final int QUALITY_720P = 5;
    public static final int QUALITY_8KUHD = 13;
    public static final int QUALITY_CIF = 3;
    public static final int QUALITY_HIGH = 1;
    public static final int QUALITY_HIGH_SPEED_1080P = 2004;
    public static final int QUALITY_HIGH_SPEED_2160P = 2005;
    public static final int QUALITY_HIGH_SPEED_480P = 2002;
    public static final int QUALITY_HIGH_SPEED_4KDCI = 2008;
    public static final int QUALITY_HIGH_SPEED_720P = 2003;
    public static final int QUALITY_HIGH_SPEED_CIF = 2006;
    public static final int QUALITY_HIGH_SPEED_HIGH = 2001;
    public static final int QUALITY_HIGH_SPEED_LOW = 2000;
    public static final int QUALITY_HIGH_SPEED_VGA = 2007;
    public static final int QUALITY_LOW = 0;
    public static final int QUALITY_QCIF = 2;
    public static final int QUALITY_QHD = 11;
    public static final int QUALITY_QVGA = 7;
    public static final int QUALITY_TIME_LAPSE_1080P = 1006;
    public static final int QUALITY_TIME_LAPSE_2160P = 1008;
    public static final int QUALITY_TIME_LAPSE_2K = 1012;
    public static final int QUALITY_TIME_LAPSE_480P = 1004;
    public static final int QUALITY_TIME_LAPSE_4KDCI = 1010;
    public static final int QUALITY_TIME_LAPSE_720P = 1005;
    public static final int QUALITY_TIME_LAPSE_8KUHD = 1013;
    public static final int QUALITY_TIME_LAPSE_CIF = 1003;
    public static final int QUALITY_TIME_LAPSE_HIGH = 1001;
    public static final int QUALITY_TIME_LAPSE_LOW = 1000;
    public static final int QUALITY_TIME_LAPSE_QCIF = 1002;
    public static final int QUALITY_TIME_LAPSE_QHD = 1011;
    public static final int QUALITY_TIME_LAPSE_QVGA = 1007;
    public static final int QUALITY_TIME_LAPSE_VGA = 1009;
    public static final int QUALITY_VGA = 9;
    public static final long RETURN_ADVANCED_VIDEO_PROFILES = 206033068L;
    public int audioBitRate;
    public int audioChannels;
    public int audioCodec;
    public int audioSampleRate;
    public int duration;
    public int fileFormat;
    public int quality;
    public int videoBitRate;
    public int videoCodec;
    public int videoFrameHeight;
    public int videoFrameRate;
    public int videoFrameWidth;

    /** Each standard quality's size and video bit rate: { quality, width, height, bits a second }, the smallest first. */
    private static final int[][] SIZES = {
        { QUALITY_QCIF, 176, 144, 192000 }, { QUALITY_QVGA, 320, 240, 1000000 }, { QUALITY_CIF, 352, 288, 1200000 },
        { QUALITY_VGA, 640, 480, 4000000 }, { QUALITY_480P, 720, 480, 5000000 }, { QUALITY_720P, 1280, 720, 12000000 },
        { QUALITY_2K, 2048, 1080, 17000000 }, { QUALITY_1080P, 1920, 1080, 17000000 }, { QUALITY_QHD, 2560, 1440, 24000000 },
        { QUALITY_2160P, 3840, 2160, 42000000 }, { QUALITY_4KDCI, 4096, 2160, 42000000 }, { QUALITY_8KUHD, 7680, 4320, 80000000 },
    };

    /** The first camera at the back, as get(quality) and hasProfile(quality) take it; 0 when there is none. */
    private static int backCamera() {
        int n = Math.max(0, megler.CameraNative.count());
        int[] info = new int[4];
        for (int i = 0; i < n; i++) if (megler.CameraNative.info(i, info) && info[0] == 0) return i;
        return 0;
    }

    private static boolean known(int quality) {
        int q = quality >= QUALITY_TIME_LAPSE_LOW && quality <= QUALITY_TIME_LAPSE_8KUHD ? quality - QUALITY_TIME_LAPSE_LOW : quality;
        return q >= QUALITY_LOW && q <= QUALITY_8KUHD || quality >= QUALITY_HIGH_SPEED_LOW && quality <= QUALITY_HIGH_SPEED_VGA;
    }

    /** The row of SIZES a camera's quality is, or null where the camera has no such profile. */
    private static int[] row(int cameraId, int quality) {
        if (cameraId < 0 || cameraId >= megler.CameraNative.count()) return null;
        int q = quality >= QUALITY_TIME_LAPSE_LOW && quality <= QUALITY_TIME_LAPSE_8KUHD ? quality - QUALITY_TIME_LAPSE_LOW : quality;
        if (q < QUALITY_LOW || q > QUALITY_8KUHD) return null;                   // the high-speed ones: none
        android.util.Size[] sizes = android.hardware.camera2.impl.MeglerCameras.streamSizes(cameraId);
        if (sizes == null) return null;
        int[] low = null, high = null;
        for (int[] r : SIZES) {
            boolean has = false;
            for (android.util.Size s : sizes) has |= s.getWidth() == r[1] && s.getHeight() == r[2];
            if (!has) continue;
            if (r[0] == q) return r;
            if (low == null) low = r;
            high = r;
        }
        return q == QUALITY_LOW ? low : q == QUALITY_HIGH ? high : null;
    }

    public static android.media.CamcorderProfile get(int quality) { return get(backCamera(), quality); }

    public static android.media.CamcorderProfile get(int cameraId, int quality) {
        if (!known(quality)) throw new IllegalArgumentException("Unsupported quality level: " + quality);
        int[] r = row(cameraId, quality);
        if (r == null) throw new RuntimeException("Error retrieving camcorder profile params");
        CamcorderProfile p = new CamcorderProfile();
        p.quality = quality;
        p.duration = 30;
        p.fileFormat = 2;          // MediaRecorder.OutputFormat.MPEG_4
        p.videoCodec = 2;          // MediaRecorder.VideoEncoder.H264
        p.videoFrameWidth = r[1];
        p.videoFrameHeight = r[2];
        p.videoFrameRate = 30;
        p.videoBitRate = r[3];
        p.audioCodec = 3;          // MediaRecorder.AudioEncoder.AAC
        p.audioBitRate = 96000;
        p.audioSampleRate = 48000;
        p.audioChannels = 1;
        return p;
    }

    /** Android 12's way: the same profile as EncoderProfiles; null for a camera or a quality with none. */
    public static android.media.EncoderProfiles getAll(java.lang.String cameraId, int quality) {
        if (!known(quality)) throw new IllegalArgumentException("Unsupported quality level: " + quality);
        int id;
        try {
            id = Integer.parseInt(cameraId);
        } catch (NumberFormatException e) {
            return null;
        }
        return row(id, quality) == null ? null : EncoderProfiles.meglerOf(get(id, quality));
    }
    public static boolean hasProfile(int quality) { return hasProfile(backCamera(), quality); }
    public static boolean hasProfile(int cameraId, int quality) { return known(quality) && row(cameraId, quality) != null; }
    protected CamcorderProfile() {}
}
