#include "../../src/drivers/mg_java.c"
#include "../../src/ndk/mg_mic.c"
#include <assert.h>
#include <stdarg.h>

static pthread_mutex_t waiting_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t waiting_cond = PTHREAD_COND_INITIALIZER;
static bool waiting;
static bool start_waiting, release_start, stop_entered, stop_returned;

void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_lock_acquire(mg_lock *l) { pthread_mutex_lock(&l->m); }
void mg_lock_release(mg_lock *l) { pthread_mutex_unlock(&l->m); }
void mg_lock_init(mg_lock *l) { pthread_mutex_init(&l->m, NULL); }
void mg_cond_init(mg_cond *c) { pthread_cond_init(&c->c, NULL); c->monotonic = false; }
void mg_cond_broadcast(mg_cond *c) { pthread_cond_broadcast(&c->c); }
bool mg_cond_wait_ns(mg_cond *c, mg_lock *l, u64 ns)
{
    struct timespec t;
    pthread_mutex_lock(&waiting_lock);
    waiting = true;
    pthread_cond_signal(&waiting_cond);
    pthread_mutex_unlock(&waiting_lock);
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += (time_t)(ns / 1000000000ull);
    t.tv_nsec += (long)(ns % 1000000000ull);
    if (t.tv_nsec >= 1000000000l) { ++t.tv_sec; t.tv_nsec -= 1000000000l; }
    return pthread_cond_timedwait(&c->c, &l->m, &t) == 0;
}

static int starts, stops;
static bool MEGLER_CB start(void *user, int rate, int channels)
{
    (void)user; (void)rate; (void)channels;
    ++starts;
    if (starts == 2) {
        const int16_t samples[] = {7, 8};
        megler_microphone_push(samples, 1);
    } else if (starts == 3) {
        pthread_mutex_lock(&waiting_lock);
        start_waiting = true;
        pthread_cond_broadcast(&waiting_cond);
        while (!release_start) pthread_cond_wait(&waiting_cond, &waiting_lock);
        pthread_mutex_unlock(&waiting_lock);
    }
    return true;
}
static void MEGLER_CB stop(void *user)
{
    const int16_t old_sample = 42;
    (void)user;
    ++stops;
    megler_microphone_push(&old_sample, 1);
}

static void start_record(int channels)
{
    mg_jvalue args[2] = {{0}, {0}};
    mg_jcall call = {0};
    args[0].i = 8000;
    args[1].i = channels;
    call.args = args;
    Native_micStart(&call);
    assert(call.ret.z);
}

static void *read_record(void *context)
{
    mg_jcall *call = context;
    Native_micRead(call);
    return NULL;
}

static void *start_blocked_record(void *context)
{
    (void)context;
    start_record(1);
    return NULL;
}

static void *stop_blocked_record(void *context)
{
    mg_jcall call = {0};
    (void)context;
    pthread_mutex_lock(&waiting_lock);
    stop_entered = true;
    pthread_cond_broadcast(&waiting_cond);
    pthread_mutex_unlock(&waiting_lock);
    Native_micStop(&call);
    pthread_mutex_lock(&waiting_lock);
    stop_returned = true;
    pthread_cond_broadcast(&waiting_cond);
    pthread_mutex_unlock(&waiting_lock);
    return NULL;
}

int main(void)
{
    megler_run_config config = {0};
    mg_jcall call = {0};
    int16_t sample = 0;
    mg_jobj array = {0};
    mg_jvalue args[4] = {{0}, {0}, {0}, {0}};
    mg_jcall read_call = {0};
    pthread_t reader, starter, stopper;
    struct timespec deadline;
    u32 stopped_token;
    config.microphone.start = start;
    config.microphone.stop = stop;
    J.config = &config;
    start_record(1);
    assert(starts == 1 && stops == 0);
    array.u.arr.data = &sample;
    array.u.arr.len = 1;
    args[0].l = &array;
    args[2].i = 1;
    args[3].z = true;
    read_call.args = args;
    assert(pthread_create(&reader, NULL, read_record, &read_call) == 0);
    pthread_mutex_lock(&waiting_lock);
    while (!waiting) pthread_cond_wait(&waiting_cond, &waiting_lock);
    pthread_mutex_unlock(&waiting_lock);
    start_record(2);
    assert(pthread_join(reader, NULL) == 0);
    assert(read_call.ret.i == 0);
    assert(starts == 2 && stops == 1 && MIC.channels == 2 && MIC.count == 2);
    stopped_token = g_mic;
    Native_micStop(&call);
    assert(stops == 2 && !MIC.on && MIC.count == 2);
    assert(mg_mic_read(stopped_token, &sample, 1, false) == 0);
    Native_micStop(&call);
    assert(stops == 2);

    assert(pthread_create(&starter, NULL, start_blocked_record, NULL) == 0);
    pthread_mutex_lock(&waiting_lock);
    while (!start_waiting) pthread_cond_wait(&waiting_cond, &waiting_lock);
    pthread_mutex_unlock(&waiting_lock);
    assert(pthread_create(&stopper, NULL, stop_blocked_record, NULL) == 0);
    pthread_mutex_lock(&waiting_lock);
    while (!stop_entered) pthread_cond_wait(&waiting_cond, &waiting_lock);
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += 200000000;
    if (deadline.tv_nsec >= 1000000000) { deadline.tv_sec++; deadline.tv_nsec -= 1000000000; }
    while (!stop_returned && pthread_cond_timedwait(&waiting_cond, &waiting_lock, &deadline) == 0) {}
    assert(!stop_returned);
    release_start = true;
    pthread_cond_broadcast(&waiting_cond);
    pthread_mutex_unlock(&waiting_lock);
    assert(pthread_join(starter, NULL) == 0);
    assert(pthread_join(stopper, NULL) == 0);
    assert(starts == 3 && stops == 3 && !MIC.on && g_mic == 0);
    free(MIC.ring);
    return 0;
}
