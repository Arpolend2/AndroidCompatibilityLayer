/*
 * AAC that Windows' decoder does not decode, decoded in the core: xHE-AAC (USAC, audio object type 42) above all, and
 * AAC-LD (23) and AAC-ELD (39), with Ittiam's libxaac -- the decoder Android has shipped as external/libxaac since
 * Android 9 (c2.android.xaac.decoder, OMX.google.xaac.decoder), Apache License 2.0.
 *
 * Android's AAC decoder has decoded xHE-AAC since Android 9, and apps that see a newer Android send it: Facebook's
 * videos all have xHE-AAC sound. Windows' AAC decoder (Media Foundation's, the shell's) takes AAC LC and HE-AAC v1 and v2
 * alone, and goes on doing those (core/src/drivers/mg_java_media.c chooses).
 *
 * libxaac's own files are in core/third_party/libxaac, as they are in AOSP but for the folders, which are one there
 * (its README.md says which tag, and what was taken), and for a few changes of Megler's to its DRC decoder's memory,
 * which the README lists. Each of its C files is compiled by one mg_xaac_lib_*.c of this folder, with its warnings off
 * (mg_xaac_config.h), in plain C on every processor: its generic C paths, none of its ARM or x86 assembly. The build
 * scripts name core/third_party/libxaac as an include path: three of its files include their own headers with <>.
 *
 * As Android's c2.android.xaac.decoder does it: the stream's AudioSpecificConfig (csd-0) starts the decoder; each access
 * unit gives a frame of 16-bit PCM, interleaved; MPEG-D DRC (USAC's loudness and dynamic range metadata) is applied by
 * libxaac's DRC decoder with the format's aac-target-ref-level, aac-drc-cut-level, aac-drc-boost-level,
 * aac-drc-heavy-compression and aac-drc-effect-type, Android's defaults where the format has none; more than two
 * channels are mixed down to two, which is what Megler's sound takes.
 */
#ifndef MG_XAAC_H
#define MG_XAAC_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_xaac mg_xaac;

/* MediaFormat's DRC keys, in their own units (Android's c2 codec turns them into libxaac's the same way). */
typedef struct mg_xaac_drc {
    i32 target_ref_level;     /* aac-target-ref-level: in 0.25 dB steps below full scale, 0..127; -1 none */
    i32 encoded_target_level; /* aac-encoded-target-level: taken, as Android's xaac decoder takes it, and not used */
    i32 cut, boost;           /* aac-drc-cut-level, aac-drc-boost-level: 0..127 */
    i32 heavy;                /* aac-drc-heavy-compression: 0 or 1 */
    i32 effect;               /* aac-drc-effect-type: -1 (off) .. 6 */
} mg_xaac_drc;

/* Android's defaults (C2SoftXaacDec): -16 dB, unknown, full cut and boost, heavy compression, "limited playback range". */
void mg_xaac_drc_default(mg_xaac_drc *drc);

/* Whether libxaac decodes this audio object type: AAC Main, LC, LTP, SBR, ER AAC LC, LD, PS, ELD and USAC. */
bool mg_xaac_takes(u32 object_type);

/* The audio object type an AudioSpecificConfig says (2 AAC LC, 5 SBR, 29 PS, 42 USAC), 0 for none. */
u32 mg_xaac_object_type(const u8 *asc, size_t n);

/* A decoder for this AudioSpecificConfig; NULL (and a line in the log) when libxaac would not take it. `drc` may be NULL. */
mg_xaac *mg_xaac_open(const u8 *asc, size_t n, const mg_xaac_drc *drc);

/*
 * One access unit (raw: no ADTS or LATM header). The PCM it gives, 16-bit and interleaved, stays in the decoder's memory
 * until the next call; `*frames` is how many sample frames (0 for none). A unit the decoder cannot decode gives silence
 * of a frame's length, as Android's does, so that the sound keeps its time.
 */
const i16 *mg_xaac_decode(mg_xaac *x, const u8 *unit, size_t n, i32 *frames);

/* The rate and channels of the PCM it gives (0 until it knows them). */
i32 mg_xaac_rate(const mg_xaac *x);
/* Whether the decoder could not be made again at a flush (mg_xaac_flush): nothing of it is left, decode gives nothing. */
bool mg_xaac_dead(const mg_xaac *x);
i32 mg_xaac_channels(const mg_xaac *x);

/* A seek: nothing of the stream before is used again. */
void mg_xaac_flush(mg_xaac *x);
void mg_xaac_close(mg_xaac *x);

/* Tests: the n-th of libxaac's allocations from now (1 the next) fails, as one does when the process is out of addresses. */
void mg_xaac_test_fail_alloc(int n);
/* For the tests: how many blocks of memory the decoders have allocated so far (a flush makes its decoder again in its own). */
int mg_xaac_test_new_blocks(void);
/* The memory a decoder holds now, its DRC decoder's with it, in KB; and its DRC decoder's alone (0 where it has none). */
u32 mg_xaac_memory_kb(const mg_xaac *x);
u32 mg_xaac_drc_memory_kb(const mg_xaac *x);
/* For the tests: a decoder with room for 2 channels made again with the default's, as for a stream with more (false: none to widen, or dead). */
bool mg_xaac_test_widen(mg_xaac *x);
/*
 * For the tests: `on` false has the decoders opened or flushed from now on give the DRC decoder libxaac's estimate of the
 * memory a stream could need, as before it was fitted to the stream (mg_xaac.c, config_drc); true, as by default, fit it,
 * trying `first` bytes for the stream first where its own decoder has not been fitted yet, and libxaac's estimate where
 * that is short (0: as by default, what the newest DRC decoder was fitted to, then 512 KB, then the estimate).
 */
void mg_xaac_test_drc_fit(bool on, u32 first);

#ifdef __cplusplus
}
#endif

#endif
