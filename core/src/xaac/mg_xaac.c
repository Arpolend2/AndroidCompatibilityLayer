/*
 * libxaac's decoder and its MPEG-D DRC decoder behind mg_xaac.h, driven as Android's c2.android.xaac.decoder drives them
 * (frameworks/av, media/codec2/components/xaac/C2SoftXaacDec.cpp): the same calls in the same order.
 */
#include "mg_xaac.h"

#include "ixheaacd_type_def.h"
#include "ixheaacd_error_standards.h"
#include "ixheaacd_error_codes.h"
#include "ixheaacd_apicmd_standards.h"
#include "ixheaacd_memory_standards.h"
#include "ixheaacd_aac_config.h"
#include "impd_apicmd_standards.h"
#include "impd_drc_config_params.h"
#include "impd_drc_error_codes.h"

IA_ERRORCODE ixheaacd_dec_api(pVOID p_ia_module_obj, WORD32 i_cmd, WORD32 i_idx, pVOID pv_value);
IA_ERRORCODE ia_drc_dec_api(pVOID p_ia_module_obj, WORD32 i_cmd, WORD32 i_idx, pVOID pv_value);

#define DRC_BUF 16384 /* the DRC decoder's input and output: 4096 samples of two channels, as Android gives it */
#define DRC_FIRST (512u << 10) /* the DRC decoder's memory for its stream, tried first where nothing says better (config_drc) */
#define MAX_ALLOCS 24

/* Blocks of memory had for libxaac, each with its size as allocated (to be had again by the decoder made at a flush). */
typedef struct xblocks {
    void *p[2 * MAX_ALLOCS];
    u32 size[2 * MAX_ALLOCS];
    int n;
} xblocks;

struct mg_xaac {
    void *dec, *drc;                   /* the two modules' API objects */
    bool made;                         /* init_decoder went through: the decoder has all its memory and takes calls */
    bool dead;                         /* it could not be made again at a flush: nothing of libxaac's is left, every call fails (mg_xaac_dead) */
    WORD32 max_channels;               /* the channels it has room for: 2 (stream_room), or 0 for libxaac's default of 6 */
    bool room_settled;                 /* made again once for the channels its stream turned out to have (widen, narrow) */
    xblocks mem;                       /* the decoder's memory */
    xblocks drc_mem;                   /* the DRC decoder's, made again with each configuration */
    xblocks spare;                     /* at a flush, the memory of the decoder before, for the new one to take (xalloc) */
    u8 *in;                            /* the decoder's input buffer and output buffer (its memory) */
    u32 in_size;
    u8 *out;
    u32 out_size;
    u8 *drc_in, *drc_out;
    i16 *pcm;                          /* what decode hands back: a frame, two channels at most */
    size_t pcm_cap;
    bool initialized, config_flush;    /* C2SoftXaacDec's mIsCodecInitialized, mIsCodecConfigFlushRequired */
    bool drc_present;                  /* mMpegDDRCPresent */
    UWORD32 drc_used;                  /* the bytes of the DRC decoder's memory for its stream that it used (config_drc_made) */
    UWORD32 drc_fit;                   /* and what it is given of them, fitted to what it used (config_drc); 0 not known yet */
    i32 rate, channels, wordsize, object_type;
    i32 last_frames;                   /* the newest frame's length, for the silence of one that failed */
    i64 units, failed;
    /* What it was opened with, to start again from at a flush. */
    u8 *asc;
    size_t asc_size;
    mg_xaac_drc settings;
};

void mg_xaac_drc_default(mg_xaac_drc *drc)
{
    drc->target_ref_level = 64; /* -16 dB */
    drc->encoded_target_level = -1;
    drc->cut = 127;
    drc->boost = 127;
    drc->heavy = 1;
    drc->effect = 3; /* limited playback range */
}

bool mg_xaac_takes(u32 aot)
{
    return aot == 1 || aot == 2 || aot == 4 || aot == 5 || aot == 17 || aot == 23 || aot == 29 || aot == 39 || aot == 42;
}

u32 mg_xaac_object_type(const u8 *d, size_t n)
{
    u32 aot;
    if (!d || n < 1) return 0;
    aot = d[0] >> 3;
    if (aot == 31) aot = n < 2 ? 0 : 32 + (((u32)(d[0] & 7) << 3) | (d[1] >> 5));
    return aot;
}

/* `k` bits of `d` from bit *at on (most significant first); 0 past its end, *at counting on so the caller can tell. */
static u32 asc_bits(const u8 *d, size_t n, u32 *at, u32 k)
{
    u32 v = 0;
    while (k--) {
        const u32 i = *at >> 3;
        v = v << 1 | (i < n ? (u32)(d[i] >> (7 - (*at & 7))) & 1 : 0);
        (*at)++;
    }
    return v;
}

/*
 * The channels of a program_config_element (ISO/IEC 14496-3, 4.4.1.1) from bit *at on: its front, side and back elements,
 * a CPE two and an SCE one, and its LFEs. 0 where it runs past the end.
 */
static u32 pce_channels(const u8 *d, size_t n, u32 *at)
{
    u32 elements, lfe, i, ch;
    (void)asc_bits(d, n, at, 4 + 2 + 4); /* element_instance_tag, object_type, sampling_frequency_index */
    elements = asc_bits(d, n, at, 4);
    elements += asc_bits(d, n, at, 4);
    elements += asc_bits(d, n, at, 4);
    lfe = asc_bits(d, n, at, 2);
    (void)asc_bits(d, n, at, 3 + 4); /* num_assoc_data_elements, num_valid_cc_elements */
    if (asc_bits(d, n, at, 1)) (void)asc_bits(d, n, at, 4); /* mono_mixdown_present, its element */
    if (asc_bits(d, n, at, 1)) (void)asc_bits(d, n, at, 4); /* stereo_mixdown_present, its element */
    if (asc_bits(d, n, at, 1)) (void)asc_bits(d, n, at, 3); /* matrix_mixdown_idx_present, its index, pseudo_surround */
    for (ch = lfe, i = 0; i < elements; i++) ch += asc_bits(d, n, at, 5) >> 4 ? 2 : 1; /* is_cpe, tag_select */
    return *at <= (u32)n * 8 ? ch : 0;
}

/* The object types whose AudioSpecificConfig goes on with a GASpecificConfig (AAC's own, and AAC under SBR and PS). */
static bool ga_specific(u32 aot)
{
    return (aot >= 1 && aot <= 4) || aot == 6 || aot == 7 || aot == 17 || (aot >= 19 && aot <= 23);
}

/*
 * The channels the decoder is to have room for. libxaac's default is 6, and an AAC decoder's memory is sized for 7: 20 MB,
 * most of it buffers for each channel -- and an xHE-AAC stream's DRC decoder 17.9 MB more, so that Facebook's process held
 * some 38 MB for each of its up to three decoders (0.1.0.940). Room for 2 where the stream has no more: USAC (xHE-AAC),
 * whose decoder in libxaac takes 2 channels at most (MAX_NUM_CHANNELS_USAC_LVL2), and AAC whose AudioSpecificConfig says 1
 * or 2 channels: its channelConfiguration, or for 0 the program_config_element that follows in its GASpecificConfig, as
 * an MP4's has it (one not there, in the stream itself, says nothing here). libxaac checks a stream's channels against
 * the room before it uses memory for them (IA_XHEAAC_DEC_INIT_FATAL_STREAM_CHAN_GT_MAX, and each frame's
 * IA_XHEAAC_DEC_CONFIG_NONFATAL_INVALID_MAX_CHANNEL): a stream that has more after all is made again with the default's
 * room (widen), never decoded past its memory.
 */
static WORD32 stream_room(u32 aot, const u8 *asc, size_t n)
{
    u32 at = 0, sfi, cfg, core = aot, ch;
    if (aot == 42) return 2;
    if (asc_bits(asc, n, &at, 5) == 31) (void)asc_bits(asc, n, &at, 6);
    sfi = asc_bits(asc, n, &at, 4);
    if (sfi == 15) (void)asc_bits(asc, n, &at, 24);
    cfg = asc_bits(asc, n, &at, 4);
    if (cfg != 0) return at <= (u32)n * 8 && (cfg == 1 || cfg == 2) ? 2 : 0;
    if (aot == 5 || aot == 29) {
        /* (Explicit SBR or PS: the extension's sampling frequency, then the object type of the AAC under it.) */
        if (asc_bits(asc, n, &at, 4) == 15) (void)asc_bits(asc, n, &at, 24);
        if ((core = asc_bits(asc, n, &at, 5)) == 31) core = 32 + asc_bits(asc, n, &at, 6);
    }
    if (!ga_specific(core)) return 0;
    (void)asc_bits(asc, n, &at, 1); /* frameLengthFlag */
    if (asc_bits(asc, n, &at, 1)) (void)asc_bits(asc, n, &at, 14); /* dependsOnCoreCoder, coreCoderDelay */
    (void)asc_bits(asc, n, &at, 1); /* extensionFlag */
    ch = pce_channels(asc, n, &at);
    return ch == 1 || ch == 2 ? 2 : 0;
}

/* The tests' allocation that is to fail, counted from 1 (mg_xaac_test_fail_alloc); 0 for none. And the blocks allocated so far. */
static int g_fail_alloc;
static int g_new_blocks; /* (not atomic: the tests read it with one decoder at work) */

void mg_xaac_test_fail_alloc(int n) { g_fail_alloc = n; }

int mg_xaac_test_new_blocks(void) { return g_new_blocks; }

/*
 * Memory for libxaac, aligned as it asks; freed with the decoder (or with the DRC decoder's configuration). At a flush the
 * smallest block of the decoder before that holds it, zeroed as a new one is: the new decoder asks for the same blocks in
 * the same order, and none is had anew. Each flush used to give back an xHE-AAC decoder's memory and ask for it again --
 * some 16 MB in one block, at every loop of a video of Facebook's -- and a 32-bit process short of addresses had no room
 * for it the second time (0.1.0.940).
 */
static void *xalloc(mg_xaac *x, xblocks *list, u32 size, u32 align)
{
    u8 *p;
    size_t raw;
    uintptr_t a;
    int i, best = -1;
    if (list->n >= MAX_ALLOCS) return NULL;
    if (g_fail_alloc > 0 && --g_fail_alloc == 0) return NULL;
    if (align < 8) align = 8;
    raw = (size_t)size + align;
    for (i = 0; i < x->spare.n; i++)
        if (x->spare.p[i] && x->spare.size[i] >= raw && (best < 0 || x->spare.size[i] < x->spare.size[best])) best = i;
    if (best >= 0) {
        p = (u8 *)x->spare.p[best];
        raw = x->spare.size[best];
        x->spare.p[best] = NULL;
        memset(p, 0, raw);
    } else {
        p = (u8 *)mg_try_alloc(raw);
        if (!p) return NULL;
        g_new_blocks++;
    }
    list->p[list->n] = p;
    list->size[list->n++] = (u32)raw;
    a = ((uintptr_t)p + align - 1) & ~(uintptr_t)(align - 1);
    return (void *)a;
}

static void free_list(xblocks *b)
{
    while (b->n > 0) {
        b->n--;
        free(b->p[b->n]);
        b->p[b->n] = NULL;
    }
}

/* The blocks of `from` kept for the decoder made next (spare), `from` left empty. */
static void keep_blocks(mg_xaac *x, xblocks *from)
{
    while (from->n > 0 && x->spare.n < 2 * MAX_ALLOCS) {
        from->n--;
        x->spare.p[x->spare.n] = from->p[from->n];
        x->spare.size[x->spare.n++] = from->size[from->n];
    }
    free_list(from);
}

static u32 blocks_kb(const xblocks *b)
{
    u64 n = 0;
    int i;
    for (i = 0; i < b->n; i++) n += b->size[i];
    return (u32)((n + 1023) >> 10);
}

static bool fatal(IA_ERRORCODE e) { return (e & IA_FATAL_ERROR) != 0; }

static IA_ERRORCODE dec(mg_xaac *x, WORD32 cmd, WORD32 idx, void *v) { return ixheaacd_dec_api(x->dec, cmd, idx, v); }
static IA_ERRORCODE drc(mg_xaac *x, WORD32 cmd, WORD32 idx, void *v) { return ia_drc_dec_api(x->drc, cmd, idx, v); }
static void unmake(mg_xaac *x);
static bool widen(mg_xaac *x, const char *why);
static bool narrow(mg_xaac *x, const u8 *unit, size_t n);

/* initXAACDecoder: the API object, the configuration before memory, the memory tables and the memory. */
static bool init_decoder(mg_xaac *x)
{
    UWORD32 size = 0, flag = 1;
    WORD32 n = 0, i;
    void *p;
    if (fatal(ixheaacd_dec_api(NULL, IA_API_CMD_GET_API_SIZE, 0, &size)) || !(x->dec = xalloc(x, &x->mem, size, 4))) return false;
    if (fatal(dec(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_API_PRE_CONFIG_PARAMS, NULL))) return false;
    if (fatal(ia_drc_dec_api(NULL, IA_API_CMD_GET_API_SIZE, 0, &size)) || !(x->drc = xalloc(x, &x->mem, size, 4))) return false;
    if (fatal(drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_API_PRE_CONFIG_PARAMS, NULL))) return false;
    /* The stream as an MP4 has it: an AudioSpecificConfig first, then raw access units. */
    if (fatal(dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_MP4FLAG, &flag))) return false;
    /*
     * Its memory for the channels the stream has, where it says (stream_room): before the memory tables are made. And two
     * channels at most: more are mixed down by the decoder -- asked for only where it has room for more (a stream of 1 or 2
     * channels has the room of 2). Asked of a mono stream, libxaac says 2 channels and writes the mono samples apart by
     * two, and counts the bytes of one: each frame came out half as long, a sample a channel, its right one silent. A
     * mono stream gives one channel, as Android's decoders give it (C2SoftXaacDec asks for no mixing down; C2SoftAacDec
     * says the stream's channels).
     */
    if (x->max_channels) (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_MAX_CHANNEL, &x->max_channels);
    else (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DOWNMIX_STEREO, &flag);
    if (fatal(dec(x, IA_API_CMD_GET_MEMTABS_SIZE, 0, &size)) || !(p = xalloc(x, &x->mem, size, 4))) return false;
    if (fatal(dec(x, IA_API_CMD_SET_MEMTABS_PTR, 0, p))) return false;
    if (fatal(dec(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_API_POST_CONFIG_PARAMS, NULL))) return false;
    if (fatal(dec(x, IA_API_CMD_GET_N_MEMTABS, 0, &n))) return false;
    for (i = 0; i < n; i++) {
        WORD32 msize = 0, align = 0, type = 0;
        if (fatal(dec(x, IA_API_CMD_GET_MEM_INFO_SIZE, i, &msize)) || fatal(dec(x, IA_API_CMD_GET_MEM_INFO_ALIGNMENT, i, &align)) ||
            fatal(dec(x, IA_API_CMD_GET_MEM_INFO_TYPE, i, &type)))
            return false;
        if (msize < 0 || align < 0 || !(p = xalloc(x, &x->mem, (u32)msize, (u32)align))) return false;
        if (fatal(dec(x, IA_API_CMD_SET_MEM_PTR, i, p))) return false;
        if (type == IA_MEMTYPE_INPUT) {
            x->in = (u8 *)p;
            x->in_size = (u32)msize;
        } else if (type == IA_MEMTYPE_OUTPUT) {
            x->out = (u8 *)p;
            x->out_size = (u32)msize;
        }
    }
    x->made = x->in && x->out;
    return x->made;
}

/* initXAACDrc: the format's DRC settings (their values as C2SoftXaacDec turns them into libxaac's). */
static void init_drc_settings(mg_xaac *x, const mg_xaac_drc *d)
{
    WORD32 v = d->target_ref_level;
    FLOAT32 f;
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_TARGET_LEVEL, &v);
    v = d->target_ref_level; /* (libxaac turns this one into its own units in place) */
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_TARGET_LOUDNESS, &v);
    f = (FLOAT32)(d->cut < 0 ? 0 : d->cut > 127 ? 127 : d->cut) / 127.0f;
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_CUT, &f);
    f = (FLOAT32)(d->boost < 0 ? 0 : d->boost > 127 ? 127 : d->boost) / 127.0f;
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_BOOST, &f);
    v = d->heavy ? 1 : 0;
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_HEAVY_COMP, &v);
    v = d->effect;
    (void)dec(x, IA_API_CMD_SET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_EFFECT_TYPE, &v);
}

/*
 * The stream's loudness information and DRC configuration, as the decoder found them in its configuration extensions
 * (USAC's: libxaac has them for no other stream). False where there is none for the DRC decoder to take.
 */
static bool drc_payloads(mg_xaac *x, WORD32 sizes[2][16], void *ptrs[2][16], WORD32 *num_config_ext, WORD32 *num_elements)
{
    WORD32 i;
    bool any = false;
    memset(sizes, 0, sizeof(WORD32[2][16]));
    memset(ptrs, 0, sizeof(void *[2][16]));
    *num_config_ext = *num_elements = 0;
    if (fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_EXT_ELE_BUF_SIZES, &sizes[0][0])) ||
        fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_EXT_ELE_PTR, ptrs)) ||
        fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_NUM_ELE, num_elements)) ||
        fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_NUM_CONFIG_EXT, num_config_ext)))
        return false;
    for (i = 0; i < *num_config_ext && i < 16; i++)
        if (sizes[0][i] > 0 && sizes[0][i] <= DRC_BUF && ptrs[0][i]) any = true;
    for (i = 0; i < *num_elements && i < 16; i++)
        if (sizes[1][i] > 0 && sizes[1][i] <= DRC_BUF && ptrs[1][i]) any = true;
    return any;
}

/*
 * configMPEGDDrc: the DRC decoder set up for the stream the decoder found, fed the stream's DRC and loudness configuration.
 * Only where the stream has some (drc_payloads): the DRC decoder's memory was made for every stream before, AAC's too,
 * and given back at once (config_drc) -- an allocation of 17.9 MB at each start, for nothing. `stream_mem`: the bytes of
 * its memory for what it sets up for the stream (IA_DRC_DEC_CONFIG_PARAM_MG_STREAM_MEM; 0 libxaac's estimate of the
 * most). False where that was too little for the stream (libxaac says so before it uses any past it): else drc_present
 * says whether it is set up, and drc_used how much of stream_mem it used.
 */
static bool config_drc_made(mg_xaac *x, UWORD32 stream_mem)
{
    WORD32 v = 0, i, num_elements = 0, num_config_ext = 0, fmt = 1, sizes[2][16];
    UWORD32 sbr_mode = 0, size = 0;
    void *ptrs[2][16];
    void *p;
    bool any = false;
    free_list(&x->drc_mem);
    x->drc_in = x->drc_out = NULL;
    x->drc_present = false;
    if (!drc_payloads(x, sizes, ptrs, &num_config_ext, &num_elements)) return true;
    /* (More channels than the DRC decoder is built for, MG_XAAC_DRC_CHANNELS, it refuses, non-fatally: no DRC then.) */
    if (fatal(drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_SAMP_FREQ, &x->rate)) ||
        drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_NUM_CHANNELS, &x->channels) != IA_NO_ERROR ||
        fatal(drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_PCM_WDSZ, &x->wordsize)))
        return true;
    if (!fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_EFFECT_TYPE, &v))) (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_DRC_EFFECT_TYPE, &v);
    if (!fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_TARGET_LOUDNESS, &v))) (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_DRC_TARGET_LOUDNESS, &v);
    if (!fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_DRC_LOUD_NORM, &v))) (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_DRC_LOUD_NORM, &v);
    (void)dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_SBR_MODE, &sbr_mode);
    (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_MG_STREAM_MEM, &stream_mem);
    if (fatal(drc(x, IA_API_CMD_GET_MEMTABS_SIZE, 0, &size)) || !(p = xalloc(x, &x->drc_mem, size, 4))) return true;
    if (fatal(drc(x, IA_API_CMD_SET_MEMTABS_PTR, 0, p)) || fatal(drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_API_POST_CONFIG_PARAMS, NULL))) return true;
    /* initMPEGDDDrc: its two blocks of memory, and the input and output buffers. */
    for (i = 0; i < 2; i++) {
        WORD32 msize = 0, align = 0, type = 0;
        if (fatal(drc(x, IA_API_CMD_GET_MEM_INFO_SIZE, i, &msize)) || fatal(drc(x, IA_API_CMD_GET_MEM_INFO_ALIGNMENT, i, &align)) ||
            fatal(drc(x, IA_API_CMD_GET_MEM_INFO_TYPE, i, &type)) || msize < 0 || align < 0 || !(p = xalloc(x, &x->drc_mem, (u32)msize, (u32)align)) ||
            fatal(drc(x, IA_API_CMD_SET_MEM_PTR, i, p)))
            return true;
    }
    if (!(x->drc_in = (u8 *)xalloc(x, &x->drc_mem, DRC_BUF, 4)) || fatal(drc(x, IA_API_CMD_SET_MEM_PTR, 2, x->drc_in))) return true;
    if (!(x->drc_out = (u8 *)xalloc(x, &x->drc_mem, DRC_BUF, 4)) || fatal(drc(x, IA_API_CMD_SET_MEM_PTR, 3, x->drc_out))) return true;
    if (fatal(drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_SET_BUFF_PTR, NULL))) return true;
    for (i = 0; i < num_config_ext && i < 16; i++) {
        if (sizes[0][i] <= 0 || sizes[0][i] > DRC_BUF || !ptrs[0][i]) continue;
        memcpy(x->drc_in, ptrs[0][i], (size_t)sizes[0][i]);
        (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_BITS_FORMAT, &fmt);
        (void)drc(x, IA_API_CMD_SET_INPUT_BYTES_IL_BS, 0, &sizes[0][i]);
        if (!fatal(drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_CPY_IL_BSF_BUFF, NULL))) any = true;
    }
    for (i = 0; i < num_elements && i < 16; i++) {
        if (sizes[1][i] <= 0 || sizes[1][i] > DRC_BUF || !ptrs[1][i]) continue;
        memcpy(x->drc_in, ptrs[1][i], (size_t)sizes[1][i]);
        (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_BITS_FORMAT, &fmt);
        (void)drc(x, IA_API_CMD_SET_INPUT_BYTES_IC_BS, 0, &sizes[1][i]);
        if (!fatal(drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_CPY_IC_BSF_BUFF, NULL))) any = true;
    }
    if (any) {
        WORD32 frame = sbr_mode == 0 ? 4096 : sbr_mode == 1 ? 2048 : sbr_mode == 3 ? 4096 : 1024, present = 1, out_channels = 0;
        IA_ERRORCODE e;
        (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_FRAME_SIZE, &frame);
        (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_INT_PRESENT, &present);
        e = drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_CPY_IN_BSF_BUFF, NULL);
        if (!fatal(e)) e = drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_PROCESS, NULL);
        if (e == (IA_ERRORCODE)IA_DRC_DEC_API_FATAL_MEM_ALLOC) return false;
        if (fatal(e)) {
            mg_warn("xaac: the stream's MPEG-D DRC configuration was not taken: its sound goes on without it");
            return true;
        }
        (void)drc(x, IA_API_CMD_GET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_NUM_CHANNELS, &out_channels);
        (void)drc(x, IA_API_CMD_GET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_MG_STREAM_USED, &x->drc_used);
        x->drc_present = true;
    }
    return true;
}

/* For the tests: the DRC decoder's memory for its stream as libxaac estimates the most, not fitted; and what is tried first. */
static bool g_drc_unfitted;
static UWORD32 g_drc_first;

void mg_xaac_test_drc_fit(bool on, u32 first)
{
    g_drc_unfitted = !on;
    g_drc_first = first;
}

/*
 * What the newest DRC decoder of the process was fitted to: a new decoder's first try. An app's xHE-AAC streams come from
 * one encoder with the same DRC configuration (Facebook made five decoders in its first minute on 0.1.0.942), and with it
 * the first try fits at once, and no block bigger than the fitted one is had. (Read and written by decoders of different
 * threads unguarded: any value is as good a first try as another, a short one is said so by libxaac and tried again.)
 */
static volatile UWORD32 g_drc_hint;

/*
 * The DRC decoder's memory fitted to its stream. libxaac reserves for the most a stream's DRC could need: 2 x 3.4 MB on
 * ARM, most of it interpolation buffers for three DRC sets of 15 gain elements (50.8 KB each) and an EQ set (0.96 MB),
 * of an 11.1 MB DRC decoder -- and a stereo xHE-AAC stream with one DRC set uses 66 KB of it. Tried first with what this
 * decoder's stream used before (a flush makes it again with the same configuration), else what the newest DRC decoder of
 * the process was fitted to (g_drc_hint), else DRC_FIRST; where that is too little, DRC_FIRST, then libxaac's estimate;
 * and where the stream used less than it was given, made again with what it used, which the same configuration uses
 * again to the byte (libxaac carves it in the same order, and checks each carving against the memory's end,
 * IMPD_MG_MEM_FITS, so that a miscount fails rather than writes past it). On ARM the DRC decoder of xhe.mgau
 * (core/tests/app/data/assets) went from 11,379 KB to 4,810 KB so, and its xHE-AAC decoder from 24,176 KB to 17,607 KB.
 *
 * And the DRC decoder's memory given back where the stream has no DRC of its own to apply (or its configuration was not
 * taken) -- decode calls the DRC decoder only where drc_present says so, and a configuration that finds DRC later (a new
 * header) makes the memory again here.
 */
static void config_drc(mg_xaac *x)
{
    UWORD32 tries[3], want = 0, api = 0;
    void *before = NULL;
    bool fits = false;
    int n = 0, k;
    /*
     * Each try on the DRC decoder's API object as it was before the first: INIT_PROCESS adds to fields of its own (the
     * delays of a parametric DRC and of an EQ), and a second try would start where the first left them. Without a copy of
     * it, one try with libxaac's estimate, as before the fitting.
     */
    if (!g_drc_unfitted && !fatal(ia_drc_dec_api(NULL, IA_API_CMD_GET_API_SIZE, 0, &api)) && (before = mg_try_alloc(api))) {
        memcpy(before, x->drc, api);
        if (x->drc_fit) tries[n++] = x->drc_fit;
        else if (g_drc_first) tries[n++] = g_drc_first; /* (the tests': short, it goes to the estimate) */
        else if (g_drc_hint) tries[n++] = g_drc_hint;
        if (!g_drc_first && (!n || tries[0] < DRC_FIRST)) tries[n++] = DRC_FIRST;
    }
    tries[n++] = 0; /* libxaac's estimate */
    for (k = 0; k < n && !fits; k++) {
        if (k) memcpy(x->drc, before, api);
        fits = config_drc_made(x, want = tries[k]);
    }
    if (!fits) {
        mg_warn("xaac: the stream's MPEG-D DRC needs more memory than libxaac's estimate: its sound goes on without it");
    } else if (x->drc_present && before) {
        g_drc_hint = x->drc_fit = x->drc_used ? x->drc_used : 4; /* (0 would ask for libxaac's estimate) */
        if (x->drc_fit != want) {
            memcpy(x->drc, before, api);
            if (!config_drc_made(x, x->drc_fit)) {
                mg_warn("xaac: the stream's MPEG-D DRC did not fit in what it used (%u bytes): made with libxaac's estimate", (unsigned)x->drc_fit);
                memcpy(x->drc, before, api);
                (void)config_drc_made(x, 0);
            }
        }
    }
    free(before);
    if (!x->drc_present) {
        free_list(&x->drc_mem);
        x->drc_in = x->drc_out = NULL;
    }
}

/* getXAACStreamInfo */
static bool stream_info(mg_xaac *x)
{
    WORD32 aot = 0;
    if (fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_SAMP_FREQ, &x->rate)) ||
        fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_NUM_CHANNELS, &x->channels)) ||
        fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_PCM_WDSZ, &x->wordsize)))
        return false;
    if (!fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_AOT, &aot)) && aot > 0) x->object_type = aot;
    return x->rate > 0 && x->channels > 0 && x->channels <= 8 && x->wordsize == 16;
}

/* configXAACDecoder: an AudioSpecificConfig (or, where that did not finish, the first access unit) through the decoder's start. */
static bool config(mg_xaac *x, const u8 *d, size_t n)
{
    UWORD32 bytes = (UWORD32)n, done = 0;
    WORD32 used = 0;
    if (!n || n > x->in_size) return false;
    memcpy(x->in, d, n);
    (void)dec(x, IA_API_CMD_SET_INPUT_BYTES, 0, &bytes);
    if (x->config_flush) {
        /* A configuration again, after the decoder has run: its own call for a new header. */
        x->initialized = false;
        if (fatal(dec(x, IA_API_CMD_INIT, IA_CMD_TYPE_GA_HDR, NULL))) return false;
    } else if (fatal(dec(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_PROCESS, NULL))) {
        return false;
    }
    if (fatal(dec(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_DONE_QUERY, &done))) return false;
    (void)dec(x, IA_API_CMD_GET_CURIDX_INPUT_BUF, 0, &used);
    if (done) {
        if (!stream_info(x)) return false;
        x->initialized = true;
        config_drc(x);
    }
    return true;
}

mg_xaac *mg_xaac_open(const u8 *asc, size_t n, const mg_xaac_drc *drc_settings)
{
    mg_xaac_drc d;
    mg_xaac *x;
    u32 aot = mg_xaac_object_type(asc, n);
    if (!mg_xaac_takes(aot)) {
        mg_warn("xaac: no decoder of libxaac's for audio object type %u", aot);
        return NULL;
    }
    x = (mg_xaac *)mg_try_alloc(sizeof(*x));
    if (!x) return NULL;
    x->object_type = (i32)aot;
    x->max_channels = stream_room(aot, asc, n);
    if (drc_settings) d = *drc_settings;
    else mg_xaac_drc_default(&d);
    x->settings = d;
    for (;;) {
        if (!init_decoder(x)) {
            mg_warn("xaac: libxaac's decoder could not be made");
            mg_xaac_close(x);
            return NULL;
        }
        init_drc_settings(x, &d);
        if (config(x, asc, n)) break;
        if (!x->max_channels) {
            mg_warn("xaac: libxaac's decoder did not take the AudioSpecificConfig (%u bytes, audio object type %u)", (unsigned)n, aot);
            mg_xaac_close(x);
            return NULL;
        }
        /* (Room for 2 where the stream had more: made again with the default's, in what it had of memory.) */
        mg_warn("xaac: the AudioSpecificConfig was not taken with room for 2 channels: the decoder made again with room for 6");
        x->max_channels = 0;
        x->room_settled = true;
        unmake(x);
    }
    x->asc = (u8 *)mg_try_alloc(n);
    if (x->asc) {
        memcpy(x->asc, asc, n);
        x->asc_size = n;
    }
    free_list(&x->spare);
    if (narrow(x, NULL, 0) && x->dead) {
        mg_xaac_close(x);
        return NULL;
    }
    mg_info("xaac: libxaac's decoder for audio object type %u%s, %d Hz, %d channels%s; its memory %u KB (room for %d channels), the DRC decoder's %u KB",
            aot, aot == 42 ? " (xHE-AAC)" : "", x->rate, x->channels, x->drc_present ? ", with the stream's MPEG-D DRC" : "", blocks_kb(&x->mem),
            x->max_channels ? (int)x->max_channels : 6, blocks_kb(&x->drc_mem));
    return x;
}

/* The frame at `pcm` (bytes of the decoder's 16-bit PCM, its channels) made what decode hands back: two channels at most. */
static const i16 *take(mg_xaac *x, const u8 *pcm, u32 bytes, i32 *frames)
{
    i32 ch = x->channels > 0 ? x->channels : 1, out_ch = ch > 2 ? 2 : ch, n = (i32)(bytes / 2 / (u32)ch), i;
    size_t need = (size_t)n * (size_t)out_ch;
    if (n <= 0) return NULL;
    if (need > x->pcm_cap) {
        i16 *p = (i16 *)mg_try_alloc(need * sizeof(i16));
        if (!p) return NULL;
        free(x->pcm);
        x->pcm = p;
        x->pcm_cap = need;
    }
    if (ch == out_ch) memcpy(x->pcm, pcm, need * sizeof(i16));
    else
        for (i = 0; i < n; i++) memcpy(x->pcm + (size_t)i * 2, pcm + (size_t)i * (size_t)ch * 2, 2 * sizeof(i16));
    x->last_frames = n;
    *frames = n;
    return x->pcm;
}

/* Silence of one frame, for a unit that could not be decoded. */
static const i16 *silence(mg_xaac *x, i32 *frames)
{
    i32 n = x->last_frames > 0 ? x->last_frames : 1024, out_ch = x->channels > 2 ? 2 : x->channels > 0 ? x->channels : 2;
    size_t need = (size_t)n * (size_t)out_ch;
    if (need > x->pcm_cap) {
        i16 *p = (i16 *)mg_try_alloc(need * sizeof(i16));
        if (!p) return NULL;
        free(x->pcm);
        x->pcm = p;
        x->pcm_cap = need;
    }
    memset(x->pcm, 0, need * sizeof(i16));
    *frames = n;
    return x->pcm;
}

const i16 *mg_xaac_decode(mg_xaac *x, const u8 *unit, size_t n, i32 *frames)
{
    UWORD32 bytes = (UWORD32)n, done = 0;
    WORD32 used = 0, prerolls = 0, out_bytes = 0, k;
    u32 offset = 0, last = 0, last_bytes = 0;
    IA_ERRORCODE e;
    *frames = 0;
    if (!x || !unit || !n || x->dead) return NULL;
    x->units++;
    if (n > x->in_size) {
        if (!x->failed++) mg_warn("xaac: an access unit of %u bytes is more than the decoder's input (%u bytes)", (unsigned)n, (unsigned)x->in_size);
        return x->initialized ? silence(x, frames) : NULL;
    }
    /* The decoder expects its first frame through its start when the configuration did not finish it (C2SoftXaacDec). */
    if (!x->initialized) {
        bool ok = config(x, unit, n);
        /* (With room for 2 channels, a start not taken is tried again with the default's: the stream may have more.) */
        if (!ok && x->max_channels && x->asc && widen(x, "an access unit was not taken as the stream's start")) ok = x->initialized || config(x, unit, n);
        if (!ok || !x->initialized) {
            if (!x->failed++) mg_warn("xaac: the decoder has not started after %lld access units", (long long)x->units);
            return NULL;
        }
        if (narrow(x, unit, n) && (x->dead || !x->initialized)) return NULL;
    }
    x->config_flush = true;
    memcpy(x->in, unit, n);
    (void)dec(x, IA_API_CMD_SET_INPUT_BYTES, 0, &bytes);
    e = dec(x, IA_API_CMD_EXECUTE, IA_CMD_TYPE_DO_EXECUTE, NULL);
    /* A unit of more channels than the decoder has room for: refused by libxaac before it used memory for them (stream_room). */
    if (x->max_channels && (e == IA_XHEAAC_DEC_INIT_FATAL_STREAM_CHAN_GT_MAX || e == IA_XHEAAC_DEC_CONFIG_NONFATAL_INVALID_MAX_CHANNEL)) {
        if (!widen(x, "an access unit had more channels")) return NULL;
        return silence(x, frames);
    }
    (void)dec(x, IA_API_CMD_EXECUTE, IA_CMD_TYPE_DONE_QUERY, &done);
    (void)dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_GET_NUM_PRE_ROLL_FRAMES, &prerolls);
    /*
     * USAC's pre-roll: a unit may carry the units before it (AudioPreRoll), whose frames the decoder gives first, one after
     * the other in its output. They only prime the decoder: the unit's own frame, the last, is the one handed back.
     */
    k = 0;
    do {
        if (!done && x->drc_present) {
            void *payload = NULL;
            WORD32 size = 0, fmt = 1, gain_stream = 1;
            (void)dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_GAIN_PAYLOAD_LEN, &size);
            (void)dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_ENHAACPLUS_DEC_CONFIG_GAIN_PAYLOAD_BUF, &payload);
            if (size > 0 && size <= DRC_BUF && payload) {
                (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_PARAM_BITS_FORMAT, &fmt);
                memcpy(x->drc_in, payload, (size_t)size);
                (void)drc(x, IA_API_CMD_SET_INPUT_BYTES_BS, 0, &size);
                (void)drc(x, IA_API_CMD_SET_CONFIG_PARAM, IA_DRC_DEC_CONFIG_GAIN_STREAM_FLAG, &gain_stream);
                (void)drc(x, IA_API_CMD_INIT, IA_CMD_TYPE_INIT_CPY_BSF_BUFF, NULL);
            }
        }
        (void)dec(x, IA_API_CMD_GET_CURIDX_INPUT_BUF, 0, &used);
        out_bytes = 0;
        (void)dec(x, IA_API_CMD_GET_OUTPUT_BYTES, 0, &out_bytes);
        if (out_bytes < 0 || offset + (u32)out_bytes > x->out_size) break;
        if (x->drc_present && out_bytes > 0 && out_bytes <= DRC_BUF) {
            memcpy(x->drc_in, x->out + offset, (size_t)out_bytes);
            (void)drc(x, IA_API_CMD_SET_INPUT_BYTES, 0, &out_bytes);
            if (!fatal(drc(x, IA_API_CMD_EXECUTE, IA_CMD_TYPE_DO_EXECUTE, NULL))) memcpy(x->out + offset, x->drc_out, (size_t)out_bytes);
        }
        last = offset;
        last_bytes = (u32)out_bytes;
        offset += (u32)out_bytes;
    } while (++k < prerolls);
    if (e != IA_NO_ERROR || !last_bytes) {
        if (!x->failed++) mg_warn("xaac: access unit %lld of %u bytes not decoded (0x%x): a frame of silence instead", (long long)x->units, (unsigned)n, (unsigned)e);
        if (!last_bytes || fatal(e)) return silence(x, frames);
    }
    return take(x, x->out + last, last_bytes, frames);
}

i32 mg_xaac_rate(const mg_xaac *x) { return x ? x->rate : 0; }

bool mg_xaac_dead(const mg_xaac *x) { return x && x->dead; }

i32 mg_xaac_channels(const mg_xaac *x) { return !x ? 0 : x->channels > 2 ? 2 : x->channels; }

/*
 * The decoder's memory of the stream dropped, its configuration kept: libxaac's decoder made again, in the memory of the
 * one before (xalloc), and started with the same AudioSpecificConfig and settings. Not Android's configflushDecode
 * (IA_CMD_TYPE_FLUSH_MEM twice): after that every access unit failed (0x80000000), and a video that looped or was sought
 * in went on in silence -- Facebook's, whose player flushes at each loop (0.1.0.874: 234 of 558 units).
 */
/* The decoder unmade, its memory kept for the one made next (xalloc). */
static void unmake(mg_xaac *x)
{
    keep_blocks(x, &x->drc_mem);
    keep_blocks(x, &x->mem);
    x->dec = x->drc = NULL;
    x->in = x->out = x->drc_in = x->drc_out = NULL;
    x->in_size = x->out_size = 0;
    x->initialized = x->config_flush = x->drc_present = x->made = false;
}

/* The decoder made again and started with its AudioSpecificConfig and settings. False: it could not be, and is dead. */
static bool make_again(mg_xaac *x)
{
    unmake(x);
    if (!init_decoder(x)) {
        /*
         * Dead, and nothing of libxaac's kept: init_decoder can stop with an API object made and its tables not (the
         * memory short), and made was still the last decoder's -- the close then told that half-made object the end of its
         * input and libxaac wrote through null (Facebook on 0.1.0.940, "could not be made again at a flush" first, then a
         * fault in mg_xaac_close). Decode gives nothing from now on and the codec says so to the app (mg_xaac_dead,
         * drivers/mg_java_media.c), as Android's MediaCodec goes to its error state.
         */
        free_list(&x->drc_mem);
        free_list(&x->mem);
        free_list(&x->spare);
        x->dec = x->drc = NULL;
        x->in = x->out = NULL;
        x->in_size = x->out_size = 0;
        x->made = false;
        x->dead = true;
        mg_warn("xaac: libxaac's decoder could not be made again: the codec has failed (its app is told)");
        return false;
    }
    init_drc_settings(x, &x->settings);
    if (!config(x, x->asc, x->asc_size)) mg_warn("xaac: libxaac's decoder did not take the AudioSpecificConfig again");
    free_list(&x->spare);
    return true;
}

/* With room for 2 channels where the stream has more (stream_room): made again with libxaac's default room. False: dead. */
static bool widen(mg_xaac *x, const char *why)
{
    mg_warn("xaac: %s with room for 2 channels: the decoder made again with room for 6", why);
    x->max_channels = 0;
    x->room_settled = true;
    return make_again(x);
}

/*
 * With room for 6 channels (and so asked to mix down to stereo, init_decoder) where the stream, started, turns out mono --
 * libxaac's CHANNEL_MODE 0, one SCE --, as one whose channelConfiguration is 0 and whose PCE is in its frames, not in its
 * AudioSpecificConfig (stream_room), as an app's ADTS stream gives it: made again with room for 2, so not asked to mix
 * down (asked, libxaac gives a mono stream as stereo of half its frames), and started again with `unit` (none where the
 * AudioSpecificConfig started it). Its first frame is lost so, once. A stereo one is left as it is: mixing down does
 * nothing to it. Once a decoder, never after a widen; in the memory it had (make_again). True where it was made again:
 * then dead, or not started where `unit` did not start it.
 */
static bool narrow(mg_xaac *x, const u8 *unit, size_t n)
{
    WORD32 mode = -1;
    if (x->max_channels || x->room_settled || !x->initialized || !x->asc || x->object_type == 42) return false;
    if (fatal(dec(x, IA_API_CMD_GET_CONFIG_PARAM, IA_XHEAAC_DEC_CONFIG_PARAM_CHANNEL_MODE, &mode)) || mode != 0) return false;
    mg_info("xaac: the stream is mono: the decoder made again with room for 2 channels, not mixing down");
    x->max_channels = 2;
    x->room_settled = true;
    if (!make_again(x)) return true;
    if (!x->initialized && unit) (void)config(x, unit, n);
    return true;
}

void mg_xaac_flush(mg_xaac *x)
{
    if (!x || !x->asc || x->dead) return;
    (void)make_again(x);
}

u32 mg_xaac_memory_kb(const mg_xaac *x) { return x ? blocks_kb(&x->mem) + blocks_kb(&x->drc_mem) : 0; }

u32 mg_xaac_drc_memory_kb(const mg_xaac *x) { return x ? blocks_kb(&x->drc_mem) : 0; }

bool mg_xaac_test_widen(mg_xaac *x) { return x && x->asc && !x->dead && x->max_channels && widen(x, "the test asked"); }

void mg_xaac_close(mg_xaac *x)
{
    if (!x) return;
    /*
     * The end of its input told only to a decoder that was made whole: one whose memory could not all be had (a 32-bit
     * process short of addresses) has an API object without its tables, and libxaac wrote through null there -- Instagram
     * ended at its next video so, the decoder said "could not be made" first (0.1.0.880 and 885).
     */
    if (x->dec && x->made && !x->dead) (void)dec(x, IA_API_CMD_INPUT_OVER, 0, NULL);
    if (x->units) mg_info("xaac: a decoder closed after %lld access units, %lld not decoded", (long long)x->units, (long long)x->failed);
    free_list(&x->drc_mem);
    free_list(&x->mem);
    free_list(&x->spare);
    free(x->pcm);
    free(x->asc);
    free(x);
}
