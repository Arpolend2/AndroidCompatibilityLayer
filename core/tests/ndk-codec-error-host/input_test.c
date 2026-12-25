#include <assert.h>

#include "../../src/ndk/mg_media.c"

static g_codec *waiting_codec;
static int waits;
static int locked;
static int samples_read;
static bool fail_alloc;
static size_t pcm_failed_size;
static int try_count, fail_at, fatal_allocs, frames_freed;
static bool frame_ready;
static bool pcm_present;

void mg_lock_acquire(mg_lock *lock) { (void)lock; assert(!locked); locked = 1; }
void mg_lock_release(mg_lock *lock) { (void)lock; assert(locked); locked = 0; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void *mg_try_alloc(size_t size) { try_count++; return fail_alloc || try_count == fail_at ? NULL : calloc(1, size); }
void *mg_alloc(size_t size) { fatal_allocs++; return calloc(1, size); }
mg_mframe *mg_mcodec_next_frame(mg_mcodec *codec, i64 info[3])
{
    (void)codec;
    if (!frame_ready) return NULL;
    frame_ready = false; info[1] = 1; info[2] = 1;
    return (mg_mframe *)&frame_ready;
}
const megler_codec_picture *mg_mcodec_frame_picture(mg_mframe *frame) { (void)frame; return NULL; }
void mg_mcodec_free_frame(mg_mframe *frame) { (void)frame; frames_freed++; }
bool mg_mcodec_render(const megler_codec_picture *p, void *b, i32 w, i32 h, i32 stride)
{
    (void)p; (void)b; (void)w; (void)h; (void)stride; return false;
}
u8 *mg_mcodec_next_pcm(mg_mcodec *codec, i64 info[3], size_t *bytes)
{
    (void)codec; (void)info;
    if (pcm_present) { pcm_present = false; *bytes = 8; return malloc(8); }
    *bytes = pcm_failed_size; return NULL;
}
i32 mg_atomic_add(volatile i32 *value, i32 delta) { return *value += delta; }
void mg_jni_unref(mg_jobj *obj) { (void)obj; }
mg_jobj *mg_jni_proxy_call(mg_jobj *proxy, const char *iface, const char *name, const char *sig, mg_jobj **args, int count)
{
    (void)proxy; (void)iface; (void)name; (void)sig; (void)args; (void)count;
    return NULL;
}
void mg_jni_loop_call(mg_jobj *handler, void (*fn)(void *), void *arg)
{
    (void)handler; (void)fn; (void)arg;
    assert(0);
}
bool mg_gwait_as(volatile i32 *addr, i32 expect, u64 timeout_ns, const char *what)
{
    (void)addr; (void)expect; (void)timeout_ns; (void)what;
    assert(!locked);
    waits++;
    waiting_codec->failed = true;
    return true;
}
static int read_sample(void *demux, mg_demux_sample *sample)
{
    (void)demux;
    samples_read++;
    if (samples_read == 4) return -1;
    sample->track = samples_read == 2 ? 0 : 1;
    return 1;
}

int main(void)
{
    g_codec codec = {0};
    mg_demux_host demux = {0};
    g_media media = {0};
    g_extractor extractor = {0};
    surface_tex surface = {0};
    const u8 frame[] = {1, 2, 3, 4};
    codec.started = true;
    codec.failed = true;
    assert(g_AMediaCodec_dequeueInputBuffer(&codec, 0) == AMEDIA_ERROR_UNKNOWN);
    codec.failed = false;
    codec.pending = AUDIO_AHEAD;
    waiting_codec = &codec;
    assert(g_AMediaCodec_dequeueInputBuffer(&codec, 1000) == AMEDIA_ERROR_UNKNOWN);
    assert(waits == 1);
    codec.failed = false;
    codec.pending = 0;
    assert(g_AMediaCodec_dequeueInputBuffer(&codec, 0) == 0);
    codec.packet_tail = &codec.packet_first;
    assert(packet_fill(&codec));
    pcm_failed_size = 8;
    assert(!packet_fill(&codec));
    codec.video = true;
    try_count = 0; fail_at = 1; frame_ready = true;
    assert(!packet_fill(&codec) && !fatal_allocs && frames_freed == 1);
    try_count = 0; fail_at = 2; frame_ready = true;
    assert(!packet_fill(&codec) && !fatal_allocs && frames_freed == 2);
    codec.video = false; try_count = 0; fail_at = 1; pcm_present = true;
    assert(!packet_fill(&codec) && !fatal_allocs && !pcm_present);
    fail_at = 0;

    demux.read = read_sample;
    media.demux = &demux;
    media.demux_host = &demux;
    extractor.media = &media;
    extractor.ntracks = 2;
    extractor.tracks[0].selected = true;
    assert(current_track(&extractor) == 0 && samples_read == 2);
    assert(current_track(&extractor) == 0 && samples_read == 2);
    extractor.tracks[0].selected = false;
    extractor.tracks[1].selected = true;
    assert(current_track(&extractor) == 1 && samples_read == 3);
    extractor.have_sample = false;
    assert(current_track(&extractor) == -1 && extractor.demux_failed && extractor.demux_ended);
    fail_alloc = true;
    assert(!surface_push(&surface, frame, 1, 1, 42));
    assert(!surface.pending && !surface.w && !surface.h && !surface.pending_seq);
    fail_alloc = false;
    assert(surface_push(&surface, frame, 1, 1, 42));
    assert(surface.pending && !memcmp(surface.pending, frame, sizeof(frame)) &&
           surface.w == 1 && surface.h == 1 && surface.pending_us == 42 && surface.pending_seq == 1);
    free(surface.pending);
    return 0;
}
