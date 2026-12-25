/*
 * The app's code compiled ahead of time, apart from ART itself (mg_aot.h): the plan by the phone's memory, the cut-off
 * compiles and the light compile after them, and the compile process's memory said as it goes.
 */
#include "mg_aot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bionic/mg_bionic.h"
#include "../host/mg_host.h"
#include "../mg_core.h"

#define MB(x) ((unsigned)((x) >> 20))

/* ------------------------------------------------------------------------------------------------ the plan */

/*
 * dex2oat as Android's installd runs it -- -Xms64m -Xmx512m (dalvik.vm.dex2oat-Xms, -Xmx), as many threads as there are
 * cores, here at most 4, and a swap file for the code it compiles (installd gives one always, kDefaultProvideSwapFile) --
 * but with 2 threads on a weak phone (MG_AOT_WEAK_PHONE_MB or less). Measured under qemu (Megler's own count of the
 * compile process's memory, the census's lines; 0.1.0.953 and this branch):
 *   - each thread compiling holds arenas of its own for the method it compiles, which go back to a pool that keeps them to
 *     the compile's end, and a stack committed whole (1 MB and Megler's 768 KB more, a Java thread's): Telegram 13.0.1
 *     (26 MB of DEX, filter speed) peaked at 159 MB with 4 threads and 141 with 2 (its arenas 53 MB and 37), in 57 s and
 *     95 s; on the HP Elite x3 Spotify's compile used 1.7 of the 4 cores on average (97 s of processor time in 56 s), its
 *     profile's layout of its DEX one thread's alone. One thread would save some 10 MB more and take twice as long again,
 *     past the shell's ten minutes on a Lumia 650 for a large app;
 *   - the heap stays as Android's: its start (-Xms) changed nothing -- Komi (16 MB of DEX) and Via (5 MB) the same to the
 *     megabyte with 32 MB and 64, their heaps 9 and 6 MB, Spotify's and Telegram's 66 and 52 MB of classes and strings
 *     past both -- and its most (-Xmx) is addresses alone now (ART's spaces are committed as touched, bionic/mg_libc_mem.c,
 *     zero_lazy_wanted), where a smaller one would fail a big app's compile that Android's does not.
 * The swap file is a view of a file (mg_libc_mem.c, mmap: the runtime's writable shared mappings), so the compiled code
 * dex2oat keeps to the end -- Telegram's 96 MB, Play Store 53.7's whole compile 187 MB of code -- is the file's pages, not
 * the process's commit: Telegram's compile at most 276 MB before (its DEX a copy, no swap file, ART's spaces committed
 * whole), 159 after. dex2oat takes it for 2 DEX files and 20 MB of DEX or more (UseSwap), as on Android, said so by
 * compile_app (artvm/mg_artvm.c, SWAP_DEX).
 */
void mg_aot_plan_for(u64 physical, u32 cores, mg_aot_plan *out)
{
    const u32 most = cores && cores < 4 ? cores : 4;
    memset(out, 0, sizeof(*out));
    out->physical = physical;
    out->weak = physical && physical <= ((u64)MG_AOT_WEAK_PHONE_MB << 20);
    out->threads = out->weak && most > 2 ? 2 : most;
    out->heap_start_mb = 64;
    out->heap_max_mb = 512;
    out->swap = true;
    out->said = "the phone's";
}

static void mb_flag(const char *rest, void *user)
{
    char *end = NULL;
    long n = strtol(rest, &end, 10);
    if (end != rest && n > 0 && n <= 65536) *(u64 *)user = (u64)n << 20;
}

static void threads_flag(const char *rest, void *user)
{
    char *end = NULL;
    long n = strtol(rest, &end, 10);
    if (end != rest && n >= 1 && n <= 8) *(u32 *)user = (u32)n;
}

void mg_aot_plan_here(mg_aot_plan *out, char *said, size_t cap)
{
    u64 physical = mg_mem_physical(), flagged = 0;
    u32 threads = 0;
    const char *from = "the phone's";
    char memory[64];
    mg_flags_each("art-aot-memory-", mb_flag, &flagged);
    if (flagged) {
        physical = flagged;
        from = "the flag art-aot-memory-<MB>'s";
    }
    mg_aot_plan_for(physical, (u32)mg_cpu_count(), out);
    out->said = from;
    mg_flags_each("art-aot-threads-", threads_flag, &threads);
    if (threads) out->threads = threads;
    if (mg_flag("art-aot-no-swap")) out->swap = false;
    else if (mg_flag("art-aot-swap-always")) out->swap_always = true;
    if (physical) snprintf(memory, sizeof(memory), "%s %u MB of memory%s", from, MB(physical), out->weak ? ", a weak phone's" : "");
    else snprintf(memory, sizeof(memory), "the phone's memory not known");
    snprintf(said, cap, "%s: %u thread%s%s, its heap %u MB to start and %u at most, %s", memory, (unsigned)out->threads, out->threads == 1 ? "" : "s",
             threads ? " (the flag art-aot-threads-<n>)" : "", (unsigned)out->heap_start_mb, (unsigned)out->heap_max_mb,
             !out->swap ? "no swap file (the flag art-aot-no-swap)" : out->swap_always ? "a swap file for its code whatever its size (the flag art-aot-swap-always)"
                        : "a swap file for its code");
}

/* ------------------------------------------------------------------------------------- the cut-off compiles */

static bool ends_with(const char *text, size_t n, const char *tail)
{
    size_t k = strlen(tail);
    return n >= k && !memcmp(text + n - k, tail, k);
}

bool mg_aot_stamp_cut(const char *text, size_t n)
{
    if (!text) return false;
    while (n && (text[n - 1] == '\n' || text[n - 1] == '\r')) n--;
    return ends_with(text, n, ": started") || ends_with(text, n, ": started out of sight") || ends_with(text, n, ": started out of sight again") ||
           ends_with(text, n, "; splits started");
}

mg_aot_level mg_aot_level_for(u32 cutoffs, bool full, bool light, const char **why)
{
    if (full) {
        *why = "the flag art-aot-full";
        return MG_AOT_FULL;
    }
    if (light) {
        *why = "the flag art-aot-light";
        return MG_AOT_LIGHT;
    }
    if (cutoffs >= MG_AOT_NONE_AFTER) {
        *why = "its compiles were cut off by their process's end four times, the last two light ones";
        return MG_AOT_NONE;
    }
    if (cutoffs >= MG_AOT_LIGHT_AFTER) {
        *why = "its compiles were cut off by their process's end twice";
        return MG_AOT_LIGHT;
    }
    *why = cutoffs ? "its compile was cut off by its process's end once" : "";
    return MG_AOT_FULL;
}

u32 mg_aot_cutoffs_read(const char *path)
{
    size_t n = 0;
    char *text = path ? (char *)mg_file_read_all(path, &n) : NULL;
    unsigned v = 0;
    char line[32];
    if (!text) return 0;
    snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) - 1 ? n : sizeof(line) - 1), text);
    free(text);
    return sscanf(line, "cut off %u", &v) == 1 ? (u32)v : 0;
}

bool mg_aot_cutoffs_write(const char *path, u32 cutoffs, const char *last)
{
    char *text;
    bool ok;
    if (!path) return false;
    if (!cutoffs) {
        mg_stat st;
        return mg_path_remove(path, NULL) || !mg_path_stat(path, &st, NULL);
    }
    text = mg_sprintf("cut off %u\nthe last: %s\n", (unsigned)cutoffs, last ? last : "");
    ok = mg_file_write_all(path, text, strlen(text));
    free(text);
    return ok;
}

bool mg_aot_cutoffs_of_apk(const char *path, u64 apk_size)
{
    size_t n = 0;
    char *text = path ? (char *)mg_file_read_all(path, &n) : NULL, *z, *at;
    unsigned long long size = 0;
    bool same;
    if (!text) return false;
    if (!(z = (char *)malloc(n + 1))) {
        free(text);
        return false;
    }
    memcpy(z, text, n);
    z[n] = 0;
    free(text);
    at = strstr(z, "the last: apk ");
    same = at && sscanf(at + 14, "%llu", &size) == 1 && (u64)size == apk_size;
    free(z);
    return same;
}

/* ------------------------------------------------------------------------------------------ the census */

void mg_aot_census_take(mg_aot_census *c, bool largest)
{
    memset(c, 0, sizeof(*c));
    c->commit_shared = (u64)-1;
    c->commit_said = mg_mem_commit_charge(&c->commit_private, &c->commit_shared);
    c->peak_said = mg_mem_commit_peak(&c->commit_peak);
    c->limit = mg_mem_limit();
    mg_mmap_usage(&c->anon, &c->copies);
    mg_mmap_zero_lazy(&c->zero_mapped, &c->zero_touched);
    mg_mmap_view_usage(&c->views_shm, &c->views_files);
    c->shared_views = mg_mmap_shared_views();
    c->malloc_bytes = mg_g_malloc_bytes();
    if (largest) mg_mmap_census(c->largest, sizeof(c->largest));
}

u64 mg_aot_census_figure(const mg_aot_census *c)
{
    if (c->commit_said) return c->commit_private + (c->commit_shared != (u64)-1 ? c->commit_shared : 0);
    return c->anon + c->copies + c->malloc_bytes;
}

void mg_aot_census_say(char *out, size_t cap, const char *when, const mg_aot_census *c)
{
    char head[240];
    size_t n;
    if (!cap) return;
    if (c->commit_said) {
        if (c->commit_shared != (u64)-1)
            snprintf(head, sizeof(head), "committed %u MB of the process's own and %u MB of the sections it made", MB(c->commit_private), MB(c->commit_shared));
        else
            snprintf(head, sizeof(head), "committed %u MB of the process's own", MB(c->commit_private));
        n = strlen(head);
        if (c->peak_said) snprintf(head + n, sizeof(head) - n, " (at most %u MB of its own so far)", MB(c->commit_peak));
    } else {
        snprintf(head, sizeof(head), "%u MB as the layer counts it (the host says no commit)", MB(mg_aot_census_figure(c)));
    }
    n = strlen(head);
    if (c->limit) snprintf(head + n, sizeof(head) - n, ", of the %u MB Windows allows the app now", MB(c->limit));
    snprintf(out, cap,
             "the compile's memory %s, %.1f s in: %s; the app's mappings %u MB anonymous and %u MB copies of files, malloc %u MB; ART's spaces "
             "mapped as zero so far %u MB, %u MB of them touched; views, not committed: of files %u MB (%u writable ones made so far), of shared "
             "memory %u MB%s%s",
             when, c->seconds, head, MB(c->anon), MB(c->copies), MB(c->malloc_bytes), MB(c->zero_mapped), MB(c->zero_touched), MB(c->views_files),
             (unsigned)c->shared_views, MB(c->views_shm), c->largest[0] ? "; the largest mappings: " : "", c->largest);
}

/*
 * The watch: its thread samples the figure every 100 ms, and takes the whole census -- the largest mappings with it -- at
 * each new most. What lives a tenth of a second or less may fall between two samples; Windows' own count of the most the
 * process committed (commit_peak) is in every line.
 */
static mg_lock g_watch_lock = MG_LOCK_INIT;   /* over W.peak and W.peak_figure */
static struct {
    mg_thread *thread;
    volatile i32 running;
    u64 t0;
    char what[96];
    mg_aot_census peak;
    u64 peak_figure;
} W;

static double watch_seconds(void) { return (double)(mg_time_monotonic_ns() - W.t0) / 1e9; }

static void watch_sample(void)
{
    mg_aot_census c;
    mg_aot_census_take(&c, false);
    if (mg_aot_census_figure(&c) <= W.peak_figure) return;
    mg_aot_census_take(&c, true);
    c.seconds = watch_seconds();
    mg_lock_acquire(&g_watch_lock);
    if (mg_aot_census_figure(&c) > W.peak_figure) {
        W.peak = c;
        W.peak_figure = mg_aot_census_figure(&c);
    }
    mg_lock_release(&g_watch_lock);
}

static void watch_say(const char *when, const mg_aot_census *c);

/* (The flag trace-aot-memory: the census every 5 s as well, the compile's course.) */
static MG_HOSTCB void watch_loop(void *unused)
{
    const bool trace = mg_flag("trace-aot-memory");
    u32 ticks = 0;
    (void)unused;
    while (W.running) {
        mg_sleep_ns(100000000ull);
        if (!W.running) break;
        watch_sample();
        if (trace && ++ticks % 50 == 0) {
            mg_aot_census c;
            mg_aot_census_take(&c, true);
            c.seconds = watch_seconds();
            watch_say("as it goes", &c);
        }
    }
}

static void watch_say(const char *when, const mg_aot_census *c)
{
    char line[1400], at[160];
    snprintf(at, sizeof(at), "of %s %s", W.what, when);
    mg_aot_census_say(line, sizeof(line), at, c);
    mg_info("art: %s", line);
}

void mg_aot_watch_begin(const char *what)
{
    mg_aot_census c;
    if (W.running) return;
    W.t0 = mg_time_monotonic_ns();
    snprintf(W.what, sizeof(W.what), "%s", what ? what : "");
    mg_aot_census_take(&c, true);
    watch_say("at its start", &c);
    mg_lock_acquire(&g_watch_lock);
    W.peak = c;
    W.peak_figure = mg_aot_census_figure(&c);
    mg_lock_release(&g_watch_lock);
    W.running = 1;
    W.thread = mg_thread_start(watch_loop, NULL, 64u << 10, "aot memory");
    if (!W.thread) W.running = 0;
}

void mg_aot_watch_end(void)
{
    mg_aot_census c, peak;
    if (!W.thread) return;
    W.running = 0;
    mg_thread_join(W.thread);
    W.thread = NULL;
    watch_sample();
    mg_lock_acquire(&g_watch_lock);
    peak = W.peak;
    mg_lock_release(&g_watch_lock);
    watch_say("at its peak", &peak);
    mg_aot_census_take(&c, true);
    c.seconds = watch_seconds();
    watch_say("at its end", &c);
}
