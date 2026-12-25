#include <assert.h>
#include <pthread.h>
#include <stdarg.h>

#include "../../src/drivers/mg_java_media.c"

static pthread_mutex_t test_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 fake_time = 1;
static int logged_frames;
static double logged_rate;

void mg_lock_acquire(mg_lock *lock) { (void)lock; assert(!pthread_mutex_lock(&test_lock)); }
void mg_lock_release(mg_lock *lock) { (void)lock; assert(!pthread_mutex_unlock(&test_lock)); }
u64 mg_time_monotonic_ns(void) { return fake_time; }
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { return __atomic_exchange_n(p, value, __ATOMIC_SEQ_CST); }
void mg_log(int level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    if (!strstr(fmt, "10 s:")) return;
    va_start(ap, fmt);
    logged_frames = va_arg(ap, int);
    logged_rate = va_arg(ap, double);
    va_end(ap);
}

static bool codec_limits(void *user, int kind, megler_codec_limits *limits)
{
    (void)user;
    limits->hardware = kind == MEGLER_CODEC_H264;
    return true;
}

static void *worker(void *unused)
{
    int i;
    (void)unused;
    assert(!mg_java_media_video_draw_active());
    mg_java_media_video_draw_begin();
    mg_java_media_video_draw_begin();
    mg_java_media_video_draw_end();
    assert(mg_java_media_video_draw_active());
    for (i = 0; i < 1000; i++) shown_count();
    mg_java_media_video_draw_end();
    assert(!mg_java_media_video_draw_active());
    return NULL;
}

int main(void)
{
    pthread_t threads[4];
    int i;
    mg_java_media_video_draw_begin();
    for (i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, worker, NULL));
    for (i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    assert(mg_java_media_video_draw_active());
    mg_java_media_video_draw_end();
    assert(!mg_java_media_video_draw_active());
    fake_time += 10000000000ull;
    shown_count();
    assert(logged_frames == 4001);
    assert(logged_rate > 400.0 && logged_rate < 400.2);
    assert(g_shown_frames == 0);
    assert(mg_mcodec_gpu_decodes(MEGLER_CODEC_H264) == -1);
    g_host.limits = codec_limits;
    assert(mg_mcodec_gpu_decodes(MEGLER_CODEC_H264) == 1);
    assert(mg_mcodec_gpu_decodes(MEGLER_CODEC_H265) == 0);
    assert(mg_mcodec_gpu_decodes(MEGLER_CODEC_AAC) == -1);
    return 0;
}
