/*
 * A Java app's MediaCodec (megler_codec_host, megler.h) over what iOS 6 has.
 *
 * The core hands over one sample at a time, already in one form (core/src/drivers/mg_java_media.c): H.264 access
 * units in Annex-B with the parameter sets in front of the first, raw AAC access units with the AudioSpecificConfig
 * given at open, whole MP3 frames. Each push is decoded at once, on the caller's thread, and what comes out waits here
 * until the core pulls it:
 *
 * - Pictures (H.264). VideoToolbox is public from iOS 8; on iOS 6 and 7 the same functions are in a private framework
 *   of the same name, which XBMC used on jailbroken devices. So it is opened with dlopen, the public path first, and
 *   nothing of it is linked: a device without it lists no picture decoder and still has sound. A session takes AVCC
 *   (each NAL unit after its length, not a start code) and a format description that holds the parameter sets, made by
 *   CoreMedia's CMVideoFormatDescriptionCreate with an avcC atom, which iOS 4 has (iOS 7's
 *   CMVideoFormatDescriptionCreateFromH264ParameterSets is taken instead where dlsym finds it). Parameter sets are kept
 *   by their ids; when one changes, the session and the description are made again. VideoToolbox gives pictures in
 *   decode order, in the call or on a thread of its own: `reorder` says so and the core sorts them by time. Each one is
 *   copied out of VideoToolbox's buffer, NV12 (RGBA should the decoder give only BGRA), so that the app holding
 *   pictures never holds the decoder's pool, as CodecHost.cpp does on the phone with a decoder's own buffers.
 * - Sound (AAC, MP3). An AudioConverter to 16-bit PCM; for AAC its magic cookie is an ES descriptor made around the
 *   AudioSpecificConfig, as an MP4's esds holds it. Apple's software decoder is chosen where it is listed: the hardware
 *   one is the device's only one and the system's own player may have it. The converter pulls its packets through a
 *   callback, which gives it the packets of one push and then says "no more for now" (a status of ours): it hands
 *   back what it has decoded and keeps its state for the next push. More than two channels are mixed down here by the
 *   layout the converter says they are in.
 *
 * H.265 is not listed: no iOS that runs on 32-bit ARM decodes it (VideoToolbox's came with iOS 11).
 */
#import "MGCodec.h"

#import <AudioToolbox/AudioToolbox.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <dlfcn.h>
#include <pthread.h>

#import "MGCore.h"

#define MAX_SPS 4
#define MAX_PPS 16
#define MAX_TIMES 64
#define MAX_CHANNELS 8
#define PCM_FRAMES 4096                 /* asked of the converter at a time: two packets of HE-AAC, three of MP3 */
#define NO_MORE_INPUT ((OSStatus)0x6D676E6D) /* 'mgnm': the feed's "nothing more until the next push" */
#define VT_FRAME_DROPPED 2u             /* kVTDecodeInfo_FrameDropped */
#define VT_INVALID_SESSION (-12903)     /* kVTInvalidSessionErr: iOS ends a decoder's session while the app is away */
#define VT_MALFUNCTION (-12911)         /* kVTVideoDecoderMalfunctionErr */

static const char *kind_name(int kind)
{
    return kind == MEGLER_CODEC_H264 ? "H.264" : kind == MEGLER_CODEC_H265 ? "H.265" : kind == MEGLER_CODEC_AAC ? "AAC" : kind == MEGLER_CODEC_MP3 ? "MP3" : "?";
}

/* ------------------------------------------------------------ VideoToolbox */

/* VideoToolbox's types, declared here: its header is iOS 8's, and on iOS 6 the private framework has the same calls. The
   second argument of the output callback is the public API's sourceFrameRefCon and the private one's frameInfo
   dictionary; NULL is passed for both, and a picture's time is taken from its own timestamp. */
typedef struct OpaqueVTDecompressionSession *vt_session;
typedef void (*vt_output_fn)(void *user, void *frame, OSStatus status, uint32_t flags, CVImageBufferRef image, CMTime pts, CMTime duration);
typedef struct vt_output {
    vt_output_fn callback;
    void *user;
} vt_output;

static struct {
    const char *where;                 /* which framework: "public" or "private" */
    OSStatus (*create)(CFAllocatorRef, CMVideoFormatDescriptionRef, CFDictionaryRef, CFDictionaryRef, const vt_output *, vt_session *);
    OSStatus (*decode)(vt_session, CMSampleBufferRef, uint32_t, void *, uint32_t *);
    OSStatus (*wait)(vt_session);
    OSStatus (*finish)(vt_session);    /* may be missing: nothing is held back without temporal processing anyway */
    void (*invalidate)(vt_session);
    /* CoreMedia's, iOS 7 */
    OSStatus (*from_h264)(CFAllocatorRef, size_t, const uint8_t *const *, const size_t *, int, CMFormatDescriptionRef *);
} g_vt;
static pthread_once_t g_vt_once = PTHREAD_ONCE_INIT;

static void vt_load(void)
{
    static const char *const paths[2] = { "/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox",
                                          "/System/Library/PrivateFrameworks/VideoToolbox.framework/VideoToolbox" };
    void *lib = NULL;
    int i;
    g_vt.from_h264 = (__typeof__(g_vt.from_h264))dlsym(RTLD_DEFAULT, "CMVideoFormatDescriptionCreateFromH264ParameterSets");
    for (i = 0; i < 2 && !lib; i++) {
        lib = dlopen(paths[i], RTLD_NOW | RTLD_LOCAL);
        if (lib) g_vt.where = i ? "private" : "public";
    }
    if (!lib) {
        MGLog(@"codec: no VideoToolbox (%s): no picture decoders", dlerror());
        return;
    }
    g_vt.create = (__typeof__(g_vt.create))dlsym(lib, "VTDecompressionSessionCreate");
    g_vt.decode = (__typeof__(g_vt.decode))dlsym(lib, "VTDecompressionSessionDecodeFrame");
    g_vt.wait = (__typeof__(g_vt.wait))dlsym(lib, "VTDecompressionSessionWaitForAsynchronousFrames");
    g_vt.finish = (__typeof__(g_vt.finish))dlsym(lib, "VTDecompressionSessionFinishDelayedFrames");
    g_vt.invalidate = (__typeof__(g_vt.invalidate))dlsym(lib, "VTDecompressionSessionInvalidate");
    if (!g_vt.create || !g_vt.decode || !g_vt.wait || !g_vt.invalidate) {
        MGLog(@"codec: VideoToolbox (the %s framework) lacks a decompression session's calls: no picture decoders", g_vt.where);
        g_vt.create = NULL;
        return;
    }
    MGLog(@"codec: VideoToolbox from the %s framework%s", g_vt.where,
          g_vt.from_h264 ? "" : "; format descriptions made from an avcC atom");
}

static bool vt_ready(void)
{
    pthread_once(&g_vt_once, vt_load);
    return g_vt.create != NULL;
}

/* ------------------------------------------------------------- decoders */

typedef struct paramset {
    int id;
    uint8_t *d;                        /* the NAL unit with its header, no start code */
    size_t n;
} paramset;

/* A picture handed to the core: this header, then its pixels, in one block. */
typedef struct mgpicture {
    megler_codec_picture info;
    struct mgpicture *next;
} mgpicture;
#define PICTURE_HEADER ((sizeof(mgpicture) + 63) & ~(size_t)63)

typedef struct mgblock {
    struct mgblock *next;
    int frames, rate, channels;
    int64_t time_us;
    int16_t samples[];
} mgblock;

typedef struct mgcodec {
    int kind;
    pthread_mutex_t lock;              /* what waits to be pulled, and the times of the samples VideoToolbox has */
    volatile int failures;
    unsigned long long pushed, pictures, blocks;

    /* H.264: the parameter sets by id (the latest last), the description made of them and the session. */
    paramset sps[MAX_SPS], pps[MAX_PPS];
    int nsps, npps;
    bool changed;                      /* a parameter set came that the description does not have */
    int hint_width, hint_height;       /* what the app said */
    CMVideoFormatDescriptionRef desc;
    vt_session session;
    /* What the latest SPS says; read by the output callback, written only while there is no session. */
    int coded_width, coded_height, crop_x, crop_y, visible_width, visible_height, matrix;
    bool full_range;
    int64_t times[MAX_TIMES];          /* of the samples in VideoToolbox, in decode order */
    int ntimes;
    mgpicture *ready, **ready_tail;

    /* Sound. */
    AudioConverterRef conv;
    int rate, decoded, channels;       /* the PCM's rate; the channels it is decoded to; those handed out (1 or 2) */
    int in_channels, packet_frames;
    float left[MAX_CHANNELS], right[MAX_CHANNELS]; /* the mix down to two, when decoded > 2 */
    uint8_t *in;                       /* this push's packets, ours: the converter may read them after the push */
    size_t in_cap;
    AudioStreamPacketDescription *packets, *given;
    int npackets, next_packet, packets_cap;
    bool ending;                       /* drain: the feed says the stream has ended */
    int64_t push_us, end_us;           /* the push's time; the time at the end of the last packet fed */
    int64_t fed_frames, out_frames;    /* since open or the last flush or drain: what went in and what came out */
    int16_t *pcm;
    mgblock *sound, **sound_tail, *handed;
} mgcodec;

#define FAIL(c, fmt, ...)                                                                                                          \
    do {                                                                                                                           \
        if (__sync_add_and_fetch(&(c)->failures, 1) <= 3) MGLog(@"codec: %s: " fmt, kind_name((c)->kind), ##__VA_ARGS__);         \
    } while (0)

static void codec_free(mgcodec *c);

static mgcodec *codec_new(int kind)
{
    mgcodec *c = (mgcodec *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->kind = kind;
    pthread_mutex_init(&c->lock, NULL);
    c->ready_tail = &c->ready;
    c->sound_tail = &c->sound;
    return c;
}

/* ------------------------------------------------------- H.264's syntax */

typedef struct bitreader {
    const uint8_t *d;
    size_t n, at;
    bool over;                         /* read past the end */
} bitreader;

static uint32_t get_bits(bitreader *b, int count)
{
    uint32_t v = 0;
    while (count-- > 0) {
        uint32_t bit = 0;
        if (b->at / 8 < b->n) bit = (b->d[b->at / 8] >> (7 - b->at % 8)) & 1;
        else b->over = true;
        v = v << 1 | bit;
        b->at++;
    }
    return v;
}

static uint32_t get_ue(bitreader *b)
{
    int zeros = 0;
    while (!get_bits(b, 1)) {
        if (b->over || ++zeros > 30) {
            b->over = true;
            return 0;
        }
    }
    return zeros ? (1u << zeros) - 1 + get_bits(b, zeros) : 0;
}

static int32_t get_se(bitreader *b)
{
    uint32_t k = get_ue(b);
    return (k & 1) ? (int32_t)((k + 1) / 2) : -(int32_t)(k / 2);
}

/* A NAL unit's payload without the emulation prevention bytes (00 00 03 -> 00 00), as much as fits. */
static size_t unescape(const uint8_t *d, size_t n, uint8_t *out, size_t cap)
{
    size_t i, m = 0;
    int zeros = 0;
    for (i = 0; i < n && m < cap; i++) {
        if (zeros >= 2 && d[i] == 3) {
            zeros = 0;
            continue;
        }
        out[m++] = d[i];
        zeros = d[i] ? 0 : zeros + 1;
    }
    return m;
}

typedef struct spsinfo {
    int id;
    int width, height;                 /* coded, in pixels */
    int crop_x, crop_y, visible_width, visible_height;
    int matrix;                        /* MEGLER_CODEC_BT601, MEGLER_CODEC_BT709 or 0 */
    bool full_range;
} spsinfo;

static void skip_scaling_list(bitreader *b, int size)
{
    int last = 8, next = 8, j;
    for (j = 0; j < size && !b->over; j++) {
        if (next) next = (last + get_se(b) + 256) % 256;
        if (next) last = next;
    }
}

/* What an SPS says of the picture's size, its visible part and its colour (H.264 7.3.2.1.1, E.1.1). */
static bool sps_parse(const uint8_t *nal, size_t n, spsinfo *s)
{
    uint8_t buf[512];
    bitreader b;
    uint32_t profile, chroma = 1, poc, wmbs, hmaps, frame_mbs_only;
    memset(s, 0, sizeof(*s));
    if (n < 4) return false;
    b.d = buf;
    b.n = unescape(nal + 1, n - 1, buf, sizeof(buf));
    b.at = 0;
    b.over = false;
    profile = get_bits(&b, 8);
    get_bits(&b, 16);                  /* constraint flags, level */
    s->id = (int)get_ue(&b);
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 || profile == 86 ||
        profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134 || profile == 135) {
        chroma = get_ue(&b);
        if (chroma == 3) get_bits(&b, 1);
        get_ue(&b);                    /* bit depths */
        get_ue(&b);
        get_bits(&b, 1);
        if (get_bits(&b, 1)) {
            int i;
            for (i = 0; i < (chroma != 3 ? 8 : 12); i++)
                if (get_bits(&b, 1)) skip_scaling_list(&b, i < 6 ? 16 : 64);
        }
    }
    get_ue(&b);                        /* log2_max_frame_num_minus4 */
    poc = get_ue(&b);
    if (poc == 0) {
        get_ue(&b);
    } else if (poc == 1) {
        uint32_t cycle, i;
        get_bits(&b, 1);
        get_se(&b);
        get_se(&b);
        cycle = get_ue(&b);
        for (i = 0; i < cycle && i < 256 && !b.over; i++) get_se(&b);
    }
    get_ue(&b);                        /* max_num_ref_frames */
    get_bits(&b, 1);
    wmbs = get_ue(&b) + 1;
    hmaps = get_ue(&b) + 1;
    frame_mbs_only = get_bits(&b, 1);
    if (!frame_mbs_only) get_bits(&b, 1);
    get_bits(&b, 1);                   /* direct_8x8_inference_flag */
    if (b.over || wmbs > 1024 || hmaps > 1024) return false;
    s->width = (int)wmbs * 16;
    s->height = (int)hmaps * 16 * (2 - (int)frame_mbs_only);
    s->visible_width = s->width;
    s->visible_height = s->height;
    if (get_bits(&b, 1)) {
        /* Cropping, in units of the chroma's samples (of fields' pairs of rows when coded as fields). */
        uint32_t l = get_ue(&b), r = get_ue(&b), t = get_ue(&b), bo = get_ue(&b);
        int ux = chroma == 1 || chroma == 2 ? 2 : 1, uy = (chroma == 1 ? 2 : 1) * (2 - (int)frame_mbs_only);
        int w = s->width - (int)(l + r) * ux, h = s->height - (int)(t + bo) * uy;
        if (b.over) return false;
        if (w > 0 && h > 0 && l < 4096 && t < 4096) {
            s->crop_x = (int)l * ux;
            s->crop_y = (int)t * uy;
            s->visible_width = w;
            s->visible_height = h;
        }
    }
    if (b.over) return false;
    /* The colour, from the VUI, when the stream says it: what is read past the end is let go, the size is not. */
    if (get_bits(&b, 1)) {
        bool full = false;
        uint32_t mc = 2;
        if (get_bits(&b, 1) && get_bits(&b, 8) == 255) get_bits(&b, 32); /* aspect_ratio_info: an extended SAR */
        if (get_bits(&b, 1)) get_bits(&b, 1);                             /* overscan */
        if (get_bits(&b, 1)) {
            get_bits(&b, 3);                                              /* video_format */
            full = get_bits(&b, 1) != 0;
            if (get_bits(&b, 1)) {
                get_bits(&b, 16);                                         /* primaries, transfer */
                mc = get_bits(&b, 8);
            }
        }
        if (!b.over) {
            s->full_range = full;
            s->matrix = mc == 1 ? MEGLER_CODEC_BT709 : mc == 4 || mc == 5 || mc == 6 ? MEGLER_CODEC_BT601 : 0;
        }
    }
    return true;
}

static int pps_id(const uint8_t *nal, size_t n)
{
    uint8_t buf[8];
    bitreader b;
    uint32_t id;
    if (n < 2) return -1;
    b.d = buf;
    b.n = unescape(nal + 1, n - 1, buf, sizeof(buf));
    b.at = 0;
    b.over = false;
    id = get_ue(&b);
    return b.over || id > 255 ? -1 : (int)id;
}

/*
 * The next NAL unit of Annex-B data after `*at`: its offset, its length in *len, and *at moved past it; `n` when there is
 * none. The zeros before a start code (the first of a four-byte one, trailing_zero_8bits) are left out.
 */
static size_t next_nal(const uint8_t *d, size_t n, size_t *at, size_t *len)
{
    size_t i = *at, start, end;
    while (i + 3 <= n && !(!d[i] && !d[i + 1] && d[i + 2] == 1)) i++;
    if (i + 3 > n) {
        *at = n;
        return n;
    }
    start = i + 3;
    for (i = start; i + 3 <= n && !(!d[i] && !d[i + 1] && d[i + 2] == 1); i++) {}
    end = i + 3 <= n ? i : n;
    *at = end;
    while (end > start && !d[end - 1]) end--;
    *len = end - start;
    return start;
}

/* A parameter set kept by its id, the latest last; `changed` when it is new or not as it was. */
static void param_keep(mgcodec *c, paramset *table, int *count, int max, int id, const uint8_t *d, size_t n)
{
    int i;
    uint8_t *copy;
    if (id < 0 || n > 65535) return;
    for (i = 0; i < *count && table[i].id != id; i++) {}
    if (i < *count) {
        if (table[i].n == n && !memcmp(table[i].d, d, n)) return;
    } else if (*count == max) {
        i = 0;                         /* the oldest makes room */
    }
    if (!(copy = (uint8_t *)malloc(n))) return;
    if (i < *count) {
        free(table[i].d);
        memmove(table + i, table + i + 1, (size_t)(*count - i - 1) * sizeof(*table));
        (*count)--;
    }
    memcpy(copy, d, n);
    table[*count].id = id;
    table[*count].d = copy;
    table[*count].n = n;
    (*count)++;
    c->changed = true;
}

/*
 * The parameter sets among the NAL units of `d` kept; the bytes the units to decode take as AVCC, and how many there
 * are of them (*units) and of all (*nals).
 */
static size_t video_scan(mgcodec *c, const uint8_t *d, size_t n, size_t *units, size_t *nals)
{
    size_t at = 0, len = 0, s, bytes = 0;
    *units = *nals = 0;
    while ((s = next_nal(d, n, &at, &len)) < n) {
        int type;
        if (!len) continue;
        (*nals)++;
        type = d[s] & 0x1f;
        if (type == 7) {
            spsinfo info;
            sps_parse(d + s, len, &info);
            param_keep(c, c->sps, &c->nsps, MAX_SPS, info.id, d + s, len);
        } else if (type == 8) {
            param_keep(c, c->pps, &c->npps, MAX_PPS, pps_id(d + s, len), d + s, len);
        } else if (type >= 1 && type <= 6) {
            /* Slices and SEI. Parameter sets, delimiters and the rest stay out of the sample: they are the
               description's, and some of iOS's decoders refuse a sample that has them. */
            bytes += 4 + len;
            (*units)++;
        }
    }
    return bytes;
}

static void video_fill(const uint8_t *d, size_t n, uint8_t *out)
{
    size_t at = 0, len = 0, s;
    while ((s = next_nal(d, n, &at, &len)) < n) {
        int type;
        if (!len) continue;
        type = d[s] & 0x1f;
        if (type < 1 || type > 6) continue;
        out[0] = (uint8_t)(len >> 24);
        out[1] = (uint8_t)(len >> 16);
        out[2] = (uint8_t)(len >> 8);
        out[3] = (uint8_t)len;
        memcpy(out + 4, d + s, len);
        out += 4 + len;
    }
}

/* ------------------------------------------------------------- pictures */

/* An avcC record (ISO 14496-15 5.2.4.1) of the parameter sets kept, four-byte lengths, as a description's atom. */
static OSStatus desc_from_avcc(mgcodec *c, int width, int height, CMVideoFormatDescriptionRef *out)
{
    const paramset *first = &c->sps[c->nsps - 1];
    size_t size = 7, i;
    uint8_t *a, *p;
    CFDataRef data;
    CFDictionaryRef atoms, ext;
    const void *akeys[1], *avalues[1], *ekeys[1], *evalues[1];
    OSStatus st;
    for (i = 0; i < (size_t)c->nsps; i++) size += 2 + c->sps[i].n;
    for (i = 0; i < (size_t)c->npps; i++) size += 2 + c->pps[i].n;
    if (!(a = p = (uint8_t *)malloc(size))) return -1;
    *p++ = 1;
    *p++ = first->n > 1 ? first->d[1] : 0; /* profile, its compatibility, level: the SPS's */
    *p++ = first->n > 2 ? first->d[2] : 0;
    *p++ = first->n > 3 ? first->d[3] : 0;
    *p++ = 0xFF;                       /* lengths of four bytes */
    *p++ = (uint8_t)(0xE0 | c->nsps);
    for (i = 0; i < (size_t)c->nsps; i++) {
        *p++ = (uint8_t)(c->sps[i].n >> 8);
        *p++ = (uint8_t)c->sps[i].n;
        memcpy(p, c->sps[i].d, c->sps[i].n);
        p += c->sps[i].n;
    }
    *p++ = (uint8_t)c->npps;
    for (i = 0; i < (size_t)c->npps; i++) {
        *p++ = (uint8_t)(c->pps[i].n >> 8);
        *p++ = (uint8_t)c->pps[i].n;
        memcpy(p, c->pps[i].d, c->pps[i].n);
        p += c->pps[i].n;
    }
    data = CFDataCreate(NULL, a, (CFIndex)size);
    free(a);
    akeys[0] = CFSTR("avcC");
    avalues[0] = data;
    atoms = CFDictionaryCreate(NULL, akeys, avalues, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    ekeys[0] = kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms;
    evalues[0] = atoms;
    ext = CFDictionaryCreate(NULL, ekeys, evalues, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    st = CMVideoFormatDescriptionCreate(NULL, kCMVideoCodecType_H264, width, height, ext, out);
    CFRelease(ext);
    CFRelease(atoms);
    CFRelease(data);
    return st;
}

/* The format description of the parameter sets kept, and what the latest SPS says. Only while there is no session. */
static bool desc_make(mgcodec *c)
{
    CMVideoFormatDescriptionRef desc = NULL;
    OSStatus st = -1;
    spsinfo s;
    int w, h;
    if (!c->nsps || !c->npps) return false;
    if (!sps_parse(c->sps[c->nsps - 1].d, c->sps[c->nsps - 1].n, &s)) {
        memset(&s, 0, sizeof(s));
        FAIL(c, "the SPS (%u bytes) could not be read: the picture's size is the decoder's", (unsigned)c->sps[c->nsps - 1].n);
    }
    c->coded_width = s.width;
    c->coded_height = s.height;
    c->crop_x = s.crop_x;
    c->crop_y = s.crop_y;
    c->visible_width = s.visible_width;
    c->visible_height = s.visible_height;
    c->matrix = s.matrix;
    c->full_range = s.full_range;
    w = s.visible_width > 0 ? s.visible_width : c->hint_width;
    h = s.visible_height > 0 ? s.visible_height : c->hint_height;
    if (g_vt.from_h264) {
        const uint8_t *sets[MAX_SPS + MAX_PPS];
        size_t sizes[MAX_SPS + MAX_PPS], k = 0;
        int i;
        for (i = 0; i < c->nsps; i++, k++) {
            sets[k] = c->sps[i].d;
            sizes[k] = c->sps[i].n;
        }
        for (i = 0; i < c->npps; i++, k++) {
            sets[k] = c->pps[i].d;
            sizes[k] = c->pps[i].n;
        }
        st = g_vt.from_h264(NULL, k, sets, sizes, 4, &desc);
        if (st != noErr) desc = NULL;
    }
    if (!desc) st = desc_from_avcc(c, w, h, &desc);
    if (st != noErr || !desc) {
        FAIL(c, "no format description of its parameter sets (OSStatus %d)", (int)st);
        return false;
    }
    if (c->desc) CFRelease(c->desc);
    c->desc = desc;
    c->changed = false;
    return true;
}

static int64_t us_of(CMTime t, bool *valid)
{
    *valid = (t.flags & kCMTimeFlags_Valid) && t.timescale > 0;
    if (!*valid) return 0;
    if (t.timescale == 1000000) return t.value;
    return t.value / t.timescale * 1000000 + t.value % t.timescale * 1000000 / t.timescale;
}

static void times_put(mgcodec *c, int64_t t)
{
    pthread_mutex_lock(&c->lock);
    if (c->ntimes == MAX_TIMES) {
        memmove(c->times, c->times + 1, (MAX_TIMES - 1) * sizeof(c->times[0]));
        c->ntimes--;
    }
    c->times[c->ntimes++] = t;
    pthread_mutex_unlock(&c->lock);
}

static void times_remove(mgcodec *c, int at)
{
    memmove(c->times + at, c->times + at + 1, (size_t)(c->ntimes - at - 1) * sizeof(c->times[0]));
    c->ntimes--;
}

/*
 * The time of a picture VideoToolbox gave: its own timestamp, which is the sample's, and that sample's entry let go; when
 * a decoder gives none (the private framework is not documented to), the oldest sample's, as pictures come in decode
 * order.
 */
static int64_t times_take(mgcodec *c, CMTime pts)
{
    bool valid;
    int64_t t = us_of(pts, &valid);
    int i;
    pthread_mutex_lock(&c->lock);
    if (valid) {
        for (i = 0; i < c->ntimes; i++) {
            if (c->times[i] == t) {
                times_remove(c, i);
                break;
            }
        }
    } else if (c->ntimes) {
        t = c->times[0];
        times_remove(c, 0);
    }
    pthread_mutex_unlock(&c->lock);
    return t;
}

/* A sample VideoToolbox refused: its entry let go, unless its callback took it already. */
static void times_drop(mgcodec *c, int64_t t)
{
    int i;
    pthread_mutex_lock(&c->lock);
    for (i = c->ntimes - 1; i >= 0; i--) {
        if (c->times[i] == t) {
            times_remove(c, i);
            break;
        }
    }
    pthread_mutex_unlock(&c->lock);
}

/*
 * A decoded picture copied out of VideoToolbox's buffer: NV12 from '420v' or '420f' (or the planar 4:2:0 a decoder
 * might give unasked), RGBA from BGRA. Its visible part: VideoToolbox gives the size of the description (the cropped
 * one) or the coded size, and only in the second case does the crop's offset apply.
 */
static mgpicture *picture_copy(mgcodec *c, CVPixelBufferRef image, int64_t t)
{
    OSType type = CVPixelBufferGetPixelFormatType(image);
    int bw = (int)CVPixelBufferGetWidth(image), bh = (int)CVPixelBufferGetHeight(image);
    int w = c->visible_width > 0 ? c->visible_width : bw, h = c->visible_height > 0 ? c->visible_height : bh, x0 = 0, y0 = 0, y;
    bool rgba = type == kCVPixelFormatType_32BGRA;
    bool nv12 = type == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || type == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange;
    bool planar = type == kCVPixelFormatType_420YpCbCr8Planar || type == kCVPixelFormatType_420YpCbCr8PlanarFullRange;
    size_t cw, ch, bytes, planes = CVPixelBufferGetPlaneCount(image);
    mgpicture *p;
    uint8_t *to;
    if (!rgba && !(nv12 && planes >= 2) && !(planar && planes >= 3)) {
        FAIL(c, "VideoToolbox gave pictures as %c%c%c%c (%u planes), which are not copied", (char)(type >> 24), (char)(type >> 16), (char)(type >> 8),
             (char)type, (unsigned)planes);
        return NULL;
    }
    if ((c->crop_x || c->crop_y) && bw >= c->coded_width && bh >= c->coded_height) {
        x0 = c->crop_x & ~1;
        y0 = c->crop_y & ~1;
    }
    if (x0 + w > bw) w = bw - x0;
    if (y0 + h > bh) h = bh - y0;
    if (w <= 0 || h <= 0) {
        FAIL(c, "a picture of %dx%d has nothing to show", bw, bh);
        return NULL;
    }
    cw = ((size_t)w + 1) & ~(size_t)1;
    ch = ((size_t)h + 1) / 2;
    bytes = rgba ? (size_t)w * (size_t)h * 4 : (size_t)w * (size_t)h + cw * ch;
    if (!(p = (mgpicture *)malloc(PICTURE_HEADER + bytes))) {
        FAIL(c, "no memory for a picture of %dx%d", w, h);
        return NULL;
    }
    if (CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        free(p);
        FAIL(c, "a picture's buffer could not be locked");
        return NULL;
    }
    memset(&p->info, 0, sizeof(p->info));
    p->next = NULL;
    to = (uint8_t *)p + PICTURE_HEADER;
    if (rgba) {
        const uint8_t *base = (const uint8_t *)CVPixelBufferGetBaseAddress(image);
        size_t rs = CVPixelBufferGetBytesPerRow(image);
        for (y = 0; y < h; y++) {
            const uint32_t *s = (const uint32_t *)(base + (size_t)(y0 + y) * rs + (size_t)x0 * 4);
            uint32_t *d = (uint32_t *)(to + (size_t)y * (size_t)w * 4);
            int x;
            /* B, G, R, A in memory to R, G, B, A: the outer bytes swap. */
            for (x = 0; x < w; x++) d[x] = (s[x] & 0xFF00FF00u) | (s[x] >> 16 & 0xFFu) | (s[x] & 0xFFu) << 16;
        }
        p->info.format = MEGLER_CODEC_RGBA;
        p->info.stride = w * 4;
    } else {
        const uint8_t *luma = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(image, 0);
        size_t ls = CVPixelBufferGetBytesPerRowOfPlane(image, 0);
        uint8_t *uv = to + (size_t)w * (size_t)h;
        for (y = 0; y < h; y++) memcpy(to + (size_t)y * (size_t)w, luma + (size_t)(y0 + y) * ls + (size_t)x0, (size_t)w);
        if (nv12) {
            const uint8_t *chroma = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(image, 1);
            size_t cs = CVPixelBufferGetBytesPerRowOfPlane(image, 1);
            for (y = 0; y < (int)ch; y++) memcpy(uv + (size_t)y * cw, chroma + (size_t)(y0 / 2 + y) * cs + (size_t)x0, cw);
        } else {
            const uint8_t *cb = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(image, 1);
            const uint8_t *cr = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(image, 2);
            size_t bs = CVPixelBufferGetBytesPerRowOfPlane(image, 1), rs = CVPixelBufferGetBytesPerRowOfPlane(image, 2), x;
            for (y = 0; y < (int)ch; y++) {
                const uint8_t *u = cb + (size_t)(y0 / 2 + y) * bs + (size_t)x0 / 2, *v = cr + (size_t)(y0 / 2 + y) * rs + (size_t)x0 / 2;
                uint8_t *d = uv + (size_t)y * cw;
                for (x = 0; x < cw / 2; x++) {
                    d[2 * x] = u[x];
                    d[2 * x + 1] = v[x];
                }
            }
        }
        p->info.format = MEGLER_CODEC_NV12;
        p->info.chroma = uv;
        p->info.stride = w;
        p->info.chroma_stride = (int)cw;
        p->info.matrix = c->matrix;
        /* The samples are the stream's: a decoder does not rescale them, whatever the buffer's type says. */
        p->info.full_range = c->full_range || type == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange ||
                             type == kCVPixelFormatType_420YpCbCr8PlanarFullRange;
    }
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
    p->info.width = w;
    p->info.height = h;
    p->info.data = to;
    p->info.time_us = t;
    if (!c->pictures)
        MGLog(@"codec: the first H.264 picture, %dx%d (decoded %dx%d as %c%c%c%c), at %lld ms", w, h, bw, bh, (char)(type >> 24), (char)(type >> 16),
              (char)(type >> 8), (char)type, (long long)(t / 1000));
    return p;
}

/* VideoToolbox's output: in the decode call or on its own thread, never while a lock of ours is held by the caller. */
static void vt_output_cb(void *user, void *frame, OSStatus status, uint32_t flags, CVImageBufferRef image, CMTime pts, CMTime duration)
{
    mgcodec *c = (mgcodec *)user;
    int64_t t = times_take(c, pts);
    mgpicture *p;
    (void)frame;
    (void)duration;
    if (status != noErr || !image || (flags & VT_FRAME_DROPPED)) {
        FAIL(c, "no picture from the sample at %lld ms (OSStatus %d, flags %u)", (long long)(t / 1000), (int)status, (unsigned)flags);
        return;
    }
    if (!(p = picture_copy(c, image, t))) return;
    pthread_mutex_lock(&c->lock);
    *c->ready_tail = p;
    c->ready_tail = &p->next;
    c->pictures++;
    pthread_mutex_unlock(&c->lock);
}

static CFDictionaryRef pixel_attributes(OSType type)
{
    SInt32 value = (SInt32)type;
    CFNumberRef number;
    CFDictionaryRef surface, d;
    const void *keys[2], *values[2];
    if (!type) return NULL;
    number = CFNumberCreate(NULL, kCFNumberSInt32Type, &value);
    /* IOSurface-backed: what the hardware decoder writes itself; otherwise it copies each picture once more. */
    surface = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    keys[0] = kCVPixelBufferPixelFormatTypeKey;
    values[0] = number;
    keys[1] = kCVPixelBufferIOSurfacePropertiesKey;
    values[1] = surface;
    d = CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(surface);
    CFRelease(number);
    return d;
}

/* A session for the description: NV12 of the stream's range asked for; else BGRA; else whatever the decoder gives. */
static bool session_make(mgcodec *c)
{
    OSType tries[3];
    vt_output out;
    OSStatus st = -1;
    int i;
    tries[0] = c->full_range ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    tries[1] = kCVPixelFormatType_32BGRA;
    tries[2] = 0;
    out.callback = vt_output_cb;
    out.user = c;
    for (i = 0; i < 3; i++) {
        CFDictionaryRef attributes = pixel_attributes(tries[i]);
        vt_session s = NULL;
        st = g_vt.create(NULL, c->desc, NULL, attributes, &out, &s);
        if (attributes) CFRelease(attributes);
        if (st == noErr && s) {
            c->session = s;
            if (i) MGLog(@"codec: H.264: VideoToolbox would not give NV12; a session %s", i == 1 ? "that gives BGRA" : "that gives what it likes");
            return true;
        }
    }
    FAIL(c, "VideoToolbox made no session for %dx%d (OSStatus %d)", c->visible_width, c->visible_height, (int)st);
    return false;
}

/* The session ended, its pictures given first. */
static void session_end(mgcodec *c)
{
    if (!c->session) return;
    g_vt.wait(c->session);
    g_vt.invalidate(c->session);
    CFRelease(c->session);
    c->session = NULL;
}

static OSStatus video_decode(mgcodec *c, uint8_t *avcc, size_t size, int64_t t)
{
    CMBlockBufferRef block = NULL;
    CMSampleBufferRef sample = NULL;
    CMSampleTimingInfo timing;
    uint32_t info = 0;
    OSStatus st;
    /* The block takes the memory, and frees it with malloc's allocator. */
    st = CMBlockBufferCreateWithMemoryBlock(NULL, avcc, size, kCFAllocatorMalloc, NULL, 0, size, 0, &block);
    if (st != noErr) {
        free(avcc);
        return st;
    }
    memset(&timing, 0, sizeof(timing));
    timing.presentationTimeStamp.value = t;
    timing.presentationTimeStamp.timescale = 1000000;
    timing.presentationTimeStamp.flags = kCMTimeFlags_Valid;
    st = CMSampleBufferCreate(NULL, block, true, NULL, NULL, c->desc, 1, 1, &timing, 1, &size, &sample);
    CFRelease(block);
    if (st != noErr) return st;
    times_put(c, t);
    st = g_vt.decode(c->session, sample, 0, NULL, &info);
    if (st == VT_INVALID_SESSION || st == VT_MALFUNCTION) {
        /* Ended under us (the app was away): a new session, which shows pictures again from the next key frame. */
        times_drop(c, t);
        session_end(c);
        if (session_make(c)) {
            MGLog(@"codec: H.264: VideoToolbox's session ended (OSStatus %d); made again", (int)st);
            times_put(c, t);
            st = g_vt.decode(c->session, sample, 0, NULL, &info);
        }
    }
    if (st != noErr) times_drop(c, t);
    CFRelease(sample);
    return st;
}

static bool video_push(mgcodec *c, const uint8_t *d, size_t n, int64_t t)
{
    size_t units, nals, bytes = video_scan(c, d, n, &units, &nals);
    uint8_t *avcc;
    OSStatus st;
    if (!nals) {
        FAIL(c, "a sample of %u bytes at %lld ms has no start code", (unsigned)n, (long long)(t / 1000));
        return false;
    }
    if (c->changed && c->nsps && c->npps) {
        /* New parameter sets: the old session's pictures out, then a description and a session of the new ones. */
        session_end(c);
        if (!desc_make(c)) return false;
    }
    if (!units) return true;
    if (!c->desc) {
        FAIL(c, "a picture's slices came before its parameter sets");
        return false;
    }
    if (!c->session && !session_make(c)) return false;
    if (!(avcc = (uint8_t *)malloc(bytes))) {
        FAIL(c, "no memory for a sample of %u bytes", (unsigned)bytes);
        return false;
    }
    video_fill(d, n, avcc);
    st = video_decode(c, avcc, bytes, t);
    if (st != noErr) {
        FAIL(c, "VideoToolbox refused the sample of %u bytes at %lld ms (OSStatus %d)", (unsigned)n, (long long)(t / 1000), (int)st);
        return false;
    }
    return true;
}

static void pictures_free(mgpicture *p)
{
    while (p) {
        mgpicture *next = p->next;
        free(p);
        p = next;
    }
}

/*
 * Whether VideoToolbox makes a session here: a description and a session of a 320x240 Baseline stream's parameter
 * sets (as x264 writes them), ended at once. A device whose framework is there and refuses (a sandbox, a missing
 * entitlement) then lists no H.264 decoder rather than failing on the app's first sample.
 */
static bool h264_probe(void)
{
    static const uint8_t sps[8] = { 0x67, 0x42, 0xC0, 0x1E, 0xDA, 0x05, 0x07, 0xE4 };
    static const uint8_t pps[4] = { 0x68, 0xCE, 0x3C, 0x80 };
    mgcodec *c;
    bool ok;
    if (!vt_ready() || !(c = codec_new(MEGLER_CODEC_H264))) return false;
    param_keep(c, c->sps, &c->nsps, MAX_SPS, 0, sps, sizeof(sps));
    param_keep(c, c->pps, &c->npps, MAX_PPS, 0, pps, sizeof(pps));
    ok = desc_make(c) && session_make(c);
    codec_free(c);
    return ok;
}

/* ------------------------------------------------------------------ sound */

static uint8_t *put_descriptor(uint8_t *p, uint8_t tag, size_t size)
{
    *p++ = tag;
    *p++ = (uint8_t)(0x80 | (size >> 21 & 0x7F));
    *p++ = (uint8_t)(0x80 | (size >> 14 & 0x7F));
    *p++ = (uint8_t)(0x80 | (size >> 7 & 0x7F));
    *p++ = (uint8_t)(size & 0x7F);
    return p;
}

/* AAC's magic cookie: an ES descriptor (ISO 14496-1 7.2.6.5) around the AudioSpecificConfig, as an MP4's esds. */
static size_t esds_make(uint8_t *out, const uint8_t *asc, size_t n)
{
    uint8_t *p = out;
    p = put_descriptor(p, 0x03, 3 + 5 + 13 + 5 + n);
    *p++ = 0;                          /* ES_ID */
    *p++ = 0;
    *p++ = 0;                          /* no flags */
    p = put_descriptor(p, 0x04, 13 + 5 + n);
    *p++ = 0x40;                       /* MPEG-4 audio */
    *p++ = 0x15;                       /* an audio stream */
    memset(p, 0, 11);                  /* buffer size, maximum and average bit rates: not said */
    p += 11;
    p = put_descriptor(p, 0x05, n);
    memcpy(p, asc, n);
    return (size_t)(p + n - out);
}

/* The bytes of the MPEG audio frame `d` starts with; 0 when it starts with none, or its size is not in its header. */
static size_t mpeg_frame_bytes(const uint8_t *d, size_t n)
{
    static const uint16_t kbps[2][3][15] = {
        { { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448 },
          { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384 },
          { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 } },
        { { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256 },
          { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 },
          { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 } },
    };
    static const int base[3] = { 44100, 48000, 32000 };
    int version, layer, bri, sri, pad, rate, bitrate;
    if (n < 4 || d[0] != 0xFF || (d[1] & 0xE0) != 0xE0) return 0;
    version = (d[1] >> 3) & 3;         /* 3 MPEG-1, 2 MPEG-2, 0 MPEG-2.5 */
    layer = (d[1] >> 1) & 3;           /* 3 I, 2 II, 1 III */
    bri = d[2] >> 4;
    sri = (d[2] >> 2) & 3;
    pad = (d[2] >> 1) & 1;
    if (version == 1 || layer == 0 || bri == 0 || bri == 15 || sri == 3) return 0;
    rate = base[sri] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    bitrate = kbps[version == 3 ? 0 : 1][3 - layer][bri] * 1000;
    if (layer == 3) return (size_t)((12 * bitrate / rate + pad) * 4);
    if (layer == 1 && version != 3) return (size_t)(72 * bitrate / rate + pad);
    return (size_t)(144 * bitrate / rate + pad);
}

/* A converter to `out`, Apple's software decoder where the system lists one: the hardware one may be in use. */
static OSStatus converter_new(const AudioStreamBasicDescription *in, const AudioStreamBasicDescription *out, AudioConverterRef *conv)
{
    UInt32 id = in->mFormatID, size = 0;
    if (AudioFormatGetPropertyInfo(kAudioFormatProperty_Decoders, sizeof(id), &id, &size) == noErr && size >= sizeof(AudioClassDescription)) {
        AudioClassDescription *all = (AudioClassDescription *)malloc(size);
        if (all && AudioFormatGetProperty(kAudioFormatProperty_Decoders, sizeof(id), &id, &size, all) == noErr) {
            UInt32 i;
            for (i = 0; i < size / sizeof(*all); i++) {
                if (all[i].mManufacturer == kAppleSoftwareAudioCodecManufacturer && AudioConverterNewSpecific(in, out, 1, &all[i], conv) == noErr) {
                    free(all);
                    return noErr;
                }
            }
        }
        free(all);
    }
    return AudioConverterNew(in, out, conv);
}

/*
 * How the decoded channels mix down to two, by the layout the converter gives them in: a left one to the left, a centre
 * one to both at -3 dB, a surround one to its side at -3 dB, LFE left out; each side scaled so that it cannot clip.
 * Without a layout, the first two channels, as CodecHost.cpp takes them where a decoder cannot mix down.
 */
static void mix_weights(mgcodec *c)
{
    AudioChannelLayout *layout = NULL;
    UInt32 size = 0, i;
    Boolean writable;
    float l = 0, r = 0;
    memset(c->left, 0, sizeof(c->left));
    memset(c->right, 0, sizeof(c->right));
    c->left[0] = 1;
    c->right[1] = 1;
    if (AudioConverterGetPropertyInfo(c->conv, kAudioConverterOutputChannelLayout, &size, &writable) == noErr &&
        size >= offsetof(AudioChannelLayout, mChannelDescriptions) && (layout = (AudioChannelLayout *)malloc(size)) &&
        AudioConverterGetProperty(c->conv, kAudioConverterOutputChannelLayout, &size, layout) == noErr) {
        if (layout->mChannelLayoutTag != kAudioChannelLayoutTag_UseChannelDescriptions) {
            /* Described by a tag or a bitmap: the system writes the descriptions out. */
            bool bitmap = layout->mChannelLayoutTag == kAudioChannelLayoutTag_UseChannelBitmap;
            AudioFormatPropertyID what = bitmap ? kAudioFormatProperty_ChannelLayoutForBitmap : kAudioFormatProperty_ChannelLayoutForTag;
            UInt32 spec = bitmap ? layout->mChannelBitmap : layout->mChannelLayoutTag, need = 0;
            AudioChannelLayout *full = NULL;
            if (AudioFormatGetPropertyInfo(what, sizeof(spec), &spec, &need) == noErr && need >= sizeof(AudioChannelLayout) &&
                (full = (AudioChannelLayout *)malloc(need)) && AudioFormatGetProperty(what, sizeof(spec), &spec, &need, full) == noErr) {
                free(layout);
                layout = full;
            } else {
                free(full);
                layout->mNumberChannelDescriptions = 0;
            }
        }
    } else {
        free(layout);
        layout = NULL;
    }
    if (!layout || layout->mNumberChannelDescriptions < (UInt32)c->decoded) {
        MGLog(@"codec: %s: %d channels in no layout the converter says: the first two are played", kind_name(c->kind), c->decoded);
        free(layout);
        return;
    }
    memset(c->left, 0, sizeof(c->left));
    memset(c->right, 0, sizeof(c->right));
    for (i = 0; i < (UInt32)c->decoded; i++) {
        switch (layout->mChannelDescriptions[i].mChannelLabel) {
        case kAudioChannelLabel_Left: case kAudioChannelLabel_LeftWide: case kAudioChannelLabel_LeftTotal: c->left[i] = 1; break;
        case kAudioChannelLabel_Right: case kAudioChannelLabel_RightWide: case kAudioChannelLabel_RightTotal: c->right[i] = 1; break;
        case kAudioChannelLabel_LeftCenter: case kAudioChannelLabel_LeftSurround: case kAudioChannelLabel_LeftSurroundDirect:
        case kAudioChannelLabel_RearSurroundLeft: c->left[i] = 0.7071f; break;
        case kAudioChannelLabel_RightCenter: case kAudioChannelLabel_RightSurround: case kAudioChannelLabel_RightSurroundDirect:
        case kAudioChannelLabel_RearSurroundRight: c->right[i] = 0.7071f; break;
        case kAudioChannelLabel_Center: case kAudioChannelLabel_Mono: case kAudioChannelLabel_CenterSurround:
            c->left[i] = c->right[i] = 0.7071f;
            break;
        default: break;
        }
        l += c->left[i];
        r += c->right[i];
    }
    free(layout);
    if (l <= 0 || r <= 0) {
        MGLog(@"codec: %s: %d channels with no left or no right: the first two are played", kind_name(c->kind), c->decoded);
        memset(c->left, 0, sizeof(c->left));
        memset(c->right, 0, sizeof(c->right));
        c->left[0] = 1;
        c->right[1] = 1;
        return;
    }
    for (i = 0; i < (UInt32)c->decoded; i++) {
        if (l > 1) c->left[i] /= l;
        if (r > 1) c->right[i] /= r;
    }
}

/* A decoder of AAC (its AudioSpecificConfig in `config`) or MP3 to 16-bit PCM at the stream's rate. */
static bool audio_open(mgcodec *c, const megler_codec_format *f)
{
    AudioStreamBasicDescription in, out;
    uint8_t *cookie = NULL;
    size_t cookie_n = 0;
    OSStatus st;
    memset(&in, 0, sizeof(in));
    if (c->kind == MEGLER_CODEC_AAC) {
        in.mFormatID = kAudioFormatMPEG4AAC;
        if (f->config && f->config_size && f->config_size < 4096 && (cookie = (uint8_t *)malloc(f->config_size + 64))) {
            AudioFormatInfo info;
            UInt32 size = sizeof(in), list = 0;
            cookie_n = esds_make(cookie, f->config, f->config_size);
            if (AudioFormatGetProperty(kAudioFormatProperty_FormatInfo, (UInt32)cookie_n, cookie, &size, &in) != noErr) {
                memset(&in, 0, sizeof(in));
                in.mFormatID = kAudioFormatMPEG4AAC;
            }
            /* HE-AAC: the list's first item is the richest, with SBR's rate and PS's channels, which the AAC core's
               description leaves out. */
            memset(&info, 0, sizeof(info));
            info.mASBD.mFormatID = kAudioFormatMPEG4AAC;
            info.mMagicCookie = cookie;
            info.mMagicCookieSize = (UInt32)cookie_n;
            if (AudioFormatGetPropertyInfo(kAudioFormatProperty_FormatList, sizeof(info), &info, &list) == noErr && list >= sizeof(AudioFormatListItem)) {
                AudioFormatListItem *items = (AudioFormatListItem *)malloc(list);
                if (items && AudioFormatGetProperty(kAudioFormatProperty_FormatList, sizeof(info), &info, &list, items) == noErr &&
                    list >= sizeof(AudioFormatListItem) && items[0].mASBD.mSampleRate > 0 && items[0].mASBD.mChannelsPerFrame > 0)
                    in = items[0].mASBD;
                free(items);
            }
        }
        if (in.mFramesPerPacket == 0) in.mFramesPerPacket = 1024;
    } else {
        in.mFormatID = kAudioFormatMPEGLayer3;
        in.mFramesPerPacket = f->sample_rate >= 32000 ? 1152 : 576; /* MPEG-1's rates, else MPEG-2's and 2.5's */
    }
    if (in.mSampleRate <= 0) in.mSampleRate = f->sample_rate > 0 ? f->sample_rate : 44100;
    if (in.mChannelsPerFrame == 0) in.mChannelsPerFrame = (UInt32)(f->channels > 0 ? f->channels : 2);
    if (in.mChannelsPerFrame > MAX_CHANNELS) {
        MGLog(@"codec: %s: %u channels: more than this decoder mixes down", kind_name(c->kind), (unsigned)in.mChannelsPerFrame);
        free(cookie);
        return false;
    }
    memset(&out, 0, sizeof(out));
    out.mSampleRate = in.mSampleRate;
    out.mFormatID = kAudioFormatLinearPCM;
    out.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    out.mChannelsPerFrame = in.mChannelsPerFrame;
    out.mBitsPerChannel = 16;
    out.mBytesPerFrame = out.mBytesPerPacket = 2 * out.mChannelsPerFrame;
    out.mFramesPerPacket = 1;
    st = converter_new(&in, &out, &c->conv);
    if (st != noErr) {
        MGLog(@"codec: %s: no converter from %c%c%c%c at %d Hz in %u channels (OSStatus %d)", kind_name(c->kind), (char)(in.mFormatID >> 24),
              (char)(in.mFormatID >> 16), (char)(in.mFormatID >> 8), (char)in.mFormatID, (int)in.mSampleRate, (unsigned)in.mChannelsPerFrame, (int)st);
        free(cookie);
        c->conv = NULL;
        return false;
    }
    if (cookie_n) {
        st = AudioConverterSetProperty(c->conv, kAudioConverterDecompressionMagicCookie, (UInt32)cookie_n, cookie);
        /* A decoder that will not read the descriptor may take the AudioSpecificConfig as it is. */
        if (st != noErr) st = AudioConverterSetProperty(c->conv, kAudioConverterDecompressionMagicCookie, (UInt32)f->config_size, f->config);
        if (st != noErr) MGLog(@"codec: AAC: the converter took neither form of the AudioSpecificConfig (OSStatus %d)", (int)st);
    }
    free(cookie);
    c->rate = (int)in.mSampleRate;
    c->decoded = (int)in.mChannelsPerFrame;
    c->channels = c->decoded > 2 ? 2 : c->decoded;
    c->in_channels = (int)in.mChannelsPerFrame;
    c->packet_frames = (int)in.mFramesPerPacket;
    c->pcm = (int16_t *)malloc((size_t)PCM_FRAMES * (size_t)c->decoded * 2);
    if (!c->pcm) {
        AudioConverterDispose(c->conv);
        c->conv = NULL;
        return false;
    }
    if (c->decoded > 2) mix_weights(c);
    return true;
}

/* The converter's input: the push's packets not yet given, as many as it asks for; then "no more for now", or at the end of the stream nothing. */
static OSStatus feed(AudioConverterRef conv, UInt32 *count, AudioBufferList *data, AudioStreamPacketDescription **descs, void *user)
{
    mgcodec *c = (mgcodec *)user;
    int left = c->npackets - c->next_packet, n, i;
    SInt64 base;
    AudioStreamPacketDescription *last;
    (void)conv;
    if (left <= 0 || *count == 0) {
        *count = 0;
        data->mBuffers[0].mData = NULL;
        data->mBuffers[0].mDataByteSize = 0;
        return c->ending ? noErr : NO_MORE_INPUT;
    }
    n = (int)*count < left ? (int)*count : left;
    base = c->packets[c->next_packet].mStartOffset;
    last = &c->packets[c->next_packet + n - 1];
    for (i = 0; i < n; i++) {
        c->given[i] = c->packets[c->next_packet + i];
        c->given[i].mStartOffset -= base;
    }
    data->mNumberBuffers = 1;
    data->mBuffers[0].mNumberChannels = (UInt32)c->in_channels;
    data->mBuffers[0].mData = c->in + base;
    data->mBuffers[0].mDataByteSize = (UInt32)(last->mStartOffset + last->mDataByteSize - base);
    if (descs) *descs = c->given;
    c->next_packet += n;
    c->fed_frames += (int64_t)n * c->packet_frames;
    c->end_us = c->push_us + (int64_t)c->next_packet * c->packet_frames * 1000000 / c->rate;
    *count = (UInt32)n;
    return noErr;
}

/*
 * A block of what the converter wrote, mixed down to two channels when there are more. Its time: a converter holds
 * some of what it was given (a packet, for Apple's), so the first frame out is as far before the end of what went in as
 * the frames still to come out.
 */
static void sound_add(mgcodec *c, UInt32 frames)
{
    size_t samples = (size_t)frames * (size_t)c->channels;
    int64_t held = c->fed_frames - c->out_frames;
    mgblock *b = (mgblock *)malloc(sizeof(mgblock) + samples * sizeof(int16_t));
    if (!b) return;
    if (held < (int64_t)frames) held = frames;
    b->next = NULL;
    b->frames = (int)frames;
    b->rate = c->rate;
    b->channels = c->channels;
    b->time_us = c->end_us - held * 1000000 / c->rate;
    c->out_frames += frames;
    if (c->channels == c->decoded) {
        memcpy(b->samples, c->pcm, samples * sizeof(int16_t));
    } else {
        UInt32 i;
        int k;
        for (i = 0; i < frames; i++) {
            const int16_t *s = c->pcm + (size_t)i * (size_t)c->decoded;
            float l = 0, r = 0;
            for (k = 0; k < c->decoded; k++) {
                l += c->left[k] * s[k];
                r += c->right[k] * s[k];
            }
            b->samples[2 * i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            b->samples[2 * i + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        }
    }
    if (!c->blocks)
        MGLog(@"codec: the first %s sound, %u frames at %d Hz in %d channels (%d decoded), at %lld ms", kind_name(c->kind), (unsigned)frames, c->rate,
              c->channels, c->decoded, (long long)(b->time_us / 1000));
    pthread_mutex_lock(&c->lock);
    *c->sound_tail = b;
    c->sound_tail = &b->next;
    c->blocks++;
    pthread_mutex_unlock(&c->lock);
}

/* Everything the converter gives for what it was fed, into blocks; false when it failed. */
static bool audio_run(mgcodec *c)
{
    int guard;
    for (guard = 0; guard < 256; guard++) {
        AudioBufferList list;
        UInt32 frames = PCM_FRAMES;
        OSStatus st;
        list.mNumberBuffers = 1;
        list.mBuffers[0].mNumberChannels = (UInt32)c->decoded;
        list.mBuffers[0].mDataByteSize = PCM_FRAMES * (UInt32)c->decoded * 2;
        list.mBuffers[0].mData = c->pcm;
        st = AudioConverterFillComplexBuffer(c->conv, feed, c, &frames, &list, NULL);
        if (frames) sound_add(c, frames);
        if (st != noErr && st != NO_MORE_INPUT) {
            FAIL(c, "the converter failed (OSStatus %d) on the sample at %lld ms", (int)st, (long long)(c->push_us / 1000));
            /* Afresh from the next packet, which a decoder that failed may not otherwise be. */
            AudioConverterReset(c->conv);
            c->fed_frames = c->out_frames = 0;
            return false;
        }
        /* Fewer than asked: it wants more input (or, at the end of the stream, has nothing more). */
        if (st == NO_MORE_INPUT || frames < PCM_FRAMES) return true;
    }
    FAIL(c, "the converter would not stop giving sound");
    return false;
}

static bool audio_push(mgcodec *c, const uint8_t *d, size_t n, int64_t t)
{
    size_t at = 0;
    if (!n) return true;
    if (n > c->in_cap) {
        uint8_t *in = (uint8_t *)realloc(c->in, n);
        if (!in) return false;
        c->in = in;
        c->in_cap = n;
    }
    memcpy(c->in, d, n);
    c->npackets = c->next_packet = 0;
    while (at < n) {
        /* AAC: the push is one access unit. MP3: one or more frames, each a packet of its own. */
        size_t len = c->kind == MEGLER_CODEC_MP3 ? mpeg_frame_bytes(c->in + at, n - at) : 0;
        if (!len || len > n - at) len = n - at;
        if (c->npackets == c->packets_cap) {
            int cap = c->packets_cap ? c->packets_cap * 2 : 16;
            AudioStreamPacketDescription *p = (AudioStreamPacketDescription *)realloc(c->packets, (size_t)cap * sizeof(*p));
            AudioStreamPacketDescription *g = p ? (AudioStreamPacketDescription *)realloc(c->given, (size_t)cap * sizeof(*g)) : NULL;
            if (p) c->packets = p;
            if (g) c->given = g;
            if (!p || !g) return false;
            c->packets_cap = cap;
        }
        c->packets[c->npackets].mStartOffset = (SInt64)at;
        c->packets[c->npackets].mVariableFramesInPacket = 0;
        c->packets[c->npackets].mDataByteSize = (UInt32)len;
        c->npackets++;
        at += len;
    }
    c->push_us = t;
    return audio_run(c);
}

static void blocks_free(mgblock *b)
{
    while (b) {
        mgblock *next = b->next;
        free(b);
        b = next;
    }
}

static bool audio_probe(int kind)
{
    static const uint8_t lc_44100_stereo[2] = { 0x12, 0x10 };
    megler_codec_format f;
    mgcodec *c = codec_new(kind);
    bool ok;
    if (!c) return false;
    memset(&f, 0, sizeof(f));
    f.sample_rate = 44100;
    f.channels = 2;
    if (kind == MEGLER_CODEC_AAC) {
        f.config = lc_44100_stereo;
        f.config_size = sizeof(lc_44100_stereo);
    }
    ok = audio_open(c, &f);
    codec_free(c);
    return ok;
}

/* ------------------------------------------------------------- the host */

static bool host_supports(void *user, int kind)
{
    /* Asked once for each kind by MediaCodecList, and kept: what the system has does not change while an app runs. */
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static int known[5];
    bool there;
    if (kind < MEGLER_CODEC_H264 || kind > MEGLER_CODEC_MP3) return false;
    pthread_mutex_lock(&lock);
    if (!known[kind]) {
        @autoreleasepool {
            if (kind == MEGLER_CODEC_H264) there = h264_probe();
            else if (kind == MEGLER_CODEC_H265) there = false;
            else there = audio_probe(kind);
            known[kind] = there ? 1 : -1;
            MGLog(@"codec: %s: %s", kind_name(kind),
                  there ? (kind == MEGLER_CODEC_H264 ? "VideoToolbox" : "AudioConverter")
                        : kind == MEGLER_CODEC_H265 ? "none (no iOS on 32-bit ARM decodes it)" : "none");
        }
    }
    there = known[kind] > 0;
    pthread_mutex_unlock(&lock);
    return there;
}

static void codec_free(mgcodec *c)
{
    int i;
    session_end(c);
    if (c->desc) CFRelease(c->desc);
    for (i = 0; i < c->nsps; i++) free(c->sps[i].d);
    for (i = 0; i < c->npps; i++) free(c->pps[i].d);
    pictures_free(c->ready);
    if (c->conv) AudioConverterDispose(c->conv);
    free(c->in);
    free(c->packets);
    free(c->given);
    free(c->pcm);
    blocks_free(c->sound);
    free(c->handed);
    pthread_mutex_destroy(&c->lock);
    free(c);
}

static void *codec_open(int kind, const megler_codec_format *f)
{
    mgcodec *c;
    if (kind == MEGLER_CODEC_H265 || kind < MEGLER_CODEC_H264 || kind > MEGLER_CODEC_MP3) return NULL;
    if (kind == MEGLER_CODEC_H264 && !vt_ready()) return NULL;
    if (!(c = codec_new(kind))) return NULL;
    if (kind == MEGLER_CODEC_H264) {
        size_t units, nals;
        c->hint_width = f->width;
        c->hint_height = f->height;
        if (f->config && f->config_size) video_scan(c, f->config, f->config_size, &units, &nals);
        /* With its parameter sets the session is made now, so that a stream iOS cannot decode (High 10, 4:2:2) is
           refused at once; without them it is made at the first sample, which brings them. */
        if (c->nsps && c->npps && (!desc_make(c) || !session_make(c))) {
            MGLog(@"codec: no H.264 decoder for %dx%d", f->width, f->height);
            codec_free(c);
            return NULL;
        }
        MGLog(@"codec: an H.264 decoder by VideoToolbox (the %s framework), for %dx%d%s", g_vt.where, c->visible_width ? c->visible_width : f->width,
              c->visible_height ? c->visible_height : f->height, c->session ? "" : " (no parameter sets yet)");
        return c;
    }
    if (!audio_open(c, f)) {
        MGLog(@"codec: no %s decoder for %d Hz in %d channels", kind_name(kind), f->sample_rate, f->channels);
        codec_free(c);
        return NULL;
    }
    MGLog(@"codec: an %s decoder, for %d Hz in %d channels (gives %d Hz in %d)", kind_name(kind), f->sample_rate, f->channels, c->rate, c->channels);
    return c;
}

static void *host_open(void *user, int kind, const megler_codec_format *f)
{
    void *c;
    if (!f) return NULL;
    @autoreleasepool {
        c = codec_open(kind, f);
    }
    return c;
}

static bool host_push(void *user, void *codec, const uint8_t *data, size_t size, int64_t time_us)
{
    mgcodec *c = (mgcodec *)codec;
    bool ok;
    if (!c || !data) return false;
    c->pushed++;
    /* The app's threads have no autorelease pool of their own, and live as long as the app: what the frameworks
       autorelease in a call goes at its end, not at the thread's. */
    @autoreleasepool {
        ok = c->kind == MEGLER_CODEC_H264 ? video_push(c, data, size, time_us) : audio_push(c, data, size, time_us);
    }
    return ok;
}

static void host_drain(void *user, void *codec)
{
    mgcodec *c = (mgcodec *)codec;
    if (!c) return;
    @autoreleasepool {
        if (c->kind == MEGLER_CODEC_H264) {
            if (c->session) {
                if (g_vt.finish) g_vt.finish(c->session);
                g_vt.wait(c->session);
            }
        } else {
            /* The end of the stream told to the converter, what it held taken, and the converter made ready for more. */
            c->npackets = c->next_packet = 0;
            c->ending = true;
            audio_run(c);
            c->ending = false;
            AudioConverterReset(c->conv);
            c->fed_frames = c->out_frames = 0;
        }
    }
}

static void *host_pull_picture(void *user, void *codec, megler_codec_picture *picture)
{
    mgcodec *c = (mgcodec *)codec;
    mgpicture *p;
    if (!c) return NULL;
    pthread_mutex_lock(&c->lock);
    p = c->ready;
    if (p) {
        c->ready = p->next;
        if (!c->ready) c->ready_tail = &c->ready;
        p->next = NULL;
    }
    pthread_mutex_unlock(&c->lock);
    if (p) *picture = p->info;
    return p;
}

static void host_release_picture(void *user, void *picture)
{
    /* Its pixels are its own block: nothing of the decoder's, which may be gone. */
    free(picture);
}

static bool host_pull_sound(void *user, void *codec, megler_codec_sound *sound)
{
    mgcodec *c = (mgcodec *)codec;
    mgblock *b;
    if (!c) return false;
    pthread_mutex_lock(&c->lock);
    b = c->sound;
    if (b) {
        c->sound = b->next;
        if (!c->sound) c->sound_tail = &c->sound;
        b->next = NULL;
        /* The block handed before goes now: its samples stay until this call, as megler.h says. */
        free(c->handed);
        c->handed = b;
    }
    pthread_mutex_unlock(&c->lock);
    if (!b) return false;
    sound->samples = b->samples;
    sound->frames = b->frames;
    sound->sample_rate = b->rate;
    sound->channels = b->channels;
    sound->time_us = b->time_us;
    return true;
}

static void host_flush(void *user, void *codec)
{
    mgcodec *c = (mgcodec *)codec;
    mgpicture *pictures;
    mgblock *blocks, *handed;
    if (!c) return;
    @autoreleasepool {
        /* What VideoToolbox is still decoding comes out first, and goes with the rest. */
        if (c->session) g_vt.wait(c->session);
        if (c->conv) {
            AudioConverterReset(c->conv);
            c->fed_frames = c->out_frames = 0;
        }
    }
    pthread_mutex_lock(&c->lock);
    pictures = c->ready;
    c->ready = NULL;
    c->ready_tail = &c->ready;
    c->ntimes = 0;
    blocks = c->sound;
    c->sound = NULL;
    c->sound_tail = &c->sound;
    handed = c->handed;
    c->handed = NULL;
    pthread_mutex_unlock(&c->lock);
    pictures_free(pictures);
    blocks_free(blocks);
    free(handed);
}

static void host_close(void *user, void *codec)
{
    mgcodec *c = (mgcodec *)codec;
    if (!c) return;
    @autoreleasepool {
        MGLog(@"codec: an %s decoder closed after %llu samples, %llu pictures, %llu blocks of sound, %d failures", kind_name(c->kind), c->pushed,
              c->pictures, c->blocks, c->failures);
        codec_free(c);
    }
}

megler_codec_host MGCodecHost(void)
{
    megler_codec_host h;
    memset(&h, 0, sizeof(h));
    /* VideoToolbox gives pictures in decode order: the core holds this many back and sorts them by time (megler.h). */
    h.reorder = 4;
    h.supports = host_supports;
    h.open = host_open;
    h.push = host_push;
    h.drain = host_drain;
    h.pull_picture = host_pull_picture;
    h.release_picture = host_release_picture;
    h.pull_sound = host_pull_sound;
    h.flush = host_flush;
    h.close = host_close;
    return h;
}
