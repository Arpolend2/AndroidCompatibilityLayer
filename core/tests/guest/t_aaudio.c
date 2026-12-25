/*
 * AAudio as an app that decodes its own sound uses it: libaaudio.so opened by
 * name and its functions looked up, as Spotify's native core does; and the
 * OpenSL ES way its Oboe takes where AAudio is not chosen. Run by
 * core/tests/mg_tests.c, which reads the results t_aaudio_run and
 * t_opensl_oboe_run fill in.
 */
#include <stdint.h>

void *dlopen(const char *, int);
void *dlsym(void *, const char *);
int usleep(unsigned);
int strcmp(const char *, const char *);

typedef struct AAudioStreamBuilder AAudioStreamBuilder;
typedef struct AAudioStream AAudioStream;
typedef int32_t (*data_cb_t)(AAudioStream *, void *, void *, int32_t);

static int32_t (*createStreamBuilder)(AAudioStreamBuilder **);
static void (*setSampleRate)(AAudioStreamBuilder *, int32_t);
static void (*setChannelCount)(AAudioStreamBuilder *, int32_t);
static void (*setFormat)(AAudioStreamBuilder *, int32_t);
static void (*setDirection)(AAudioStreamBuilder *, int32_t);
static void (*setDataCallback)(AAudioStreamBuilder *, data_cb_t, void *);
static int32_t (*openStream)(AAudioStreamBuilder *, AAudioStream **);
static int32_t (*deleteBuilder)(AAudioStreamBuilder *);
static int32_t (*requestStart)(AAudioStream *);
static int32_t (*requestStop)(AAudioStream *);
static int32_t (*requestPause)(AAudioStream *);
static int32_t (*requestFlush)(AAudioStream *);
static int32_t (*closeStream)(AAudioStream *);
static int32_t (*getState)(AAudioStream *);
static int32_t (*waitForStateChange)(AAudioStream *, int32_t, int32_t *, int64_t);
static int32_t (*writeStream)(AAudioStream *, const void *, int32_t, int64_t);
static int32_t (*getFramesPerBurst)(AAudioStream *);
static int32_t (*getSampleRate)(AAudioStream *);
static int32_t (*getFormat)(AAudioStream *);
static int64_t (*getFramesWritten)(AAudioStream *);
static int64_t (*getFramesRead)(AAudioStream *);
static int32_t (*getTimestamp)(AAudioStream *, int32_t, int64_t *, int64_t *);
static const char *(*resultToText)(int32_t);

static volatile int g_calls, g_stop_after;
static volatile int g_wrong_frames;

static int32_t fill(AAudioStream *stream, void *user, void *data, int32_t frames)
{
    float *out = (float *)data;
    int32_t i;
    (void)user;
    if (frames != getFramesPerBurst(stream)) g_wrong_frames++;
    for (i = 0; i < frames * 2; i++) out[i] = 0.25f;
    g_calls++;
    return g_stop_after && g_calls >= g_stop_after ? 1 : 0;   /* AAUDIO_CALLBACK_RESULT_STOP */
}

#define LOOK(var, name) (var = (__typeof__(var))dlsym(lib, name)) != 0

static AAudioStream *open_with(int32_t rate, int32_t channels, int32_t format, int32_t direction, data_cb_t cb, int32_t *result)
{
    AAudioStreamBuilder *b = 0;
    AAudioStream *s = 0;
    createStreamBuilder(&b);
    setSampleRate(b, rate);
    setChannelCount(b, channels);
    setFormat(b, format);
    setDirection(b, direction);
    if (cb) setDataCallback(b, cb, 0);
    *result = openStream(b, &s);
    deleteBuilder(b);
    return s;
}

/*
 * r[0]  every function was found                    r[1]  the callback stream opened (0)
 * r[2]  its burst in frames                         r[3]  its rate and format: 48000 * 10 + 2 (float)
 * r[4]  the state after start and waiting (4)       r[5]  callbacks in 300 ms
 * r[6]  callbacks of another size than the burst    r[7]  frames read, more than 0
 * r[8]  getTimestamp while started (0)              r[9]  the state after stop (10)
 * r[10] callbacks after stop, in 100 ms             r[11] the written stream: frames taken of 22050
 * r[12] milliseconds that took                      r[13] a full stream written with no wait: frames taken
 * r[14] an input stream's open (-889)               r[15] a 24-bit packed one's (-883)
 * r[16] a callback stream that stops itself: its state (10) r[17] its callbacks (3)
 * r[18] pause, flush, start and stop of the written stream, all 0, summed
 * r[19] resultToText(-885) is "AAUDIO_ERROR_TIMEOUT"
 */
int t_aaudio_run(int *r)
{
    void *lib = dlopen("libaaudio.so", 0);
    AAudioStream *s;
    int32_t res, next = 0;
    int64_t frame = 0, when = 0;
    static int16_t pcm[22050];
    int i, before;
    for (i = 0; i < 20; i++) r[i] = -1;
    if (!lib) return 0;
    r[0] = LOOK(createStreamBuilder, "AAudio_createStreamBuilder") && LOOK(setSampleRate, "AAudioStreamBuilder_setSampleRate") &&
           LOOK(setChannelCount, "AAudioStreamBuilder_setChannelCount") && LOOK(setFormat, "AAudioStreamBuilder_setFormat") &&
           LOOK(setDirection, "AAudioStreamBuilder_setDirection") && LOOK(setDataCallback, "AAudioStreamBuilder_setDataCallback") &&
           LOOK(openStream, "AAudioStreamBuilder_openStream") && LOOK(deleteBuilder, "AAudioStreamBuilder_delete") &&
           LOOK(requestStart, "AAudioStream_requestStart") && LOOK(requestStop, "AAudioStream_requestStop") &&
           LOOK(requestPause, "AAudioStream_requestPause") && LOOK(requestFlush, "AAudioStream_requestFlush") &&
           LOOK(closeStream, "AAudioStream_close") && LOOK(getState, "AAudioStream_getState") &&
           LOOK(waitForStateChange, "AAudioStream_waitForStateChange") && LOOK(writeStream, "AAudioStream_write") &&
           LOOK(getFramesPerBurst, "AAudioStream_getFramesPerBurst") && LOOK(getSampleRate, "AAudioStream_getSampleRate") &&
           LOOK(getFormat, "AAudioStream_getFormat") && LOOK(getFramesWritten, "AAudioStream_getFramesWritten") &&
           LOOK(getFramesRead, "AAudioStream_getFramesRead") && LOOK(getTimestamp, "AAudioStream_getTimestamp") &&
           LOOK(resultToText, "AAudio_convertResultToText");
    if (!r[0]) return 0;

    /* A callback stream: stereo float at 48 kHz. */
    s = open_with(48000, 2, 2, 0, fill, &res);
    r[1] = res;
    if (!s) return 0;
    r[2] = getFramesPerBurst(s);
    r[3] = getSampleRate(s) * 10 + getFormat(s);
    requestStart(s);
    waitForStateChange(s, 3, &next, 100000000);      /* STARTING: it is already past it */
    r[4] = next;
    usleep(300000);
    r[5] = g_calls;
    r[6] = g_wrong_frames;
    r[7] = getFramesRead(s) > 0;
    r[8] = getTimestamp(s, 1, &frame, &when);
    requestStop(s);
    r[9] = getState(s);
    before = g_calls;
    usleep(100000);
    r[10] = g_calls - before;
    closeStream(s);

    /* A written stream: a second of mono 16-bit at 22050 Hz, taken as fast as it plays. */
    s = open_with(22050, 1, 1, 0, 0, &res);
    if (s) {
        uint64_t t0, t1;
        struct { long s, ns; } ts;
        extern int clock_gettime(int, void *);
        for (i = 0; i < 22050; i++) pcm[i] = (int16_t)(i * 64);
        requestStart(s);
        clock_gettime(1, &ts);
        t0 = (uint64_t)ts.s * 1000 + (uint64_t)ts.ns / 1000000;
        r[11] = writeStream(s, pcm, 22050, 3000000000LL);
        clock_gettime(1, &ts);
        t1 = (uint64_t)ts.s * 1000 + (uint64_t)ts.ns / 1000000;
        r[12] = (int)(t1 - t0);
        /* Paused, it plays nothing: once what it holds is full, a write that does not wait takes nothing more. */
        r[18] = requestPause(s);
        writeStream(s, pcm, 22050, 0);
        r[13] = writeStream(s, pcm, 22050, 0);
        r[18] += requestFlush(s) + requestStart(s) + requestStop(s);
        closeStream(s);
    }

    open_with(48000, 2, 1, 1, 0, &res);               /* AAUDIO_DIRECTION_INPUT */
    r[14] = res;
    open_with(48000, 2, 3, 0, 0, &res);               /* AAUDIO_FORMAT_PCM_I24_PACKED */
    r[15] = res;

    /* A callback that says stop on its third call. */
    g_calls = 0;
    g_stop_after = 3;
    s = open_with(48000, 2, 2, 0, fill, &res);
    if (s) {
        requestStart(s);
        usleep(200000);
        r[16] = getState(s);
        r[17] = g_calls;
        closeStream(s);
    }
    r[19] = !strcmp(resultToText(-885), "AAUDIO_ERROR_TIMEOUT");
    return 1;
}

/*
 * OpenSL ES as Oboe 1.9's AudioOutputStreamOpenSLES drives it on an Android of API 28 or later, which is Spotify's way where
 * its native code is told 28 (under ART): libOpenSLES.so opened by name and slCreateEngine and the interface IDs looked up
 * in it (EngineOpenSLES::linkOpenSLES); a stereo float player of 44.1 kHz on a queue of two buffers, its configuration asked
 * for as required; the performance mode and the stream type set before Realize and the mode asked back after it
 * (updateStreamParameters: from API 28 on, a failure there ends the stream's open); then one buffer given at the start and
 * one from each callback (requestStart, processBufferCallback), the play state set, stopped and the queue cleared, and the
 * player paused and destroyed (close).
 */
typedef const struct SLObjectItf_ *const *SLObjectItf;
struct SLObjectItf_ {
    uint32_t (*Realize)(SLObjectItf, uint32_t);
    uint32_t (*Resume)(SLObjectItf, uint32_t);
    uint32_t (*GetState)(SLObjectItf, uint32_t *);
    uint32_t (*GetInterface)(SLObjectItf, const void *, void *);
    void *RegisterCallback, *AbortAsyncOperation;
    void (*Destroy)(SLObjectItf);
};
typedef const struct SLEngineItf_ *const *SLEngineItf;
struct SLEngineItf_ {
    void *CreateLEDDevice, *CreateVibraDevice;
    uint32_t (*CreateAudioPlayer)(SLEngineItf, SLObjectItf *, void *, void *, uint32_t, const void *, const uint32_t *);
    void *CreateAudioRecorder, *CreateMidiPlayer, *CreateListener, *Create3DGroup;
    uint32_t (*CreateOutputMix)(SLEngineItf, SLObjectItf *, uint32_t, const void *, const uint32_t *);
};
typedef const struct SLPlayItf_ *const *SLPlayItf;
struct SLPlayItf_ {
    uint32_t (*SetPlayState)(SLPlayItf, uint32_t);
    uint32_t (*GetPlayState)(SLPlayItf, uint32_t *);
    uint32_t (*GetDuration)(SLPlayItf, uint32_t *);
    uint32_t (*GetPosition)(SLPlayItf, uint32_t *);
};
typedef const struct SLQueueItf_ *const *SLQueueItf;
typedef struct { uint32_t count, index; } sl_queue_state;
struct SLQueueItf_ {
    uint32_t (*Enqueue)(SLQueueItf, const void *, uint32_t);
    uint32_t (*Clear)(SLQueueItf);
    uint32_t (*GetState)(SLQueueItf, sl_queue_state *);
    uint32_t (*RegisterCallback)(SLQueueItf, void (*)(SLQueueItf, void *), void *);
};
typedef const struct SLConfigItf_ *const *SLConfigItf;
struct SLConfigItf_ {
    uint32_t (*SetConfiguration)(SLConfigItf, const char *, const void *, uint32_t);
    uint32_t (*GetConfiguration)(SLConfigItf, const char *, uint32_t *, void *);
};

enum { SL_FRAMES = 192 };
static float g_sl_buf[2][SL_FRAMES * 2];
static volatile int g_sl_calls, g_sl_index, g_sl_failed, g_sl_slow, g_sl_inside;

/* Oboe's processBufferCallback: the app's callback fills the next of its buffers, which is queued. (g_sl_slow: it takes 30 ms.) */
static void sl_fill(SLQueueItf queue, void *context)
{
    float *b = g_sl_buf[g_sl_index];
    int i;
    (void)context;
    if (g_sl_slow) {
        g_sl_inside = 1;
        usleep(30000);
    }
    for (i = 0; i < SL_FRAMES * 2; i++) b[i] = 0.25f;
    g_sl_index ^= 1;
    if ((*queue)->Enqueue(queue, b, sizeof(g_sl_buf[0])) != 0) g_sl_failed++;
    g_sl_calls++;
    g_sl_inside = 0;
}

/*
 * r[0]  libOpenSLES.so opened, slCreateEngine and the IDs found (1)     r[1]  the step of the stream's open that failed (0)
 * r[2]  the performance mode's size, asked with no value (4)           r[3]  the stream type told back (3, media)
 * r[4]  the mode asked with 2 bytes of room (7, buffer insufficient)   r[5]  a key a player does not have (2)
 * r[6]  a performance mode that is none (2)                            r[7]  buffers queued at the start (0)
 * r[8]  SetPlayState(PLAYING) (0)                                       r[9]  callbacks in 300 ms
 * r[10] Enqueues refused (0)                                            r[11] the position moved on (1)
 * r[12] callbacks after the stop, in 100 ms                             r[13] buffers queued after the stop and Clear (0)
 * r[14] destroyed while playing, inside a callback of 30 ms: still inside it when Destroy returned (0, as Android's waits)
 * r[15] callbacks begun after Destroy returned, in 100 ms (0)
 */
#define SL_STEP(n, ok) do { if (!r[1] && !(ok)) r[1] = (n); } while (0)
int t_opensl_oboe_run(int *r)
{
    void *lib = dlopen("libOpenSLES.so", 2);
    uint32_t (*create)(SLObjectItf *, uint32_t, const void *, uint32_t, const void *, const uint32_t *) = 0;
    const void *const *iid_engine = 0, *const *iid_play = 0, *const *iid_queue = 0, *const *iid_simple = 0, *const *iid_config = 0;
    SLObjectItf engine_object = 0, mix = 0, player = 0;
    SLEngineItf engine = 0;
    SLPlayItf play = 0;
    SLQueueItf queue = 0;
    SLConfigItf config = 0;
    sl_queue_state st;
    const void *ids[2];
    uint32_t required[2] = { 1, 1 }, mode = 3, type = 3, told = 0, size = 0, ms = 0;
    /* SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE of two; SL_ANDROID_DATAFORMAT_PCM_EX: stereo, 44.1 kHz in millihertz, 32 bits in
       32, front left and right, little-endian, float; SL_DATALOCATOR_OUTPUTMIX and the mix, a pointer after a 32-bit type */
    uint32_t locator[2] = { 0x800007BDu, 2 }, format[8] = { 4, 2, 44100000, 32, 32, 3, 2, 3 };
    struct { uint32_t type; SLObjectItf mix; } out_locator = { 4, 0 };
    void *source[2], *sink[2];
    int i, before;
    for (i = 0; i < 16; i++) r[i] = -1;
    r[1] = 0;
    if (!lib) return 0;
    r[0] = LOOK(create, "slCreateEngine") && LOOK(iid_engine, "SL_IID_ENGINE") && LOOK(iid_play, "SL_IID_PLAY") &&
           LOOK(iid_queue, "SL_IID_BUFFERQUEUE") && LOOK(iid_simple, "SL_IID_ANDROIDSIMPLEBUFFERQUEUE") &&
           LOOK(iid_config, "SL_IID_ANDROIDCONFIGURATION");
    if (!r[0]) return 0;
    source[0] = locator;
    source[1] = format;
    sink[0] = &out_locator;
    sink[1] = 0;
    ids[0] = *iid_queue;
    ids[1] = *iid_config;
    SL_STEP(1, create(&engine_object, 0, 0, 0, 0, 0) == 0 && engine_object);
    SL_STEP(2, (*engine_object)->Realize(engine_object, 0) == 0);
    SL_STEP(3, (*engine_object)->GetInterface(engine_object, *iid_engine, &engine) == 0 && engine);
    SL_STEP(4, (*engine)->CreateOutputMix(engine, &mix, 0, 0, 0) == 0 && mix);
    SL_STEP(5, (*mix)->Realize(mix, 0) == 0);
    out_locator.mix = mix;
    SL_STEP(6, (*engine)->CreateAudioPlayer(engine, &player, source, sink, 2, ids, required) == 0 && player);
    SL_STEP(7, (*player)->GetInterface(player, *iid_config, &config) == 0 && config);
    SL_STEP(8, (*config)->SetConfiguration(config, "androidPerformanceMode", &mode, sizeof(mode)) == 0);
    SL_STEP(9, (*config)->SetConfiguration(config, "androidPlaybackStreamType", &type, sizeof(type)) == 0);
    SL_STEP(10, (*player)->Realize(player, 0) == 0);
    SL_STEP(11, (*player)->GetInterface(player, *iid_play, &play) == 0 && play);
    SL_STEP(12, (*player)->GetInterface(player, *iid_simple, &queue) == 0 && queue);
    SL_STEP(13, (*queue)->RegisterCallback(queue, sl_fill, 0) == 0);
    size = sizeof(told);
    SL_STEP(14, (*config)->GetConfiguration(config, "androidPerformanceMode", &size, &told) == 0 && told == 3 && size == 4);
    if (r[1]) return 1;
    size = 0;
    r[2] = (*config)->GetConfiguration(config, "androidPerformanceMode", &size, 0) == 0 ? (int)size : -2;
    size = sizeof(told);
    told = 99;
    r[3] = (*config)->GetConfiguration(config, "androidPlaybackStreamType", &size, &told) == 0 ? (int)told : -2;
    size = 2;
    r[4] = (int)(*config)->GetConfiguration(config, "androidPerformanceMode", &size, &told);
    size = sizeof(told);
    r[5] = (int)(*config)->GetConfiguration(config, "androidRecordingPreset", &size, &told);
    mode = 9;
    r[6] = (int)(*config)->SetConfiguration(config, "androidPerformanceMode", &mode, sizeof(mode));

    /* requestStart: the queue empty, one buffer given, then playing. */
    st.count = 99;
    (*queue)->GetState(queue, &st);
    r[7] = (int)st.count;
    sl_fill(queue, 0);
    g_sl_calls = 0;
    r[8] = (int)(*play)->SetPlayState(play, 3);
    usleep(300000);
    r[9] = g_sl_calls;
    r[10] = g_sl_failed;
    (*play)->GetPosition(play, &ms);
    r[11] = ms > 0;
    /* requestStop: stopped, then the queue cleared; close: paused, and the objects destroyed. */
    (*play)->SetPlayState(play, 1);
    (*queue)->Clear(queue);
    before = g_sl_calls;
    usleep(100000);
    r[12] = g_sl_calls - before;
    st.count = 99;
    (*queue)->GetState(queue, &st);
    r[13] = (int)st.count;
    /* Played again, and destroyed while its callback runs (Oboe's close pauses first; Spotify's streams end so as it plays). */
    sl_fill(queue, 0);
    g_sl_slow = 1;
    (*play)->SetPlayState(play, 3);
    for (i = 0; i < 100 && !g_sl_inside; i++) usleep(10000);
    (*player)->Destroy(player);
    r[14] = g_sl_inside;
    before = g_sl_calls;
    usleep(100000);
    r[15] = g_sl_calls - before - (r[14] ? 1 : 0);
    g_sl_slow = 0;
    (*mix)->Destroy(mix);
    (*engine_object)->Destroy(engine_object);
    return 1;
}
