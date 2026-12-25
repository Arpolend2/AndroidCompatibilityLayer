/* The decoders behind MediaCodec, with real decoders under them (mg_codec_tests.c). */
#ifndef MG_CODEC_TESTS_H
#define MG_CODEC_TESTS_H

#include "mg_tests.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The core's codec (drivers/mg_java_media.c) over a host of real decoders -- the shell's own, Media Foundation's
 * transforms, on a PC (mg_tests --codec-windows, core/tests/mg_codec_windows.cpp) -- fed the streams that
 * tools/media-test-streams.py wrote into `streams` (core/tests/app/data/assets), as MediaCodec is fed by an app: what
 * comes out is checked against what the streams hold. H.264: every picture, in display order, the grey its number
 * says, at the visible size, with the parameter sets in each of the forms an app may give them, and after a flush only
 * what came after it. H.265 the same where the host has a decoder for it, Main and Main 10. AAC (raw and with ADTS
 * headers) and MP3: about as many frames as the packets hold, at 44100 Hz in two channels, a tone of 440 Hz as loud as
 * the stream's; xHE-AAC the same, by libxaac in the core, its loudness as the stream's MPEG-D DRC makes it. The host is set for the codec while the tests run and taken away after. Returns the number of failed
 * checks and adds the number made to *checks.
 */
struct megler_codec_host;
struct megler_gfx_host;
MEGLER_API int mg_codec_tests_run(const char *streams, const struct megler_codec_host *host, mg_test_sink sink, void *user, int *checks);
/*
 * Pictures decoded on the graphics processor (the shell's host with GfxHost's device): avc.mgau, every picture shown as a
 * texture's frame and drawn by a canvas of `gfx` on the graphics processor, and read back, the grey its number says both
 * ways. Where the host's pictures are not on the graphics processor, that is said and nothing more is checked.
 */
int mg_codec_gpu_run(const char *streams, const struct megler_codec_host *host, const struct megler_gfx_host *gfx, mg_test_sink sink, void *user,
                     int *checks);
/*
 * The same with the graphics processor's device lost between the decodes, and made again (`lose` takes it as lost; the next
 * call of a canvas makes the new one): a decoder whose device was lost moves to the new device at its next sample, and at
 * a flush; a decoder opened after is on the new one; every picture of each decode of avc.mgau is on the graphics processor,
 * shown from there by the new device's canvas and read back right. (On the lost device a picture is not shown: the shell
 * refuses it.)
 */
int mg_codec_gpu_lost_run(const char *streams, const struct megler_codec_host *host, const struct megler_gfx_host *gfx, void (*lose)(void), mg_test_sink sink,
                          void *user, int *checks);
/*
 * libxaac's decoder in the core (xaac/mg_xaac.h) on its own, no host needed: xhe.mgau (xHE-AAC with MPEG-D DRC),
 * aac.mgau, aac-mono.mgau, aac-mono-pce.mgau, aac-mono-pce-adts.mgau and aac51.mgau (tools/media-test-streams.py) in
 * `streams` decoded whole and again after a flush, with the DRC decoder's memory fitted to the stream, as libxaac
 * estimates the most, and fitted after a first try too small: the PCM the same to the bit each way; each stream in its
 * channels (mono in one, 5.1 mixed down to two), a frame for each unit, the 440 Hz tone at its level; the fitted DRC
 * decoder's memory well under the estimate, none for a stream without DRC, and no block allocated while decoding (but
 * where the decoder is made again for a mono stream it finds) or at a flush. mg_tests --xaac.
 */
MEGLER_API int mg_codec_xaac_run(const char *streams, mg_test_sink sink, void *user, int *checks);
/* Only the tests of H.265, Main and Main 10 (`how` says in their names what is different about the host this time). */
int mg_codec_tests_h265_run(const char *streams, const struct megler_codec_host *host, const char *how, mg_test_sink sink, void *user, int *checks);

/*
 * How fast the host's picture decoders are, with the core's codec over them as MediaCodec has it: the streams
 * `tools/media-test-streams.py --speed` makes (H.264 at 720p and 1080p, H.265 at 1080p, two seconds of a moving picture
 * each), those of them that are in `streams`, each decoded whole as fast as it goes: the time a picture takes to decode
 * and to be turned into a bitmap (renderFrame), and how many units went in before the first picture came out; and first
 * renderFrame alone, on a made-up picture of 1920 x 1080 with no decoder at work beside it. Checked:
 * every picture came out, in order, at the stream's size. Returns the number of failed checks and adds the number made
 * to *checks.
 */
MEGLER_API int mg_codec_speed_run(const char *streams, const struct megler_codec_host *host, mg_test_sink sink, void *user, int *checks);

#ifdef __cplusplus
}
#endif

#endif
