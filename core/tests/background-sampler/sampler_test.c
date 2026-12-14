#include "../../src/drivers/mg_java.c"
#include <assert.h>
#include <stdio.h>

static bool paused, audible;
bool mg_run_paused(void) { return paused; }
bool mg_audio_heard_within(u32 ms) { assert(ms == 10000); return audible; }

int main(void)
{
    assert(!hot_rests());
    paused = true;
    audible = true;
    assert(!hot_rests());
    audible = false;
    assert(hot_rests());
    paused = false;
    assert(!hot_rests());
    puts("Background sampler pause and audio policy passed");
    return 0;
}
