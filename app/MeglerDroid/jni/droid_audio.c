/*
 * megler_audio_host on an Android device: the core's mix, 16-bit stereo ten milliseconds at a time, played by OpenSL ES
 * (Android 2.3 and later) from a ring of 200 ms. write() waits while more than 50 ms is waiting, as the contract asks;
 * the player's callback takes 10 ms each time and plays silence for what has not come (the app was slow, or paused).
 *
 * Out of sight (the activity paused: another app in front, the screen off) the player plays on, as Android plays an app's
 * sound in the background: it rests only once the app has been silent for 3 s there (g_idle: the player paused, what
 * comes let go of), and plays again with the first sound that is not silence. It was paused with the activity, and VK's
 * music stopped as soon as the screen went off or another app came in front.
 */
#include "droid_shell.h"

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <time.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_room = PTHREAD_COND_INITIALIZER;
static SLObjectItf g_engine_obj, g_mix, g_player_obj;
static SLPlayItf g_play;
static SLAndroidSimpleBufferQueueItf g_queue;
static int g_rate;
static int16_t *g_ring;          /* g_ring_frames stereo frames */
static int g_ring_frames, g_read, g_fill;
static int16_t *g_chunks[2];     /* what the player is playing and what it plays next */
static int g_chunk_frames, g_chunk_next;
static bool g_paused;            /* the activity is paused: out of sight */
static bool g_idle;              /* the player rests: out of sight and silent for IDLE_MS */
static int64_t g_heard_ms;       /* when the app's sound was last not silence */
#define IDLE_MS 3000

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* The player to rest or to play, as `rest` says: with g_lock held, what changes (-1 nothing), for apply_rest once it is let go. */
static int set_rest(bool rest)
{
    if (rest == g_idle) return -1;
    g_idle = rest;
    if (rest) g_fill = 0;
    return rest ? 1 : 0;
}

/* (Without g_lock: the player's own thread takes it in on_played.) */
static void apply_rest(int change)
{
    if (change < 0) return;
    if (g_play) (*g_play)->SetPlayState(g_play, change ? SL_PLAYSTATE_PAUSED : SL_PLAYSTATE_PLAYING);
    droid_info("audio: %s", change ? "out of sight and silent for 3 s: the player rests" : "the player plays again");
}

/* With g_lock held: the next chunk out of the ring, silence for what it lacks. */
static void take(int16_t *to, int frames)
{
    int done = 0;
    while (done < frames && g_fill > 0) {
        int n = frames - done, upto = g_ring_frames - g_read;
        if (n > g_fill) n = g_fill;
        if (n > upto) n = upto;
        memcpy(to + done * 2, g_ring + g_read * 2, (size_t)n * 4);
        g_read = (g_read + n) % g_ring_frames;
        g_fill -= n;
        done += n;
    }
    if (done < frames) memset(to + done * 2, 0, (size_t)(frames - done) * 4);
}

static void on_played(SLAndroidSimpleBufferQueueItf queue, void *context)
{
    int16_t *chunk;
    (void)context;
    pthread_mutex_lock(&g_lock);
    chunk = g_chunks[g_chunk_next];
    g_chunk_next ^= 1;
    take(chunk, g_chunk_frames);
    pthread_cond_broadcast(&g_room);
    pthread_mutex_unlock(&g_lock);
    (*queue)->Enqueue(queue, chunk, (SLuint32)g_chunk_frames * 4);
}

static void close_all(void)
{
    if (g_player_obj) (*g_player_obj)->Destroy(g_player_obj);
    if (g_mix) (*g_mix)->Destroy(g_mix);
    if (g_engine_obj) (*g_engine_obj)->Destroy(g_engine_obj);
    g_player_obj = g_mix = g_engine_obj = NULL;
    g_play = NULL;
    g_queue = NULL;
}

static bool MEGLER_CB audio_open(void *user, int rate)
{
    SLEngineItf engine;
    SLDataLocator_AndroidSimpleBufferQueue loc = { SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 2 };
    SLDataFormat_PCM pcm;
    SLDataSource source;
    SLDataLocator_OutputMix out_loc;
    SLDataSink sink;
    const SLInterfaceID ids[1] = { SL_IID_ANDROIDSIMPLEBUFFERQUEUE };
    const SLboolean req[1] = { SL_BOOLEAN_TRUE };
    int i;
    (void)user;
    if (g_player_obj) return true;
    if (slCreateEngine(&g_engine_obj, 0, NULL, 0, NULL, NULL) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_engine_obj)->Realize(g_engine_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_engine_obj)->GetInterface(g_engine_obj, SL_IID_ENGINE, &engine) != SL_RESULT_SUCCESS) goto fail;
    if ((*engine)->CreateOutputMix(engine, &g_mix, 0, NULL, NULL) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_mix)->Realize(g_mix, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) goto fail;
    memset(&pcm, 0, sizeof(pcm));
    pcm.formatType = SL_DATAFORMAT_PCM;
    pcm.numChannels = 2;
    pcm.samplesPerSec = (SLuint32)rate * 1000; /* (milliHertz) */
    pcm.bitsPerSample = SL_PCMSAMPLEFORMAT_FIXED_16;
    pcm.containerSize = SL_PCMSAMPLEFORMAT_FIXED_16;
    pcm.channelMask = SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT;
    pcm.endianness = SL_BYTEORDER_LITTLEENDIAN;
    source.pLocator = &loc;
    source.pFormat = &pcm;
    out_loc.locatorType = SL_DATALOCATOR_OUTPUTMIX;
    out_loc.outputMix = g_mix;
    sink.pLocator = &out_loc;
    sink.pFormat = NULL;
    if ((*engine)->CreateAudioPlayer(engine, &g_player_obj, &source, &sink, 1, ids, req) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_player_obj)->Realize(g_player_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_player_obj)->GetInterface(g_player_obj, SL_IID_PLAY, &g_play) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_player_obj)->GetInterface(g_player_obj, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &g_queue) != SL_RESULT_SUCCESS) goto fail;
    if ((*g_queue)->RegisterCallback(g_queue, on_played, NULL) != SL_RESULT_SUCCESS) goto fail;
    pthread_mutex_lock(&g_lock);
    g_rate = rate;
    g_ring_frames = rate / 5;
    g_chunk_frames = rate / 100;
    g_ring = (int16_t *)calloc((size_t)g_ring_frames, 4);
    g_chunks[0] = (int16_t *)calloc((size_t)g_chunk_frames, 4);
    g_chunks[1] = (int16_t *)calloc((size_t)g_chunk_frames, 4);
    g_read = g_fill = 0;
    g_chunk_next = 0;
    pthread_mutex_unlock(&g_lock);
    if (!g_ring || !g_chunks[0] || !g_chunks[1]) goto fail;
    /* Two chunks of silence to start the queue going; each played one brings the next out of the ring. */
    for (i = 0; i < 2; i++) (*g_queue)->Enqueue(g_queue, g_chunks[i], (SLuint32)g_chunk_frames * 4);
    g_idle = false;
    g_heard_ms = now_ms();
    (*g_play)->SetPlayState(g_play, SL_PLAYSTATE_PLAYING);
    droid_info("audio: OpenSL ES at %d Hz, 16-bit stereo", rate);
    return true;
fail:
    droid_err("audio: OpenSL ES could not be opened at %d Hz: the app runs silent", rate);
    close_all();
    return false;
}

static void MEGLER_CB audio_write(void *user, const int16_t *samples, int frames)
{
    int limit, i, change = -1;
    bool loud = false;
    (void)user;
    if (!g_ring) return;
    for (i = 0; i < frames * 2 && !loud; i++) loud = samples[i] != 0;
    pthread_mutex_lock(&g_lock);
    if (loud) g_heard_ms = now_ms();
    if (!g_paused || loud) change = set_rest(false);
    else if (!g_idle && now_ms() - g_heard_ms >= IDLE_MS) change = set_rest(true);
    if (g_idle) {
        /* (Resting: silence let go of, at no more than the pace it would have played at, so the mix does not spin.) */
        struct timespec ts;
        int64_t ns = (int64_t)frames * 1000000000LL / (g_rate > 0 ? g_rate : 48000);
        pthread_mutex_unlock(&g_lock);
        apply_rest(change);
        ts.tv_sec = (time_t)(ns / 1000000000LL);
        ts.tv_nsec = (long)(ns % 1000000000LL);
        nanosleep(&ts, NULL);
        return;
    }
    if (change >= 0) {
        pthread_mutex_unlock(&g_lock);
        apply_rest(change);
        pthread_mutex_lock(&g_lock);
    }
    limit = g_rate / 20; /* 50 ms */
    while (frames > 0) {
        int room, n, at, upto;
        while (g_fill >= limit || g_fill >= g_ring_frames) {
            /* (Paused, the player takes nothing: what comes then is let go of rather than waited on for ever.) */
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 100 * 1000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_nsec -= 1000000000L;
                ts.tv_sec++;
            }
            if (pthread_cond_timedwait(&g_room, &g_lock, &ts) != 0 && g_idle) {
                pthread_mutex_unlock(&g_lock);
                return;
            }
        }
        room = g_ring_frames - g_fill;
        n = frames < room ? frames : room;
        at = (g_read + g_fill) % g_ring_frames;
        upto = g_ring_frames - at;
        if (n > upto) n = upto;
        memcpy(g_ring + at * 2, samples, (size_t)n * 4);
        g_fill += n;
        samples += n * 2;
        frames -= n;
    }
    pthread_mutex_unlock(&g_lock);
}

void droid_audio_pause(bool paused)
{
    int change = -1;
    pthread_mutex_lock(&g_lock);
    g_paused = paused;
    if (paused) g_heard_ms = now_ms(); /* (3 s from now at the least: a pause between two tracks is no silence) */
    else change = set_rest(false);
    pthread_cond_broadcast(&g_room);
    pthread_mutex_unlock(&g_lock);
    apply_rest(change);
}

megler_audio_host droid_audio_host(void)
{
    megler_audio_host h;
    memset(&h, 0, sizeof(h));
    h.open = audio_open;
    h.write = audio_write;
    return h;
}
