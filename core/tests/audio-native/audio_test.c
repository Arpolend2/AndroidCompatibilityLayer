#include "../../include/megler.h"
#include "../../src/bionic/mg_bionic.h"
#include "../../src/host/mg_host.h"
#include "../../src/ndk/mg_audio.h"
#include "../../src/ndk/mg_mic.h"
#include "../../src/run/mg_run.h"

#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const void *const *table; } itf;
typedef u32 (*get_interface)(itf *, const void *, void **);
typedef u32 (*create_player)(itf *, itf **, const void *, const void *, u32, const void *, const void *);
typedef u32 (*enqueue_fn)(itf *, const void *, u32);
typedef u32 (*set_state_fn)(itf *, u32);
typedef u32 (*register_fn)(itf *, mg_addr, void *);
typedef void (*destroy_fn)(itf *);

static megler_run_config config;
static volatile i32 fail_file_thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int output_count, output_min, output_max;
static int decoder_open, decoder_closes, decoder_reads, read_after_close;
static i64 decoder_seek = -1;
static i16 decoder_value = 1000;
static bool capture_queue;
static i16 queue_output[MG_AUDIO_CHUNK * 5];
static int queue_output_count;

const megler_run_config *mg_run_config(void) { return &config; }
bool mg_run_over(void) { return false; }
bool mg_run_paused(void) { return false; }
void mg_run_timer_check(void) {}
bool mg_flag(const char *name) { (void)name; return false; }
const char *megler_data_dir(void) { return "."; }
void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_note_once(const char *fmt, ...) { (void)fmt; }
char *mg_sprintf(const char *fmt, ...) { (void)fmt; abort(); }
mg_addr mg_code_entry(mg_addr fn) { return fn; }
bool mg_file_write_all(const char *path, const void *data, size_t size)
{ (void)path; (void)data; (void)size; abort(); }
u32 mg_mic_start(const megler_microphone_host *h, int rate, int channels)
{ (void)h; (void)rate; (void)channels; return 0; }
void mg_mic_stop(u32 token) { (void)token; }
int mg_mic_read(u32 token, i16 *out, int want, bool blocking)
{ (void)token; (void)out; (void)want; (void)blocking; return 0; }

mg_thread *__real_mg_thread_start(mg_thread_fn fn, void *arg, size_t stack, const char *name);
mg_thread *__wrap_mg_thread_start(mg_thread_fn fn, void *arg, size_t stack, const char *name)
{
    if (!strcmp(name, "audio-file") && mg_atomic_add(&fail_file_thread, 0)) return NULL;
    return __real_mg_thread_start(fn, arg, stack, name);
}

void *mg_audio_dec_open_path(const char *path)
{
    assert(!strcmp(path, "/fake.wav"));
    pthread_mutex_lock(&lock);
    assert(!decoder_open);
    decoder_open = 1;
    decoder_value = 1000;
    pthread_mutex_unlock(&lock);
    return &decoder_open;
}
void *mg_audio_dec_open_fd(int fd, i64 offset, i64 length)
{ (void)fd; (void)offset; (void)length; abort(); }
void mg_audio_dec_info(void *dec, int *rate, int *channels, u32 *ms)
{ assert(dec == &decoder_open); *rate = MG_AUDIO_RATE; *channels = 1; *ms = 100000; }
int mg_audio_dec_read(void *dec, i16 *out, int frames)
{
    int i;
    i16 value;
    assert(dec == &decoder_open);
    pthread_mutex_lock(&lock);
    if (!decoder_open) read_after_close++;
    decoder_reads++;
    value = decoder_value;
    pthread_mutex_unlock(&lock);
    for (i = 0; i < frames; i++) out[i] = value;
    return frames;
}
void mg_audio_dec_seek(void *dec, i64 frame)
{
    assert(dec == &decoder_open);
    pthread_mutex_lock(&lock);
    assert(decoder_open);
    decoder_seek = frame;
    decoder_value = frame ? 12000 : 1000;
    pthread_mutex_unlock(&lock);
}
void mg_audio_dec_close(void *dec)
{
    assert(dec == &decoder_open);
    pthread_mutex_lock(&lock);
    assert(decoder_open);
    decoder_open = 0;
    decoder_closes++;
    pthread_mutex_unlock(&lock);
}

static bool MEGLER_CB output_open(void *user, int rate)
{ (void)user; assert(rate == MG_AUDIO_RATE); return true; }
static void MEGLER_CB output_write(void *user, const int16_t *samples, int frames)
{
    int value = samples[0];
    int i;
    (void)user;
    assert(frames == MG_AUDIO_CHUNK);
    pthread_mutex_lock(&lock);
    if (capture_queue) {
        for (i = 0; i < frames && queue_output_count < (int)MG_COUNT(queue_output); i++) {
            if (queue_output_count || samples[i * 2])
                queue_output[queue_output_count++] = samples[i * 2];
        }
    }
    if (value > 100) {
        if (!output_count || value < output_min) output_min = value;
        if (!output_count || value > output_max) output_max = value;
        output_count++;
    }
    pthread_mutex_unlock(&lock);
    mg_sleep_ns(10000000ull);
}

static void reset_output(void)
{
    pthread_mutex_lock(&lock);
    output_count = output_min = output_max = 0;
    pthread_mutex_unlock(&lock);
}

static void wait_output(int count)
{
    int i, got = 0;
    for (i = 0; i < 300; i++) {
        pthread_mutex_lock(&lock);
        got = output_count;
        pthread_mutex_unlock(&lock);
        if (got >= count) break;
        mg_sleep_ns(10000000ull);
    }
    assert(got >= count);
}

static void *symbol(const char *name)
{
    const mg_sym *s = mg_opensles_table();
    for (; s->name; s++) if (!strcmp(s->name, name)) return s->addr;
    assert(!"missing OpenSL symbol");
    return NULL;
}

static itf *interface(itf *object, const char *name)
{
    const void *const *iid = symbol(name);
    itf *result = NULL;
    assert(((get_interface)object->table[3])(object, *iid, (void **)&result) == 0);
    assert(result);
    return result;
}

static volatile i32 queue_callbacks, queue_errors;
static i16 queue_pcm[MG_AUDIO_CHUNK];

static void queue_done(itf *queue, void *context)
{
    int n = mg_atomic_add(&queue_callbacks, 1);
    (void)context;
    if (n < 5 && ((enqueue_fn)queue->table[0])(queue, queue_pcm, sizeof(queue_pcm)) != 0)
        mg_atomic_add(&queue_errors, 1);
}

static void test_queue_refill(itf *engine)
{
    const u32 locator[] = { 0x800007BDu, 1 };
    const u32 format[] = { 2, 1, 44100000, 16, 16, 4, 2 };
    const void *source[] = { locator, format };
    itf *player = NULL, *queue, *play;
    int i;
    for (i = 0; i < MG_AUDIO_CHUNK; i++) queue_pcm[i] = 8192;
    assert(((create_player)engine->table[2])(engine, &player, source, NULL, 0, NULL, NULL) == 0);
    queue = interface(player, "SL_IID_ANDROIDSIMPLEBUFFERQUEUE");
    play = interface(player, "SL_IID_PLAY");
    assert(((register_fn)queue->table[3])(queue, (mg_addr)queue_done, NULL) == 0);
    assert(((enqueue_fn)queue->table[0])(queue, queue_pcm, sizeof(queue_pcm)) == 0);
    reset_output();
    pthread_mutex_lock(&lock);
    capture_queue = true;
    pthread_mutex_unlock(&lock);
    assert(((set_state_fn)play->table[0])(play, 3) == 0);
    for (i = 0; i < 300 && mg_atomic_add(&queue_callbacks, 0) < 5; i++) mg_sleep_ns(10000000ull);
    assert(mg_atomic_add(&queue_callbacks, 0) == 5);
    assert(mg_atomic_add(&queue_errors, 0) == 0);
    wait_output(5);
    assert(((set_state_fn)play->table[0])(play, 1) == 0);
    pthread_mutex_lock(&lock);
    capture_queue = false;
    assert(queue_output_count == (int)MG_COUNT(queue_output));
    for (i = 0; i < queue_output_count; i++) assert(queue_output[i] == 8191);
    pthread_mutex_unlock(&lock);
    ((destroy_fn)player->table[6])(player);
    mg_sleep_ns(30000000ull);
}

static void test_gain_and_limiter(void)
{
    static i16 pcm[MG_AUDIO_CHUNK * 50];
    mg_voice *a, *b;
    int i;
    for (i = 0; i < (int)MG_COUNT(pcm); i++) pcm[i] = 16384;
    a = mg_voice_create(MG_AUDIO_RATE, 1, 16, false);
    assert(a);
    mg_voice_set_stream(a, 4);
    mg_audio_stream_gain(4, 0.25f);
    assert(mg_voice_enqueue(a, pcm, sizeof(pcm)));
    reset_output();
    mg_voice_set_playing(a, true);
    wait_output(6);
    mg_voice_set_playing(a, false);
    pthread_mutex_lock(&lock);
    assert(output_min >= 4094 && output_max <= 4096);
    pthread_mutex_unlock(&lock);
    mg_voice_destroy(a);
    mg_audio_stream_gain(4, 1.0f);
    mg_sleep_ns(30000000ull);

    for (i = 0; i < (int)MG_COUNT(pcm); i++) pcm[i] = 30000;
    a = mg_voice_create(MG_AUDIO_RATE, 1, 16, false);
    b = mg_voice_create(MG_AUDIO_RATE, 1, 16, false);
    assert(a && b);
    assert(mg_voice_enqueue(a, pcm, sizeof(pcm)));
    assert(mg_voice_enqueue(b, pcm, sizeof(pcm)));
    mg_voice_set_playing(a, true);
    mg_voice_set_playing(b, true);
    mg_sleep_ns(30000000ull);
    reset_output();
    wait_output(10);
    mg_voice_set_playing(a, false);
    mg_voice_set_playing(b, false);
    pthread_mutex_lock(&lock);
    assert(output_min > 30000 && output_max < 32767);
    assert(output_max - output_min <= 2);
    pthread_mutex_unlock(&lock);
    mg_voice_destroy(a);
    mg_voice_destroy(b);
    mg_sleep_ns(30000000ull);
}

static int prefetch_calls;
static void prefetch_done(itf *prefetch, void *context, u32 events)
{ (void)prefetch; (void)context; assert(events == 3); prefetch_calls++; }

static void test_file_player(itf *engine)
{
    const struct { u32 type; const char *path; } locator = { 1, "file:///fake.wav" };
    const u32 format[] = { 1 };
    const void *source[] = { &locator, format };
    itf *player = NULL, *play, *seek, *prefetch;
    u32 status = 0, duration = 0;
    u16 fill = 0;
    int reads;
    assert(((create_player)engine->table[2])(engine, &player, source, NULL, 0, NULL, NULL) == 0);
    play = interface(player, "SL_IID_PLAY");
    seek = interface(player, "SL_IID_SEEK");
    prefetch = interface(player, "SL_IID_PREFETCHSTATUS");
    assert(((u32 (*)(itf *, u32 *))play->table[2])(play, &duration) == 0 && duration == 100000);
    assert(((u32 (*)(itf *, u32 *))prefetch->table[0])(prefetch, &status) == 0 && status == 4);
    assert(((u32 (*)(itf *, u16 *))prefetch->table[1])(prefetch, &fill) == 0 && fill == 1000);
    assert(((register_fn)prefetch->table[2])(prefetch, (mg_addr)prefetch_done, NULL) == 0);
    assert(((set_state_fn)play->table[0])(play, 2) == 0);
    assert(prefetch_calls == 1);
    assert(((u32 (*)(itf *, u32, u32))seek->table[0])(seek, 500, 0) == 0);
    pthread_mutex_lock(&lock);
    assert(decoder_seek == MG_AUDIO_RATE / 2 && decoder_reads > 0);
    pthread_mutex_unlock(&lock);
    reset_output();
    assert(((set_state_fn)play->table[0])(play, 3) == 0);
    wait_output(5);
    assert(((set_state_fn)play->table[0])(play, 2) == 0);
    pthread_mutex_lock(&lock);
    assert(output_min > 6000 && output_max <= 12000);
    pthread_mutex_unlock(&lock);
    assert(prefetch_calls == 1);
    assert(((set_state_fn)play->table[0])(play, 1) == 0);
    pthread_mutex_lock(&lock);
    assert(decoder_seek == 0);
    pthread_mutex_unlock(&lock);
    ((destroy_fn)player->table[6])(player);
    pthread_mutex_lock(&lock);
    assert(!decoder_open && decoder_closes == 1);
    reads = decoder_reads;
    pthread_mutex_unlock(&lock);
    mg_sleep_ns(150000000ull);
    pthread_mutex_lock(&lock);
    assert(decoder_reads == reads && read_after_close == 0);
    pthread_mutex_unlock(&lock);

    mg_atomic_xchg(&fail_file_thread, 1);
    player = (itf *)(uintptr_t)1;
    assert(((create_player)engine->table[2])(engine, &player, source, NULL, 0, NULL, NULL) == 4);
    assert(player == NULL);
    mg_atomic_xchg(&fail_file_thread, 0);
    pthread_mutex_lock(&lock);
    assert(!decoder_open && decoder_closes == 2 && read_after_close == 0);
    pthread_mutex_unlock(&lock);
}

int main(void)
{
    u32 (*create_engine)(itf **, u32, const void *, u32, const void *, const void *);
    itf *object = NULL, *engine;
    config.audio.open = output_open;
    config.audio.write = output_write;
    create_engine = (u32 (*)(itf **, u32, const void *, u32, const void *, const void *))symbol("slCreateEngine");
    assert(create_engine(&object, 0, NULL, 0, NULL, NULL) == 0);
    engine = interface(object, "SL_IID_ENGINE");
    test_queue_refill(engine);
    test_gain_and_limiter();
    test_file_player(engine);
    ((destroy_fn)object->table[6])(object);
    puts("audio/OpenSL host tests passed");
    return 0;
}
