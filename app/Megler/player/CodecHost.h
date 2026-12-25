// A Java app's MediaCodec: megler_codec_host (core/include/megler.h) over Media
// Foundation's decoder transforms, the synchronous ones Windows itself has
// (MFTEnumEx, IMFTransform's ProcessInput and ProcessOutput; all of it is
// there for an app on Windows 10 Mobile 1703).
//
// The core hands over one sample at a time, already in the form a transform
// takes: H.264 and H.265 access units in Annex-B with the parameter sets in
// front of the first, raw AAC with its AudioSpecificConfig, MP3 frames
// (core/src/drivers/mg_java_media.c). Each push is decoded at once, and what
// comes out is kept here until the core pulls it:
// - a picture as the decoder wrote it, NV12, in the order the decoder hands
//   them out, which for Media Foundation's decoders is display order. Its
//   buffer is this host's own and is held, not copied, until the core lets
//   the picture go (a decoder that brings buffers of its own has them copied
//   out, so that its pool is not drained; so is P010, which a decoder of
//   ten-bit streams may offer alone, as NV12 with the high eight bits);
// - sound as 16-bit PCM, two channels at most (a decoder asked for stereo
//   where it can downmix, the first two channels taken where it cannot).
// A decoder's change of picture size or sound format
// (MF_E_TRANSFORM_STREAM_CHANGE) is followed: the output type is chosen again
// and the next pictures say their new size.
//
// Pictures are decoded on the graphics processor wherever a decoder takes a
// Direct3D 11 device (MF_SA_D3D11_AWARE), as venetium-w10m's Chromium decodes
// on ANGLE's: the device is GfxHost's own, the one the app's views are drawn
// on (made with the video interfaces), handed to the decoder through a DXGI
// device manager. Each picture is turned into B8G8R8A8 there by the video
// processor (feature level 9_3 has that, though a shader there cannot sample
// NV12) into a texture of a small pool of this file's, and the decoder's
// sample goes back to it at once. The core gets it as MEGLER_CODEC_GPU: a
// TextureView shows it from there (show_picture, GfxHost::showVideoFrame),
// and only what wants it in memory has it read back (read_picture). Every
// call that may use the device's immediate context, the decoder's own
// included, is made under GfxHost's lock, Direct2D drawing with it too.
// Below feature level 10_0 pictures larger than 1280x720 are read back as
// NV12 instead, a copy of each held one in B8G8R8A8 being too big there. The
// flag codec-no-gpu decodes in software, as before.
//
// How large and how fast its pictures may be (limits, for MediaCodecList's
// VideoCapabilities) is what Windows says of this device's graphics processor:
// whether it has a DXVA decoder for the kind (H.264's VLD, HEVC's Main) and
// the largest picture that takes, as Chromium asks it, never past what the
// processor's class is known to decode (an Adreno 304's 1080p at 30, an
// Adreno 530's 4K at 30); without a DXVA decoder, what the class decodes in
// software. The log says it once for each kind.
//
// Each decoder has a thread of its own in COM's multithreaded apartment, where
// all of its Media Foundation calls are made: the threads that ask are the
// app's, running Android code on stacks of the size the app chose (as
// MediaHost.h says), and two decoders -- an app's picture and its sound --
// then decode at the same time. Each call waits for that thread; pulls and
// releases do not go to it.
//
// mfplat.dll is delay-loaded (tools/build-appx.sh): a device without it lists
// no decoder instead of not starting.
//
// One CodecHost serves the process: shared().
#pragma once

#include "megler.h"

#include <string>

namespace megler::app {

class CodecHost {
public:
    static CodecHost& shared();
    CodecHost(const CodecHost&) = delete;
    CodecHost& operator=(const CodecHost&) = delete;

    /// The callbacks for megler_run_config.codec, with this as their user.
    megler_codec_host callbacks();
    /// Which decoder each kind would have, by name, in a line ("H.264: Microsoft H264 Video Decoder MFT; H.265: none; ...").
    std::string summary();
    /// For the tests: P010 rather than NV12 from a decoder that offers both, for decoders opened after this, so that the
    /// way taken for one that offers P010 alone is gone through on a PC whose decoders offer NV12 too.
    void preferTenBits(bool prefer);
    /// For the tests: a decoder's call that does not return in time. Work that returns in time answers true; work that
    /// does not answers false after the limit, and so does the next run, at once. Whether all of that held.
    static bool checkCallLimit();
    /// How much of a picture of `width` x `height` (a decoder's texture, where its output type said no size) is shown, the app
    /// having configured `askedWidth` x `askedHeight`: the asked size where the texture is that size padded to the decoder's
    /// blocks (less than 64 pixels more each way), else the whole picture. An app's format is a hint on Android, not a crop:
    /// TikTok Lite configures every H.265 decoder for 720x1280, and a landscape clip's 1024x576 was cut to 720x576.
    static void shownSize(int askedWidth, int askedHeight, int width, int height, int* shownWidth, int* shownHeight);
    /// How large and how fast a picture decoder's pictures may be (megler_codec_host.limits), from what Windows says of the
    /// device: `adapter`'s name and `featureLevel` (D3D_FEATURE_LEVEL), whether a device was had at all (`known`), whether its
    /// graphics processor has a DXVA decoder for the kind (`profile`), and the largest picture that decoder took (0 x 0:
    /// none). Never past what the graphics processor's class decodes. `why` says how it was found. Public for the tests.
    static megler_codec_limits decideLimits(const char* adapter, int featureLevel, bool known, bool profile, int probedWidth, int probedHeight, std::string* why);

    /// A decoder that did not come back from a call, as LocalState\codec-hung.txt keeps it, a line each: its name, the
    /// Megler it last hung under, how often under that one, under how many it hung having given nothing in the run, and
    /// whether it had decoded (given pictures or sound) in the run of its last hang. A line of before 0.1.0.943 is the
    /// name alone: taken as a hang under an earlier Megler, of a decoder that had given nothing.
    struct HungMark {
        std::string name;
        std::string build;   // Megler's version ("0.1.0.943"); "" for an earlier one's line
        int hangs = 1;       // hangs under `build`
        int builds = 1;      // Meglers it hung under having given nothing (0: it decoded before its last hang)
        bool worked = false; // it had decoded in the run of its last hang
    };
    static bool parseHungMark(const std::string& line, HungMark* mark);
    static std::string hungMarkLine(const HungMark& mark);
    /// Whether a decoder so marked is passed over by a run of Megler `build` other than the one that marked it (that one
    /// passes over what hung in it, whatever its mark). The mark lasts while its Megler does: a new one tries the decoder
    /// again -- but one that has hung under two having given nothing, which it never tries again (HEVCVideoExtension on
    /// the phone never came back from its first sample). A decoder that had decoded is tried again by the next run, and
    /// passed over by the runs of that Megler after it hung in three (each clean run takes its mark off: forgetHung).
    static bool hungPassedOver(const HungMark& mark, const std::string& build);
    /// The mark after one more hang under `build`, of a decoder that had decoded in that run (`worked`) or not.
    static HungMark hungAgain(const HungMark* was, const std::string& name, const std::string& build, bool worked);

    struct Codec;
    struct Picture;

private:
    CodecHost() = default;

    static bool supportsThunk(void* user, int kind);
    static bool limitsThunk(void* user, int kind, megler_codec_limits* limits);
    static void* openThunk(void* user, int kind, const megler_codec_format* format);
    static bool pushThunk(void* user, void* codec, const uint8_t* data, size_t size, int64_t timeUs);
    static void drainThunk(void* user, void* codec);
    static void* pullPictureThunk(void* user, void* codec, megler_codec_picture* picture);
    static void releasePictureThunk(void* user, void* picture);
    static bool pullSoundThunk(void* user, void* codec, megler_codec_sound* sound);
    static void flushThunk(void* user, void* codec);
    static void closeThunk(void* user, void* codec);
    static bool readPictureThunk(void* user, void* picture, megler_codec_picture* out);
    static int showPictureThunk(void* user, void* picture, int textureId);
};

} // namespace megler::app
