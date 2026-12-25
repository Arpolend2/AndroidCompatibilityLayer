// Overlay of core/framework/src/android/media/MediaCodecList.java (tools/build-framework.sh).
// It differs in infos(): every decoder is listed only when megler.MediaCodecNative.supported says its type can be decoded;
// the original listed H.264, AAC and MP3 always and asked only for HEVC.
//
// Why. The list must be what MediaCodec can make, and here that is whatever the shell's decoders are (megler_codec_host in
// megler.h; core/src/drivers/mg_java_media.c asks it in supported()), which a phone may lack one of. With none the list is
// empty, which Android allows: an app finds no decoder and createDecoderByType throws IOException, as on a phone without
// one. Before, AIDA64's Codecs page listed three decoders that could not be made.
//
// And each picture decoder's VideoCapabilities, and the level each of its profiles is given, are the device's own
// (megler.MediaCodecNative.limits: what the shell finds this device's decoder takes, as a phone's media_codecs.xml says it),
// where the original's said 4096 x 4096, 4K at 60 and level 5.2 on every phone, a Lumia 650 too. AAC's profiles take in
// AAC-LD, AAC-ELD and xHE-AAC as well, which the core decodes with libxaac where the shell's (Windows') decoder does not
// (core/src/xaac/mg_xaac.h), as Android's AAC decoder lists them. Everything else is the original's, unchanged.
package android.media;

import java.util.ArrayList;

/** The decoders Megler has (see MediaCodecInfo): H.264 and HEVC video, AAC and MP3 audio. No encoders. */
public final class MediaCodecList {
    public static final int REGULAR_CODECS = 0, ALL_CODECS = 1;
    private static MediaCodecInfo[] sInfos;
    static synchronized MediaCodecInfo[] infos() {
        if (sInfos == null) {
            int[] avc = {
                MediaCodecInfo.CodecProfileLevel.AVCProfileConstrainedBaseline, MediaCodecInfo.CodecProfileLevel.AVCProfileBaseline,
                MediaCodecInfo.CodecProfileLevel.AVCProfileMain, MediaCodecInfo.CodecProfileLevel.AVCProfileConstrainedHigh,
                MediaCodecInfo.CodecProfileLevel.AVCProfileHigh,
            };
            int[] hevc = { MediaCodecInfo.CodecProfileLevel.HEVCProfileMain, MediaCodecInfo.CodecProfileLevel.HEVCProfileMain10 };
            ArrayList<MediaCodecInfo> l = new ArrayList<>();
            if (megler.MediaCodecNative.supported(MediaFormat.MIMETYPE_VIDEO_AVC))
                l.add(new MediaCodecInfo("c2.megler.avc.decoder", false, MediaCodecInfo.CodecCapabilities.video(MediaFormat.MIMETYPE_VIDEO_AVC, avc, video(MediaFormat.MIMETYPE_VIDEO_AVC))));
            if (megler.MediaCodecNative.supported(MediaFormat.MIMETYPE_VIDEO_HEVC))
                l.add(new MediaCodecInfo("c2.megler.hevc.decoder", false, MediaCodecInfo.CodecCapabilities.video(MediaFormat.MIMETYPE_VIDEO_HEVC, hevc, video(MediaFormat.MIMETYPE_VIDEO_HEVC))));
            if (megler.MediaCodecNative.supported(MediaFormat.MIMETYPE_AUDIO_AAC))
                l.add(new MediaCodecInfo("c2.megler.aac.decoder", false, MediaCodecInfo.CodecCapabilities.audio(MediaFormat.MIMETYPE_AUDIO_AAC, 8,
                    new int[] { MediaCodecInfo.CodecProfileLevel.AACObjectLC, MediaCodecInfo.CodecProfileLevel.AACObjectHE, MediaCodecInfo.CodecProfileLevel.AACObjectHE_PS,
                                MediaCodecInfo.CodecProfileLevel.AACObjectLD, MediaCodecInfo.CodecProfileLevel.AACObjectELD, MediaCodecInfo.CodecProfileLevel.AACObjectXHE })));
            if (megler.MediaCodecNative.supported(MediaFormat.MIMETYPE_AUDIO_MPEG))
                l.add(new MediaCodecInfo("c2.megler.mp3.decoder", false, MediaCodecInfo.CodecCapabilities.audio(MediaFormat.MIMETYPE_AUDIO_MPEG, 2, new int[0])));
            sInfos = l.toArray(new MediaCodecInfo[0]);
        }
        return sInfos;
    }
    /** The device's limits for a picture decoder of `mime` (megler.MediaCodecNative.limits). */
    private static MediaCodecInfo.VideoCapabilities video(String mime) {
        int[] l = new int[4];
        megler.MediaCodecNative.limits(mime, l);
        return new MediaCodecInfo.VideoCapabilities(mime, l[0], l[1], l[2]);
    }
    public MediaCodecList(int kind) {}
    public static int getCodecCount() { return infos().length; }
    public static MediaCodecInfo getCodecInfoAt(int i) { MediaCodecInfo[] a = infos(); if (i < 0 || i >= a.length) throw new IllegalArgumentException(); return a[i]; }
    public static MediaCodecInfo getInfoFor(String name) { for (MediaCodecInfo i : infos()) if (i.getName().equals(name)) return i; return null; }
    public MediaCodecInfo[] getCodecInfos() { return infos().clone(); }
    public String findDecoderForFormat(MediaFormat f) {
        String mime = f.getString(MediaFormat.KEY_MIME);
        if (mime == null) return null;
        for (MediaCodecInfo i : infos()) {
            for (String t : i.getSupportedTypes()) if (t.equalsIgnoreCase(mime) && i.getCapabilitiesForType(t).isFormatSupported(f)) return i.getName();
        }
        return null;
    }
    public String findEncoderForFormat(MediaFormat f) { return null; }
}
