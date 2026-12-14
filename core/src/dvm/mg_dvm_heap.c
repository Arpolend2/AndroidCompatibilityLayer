/*
 * The runtime's heap: the memory every object lives in (alloc_raw, mg_dvm_object.c). It is the runtime's own rather than
 * the C library's, so that the collector (docs/JAVA.md, "The collector") can tell a word that points into an object from
 * any other word, keep mark bits beside the objects instead of in them, and free them.
 *
 * Small objects, up to 2 KB, are cells in blocks of 64 KB. Each block holds one size class, and keeps a bitmap of the
 * cells in use, a bitmap of marks, a free list and how far it has handed out cells from its start. Blocks come sixteen at a
 * time in arenas of 1 MB from the host. Large objects are one allocation each from the C heap, kept in an array sorted by
 * address. An address's arena is found from a table of the megabytes of addresses (g_arena_starting), a large object by
 * binary search.
 *
 * A block a collection leaves empty is a spare one; past the first SPARE_COMMITTED of them, a spare block's memory after
 * its first page (which has its header, all that the lists and the collector read of a spare block) is given back to the
 * host, and committed again, zero, when the block is given a class. The arenas stayed committed whole before, at the most
 * the heap had ever had: 350 MB in Play Store with Google Play services, which a collection had brought down to 200.
 * Blocks are handed out lowest first (the lists a sweep makes), so that what lives gathers low and the arenas high up
 * empty; an arena left empty past what the next collection's budget wants is given back whole, its addresses too
 * (mg_dvm_heap_trim). The addresses stayed taken before, at the most the heap had ever had: 565 MB of WhatsApp's 2 GB for
 * some 95 MB that lived, until its process could not get a megabyte more (HP Elite x3, 0.1.0.671).
 *
 * One lock covers it all. The collector takes it before it stops the other threads, so no thread can be stopped halfway
 * through the lists.
 */
#include "mg_dvm_internal.h"

#include <stdio.h>

#define BLOCK_SIZE 65536u
#define ARENA_BLOCKS 16u
#define ARENA_SIZE (BLOCK_SIZE * ARENA_BLOCKS)
#define BLOCK_MAGIC 0x4B4C4248u        /* "HBLK" */
#define MAX_SMALL 2048u
#define MAX_CELLS (BLOCK_SIZE / 16u)
#define BITMAP_WORDS (MAX_CELLS / 32u)

/* The sizes a cell can have, in bytes: finer where objects are many. */
static const u16 k_classes[] = { 48, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 448, 512, 640, 768, 896, 1024, 1280, 1536, 2048 };
#define NCLASSES ((int)(sizeof(k_classes) / sizeof(k_classes[0])))

typedef struct free_cell {
    struct free_cell *next;
} free_cell;

typedef struct block {
    u32 magic;
    i32 cls;                           /* index into k_classes; -1: not in use yet */
    u32 cell, ncells, used, bump;      /* bytes a cell, cells it holds, cells in use, cells handed out from the start */
    u32 recip;                         /* 2^32 / cell, rounded up: a cell's index without a division (cell_index) */
    u32 swept;                         /* the last sweep (g_sweep_epoch) that went over it, or began after it was made */
    u8 *first;                         /* the first cell */
    free_cell *free;                   /* cells given back, to hand out again */
    bool bare;                         /* a spare block whose memory past its first page went back to the host */
    bool unwatched;                    /* its arena's pages are not watched for writes: every page counts as written (add_arena) */
    struct block *next;                /* the next block of the same class that has room */
    u32 inuse[BITMAP_WORDS];
    /*
     * Mark and pending-reference bitmaps, stored outside the watched arena pages; and the objects made while a collection
     * marks alongside the app (fresh), which the runtime may still fill without a barrier: those wait for the second stop,
     * while the changed ones (pending) may be looked at before it (mg_dvm_heap_preclean).
     */
    u32 *mark, *pending, *fresh;
} block;
#define MARK_BYTES (BITMAP_WORDS * sizeof(u32))

typedef struct large {
    u8 *start;
    size_t size;
    volatile i32 mark, pending, fresh;
} large;

static mg_lock g_heap_lock = MG_LOCK_INIT;
/* Concurrent marking looks up objects while allocations can grow the sorted arena list; trimming waits for marking. */
static mg_lock g_arenas_lock = MG_LOCK_INIT;
/*
 * The list of large objects, for the collector's threads that mark while the app makes them (mg_dvm_heap_alloc_black):
 * held over a lookup and its mark, and over an insertion, which moves the list's entries and may move the list.
 */
static mg_lock g_large_lock = MG_LOCK_INIT;
/* New objects are made marked: the collector is marking alongside the app, and what is made meanwhile lives. */
static volatile i32 g_black;
/* Whether every arena's pages are watched for writes (mg_mem_alloc_watched), and whether that was tried. */
static bool g_watch, g_watch_tried;
static u8 **g_arenas;                  /* sorted by address */
static u32 g_narenas, g_arenas_cap;
static block *g_spare;                 /* blocks of arenas not yet given a class */
static block *g_room[NCLASSES];        /* per class: blocks that may have room, the one in use first */
static large *g_large;                 /* sorted by start */
static u32 g_nlarge, g_large_cap;
static u8 g_class_of[MAX_SMALL / 16 + 1];
static volatile i32 g_classes_ready;
static u64 g_small_bytes, g_large_bytes, g_reserved, g_bare;
/* Arenas given back to the host so far (mg_dvm_heap_trim); bytes made marked since the collector last turned that on. */
static u32 g_released;
static u64 g_black_bytes;
/* Spare blocks kept committed, ready for the next classes asked for (8 MB); the others' memory goes back (see the top). */
#define SPARE_COMMITTED 128u
static u32 g_objects;                  /* cells in use and large objects */
/* No mark is set: from a sweep, which clears every block's as it goes, until a marking starts (mg_dvm_heap_clear_marks). */
static bool g_marks_clear = true;
/*
 * A sweep alongside the app goes on (mg_dvm_heap_sweep_begin): a cell made meanwhile in a block it has not swept yet is
 * made marked, and so kept. Each sweep has its number; a block made or swept since it began has it.
 */
static bool g_sweeping;
static u32 g_sweep_epoch;
static mg_addr g_lo = ~(mg_addr)0, g_hi;   /* every object lies in [g_lo, g_hi) */

/*
 * Which arena an address is in, without a search: the arena that starts in each megabyte of 32-bit addresses (an arena is
 * a megabyte long, so no two start in the same one), and an address is in the one that starts in its own megabyte, below
 * it, or in the one that starts in the megabyte before. The collector asks for every reference it follows and every word
 * of the stacks it scans; the binary search over Yandex Maps' 160 arenas took eight steps each time.
 *
 * A 64-bit host's arenas lie above 4 GB (KVADRA_T's at 0x7f........), and there the same is kept in pages of 16384
 * megabytes (16 GB), each made when the first arena starts in it and never given back, so that it too is read without a
 * lock. Before, each such address took the arenas' lock and that search: the four markers, the app's write barrier and
 * the stack scans all queued for one mutex. An arena past 2^48 (no host maps one unasked), or one whose page could not be
 * had, is searched for under the lock (g_arenas_unindexed).
 */
#define ARENA_SHIFT 20
_Static_assert(ARENA_SIZE == 1u << ARENA_SHIFT, "an arena is a megabyte");
#define LOW_MEGABYTES (1u << (32 - ARENA_SHIFT))
static u8 *g_arena_starting[LOW_MEGABYTES];
#if UINTPTR_MAX > 0xffffffffu
#define HIGH_PAGE_SHIFT 14
#define TABLE_MEGABYTES ((u64)1 << (48 - ARENA_SHIFT))
static u8 *volatile *volatile g_arena_high[TABLE_MEGABYTES >> HIGH_PAGE_SHIFT];
#else
#define TABLE_MEGABYTES ((u64)LOW_MEGABYTES)
#endif
static volatile i32 g_arenas_unindexed;

/* Where the arena starting in megabyte `m` is kept, NULL past the tables; `make`, with the arenas' lock held: its page made. */
static inline u8 *volatile *starting_slot(u64 m, bool make)
{
    if (m < LOW_MEGABYTES) return (u8 *volatile *)&g_arena_starting[m];
#if UINTPTR_MAX > 0xffffffffu
    if (m < TABLE_MEGABYTES) {
        u8 *volatile *page = g_arena_high[m >> HIGH_PAGE_SHIFT];
        if (!page && make) {
            page = (u8 *volatile *)calloc((size_t)1 << HIGH_PAGE_SHIFT, sizeof(*page));
            if (!page) return NULL;
            /* (Its zeros seen before it is.) */
            mg_atomic_fence();
            g_arena_high[m >> HIGH_PAGE_SHIFT] = page;
        }
        return page ? &page[m & (((u64)1 << HIGH_PAGE_SHIFT) - 1)] : NULL;
    }
#else
    (void)make;
#endif
    return NULL;
}

static inline u8 *starting_in(u64 m)
{
    u8 *volatile *s = starting_slot(m, false);
    return s ? *s : NULL;
}

static void widen(mg_addr start, size_t size)
{
    if (start < g_lo) g_lo = start;
    if (start + size > g_hi) g_hi = start + size;
}

void mg_dvm_heap_lock(void) { mg_lock_acquire(&g_heap_lock); }
void mg_dvm_heap_unlock(void) { mg_lock_release(&g_heap_lock); }

static void classes_init(void)
{
    u32 s;
    int c = 0;
    for (s = 0; s <= MAX_SMALL / 16; s++) {
        while (c < NCLASSES - 1 && k_classes[c] < s * 16) c++;
        g_class_of[s] = (u8)c;
    }
    mg_atomic_xchg(&g_classes_ready, 1);
}

/* A new arena: its blocks to the spare list, its address into the sorted list. False when the host had no memory. */
static bool add_arena(void)
{
    u8 *a = NULL;
    u32 *maps, error = 0;
    u32 i, at;
    bool unwatched = false;
    /*
     * Watched for writes, where the host can, from the first arena on. One that cannot be is had unwatched, and every page
     * of it counts as written at a second stop (mg_dvm_heap_written_in); the next is watched again. The first such arena
     * took the watch from every arena before, for good: each second stop of WhatsApp's after it looked at every marked
     * object of a heap of 400 MB again, 1.4 to 1.6 s with the app stopped (0.1.0.671).
     */
    if (!g_watch_tried || g_watch) {
        a = (u8 *)mg_mem_alloc_watched(ARENA_SIZE);
        if (!a) error = mg_host_last_error();
    }
    if (!g_watch_tried) {
        g_watch_tried = true;
        g_watch = a != NULL;
        mg_info("heap: %s", g_watch ? "the arenas' pages are watched for writes: the collector can mark alongside the app"
                                    : "the host does not watch the arenas' pages for writes: concurrent marking uses reference write barriers");
    } else if (g_watch && !a) {
        static volatile i32 said;
        if (mg_atomic_add(&said, 1) < 4)
            mg_warn("heap: an arena could not be watched for writes (error %u): every page of it counts as written at each second stop "
                    "of a collection alongside the app", (unsigned)error);
        unwatched = true;
    }
    if (!a) a = (u8 *)mg_mem_alloc(ARENA_SIZE);
    if (!a) return false;
    maps = (u32 *)calloc(ARENA_BLOCKS * 3, MARK_BYTES);
    if (!maps) {
        mg_mem_release(a, ARENA_SIZE);
        return false;
    }
    mg_lock_acquire(&g_arenas_lock);
    if (g_narenas == g_arenas_cap) {
        u32 cap = g_arenas_cap ? g_arenas_cap * 2 : 64;
        u8 **grown = (u8 **)realloc(g_arenas, sizeof(*grown) * cap);
        if (!grown) {
            mg_lock_release(&g_arenas_lock);
            mg_mem_release(a, ARENA_SIZE);
            free(maps);
            return false;
        }
        g_arenas = grown;
        g_arenas_cap = cap;
    }
    for (at = g_narenas; at > 0 && g_arenas[at - 1] > a; at--) g_arenas[at] = g_arenas[at - 1];
    g_arenas[at] = a;
    g_narenas++;
    {
        u8 *volatile *s = (u64)(mg_addr)a + ARENA_SIZE <= (TABLE_MEGABYTES << ARENA_SHIFT)
                              ? starting_slot((u64)(mg_addr)a >> ARENA_SHIFT, true) : NULL;
        if (s) *s = a;
        else mg_atomic_xchg(&g_arenas_unindexed, 1);
    }
    mg_lock_release(&g_arenas_lock);
    g_reserved += ARENA_SIZE;
    widen((mg_addr)a, ARENA_SIZE);
    /* Spare blocks are handed out lowest first. */
    for (i = ARENA_BLOCKS; i > 0; i--) {
        block *b = (block *)(void *)(a + (size_t)(i - 1) * BLOCK_SIZE);
        b->magic = BLOCK_MAGIC;
        b->cls = -1;
        b->unwatched = unwatched;
        b->mark = maps + (size_t)(i - 1) * BITMAP_WORDS;
        b->pending = maps + (ARENA_BLOCKS + (size_t)(i - 1)) * BITMAP_WORDS;
        b->fresh = maps + (2 * ARENA_BLOCKS + (size_t)(i - 1)) * BITMAP_WORDS;
        b->next = g_spare;
        g_spare = b;
    }
    return true;
}

/* Whether arena `a` has no block in use. */
static bool arena_empty(u8 *a)
{
    u32 k;
    for (k = 0; k < ARENA_BLOCKS; k++)
        if (((block *)(void *)(a + (size_t)k * BLOCK_SIZE))->cls >= 0) return false;
    return true;
}

/* Arena `i` of the sorted list given back to the host, an empty one: off the lists first (the caller makes the spare list again). */
static void arena_release(u32 i)
{
    u8 *a;
    u32 k;
    mg_lock_acquire(&g_arenas_lock);
    a = g_arenas[i];
    for (k = 0; k < ARENA_BLOCKS; k++) {
        block *b = (block *)(void *)(a + (size_t)k * BLOCK_SIZE);
        if (b->bare) g_bare -= BLOCK_SIZE - MG_PAGE;
    }
    /* (The marks of its sixteen blocks are one allocation, the first block's: add_arena.) */
    free(((block *)(void *)a)->mark);
    {
        u8 *volatile *s = starting_slot((u64)(mg_addr)a >> ARENA_SHIFT, false);
        if (s && *s == a) *s = NULL;
    }
    memmove(&g_arenas[i], &g_arenas[i + 1], sizeof(*g_arenas) * (g_narenas - i - 1));
    g_narenas--;
    mg_lock_release(&g_arenas_lock);
    g_reserved -= ARENA_SIZE;
    g_released++;
    mg_mem_release(a, ARENA_SIZE);
}

/*
 * The spare list made again, every spare block on it lowest first, and, `decommit`, past the first SPARE_COMMITTED of them
 * each one's memory after its header's page given back to the host (see the top). With the heap's lock held: a sweep
 * alongside the app gives that memory back after, the heap unlocked (mg_dvm_heap_spare_decommit).
 */
static void spare_list_made(bool decommit)
{
    block *b;
    u32 i, k, n = 0;
    g_spare = NULL;
    for (i = g_narenas; i-- > 0;)
        for (k = ARENA_BLOCKS; k-- > 0;) {
            b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            if (b->cls >= 0) continue;
            b->next = g_spare;
            g_spare = b;
        }
    if (!decommit) return;
    for (b = g_spare; b; b = b->next)
        if (!b->bare && ++n > SPARE_COMMITTED && mg_mem_decommit((u8 *)b + MG_PAGE, BLOCK_SIZE - MG_PAGE)) {
            b->bare = true;
            g_bare += BLOCK_SIZE - MG_PAGE;
        }
}

u32 mg_dvm_heap_trim(u64 keep)
{
    u32 i, spare = 0, released = 0;
    u64 keep_blocks = keep / BLOCK_SIZE + SPARE_COMMITTED;
    block *b;
    for (b = g_spare; b; b = b->next) spare++;
    /* The highest first: blocks are handed out lowest first, and what lives gathers low. */
    for (i = g_narenas; i-- > 0 && spare >= keep_blocks + ARENA_BLOCKS;) {
        if (!arena_empty(g_arenas[i])) continue;
        arena_release(i);
        spare -= ARENA_BLOCKS;
        released++;
    }
    /* (Only arenas went: the blocks past the committed ones were given back already, by the sweep or after it.) */
    if (released) spare_list_made(false);
    return released;
}

/*
 * The index of the cell an offset into a block's cells falls in: the offset times the cell size's reciprocal, which is
 * exact for offsets under a block's 64 KB and cells of 16 bytes and more (every offset and size was tried). A division
 * is a call of the C library's on 32-bit ARM, and this is done for every allocation and every object a collection marks.
 */
static inline u32 cell_index(const block *b, size_t off) { return (u32)(((u64)(u32)off * b->recip) >> 32); }

/* A spare block made into one of class `c`. */
static block *new_block(int c)
{
    block *b;
    u32 header;
    if (!g_spare && !add_arena()) return NULL;
    b = g_spare;
    if (b->bare) {
        if (!mg_mem_commit((u8 *)b + MG_PAGE, BLOCK_SIZE - MG_PAGE, MG_PROT_RW)) return NULL;
        b->bare = false;
        g_bare -= BLOCK_SIZE - MG_PAGE;
    }
    g_spare = b->next;
    header = (u32)MG_ALIGN_UP(sizeof(block), (size_t)16);
    b->cls = c;
    b->cell = k_classes[c];
    b->recip = (u32)(0xFFFFFFFFu / b->cell) + 1u;
    b->ncells = (BLOCK_SIZE - header) / b->cell;
    b->used = b->bump = 0;
    b->first = (u8 *)b + header;
    b->free = NULL;
    b->swept = g_sweep_epoch;
    memset(b->inuse, 0, sizeof(b->inuse));
    memset(b->mark, 0, MARK_BYTES);
    b->next = g_room[c];
    g_room[c] = b;
    return b;
}

static void *small_alloc(size_t size)
{
    int c;
    block *b;
    u8 *cell = NULL;
    u32 index;
    if (!g_classes_ready) classes_init();
    c = g_class_of[(size + 15) / 16];
    mg_lock_acquire(&g_heap_lock);
    for (;;) {
        b = g_room[c];
        if (!b) b = new_block(c);
        if (!b) break;
        if (b->free) {
            cell = (u8 *)b->free;
            b->free = b->free->next;
            break;
        }
        if (b->bump < b->ncells) {
            cell = b->first + (size_t)b->bump * b->cell;
            b->bump++;
            break;
        }
        /* Full: off the list of blocks with room, until a sweep gives it some. */
        g_room[c] = b->next;
        b->next = NULL;
    }
    if (cell) {
        /*
         * Zeroed before it is in use: the collector stops a thread wherever it is, and one stopped between the two left a
         * cell marked in use with what an object of another size had left in it, which the second stop of marking alongside
         * followed (TikTok Lite, after nine minutes: a "class" of two UTF-16 digits). A cell part made has zeros where its
         * header is not written yet, which the collector passes over.
         */
        memset(cell, 0, b->cell);
        index = cell_index(b, (size_t)(cell - b->first));
        b->inuse[index >> 5] |= 1u << (index & 31);
        if (g_black) {
            /* (The collector's threads set marks of the same word meanwhile: an interlocked OR.) */
            volatile i32 *word = (volatile i32 *)&b->mark[index >> 5];
            u32 old;
            do old = (u32)*word;
            while ((u32)mg_atomic_cas(word, (i32)old, (i32)(old | (1u << (index & 31)))) != old);
            g_black_bytes += b->cell;
        } else if (g_sweeping && b->swept != g_sweep_epoch) {
            /* Its block not swept yet: marked, or that sweep would take it for dead (its marks change under this lock only). */
            b->mark[index >> 5] |= 1u << (index & 31);
        }
        b->used++;
        g_objects++;
        g_small_bytes += b->cell;
    }
    mg_lock_release(&g_heap_lock);
    return cell;
}

static void *large_alloc(size_t size)
{
    u8 *p = (u8 *)calloc(1, size);
    u32 lo, hi;
    if (!p) return NULL;
    mg_lock_acquire(&g_heap_lock);
    mg_lock_acquire(&g_large_lock);
    if (g_nlarge == g_large_cap) {
        u32 cap = g_large_cap ? g_large_cap * 2 : 256;
        large *grown = (large *)realloc(g_large, sizeof(*grown) * cap);
        if (!grown) {
            mg_lock_release(&g_large_lock);
            mg_lock_release(&g_heap_lock);
            free(p);
            return NULL;
        }
        g_large = grown;
        g_large_cap = cap;
    }
    /* Where it goes in address order. */
    lo = 0;
    hi = g_nlarge;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (g_large[mid].start < p) lo = mid + 1;
        else hi = mid;
    }
    memmove(&g_large[lo + 1], &g_large[lo], sizeof(*g_large) * (g_nlarge - lo));
    g_large[lo].start = p;
    g_large[lo].size = size;
    g_large[lo].mark = g_black ? 1 : 0;
    g_large[lo].pending = 0;
    g_large[lo].fresh = 0;
    if (g_black) g_black_bytes += size;
    g_nlarge++;
    mg_lock_release(&g_large_lock);
    g_objects++;
    g_large_bytes += size;
    widen((mg_addr)p, size);
    mg_lock_release(&g_heap_lock);
    return p;
}

void *mg_dvm_heap_alloc(size_t size)
{
    return size <= MAX_SMALL ? small_alloc(size) : large_alloc(size);
}

/* The block an address is in, or NULL. */
static inline block *block_in(u8 *a, mg_addr p)
{
    block *b = (block *)(void *)(a + ((p - (mg_addr)a) / BLOCK_SIZE) * BLOCK_SIZE);
    return b->magic == BLOCK_MAGIC && b->cls >= 0 ? b : NULL;
}

/* Without a lock but for an arena past the tables (see g_arena_starting). */
static block *block_of(mg_addr p)
{
    u32 lo, hi;
    u64 m = (u64)p >> ARENA_SHIFT;
    u8 *a = starting_in(m);
    if (a && p >= (mg_addr)a) return block_in(a, p);
    a = m ? starting_in(m - 1) : NULL;
    if (a && p < (mg_addr)a + ARENA_SIZE) return block_in(a, p);
    /* (Set once, before any object of such an arena is made, as its blocks' headers are: a plain read, no line shared for writing.) */
    if (!g_arenas_unindexed) return NULL;
    mg_lock_acquire(&g_arenas_lock);
    lo = 0;
    hi = g_narenas;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        mg_addr a = (mg_addr)g_arenas[mid];
        if (p < a) hi = mid;
        else if (p >= a + ARENA_SIZE) lo = mid + 1;
        else {
            block *b = block_in(g_arenas[mid], p);
            mg_lock_release(&g_arenas_lock);
            return b;
        }
    }
    mg_lock_release(&g_arenas_lock);
    return NULL;
}

/* With the heap's lock held (the collector's). */
void *mg_dvm_heap_find(mg_addr p)
{
    block *b;
    u32 lo, hi;
    if (p < g_lo || p >= g_hi) return NULL;
    b = block_of(p);
    if (b) {
        u32 index;
        if (p < (mg_addr)b->first) return NULL;
        index = cell_index(b, (size_t)(p - (mg_addr)b->first));
        if (index >= b->bump || !(b->inuse[index >> 5] & (1u << (index & 31)))) return NULL;
        return b->first + (size_t)index * b->cell;
    }
    lo = 0;
    hi = g_nlarge;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        const large *l = &g_large[mid];
        if (p < (mg_addr)l->start) hi = mid;
        else if (p >= (mg_addr)l->start + l->size) lo = mid + 1;
        else return l->start;
    }
    return NULL;
}

/* The large object that starts at `p`, or NULL. With the lock held. */
static large *large_at(const void *p)
{
    u32 lo = 0, hi = g_nlarge;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if ((const u8 *)p < g_large[mid].start) hi = mid;
        else if ((const u8 *)p > g_large[mid].start) lo = mid + 1;
        else return &g_large[mid];
    }
    return NULL;
}

/* The large object containing `p`, or NULL. With the lock held. */
static large *large_containing(const void *p)
{
    u32 lo = 0, hi = g_nlarge;
    mg_addr at = (mg_addr)p;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        mg_addr start = (mg_addr)g_large[mid].start;
        if (at < start) hi = mid;
        else if (at >= start + g_large[mid].size) lo = mid + 1;
        else return &g_large[mid];
    }
    return NULL;
}

/* Only an object's start in use is marked: anything else (a stale or made-up reference) is not an object, and false. */
bool mg_dvm_heap_set_mark(void *o)
{
    block *b;
    if ((mg_addr)o < g_lo || (mg_addr)o >= g_hi) return false;
    b = block_of((mg_addr)o);
    if (b) {
        u32 index, bit;
        if ((u8 *)o < b->first) return false;
        index = cell_index(b, (size_t)((u8 *)o - b->first));
        if ((size_t)index * b->cell != (size_t)((u8 *)o - b->first)) return false;
        bit = 1u << (index & 31);
        if (index >= b->bump || !(b->inuse[index >> 5] & bit) || (b->mark[index >> 5] & bit)) return false;
        b->mark[index >> 5] |= bit;
        return true;
    } else {
        large *l = large_at(o);
        if (!l || l->mark) return false;
        l->mark = 1;
        return true;
    }
}

bool mg_dvm_heap_set_mark_shared(void *o)
{
    block *b;
    if ((mg_addr)o < g_lo || (mg_addr)o >= g_hi) return false;
    b = block_of((mg_addr)o);
    if (b) {
        u32 index, bit, old;
        volatile i32 *word;
        if ((u8 *)o < b->first) return false;
        index = cell_index(b, (size_t)((u8 *)o - b->first));
        if ((size_t)index * b->cell != (size_t)((u8 *)o - b->first)) return false;
        bit = 1u << (index & 31);
        if (index >= b->bump || !(b->inuse[index >> 5] & bit)) return false;
        word = (volatile i32 *)&b->mark[index >> 5];
        for (;;) {
            old = (u32)*word;
            if (old & bit) return false;
            if ((u32)mg_atomic_cas(word, (i32)old, (i32)(old | bit)) == old) return true;
        }
    } else {
        large *l;
        bool set;
        mg_lock_acquire(&g_large_lock);
        l = large_at(o);
        set = l && !l->mark && mg_atomic_cas(&l->mark, 0, 1) == 0;
        mg_lock_release(&g_large_lock);
        return set;
    }
}

/* Bit `index` of a block's side bitmap set, with a compare-and-swap (the app's threads set them at once). */
static void side_bit_set(u32 *map, u32 index)
{
    volatile i32 *word = (volatile i32 *)&map[index >> 5];
    u32 bit = 1u << (index & 31), old;
    for (;;) {
        old = (u32)*word;
        if (old & bit) return;
        if ((u32)mg_atomic_cas(word, (i32)old, (i32)(old | bit)) == old) return;
    }
}

/* The object containing `p` noted in the side bitmap `fresh` or `pending`; false when `p` is in no object of the heap. */
static bool note(void *p, bool fresh)
{
    block *b;
    if (!p || (mg_addr)p < g_lo || (mg_addr)p >= g_hi) return false;
    b = block_of((mg_addr)p);
    if (b) {
        u32 index, bit;
        if ((u8 *)p < b->first) return false;
        index = cell_index(b, (size_t)((u8 *)p - b->first));
        bit = 1u << (index & 31);
        if (index >= b->bump || !(b->inuse[index >> 5] & bit)) return false;
        side_bit_set(fresh ? b->fresh : b->pending, index);
        return true;
    } else {
        large *l;
        bool found;
        mg_lock_acquire(&g_large_lock);
        l = large_containing(p);
        if (l) {
            if (fresh) l->fresh = 1;
            else l->pending = 1;
        }
        found = l != NULL;
        mg_lock_release(&g_large_lock);
        return found;
    }
}

/*
 * An object whose reference slot is written while the app runs alongside a collection. Its current references are
 * followed again before the second stop (mg_dvm_heap_preclean) or at it, whether or not marking already reached it.
 */
bool mg_dvm_heap_note_pending(void *slot) { return note(slot, false); }

/* An object made while the app runs alongside a collection: followed at the second stop, never before (see block). */
bool mg_dvm_heap_note_fresh(void *o) { return note(o, true); }

/*
 * With the heap locked and mutators stopped: clear each pending and fresh bit and give its object to the collector. No
 * queue can overflow; there is one side bit per possible small object and one bit per large object. `fresh_count`: how
 * many of them were made while it marked.
 */
u32 mg_dvm_heap_each_pending(void (*fn)(void *o, void *user), void *user, u32 *fresh_count)
{
    u32 i, count = 0, fresh = 0;
    for (i = 0; i < g_narenas; i++) count += mg_dvm_heap_pending_in(i, fn, user, &fresh);
    count += mg_dvm_heap_pending_large(fn, user, &fresh);
    if (fresh_count) *fresh_count = fresh;
    return count;
}

/*
 * The same for arena `i`'s blocks alone, for the collector's threads to share an arena at a time (mg_dvm_heap_arenas); the
 * fresh ones added to `fresh_count`. A word with no bit is not written: most are, and the heap's every bitmap was written.
 */
u32 mg_dvm_heap_pending_in(u32 i, void (*fn)(void *o, void *user), void *user, u32 *fresh_count)
{
    u32 k, w, j, count = 0, fresh = 0;
    if (i >= g_narenas) return 0;
    for (k = 0; k < ARENA_BLOCKS; k++) {
        block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
        u32 words, word;
        if (b->cls < 0) continue;
        words = (b->bump + 31) / 32;
        for (w = 0; w < words; w++) {
            u32 made, bits;
            if (!(b->pending[w] | b->fresh[w])) continue;
            made = b->fresh[w] & b->inuse[w];
            bits = (b->pending[w] | made) & b->inuse[w];
            b->pending[w] = 0;
            b->fresh[w] = 0;
            for (j = 0; bits; j++, bits >>= 1)
                if (bits & 1) {
                    word = w * 32 + j;
                    if (word < b->bump) {
                        fn(b->first + (size_t)word * b->cell, user);
                        count++;
                        if (made & (1u << j)) fresh++;
                    }
                }
        }
    }
    *fresh_count += fresh;
    return count;
}

/* The same for the large objects alone. */
u32 mg_dvm_heap_pending_large(void (*fn)(void *o, void *user), void *user, u32 *fresh_count)
{
    u32 i, count = 0;
    for (i = 0; i < g_nlarge; i++)
        if (g_large[i].pending || g_large[i].fresh) {
            if (g_large[i].fresh) ++*fresh_count;
            g_large[i].pending = 0;
            g_large[i].fresh = 0;
            fn(g_large[i].start, user);
            count++;
        }
    return count;
}

/*
 * The app running, alongside a collection's marking: each object changed so far (pending, not fresh) taken -- its bit
 * cleared first -- and given to the collector, which follows its references as they are now. A store after that sets the
 * bit again (the barrier notes its object after the store, mg_dvm_gc_ref_barrier_end), and the second stop follows it
 * again; a thread stopped between the store and that note is found by its barrier's slot (mg_dvm_gc.c). Arenas may be
 * added meanwhile (each read under their lock), none taken away (trimming waits for the marking), and nothing is freed.
 */
u32 mg_dvm_heap_preclean(void (*fn)(void *o, void *user), void *user)
{
    u32 i, k, w, j, count = 0;
    for (i = 0;; i++) {
        u8 *a;
        mg_lock_acquire(&g_arenas_lock);
        a = i < g_narenas ? g_arenas[i] : NULL;
        mg_lock_release(&g_arenas_lock);
        if (!a) break;
        for (k = 0; k < ARENA_BLOCKS; k++) {
            block *b = (block *)(void *)(a + (size_t)k * BLOCK_SIZE);
            u32 words;
            if (b->cls < 0) continue;
            words = (b->bump + 31) / 32;
            for (w = 0; w < words; w++) {
                u32 bits;
                if (!b->pending[w]) continue;
                bits = (u32)mg_atomic_xchg((volatile i32 *)&b->pending[w], 0);
                /* (The bit cleared before the object is read: see mg_dvm_gc_ref_barrier_end.) */
                mg_atomic_fence();
                for (j = 0; bits; j++, bits >>= 1)
                    if (bits & 1) {
                        fn(b->first + (size_t)(w * 32 + j) * b->cell, user);
                        count++;
                    }
            }
        }
    }
    /* The large ones a few at a time, the lock not held while they are followed (marking one takes it). */
    for (;;) {
        u8 *taken[64];
        u32 n = 0;
        mg_lock_acquire(&g_large_lock);
        for (i = 0; i < g_nlarge && n < MG_COUNT(taken); i++)
            if (g_large[i].pending) {
                g_large[i].pending = 0;
                taken[n++] = g_large[i].start;
            }
        mg_lock_release(&g_large_lock);
        for (i = 0; i < n; i++) fn(taken[i], user);
        count += n;
        if (n < MG_COUNT(taken)) break;
    }
    return count;
}

void mg_dvm_heap_clear_pending(void)
{
    u32 i, k;
    for (i = 0; i < g_narenas; i++)
        for (k = 0; k < ARENA_BLOCKS; k++) {
            block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            memset(b->pending, 0, MARK_BYTES);
            memset(b->fresh, 0, MARK_BYTES);
        }
    for (i = 0; i < g_nlarge; i++) g_large[i].pending = g_large[i].fresh = 0;
}

void mg_dvm_heap_index_lock(void)
{
    mg_lock_acquire(&g_arenas_lock);
    mg_lock_acquire(&g_large_lock);
}
void mg_dvm_heap_index_unlock(void)
{
    mg_lock_release(&g_large_lock);
    mg_lock_release(&g_arenas_lock);
}

bool mg_dvm_heap_is_marked(const void *o)
{
    block *b = block_of((mg_addr)o);
    if (b) {
        u32 index = cell_index(b, (size_t)((const u8 *)o - b->first));
        return (b->mark[index >> 5] & (1u << (index & 31))) != 0;
    } else {
        large *l;
        bool marked;
        mg_lock_acquire(&g_large_lock);
        l = large_at(o);
        marked = l && l->mark;
        mg_lock_release(&g_large_lock);
        return marked;
    }
}

void mg_dvm_heap_alloc_black(bool on)
{
    /* (Turned on with the world stopped and the heap's lock held, at a first stop: nothing is being made.) */
    if (on) g_black_bytes = 0;
    mg_atomic_xchg(&g_black, on ? 1 : 0);
}
bool mg_dvm_heap_black(void) { return g_black != 0; }
u64 mg_dvm_heap_black_made(void) { return g_black_bytes; }
bool mg_dvm_heap_watched(void) { return g_watch; }

/*
 * Every arena's write watch started again: before the first stop of a collection alongside the app, the app running (a
 * page written between this and that stop is looked at again at the second stop, for nothing). It was done with the world
 * stopped, for every page the app had written since the last collection, in each first stop of Spotify's on a Lumia 650:
 * 85 to 105 ms each, every 3 to 5 s (package 664). The arenas are listed under the heap's lock and watched again outside
 * it, so that what allocates does not wait meanwhile; one made after it is watched from its start.
 */
void mg_dvm_heap_watch_restart(void)
{
    u32 pages[ARENA_SIZE / MG_PAGE], i, n;
    u8 **arenas;
    if (!g_watch) return;
    mg_lock_acquire(&g_heap_lock);
    n = g_narenas;
    arenas = n ? (u8 **)malloc(sizeof(*arenas) * n) : NULL;
    if (arenas) memcpy(arenas, g_arenas, sizeof(*arenas) * n);
    mg_lock_release(&g_heap_lock);
    if (!arenas) return;
    for (i = 0; i < n; i++)
        if (!((block *)(void *)arenas[i])->unwatched) mg_mem_written_pages(arenas[i], ARENA_SIZE, pages, (int)MG_COUNT(pages), true);
    free(arenas);
}

/* The marked objects of block `b` any of whose bytes lie in [lo, hi). */
static void marked_in(block *b, u8 *lo, u8 *hi, void (*fn)(void *o))
{
    u8 *end = b->first + (size_t)b->bump * b->cell;
    u32 c, last;
    if (lo < b->first) lo = b->first;
    if (hi > end) hi = end;
    if (lo >= hi) return;
    c = cell_index(b, (size_t)(lo - b->first));
    last = cell_index(b, (size_t)(hi - 1 - b->first));
    for (; c <= last; c++)
        if (b->mark[c >> 5] & b->inuse[c >> 5] & (1u << (c & 31))) fn(b->first + (size_t)c * b->cell);
}

/* The arenas the heap has now (with the heap's lock held, or the world stopped): what mg_dvm_heap_written_in takes. */
u32 mg_dvm_heap_arenas(void) { return g_narenas; }

/* `fn` for every marked object any of whose bytes lie in [lo, lo + MG_PAGE) of block `b` (in use). */
static void marked_on(block *b, u8 *lo, void (*fn)(void *o, void *user), void *user)
{
    u8 *end = b->first + (size_t)b->bump * b->cell, *hi = lo + MG_PAGE;
    u32 c, last;
    if (lo < b->first) lo = b->first;
    if (hi > end) hi = end;
    if (lo >= hi) return;
    c = cell_index(b, (size_t)(lo - b->first));
    last = cell_index(b, (size_t)(hi - 1 - b->first));
    for (; c <= last; c++)
        if (b->mark[c >> 5] & b->inuse[c >> 5] & (1u << (c & 31))) fn(b->first + (size_t)c * b->cell, user);
}

/*
 * `fn` for every marked object on the pages of arena `i`'s blocks in use written since the watch was started again --
 * every page of them where the arena is not watched -- for the collector's threads to share an arena at a time, with
 * nothing allocated (it was a list of every page the heap had, made at each second stop); how many pages. The world
 * stopped. Large objects are not in it (mg_dvm_heap_each_marked_large).
 */
u32 mg_dvm_heap_written_in(u32 i, void (*fn)(void *o, void *user), void *user)
{
    u32 pages[ARENA_SIZE / MG_PAGE], got = 0;
    u8 *a;
    int n, k;
    if (i >= g_narenas) return 0;
    a = g_arenas[i];
    n = g_watch && !((block *)(void *)a)->unwatched ? mg_mem_written_pages(a, ARENA_SIZE, pages, (int)MG_COUNT(pages), false) : -1;
    if (n < 0) {
        for (k = 0; k < (int)(ARENA_SIZE / MG_PAGE); k++) {
            block *b = (block *)(void *)(a + ((size_t)k * MG_PAGE / BLOCK_SIZE) * BLOCK_SIZE);
            if (b->cls < 0) continue;
            marked_on(b, a + (size_t)k * MG_PAGE, fn, user);
            got++;
        }
        return got;
    }
    for (k = 0; k < n; k++) {
        block *b = (block *)(void *)(a + ((size_t)pages[k] * MG_PAGE / BLOCK_SIZE) * BLOCK_SIZE);
        if (b->cls < 0) continue;
        marked_on(b, a + (size_t)pages[k] * MG_PAGE, fn, user);
        got++;
    }
    return got;
}

/* `fn` for every marked large object: the C heap's memory, which nothing watches. The world stopped. */
void mg_dvm_heap_each_marked_large(void (*fn)(void *o))
{
    u32 i;
    for (i = 0; i < g_nlarge; i++)
        if (g_large[i].mark) fn(g_large[i].start);
}

u32 mg_dvm_heap_each_written(void (*fn)(void *o))
{
    u32 pages[ARENA_SIZE / MG_PAGE], i, written = 0;
    int n, k;
    for (i = 0; i < g_narenas; i++) {
        u8 *a = g_arenas[i];
        /* (The watch is not started again here: the next collection does, before its first stop.) */
        n = g_watch && !((block *)(void *)a)->unwatched ? mg_mem_written_pages(a, ARENA_SIZE, pages, (int)MG_COUNT(pages), false) : -1;
        if (n < 0) {
            /* Not watched (or the host would not say): every page of it. */
            for (k = 0; k < (int)ARENA_BLOCKS; k++) {
                block *b = (block *)(void *)(a + (size_t)k * BLOCK_SIZE);
                if (b->cls >= 0) marked_in(b, (u8 *)b, (u8 *)b + BLOCK_SIZE, fn);
            }
            written += ARENA_SIZE / MG_PAGE;
            continue;
        }
        for (k = 0; k < n; k++) {
            u8 *page = a + (size_t)pages[k] * MG_PAGE;
            block *b = (block *)(void *)(a + ((size_t)pages[k] * MG_PAGE / BLOCK_SIZE) * BLOCK_SIZE);
            if (b->cls >= 0) marked_in(b, page, page + MG_PAGE, fn);
        }
        written += (u32)n;
    }
    /* The large objects are the C heap's memory, which nothing watches: every marked one. */
    for (i = 0; i < g_nlarge; i++)
        if (g_large[i].mark) fn(g_large[i].start);
    return written;
}

/*
 * Every mark cleared, for a marking that starts now: nothing to do after a sweep, which cleared them; otherwise (a census
 * marked, or a collection alongside the app was given up) every block's and every large object's. It went over every block
 * of the heap at each first stop of a collection alongside the app, Spotify's 3,000 and more (package 664).
 */
void mg_dvm_heap_clear_marks(void)
{
    u32 i, k;
    if (!g_marks_clear) {
        for (i = 0; i < g_narenas; i++)
            for (k = 0; k < ARENA_BLOCKS; k++) {
                block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
                if (b->cls >= 0) memset(b->mark, 0, MARK_BYTES);
            }
        for (i = 0; i < g_nlarge; i++) g_large[i].mark = 0;
    }
    g_marks_clear = false;
}

u32 mg_dvm_heap_objects(void) { return g_objects; }

/*
 * The sweep of the blocks, shared among the collector's threads (mg_dvm_gc_share): each takes the next block until there is
 * none, and finds its dead cells a word of the bitmaps at a time (in use and not marked). What each freed is its own count,
 * added up after. `dying` frees only C memory an object owns, which any thread may.
 */
typedef struct sweep_share {
    u64 objects, bytes;
} sweep_share;

static struct {
    void (*dying)(void *o);
    bool poison;
    volatile i32 next;
    u32 total;
    sweep_share share[MG_DVM_GC_WORKERS];
} S;

static void sweep_block(block *b, sweep_share *s)
{
    u32 words = (b->bump + 31) / 32, w, j;
    for (w = 0; w < words; w++) {
        u32 dead = b->inuse[w] & ~b->mark[w];
        if (!dead) continue;
        b->inuse[w] &= ~dead;
        for (j = 0; dead; j++, dead >>= 1) {
            u8 *cell;
            if (!(dead & 1)) continue;
            cell = b->first + (size_t)(w * 32 + j) * b->cell;
            S.dying(cell);
            b->used--;
            s->objects++;
            s->bytes += b->cell;
            if (S.poison) {
                /* Not in use, and not on the free list: never handed out again. */
                memset(cell, 0xDB, b->cell);
            } else {
                ((free_cell *)(void *)cell)->next = b->free;
                b->free = (free_cell *)(void *)cell;
            }
        }
    }
    memset(b->mark, 0, MARK_BYTES);
}

static void sweep_some(void *arg, int worker)
{
    sweep_share *s = &S.share[worker];
    (void)arg;
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&S.next, 1) - 1);
        block *b;
        if (at >= S.total) return;
        b = (block *)(void *)(g_arenas[at / ARENA_BLOCKS] + (size_t)(at % ARENA_BLOCKS) * BLOCK_SIZE);
        if (b->cls >= 0) sweep_block(b, s);
    }
}

/*
 * The sweep, with the heap's lock held: every object in use and not marked is handed to `dying` (which frees what it owns
 * besides itself) and its memory is freed -- a cell to its block's free list, a large object to the C heap -- and every
 * mark is cleared for the next collection. Then the lists of blocks with room are made again, and a block left empty
 * becomes a spare one, for any class. `poison`: freed memory is filled with 0xDB and never handed out again, so that a use
 * after it is freed shows (the tests' way to find a root the collector missed). Yandex Maps' sweeps took 30 to 45 ms on
 * one thread, the heap locked meanwhile.
 */
u32 mg_dvm_heap_sweep(void (*dying)(void *o), bool poison, u64 *freed_objects, u64 *freed_bytes)
{
    u32 i, k, kept = 0, workers;
    int cl, w;
    memset(&S, 0, sizeof(S));
    S.dying = dying;
    S.poison = poison;
    S.total = g_narenas * ARENA_BLOCKS;
    workers = (u32)mg_dvm_gc_share(sweep_some, NULL);
    *freed_objects = *freed_bytes = 0;
    for (w = 0; w < MG_DVM_GC_WORKERS; w++) {
        *freed_objects += S.share[w].objects;
        *freed_bytes += S.share[w].bytes;
    }
    g_objects -= (u32)*freed_objects;
    g_small_bytes -= *freed_bytes;
    /*
     * The lists of blocks with room made again from the highest block down, so that each hands out its lowest first: what
     * lives gathers low, and the arenas high up empty, to be given back whole (mg_dvm_heap_trim). An empty block is a spare
     * one, for any class (spare_list_made, below).
     */
    for (cl = 0; cl < NCLASSES; cl++) g_room[cl] = NULL;
    for (i = g_narenas; i-- > 0;)
        for (k = ARENA_BLOCKS; k-- > 0;) {
            block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            if (b->cls < 0) continue;
            if (b->used == 0 && !poison) {
                b->cls = -1;
            } else if (b->free || b->bump < b->ncells) {
                b->next = g_room[b->cls];
                g_room[b->cls] = b;
            } else {
                b->next = NULL;
            }
        }
    for (i = 0; i < g_nlarge; i++) {
        large *l = &g_large[i];
        if (l->mark) {
            l->mark = 0;
            g_large[kept++] = *l;
            continue;
        }
        dying(l->start);
        g_objects--;
        g_large_bytes -= l->size;
        (*freed_objects)++;
        *freed_bytes += l->size;
        if (poison) memset(l->start, 0xDB, l->size);
        else free(l->start);
    }
    g_nlarge = kept;
    g_marks_clear = true;
    /* The spare blocks, lowest first; past the first few, their memory past the header's page back to the host. */
    spare_list_made(true);
    return workers;
}

/*
 * The sweep alongside the app, after a collection's second stop (mg_dvm_heap_sweep_begin, _alongside, _end): the heap
 * locked only for each block's bitmaps, a word of them at a time, and not while what died is handed to `dying` and its
 * cells are put on a free list. The sweep after each second stop held the heap's lock throughout, every thread of the app
 * that made an object waiting meanwhile: 4.7 ms at the median and 24.6 ms at the most in Aurora Store (KVADRA_T, 0.4.0-19),
 * and more where the arenas' memory went back to the host under it.
 *
 * What it can: nothing marks while it goes on, and nothing reaches a dead object (the references to them were cleared, and
 * the objects to finalize kept, at the second stop), so a dead cell is the sweep's own once its block's bitmaps say it is not
 * in use; it goes on the block's free list at the block's next lock (sweep_published). A cell made meanwhile in a block not
 * swept yet is made marked (small_alloc); one made in a block swept already, or made since it began, is not, and the marks
 * are clear for the next collection when it ends. The large objects are taken off their list at its start.
 */
static struct {
    u8 **arenas;                       /* the arenas at its start: the blocks of one made since are all made since */
    u32 total;
    large *dead;                       /* the large objects that died, off their list */
    u32 ndead;
    void (*dying)(void *o);
    bool poison;
    volatile i32 next, next_large;
    sweep_share share[MG_DVM_GC_WORKERS];
} A;

bool mg_dvm_heap_sweep_begin(void (*dying)(void *o), bool poison, u64 *freed_objects, u64 *freed_bytes)
{
    u32 i, kept = 0, dead = 0;
    memset(&A, 0, sizeof(A));
    *freed_objects = *freed_bytes = 0;
    for (i = 0; i < g_nlarge; i++)
        if (!g_large[i].mark) dead++;
    /* (A copy of the arenas' list: one made meanwhile may move it.) */
    A.arenas = (u8 **)malloc(sizeof(*A.arenas) * (g_narenas ? g_narenas : 1));
    A.dead = (large *)malloc(sizeof(*A.dead) * (dead ? dead : 1));
    if (!A.arenas || !A.dead) {
        free(A.arenas);
        free(A.dead);
        A.arenas = NULL;
        A.dead = NULL;
        return false;
    }
    memcpy(A.arenas, g_arenas, sizeof(*A.arenas) * g_narenas);
    A.total = g_narenas * ARENA_BLOCKS;
    A.dying = dying;
    A.poison = poison;
    mg_lock_acquire(&g_large_lock);
    for (i = 0; i < g_nlarge; i++) {
        large *l = &g_large[i];
        if (l->mark) {
            l->mark = 0;
            g_large[kept++] = *l;
            continue;
        }
        A.dead[A.ndead++] = *l;
        g_objects--;
        g_large_bytes -= l->size;
        (*freed_objects)++;
        *freed_bytes += l->size;
    }
    g_nlarge = kept;
    mg_lock_release(&g_large_lock);
    g_sweep_epoch++;
    g_sweeping = true;
    return true;
}

/* The dead cells of block `b` a worker freed since its last lock, onto the block's free list. With the heap's lock held. */
static void sweep_published(block *b, free_cell *head, free_cell *tail, u32 n)
{
    if (!b || !n) return;
    if (head) {
        tail->next = b->free;
        b->free = head;
    }
    b->used -= n;
    g_objects -= n;
    g_small_bytes -= (u64)n * b->cell;
}

static void sweep_alongside_some(void *arg, int worker)
{
    sweep_share *s = &A.share[worker];
    block *last = NULL;
    free_cell *head = NULL, *tail = NULL;
    u32 n = 0, dead[BITMAP_WORDS], words, w, j;
    (void)arg;
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&A.next, 1) - 1);
        block *b;
        if (at >= A.total) break;
        b = (block *)(void *)(A.arenas[at / ARENA_BLOCKS] + (size_t)(at % ARENA_BLOCKS) * BLOCK_SIZE);
        /* (Spare at the start: one given a class since was made swept. Read without the lock, as block_of does.) */
        if (b->cls < 0) continue;
        words = 0;
        mg_lock_acquire(&g_heap_lock);
        sweep_published(last, head, tail, n);
        if (b->cls >= 0 && b->swept != g_sweep_epoch) {
            words = (b->bump + 31) / 32;
            for (w = 0; w < words; w++) {
                dead[w] = b->inuse[w] & ~b->mark[w];
                b->inuse[w] &= ~dead[w];
            }
            memset(b->mark, 0, MARK_BYTES);
            b->swept = g_sweep_epoch;
        }
        mg_lock_release(&g_heap_lock);
        last = b;
        head = tail = NULL;
        n = 0;
        for (w = 0; w < words; w++) {
            u32 d = dead[w];
            for (j = 0; d; j++, d >>= 1) {
                u8 *cell;
                if (!(d & 1)) continue;
                cell = b->first + (size_t)(w * 32 + j) * b->cell;
                A.dying(cell);
                n++;
                s->objects++;
                s->bytes += b->cell;
                if (A.poison) {
                    /* Not in use, and not on the free list: never handed out again. */
                    memset(cell, 0xDB, b->cell);
                } else {
                    ((free_cell *)(void *)cell)->next = head;
                    head = (free_cell *)(void *)cell;
                    if (!tail) tail = head;
                }
            }
        }
    }
    if (n) {
        mg_lock_acquire(&g_heap_lock);
        sweep_published(last, head, tail, n);
        mg_lock_release(&g_heap_lock);
    }
    for (;;) {
        u32 at = (u32)(mg_atomic_add(&A.next_large, 1) - 1);
        large *l;
        if (at >= A.ndead) break;
        l = &A.dead[at];
        A.dying(l->start);
        if (A.poison) memset(l->start, 0xDB, l->size);
        else free(l->start);
    }
}

u32 mg_dvm_heap_sweep_alongside(u64 *freed_objects, u64 *freed_bytes)
{
    u32 workers = (u32)mg_dvm_gc_share(sweep_alongside_some, NULL);
    int w;
    for (w = 0; w < MG_DVM_GC_WORKERS; w++) {
        *freed_objects += A.share[w].objects;
        *freed_bytes += A.share[w].bytes;
    }
    return workers;
}

void mg_dvm_heap_sweep_end(void)
{
    u32 i, k;
    int cl;
    /* The lists of blocks with room made again, as after the sweep with the heap locked (mg_dvm_heap_sweep). */
    for (cl = 0; cl < NCLASSES; cl++) g_room[cl] = NULL;
    for (i = g_narenas; i-- > 0;)
        for (k = ARENA_BLOCKS; k-- > 0;) {
            block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            if (b->cls < 0) continue;
            if (b->used == 0 && !A.poison) {
                b->cls = -1;
            } else if (b->free || b->bump < b->ncells) {
                b->next = g_room[b->cls];
                g_room[b->cls] = b;
            } else {
                b->next = NULL;
            }
        }
    g_sweeping = false;
    g_marks_clear = true;
    spare_list_made(false);
    free(A.arenas);
    free(A.dead);
    A.arenas = NULL;
    A.dead = NULL;
    A.total = A.ndead = 0;
}

/*
 * The spare blocks past the first SPARE_COMMITTED still committed given back to the host, past their header's page (see
 * the top), as the sweep with the heap locked does (spare_list_made): taken off the spare list under the lock, given back
 * without it, and put back in address order. How many. The heap not locked; by the collector, which no trim can meet.
 */
u32 mg_dvm_heap_spare_decommit(void)
{
    block *list = NULL, **tail = &list, *b, *prev = NULL, *next, **at;
    u32 committed = 0, done = 0;
    mg_lock_acquire(&g_heap_lock);
    for (b = g_spare; b; b = next) {
        next = b->next;
        if (b->bare || ++committed <= SPARE_COMMITTED) {
            prev = b;
            continue;
        }
        if (prev) prev->next = next;
        else g_spare = next;
        b->next = NULL;
        *tail = b;
        tail = &b->next;
    }
    mg_lock_release(&g_heap_lock);
    if (!list) return 0;
    /* (Off every list, and spare: the block is this thread's alone until it is put back.) */
    for (b = list; b; b = b->next)
        if (mg_mem_decommit((u8 *)b + MG_PAGE, BLOCK_SIZE - MG_PAGE)) {
            b->bare = true;
            done++;
        }
    mg_lock_acquire(&g_heap_lock);
    g_bare += (u64)done * (BLOCK_SIZE - MG_PAGE);
    at = &g_spare;
    while (list) {
        b = list;
        list = list->next;
        while (*at && (mg_addr)*at < (mg_addr)b) at = &(*at)->next;
        b->next = *at;
        *at = b;
        at = &b->next;
    }
    mg_lock_release(&g_heap_lock);
    return done;
}

/*
 * What the large objects are when they take more than 32 MB: their bytes by class, the most first, the first `top` of
 * them ("[B 120.3 MB in 310, ..."). False, and nothing written, below that. With the heap's lock held.
 */
bool mg_dvm_heap_large_report(char *out, size_t cap, int top)
{
    struct {
        const mg_dvm_class *c;
        u64 bytes;
        u32 n;
    } k[64];
    u32 nk = 0, i, j;
    size_t n = 0;
    if (!cap) return false;
    out[0] = 0;
    if (g_large_bytes < ((u64)32 << 20)) return false;
    for (i = 0; i < g_nlarge; i++) {
        const mg_dvm_class *c = mg_dvm_class_of((const mg_jobj *)(const void *)g_large[i].start);
        for (j = 0; j < nk && k[j].c != c; j++) {}
        if (j == nk) {
            if (nk == MG_COUNT(k)) continue;
            k[nk].c = c;
            k[nk].bytes = 0;
            k[nk].n = 0;
            nk++;
        }
        k[j].bytes += g_large[i].size;
        k[j].n++;
    }
    for (; top > 0 && nk && n + 80 < cap; top--) {
        u32 best = 0;
        for (j = 1; j < nk; j++)
            if (k[j].bytes > k[best].bytes) best = j;
        n += (size_t)snprintf(out + n, cap - n, "%s%s %.1f MB in %u", n ? ", " : "", k[best].c && k[best].c->name ? k[best].c->name : "?",
                              (double)k[best].bytes / 1048576.0, (unsigned)k[best].n);
        k[best] = k[--nk];
    }
    return true;
}

/*
 * What the live objects are, all of them, small and large: their bytes by class, the most first, the first `top` of them, and
 * what is left ("[B 31.2 MB in 840, java/lang/String 6.1 MB in 98012, ...; 2310 other classes 20.4 MB"), just after a
 * collection's sweep, when every object still in use is one that lived (the sweep cleared the marks). False, and nothing
 * written, while the objects take less than `min_bytes`. With the heap's lock held, by the collector (its table is one of
 * its own). TikTok Lite's live objects went from 5 to 105 MB in its first minute on a Lumia 650 (0.1.0.675), and nothing
 * said what they were: the large objects' report named 29 MB of them.
 */
typedef struct class_tally { const mg_dvm_class *c; u64 bytes; u32 n; } class_tally;
static class_tally g_tally[4096];
static u32 g_ntally;

static void tally(const mg_dvm_class *c, u64 bytes, u64 *rest_bytes)
{
    u32 h = (u32)(((uintptr_t)c >> 3) * 2654435761u) & (MG_COUNT(g_tally) - 1);
    while (g_tally[h].c && g_tally[h].c != c) h = (h + 1) & (MG_COUNT(g_tally) - 1);
    if (!g_tally[h].c) {
        /* (Three quarters full at most: the rest, past that, said together.) */
        if (g_ntally >= MG_COUNT(g_tally) / 4 * 3) {
            *rest_bytes += bytes;
            return;
        }
        g_tally[h].c = c;
        g_ntally++;
    }
    g_tally[h].bytes += bytes;
    g_tally[h].n++;
}

bool mg_dvm_heap_class_report(char *out, size_t cap, int top, u64 min_bytes)
{
    u64 rest = 0, untallied = 0;
    u32 i, k, c, classes;
    size_t n = 0;
    if (!cap) return false;
    out[0] = 0;
    if (g_small_bytes + g_large_bytes < min_bytes) return false;
    memset(g_tally, 0, sizeof(g_tally));
    g_ntally = 0;
    for (i = 0; i < g_narenas; i++)
        for (k = 0; k < ARENA_BLOCKS; k++) {
            const block *b = (const block *)(const void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            if (b->cls < 0) continue;
            for (c = 0; c < b->bump; c++)
                if (b->inuse[c >> 5] & (1u << (c & 31)))
                    tally(mg_dvm_class_of((const mg_jobj *)(const void *)(b->first + (size_t)c * b->cell)), b->cell, &untallied);
        }
    for (i = 0; i < g_nlarge; i++) tally(mg_dvm_class_of((const mg_jobj *)(const void *)g_large[i].start), g_large[i].size, &untallied);
    classes = g_ntally;
    for (; top > 0 && n + 96 < cap; top--) {
        u32 best = MG_COUNT(g_tally);
        for (i = 0; i < MG_COUNT(g_tally); i++)
            if (g_tally[i].c && g_tally[i].n && (best == MG_COUNT(g_tally) || g_tally[i].bytes > g_tally[best].bytes)) best = i;
        if (best == MG_COUNT(g_tally)) break;
        n += (size_t)snprintf(out + n, cap - n, "%s%s %.1f MB in %u", n ? ", " : "", g_tally[best].c->name ? g_tally[best].c->name : "?",
                              (double)g_tally[best].bytes / 1048576.0, (unsigned)g_tally[best].n);
        g_tally[best].n = 0;
        classes--;
    }
    for (i = 0; i < MG_COUNT(g_tally); i++)
        if (g_tally[i].c && g_tally[i].n) rest += g_tally[i].bytes;
    rest += untallied;
    if (n + 64 < cap && rest)
        snprintf(out + n, cap - n, "; %u other classes%s %.1f MB", (unsigned)classes, untallied ? " and more" : "", (double)rest / 1048576.0);
    return n > 0;
}

void mg_dvm_heap_each_marked(void (*fn)(void *o))
{
    u32 i, k, c;
    for (i = 0; i < g_narenas; i++)
        for (k = 0; k < ARENA_BLOCKS; k++) {
            block *b = (block *)(void *)(g_arenas[i] + (size_t)k * BLOCK_SIZE);
            if (b->cls < 0) continue;
            for (c = 0; c < b->bump; c++)
                if (b->mark[c >> 5] & b->inuse[c >> 5] & (1u << (c & 31))) fn(b->first + (size_t)c * b->cell);
        }
    for (i = 0; i < g_nlarge; i++)
        if (g_large[i].mark) fn(g_large[i].start);
}

u64 mg_dvm_live_bytes(void) { return g_small_bytes + g_large_bytes; }

void mg_dvm_heap_stats(mg_dvm_heap_info *out)
{
    mg_lock_acquire(&g_heap_lock);
    out->small_bytes = g_small_bytes;
    out->large_bytes = g_large_bytes;
    out->reserved = g_reserved - g_bare;
    out->addresses = g_reserved;
    out->arenas = g_narenas;
    out->released = g_released;
    out->large_objects = g_nlarge;
    out->objects = g_objects;
    mg_lock_release(&g_heap_lock);
}

bool mg_dvm_heap_in_block(const void *p) { return block_of((mg_addr)p) != NULL; }

bool mg_dvm_heap_arena_at(const void *p)
{
    mg_addr a = (mg_addr)p;
    u32 lo = 0, hi;
    mg_lock_acquire(&g_heap_lock);
    hi = g_narenas;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (a < (mg_addr)g_arenas[mid]) hi = mid;
        else if (a > (mg_addr)g_arenas[mid]) lo = mid + 1;
        else break;
    }
    mg_lock_release(&g_heap_lock);
    return lo < hi;
}
