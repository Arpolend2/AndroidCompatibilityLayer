/* The log, a lock's holder as the hang report sees it, the allocator wrappers and the trace. (The file helpers that need no OS call of their own are the host layer's: host/mg_host_common.c.) */
#include "mg_base.h"
#include "host/mg_host.h"

#include <stdio.h>

/* ------------------------------------------------------- a lock's holder */

void mg_holder_take(mg_holder *h, const char *what)
{
    const u64 now = mg_time_monotonic_ns();
    mg_atomic_add(&h->seq, 1);
    h->since = now;
    h->what = what;
    h->owner = mg_thread_self_id();
    mg_atomic_add(&h->seq, 1);
}

void mg_holder_let_go(mg_holder *h)
{
    mg_atomic_add(&h->seq, 1);
    h->owner = 0;
    h->what = NULL;
    mg_atomic_add(&h->seq, 1);
}

bool mg_holder_mine(const mg_holder *h)
{
    const u32 owner = h->owner;
    return owner && owner == mg_thread_self_id();
}

bool mg_holder_look(mg_holder *h, mg_hold_seen *seen, char *text, size_t size)
{
    int tries;
    for (tries = 0; tries < 1000; tries++) {
        /* (mg_atomic_add of nothing: a read with the barriers the holder's writes have.) */
        const i32 seq = mg_atomic_add(&h->seq, 0);
        u64 now;
        if (seq & 1) {
            mg_thread_yield();
            continue;
        }
        seen->owner = h->owner;
        seen->since = h->since;
        seen->what = h->what;
        if (size) {
            /* A byte at a time, up to its end or `size`: once the hold is over, the frame the line was in holds anything. */
            size_t i = 0;
            if (seen->owner && seen->what)
                for (; i + 1 < size && seen->what[i]; i++) text[i] = seen->what[i];
            text[i] = 0;
        }
        now = mg_time_monotonic_ns();
        if (mg_atomic_add(&h->seq, 0) != seq) continue;
        if (!seen->owner) break;
        seen->held_ns = mg_held_ns(seen->since, now);
        return true;
    }
    /* Nobody holds it -- or it changed hands faster than it could be looked at, which is no lock standing still either. */
    memset(seen, 0, sizeof(*seen));
    if (size) text[0] = 0;
    return false;
}

/* ------------------------------------------------------------------- log */

static mg_log_sink g_sink;
static void *g_sink_user;
static int g_min_level = MG_LOG_INFO;
static mg_lock g_log_lock = MG_LOCK_NAMED("the log's lock");
/* Who holds g_log_lock (mg_log_holder): the host thread, since when, and the line, in its own frame while it writes it. */
static mg_holder g_log_hold = MG_HOLDER_INIT;

void mg_log_set_sink(mg_log_sink sink, void *user)
{
    g_sink = sink;
    g_sink_user = user;
}

void mg_log_get_sink(mg_log_sink *sink, void **user)
{
    *sink = g_sink;
    *user = g_sink_user;
}

void mg_log_set_level(int min_level) { g_min_level = min_level; }

static void (*volatile g_tap)(int level, const char *line);
void mg_log_set_tap(void (*tap)(int level, const char *line)) { g_tap = tap; }

void mg_logv(int level, const char *fmt, va_list ap)
{
    char line[1024];
    void (*tap)(int, const char *) = g_tap;
    if (level < g_min_level && !tap) return;
    vsnprintf(line, sizeof(line), fmt, ap);
    /* The adb daemon's logcat (adb/mg_adb_log.c) has every line, those below the level too, as Android's logd has Log.d's. */
    if (tap) {
        tap(level, line);
        if (level < g_min_level) return;
    }
    if (mg_holder_mine(&g_log_hold)) {
        /*
         * A fault or an exception on this thread while it writes a line, which the handler reports through the log too:
         * the lock is this thread's already, and taken again it would never come (the profiler's thread stood so, and
         * every thread that logged after it). The line goes out without it.
         */
        mg_host_print(line);
        if (g_sink) g_sink(level, line, g_sink_user);
        return;
    }
    mg_lock_acquire(&g_log_lock);
    mg_holder_take(&g_log_hold, line);
    mg_host_print(line);
    mg_holder_let_go(&g_log_hold);
    mg_lock_release(&g_log_lock);
    /*
     * The sink past the lock, which keeps only the host's own lines whole (a debugger's, standard error). The shell's sink
     * writes a line to its file at once when it must -- a fault's report, the core's word on a process about to end --
     * and on a phone's flash that is a millisecond or more a line, and longer while another thread puts a file on the disk
     * (SQLite's fsync): under the lock every thread that logged meanwhile waited for it. Tuya Smart's main thread and
     * another waited so in mg_logv while a fault's report wrote its 161 trace lines one by one (0.1.0.671). The sink keeps
     * its own order (megler.h).
     */
    if (g_sink) g_sink(level, line, g_sink_user);
}

/* (The line is in the holder's frame, which stays while it holds the lock: copied while the hold is still the one seen.) */
bool mg_log_holder(mg_hold_seen *seen, char *line, size_t size) { return mg_holder_look(&g_log_hold, seen, line, size); }

void mg_log_unlocked(int level, const char *line)
{
    mg_host_print(line);
    if (g_sink) g_sink(level, line, g_sink_user);
}

void mg_log(int level, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    mg_logv(level, fmt, ap);
    va_end(ap);
}

void mg_fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    mg_logv(MG_LOG_ERROR, fmt, ap);
    va_end(ap);
    abort();
}

#if defined(MG_CORE_ELF)
/*
 * A line the host layer has written: on desktop Windows that layer is Megler.exe's (docs/DESKTOP.md), whose own mg_log
 * (host/win32/mg_host_base.c) formats with Windows' C library and hands the line here, to go where the core's lines go.
 */
MG_EXPORT void mg_log_line(int level, const char *line) { mg_log(level, "%s", line); }
#endif

/* ---------------------------------------------------------------- the trace
 *
 * A ring of the last few hundred things the layer did for the app: cheap to
 * write (no lock, no file), read only when something has gone wrong, when the
 * crash report prints it. What a log line a second could never show -- the
 * hundred calls before a failure -- is here.
 */
#define TRACE_SLOTS 4096
#define TRACE_TEXT 108
static struct {
    u32 ms, thread;
    char text[TRACE_TEXT];
} g_trace[TRACE_SLOTS];
static volatile i32 g_trace_next;
/*
 * The flag trace-live: each thing done is said in the log too, as it is done, at most 30000 of them -- for an app
 * that ends its process itself, before any fault's report could say the trace (TikTok Lite's libmetasec_ov.so).
 * Read once the data folder is known (mg_flag is false before), and kept.
 */
static volatile i32 g_trace_live = -1, g_trace_live_lines;
const char *megler_data_dir(void);
bool mg_flag(const char *name);

void mg_trace(const char *fmt, ...)
{
    u32 slot = (u32)(mg_atomic_add(&g_trace_next, 1) - 1) % TRACE_SLOTS;
    va_list ap;
    g_trace[slot].ms = (u32)(mg_time_monotonic_ns() / 1000000ull);
    g_trace[slot].thread = mg_thread_self_id();
    va_start(ap, fmt);
    vsnprintf(g_trace[slot].text, TRACE_TEXT, fmt, ap);
    va_end(ap);
    if (g_trace_live < 0 && megler_data_dir()[0]) g_trace_live = mg_flag("trace-live") ? 1 : 0;
    if (g_trace_live > 0 && mg_atomic_add(&g_trace_live_lines, 1) <= 30000)
        mg_info("live: %u ms %u %s", (unsigned)g_trace[slot].ms, (unsigned)g_trace[slot].thread, g_trace[slot].text);
}

void mg_trace_dump(int level, int newest)
{
    u32 end = (u32)g_trace_next, count = end < TRACE_SLOTS ? end : TRACE_SLOTS, i;
    if (newest > 0 && (u32)newest < count) count = (u32)newest;
    mg_log(level, "trace: the last %u things done, oldest first (milliseconds, thread, what)", (unsigned)count);
    for (i = end - count; i != end; i++) {
        u32 slot = i % TRACE_SLOTS;
        mg_log(level, "trace: %u %u %s", (unsigned)g_trace[slot].ms, (unsigned)g_trace[slot].thread, g_trace[slot].text);
    }
}

/* Notes already made, by a hash of their text; a collision only loses a repeat of another note. */
#define NOTE_SLOTS 512
static u32 g_notes[NOTE_SLOTS];
static mg_lock g_note_lock = MG_LOCK_INIT;

void mg_note_once(const char *fmt, ...)
{
    char line[512];
    va_list ap;
    u32 h = 2166136261u, i;
    const char *p;
    bool seen = false;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    for (p = line; *p; p++) h = (h ^ (u8)*p) * 16777619u;
    if (!h) h = 1;
    mg_lock_acquire(&g_note_lock);
    for (i = 0; i < NOTE_SLOTS; i++) {
        u32 slot = (h + i) % NOTE_SLOTS;
        if (g_notes[slot] == h) { seen = true; break; }
        if (!g_notes[slot]) { g_notes[slot] = h; break; }
    }
    mg_lock_release(&g_note_lock);
    if (!seen) mg_log(MG_LOG_WARN, "%s", line);
}

/* ---------------------------------------------------------------- memory */

/*
 * An allocation of the core's own that found no room: in a 32-bit process a want of addresses, the heap's malloc needing a
 * free stretch for a segment or for the block itself. One of the reserves of addresses (mg_host.h) is given for it, the
 * smallest that holds it, and it is tried once more there; mg_alloc ends the process only after that. South Park: Phone
 * Destroyer ended so on 0.1.0.844 (ANGLE), the core's 8 MB for a 1920x1080 picture of a film of Unity's, with both
 * reserves still kept. True: one was given, try again.
 */
static bool reserve_for(size_t n) { return mg_host_reserve_free_for(n ? n : 1, "an allocation of the core's own that found no room"); }

void *mg_try_alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p && reserve_for(n)) p = calloc(1, n ? n : 1);
    return p;
}

void *mg_alloc(size_t n)
{
    void *p = mg_try_alloc(n);
    if (!p) mg_fatal("out of memory (%u bytes)", (unsigned)n);
    return p;
}

void *mg_realloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q && reserve_for(n)) q = realloc(p, n ? n : 1);
    if (!q) mg_fatal("out of memory (%u bytes)", (unsigned)n);
    return q;
}

/*
 * Big blocks. A block of the heap's of more than some 508 KB is an allocation of its own, made where Windows has room from
 * the bottom up, among the heap's segments of 1 MB, the Java heap's arenas and the threads' stacks, which come and go by the
 * hundred; a big one given back leaves the lowest free stretch, and the next segment goes into it. Facebook's process
 * (HP Elite x3, 0.1.0.876) scrolling its feed: its pictures' pixels of 1 to 12 MB came and went down there, and after two
 * minutes its 365 MB of free addresses were in stretches of 11 MB at most -- 604 allocations of 1 MB between them -- and a
 * 1520x2048 picture (12 MB) found no room: OutOfMemoryError, and the app ended itself.
 *
 * So in a 32-bit process such a block goes at the top of what is free (mg_mem_reserve_high), where the app's own mappings and
 * views go (bionic/mg_libc_mem.c, "the two ends"): into the free stretches the DEX files' views leave where their code is
 * (mg_dvm_dex.c), into the gaps between the system's DLLs, and below the views; given back, its stretch is had again by the
 * next such block, the bottom's 1 MB allocations reaching it only when nothing below is free. Where nothing holds it, the
 * smallest reserve of addresses that does gives it its top and stays a reserve with the rest (mg_host_reserve_carve). Each
 * is known by its base (sorted, for mg_big_free and the address map's names); a block under 512 KB, or any where the flag
 * big-blocks-low says so or on a 64-bit host, is the heap's as before, and mg_big_free frees it so.
 */
#define BIG_LEAST ((size_t)512 << 10)

typedef struct big_block {
    u8 *at;
    size_t size;
    const char *whose;
    bool pixels;                         /* a bitmap's pixels of 1 MB or more (mg_big_alloc_pixels): counted live */
    bool heap;                           /* the heap's (a 64-bit host's, in the tests): freed with free */
} big_block;

static mg_lock g_big_lock = MG_LOCK_INIT;
static big_block *g_big;
static u32 g_nbig, g_big_cap;
static u64 g_big_bytes;
static volatile i32 g_big_high = 1;

void mg_big_set_high(int on) { g_big_high = on ? 1 : 0; }

/* Where `p` is or would go in the sorted list; with the lock held. */
static u32 big_index(const void *p)
{
    u32 lo = 0, hi = g_nbig;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if ((mg_addr)g_big[mid].at < (mg_addr)p) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* With the lock held: the block known by its base. False: no room in the list. */
static bool big_note(u8 *p, size_t size, const char *whose, bool pixels, bool heap)
{
    u32 i;
    if (g_nbig == g_big_cap) {
        u32 cap = g_big_cap ? g_big_cap * 2 : 64;
        big_block *grown = (big_block *)realloc(g_big, sizeof(*grown) * cap);
        if (!grown) return false;
        g_big = grown;
        g_big_cap = cap;
    }
    i = big_index(p);
    memmove(&g_big[i + 1], &g_big[i], sizeof(*g_big) * (g_nbig - i));
    g_big[i].at = p;
    g_big[i].size = size;
    g_big[i].whose = whose;
    g_big[i].pixels = pixels;
    g_big[i].heap = heap;
    g_nbig++;
    g_big_bytes += size;
    return true;
}

/*
 * The bitmaps' region. Big blocks at the top were not enough under ART: Facebook on 0.1.0.940 ended on a Bitmap of
 * 1517x2048 (12 MB) with 133 MB of addresses free, the largest stretch 9.5 MB -- its ~100 MB of free addresses at the bottom
 * cut up between 290 threads' stacks and the host heap's blocks, the top packed with ART's mappings and the DEX files'
 * views, and both reserves of addresses spent on other allocations before. So pixels of 1 MB or more have a region of their
 * own: 64 MB (the flag bitmap-region-<MB>; 0 for none), reserved at the top of the free addresses once the app's live
 * pixels in such blocks come to 16 MB (bitmap-region-from-<MB>; 0: at the first block, as 0.1.0.941 did), in a 32-bit
 * process -- Facebook's within seconds of its start, while the addresses are still whole, but not Spotify's, whose 2 MB on
 * 941 took the whole region and 79 MB of its free addresses with it -- and given out in grains of 64 KB, best fit (the
 * smallest free run that holds a block, of those the highest, the block at its top), committed as given and decommitted as
 * given back. Facebook keeps 42 to 51
 * MB of such pixels live in some 13 blocks: the region holds them with room for the next. A block that does not fit, or
 * any where there is no region, goes where other big blocks go (mg_big_alloc); how many did is counted (mg_big_region_stats).
 */
#define REGION_GRAIN ((size_t)64 << 10)
#define REGION_LEAST ((size_t)1 << 20)

static volatile i32 g_region_mb = 64, g_region_from_mb = 16;
static bool g_region_any_host, g_region_tried;
static u8 *g_region, *g_region_map;      /* the region; per grain 1 where a block has it */
static u32 g_region_grains, g_region_used, g_region_blocks, g_region_past;
static u64 g_pixels_live;                /* the pixels in blocks of 1 MB or more now, in the region or not */

void mg_big_set_region(u32 mb, u32 from_mb)
{
    g_region_mb = (i32)(mb > 512 ? 512 : mb);
    g_region_from_mb = (i32)(from_mb > 512 ? 512 : from_mb);
}

/* Whether this process has a region to want: a 32-bit one (or the tests'), big blocks at the top, a size. */
static bool region_wanted(void) { return g_region_mb > 0 && g_big_high && (sizeof(void *) == 4 || g_region_any_host); }

/* With the lock held: whether `p` is in the region. */
static bool region_has(const void *p)
{
    return g_region && (const u8 *)p >= g_region && (const u8 *)p < g_region + (size_t)g_region_grains * REGION_GRAIN;
}

/* With the lock held: the region, reserved now where it was not yet (once) and `live` (the app's live big pixels, the next block's with them) is enough. */
static bool region_ready(u64 live)
{
    size_t size;
    u8 *p, *map;
    if (g_region) return true;
    if (g_region_tried || !region_wanted() || live < ((u64)g_region_from_mb << 20)) return false;
    g_region_tried = true;
    size = (size_t)g_region_mb << 20;
    map = (u8 *)calloc(size / REGION_GRAIN, 1);
    p = map ? (u8 *)mg_mem_reserve_high(size) : NULL;
    if (!p) {
        free(map);
        mg_warn("big blocks: no free stretch of %u MB for the bitmaps' region: bitmaps' pixels go where other big blocks go", (unsigned)g_region_mb);
        return false;
    }
    g_region = p;
    g_region_map = map;
    g_region_grains = (u32)(size / REGION_GRAIN);
    g_region_used = g_region_blocks = g_region_past = 0;
    mg_info("big blocks: the bitmaps' region, %u MB at %p, reserved now: the app's live bitmaps' pixels in blocks of 1 MB or more come "
            "to %u MB with the next, from %u MB on (the flags bitmap-region-<MB>, 0 for none, and bitmap-region-from-<MB>)", (unsigned)g_region_mb,
            (void *)p, (unsigned)(live >> 20), (unsigned)g_region_from_mb);
    return true;
}

/* With the lock held: `grains` of the region, best fit, at the top of the run they are in; NULL where no run holds them. */
static u8 *region_take(u32 grains)
{
    u32 i = 0, best_at = 0, best_len = 0;
    while (i < g_region_grains) {
        u32 start;
        if (g_region_map[i]) {
            i++;
            continue;
        }
        start = i;
        while (i < g_region_grains && !g_region_map[i]) i++;
        if (i - start >= grains && (!best_len || i - start <= best_len)) {
            best_at = start;
            best_len = i - start;
        }
    }
    if (!best_len) return NULL;
    best_at += best_len - grains;
    memset(g_region_map + best_at, 1, grains);
    g_region_used += grains;
    g_region_blocks++;
    return g_region + (size_t)best_at * REGION_GRAIN;
}

/* With the lock held: a block's grains free again. */
static void region_give(u8 *p, size_t size)
{
    const u32 at = (u32)((size_t)(p - g_region) / REGION_GRAIN), grains = (u32)(size / REGION_GRAIN);
    memset(g_region_map + at, 0, grains);
    g_region_used -= grains;
    g_region_blocks--;
}

void *mg_big_alloc_pixels(size_t n, const char *whose)
{
    const size_t size = (n + REGION_GRAIN - 1) & ~(REGION_GRAIN - 1);
    u8 *p = NULL;
    u32 i;
    if (n < REGION_LEAST || size < n || !region_wanted()) return mg_big_alloc(n, whose);
    mg_lock_acquire(&g_big_lock);
    if (region_ready(g_pixels_live + size) && (p = region_take((u32)(size / REGION_GRAIN))) == NULL) g_region_past++;
    mg_lock_release(&g_big_lock);
    if (p && mg_mem_commit(p, size, MG_PROT_RW)) {
        bool noted;
        mg_lock_acquire(&g_big_lock);
        noted = big_note(p, size, whose, true, false);
        if (noted) g_pixels_live += size;
        mg_lock_release(&g_big_lock);
        if (noted) return p;
    }
    if (p) {
        (void)mg_mem_decommit(p, size);
        mg_lock_acquire(&g_big_lock);
        region_give(p, size);
        g_region_past++;
        mg_lock_release(&g_big_lock);
    }
    /* Where big blocks go, counted live all the same: the heap's (a 64-bit host's, in the tests) known by its base too. */
    p = (u8 *)mg_big_alloc(n, whose);
    if (!p) return NULL;
    mg_lock_acquire(&g_big_lock);
    i = big_index(p);
    if (i < g_nbig && g_big[i].at == p) {
        g_big[i].pixels = true;
        g_pixels_live += g_big[i].size;
    } else if (big_note(p, n, whose, true, true)) {
        g_pixels_live += n;
    }
    mg_lock_release(&g_big_lock);
    return p;
}

bool mg_big_region_stats(u64 *used, u64 *size, u32 *blocks, u32 *past, u64 *largest_free)
{
    u32 i = 0, best = 0;
    bool have;
    mg_lock_acquire(&g_big_lock);
    have = g_region != NULL;
    if (have) {
        while (i < g_region_grains) {
            u32 start;
            if (g_region_map[i]) {
                i++;
                continue;
            }
            start = i;
            while (i < g_region_grains && !g_region_map[i]) i++;
            if (i - start > best) best = i - start;
        }
        if (used) *used = (u64)g_region_used * REGION_GRAIN;
        if (size) *size = (u64)g_region_grains * REGION_GRAIN;
        if (blocks) *blocks = g_region_blocks;
        if (past) *past = g_region_past;
        if (largest_free) *largest_free = (u64)best * REGION_GRAIN;
    }
    mg_lock_release(&g_big_lock);
    return have;
}

bool mg_big_region_for_tests(u32 mb, u32 from_mb)
{
    bool done = false;
    mg_lock_acquire(&g_big_lock);
    if (!g_region || !g_region_blocks) {
        if (g_region) mg_mem_release(g_region, (size_t)g_region_grains * REGION_GRAIN);
        free(g_region_map);
        g_region = g_region_map = NULL;
        g_region_grains = g_region_used = g_region_blocks = g_region_past = 0;
        g_region_tried = false;
        g_region_any_host = mb != 0;
        g_region_mb = mb ? (i32)mb : 64;
        g_region_from_mb = mb ? (i32)from_mb : 16;
        done = true;
    }
    mg_lock_release(&g_big_lock);
    return done;
}

void *mg_big_alloc(size_t n, const char *whose)
{
    const size_t size = (n + 0xFFFF) & ~(size_t)0xFFFF;
    u8 *p;
    bool noted;
    if (sizeof(void *) != 4 || !g_big_high || n < BIG_LEAST || size < n) return mg_try_alloc(n);
    p = (u8 *)mg_mem_reserve_high(size);
    if (p && !mg_mem_commit(p, size, MG_PROT_RW)) {
        mg_mem_release(p, size);
        p = NULL;
    }
    if (!p) p = (u8 *)mg_host_reserve_carve(size, whose ? whose : "a big block of the core's");
    /* (A reserve whose place another thread took meanwhile was given back whole: there is room there now.) */
    if (!p && (p = (u8 *)mg_mem_reserve_high(size)) != NULL && !mg_mem_commit(p, size, MG_PROT_RW)) {
        mg_mem_release(p, size);
        p = NULL;
    }
    if (!p) return NULL;
    mg_lock_acquire(&g_big_lock);
    noted = big_note(p, size, whose, false, false);
    mg_lock_release(&g_big_lock);
    if (!noted) {
        mg_mem_release(p, size);
        return NULL;
    }
    return p;
}

void mg_big_free(void *p)
{
    size_t size = 0;
    bool in_region, heap = false;
    u32 i;
    if (!p) return;
    mg_lock_acquire(&g_big_lock);
    i = big_index(p);
    if (i < g_nbig && g_big[i].at == (u8 *)p) {
        size = g_big[i].size;
        heap = g_big[i].heap;
        if (g_big[i].pixels) g_pixels_live -= size;
        g_big_bytes -= size;
        memmove(&g_big[i], &g_big[i + 1], sizeof(*g_big) * (g_nbig - i - 1));
        g_nbig--;
    }
    in_region = size && region_has(p);
    mg_lock_release(&g_big_lock);
    if (in_region) {
        /* (Its memory given back before its grains are free: then no one else's block can be in them yet.) */
        (void)mg_mem_decommit(p, size);
        mg_lock_acquire(&g_big_lock);
        region_give((u8 *)p, size);
        mg_lock_release(&g_big_lock);
    } else if (size && !heap) {
        mg_mem_release(p, size);
    } else {
        free(p);
    }
}

const char *mg_big_whose(const void *base)
{
    const char *whose = NULL;
    u32 i;
    mg_lock_acquire(&g_big_lock);
    /* (The region's own base, or a part of it no block starts at: the region's name.) */
    if (region_has(base)) whose = "the bitmaps' region";
    i = big_index(base);
    if (i < g_nbig && g_big[i].at == (const u8 *)base && (const u8 *)base != g_region)
        whose = g_big[i].whose ? g_big[i].whose : "big blocks of the core's";
    mg_lock_release(&g_big_lock);
    return whose;
}

u32 mg_big_count(u64 *bytes)
{
    u32 n;
    mg_lock_acquire(&g_big_lock);
    n = g_nbig;
    if (bytes) *bytes = g_big_bytes;
    mg_lock_release(&g_big_lock);
    return n;
}

/*
 * The threads' stacks' region. A guest thread's stack was Windows' own, made by CreateThread from the bottom of the free
 * addresses up, among the heap's segments of 1 MB and what comes and goes there: Facebook under ART (HP Elite x3, 0.1.0.940)
 * had 240 to 290 threads, their stacks 160 to 206 MB of its 2 GB, cut in with the host heap's blocks at the bottom, and at
 * its OutOfMemoryError 133 MB were free in 215 stretches, the largest 9.5 MB; on 0.1.0.942 its largest fell from 306 MB to
 * 5 in 70 seconds as its threads went from 134 to 243, and Hermes, which wants 8 MB in one piece for its young generation,
 * ended the app. So a guest thread runs on a stack of this region (bionic/mg_pthread.c, region_main): pieces of 16 MB, each
 * reserved when the stacks need one -- an app of 60 threads takes four, Facebook some eleven -- up to 256 MB in all,
 * Facebook's most with room to spare (the flag stack-region-<MB>, 0 to 512; 0 or no-stack-region: none), in a 32-bit
 * process. A piece goes at the top of the largest free stretch, and only while that stretch keeps 48 MB free besides
 * (mg_mem_reserve_largest; the flag stack-region-keep-<MB>): early, the space still whole, a piece is had from the
 * largest stretch's top, beside what lasts up there; late, it never takes one of the last stretches an allocation of
 * some megabytes wants (MEM_TOP_DOWN would take the highest that holds it, however few of that size are left), and a
 * thread whose stack finds no room has Windows' own at the bottom, as before. A stack is given out in grains of 64 KB,
 * Windows' own stacks' grain, best fit (the smallest free run that holds it, of those the highest, the stack at its top: a
 * stack given back is had by the next of its size), committed as a thread's stack is for Android code
 * (mg_thread_whole_stack: its lowest page reserved, the next the page that ends it, the rest read-write) as it is given out
 * and decommitted as it is given back. A piece no stack is left in is released while another stands empty. A stack of
 * more than 8 MB, and one that finds no room (the region at its most, or no piece to be had; looked for again a second
 * later), is Windows' own as before: how many were is counted.
 */
#define SR_GRAIN ((size_t)64 << 10)
#define SR_PIECE ((size_t)16 << 20)
#define SR_GRAINS ((u32)(SR_PIECE / SR_GRAIN))
#define SR_MOST ((size_t)8 << 20)
#define SR_PIECES 32
/* A grain of a stack after its first; the first holds the stack's grains (1 to SR_MOST / SR_GRAIN), a free one 0. */
#define SR_ON 0xFFu

/*
 * Off until a placement is found that leaves the large stretches larger: on 0.1.0.943 Facebook's largest free stretch with
 * the region fell to 5 MB and it died at 3.4 minutes (malloc found no room), without it the largest stayed at 16 to 30 MB
 * and it lived 4.75 (the flag stack-region turns it on, 256 MB). Off in the tests under qemu too, which run as the phone
 * does: with it on there the natives app's attached-decodes kept a decoded int[] by a word of the main thread's own stack
 * in 2 of 8 runs, against none of 8 with it off (its stacks come back zero when reused; what it changes of the main
 * thread's stack was not found). Its own tests turn it on (mg_stack_tests.c, mg_tests.c test_stack_region_guest).
 */
#define SR_FLAG_MB 256
#define SR_DEFAULT_MB 0

typedef struct sr_piece {
    u8 *at;
    u32 used;                            /* its grains in stacks */
    u8 map[SR_GRAINS];
} sr_piece;

static mg_lock g_sr_lock = MG_LOCK_INIT;
static sr_piece *g_sr[SR_PIECES];
static u32 g_sr_n;
static volatile i32 g_sr_mb = SR_DEFAULT_MB;
static volatile u32 g_sr_keep_mb = 48;
static bool g_sr_any_host, g_sr_said;
static u64 g_sr_used, g_sr_most, g_sr_missed_at;
static u32 g_sr_stacks, g_sr_past, g_sr_given, g_sr_released, g_sr_declined;

void mg_stack_region_set(u32 mb) { g_sr_mb = (i32)(mb > 512 ? 512 : mb); }
u32 mg_stack_region_size(void) { return (u32)g_sr_mb; }
void mg_stack_region_set_keep(u32 mb) { g_sr_keep_mb = mb; }
u32 mg_stack_region_keep(void) { return g_sr_keep_mb; }

/* Whether this process has a region to want: a 32-bit one (or the tests'), a size. */
static bool sr_wanted(void) { return g_sr_mb > 0 && (sizeof(void *) == 4 || g_sr_any_host); }

/* With the lock held: the piece `p` is in, or NULL. */
static sr_piece *sr_piece_of(const void *p)
{
    u32 k;
    for (k = 0; k < g_sr_n; k++)
        if ((const u8 *)p >= g_sr[k]->at && (const u8 *)p < g_sr[k]->at + SR_PIECE) return g_sr[k];
    return NULL;
}

/* With the lock held: `n` grains, best fit over the pieces, at the top of the run they are in; NULL where no run holds them. */
static u8 *sr_take(u32 n)
{
    sr_piece *best = NULL;
    u32 best_at = 0, best_len = 0, k;
    for (k = 0; k < g_sr_n; k++) {
        sr_piece *s = g_sr[k];
        u32 i = 0;
        if (SR_GRAINS - s->used < n) continue;
        while (i < SR_GRAINS) {
            u32 start;
            if (s->map[i]) {
                i++;
                continue;
            }
            start = i;
            while (i < SR_GRAINS && !s->map[i]) i++;
            if (i - start < n) continue;
            /* (The smaller run; of two the same, the higher.) */
            if (!best || i - start < best_len || (i - start == best_len && s->at + (size_t)i * SR_GRAIN > best->at + (size_t)(best_at + best_len) * SR_GRAIN)) {
                best = s;
                best_at = start;
                best_len = i - start;
            }
        }
    }
    if (!best) return NULL;
    best_at += best_len - n;
    best->map[best_at] = (u8)n;
    if (n > 1) memset(best->map + best_at + 1, SR_ON, n - 1);
    best->used += n;
    return best->at + (size_t)best_at * SR_GRAIN;
}

/*
 * With the lock held: one piece more, where the region may grow, at the top of the largest free stretch where that keeps its
 * stretch free below (not looked for again within a second of none).
 */
static bool sr_grow(void)
{
    const u64 now = mg_time_monotonic_ns();
    sr_piece *s;
    u8 *at;
    if (g_sr_n == SR_PIECES || (u64)(g_sr_n + 1) * (SR_PIECE >> 20) > (u64)(u32)g_sr_mb) return false;
    if (g_sr_missed_at && now - g_sr_missed_at < 1000000000ull) return false;
    s = (sr_piece *)calloc(1, sizeof(*s));
    at = s ? (u8 *)mg_mem_reserve_largest(SR_PIECE, (size_t)g_sr_keep_mb << 20) : NULL;
    if (!at) {
        free(s);
        g_sr_missed_at = now;
        if (!g_sr_declined++)
            mg_info("threads: no piece more for the threads' stacks' region (%u of %u MB made): no free stretch keeps %u MB free besides "
                    "one; threads' stacks are Windows' own until one does (the flag stack-region-keep-<MB>)", (unsigned)(g_sr_n * (SR_PIECE >> 20)),
                    (unsigned)g_sr_mb, (unsigned)g_sr_keep_mb);
        return false;
    }
    g_sr_missed_at = 0;
    s->at = at;
    g_sr[g_sr_n++] = s;
    if (!g_sr_said) {
        g_sr_said = true;
        mg_info("threads: the threads' stacks' region, its first piece of %u MB at %p; it grows a piece at a time to %u MB (the flags "
                "stack-region-<MB>, and no-stack-region for none)", (unsigned)(SR_PIECE >> 20), (void *)at, (unsigned)g_sr_mb);
    }
    return true;
}

/* With the lock held: a stack's grains free again, and its piece released where no stack is left in it and another stands empty. */
static void sr_free(sr_piece *s, u32 at, u32 n)
{
    u32 k, empty = 0;
    memset(s->map + at, 0, n);
    s->used -= n;
    g_sr_used -= (u64)n * SR_GRAIN;
    g_sr_stacks--;
    if (s->used) return;
    for (k = 0; k < g_sr_n; k++) empty += !g_sr[k]->used;
    if (empty < 2) return;
    for (k = 0; k < g_sr_n && g_sr[k] != s; k++) {}
    g_sr[k] = g_sr[--g_sr_n];
    g_sr[g_sr_n] = NULL;
    mg_mem_release(s->at, SR_PIECE);
    free(s);
    g_sr_released++;
}

bool mg_stack_region_take(size_t size, void **lo, void **hi)
{
    const size_t whole = (size + SR_GRAIN - 1) & ~(SR_GRAIN - 1);
    const u32 n = (u32)(whole / SR_GRAIN);
    sr_piece *s;
    u8 *p = NULL;
    if (!sr_wanted()) return false;
    mg_lock_acquire(&g_sr_lock);
    if (size && whole >= size && whole <= SR_MOST) {
        p = sr_take(n);
        if (!p && sr_grow()) p = sr_take(n);
    }
    if (p) {
        g_sr_used += whole;
        g_sr_stacks++;
        g_sr_given++;
        if (g_sr_used > g_sr_most) g_sr_most = g_sr_used;
    } else {
        g_sr_past++;
    }
    mg_lock_release(&g_sr_lock);
    if (!p) return false;
    /* As mg_thread_whole_stack leaves a stack of Windows': the lowest page reserved, the one above it the page that ends it, the rest read-write. */
    if (mg_mem_commit(p + MG_PAGE, whole - MG_PAGE, MG_PROT_RW) && mg_mem_stack_end(p + MG_PAGE, MG_PAGE)) {
        *lo = p;
        *hi = p + whole;
        return true;
    }
    (void)mg_mem_decommit(p, whole);
    mg_lock_acquire(&g_sr_lock);
    s = sr_piece_of(p);
    if (s) sr_free(s, (u32)((size_t)(p - s->at) / SR_GRAIN), n);
    g_sr_given--;
    g_sr_past++;
    mg_lock_release(&g_sr_lock);
    return false;
}

void mg_stack_region_give(void *lo)
{
    sr_piece *s;
    u32 at = 0, n = 0;
    mg_lock_acquire(&g_sr_lock);
    s = sr_piece_of(lo);
    if (s && !(((size_t)((u8 *)lo - s->at)) & (SR_GRAIN - 1))) {
        at = (u32)((size_t)((u8 *)lo - s->at) / SR_GRAIN);
        n = s->map[at];
    }
    mg_lock_release(&g_sr_lock);
    if (!n || n == SR_ON) return;
    /* (Its memory given back before its grains are free: then no other thread's stack can be in them yet.) */
    (void)mg_mem_decommit(lo, (size_t)n * SR_GRAIN);
    mg_lock_acquire(&g_sr_lock);
    sr_free(s, at, n);
    mg_lock_release(&g_sr_lock);
}

bool mg_stack_region_has(const void *p)
{
    bool has;
    if (!g_sr_n) return false;
    mg_lock_acquire(&g_sr_lock);
    has = sr_piece_of(p) != NULL;
    mg_lock_release(&g_sr_lock);
    return has;
}

bool mg_stack_region_stats(mg_stack_region_info *out)
{
    u32 k, best = 0;
    memset(out, 0, sizeof(*out));
    if (!sr_wanted() && !g_sr_n) return false;
    mg_lock_acquire(&g_sr_lock);
    for (k = 0; k < g_sr_n; k++) {
        const sr_piece *s = g_sr[k];
        u32 i = 0;
        while (i < SR_GRAINS) {
            u32 start;
            if (s->map[i]) {
                i++;
                continue;
            }
            start = i;
            while (i < SR_GRAINS && !s->map[i]) i++;
            if (i - start > best) best = i - start;
        }
    }
    out->reserved = (u64)g_sr_n * SR_PIECE;
    out->used = g_sr_used;
    out->most = g_sr_most;
    out->largest_free = (u64)best * SR_GRAIN;
    out->pieces = g_sr_n;
    out->stacks = g_sr_stacks;
    out->given = g_sr_given;
    out->past = g_sr_past;
    out->released = g_sr_released;
    out->declined = g_sr_declined;
    out->size_mb = (u32)g_sr_mb;
    out->keep_mb = g_sr_keep_mb;
    mg_lock_release(&g_sr_lock);
    return true;
}

bool mg_stack_region_for_tests(u32 mb, bool any_host)
{
    bool done = false;
    mg_lock_acquire(&g_sr_lock);
    if (!g_sr_stacks) {
        while (g_sr_n) {
            sr_piece *s = g_sr[--g_sr_n];
            g_sr[g_sr_n] = NULL;
            mg_mem_release(s->at, SR_PIECE);
            free(s);
        }
        g_sr_any_host = any_host;
        g_sr_mb = mb ? (i32)mb : SR_DEFAULT_MB;
        g_sr_used = g_sr_most = 0;
        g_sr_past = g_sr_given = g_sr_released = g_sr_declined = 0;
        g_sr_missed_at = 0;
        done = true;
    }
    mg_lock_release(&g_sr_lock);
    return done;
}

char *mg_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)mg_alloc(n);
    memcpy(d, s, n);
    return d;
}

char *mg_sprintf(const char *fmt, ...)
{
    va_list ap, ap2;
    int n;
    char *s;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    s = (char *)mg_alloc((size_t)n + 1);
    vsnprintf(s, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    return s;
}

size_t mg_strlcpy(char *dst, const char *src, size_t cap)
{
    size_t n = strlen(src);
    if (cap) {
        size_t c = n < cap - 1 ? n : cap - 1;
        memcpy(dst, src, c);
        dst[c] = 0;
    }
    return n;
}
