#include "../../include/megler.h"
#include "../../src/bionic/mg_bionic.h"
#include "../../src/mg_core.h"
#include "../../src/run/mg_run.h"

#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>

typedef struct { const void *const *table; } itf;
typedef u32 (*get_interface)(itf *, const void *, void **);
typedef void (*destroy_object)(itf *);
typedef u32 (*create_recorder)(itf *, itf **, const void *, const void *, u32, const void *, const void *);
typedef u32 (*enqueue_buffer)(itf *, void *, u32);
typedef u32 (*register_callback)(itf *, mg_addr, void *);
typedef u32 (*set_record_state)(itf *, u32);

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int callbacks, starts, stops;
static megler_run_config config;

const megler_run_config *__wrap_mg_run_config(void) { return &config; }

static bool MEGLER_CB start_microphone(void *user, int rate, int channels)
{
    int16_t samples[80];
    int i;
    (void)user;
    assert(rate == 8000 && channels == 1);
    for (i = 0; i < 80; i++) samples[i] = (int16_t)(i + 1);
    pthread_mutex_lock(&lock);
    starts++;
    pthread_mutex_unlock(&lock);
    megler_microphone_push(samples, 80);
    return true;
}

static void MEGLER_CB stop_microphone(void *user)
{
    (void)user;
    pthread_mutex_lock(&lock);
    stops++;
    pthread_mutex_unlock(&lock);
}

static void on_buffer(itf *queue, void *context)
{
    (void)queue;
    (void)context;
    pthread_mutex_lock(&lock);
    callbacks++;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&lock);
}

int main(void)
{
    u32 (*create_engine)(itf **, u32, const void *, u32, const void *, const void *);
    const void *const *iid_engine, *const *iid_record, *const *iid_queue;
    const u32 source_locator[] = {3, 1, 0, 0};
    const u32 queue_locator[] = {0x800007BDu, 1};
    const u32 format[] = {2, 1, 8000000, 16, 16, 4, 2};
    const void *source[] = {source_locator, NULL};
    const void *sink[] = {queue_locator, format};
    itf *object = NULL, *engine = NULL, *recorder = NULL, *record = NULL, *queue = NULL;
    int16_t samples[80] = {0}, extra[80] = {0};
    struct timespec deadline;
    int i;

    config.microphone.start = start_microphone;
    config.microphone.stop = stop_microphone;
    assert(mg_core_init());
    create_engine = (u32 (*)(itf **, u32, const void *, u32, const void *, const void *))mg_bionic_find("slCreateEngine");
    iid_engine = mg_bionic_find("SL_IID_ENGINE");
    iid_record = mg_bionic_find("SL_IID_RECORD");
    iid_queue = mg_bionic_find("SL_IID_ANDROIDSIMPLEBUFFERQUEUE");
    assert(create_engine && iid_engine && iid_record && iid_queue);
    assert(create_engine(&object, 0, NULL, 0, NULL, NULL) == 0 && object);
    assert(((get_interface)object->table[3])(object, *iid_engine, (void **)&engine) == 0);
    assert(((create_recorder)engine->table[3])(engine, &recorder, source, sink, 0, NULL, NULL) == 0);
    assert(recorder);
    assert(((get_interface)recorder->table[3])(recorder, *iid_record, (void **)&record) == 0);
    assert(((get_interface)recorder->table[3])(recorder, *iid_queue, (void **)&queue) == 0);
    assert(((register_callback)queue->table[3])(queue, (mg_addr)on_buffer, NULL) == 0);
    assert(((enqueue_buffer)queue->table[0])(queue, samples, sizeof(samples)) == 0);
    assert(((enqueue_buffer)queue->table[0])(queue, extra, sizeof(extra)) == 7);
    assert(((set_record_state)record->table[0])(record, 3) == 0);

    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += 3;
    pthread_mutex_lock(&lock);
    while (!callbacks && pthread_cond_timedwait(&changed, &lock, &deadline) == 0) {}
    assert(callbacks == 1 && starts == 1);
    pthread_mutex_unlock(&lock);
    for (i = 0; i < 80; i++) assert(samples[i] == i + 1);
    assert(((set_record_state)record->table[0])(record, 1) == 0);
    ((destroy_object)recorder->table[6])(recorder);
    ((destroy_object)object->table[6])(object);
    pthread_mutex_lock(&lock);
    assert(stops == 1 && callbacks == 1);
    pthread_mutex_unlock(&lock);
    puts("OpenSL ES recorder: PCM capture and queue passed");
    return 0;
}
