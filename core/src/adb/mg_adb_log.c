/*
 * logcat for the adb daemon (docs/ADB.md): the process's log lines, kept in a ring from the daemon's start, in Android's
 * forms.
 *
 * Every line of the core's log reaches the ring (mg_log_set_tap), those below the log's level too -- an app's native
 * Log.d through liblog, which the core otherwise drops. Android's own lines come as "X/Tag: text" (the framework's Log,
 * drivers/mg_java.c's Native_log, and liblog): their letter and tag are theirs; the pieces of a long message after its
 * first (a stack trace) have the first's; the core's own lines ("dvm: ...") are tagged by their first word.
 */
#include "mg_adb_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RING 4096                      /* lines */

typedef struct line {
    u64 seq;
    i64 time_ns;
    u32 tid;
    char level;                        /* V D I W E F */
    char *tag, *text;
} line;

static mg_lock g_ring_lock = MG_LOCK_INIT;
static mg_cond g_ring_cond = MG_COND_INIT;
static struct {
    bool on;
    line ring[RING];
    u64 next;                          /* the seq of the next line */
    u64 cleared;                       /* lines before this one are not shown (logcat -c) */
    u32 last_tid;                      /* the thread of the last Android line, its letter and tag: for the pieces after it */
    char last_level;
    char last_tag[64];
} L;

static bool is_letter(char c) { return c == 'V' || c == 'D' || c == 'I' || c == 'W' || c == 'E' || c == 'F'; }

/* The length of the word a line of the core's own begins with ("dvm: ...", "network: ..."): small letters, digits, '-'
   and '_', then ": "; 0 for any other line. */
static size_t core_word(const char *text)
{
    size_t n = 0;
    while (n < 24 && ((text[n] >= 'a' && text[n] <= 'z') || (text[n] >= '0' && text[n] <= '9') || text[n] == '-' || text[n] == '_')) n++;
    return n && text[n] == ':' && text[n + 1] == ' ' ? n : 0;
}

static void tap(int level, const char *text)
{
    char tag[64], lv;
    const char *msg = text, *colon;
    u32 tid = mg_thread_self_id();
    size_t word;
    line *l;
    tag[0] = 0;
    lv = level == MG_LOG_DEBUG ? 'D' : level == MG_LOG_INFO ? 'I' : level == MG_LOG_WARN ? 'W' : 'E';
    mg_lock_acquire(&g_ring_lock);
    if (!L.on) {
        mg_lock_release(&g_ring_lock);
        return;
    }
    if (is_letter(text[0]) && text[1] == '/' && (colon = strstr(text + 2, ": ")) && colon - (text + 2) < (int)sizeof(tag)) {
        lv = text[0];
        memcpy(tag, text + 2, (size_t)(colon - (text + 2)));
        tag[colon - (text + 2)] = 0;
        msg = colon + 2;
        L.last_tid = tid;
        L.last_level = lv;
        mg_strlcpy(L.last_tag, tag, sizeof(L.last_tag));
    } else if ((word = core_word(text)) != 0) {
        /* The core's own, tagged by its word. */
        memcpy(tag, text, word);
        tag[word] = 0;
        msg = text + word + 2;
        L.last_tid = 0;
    } else if (tid == L.last_tid && L.last_level) {
        /* A piece of the Android line before it on the same thread (a stack trace's "\tat ..."). */
        lv = L.last_level;
        mg_strlcpy(tag, L.last_tag, sizeof(tag));
    } else {
        mg_strlcpy(tag, "megler", sizeof(tag));
        L.last_tid = 0;
    }
    l = &L.ring[L.next % RING];
    free(l->tag);
    free(l->text);
    l->seq = L.next++;
    l->time_ns = (i64)mg_time_realtime_ns();
    l->tid = tid;
    l->level = lv;
    l->tag = mg_strdup(tag);
    l->text = mg_strdup(msg);
    mg_cond_broadcast(&g_ring_cond);
    mg_lock_release(&g_ring_lock);
}

void adb_log_start(void)
{
    mg_lock_acquire(&g_ring_lock);
    L.on = true;
    mg_lock_release(&g_ring_lock);
    mg_log_set_tap(tap);
}

void adb_log_stop(void)
{
    int i;
    mg_log_set_tap(NULL);
    mg_lock_acquire(&g_ring_lock);
    L.on = false;
    for (i = 0; i < RING; i++) {
        free(L.ring[i].tag);
        free(L.ring[i].text);
        L.ring[i].tag = L.ring[i].text = NULL;
    }
    L.next = L.cleared = 0;
    mg_lock_release(&g_ring_lock);
}

/* ------------------------------------------------------------------------------------------------------ logcat */

enum { FMT_THREADTIME, FMT_BRIEF, FMT_TIME, FMT_TAG, FMT_RAW, FMT_PROCESS };

typedef struct filter {
    char tag[64];                      /* "*" for every tag */
    int min;                           /* the lowest level shown: 0 V .. 5 F, 6 silent */
} filter;

static int level_rank(char c)
{
    switch (c) {
    case 'V': case 'v': return 0;
    case 'D': case 'd': return 1;
    case 'I': case 'i': return 2;
    case 'W': case 'w': return 3;
    case 'E': case 'e': return 4;
    case 'F': case 'f': case 'A': case 'a': return 5;
    case 'S': case 's': return 6;
    default: return -1;
    }
}

static bool shown(const line *l, const filter *f, int nf)
{
    int i, min = -1;
    for (i = 0; i < nf; i++)
        if (strcmp(f[i].tag, "*") && !strcmp(f[i].tag, l->tag)) min = f[i].min;
    if (min < 0)
        for (i = 0; i < nf; i++)
            if (!strcmp(f[i].tag, "*")) min = f[i].min;
    if (min < 0) min = 0;
    return level_rank(l->level) >= min;
}

/* The local time of a moment, as logcat says it: "11-22 14:03:07.123". */
static void say_time(i64 ns, char *out, size_t cap, bool year)
{
    bool dst = false;
    i64 s = ns / 1000000000, days, y, m, d, rem, era, doe, yoe, doy, mp;
    int ms = (int)(ns / 1000000 % 1000);
    s += mg_time_utc_offset(s, &dst);
    days = s >= 0 ? s / 86400 : (s - 86399) / 86400;
    rem = s - days * 86400;
    /* Howard Hinnant's days-to-civil. */
    days += 719468;
    era = (days >= 0 ? days : days - 146096) / 146097;
    doe = days - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    if (year) snprintf(out, cap, "%04d-%02d-%02d %02d:%02d:%02d.%03d", (int)y, (int)m, (int)d, (int)(rem / 3600), (int)(rem / 60 % 60), (int)(rem % 60), ms);
    else snprintf(out, cap, "%02d-%02d %02d:%02d:%02d.%03d", (int)m, (int)d, (int)(rem / 3600), (int)(rem / 60 % 60), (int)(rem % 60), ms);
}

void adb_say_date(i64 ns, char *out, size_t cap)
{
    char t[40];
    say_time(ns, t, sizeof(t), true);
    t[16] = 0;
    mg_strlcpy(out, t, cap);
}

static bool print_line(adb_out *o, const line *l, int fmt, int pid)
{
    char when[40];
    switch (fmt) {
    case FMT_BRIEF: return adb_out_printf(o, 1, "%c/%-8s(%5d): %s\n", l->level, l->tag, pid, l->text);
    case FMT_TAG: return adb_out_printf(o, 1, "%c/%-8s: %s\n", l->level, l->tag, l->text);
    case FMT_PROCESS: return adb_out_printf(o, 1, "%c(%5d) %s  (%s)\n", l->level, pid, l->text, l->tag);
    case FMT_RAW: return adb_out_printf(o, 1, "%s\n", l->text);
    case FMT_TIME:
        say_time(l->time_ns, when, sizeof(when), false);
        return adb_out_printf(o, 1, "%s %c/%-8s(%5d): %s\n", when, l->level, l->tag, pid, l->text);
    default:
        say_time(l->time_ns, when, sizeof(when), false);
        return adb_out_printf(o, 1, "%s %5d %5u %c %-8s: %s\n", when, pid, (unsigned)l->tid, l->level, l->tag, l->text);
    }
}

static int usage(adb_out *o, const char *why)
{
    adb_out_printf(o, 2, "logcat: %s\nusage: logcat [-d] [-c] [-t N] [-v brief|threadtime|time|tag|raw|process] [-s] [TAG[:LEVEL]]...\n", why);
    return 1;
}

int adb_logcat(adb_out *o, int argc, char **argv)
{
    filter f[32];
    int nf = 0, fmt = FMT_THREADTIME, i, pid = 4242;
    bool dump = false, clear = false;
    long tail = -1;
    u64 at;
    /* ANDROID_LOG_TAGS as adb logcat exports it ("" mostly): read by the shell into argv as filters already. */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-d")) dump = true;
        else if (!strcmp(a, "-c")) clear = true;
        else if (!strcmp(a, "-s")) {
            if (nf < 32) {
                mg_strlcpy(f[nf].tag, "*", sizeof(f[nf].tag));
                f[nf++].min = 6;
            }
        } else if (!strcmp(a, "-v") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "brief")) fmt = FMT_BRIEF;
            else if (!strcmp(v, "time")) fmt = FMT_TIME;
            else if (!strcmp(v, "tag")) fmt = FMT_TAG;
            else if (!strcmp(v, "raw")) fmt = FMT_RAW;
            else if (!strcmp(v, "process")) fmt = FMT_PROCESS;
            else if (!strcmp(v, "threadtime")) fmt = FMT_THREADTIME;
            /* (long, color, usec, year, zone and the other modifiers: the format stays as it is.) */
        } else if ((!strcmp(a, "-t") || !strcmp(a, "-T")) && i + 1 < argc) {
            tail = strtol(argv[++i], NULL, 10);
            if (!strcmp(a, "-t")) dump = true;
        } else if (!strncmp(a, "-t", 2) && a[2]) {
            tail = strtol(a + 2, NULL, 10);
            dump = true;
        } else if (!strcmp(a, "-b") && i + 1 < argc) {
            i++;                       /* main, system, crash, all: one ring here */
        } else if (!strncmp(a, "--pid=", 6) || !strcmp(a, "-B") || !strcmp(a, "-D") || !strcmp(a, "-Q")) {
            /* one process here (phase 2 merges the others') */
        } else if (a[0] == '-') {
            return usage(o, "an option Megler's logcat does not have");
        } else if (nf < 32) {
            const char *colon = strrchr(a, ':');
            size_t n = colon ? (size_t)(colon - a) : strlen(a);
            if (n >= sizeof(f[nf].tag)) n = sizeof(f[nf].tag) - 1;
            memcpy(f[nf].tag, a, n);
            f[nf].tag[n] = 0;
            f[nf].min = colon ? level_rank(colon[1]) : 0;
            if (f[nf].min < 0) return usage(o, "a filter's level is one of V D I W E F S");
            nf++;
        }
    }
    /* (Into a pipe, whose next command reads what it wrote once it has ended: what there is, as -d.) */
    if (adb_out_buffered(o)) dump = true;
    mg_lock_acquire(&g_ring_lock);
    if (clear) {
        L.cleared = L.next;
        mg_lock_release(&g_ring_lock);
        return 0;
    }
    at = L.next > RING ? L.next - RING : 0;
    if (at < L.cleared) at = L.cleared;
    if (tail >= 0 && L.next - at > (u64)tail) at = L.next - (u64)tail;
    for (;;) {
        while (at < L.next) {
            line copy, *l = &L.ring[at % RING];
            bool ok = true;
            if (l->seq != at) {        /* overwritten while we printed: on to the oldest there is */
                at = L.next > RING ? L.next - RING : 0;
                continue;
            }
            at++;
            if (!shown(l, f, nf)) continue;
            copy = *l;
            copy.tag = mg_strdup(l->tag);
            copy.text = mg_strdup(l->text);
            mg_lock_release(&g_ring_lock);
            ok = print_line(o, &copy, fmt, pid);
            free(copy.tag);
            free(copy.text);
            mg_lock_acquire(&g_ring_lock);
            if (!ok) {
                mg_lock_release(&g_ring_lock);
                return 0;
            }
        }
        if (dump) break;
        /* Following: until the host closes the stream. */
        mg_cond_wait_ns(&g_ring_cond, &g_ring_lock, 250000000ull);
        if (adb_out_gone(o)) break;
    }
    mg_lock_release(&g_ring_lock);
    return 0;
}
