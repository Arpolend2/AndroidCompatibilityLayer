#include <assert.h>
#include <stdarg.h>

#include "../../src/ndk/mg_audio.c"

static int locked, callbacks, stop_after_first, paused, timer_checks;
static const i16 pcm[] = { 8192, 8192 };

void mg_lock_acquire(mg_lock *l) { (void)l; assert(!locked); locked = 1; }
void mg_lock_release(mg_lock *l) { (void)l; assert(locked); locked = 0; }
void mg_note_once(const char *format, ...) { (void)format; }
i32 mg_atomic_cas(volatile i32 *p, i32 expect, i32 value) {
    i32 old = *p;
    if (old == expect) *p = value;
    return old;
}
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { i32 old = *p; *p = value; return old; }
bool mg_run_paused(void) { return paused != 0; }
void mg_run_timer_check(void) { timer_checks++; }

static void refill(mg_voice *v, void *user)
{
    (void)user;
    assert(!locked);
    callbacks++;
    if (stop_after_first) v->playing = false;
    else if (callbacks < 4) assert(mg_voice_enqueue(v, pcm, sizeof(pcm)));
}

int main(void)
{
    mg_voice v = { 0 };
    float mix[16] = { 0 }, gain = 1.0f;
    i16 out[16];
    int i;
    v.channels = 1;
    v.bits = 16;
    v.frame_bytes = 2;
    v.step = 65536;
    v.max_queue = MAX_QUEUE;
    v.gain = v.gain_l = v.gain_r = 1.0f;
    v.playing = true;
    v.done = refill;
    assert(mg_voice_enqueue(&v, pcm, sizeof(pcm)));
    mg_lock_acquire(&g_lock);
    assert(mix_voice(&v, mix, 8) == 8);
    mg_lock_release(&g_lock);
    assert(callbacks == 4 && v.count == 0);
    for (i = 0; i < 16; i++) assert(mix[i] == 0.25f);
    mg_audio_limit(mix, out, 8, &gain);
    for (i = 0; i < 16; i++) assert(out[i] == 8191);

    callbacks = 0;
    stop_after_first = 1;
    v.playing = true;
    assert(mg_voice_enqueue(&v, pcm, sizeof(pcm)));
    mg_lock_acquire(&g_lock);
    assert(mix_voice(&v, mix, 8) == 2);
    mg_lock_release(&g_lock);
    assert(callbacks == 1 && !v.playing);

    for (i = 0; i < 16; i++) mix[i] = 2.0f;
    gain = 1.0f;
    mg_audio_limit(mix, out, 8, &gain);
    assert(gain == 0.5f);
    for (i = 0; i < 16; i++) assert(out[i] > 30000 && out[i] < 32767);

    v.dry = 120;
    v.edge = true;
    gaps_note(&v);
    assert(g_gaps == 1 && g_gap_frames == 120 && g_gap_longest == 120);
    assert(v.dry == 0 && !v.edge);
    v.dry = 2 * MG_AUDIO_RATE;
    gaps_note(&v);
    assert(g_gaps == 1 && v.dry == 0);

    {
        float chunk[MG_AUDIO_CHUNK * 2] = { 0 };
        paused = 1;
        g_silent_chunks = 0;
        remember_mix(chunk);
        assert(g_silent_chunks == 1 && timer_checks == 0);
        chunk[0] = 0.25f;
        remember_mix(chunk);
        assert(g_silent_chunks == 0 && timer_checks == 1);
        paused = 0;
        remember_mix(chunk);
        assert(timer_checks == 1);
    }
    return 0;
}
