#include "../../include/megler.h"
#include "../../src/host/mg_host.h"
#include "../../src/run/mg_run.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
i32 mg_atomic_add(volatile i32 *p, i32 value) { return (*p += value); }
static int warning_count;
void mg_log(int level, const char *format, ...) { if (level == MG_LOG_WARN) warning_count++; (void)format; }
size_t mg_strlcpy(char *dst, const char *src, size_t cap)
{
    size_t n = strlen(src);
    if (cap) {
        size_t copied = n < cap - 1 ? n : cap - 1;
        memcpy(dst, src, copied);
        dst[copied] = 0;
    }
    return n;
}

int main(void)
{
    megler_network input = { MEGLER_NETWORK_NONE, MEGLER_NETWORK_CELLULAR, true, true };
    mg_network state;
    mg_audio_output audio;
    mg_media_volume volume;
    u32 changes = mg_network_changes();
    megler_set_network(&input);
    mg_network_read(&state);
    assert(state.access == MEGLER_NETWORK_NONE && state.net_id == 100);
    assert(mg_network_changes() == changes + 1);
    input.access = 99;
    input.transport = -1;
    megler_set_network(&input);
    mg_network_read(&state);
    assert(state.access == MEGLER_NETWORK_INTERNET && state.transport == MEGLER_NETWORK_WIFI && state.net_id == 101);
    assert(state.metered && state.roaming);
    input.transport = MEGLER_NETWORK_CELLULAR;
    megler_set_network(&input);
    mg_network_read(&state);
    assert(state.transport == MEGLER_NETWORK_CELLULAR && state.net_id == 102);
    changes = mg_network_changes();
    megler_set_network(&input);
    assert(mg_network_changes() == changes);
    megler_set_network(NULL);
    mg_network_read(&state);
    assert(state.access == MEGLER_NETWORK_INTERNET && state.transport == MEGLER_NETWORK_WIFI && state.net_id == 103);
    megler_set_audio_output(MEGLER_AUDIO_OUT_BLUETOOTH_A2DP, "headphones");
    mg_audio_output_read(&audio);
    assert(audio.type == MEGLER_AUDIO_OUT_BLUETOOTH_A2DP && !strcmp(audio.name, "headphones"));
    changes = warning_count;
    megler_set_audio_output(-123, "ignored");
    assert(warning_count == (int)changes + 1);
    mg_audio_output_read(&audio);
    assert(audio.type == MEGLER_AUDIO_OUT_SPEAKER && !audio.name[0]);
    megler_set_media_volume(2.0f, true, true);
    mg_media_volume_read(&volume);
    assert(volume.followed && volume.level == 1.0f && volume.muted && volume.settable);
    megler_set_media_volume(-1.0f, false, false);
    mg_media_volume_read(&volume);
    assert(!volume.followed && !volume.muted && !volume.settable);
    puts("Public network and audio API checks passed");
    return 0;
}
