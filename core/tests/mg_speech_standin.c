/* The tests' stand-in for the shell's speech synthesis: mg_speech_standin.h. */
#include "mg_speech_standin.h"

#include "../src/mg_core.h"
#include "../src/host/mg_host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 16000
#define FRAMES_PER_CHAR (RATE * 30 / 1000)

static mg_lock g_lock = MG_LOCK_INIT;
static char g_heard[4096];
static volatile i32 g_speaks, g_running, g_stop;

static MEGLER_CB int voices_fn(void *user, megler_speech_voice *out, int max)
{
    static const struct { const char *id, *name, *language; int gender; bool is_default; } k[] = {
        { "test-en", "Test Voice English", "en-US", MEGLER_SPEECH_FEMALE, true },
        { "test-ru", "Test Voice Russian", "ru-RU", MEGLER_SPEECH_MALE, false },
    };
    int i;
    (void)user;
    for (i = 0; i < (int)MG_COUNT(k) && i < max; i++) {
        memset(&out[i], 0, sizeof(out[i]));
        snprintf(out[i].id, sizeof(out[i].id), "%s", k[i].id);
        snprintf(out[i].name, sizeof(out[i].name), "%s", k[i].name);
        snprintf(out[i].language, sizeof(out[i].language), "%s", k[i].language);
        out[i].gender = k[i].gender;
        out[i].is_default = k[i].is_default;
    }
    return i;
}

/* The multiplier of the first <prosody>'s rate, 1 where there is none. */
static double rate_of(const char *ssml)
{
    const char *p = strstr(ssml, "<prosody");
    double r;
    if (!p || !(p = strstr(p, "rate=\""))) return 1.0;
    r = atof(p + 6);
    return r > 0.05 ? r : 1.0;
}

static MEGLER_CB int speak_fn(void *user, const char *voice, const char *ssml, const megler_speech_sink *sink)
{
    static i16 chunk[1600];
    double rate = rate_of(ssml), frames_per_char = FRAMES_PER_CHAR / rate, at = 0;
    long long total, done = 0;
    const char *p;
    char name[32];
    int status = MEGLER_SPEECH_DONE;
    (void)user;
    mg_lock_acquire(&g_lock);
    snprintf(g_heard, sizeof(g_heard), "%s|%s", voice ? voice : "", ssml);
    mg_lock_release(&g_lock);
    mg_atomic_add(&g_speaks, 1);
    mg_atomic_xchg(&g_stop, 0);
    mg_atomic_xchg(&g_running, 1);
    sink->format(sink->user, RATE, 1);
    /* The text's characters, counted outside the tags; each mark said at the frame the text before it takes. */
    for (p = ssml; *p;) {
        if (*p == '<') {
            const char *end = strchr(p, '>');
            if (!end) break;
            if (!strncmp(p, "<mark name=\"", 12)) {
                size_t n = strcspn(p + 12, "\"");
                if (n < sizeof(name)) {
                    memcpy(name, p + 12, n);
                    name[n] = 0;
                    sink->mark(sink->user, name, (long long)at);
                }
            }
            p = end + 1;
            continue;
        }
        if (*p == '&') {
            const char *semi = strchr(p, ';');
            p = semi ? semi + 1 : p + 1;
        } else {
            /* (a character of UTF-8: its first byte and those that follow it) */
            p++;
            while ((*p & 0xC0) == 0x80) p++;
        }
        at += frames_per_char;
    }
    total = (long long)at;
    while (done < total) {
        int n = (int)(total - done < (long long)MG_COUNT(chunk) ? total - done : (long long)MG_COUNT(chunk)), i;
        if (g_stop) {
            status = MEGLER_SPEECH_STOPPED;
            break;
        }
        for (i = 0; i < n; i++) chunk[i] = (i16)(sin((double)(done + i) * 2 * 3.14159265358979 * 440 / RATE) * 6000);
        sink->audio(sink->user, chunk, n);
        done += n;
    }
    mg_atomic_xchg(&g_running, 0);
    return status;
}

static MEGLER_CB void stop_fn(void *user)
{
    (void)user;
    if (g_running) mg_atomic_xchg(&g_stop, 1);
}

static const megler_speech_host k_host = { NULL, voices_fn, speak_fn, stop_fn };

const megler_speech_host *mg_speech_standin(void) { return &k_host; }

int mg_speech_standin_heard(char *out, size_t size)
{
    mg_lock_acquire(&g_lock);
    snprintf(out, size, "%s", g_heard);
    mg_lock_release(&g_lock);
    return (int)g_speaks;
}
