#include "mg_audio.h"

#include "../mg_core.h"
#include "../host/mg_host.h"
#include "../run/mg_run.h"

const char *megler_data_dir(void);

#define MAX_QUEUE 64

typedef struct queued {
    const u8 *data;
    u32 frames;
} queued;

struct mg_voice {
    int rate, channels, bits;
    bool is_float, playing, dead;
    u32 frame_bytes;
    queued queue[MAX_QUEUE];
    u32 head, count;
    u32 max_queue;                     /* buffers that may wait at once (mg_voice_set_queue_max), at most MAX_QUEUE */
    u32 pos;                           /* frame within the buffer being played */
    u32 frac;                          /* 16.16 fraction between that frame and the next */
    u32 step;                          /* source frames per output frame, 16.16 */
    bool carried;
    float carry_l, carry_r;             /* last sample copied before its buffer was returned */
    float gain, gain_l, gain_r;
    int stream;                        /* Android's stream (STREAM_*), whose gain the mix applies too */
    u32 played;
    u64 position;
    mg_voice_done_fn done;
    void *done_user;
    u32 dry;                           /* frames of silence since it ran dry while playing (0: it has not) */
    bool edge;                         /* it played to the end of the last chunk and had no more then */
    struct mg_voice *next;
};

/*
 * A voice that ran dry while playing and was given more within two seconds: a gap in its sound, its feeding thread late
 * (as Android's "underrun" of a track). Said every ten seconds there was one: the mixer's own writes never run short,
 * the output's count of underruns does not see these.
 */
static u32 g_gaps, g_gap_frames, g_gap_longest;
static u64 g_gaps_said;

static void gaps_note(mg_voice *v)
{
    /* Under g_lock, before a chunk's mixing: the voice has something again. */
    if (v->dry && v->dry < 2 * MG_AUDIO_RATE) {
        g_gaps++;
        g_gap_frames += v->dry;
        if (v->dry > g_gap_longest) g_gap_longest = v->dry;
    }
    v->dry = 0;
    v->edge = false;
}

static void gaps_said(void)
{
    u64 now = mg_time_monotonic_ns();
    if (!g_gaps_said) g_gaps_said = now;
    if (now - g_gaps_said < 10000000000ull) return;
    if (g_gaps)
        mg_info("audio: 10 s: %u gaps in the app's sound, %.0f ms in all, the longest %.0f ms: a track ran dry, the thread that feeds it late",
                g_gaps, g_gap_frames * 1000.0 / MG_AUDIO_RATE, g_gap_longest * 1000.0 / MG_AUDIO_RATE);
    g_gaps = g_gap_frames = g_gap_longest = 0;
    g_gaps_said = now;
}

static mg_lock g_lock = MG_LOCK_INIT;
static mg_voice *g_voices;
/* Each Android stream's volume as a gain (mg_audio_stream_gain): 1 until Android's Settings lowers one. */
static float g_stream_gain[16] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static mg_thread *g_mixer;
static bool g_host_open;
/* -1 until the first audible chunk; otherwise the number of silent chunks since it. */
static volatile i32 g_silent_chunks = -1;
static void (*g_mix_tap)(void *user, const float *mix, int frames);
static void *g_mix_tap_user;

/* One sample of a voice's own format as a float in -1..1. */
static float sample_at(const mg_voice *v, const u8 *frame, int channel)
{
    const u8 *p = frame + (size_t)channel * (size_t)(v->bits / 8);
    if (v->bits == 16) return (float)(i16)mg_rd16(p) / 32768.0f;
    if (v->bits == 8) return ((float)*p - 128.0f) / 128.0f;
    if (v->is_float) return mg_f(mg_rd32(p));
    return (float)(i32)mg_rd32(p) / 2147483648.0f;
}

/*
 * The mix to 16 bits (mg_audio.h): a limiter, not a hard clip, where voices summed go past full scale -- cut flat at 32767
 * they crackled (Kingdom Rush Vengeance's effects, many at once: peak 32766). A mix within full scale passes as it is.
 *
 * The gain moves across the chunk, from where the last chunk left it to what this one's peak allows: down by the chunk's
 * end, up over about a quarter of a second; what goes past full scale meanwhile is bent softly towards it. Before, the gain
 * came down at the chunk's first frame to keep its peak under 0.95, came back up a step at each chunk's start, and
 * everything over 0.9 was bent: harmless while an app's sound stayed low, but a song mastered near full scale set the gain
 * stepping a hundred times a second -- Spotify's music on 0.1.0.952, no longer 9.6 dB under it once Android's media volume
 * became Windows' own, sounded "as if too loud" at any volume, a buzz in it.
 */
void mg_audio_limit(const float *mix, i16 *out, int frames, float *gain)
{
    const int n = frames * 2;
    const float from = *gain;
    float peak = 0.0f, want, to;
    int i;
    for (i = 0; i < n; i++) {
        const float a = mix[i] < 0 ? -mix[i] : mix[i];
        if (a > peak) peak = a;
    }
    want = peak > 1.0f ? 1.0f / peak : 1.0f;
    to = want < from ? want : from + (want - from) * 0.04f;
    for (i = 0; i < n; i++) {
        const float g = from + (to - from) * (float)(i / 2 + 1) / (float)frames;
        float x = mix[i] * g, a = x < 0 ? -x : x, s;
        if (a > 0.98f) {
            /* (0.98 to 1 and beyond into 0.98 to 1: a + k / (1 + k) with k the excess over 0.98, scaled.) */
            const float k = (a - 0.98f) * 50.0f;
            a = 0.98f + 0.02f * k / (1.0f + k);
            x = x < 0 ? -a : a;
        }
        s = x * 32767.0f;
        out[i] = (i16)(s > 32767.0f ? 32767 : s < -32768.0f ? -32768 : (i32)s);
    }
    *gain = to;
}

/* Only the mixer frees voices. A callback can clear, stop or destroy this one while the lock is dropped. */
static void finish_buffer(mg_voice *v)
{
    mg_voice_done_fn done = v->done;
    void *user = v->done_user;
    v->pos -= v->queue[v->head].frames;
    v->head = (v->head + 1) % MAX_QUEUE;
    v->count--;
    v->played++;
    if (done) {
        mg_lock_release(&g_lock);
        mg_note_once("ACL audio: buffer completion before reading the next buffer");
        done(v, user);
        mg_lock_acquire(&g_lock);
    }
}

static void finish_consumed(mg_voice *v)
{
    while (v->playing && !v->dead && v->count && v->pos >= v->queue[v->head].frames)
        finish_buffer(v);
}

/* Adds a voice to the mix with the lock held, returning each buffer before sampling its successor. */
static int mix_voice(mg_voice *v, float *mix, int frames)
{
    int i = 0;
    finish_consumed(v);
    while (i < frames && v->playing && !v->dead && (v->count || v->carried)) {
        float l, r;
        const u8 *frame = NULL, *next = NULL;
        u32 step;
        if (v->carried) {
            l = v->carry_l;
            r = v->carry_r;
        } else {
            frame = v->queue[v->head].data + (size_t)v->pos * v->frame_bytes;
            l = sample_at(v, frame, 0);
            r = v->channels > 1 ? sample_at(v, frame, 1) : l;
        }
        if (v->frac) {
            if (!v->carried && v->pos + 1 >= v->queue[v->head].frames && (v->count > 1 || v->done)) {
                v->carry_l = l;
                v->carry_r = r;
                v->carried = true;
                v->pos++;
                finish_buffer(v);
                /* The next interpolation sample must come from the queue after the callback. */
                continue;
            }
            if (v->carried) {
                if (!v->count) break;
                next = v->queue[v->head].data;
            } else if (v->pos + 1 < v->queue[v->head].frames) {
                next = frame + v->frame_bytes;
            }
            if (next) {
                float fraction = (float)v->frac / 65536.0f;
                l += (sample_at(v, next, 0) - l) * fraction;
                r += ((v->channels > 1 ? sample_at(v, next, 1) : sample_at(v, next, 0)) - r) * fraction;
            }
        }
        mix[i * 2] += l * v->gain * v->gain_l * g_stream_gain[v->stream];
        mix[i * 2 + 1] += r * v->gain * v->gain_r * g_stream_gain[v->stream];
        i++;
        v->frac += v->step;
        step = v->frac >> 16;
        v->pos += step;
        v->position += step;
        v->frac &= 0xFFFF;
        if (v->carried && step) {
            v->carried = false;
            v->pos--;
        }
        finish_consumed(v);
        if (!v->count && !v->carried) v->pos = v->frac = 0;
    }
    return i;
}

/*
 * The flag "record-audio": what the mixer puts out, from the first sound on
 * and for half a minute, written to megler-audio.wav in the data folder. With
 * "record-film" instead, the half minute starts as a film's sound does. Nobody
 * at the PC hears a phone; a file can be fetched and looked at (is it music
 * or noise, is it clipped, are there gaps).
 */
enum { RECORD_SECONDS = 30 };
static i16 *g_record;
static u32 g_record_frames;
static int g_recording = -1;           /* -1 not asked yet, 0 no (or done), 1 waiting for sound or recording, 2 waiting for a film */
static bool g_record_silence;          /* a film's half minute starts at once, quiet or not */

static void record_asked(void)
{
    if (g_recording < 0) g_recording = mg_flag("record-audio") ? 1 : mg_flag("record-film") ? 2 : 0;
}

void mg_audio_film_begins(void)
{
    record_asked();
    if (g_recording == 2) {
        g_record_silence = true;
        g_recording = 1;
    }
}

static void record(const i16 *out, u32 frames)
{
    const u32 want = RECORD_SECONDS * MG_AUDIO_RATE;
    u32 i, n;
    bool loud = false;
    record_asked();
    if (g_recording != 1) return;
    for (i = 0; i < frames * 2 && !loud; i++) loud = out[i] > 64 || out[i] < -64;
    if (!g_record_frames && !loud && !g_record_silence) return;
    if (!g_record) g_record = (i16 *)mg_alloc((size_t)want * 4);
    n = frames < want - g_record_frames ? frames : want - g_record_frames;
    memcpy(g_record + (size_t)g_record_frames * 2, out, (size_t)n * 4);
    g_record_frames += n;
    if (g_record_frames == want) {
        const char *dir = megler_data_dir();
        char *path = mg_sprintf("%s/megler-audio.wav", dir && dir[0] ? dir : ".");
        u32 bytes = want * 4;
        u8 *wav = (u8 *)mg_alloc(44 + (size_t)bytes);
        static const u8 head[44] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                                     0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0 };
        u32 v;
        memcpy(wav, head, 44);
        v = 36 + bytes;
        memcpy(wav + 4, &v, 4);
        v = MG_AUDIO_RATE;
        memcpy(wav + 24, &v, 4);
        v = MG_AUDIO_RATE * 4;
        memcpy(wav + 28, &v, 4);
        memcpy(wav + 40, &bytes, 4);
        memcpy(wav + 44, g_record, bytes);
        mg_info("audio: %d seconds of the mixer's output %s %s", RECORD_SECONDS, mg_file_write_all(path, wav, 44 + (size_t)bytes) ? "written to" : "could NOT be written to",
                path);
        free(wav);
        free(path);
        free(g_record);
        g_record = NULL;
        g_recording = 0;
    }
}

static void remember_mix(const float *mix)
{
    int i;
    i32 silent = mg_atomic_cas(&g_silent_chunks, 0, 0);
    for (i = 0; i < MG_AUDIO_CHUNK * 2; i++) {
        float sample = mix[i] * 32767.0f;
        if (sample >= 1.0f || sample <= -1.0f) {
            mg_atomic_xchg(&g_silent_chunks, 0);
            if (mg_run_paused()) mg_run_timer_check();
            return;
        }
    }
    if (silent >= 0 && silent < 0x7fffffff) mg_atomic_xchg(&g_silent_chunks, silent + 1);
}

bool mg_audio_heard_within(u32 ms)
{
    i32 silent = mg_atomic_cas(&g_silent_chunks, 0, 0);
    return silent >= 0 && (u64)(u32)silent * (MG_AUDIO_CHUNK * 1000 / MG_AUDIO_RATE) < ms;
}

static MG_HOSTCB void mixer_thread(void *arg)
{
    static float mix[MG_AUDIO_CHUNK * 2];
    static i16 out[MG_AUDIO_CHUNK * 2];
    u64 next = mg_time_monotonic_ns();
    (void)arg;
    for (;;) {
        const megler_run_config *run = mg_run_config();
        mg_voice *v, **link;
        memset(mix, 0, sizeof(mix));
        mg_lock_acquire(&g_lock);
        for (link = &g_voices; (v = *link) != NULL;) {
            if (v->dead) {
                *link = v->next;
                free(v);
                continue;
            }
            link = &v->next;
        }
        /* Enqueues during callbacks may add voices at the head; those start with the next chunk. */
        for (v = g_voices; v; v = v->next) {
            int mixed;
            if ((v->dry || v->edge) && (v->count || v->carried || !v->playing)) gaps_note(v);
            mixed = mix_voice(v, mix, MG_AUDIO_CHUNK);
            if (!v->dead && v->playing && !v->count && !v->carried) {
                if (v->dry) v->dry += MG_AUDIO_CHUNK;
                else if (mixed > 0 && mixed < MG_AUDIO_CHUNK) v->dry = MG_AUDIO_CHUNK - mixed;
                else if (mixed == MG_AUDIO_CHUNK) v->edge = true;
                else if (v->edge) { v->dry = MG_AUDIO_CHUNK; v->edge = false; }
                if (v->dry > 4 * MG_AUDIO_RATE) v->dry = 4 * MG_AUDIO_RATE;
            }
        }
        if (g_mix_tap) g_mix_tap(g_mix_tap_user, mix, MG_AUDIO_CHUNK);
        mg_lock_release(&g_lock);
        gaps_said();
        remember_mix(mix);
        if (g_host_open && run->audio.write && !mg_run_over()) {
            static float limit_gain = 1.0f;
            mg_audio_limit(mix, out, MG_AUDIO_CHUNK, &limit_gain);
            record(out, MG_AUDIO_CHUNK);
            /* Silence is written too: the output paces the mixer, and write returns when there is room for more. */
            run->audio.write(run->audio.user, out, MG_AUDIO_CHUNK);
        } else {
            u64 now;
            next += 10000000ull;
            now = mg_time_monotonic_ns();
            if (next > now) mg_sleep_ns(next - now);
            else if (now - next > 200000000ull) next = now;
        }
    }
}

/*
 * The mixer's thread, started with the first voice, and the run's output, opened then. An output the run names later
 * (another run in the same process: the tests) is opened when the next voice is made; the one tried is not tried again.
 */
static bool g_open_asked;
static bool (MEGLER_CB *g_open_tried)(void *user, int rate);

static void ensure_mixer(void)
{
    const megler_run_config *run = mg_run_config();
    if (g_mixer && g_open_asked && run->audio.open == g_open_tried) return;
    mg_lock_acquire(&g_lock);
    if (!g_open_asked || run->audio.open != g_open_tried) {
        g_open_asked = true;
        g_open_tried = run->audio.open;
        g_host_open = run->audio.open && run->audio.open(run->audio.user, MG_AUDIO_RATE);
        if (!g_host_open) mg_warn("audio: no output; the app's sound is consumed silently");
    }
    /*
     * The apps' own code runs on this thread: OpenSL ES buffer queues' callbacks and AAudio's data callbacks, where a
     * game mixes its sound. Android has them on a thread with pthread's default stack, a megabyte, and a game's frames
     * there are what it likes: Smash Hit's QiAudio::fillBuffer and QiAudioChannel::fillBuffer take 128 KB each, the
     * second inside the first once a channel plays. On the 256 KB this thread had, the second's first store was below
     * the stack -- a fault Windows has no stack to dispatch, so the process ended with nothing said, when the game's
     * first channel played (0.1.0.690: closed after the splash screen).
     */
    if (!g_mixer) g_mixer = mg_thread_start(mixer_thread, NULL, ((size_t)1 << 20) + MG_STACK_FAULT_ROOM, "audio-mixer");
    mg_lock_release(&g_lock);
}

mg_voice *mg_voice_create(int rate, int channels, int bits, bool is_float)
{
    mg_voice *v;
    if (rate < 4000 || rate > 192000 || channels < 1 || channels > 8 || (bits != 8 && bits != 16 && bits != 32)) return NULL;
    v = (mg_voice *)mg_alloc(sizeof(*v));
    v->rate = rate;
    v->channels = channels;
    v->bits = bits;
    v->is_float = is_float;
    v->frame_bytes = (u32)(channels * bits / 8);
    v->step = (u32)(((u64)rate << 16) / MG_AUDIO_RATE);
    v->gain = v->gain_l = v->gain_r = 1.0f;
    v->stream = 3;
    v->max_queue = MAX_QUEUE;
    ensure_mixer();
    mg_lock_acquire(&g_lock);
    v->next = g_voices;
    g_voices = v;
    mg_lock_release(&g_lock);
    return v;
}

void mg_voice_destroy(mg_voice *v)
{
    if (!v) return;
    mg_lock_acquire(&g_lock);
    v->playing = false;
    v->done = NULL;
    v->dead = true;                    /* the mixer frees it: it may be in the middle of this voice's callbacks */
    mg_lock_release(&g_lock);
}

bool mg_voice_enqueue(mg_voice *v, const void *data, u32 bytes)
{
    bool ok = false;
    mg_lock_acquire(&g_lock);
    if (v->count < v->max_queue && bytes >= v->frame_bytes) {
        queued *q = &v->queue[(v->head + v->count) % MAX_QUEUE];
        q->data = (const u8 *)data;
        q->frames = bytes / v->frame_bytes;
        v->count++;
        ok = true;
    }
    mg_lock_release(&g_lock);
    return ok;
}

void mg_voice_set_queue_max(mg_voice *v, u32 max)
{
    mg_lock_acquire(&g_lock);
    v->max_queue = max && max < MAX_QUEUE ? max : MAX_QUEUE;
    mg_lock_release(&g_lock);
}

void mg_voice_clear(mg_voice *v)
{
    mg_lock_acquire(&g_lock);
    v->head = v->count = v->pos = v->frac = 0;
    v->carried = false;
    v->played = 0;
    mg_lock_release(&g_lock);
}

void mg_voice_set_playing(mg_voice *v, bool playing)
{
    mg_lock_acquire(&g_lock);
    v->playing = playing;
    mg_lock_release(&g_lock);
}

void mg_voice_set_gain(mg_voice *v, float gain)
{
    mg_lock_acquire(&g_lock);
    v->gain = gain < 0 ? 0 : gain;
    mg_lock_release(&g_lock);
}

void mg_voice_set_gains(mg_voice *v, float left, float right)
{
    mg_lock_acquire(&g_lock);
    v->gain_l = left < 0 ? 0 : left;
    v->gain_r = right < 0 ? 0 : right;
    mg_lock_release(&g_lock);
}

void mg_voice_set_stream(mg_voice *v, int stream)
{
    mg_lock_acquire(&g_lock);
    v->stream = stream >= 0 && stream < 16 ? stream : 3;
    mg_lock_release(&g_lock);
}

int mg_voice_stream(const mg_voice *v) { return v ? v->stream : 3; }
float mg_audio_stream_gain_of(int stream) { return stream >= 0 && stream < 16 ? g_stream_gain[stream] : 1.0f; }

void mg_audio_stream_gain(int stream, float gain)
{
    if (stream < 0 || stream >= 16) return;
    mg_lock_acquire(&g_lock);
    g_stream_gain[stream] = gain < 0 ? 0 : gain > 1 ? 1 : gain;
    mg_lock_release(&g_lock);
}

void mg_voice_set_rate(mg_voice *v, int rate)
{
    if (rate < 1000 || rate > 400000) return;
    mg_lock_acquire(&g_lock);
    v->rate = rate;
    v->step = (u32)(((u64)rate << 16) / MG_AUDIO_RATE);
    mg_lock_release(&g_lock);
}

void mg_voice_set_done(mg_voice *v, mg_voice_done_fn fn, void *user)
{
    mg_lock_acquire(&g_lock);
    v->done = fn;
    v->done_user = user;
    mg_lock_release(&g_lock);
}

u32 mg_voice_queued(mg_voice *v)
{
    u32 count;
    mg_lock_acquire(&g_lock);
    count = v->count;
    mg_lock_release(&g_lock);
    return count;
}

u32 mg_voice_played(mg_voice *v)
{
    u32 played;
    mg_lock_acquire(&g_lock);
    played = v->played;
    mg_lock_release(&g_lock);
    return played;
}

u64 mg_voice_position(mg_voice *v)
{
    u64 position;
    mg_lock_acquire(&g_lock);
    position = v->position;
    mg_lock_release(&g_lock);
    return position;
}

void mg_audio_mix_tap(void (*tap)(void *user, const float *mix, int frames), void *user)
{
    mg_lock_acquire(&g_lock);
    g_mix_tap = tap;
    g_mix_tap_user = user;
    mg_lock_release(&g_lock);
}

void mg_audio_tap(void (*fn)(void *user, const float *mix, int frames), void *user)
{
    mg_audio_mix_tap(fn, user);
}
